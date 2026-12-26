#include "TestSound.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

static constexpr float NOTES_HZ[] = {220.00f, 440.00f, 554.37f, 659.26f, 880.00f, 1760.00f, 440.00f};
static constexpr uint32_t NOTE_FRAMES = TestSound::RATE * 45 / 100;
static constexpr uint32_t RAMP_FRAMES = TestSound::RATE * 15 / 1000;  // At both ends of a note, so that it does not click
static constexpr float HEIGHT = 0.9f * 2147483648.0f;
static constexpr float WHOLE_WAVE = 4294967296.0f;

bool TestSound::Start() {
    note = 0;
    position = 0;
    phase = 0;
    return true;
}

bool TestSound::Finished() {
    return note == std::size(NOTES_HZ);
}

size_t TestSound::Read(int32_t* samples, size_t frames) {
    for (size_t i = 0; i < frames; i++) {
        if (Finished()) {
            return i;
        }
        const uint32_t from_end = std::min(position, NOTE_FRAMES - 1 - position);
        const float ramp = std::min(1.0f, static_cast<float>(from_end) / static_cast<float>(RAMP_FRAMES));
        const float angle = static_cast<float>(phase) * (2 * std::numbers::pi_v<float> / WHOLE_WAVE);
        samples[i * 2] = samples[i * 2 + 1] = static_cast<int32_t>(HEIGHT * ramp * std::sin(angle));

        phase += static_cast<uint32_t>(NOTES_HZ[note] / static_cast<float>(RATE) * WHOLE_WAVE);
        position++;
        if (position == NOTE_FRAMES) {
            position = 0;
            phase = 0;
            note++;
        }
    }
    return frames;
}
