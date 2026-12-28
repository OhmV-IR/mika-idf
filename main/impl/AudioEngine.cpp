#include "AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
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
static constexpr float TONE_SECONDS = 0.02f;      // For most of a tone change

// Where two first-order low-pass filters split the sound into the bass, the middle and the treble. The speaker is small,
// so what it can play of the bass is up to a few hundred Hz.
static constexpr float BASS_HZ = 300.0f;
static constexpr float TREBLE_HZ = 3000.0f;

static constexpr float FULL_SCALE = 2147483648.0f;
static constexpr float INAUDIBLE = 1e-7f;  // -140 dB

float Audio_HeadphonesGain(int volume, bool muted) {
    if (muted || volume <= 0) {
        return 0;
    }
    // The square makes the steps sound about even: half the volume is a quarter of the voltage
    const float part = static_cast<float>(std::min(volume, 100)) / 100;
    return part * part;
}

float Audio_Gain(int volume, bool muted) {
    static const float LIMIT = std::pow(10.0f, LIMIT_DB / 20);
    return LIMIT * Audio_HeadphonesGain(volume, muted);
}

void AudioTone::Set(int bass, int mid, int treble) {
    const int decibels[BANDS] = {bass, mid, treble};
    for (int band = 0; band < BANDS; band++) {
        const int allowed = std::clamp(decibels[band], -TONE_MOST_DB, TONE_MOST_DB);
        target[band] = std::pow(10.0f, static_cast<float>(allowed) / 20);
    }
}

void AudioTone::SetRate(uint32_t hz) {
    const float per_sample = 2 * std::numbers::pi_v<float> / static_cast<float>(hz);
    split[0] = 1 - std::exp(-BASS_HZ * per_sample);
    split[1] = 1 - std::exp(-TREBLE_HZ * per_sample);
    Reset();
}

void AudioTone::Reset() {
    std::copy(std::begin(target), std::end(target), from);
    std::copy(std::begin(target), std::end(target), to);
    for (auto& side : low) {
        std::fill(std::begin(side), std::end(side), 0.0f);
    }
    peak_from = peak = PeakGain();
}

void AudioTone::NextBlock(float part) {
    bool moved = false;
    for (int band = 0; band < BANDS; band++) {
        from[band] = to[band];
        to[band] += (target[band] - to[band]) * part;
        if (std::fabs(target[band] - to[band]) < 0.001f) {
            to[band] = target[band];
        }
        moved = moved || to[band] != from[band];
    }
    peak_from = peak;
    if (moved) {
        peak = PeakGain();
    }
}

// The sum of the sizes of the impulse response of the tone at the end of the block. That of a mix of two tones is at
// most the mix of their sums, so Raise can go in a straight line between them.
float AudioTone::PeakGain() const {
    float bass = (to[0] - to[1]) * split[0];
    float treble = (to[1] - to[2]) * split[1];
    float sum = std::fabs(to[2] + bass + treble);
    while (std::fabs(bass) + std::fabs(treble) > 1e-6f) {
        bass *= 1 - split[0];
        treble *= 1 - split[1];
        sum += std::fabs(bass + treble);
    }
    // No less than all that is left of each filter. Without it, the sum would be a little too small
    if (bass != 0) {
        sum += std::fabs(bass) * (1 - split[0]) / split[0];
    }
    if (treble != 0) {
        sum += std::fabs(treble) * (1 - split[1]) / split[1];
    }
    return std::max(sum, 1.0f);
}

// The sample times the treble's factor, plus what the two filters give, each times the difference of the factors on both
// sides of it. With all three the same, the filters drop out, and at 1 the sound is left exactly as it is.
float AudioTone::Apply(float sample, int side, float along) {
    float band[BANDS];
    for (int b = 0; b < BANDS; b++) {
        band[b] = from[b] + (to[b] - from[b]) * along;
    }
    for (int filter = 0; filter < 2; filter++) {
        low[side][filter] += split[filter] * (sample - low[side][filter]);
    }
    return band[2] * sample + (band[1] - band[2]) * low[side][1] + (band[0] - band[1]) * low[side][0];
}

void AudioEngine::SetGain(float new_gain, float new_ceiling) {
    speaker_volume.ceiling = std::clamp(new_ceiling, 0.0f, 1.0f);
    speaker_volume.gain = std::clamp(new_gain, 0.0f, speaker_volume.ceiling);
}

void AudioEngine::SetHeadphones(AudioOutput* new_headphones, float new_gain, float new_ceiling) {
    headphones = new_headphones;
    if (headphones != nullptr) {  // Otherwise what plays there fades out from the volume that it has
        headphones_volume.ceiling = std::clamp(new_ceiling, 0.0f, 1.0f);
        headphones_volume.gain = std::clamp(new_gain, 0.0f, headphones_volume.ceiling);
    }
}

