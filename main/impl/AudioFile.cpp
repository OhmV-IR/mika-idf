#include "AudioFile.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "Audio.h"
#include "CardUse.h"
#include "SD_Card.h"
#include "Services.h"
#include "esp_heap_caps.h"
#include "freertos/stream_buffer.h"

// Three tasks work together:
//   - the file task, below, tells the library what to do and lets it read the card or the network
//   - the library's own task decodes, and puts the result in s_buffer
//   - the audio task takes it out, with the functions of DecodedSource

static constexpr size_t FRAME_BYTES = 2 * sizeof(int32_t);
static constexpr size_t BUFFER_BYTES = 24000 * FRAME_BYTES;  // Half a second at 48000 Hz, in PSRAM
static constexpr size_t ENOUGH_BYTES = 7200 * FRAME_BYTES;   // Wait for this much before starting, and after running out
static constexpr size_t STREAM_ENOUGH_BYTES = 16800 * FRAME_BYTES;  // More for streams, which arrive unevenly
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
static std::atomic<uint32_t> s_received = 0;  // Frames of the stream that were put in the buffer
static std::atomic<bool> s_streaming = false;  // What the library has open is a stream
static constexpr size_t LONGEST_TEXT = 200;    // Of a station's name or a song, in bytes

// Held while using the ones below, and while changing s_phase
static std::mutex s_mutex;
static std::condition_variable s_wake;
static std::string s_chosen;
static uint32_t s_chosen_start_ms = 0;
static uint32_t s_chosen_seconds = 0;
static std::string s_chosen_url;
static uint32_t s_chosen_attempt = 0;
static bool s_stream_wanted = false;  // The source that was started last is the one for streams
static StreamStatus s_stream = {};    // Without `received`
static bool s_changed = false;  // The audio task started or stopped the source, and the file task has yet to do it
static bool s_leaving = false;  // AudioFile_LeaveCard was called

static std::atomic<Phase> s_phase = PHASE_STOPPED;
static std::atomic<bool> s_left = false;  // The file task has closed the file for good

// About the files. s_file_chosen is the number of the last one that was chosen, the others are about the one that the
// audio task started last
static std::atomic<uint32_t> s_file_chosen = 0;
static std::atomic<uint32_t> s_file_attempt = 0;
static std::atomic<uint32_t> s_file_start_ms = 0;  // Where in the song it began
static std::atomic<uint32_t> s_file_played_ms = 0;
static std::atomic<uint32_t> s_file_seconds = 0;
static std::atomic<bool> s_file_sound = false;
static std::atomic<uint32_t> s_file_ended = 0;   // The attempt that came to its end last
static std::atomic<uint32_t> s_file_paused = 0;  // The attempt that is held, or 0
static std::optional<CardUse> s_card_use;          // While a file is open. Used by the file task only
static std::atomic<bool> s_skipping = false;  // The decoder's sound is thrown away until it has jumped to the start

// The slow fade of files and streams: when it began, and how long it takes, in milliseconds. 0 while there is none
static std::atomic<uint32_t> s_fade_from = 0;
static std::atomic<uint32_t> s_fade_over = 0;

// The jump to where a file is to begin. Used by the file task only
static constexpr std::chrono::seconds JUMP_WITHIN(10);  // Long tags take a while to read before it can
static std::string s_jump_path;
static uint32_t s_jump_ms = 0;
static uint32_t s_jump_seconds = 0;
static std::chrono::steady_clock::time_point s_jump_until;
static bool s_jumping = false;  // The library was told, and does it in the next loop()

// Counts up all the time, and begins anew after 49 days
static uint32_t Now_Ms() {
    return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch()).count());
}

// ---- Called by the library's task ----

