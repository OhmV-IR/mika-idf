#include "AudioFile.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>

#include "Audio.h"
#include "SD_Card.h"
#include "Services.h"
#include "esp_heap_caps.h"
#include "freertos/stream_buffer.h"

// Three tasks work together:
//   - the file task, below, tells the library what to do and lets it read the card
//   - the library's own task decodes, and puts the result in s_buffer
//   - the audio task takes it out, with the functions of FileSource

static constexpr size_t FRAME_BYTES = 2 * sizeof(int32_t);
static constexpr size_t BUFFER_BYTES = 24000 * FRAME_BYTES;  // Half a second at 48000 Hz, in PSRAM
static constexpr size_t ENOUGH_BYTES = 7200 * FRAME_BYTES;   // Wait for this much before starting, and after running out
static constexpr std::chrono::milliseconds READ_PERIOD(5);   // How often the library may read the card
static constexpr std::chrono::seconds STUCK_AFTER(1);        // Without progress, after everything has been read

enum Phase : uint8_t {
    PHASE_STOPPED,
    PHASE_OPENING,
    PHASE_DECODING,
    PHASE_DECODED,  // The end of the file, or an error. The buffer may still have some sound
};

static Audio* s_audio = nullptr;  // Used by the file task only
static bool s_ended = false;      // The same. True once the whole file has been read
static StreamBufferHandle_t s_buffer = nullptr;
static StaticStreamBuffer_t s_buffer_control;
static std::atomic<uint32_t> s_rate = 0;
static std::atomic<bool> s_discard = false;  // Tells the decoder not to wait for room in the buffer
static std::atomic<bool> s_emptying = false;  // The decoder waits until all sound at the old sample rate has been taken
static std::atomic<uint32_t> s_active = 0;    // Counts up while the decoder has sound, also while it waits for room

// Held while using the three below, and while changing s_phase
static std::mutex s_mutex;
static std::condition_variable s_wake;
static std::string s_chosen;
static bool s_changed = false;  // The audio task started or stopped the source, and the file task has yet to do it

static std::atomic<Phase> s_phase = PHASE_STOPPED;

// ---- Called by the library's task ----

