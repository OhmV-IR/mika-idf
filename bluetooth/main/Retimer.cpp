#include "Retimer.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <new>
#include <numbers>

static_assert((Retimer::CAPACITY & (Retimer::CAPACITY - 1)) == 0, "So that the counters may wrap");

// The rates that music files and radio stations have
static constexpr uint32_t RATES[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000};
static constexpr float RATE_TOLERANCE = 0.02f;     // 44100 and 48000 are 9% apart
static constexpr int64_t WINDOW_US = 100 * 1000;   // To measure the rate over
static constexpr int64_t LONGEST_GAP_US = 60 * 1000;  // Between two writes, or the clock had stopped

// The correction is off_aim times GAIN. With the buffer at AIM_MS, that brings it back in about 10 seconds. Two crystals
// that differ by 100 ppm then only move it by 1%. The most is a twentieth of a semitone, which nobody hears
static constexpr float GAIN = 0.01f;
static constexpr float MOST_CORRECTION = 0.003f;
static constexpr float SMOOTHING_SECONDS = 3.0f;   // Because sound arrives and leaves in pieces

bool Retimer::Init() {
    ring.reset(new (std::nothrow) Frame[CAPACITY]());
    filter.reset(new (std::nothrow) float[(PHASES + 1) * TAPS]());
    return ring != nullptr && filter != nullptr;
}

size_t Retimer::Buffered() const {
    return written.load(std::memory_order_acquire) - read.load(std::memory_order_acquire);
}

size_t Retimer::Aim(uint32_t hz) const {
    return std::min<size_t>(hz * AIM_MS / 1000, CAPACITY / 2);
}

RetimerStatus Retimer::Status() const {
    const uint32_t hz = rate;
    return {hz, static_cast<uint32_t>(Buffered()), static_cast<uint32_t>(Aim(hz)), correction_ppm, ran_empty, overflowed};
}

// ---- What arrives ----

void Retimer::MeasureRate(size_t count, int64_t now_us) {
    if (!counting || now_us - window_start_us > WINDOW_US + LONGEST_GAP_US) {
        counting = true;
        window_start_us = now_us;
        window_frames = 0;
        return;
    }
    window_frames += count;
    const int64_t took_us = now_us - window_start_us;
    if (took_us < WINDOW_US) {
        return;
    }
    const float measured = static_cast<float>(window_frames) * 1e6f / static_cast<float>(took_us);
    window_start_us = now_us;
    window_frames = 0;

    const auto* const found = std::find_if(std::begin(RATES), std::end(RATES), [&](uint32_t hz) {
        return std::fabs(measured - static_cast<float>(hz)) < RATE_TOLERANCE * static_cast<float>(hz);
    });
    if (found == std::end(RATES) || *found == rate) {
        other_rate = 0;  // A window in which the rate changed gives something in between
        return;
    }
    // Twice in a row, unless nothing is known yet
    if (rate == 0 || other_rate == *found) {
        rate = *found;
        other_rate = 0;
    } else {
        other_rate = *found;
    }
}

bool Retimer::Write(const Frame* frames, size_t count, int64_t now_us) {
    const uint32_t rate_before = rate;
    MeasureRate(count, now_us);

    const uint32_t at = written.load(std::memory_order_relaxed);
    const size_t room = CAPACITY - Buffered();
    const size_t fits = std::min(count, room);
    for (size_t i = 0; i < fits; i++) {
        ring[(at + i) % CAPACITY] = frames[i];
    }
    written.store(at + fits, std::memory_order_release);

    // While nobody listens, the buffer is always full
    const bool lost = fits < count && playing && !restart;
    if (lost && !overflowing) {
        overflowed++;
    }
    overflowing = lost;
    return rate != rate_before;
}

// ---- What leaves ----

