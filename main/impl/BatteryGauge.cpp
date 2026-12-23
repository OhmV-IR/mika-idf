#include "BatteryGauge.h"

#include <algorithm>
#include <cmath>

// A protected cell switches itself off around 2.5 V and the charger stops at 4.2 V. With the slide
// switch off, the reading is near zero.
static constexpr float LOWEST_REAL_VOLTS = 2.5f;
static constexpr float HIGHEST_REAL_VOLTS = 4.5f;

// Each reading moves the smoothed voltage by this part of the difference, so it follows in about a minute
static constexpr float SMOOTHING = 1.0f / 12;

// When the load drops, such as when music stops, the battery recovers by less than CHARGING_RISE.
// A bigger rise means it is being charged, until the voltage has dropped by CHARGING_END_DROP.
// So plugging in a battery that is already above about 4.08 V does not raise the percentage.
static constexpr float CHARGING_RISE = 0.12f;
static constexpr float CHARGING_END_DROP = 0.05f;

struct CurvePoint {
    float volts;
    float percent;
};

// A typical 3.7 V lithium cell, about 0.05 V below its resting voltage because the device is drawing
// current. It ends at 3.3 V, below which the 3.3 V supply can no longer keep up.
static constexpr CurvePoint CURVE[] = {
    {3.30f, 0},  {3.56f, 5},  {3.64f, 10}, {3.68f, 20}, {3.72f, 30}, {3.75f, 40},
    {3.79f, 50}, {3.82f, 60}, {3.90f, 70}, {3.97f, 80}, {4.06f, 90}, {4.12f, 100},
};

float Battery_Percent(float volts) {
    const CurvePoint* previous = nullptr;
    for (const CurvePoint& point : CURVE) {
        if (volts <= point.volts) {
            if (previous == nullptr) {
                return 0;
            }
            return previous->percent + (volts - previous->volts) / (point.volts - previous->volts) *
                                           (point.percent - previous->percent);
        }
        previous = &point;
    }
    return 100;
}

bool BatteryGauge::AddSample(float volts, BatteryState* state) {
    samples[sample_count++] = volts;
    if (sample_count < SAMPLES_PER_READING) {
        return false;
    }
    sample_count = 0;

    // The median ignores short dips from bass and the odd failed sample
    float* middle = samples + SAMPLES_PER_READING / 2;
    std::nth_element(samples, middle, samples + SAMPLES_PER_READING);
    *state = AddReading(*middle);
    return true;
}

BatteryState BatteryGauge::AddReading(float volts) {
    if (!(volts >= LOWEST_REAL_VOLTS && volts <= HIGHEST_REAL_VOLTS)) {
        known = false;
        return {volts, BATTERY_UNKNOWN};
    }

    if (!known) {
        known = true;
        rising = false;
        smoothed = level = volts;
    } else {
        smoothed += (volts - smoothed) * SMOOTHING;
    }

    if (!rising && smoothed >= level + CHARGING_RISE) {
        rising = true;
        peak = smoothed;
    }
    if (rising) {
        peak = std::max(peak, smoothed);
        rising = smoothed > peak - CHARGING_END_DROP;
    }
    level = rising ? smoothed : std::min(level, smoothed);
    return {smoothed, (int)std::lround(Battery_Percent(level))};
}
