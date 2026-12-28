/**
 * Turns the sound that arrives from Mika into the 44100 Hz that goes to the headphones.
 *
 * Two problems are solved here. Mika plays each song at its own sample rate. And each chip has its own crystal, so even
 * 44100 Hz on one is a little more or less on the other: without a correction, the buffer in between would run empty or
 * overflow every few minutes. So the sound is resampled, by a ratio that follows how full the buffer is.
 *
 * One task calls Write, and one other task calls Read. Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

// Both sides of one moment
struct Frame {
    int16_t left;
    int16_t right;
};

struct RetimerStatus {
    uint32_t rate;             // Hz of the sound from Mika. 0 until it is known
    uint32_t buffered;         // Frames in the buffer now
    uint32_t aim;              // Frames that it tries to keep there
    int32_t correction_ppm;    // How much faster than planned it plays now, in parts per million
    uint32_t ran_empty;        // Times that the headphones got silence because the buffer was empty
    uint32_t overflowed;       // Times that sound was thrown away because the buffer was full
};

class Retimer {
    public:
        static constexpr uint32_t OUT_RATE = 44100;
        static constexpr size_t CAPACITY = 16384;  // Frames, a power of two. 64 KB
        static constexpr uint32_t AIM_MS = 90;    // How much sound it tries to keep. Bluetooth asks for up to 61 ms at once

        // False if there is too little memory. Call once, before the rest
        bool Init();

        // Adds sound that has just arrived. now_us is when its last frame did. Never waits. Returns true if the sample
        // rate turned out to be another one than before
        bool Write(const Frame* frames, size_t count, int64_t now_us);

        // Mika's clock stopped, so the time until the next Write says nothing about the sample rate
        void ClockStopped() { counting = false; }

        // Gets the next sound for the headphones: silence if there is none. Never waits
        void Read(Frame* out, size_t count);

        // The headphones stopped asking. The next Read starts with fresh sound, and the time until then counts for nothing
        void Pause() { restart = true; }

        // From any task
        RetimerStatus Status() const;

    private:
        static constexpr size_t TAPS = 32;     // Frames that make one frame of the output
        static constexpr size_t PHASES = 64;   // Places between two frames that the filter is worked out for

        size_t Buffered() const;
        size_t Aim(uint32_t hz) const;
        void MeasureRate(size_t count, int64_t now_us);
        void SetFilter(uint32_t hz);
        void Follow();
        Frame Next() const;

        std::unique_ptr<Frame[]> ring;
        std::unique_ptr<float[]> filter;  // PHASES + 1 rows of TAPS
        std::atomic<uint32_t> written = 0;  // Counts frames for ever and wraps. Only Write changes it
        std::atomic<uint32_t> read = 0;     // The same, for Read
        std::atomic<uint32_t> rate = 0;
        std::atomic<bool> playing = false;
        std::atomic<bool> restart = false;
        std::atomic<int32_t> correction_ppm = 0;
        std::atomic<uint32_t> ran_empty = 0;
        std::atomic<uint32_t> overflowed = 0;

        // Write only
        std::atomic<bool> counting = false;
        int64_t window_start_us = 0;
        uint32_t window_frames = 0;
        uint32_t other_rate = 0;    // What the last window measured, if that is not the present rate
        bool overflowing = false;

        // Read only
        uint32_t filter_rate = 0;   // That the filter was made for
        uint32_t fraction = 0;      // Where between two frames the next one of the output is, out of 2^32
        uint64_t step = 0;          // From one frame of the output to the next, in frames of the input times 2^32
        float off_aim = 0;          // How far the buffer is from its aim, smoothed: 0.1 is 10% too full
};