AudioOutput& AudioEngine::Wanted_Output() const {
    if (playing == nullptr) {
        return *output;
    }
    return headphones != nullptr && !playing->OnlyOnSpeaker() ? *headphones : speaker;
}

void AudioEngine::Play(AudioSource* source) {
    next = source;
    switching = true;
}

// The factor to fade to: that of the volume, less if what plays is fading out, unless it must be louder than that. Never
// above the ceiling
float AudioEngine::Target() const {
    const Volume& volume = Volume_Now();
    if (playing == nullptr) {
        return volume.gain;
    }
    return std::min(std::max(volume.gain * playing->Fade(), Audio_Gain(playing->MinimumVolume(), false)), volume.ceiling);
}

// Only while the sound is silent
void AudioEngine::Jump_To_Volume() {
    ceiling = Volume_Now().ceiling;
    gain = Target();
}

void AudioEngine::Switch() {
    if (playing != nullptr) {
        End();
    }
    switching = false;
    playing = std::exchange(next, nullptr);
    fade = 0;
    tone.Reset();
    if (playing != nullptr && !playing->Start()) {
        playing = nullptr;
    }
    Jump_To_Volume();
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
    const bool moves = &Wanted_Output() != output;
    if (new_rate != rate || (moves && fade == 0)) {
        if (last[0] != 0 || last[1] != 0 || residue[0] != 0 || residue[1] != 0) {
            return 0;  // Once this has died away, the rate or the output can change
        }
        if (moves) {
            fade = 0;
            output = &Wanted_Output();
            Jump_To_Volume();
        }
        if (!output->SetSampleRate(new_rate)) {
            End();
            return 0;
        }
        rate = new_rate;
        tone.SetRate(new_rate);
    }
    return playing->Read(block, BLOCK_FRAMES);
}

// Applies the tone and the volume to the frames in the block, and fills the rest of it with silence
void AudioEngine::Mix(size_t frames) {
    const float frames_per_second = static_cast<float>(rate != 0 ? rate : 48000);
    const bool leaving = switching || &Wanted_Output() != output;
    const float fade_step = (leaving ? -1.0f : 1.0f) / (FADE_SECONDS * frames_per_second);
    const float gain_step = 1 / (GAIN_SECONDS * frames_per_second);
    const float residue_step = 1 - 1 / (RESIDUE_SECONDS * frames_per_second);
    const bool mono = output->IsMono();
    const float target = Target();
    const float ceiling_target = Volume_Now().ceiling;

    tone.NextBlock(std::min(1.0f, BLOCK_FRAMES / (TONE_SECONDS * frames_per_second)));

    for (size_t i = 0; i < BLOCK_FRAMES; i++) {
        int32_t* const frame = &block[i * 2];
        if (i < frames) {
            fade = std::clamp(fade + fade_step, 0.0f, 1.0f);
            gain += (target - gain) * gain_step;
            if (std::fabs(target - gain) < INAUDIBLE) {
                gain = target;
            }
            ceiling += (ceiling_target - ceiling) * gain_step;
            if (std::fabs(ceiling_target - ceiling) < INAUDIBLE) {
                ceiling = ceiling_target;
            }

            // Turned down only as far as needed to stay under the ceiling with this tone: by nothing when the volume is
            // low, and by all that the tone can raise a peak when it is at the ceiling. So the tone never clips, and
            // every step of the volume is still heard
            const float along = static_cast<float>(i + 1) / BLOCK_FRAMES;
            const float raise = tone.Raise(along);
            float factor = fade * gain;
            if (raise > 1 && gain > 0) {
                factor *= ceiling / (ceiling + (raise - 1) * gain);
            }

            float left = static_cast<float>(frame[0]);
            float right = static_cast<float>(frame[1]);
            if (mono) {
                left = right = (left + right) / 2;
            }
            last[0] = tone.Apply(left, 0, along) * factor;
            last[1] = mono ? last[0] : tone.Apply(right, 1, along) * factor;
        } else if (i == frames) {
            residue[0] += std::exchange(last[0], 0.0f);
            residue[1] += std::exchange(last[1], 0.0f);
            fade = 0;  // If more comes later, it fades in
        }
        // The highest float below 2^31, which itself does not fit in an int32_t
        const float most = std::min(ceiling * FULL_SCALE, 2147483520.0f);
        for (int side = 0; side < 2; side++) {
            residue[side] *= residue_step;
            if (std::fabs(residue[side]) < INAUDIBLE * FULL_SCALE) {
                residue[side] = 0;
            }
            frame[side] = static_cast<int32_t>(std::clamp(last[side] + residue[side], -most, most));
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
    sounds = frames > 0 || residue[0] != 0 || residue[1] != 0;
    if (playing != nullptr && frames < BLOCK_FRAMES && playing->Finished()) {
        End();
    }
    if (!output->Write(block, BLOCK_FRAMES)) {
        if (playing != nullptr) {
            End();
        }
        last[0] = last[1] = residue[0] = residue[1] = 0;
        return false;
    }
    return true;
}
