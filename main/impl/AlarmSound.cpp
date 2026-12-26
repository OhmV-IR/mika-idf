#include "AlarmSound.h"

#include <algorithm>
#include <cmath>
#include <numbers>

static constexpr float TONE_HZ = 1318.51f;  // A small speaker is loud here
static constexpr uint32_t BEEP_FRAMES = AlarmSound::RATE * 80 / 1000;  // And the same between two
static constexpr uint32_t BEEPS = 4;
static constexpr uint32_t PERIOD_FRAMES = AlarmSound::RATE * 1200 / 1000;
static constexpr uint32_t RAMP_FRAMES = AlarmSound::RATE * 5 / 1000;  // At both ends of a beep, so that it does not click
static constexpr float HEIGHT = 0.9f * 2147483648.0f;
static constexpr float FIRST_PART = 0.1f;  // Of the height, at the start: 20 dB quieter
static constexpr float WHOLE_WAVE = 4294967296.0f;

bool AlarmSound::Start() {
    if (fresh.exchange(false)) {
        risen = 0;
    }
    position = 0;
    phase = 0;
    return true;
}

size_t AlarmSound::Read(int32_t* samples, size_t frames) {
    // Rises by the same number of decibels each second, which sounds even
    const float part = static_cast<float>(risen) / static_cast<float>(RISE_FRAMES);
    const float height = HEIGHT * std::pow(FIRST_PART, 1 - part);
    for (size_t i = 0; i < frames; i++) {
        float sample = 0;
        const uint32_t beep = position % (2 * BEEP_FRAMES);
        if (position < BEEPS * 2 * BEEP_FRAMES && beep < BEEP_FRAMES) {
            const uint32_t from_end = std::min(beep, BEEP_FRAMES - 1 - beep);
            const float ramp = std::min(1.0f, static_cast<float>(from_end) / static_cast<float>(RAMP_FRAMES));
            const float angle = static_cast<float>(phase) * (2 * std::numbers::pi_v<float> / WHOLE_WAVE);
            sample = height * ramp * std::sin(angle);
            phase += static_cast<uint32_t>(TONE_HZ / static_cast<float>(RATE) * WHOLE_WAVE);
        } else {
            phase = 0;
        }
        samples[i * 2] = samples[i * 2 + 1] = static_cast<int32_t>(sample);
        position = (position + 1) % PERIOD_FRAMES;
    }
    risen = static_cast<uint32_t>(std::min<size_t>(risen + frames, RISE_FRAMES));
    return frames;
}