static void Decoded(const int32_t* samples, size_t frames, uint32_t rate) {
    if (rate != s_rate) {
        s_emptying = true;
        while (!s_discard && xStreamBufferIsEmpty(s_buffer) == pdFALSE) {
            s_active++;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        s_rate = rate;
        s_emptying = false;
    }
    const uint8_t* from = reinterpret_cast<const uint8_t*>(samples);
    size_t left = frames * FRAME_BYTES;
    while (!s_discard) {
        s_active++;
        const size_t sent = xStreamBufferSend(s_buffer, from, left, 0);
        from += sent;
        left -= sent;
        if (left == 0) {
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// ---- The file task ----

static void Set_Phase(Phase phase) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_changed) {  // Otherwise this is about a file that is no longer wanted
        s_phase = phase;
    }
}

static void Open(const std::string& path) {
    s_discard = true;
    s_audio->stopSong();
    xStreamBufferReset(s_buffer);  // Nobody uses it now: the library has stopped, and the source only reads while decoding
    s_rate = 0;
    s_ended = false;
    s_discard = false;
    if (path.empty()) {
        return;
    }
    if (s_audio->connecttoFS(SD_FS, path.c_str())) {
        Set_Phase(PHASE_DECODING);
    } else {
        printf("Audio: cannot open %s\n", path.c_str());
        Set_Phase(PHASE_DECODED);
    }
}

// True if the decoder waits for more of the file, but there is none: the card was removed, or the file is shorter than it
// says. A slow card is never the reason, because this only counts from when nothing more can be read.
static bool Is_Stuck() {
    static uint32_t active = 0;
    static uint32_t undecoded = 0;
    static std::chrono::steady_clock::time_point since;

    const auto now = std::chrono::steady_clock::now();
    const bool was_ended = std::exchange(s_ended, s_audio->inputEnded());
    const uint32_t active_before = std::exchange(active, s_active.load());
    const uint32_t undecoded_before = std::exchange(undecoded, s_audio->inBufferFilled());
    if (!was_ended || !s_ended || active != active_before || undecoded != undecoded_before) {
        since = now;
    }
    return now - since > STUCK_AFTER;
}

static void File_Run() {
    while (true) {
        bool changed = false;
        std::string path;
        {
            std::unique_lock<std::mutex> lock(s_mutex);
            if (s_phase == PHASE_DECODING) {
                s_wake.wait_for(lock, READ_PERIOD, [] { return s_changed; });
            } else {
                s_wake.wait(lock, [] { return s_changed; });
            }
            changed = std::exchange(s_changed, false);
            if (s_phase == PHASE_OPENING) {
                path = s_chosen;
            }
        }
        if (changed) {
            Open(path);
        } else {
            s_audio->loop();
            if (s_audio->isRunning() && Is_Stuck()) {
                printf("Audio: the file ended early. Was the card removed?\n");
                s_audio->stopSong();
            }
            if (!s_audio->isRunning()) {
                Set_Phase(PHASE_DECODED);
            }
        }
    }
}

// ---- Called by the audio task ----

namespace {
class FileSource final : public AudioSource {
    public:
        bool Start() override {
            if (s_audio == nullptr) {
                return false;
            }
            Change(PHASE_OPENING);
            waiting = true;
            return true;
        }

        void Stop() override { Change(PHASE_STOPPED); }

        uint32_t SampleRate() override { return told_rate = Has_Sound() ? s_rate.load() : 0; }

        size_t Read(int32_t* samples, size_t frames) override {
            if (!Has_Sound()) {
                return 0;
            }
            const bool emptying = s_emptying;
            const bool more_comes = s_phase == PHASE_DECODING && !emptying;  // Before looking in the buffer, as it may change now
            const size_t available = xStreamBufferBytesAvailable(s_buffer);
            if (more_comes && available < (waiting ? ENOUGH_BYTES : frames * FRAME_BYTES)) {
                waiting = true;  // A short pause is better than many tiny ones
                return 0;
            }
            waiting = emptying;  // What comes next has another sample rate
            // The rate only changes while the buffer is empty. So sound that was already in it has the rate that s_rate has now
            if (available == 0) {
                return 0;
            }
            if (s_rate != told_rate) {
                waiting = true;
                return 0;  // The caller does not know this rate yet. It asks before the next Read
            }
            return xStreamBufferReceive(s_buffer, samples, std::min(available, frames * FRAME_BYTES), 0) / FRAME_BYTES;
        }

        bool Finished() override { return s_phase == PHASE_DECODED && xStreamBufferIsEmpty(s_buffer) == pdTRUE; }

    private:
        static bool Has_Sound() { return s_phase == PHASE_DECODING || s_phase == PHASE_DECODED; }

        static void Change(Phase phase) {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_phase = phase;
            s_changed = true;
            s_wake.notify_one();
        }

        bool waiting = true;  // For the buffer to fill
        uint32_t told_rate = 0;  // What SampleRate returned last
};
}  // namespace

static FileSource s_source;

AudioSource& AudioFile_Source() {
    return s_source;
}

void AudioFile_Choose(const char* path) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_chosen = path;
}

bool AudioFile_Init() {
    // A stream buffer needs one byte more than it holds
    uint8_t* const storage = static_cast<uint8_t*>(heap_caps_malloc(BUFFER_BYTES + 1, MALLOC_CAP_SPIRAM));
    if (storage == nullptr) {
        return false;
    }
    s_buffer = xStreamBufferCreateStatic(BUFFER_BYTES + 1, 1, storage, &s_buffer_control);

    // After a failure these are kept, because the library's task may be using them. It only happens once, at startup
    Audio* const audio = new Audio();
    if (!audio->beginWithoutI2S(Decoded)) {
        return false;
    }
    audio->setVolume(audio->getVolumeSteps());  // The engine does the volume, which the library changes in steps
    s_audio = audio;
    if (!Service_StartTask("Audio file", File_Run, 8192)) {
        s_audio = nullptr;
        return false;
    }
    return true;
}