static void Decoded(const int32_t* samples, size_t frames, uint32_t rate) {
    if (s_skipping) {
        s_active++;
        return;
    }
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
        s_received += static_cast<uint32_t>(sent / FRAME_BYTES);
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

// Text from the station, cut between characters if it is too long
static std::string Shortened(const char* text) {
    std::string result(text, strnlen(text, LONGEST_TEXT + 1));
    if (result.size() > LONGEST_TEXT) {
        size_t end = LONGEST_TEXT;
        while (end > 0 && (result[end] & 0xC0) == 0x80) {
            end--;
        }
        result.resize(end);
    }
    return result;
}

// Called by the library, from the file task and from its own
static void Library_Says(const Audio::msg_t& message) {
    const char* const text = message.msg;
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    if (message.e == Audio::evt_log) {
        if (message.s != nullptr && (strcmp(message.s, "LOGE") == 0 || strcmp(message.s, "LOGW") == 0)) {
            printf("%s\n", text);
        }
        return;
    }
    // It reports an error answer of the server as a song
    if (!s_streaming || strncmp(text, "HTTP/", 5) == 0) {
        return;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    if (message.e == Audio::evt_name) {
        s_stream.station = Shortened(text);
    } else if (message.e == Audio::evt_streamtitle) {
        s_stream.title = Shortened(text);
    }
}

static void Set_Stream_State(StreamState state) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_stream.state = state;
}

static void Close() {
    s_discard = true;
    s_audio->stopSong();
    xStreamBufferReset(s_buffer);  // Nobody uses it now: the library has stopped, and the source only reads while decoding
    s_streaming = false;
    s_rate = 0;
    s_received = 0;
    s_ended = false;
    s_skipping = false;
    s_jumping = false;
    s_card_use.reset();
    s_discard = false;
}

// For AudioFile_LeaveCard. Leaves the buffer, which the audio task may be taking the last sound from
static void Leave() {
    s_discard = true;  // For good
    s_skipping = false;
    s_jumping = false;
    s_audio->stopSong();
    s_card_use.reset();
    s_left = true;
}

static void Open_File(const std::string& path, uint32_t start_ms, uint32_t seconds) {
    s_jump_path = path;
    s_jump_ms = start_ms;
    s_jump_seconds = seconds;
    s_jump_until = std::chrono::steady_clock::now() + JUMP_WITHIN;
    s_skipping = start_ms > 0;
    s_card_use.emplace();  // Waits if a card is being mounted
    if (s_audio->connecttoFS(SD_FS, path.c_str())) {
        Set_Phase(PHASE_DECODING);
    } else {
        printf("Audio: cannot open %s\n", path.c_str());
        s_card_use.reset();
        s_skipping = false;
        Set_Phase(PHASE_DECODED);
    }
}

// Call after each loop(). Jumps to where the file is to begin, once the library knows enough of it
static void Jump() {
    if (!s_skipping) {
        return;
    }
    bool failed = false;
    if (s_jumping) {
        failed = !s_audio->isRunning();  // The library stops if it finds no sound where it jumped to
        s_skipping = failed;
        s_jumping = false;
    } else if (s_audio->isRunning()) {
        const uint32_t seconds = s_jump_seconds != 0 ? s_jump_seconds : s_audio->getAudioFileDuration();
        const int result =
            seconds == 0 ? 0 : s_audio->seekToPart(std::min(static_cast<float>(s_jump_ms) / (seconds * 1000.0f), 1.0f));
        s_jumping = result > 0;
        failed = result < 0 || (result == 0 && std::chrono::steady_clock::now() >= s_jump_until);
    }
    if (failed) {
        printf("Audio: cannot start in the middle of %s\n", s_jump_path.c_str());
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            if (s_changed || s_leaving) {
                return;  // It is no longer wanted
            }
            s_file_start_ms = 0;
        }
        const std::string path = s_jump_path;
        Close();
        Open_File(path, 0, s_jump_seconds);
    }
}

// Waits for the server, for several seconds if it does not answer
static void Open_Stream(const std::string& url, uint32_t attempt) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_stream = {attempt, STREAM_OPENING, 0, "", ""};
    }
    s_streaming = true;
    if (!url.empty() && s_audio->connecttohost(url.c_str())) {
        Set_Stream_State(STREAM_OPEN);
        Set_Phase(PHASE_DECODING);
    } else {
        Set_Stream_State(STREAM_ENDED);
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
        bool open = false;
        bool stream = false;
        bool leaving = false;
        std::string path;
        uint32_t attempt = 0;
        uint32_t start_ms = 0;
        uint32_t seconds = 0;
        {
            std::unique_lock<std::mutex> lock(s_mutex);
            if (s_phase == PHASE_DECODING) {
                s_wake.wait_for(lock, READ_PERIOD, [] { return s_changed; });
            } else {
                s_wake.wait(lock, [] { return s_changed; });
            }
            changed = std::exchange(s_changed, false);
            leaving = s_leaving;
            if (leaving && s_phase == PHASE_OPENING) {
                s_phase = PHASE_DECODED;  // Nothing is opened any more, so there is nothing to play
            } else if (s_phase == PHASE_OPENING) {
                open = true;
                stream = s_stream_wanted;
                path = stream ? s_chosen_url : s_chosen;
                attempt = s_chosen_attempt;
                start_ms = s_chosen_start_ms;
                seconds = s_chosen_seconds;
            }
        }
        if (changed && leaving) {
            Leave();
        } else if (changed) {
            Close();
            if (open && stream) {
                Open_Stream(path, attempt);
            } else if (open) {
                Open_File(path, start_ms, seconds);
            }
        } else {
            s_audio->loop();
            Jump();
            if (!s_streaming && s_file_seconds == 0) {
                s_file_seconds = s_audio->getAudioFileDuration();
            }
            if (!s_streaming && s_audio->isRunning() && Is_Stuck()) {
                printf("Audio: the file ended early. Was the card removed?\n");
                s_audio->stopSong();
            }
            if (!s_audio->isRunning()) {
                if (s_streaming) {
                    Set_Stream_State(STREAM_ENDED);
                }
                s_card_use.reset();
                Set_Phase(PHASE_DECODED);
            }
        }
    }
}

// ---- Called by the audio task ----

namespace {
// One for files and one for streams, which share everything but what they open
class DecodedSource final : public AudioSource {
    public:
        constexpr DecodedSource(bool stream, size_t enough) : stream(stream), enough(enough) {}

