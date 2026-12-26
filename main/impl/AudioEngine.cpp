#include "AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <utility>

// The upper volume limit, which protects the speaker. This is the one place to change it.
//
// Its label is not known yet: Waveshare lists it both as 4 ohm 5 W and as 8 ohm 2 W. Worked out from the V1 schematic:
//   - The DAC's loudest sine wave is 2.1 V RMS, which can be up to 6% off (PCM5101A datasheet, TI SLAS859C).
//   - The amplifier multiplies that by 2 x (R40 + part of R42) / (R39 + rest of R42), with R39 = 15K, R40 = 1K and
//     R42 = 10K. With R42 turned fully up that is 2 x 11 / 15 = 1.47, so the speaker gets at most 3.08 V RMS.
//   - The worst sound is a square wave, which has twice the power of a sine wave as high: 2 x 3.08 x 3.08 / ohms.
//     At 0 dB that is 2.4 W into 8 ohm, more than the 2 W it can take, and 4.7 W into 4 ohm.
//   - -4 dB multiplies power by 0.4: 0.95 W into 8 ohm and 1.9 W into 4 ohm, or 1.1 W and 2.1 W if the DAC is 6% too
//     loud. Whatever is played and however R42 is turned, that is about half of what either speaker can take, or less.
//
// Once the label has been read: go no higher than -2 for 4 ohm 5 W, and -3 for 8 ohm 2 W. That stays within what the
// speaker can take if the DAC is 6% too loud and R42 is 20% too large: 4.7 W and 1.9 W. The 20% is an assumption, because
// the schematic does not say how exact R42 is.
static constexpr float LIMIT_DB = -4.0f;

static constexpr float FADE_SECONDS = 0.03f;      // From silent to full, when starting and stopping
static constexpr float GAIN_SECONDS = 0.02f;      // For most of a volume change
static constexpr float RESIDUE_SECONDS = 0.005f;  // For most of what is left after an interruption

static constexpr float FULL_SCALE = 2147483648.0f;
static constexpr float INAUDIBLE = 1e-7f;  // -140 dB

float Audio_Gain(int volume, bool muted) {
    if (muted || volume <= 0) {
        return 0;
    }
    static const float LIMIT = std::pow(10.0f, LIMIT_DB / 20);
    // The square makes the steps sound about even: half the volume is a quarter of the voltage
    const float part = static_cast<float>(std::min(volume, 100)) / 100;
    return LIMIT * part * part;
}

void AudioEngine::Play(AudioSource* source) {
    next = source;
    switching = true;
}

// The factor to fade to: that of the volume, unless what plays must be louder than that
float AudioEngine::Target() const {
    return playing != nullptr ? std::max(gain_target, Audio_Gain(playing->MinimumVolume(), false)) : gain_target;
}

void AudioEngine::Switch() {
    if (playing != nullptr) {
        End();
    }
    switching = false;
    playing = std::exchange(next, nullptr);
    fade = 0;
    if (playing != nullptr && !playing->Start()) {
        playing = nullptr;
    }
    gain = Target();
}

void AudioEngine::End() {
    playing->Stop();
    playing = nullptr;
}

// Gets samples from the source. Returns how many frames
size_t AudioEngine::Fill() {
    if (playing == nullptr) {
        return 0;
    }
    const uint32_t new_rate = playing->SampleRate();
    if (new_rate == 0) {
        return 0;
    }
    if (new_rate != rate) {
        if (last[0] != 0 || last[1] != 0 || residue[0] != 0 || residue[1] != 0) {
            return 0;  // Once this has died away, the rate can change
        }
        if (!output.SetSampleRate(new_rate)) {
            End();
            return 0;
        }
        rate = new_rate;
    }
    return playing->Read(block, BLOCK_FRAMES);
}

// Applies the volume to the frames in the block, and fills the rest of it with silence
void AudioEngine::Mix(size_t frames) {
    const float frames_per_second = static_cast<float>(rate != 0 ? rate : 48000);
    const float fade_step = (switching ? -1.0f : 1.0f) / (FADE_SECONDS * frames_per_second);
    const float gain_step = 1 / (GAIN_SECONDS * frames_per_second);
    const float residue_step = 1 - 1 / (RESIDUE_SECONDS * frames_per_second);
    const bool mono = output.IsMono();
    const float target = Target();

    for (size_t i = 0; i < BLOCK_FRAMES; i++) {
        int32_t* const frame = &block[i * 2];
        if (i < frames) {
            fade = std::clamp(fade + fade_step, 0.0f, 1.0f);
            gain += (target - gain) * gain_step;
            if (std::fabs(target - gain) < INAUDIBLE) {
                gain = target;
            }
            const float factor = fade * gain;
            const float left = static_cast<float>(frame[0]);
            const float right = static_cast<float>(frame[1]);
            last[0] = (mono ? (left + right) / 2 : left) * factor;
            last[1] = (mono ? (left + right) / 2 : right) * factor;
        } else if (i == frames) {
            residue[0] += std::exchange(last[0], 0.0f);
            residue[1] += std::exchange(last[1], 0.0f);
            fade = 0;  // If more comes later, it fades in
        }
        for (int side = 0; side < 2; side++) {
            residue[side] *= residue_step;
            if (std::fabs(residue[side]) < INAUDIBLE * FULL_SCALE) {
                residue[side] = 0;
            }
            // The highest float below 2^31, which itself does not fit in an int32_t
            frame[side] = static_cast<int32_t>(std::clamp(last[side] + residue[side], -FULL_SCALE, 2147483520.0f));
        }
    }
}

bool AudioEngine::Process() {
    if (switching && (playing == nullptr || fade == 0)) {
        Switch();
    }
    if (playing == nullptr && last[0] == 0 && last[1] == 0 && residue[0] == 0 && residue[1] == 0) {
        return false;
    }
    const size_t frames = Fill();
    Mix(frames);
    if (playing != nullptr && frames < BLOCK_FRAMES && playing->Finished()) {
        End();
    }
    if (!output.Write(block, BLOCK_FRAMES)) {
        if (playing != nullptr) {
            End();
        }
        last[0] = last[1] = residue[0] = residue[1] = 0;
        return false;
    }
    return true;
}
