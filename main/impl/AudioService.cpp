#include "AudioService.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <utility>

#include "AudioFile.h"
#include "Audio_PCM5101.h"
#include "Events.h"
#include "Messages.h"
#include "Services.h"
#include "Settings.h"
#include "TestSound.h"

// Above the other services, because the speaker must not run out of samples
static constexpr unsigned AUDIO_PRIORITY = 8;

namespace {
class Speaker final : public AudioOutput {
    public:
        bool IsMono() override { return true; }  // Only the left channel is wired to the amplifier
        bool SetSampleRate(uint32_t hz) override {
            return Speaker_SendTo(SPEAKER_AMPLIFIER) && Speaker_SetSampleRate(hz);
        }
        bool Write(const int32_t* samples, size_t frames) override { return Speaker_Write(samples, frames); }
};

#if CONFIG_MIKA_BLUETOOTH
// Headphones on the added Bluetooth chip, which gets what otherwise the speaker's DAC would
class Headphones final : public AudioOutput {
    public:
        bool IsMono() override { return false; }
        bool SetSampleRate(uint32_t hz) override { return Speaker_SendTo(SPEAKER_HEADER) && Speaker_SetSampleRate(hz); }
        bool Write(const int32_t* samples, size_t frames) override { return Speaker_Write(samples, frames); }
};
#endif
}  // namespace

static_assert(AudioEngine::BLOCK_FRAMES == SPEAKER_BUFFER_FRAMES, "Whole buffers are the most efficient");

static Speaker s_speaker;
#if CONFIG_MIKA_BLUETOOTH
static Headphones s_headphones;
static std::atomic<AudioHeadphones> s_connected = AUDIO_NO_HEADPHONES;
static std::atomic<bool> s_plays_on_headphones = false;
#endif
static AudioEngine s_engine(s_speaker);  // Used by the audio task only
static TestSound s_test_sound;

static std::mutex s_mutex;
static std::optional<AudioSource*> s_request;  // What to play next, null to stop. Use s_mutex
static const AudioSource* s_wanted = nullptr;   // What was asked for last. The same

// Only means that there is a request
static EventInbox s_inbox("Audio", {EVENT_AUDIO});

// Call with s_mutex held, and Wake_Task after it
static void Set_Request(AudioSource* source) {
    s_request = source;
    s_wanted = source;
}

static void Wake_Task() {
    Events_Publish({EVENT_AUDIO, {}});
}

static void Request(AudioSource* source) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        Set_Request(source);
    }
    Wake_Task();
}

void Audio_Play(AudioSource& source) {
    Request(&source);
}

void Audio_PlayTestSound() {
    Request(&s_test_sound);
}

#if CONFIG_MIKA_MUSIC
void Audio_PlayFile(const char* path) {
    AudioFile_Choose(path);
    Request(&AudioFile_Source());
}
#endif

void Audio_Stop() {
    Request(nullptr);
}

bool Audio_IsCurrent(const AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_wanted == &source;
}

bool Audio_PlayAgain(AudioSource& source) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_wanted != &source) {
            return false;
        }
        Set_Request(&source);
    }
    Wake_Task();
    return true;
}

void Audio_StopIf(const AudioSource& source) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_wanted != &source) {
            return;
        }
        Set_Request(nullptr);
    }
    Wake_Task();
}

#if CONFIG_MIKA_BLUETOOTH
void Audio_SetHeadphones(AudioHeadphones headphones) {
    s_connected = headphones;
}

bool Audio_HasHeadphones() {
    return s_connected != AUDIO_NO_HEADPHONES;
}

bool Audio_PlaysOnHeadphones() {
    return s_plays_on_headphones;
}

IntSetting& Audio_VolumeSetting() {
    return Audio_HasHeadphones() ? SETTING_HEADPHONES_VOLUME : SETTING_VOLUME;
}

int Audio_HeadphonesVolume() {
    return std::min(SETTING_HEADPHONES_VOLUME.Get(), SETTING_VOLUME_LIMIT.Get());
}
#else
IntSetting& Audio_VolumeSetting() {
    return SETTING_VOLUME;
}
#endif

static void Set_Volumes() {
    const bool muted = SETTING_MUTED.Get();
    const int limit = SETTING_VOLUME_LIMIT.Get();
    // The volume limit is the ceiling: nothing that is played goes above it, and it is never above the speaker's safe
    // maximum, because Audio_Gain is not
    s_engine.SetGain(Audio_Gain(SETTING_VOLUME.Get(), muted), Audio_Gain(limit, false));
#if CONFIG_MIKA_BLUETOOTH
    switch (s_connected.load()) {
        case AUDIO_NO_HEADPHONES:
            s_engine.SetHeadphones(nullptr, 0, 0);
            break;
        case AUDIO_HEADPHONES:
            s_engine.SetHeadphones(&s_headphones, Audio_HeadphonesGain(Audio_HeadphonesVolume(), muted),
                                   Audio_HeadphonesGain(limit, false));
            break;
        case AUDIO_HEADPHONES_WITH_VOLUME:  // They turn it down themselves, which sounds better than doing it here
            s_engine.SetHeadphones(&s_headphones, muted ? 0.0f : 1.0f, 1);
            break;
    }
#endif
}

static void Audio_Run() {
    bool busy = false;
    while (true) {
        Event event;
        s_inbox.Receive(&event, busy ? 0 : EVENT_WAIT_FOREVER);
        std::optional<AudioSource*> request;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            request = std::exchange(s_request, std::nullopt);
        }
        if (request.has_value()) {
            s_engine.Play(*request);
        }
        Set_Volumes();
#if CONFIG_MIKA_TONE
        s_engine.SetTone(SETTING_BASS.Get(), SETTING_MID.Get(), SETTING_TREBLE.Get());
#endif
        busy = s_engine.Process();  // Waits for the speaker, so this loop runs once for each block
#if CONFIG_MIKA_BLUETOOTH
        s_plays_on_headphones = busy && s_engine.PlaysOnHeadphones();
#endif
    }
}

bool Audio_Start() {
    if (!Speaker_Init() || !Service_StartTask("Audio", Audio_Run, 4096, AUDIO_PRIORITY)) {
        Message_Show("No sound", "The speaker did not start. Turn the device off and on again.");
        return false;
    }
#if FEATURE_PLAYBACK
    if (!AudioFile_Init()) {  // Other sounds, such as alarms, still work
#if CONFIG_MIKA_MUSIC
        Message_Show("No music", "Music files cannot be played. Turn the device off and on again.");
#else
        Message_Show("No radio", "Stations cannot be played. Turn the device off and on again.");
#endif
        return false;
    }
#endif
    return true;
}
