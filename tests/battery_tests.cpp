// Tests for the battery percentage. See CMakeLists.txt for how to run them.
#include "BatteryGauge.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static constexpr int SAMPLES = (int)BatteryGauge::SAMPLES_PER_READING;
static constexpr int READINGS_PER_MINUTE = 60000 / (SAMPLES * (int)BatteryGauge::SAMPLE_PERIOD_MS);

// Feeds the same voltage for a number of readings and returns the last one
static BatteryState Feed(BatteryGauge& gauge, float volts, int readings = 1) {
    BatteryState state = {};
    for (int i = 0; i < readings * SAMPLES; i++) {
        bool ready = gauge.AddSample(volts, &state);
        CHECK(ready == (i % SAMPLES == SAMPLES - 1));
    }
    return state;
}

static void Curve_is_like_a_lithium_cell() {
    CHECK(Battery_Percent(4.2f) == 100);
    CHECK(Battery_Percent(3.0f) == 0);
    CHECK(std::fabs(Battery_Percent(3.79f) - 50) < 0.1f);

    float previous = 0;
    for (int mv = 3300; mv <= 4120; mv++) {
        float percent = Battery_Percent((float)mv / 1000);
        CHECK(percent >= previous && percent - previous < 1);
        previous = percent;
    }
    CHECK(std::fabs(previous - 100) < 0.1f);

    // Not a straight line: 0.1 V is worth much more in the middle than near empty
    CHECK(Battery_Percent(3.80f) - Battery_Percent(3.70f) > 4 * (Battery_Percent(3.50f) - Battery_Percent(3.40f)));
}

static void Steady_voltage_gives_a_steady_percentage() {
    BatteryGauge gauge;
    for (int i = 0; i < 100; i++) {
        BatteryState state = Feed(gauge, 3.79f);
        CHECK(std::fabs(state.volts - 3.79f) < 0.001f && state.percent == 50);
    }
}

static void Bass_and_failed_samples_do_not_matter() {
    BatteryGauge gauge;
    Feed(gauge, 3.79f);
    BatteryState state = {};
    for (int i = 0; i < 20 * SAMPLES; i++) {
        float volts = i % 5 < 2 ? 3.45f : 3.79f;  // Two beats per second
        if (i % 17 == 0) {
            volts = 0;  // What the driver returns when a sample fails
        }
        gauge.AddSample(volts, &state);
        CHECK(i < SAMPLES || state.percent == 50);
    }
}

static void Short_dip_is_smoothed() {
    BatteryGauge gauge;
    Feed(gauge, 3.79f);
    CHECK(Feed(gauge, 3.60f).percent >= 44);  // On the curve, 3.6 V is 8%
}

static void Whole_discharge_never_climbs_or_jumps() {
    BatteryGauge gauge;
    srand(1);
    int previous = 100, climbs = 0, biggest_step = 0;
    double biggest_error = 0;
    double charge = 100;
    // 2000 mAh with 0.15 ohm of resistance, playing loud and quiet music and pausing for minutes at a time
    for (int reading = 0; charge > 0; reading++) {
        static const double AMPS[] = {0.15, 0.5, 0.25, 0.6};
        double average = AMPS[reading / (4 * READINGS_PER_MINUTE) % 4];
        charge -= average * SAMPLES * BatteryGauge::SAMPLE_PERIOD_MS / 1000 / 3600 / 2.0 * 100;

        // The resting voltage of this cell, by looking up the curve backwards
        double rest = 3.3;
        while (rest < 4.12 && Battery_Percent((float)rest) < charge) {
            rest += 0.001;
        }
        rest += 0.05;

        BatteryState state = {};
        for (int i = 0; i < SAMPLES; i++) {
            double amps = average * (0.5 + (double)rand() / RAND_MAX);
            double noise = 0.02 * ((double)rand() / RAND_MAX - 0.5);
            gauge.AddSample((float)(rest - 0.15 * amps + noise), &state);
        }
        climbs += state.percent > previous;
        biggest_step = std::max(biggest_step, previous - state.percent);
        biggest_error = std::max(biggest_error, std::fabs(state.percent - charge));
        previous = state.percent;
    }
    printf("  biggest step %d%%, biggest error %.0f%%, ends at %d%%\n", biggest_step, biggest_error, previous);
    CHECK(climbs == 0);
    CHECK(biggest_step <= 2);
    CHECK(biggest_error <= 15);
    CHECK(previous <= 3);
}

static void Charging_raises_it_and_unplugging_lowers_it() {
    BatteryGauge gauge;
    CHECK(Feed(gauge, 3.75f).percent == 40);

    int previous = 40;
    for (float volts = 4.0f; volts < 4.2f; volts += 0.001f) {
        int percent = Feed(gauge, volts).percent;
        CHECK(percent >= previous);
        previous = percent;
    }
    CHECK(previous == 100);

    // A charger pulled out half way: down to the real value, and no more climbing after that
    CHECK(Feed(gauge, 3.82f, 10 * READINGS_PER_MINUTE).percent == 60);
    CHECK(Feed(gauge, 3.75f, 10 * READINGS_PER_MINUTE).percent == 40);
    CHECK(Feed(gauge, 3.82f, 10 * READINGS_PER_MINUTE).percent == 40);
}

static void Nonsense_is_unknown() {
    BatteryGauge gauge;
    CHECK(Feed(gauge, 0.02f).percent == BATTERY_UNKNOWN);  // Started with the switch off
    CHECK(Feed(gauge, 3.79f).percent == 50);               // Switched on
    BatteryState off = Feed(gauge, 0.02f);
    CHECK(off.percent == BATTERY_UNKNOWN && off.volts == 0.02f);
    CHECK(Feed(gauge, 3.97f).percent == 80);  // The battery may have been swapped, so nothing is remembered
    CHECK(Feed(gauge, 6.0f).percent == BATTERY_UNKNOWN);
    CHECK(Feed(gauge, NAN).percent == BATTERY_UNKNOWN);
    CHECK(Feed(gauge, 3.2f).percent == 0);  // Empty is not unknown
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Curve_is_like_a_lithium_cell);
    RUN(Steady_voltage_gives_a_steady_percentage);
    RUN(Bass_and_failed_samples_do_not_matter);
    RUN(Short_dip_is_smoothed);
    RUN(Whole_discharge_never_climbs_or_jumps);
    RUN(Charging_raises_it_and_unplugging_lowers_it);
    RUN(Nonsense_is_unknown);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
