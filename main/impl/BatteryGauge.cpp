#include "BatteryGauge.h"

#include <algorithm>
#include <cmath>
#include <iterator>

// A protected cell switches itself off around 2.5 V and the charger stops at 4.2 V. With the slide
// switch off, the reading is near zero.
static constexpr float LOWEST_REAL_VOLTS = 2.5f;
static constexpr float HIGHEST_REAL_VOLTS = 4.5f;

// Each reading moves the smoothed voltage by this part of the difference, so it follows in about a minute
static constexpr float SMOOTHING = 1.0f / 12;

// How far the voltage must rise above its lowest to be charging. A rise of 0.33 V is certain: when the
// load drops, the voltage recovers by at most 0.3 V, which is 1 A through 0.3 ohm of battery and wiring.
// A healthy battery rises less than that at 2 A, so 0.20 V is enough if the voltage then keeps rising
// for 6 minutes. Accepted, to notice charging sooner: a worn battery, of about 0.3 ohm, may rarely climb
// by one point, or even more rarely by two or three, when a heavy load drops in steps. Charging at 1 A
// often rises less than 0.20 V, so the percentage stays low for a while.
static constexpr float CHARGING_RISE = 0.20f;
static constexpr float CERTAIN_RISE = 0.33f;
static constexpr float CHARGING_END_DROP = 0.04f;
static constexpr size_t RISING_MINUTES = 3;  // It must rise by RISING_VOLTS in this time, twice in a row
static constexpr float RISING_VOLTS = 0.006f;
// Close to full there is no room for such a rise. A battery that is not charging only gets here when full.
static constexpr float FULL_VOLTS = 4.15f;

// In percent per minute. The smallest battery allowed, 2000 mAh, loses 0.8 at 1 A and gains 1.7 at 2 A.
static constexpr float FALL = 0.8f;
static constexpr float FALL_UNPROVEN = 10.0f;
static constexpr float CLIMB = 1.5f;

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
    volts = WithoutWildReading(volts);
    if (volts < LOWEST_REAL_VOLTS || volts > HIGHEST_REAL_VOLTS) {
        readings = 0;
        return {volts, BATTERY_UNKNOWN};
    }

    if (readings <= std::size(recent)) {
        Restart(volts);  // Too early to recognise a wild reading, so do not build on it
    } else {
        smoothed += (volts - smoothed) * SMOOTHING;
        UpdatePercent();
    }
    return {smoothed, (int)std::lround(percent)};
}

// The middle one of the last three readings, so a single wild one is never used
float BatteryGauge::WithoutWildReading(float volts) {
    recent[readings % std::size(recent)] = volts;
    readings++;
    if (readings == 1) {
        return volts;
    }
    float high = std::max(recent[0], recent[1]);
    if (readings == 2) {
        return high;
    }
    float low = std::min(recent[0], recent[1]);
    return std::max(low, std::min(high, recent[2]));
}

void BatteryGauge::Restart(float volts) {
    smoothed = lowest = volts;
    percent = Battery_Percent(volts);
    std::fill(std::begin(highest), std::end(highest), volts);
    minute = minute_readings = raised_minutes = 0;
    unproven = true;
}

// A battery that recovers from a load settles within minutes. One that is charging keeps rising.
bool BatteryGauge::KeepsRising() const {
    float before = highest[(minute + MINUTES - RISING_MINUTES) % MINUTES];
    float long_before = highest[(minute + MINUTES - 2 * RISING_MINUTES) % MINUTES];
    return raised_minutes > 2 * RISING_MINUTES && smoothed > before + RISING_VOLTS &&
           before > long_before + RISING_VOLTS;
}

void BatteryGauge::UpdatePercent() {
    if (++minute_readings > READINGS_PER_MINUTE) {
        minute_readings = 1;
        minute = (minute + 1) % MINUTES;
        raised_minutes++;
        highest[minute] = smoothed;
    }
    highest[minute] = std::max(highest[minute], smoothed);
    float lightest_load = *std::max_element(std::begin(highest), std::end(highest));

    // While charging, `lowest` is pulled up behind the voltage, so that a small drop ends the charging
    lowest = std::max(std::min(lowest, smoothed), smoothed - CERTAIN_RISE - CHARGING_END_DROP);
    if (smoothed <= lowest + CHARGING_RISE) {
        raised_minutes = 0;
    }
    bool charging = smoothed > lowest + CERTAIN_RISE || smoothed >= FULL_VOLTS || KeepsRising();

    float up_to = Battery_Percent(smoothed);
    float down_to = Battery_Percent(lightest_load);
    if (charging && up_to > percent) {
        percent = std::min(up_to, percent + CLIMB / READINGS_PER_MINUTE);
    } else if (down_to < percent) {
        percent = std::max(down_to, percent - (unproven ? FALL_UNPROVEN : FALL) / READINGS_PER_MINUTE);
    }

    // On the charger, the voltage would by now be worth well over the percentage it started with.
    // If it is not, and the voltage is not dropping from being unplugged either, the charger has no part in it.
    bool settled = std::fabs(down_to - percent) < 2 && lightest_load - smoothed < 0.03f;
    if (readings > MINUTES * READINGS_PER_MINUTE && settled && smoothed < FULL_VOLTS) {
        unproven = false;
    }
}
