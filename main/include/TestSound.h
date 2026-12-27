/**
 * The built-in test sound: about 3 seconds of pure tones from low to high, as loud as music can be. Distortion is easy to
 * hear in them. It is calculated, so it needs no SD card.
 */
#pragma once
#include "AudioEngine.h"

class TestSound final : public AudioSource {
    public:
        static constexpr uint32_t RATE = 48000;

        bool Start() override;
        void Stop() override {}
        uint32_t SampleRate() override { return RATE; }
        size_t Read(int32_t* samples, size_t frames) override;
        bool Finished() override;

    private:
        size_t note = 0;
        uint32_t position = 0;  // In the note, in frames
        uint32_t phase = 0;     // 2^32 is one whole wave
};
