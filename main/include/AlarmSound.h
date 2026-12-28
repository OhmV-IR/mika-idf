/**
 * The sound of an alarm or the timer: groups of four beeps, which start quietly and get louder over half a minute. It goes
 * on until it is stopped, and plays also while the volume is turned down or muted, and from the speaker also while headphones
 * are connected. It is calculated, so it needs no SD card.
 */
#pragma once
#include <atomic>

#include "AudioEngine.h"

class AlarmSound final : public AudioSource {
    public:
        static constexpr uint32_t RATE = 48000;
        static constexpr int LEAST_VOLUME = 50;  // Percent, as SETTING_VOLUME
        static constexpr uint32_t RISE_FRAMES = RATE * 30;

        // For a new ringing: the next Start is quiet again. Without it, as after an interruption, it stays as loud as it
        // was. Safe from any task
        void Begin() { fresh = true; }

        bool Start() override;
        void Stop() override {}
        uint32_t SampleRate() override { return RATE; }
        size_t Read(int32_t* samples, size_t frames) override;
        bool Finished() override { return false; }
        int MinimumVolume() override { return LEAST_VOLUME; }
        bool OnlyOnSpeaker() override { return true; }

    private:
        std::atomic<bool> fresh = true;
        uint32_t risen = 0;     // Frames since Begin, up to RISE_FRAMES
        uint32_t position = 0;  // In one group and the pause after it, in frames
        uint32_t phase = 0;     // 2^32 is one whole wave
};
