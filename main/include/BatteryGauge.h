/**
 * Turns battery voltage samples into a steady, rough percentage.
 *
 * The voltage drops under load and rises while charging, and nothing on the board tells which it is.
 * So the two values in BatteryState are filtered differently:
 *   volts    follows the battery in about a minute, load included. Use it to shut down in time, but
 *            ignore it while percent is BATTERY_UNKNOWN: with the switch off on USB it is near zero.
 *   percent  is based on the highest voltage of the last minutes, when the load was lightest, and
 *            changes no faster than a battery can. It climbs once the voltage shows that the battery is
 *            charging, which can take 10 minutes or more, and often reads high then. A worn battery may
 *            rarely climb by a point without charging. See CHARGING_RISE in BatteryGauge.cpp.
 *
 * How far percent can be off, in simulations of 2000 mAh batteries of 0.1 to 0.3 ohm, wiring included:
 *   Minutes of heavy load       Up to 16 points high.
 *   Hours of heavy load         About 20 points low at 0.15 ohm, up to 50 at 0.25 ohm or more.
 *   Charged at 2 A              Up to 25 points off, 20 minutes after unplugging. Charging at 1 A reads low.
 *   Switched on while charging  Far too high. 15 minutes after unplugging up to 16 points, or 26 at 0.3 ohm.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>

#include "Events.h"

// How full a lithium cell is while it powers the device, 0 to 100
float Battery_Percent(float volts);

// False if a battery cannot have this voltage, so the reading says nothing about it
bool Battery_IsReal(float volts);

class BatteryGauge {
    public:
        static constexpr uint32_t SAMPLE_PERIOD_MS = 100;
        static constexpr size_t SAMPLES_PER_READING = 50;  // A reading every 5 seconds

        // Call every SAMPLE_PERIOD_MS. True when these samples completed a reading, which is then in `state`.
        bool AddSample(float volts, BatteryState* state);

    private:
        static constexpr size_t READINGS_PER_MINUTE = 60000 / (SAMPLE_PERIOD_MS * SAMPLES_PER_READING);
        static constexpr size_t MINUTES = 10;

        BatteryState AddReading(float volts);
        float WithoutWildReading(float volts);
        void Restart(float volts);
        bool KeepsRising() const;
        void UpdatePercent();

        float samples[SAMPLES_PER_READING] = {};
        size_t sample_count = 0;

        float recent[3] = {};
        size_t readings = 0;  // Since the voltage last made no sense

        float smoothed = 0;
        float percent = 0;
        float highest[MINUTES] = {};  // The highest smoothed voltage of each of the last minutes
        size_t minute = 0;
        size_t minute_readings = 0;
        size_t raised_minutes = 0;  // Since the voltage rose enough that it may be charging
        float lowest = 0;       // The lowest smoothed voltage since it last charged
        bool unproven = false;  // Started a while ago, perhaps on the charger, so percent may be far too high
};