        bool Start() override {
            if (s_audio == nullptr) {
                return false;
            }
            if (!stream) {
                std::lock_guard<std::mutex> lock(s_mutex);
                s_file_start_ms = s_chosen_start_ms;
                s_file_seconds = s_chosen_seconds;
                s_file_played_ms = 0;
                s_file_sound = false;
                played_us = 0;
                s_file_attempt = s_file_chosen.load();
            }
            Change(PHASE_OPENING, stream);
            waiting = true;
            return true;
        }

        void Stop() override { Change(PHASE_STOPPED, stream); }

        uint32_t SampleRate() override { return told_rate = Has_Sound() ? s_rate.load() : 0; }

        size_t Read(int32_t* samples, size_t frames) override {
            if (!Has_Sound() || Paused()) {
                return 0;
            }
            const bool emptying = s_emptying;
            const bool more_comes = s_phase == PHASE_DECODING && !emptying;  // Before looking in the buffer, as it may change now
            const size_t available = xStreamBufferBytesAvailable(s_buffer);
            if (more_comes && available < (waiting ? enough : frames * FRAME_BYTES)) {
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
            const size_t count =
                xStreamBufferReceive(s_buffer, samples, std::min(available, frames * FRAME_BYTES), 0) / FRAME_BYTES;
            if (!stream && count > 0 && told_rate > 0) {
                played_us += static_cast<uint32_t>(count * 1000000ULL / told_rate);
                s_file_played_ms += played_us / 1000;
                played_us %= 1000;
                s_file_sound = true;
            }
            return count;
        }

        bool Finished() override {
            const bool finished = !Paused() && s_phase == PHASE_DECODED && xStreamBufferIsEmpty(s_buffer) == pdTRUE;
            if (finished && !stream) {
                s_file_ended = s_file_attempt.load();
            }
            return finished;
        }

        float Fade() override {
            const uint32_t over = s_fade_over;
            if (over == 0) {
                return 1;
            }
            const uint32_t passed = Now_Ms() - s_fade_from;
            if (passed >= over) {
                return 0;
            }
            // The square makes it sound even, as in Audio_Gain
            const float left = 1 - static_cast<float>(passed) / static_cast<float>(over);
            return left * left;
        }

    private:
        bool Paused() const { return !stream && s_file_paused != 0 && s_file_paused == s_file_attempt; }

        static bool Has_Sound() { return s_phase == PHASE_DECODING || s_phase == PHASE_DECODED; }

        static void Change(Phase phase, bool stream) {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_stream_wanted = stream;
            s_phase = phase;
            s_changed = true;
            s_wake.notify_one();
        }

        const bool stream;
        const size_t enough;  // To wait for before starting
        bool waiting = true;  // For the buffer to fill
        uint32_t told_rate = 0;  // What SampleRate returned last
        uint32_t played_us = 0;  // Of a file, what is not yet a whole millisecond in s_file_played_ms
};
}  // namespace

static DecodedSource s_source(false, ENOUGH_BYTES);
static DecodedSource s_stream_source(true, STREAM_ENOUGH_BYTES);

void AudioFile_FadeOut(std::chrono::milliseconds over) {
    s_fade_over = 0;  // While s_fade_from changes
    s_fade_from = Now_Ms();
    s_fade_over = static_cast<uint32_t>(std::max<int64_t>(over.count(), 1));
}

void AudioFile_EndFade() {
    s_fade_over = 0;
}

AudioSource& AudioFile_Stream() {
    return s_stream_source;
}

uint32_t AudioFile_ChooseStream(const char* url) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_chosen_url = url;
    return ++s_chosen_attempt;
}

StreamStatus AudioFile_StreamStatus() {
    std::lock_guard<std::mutex> lock(s_mutex);
    StreamStatus status = s_stream;
    status.received = s_received;
    return status;
}

AudioSource& AudioFile_Source() {
    return s_source;
}

uint32_t AudioFile_Choose(const char* path, uint32_t start_ms, uint32_t seconds) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_chosen = path;
    s_chosen_start_ms = start_ms;
    s_chosen_seconds = seconds;
    return ++s_file_chosen;
}

void AudioFile_Pause(uint32_t attempt, bool paused) {
    s_file_paused = paused ? attempt : 0;
}

FileStatus AudioFile_FileStatus() {
    std::lock_guard<std::mutex> lock(s_mutex);  // Start changes these together
    const uint32_t attempt = s_file_attempt;
    return {s_file_chosen,
            attempt,
            s_file_sound,
            attempt != 0 && s_file_ended == attempt,
            s_file_start_ms + s_file_played_ms,
            s_file_seconds};
}

void AudioFile_LeaveCard() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_leaving = true;
    s_changed = true;
    s_wake.notify_one();
}

bool AudioFile_HasLeftCard() {
    return s_audio == nullptr || s_left;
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
    // Connecting holds up the file task, and so whatever is played next. Left alone, a server that does not answer could
    // hold it for 3 s without TLS, and for over 2 minutes with it
    audio->setConnectionTimeout(4000, 8000);
    Audio::audio_info_callback = Library_Says;
    s_audio = audio;
    if (!Service_StartTask("Audio file", File_Run, 8192)) {
        s_audio = nullptr;
        return false;
    }
    return true;
}