// A low-pass filter (a sinc with a Kaiser window), worked out for PHASES places between two frames. It keeps out what
// is too high for the slower of the two rates
void Retimer::SetFilter(uint32_t hz) {
    static constexpr float BETA = 6.0f;
    static constexpr float HALF = TAPS / 2.0f;
    const auto bessel = [](float x) {
        float sum = 1;
        float term = 1;
        for (int k = 1; k < 20; k++) {
            term *= (x / 2 / static_cast<float>(k)) * (x / 2 / static_cast<float>(k));
            sum += term;
        }
        return sum;
    };
    const float slowest = std::min(1.0f, static_cast<float>(OUT_RATE) / static_cast<float>(hz));
    const float cutoff = 0.92f * slowest;  // 1 is half the sample rate of the input
    for (size_t phase = 0; phase <= PHASES; phase++) {
        float* const row = &filter[phase * TAPS];
        float sum = 0;
        for (size_t tap = 0; tap < TAPS; tap++) {
            // From this frame to the place of the output, which is between the two in the middle
            const float away = static_cast<float>(tap) - (HALF - 1) - static_cast<float>(phase) / PHASES;
            const float x = std::numbers::pi_v<float> * cutoff * away;
            const float sinc = std::fabs(x) < 1e-6f ? 1.0f : std::sin(x) / x;
            const float edge = 1 - (away / HALF) * (away / HALF);
            row[tap] = edge <= 0 ? 0.0f : sinc * bessel(BETA * std::sqrt(edge));
            sum += row[tap];
        }
        for (size_t tap = 0; tap < TAPS; tap++) {
            row[tap] /= sum;  // So that every place is as loud
        }
    }
    filter_rate = hz;
}

// Plays a little faster while there is too much in the buffer, and slower while there is too little
void Retimer::Follow() {
    // Read is called for each 128 frames
    static constexpr float SMOOTHING = 128.0f / (SMOOTHING_SECONDS * OUT_RATE);
    const float aim = static_cast<float>(Aim(filter_rate));
    off_aim += ((static_cast<float>(Buffered()) - aim) / aim - off_aim) * SMOOTHING;
    const float correction = std::clamp(off_aim * GAIN, -MOST_CORRECTION, MOST_CORRECTION);
    const uint64_t exact = (static_cast<uint64_t>(filter_rate) << 32) / OUT_RATE;
    step = exact + static_cast<int64_t>(static_cast<float>(exact) * correction);
    correction_ppm = static_cast<int32_t>(correction * 1e6f);
}

Frame Retimer::Next() const {
    static constexpr uint32_t PHASE_SIZE = (uint64_t{1} << 32) / PHASES;
    const float* const row = &filter[fraction / PHASE_SIZE * TAPS];
    const float* const next_row = row + TAPS;
    const float part = static_cast<float>(fraction % PHASE_SIZE) / static_cast<float>(PHASE_SIZE);
    const uint32_t from = read.load(std::memory_order_relaxed);
    float left = 0;
    float right = 0;
    for (size_t tap = 0; tap < TAPS; tap++) {
        const float factor = row[tap] + (next_row[tap] - row[tap]) * part;
        const Frame& frame = ring[(from + tap) % CAPACITY];
        left += factor * static_cast<float>(frame.left);
        right += factor * static_cast<float>(frame.right);
    }
    const auto to_sample = [](float value) {
        return static_cast<int16_t>(std::lrintf(std::clamp(value, -32768.0f, 32767.0f)));
    };
    return {to_sample(left), to_sample(right)};
}

void Retimer::Read(Frame* out, size_t count) {
    if (restart.exchange(false)) {
        playing = false;
        read.store(written.load(std::memory_order_acquire), std::memory_order_release);  // A full buffer keeps the oldest
    }
    const uint32_t hz = rate;
    if (hz != filter_rate && hz != 0) {
        SetFilter(hz);
        off_aim = 0;
    }
    if (!playing) {
        const size_t buffered = Buffered();
        if (hz == 0 || buffered < Aim(hz)) {
            std::fill_n(out, count, Frame{});
            return;
        }
        read.fetch_add(buffered - Aim(hz), std::memory_order_release);  // The oldest is no use any more
        off_aim = 0;
        playing = true;
    }
    Follow();
    for (size_t i = 0; i < count; i++) {
        const uint64_t place = fraction + step;
        const auto frames_on = static_cast<uint32_t>(place >> 32);
        if (Buffered() < TAPS + frames_on) {
            ran_empty++;
            playing = false;  // Collects sound again before it goes on, instead of stuttering
            std::fill_n(out + i, count - i, Frame{});
            return;
        }
        out[i] = Next();
        fraction = static_cast<uint32_t>(place);
        read.fetch_add(frames_on, std::memory_order_release);
    }
}
