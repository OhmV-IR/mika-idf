/**
 * Turns battery voltage samples into a steady, rough percentage.
 *
 * Nothing on the board tells whether it is charging, and charging raises the voltage, so the
 * percentage reads high then. See BatteryGauge.cpp for how it tells charging from a quiet moment.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>

#include "Events.h"

// How full a lithium cell is while it powers the device, 0 to 100
float Battery_Percent(float volts);

class BatteryGauge {
    public:
        static constexpr uint32_t SAMPLE_PERIOD_MS = 100;
        static constexpr size_t SAMPLES_PER_READING = 50;  // A reading every 5 seconds

        // Call every SAMPLE_PERIOD_MS. True when these samples completed a reading, which is then in `state`.
        bool AddSample(float volts, BatteryState* state);

    private:
        BatteryState AddReading(float volts);

        float samples[SAMPLES_PER_READING] = {};
        size_t sample_count = 0;

        bool known = false;
        bool rising = false;  // Probably charging
        float smoothed = 0;
        float level = 0;      // The voltage that the percentage is based on
        float peak = 0;       // Highest smoothed voltage since it started rising
};
