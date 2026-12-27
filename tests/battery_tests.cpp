// Tests for the battery percentage. See CMakeLists.txt for how to run them.
#include "BatteryGauge.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// The same numbers on every PC. RUN starts them again for each test, so that tests do not affect each other.
static std::mt19937 s_random;

static double Random(double from, double to) {
    return from + (to - from) * s_random() / 4294967296.0;
}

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

static void One_wild_reading_is_ignored() {
    for (float wild : {0.0f, 2.6f, 3.3f, 4.4f, 9.0f}) {
        BatteryGauge gauge;
        Feed(gauge, 3.79f, 5);
        for (int i = 0; i < 400; i++) {
            BatteryState state = Feed(gauge, i % 100 == 0 ? wild : 3.79f);
            CHECK(state.percent == 50 && std::fabs(state.volts - 3.79f) < 0.001f);
        }
    }
    // Also when it is the very first one
    BatteryGauge gauge;
    Feed(gauge, 2.6f);
    CHECK(Feed(gauge, 3.79f, 3).percent == 50);
}

static void Volts_follow_in_time_to_shut_down() {
    BatteryGauge gauge;
    Feed(gauge, 3.6f, 20 * READINGS_PER_MINUTE);
    CHECK(Feed(gauge, 3.2f, 2 * READINGS_PER_MINUTE).volts < 3.27f);
}

// A 2000 mAh battery with some resistance, and the 2 A charger. Its curve is the gauge's own, so these
// tests show what load and charging do to the percentage, not how well the curve fits a real battery.
class Device {
    public:
        Device(double charge, double ohm) : charge(charge), ohm(ohm) {}

        double charge;  // The true percentage
        BatteryGauge gauge;
        BatteryState state = {};
        int climbs = 0;      // Number of times the percentage went up
        int climbed = 0;     // The most it rose above its lowest value
        int max_change = 0;  // In one reading
        double max_low = 0, max_high = 0;  // How far the percentage was below and above the true one

        void Run(double minutes, double load_amps, bool charger = false) {
            for (int reading = 0; reading < minutes * READINGS_PER_MINUTE && charge > 0; reading++) {
                double rest = Rest();
                double amps = -load_amps;
                if (charger) {
                    amps = std::min(2.0, (4.2 - rest) / ohm) - load_amps;
                }
                charge = std::min(100.0, charge + amps / 2.0 * 100 / 60 / READINGS_PER_MINUTE);
                int before = readings++ > 3 ? state.percent : -1;
                for (int i = 0; i < SAMPLES; i++) {
                    double noise = Random(-0.01, 0.01);
                    double bass = charger ? 1 : Random(0.5, 1.5);
                    gauge.AddSample((float)(rest + amps * bass * ohm + noise), &state);
                }
                if (before >= 0) {
                    climbs += state.percent > before;
                    lowest = climbs == 0 ? state.percent : std::min(lowest, state.percent);
                    climbed = std::max(climbed, state.percent - lowest);
                    max_change = std::max(max_change, std::abs(state.percent - before));
                    max_low = std::max(max_low, charge - state.percent);
                    max_high = std::max(max_high, state.percent - charge);
                }
            }
        }

        // The error now, negative when the percentage is too low
        double Error() const { return state.percent - charge; }

    private:
        double Rest() const {
            double low = 3.3, high = 4.12;
            while (high - low > 0.0001) {
                double middle = (low + high) / 2;
                (Battery_Percent((float)middle) < charge ? low : high) = middle;
            }
            return low + 0.05;
        }

        double ohm;
        int readings = 0;
        int lowest = 0;
};

static constexpr double QUIET = 0.15;  // Amps
static constexpr double OHMS[] = {0.1, 0.15, 0.2, 0.25, 0.3};

static void Minutes_of_heavy_load_neither_stick_nor_climb() {
    double low = 0, high = 0, lasting = 0;
    for (double ohm : OHMS) {
        for (double amps : {0.3, 0.6, 0.8, 1.0}) {
            for (double charge : {100, 90, 75, 60, 51, 35, 20, 12}) {
                Device device(charge, ohm);
                device.Run(15, QUIET);
                double before = device.Error();
                device.Run(5, amps);
                device.Run(20, QUIET);
                low = std::max(low, before - device.Error());
                device.Run(40, QUIET);
                lasting = std::max(lasting, -device.Error());
                CHECK(device.climbs == 0);
                CHECK(device.max_change <= 1);
                CHECK(device.max_low <= 2);
                high = std::max(high, device.max_high);
            }
        }
    }
    printf("  up to %.0f points high; 20 minutes later up to %.0f lower than before; an hour later %.0f below the truth\n",
           high, low, lasting);
    CHECK(high <= 18);  // Mostly from the curve, which expects more than the quiet load
    CHECK(low <= 10);
}

static void An_hour_of_heavy_load() {
    double low = 0;
    for (double ohm : OHMS) {
        for (double amps : {0.3, 0.5, 0.8}) {
            Device device(90, ohm);
            device.Run(15, QUIET);
            device.Run(60, amps);
            device.Run(30, QUIET);
            CHECK(device.climbs == 0);
            low = std::max(low, device.max_low);
        }
    }
    printf("  up to %.0f points low\n", low);
    CHECK(low <= 18);
}

// The percentage must keep up with the fastest discharge
static void Constant_heavy_load_reaches_zero_in_time() {
    for (double ohm : OHMS) {
        Device device(100, ohm);
        device.Run(1000, 1.0);
        CHECK(device.charge <= 0 && device.state.percent <= 18);
        CHECK(device.climbs == 0);
        printf("  %.2f ohm: %d%% when empty\n", ohm, device.state.percent);
    }
}

// Random load of 0.1 to 1 A that lasts up to 30 minutes at a time, so it can stay heavy for hours.
// The error is then large with a high resistance, but the percentage must still not climb or jump.
static void Whole_discharge_hardly_climbs_and_never_jumps() {
    for (double ohm : OHMS) {
        double low = 0, high = 0;
        int last = 0;
        for (int run = 0; run < 20; run++) {
            Device device(100, ohm);
            device.Run(15, QUIET);
            while (device.charge > 0) {
                device.Run(std::floor(Random(1, 31)), Random(0.1, 1));
            }
            CHECK(device.climbed <= (ohm < 0.3 ? 0 : 1));  // One point is accepted for a worn battery
            CHECK(device.max_change <= 1);
            low = std::max(low, device.max_low);
            high = std::max(high, device.max_high);
            last = std::max(last, device.state.percent);
        }
        printf("  %.2f ohm: up to %.0f points low, %.0f high, %d%% when empty\n", ohm, low, high, last);
        CHECK(low <= (ohm <= 0.15 ? 25 : 55));
        CHECK(high <= 22);
        CHECK(last <= 18);
    }
}

static void Charging_climbs_to_full_and_unplugging_does_not_climb() {
    for (double ohm : OHMS) {
        int longest_wait = 0;
        double high = 0;
        for (double charge : {5, 20, 40, 60, 80, 93}) {
            Device device(charge, ohm);
            device.Run(20, QUIET);
            int start = device.state.percent, wait = 0;
            for (; device.state.percent <= start && wait < 60; wait++) {
                device.Run(1, QUIET, true);
            }
            longest_wait = std::max(longest_wait, wait);
            device.max_high = 0;
            device.Run(30, QUIET, true);
            high = std::max(high, device.max_high);

            Device unplugged = device;
            unplugged.Run(1, 0.8);
            unplugged.climbs = 0;  // The averaged voltage may still be catching up in the first minute
            unplugged.Run(5, 0.8);
            unplugged.Run(60, QUIET);
            CHECK(unplugged.climbs == 0);
            CHECK(std::fabs(unplugged.Error()) <= 12);

            device.Run(240, QUIET, true);
            CHECK(device.state.percent == 100);
        }
        printf("  %.2f ohm: climbs within %d minutes of plugging in, up to %.0f points high\n", ohm, longest_wait, high);
        CHECK(longest_wait <= (ohm < 0.15 ? 30 : 10));
        CHECK(high <= 25);
    }
}

// Unplugged at any moment, also before the percentage started to climb
static void Partial_charge_is_close_after_unplugging() {
    for (bool music : {false, true}) {
        for (double ohm : {0.08, 0.1, 0.12, 0.15, 0.2, 0.25, 0.3}) {
            double low = 0, high = 0;
            for (double charge : {5, 15, 30, 50, 70, 85}) {
                for (int minutes : {1, 3, 5, 8, 15, 30, 60}) {
                    Device device(charge, ohm);
                    device.Run(20, QUIET);
                    for (int minute = 0; minute < minutes; minute++) {
                        device.Run(1, music ? Random(0.15, 0.6) : QUIET, true);
                    }
                    device.Run(2, QUIET);
                    device.climbs = 0;  // Close to full, catching up takes a little longer
                    device.Run(18, QUIET);
                    CHECK(device.climbs == 0);
                    low = std::max(low, -device.Error());
                    high = std::max(high, device.Error());
                }
            }
            printf("  %.2f ohm%s: 20 minutes later up to %.0f points low, %.0f high\n", ohm, music ? " with music" : "",
                   low, high);
            CHECK(low <= (music ? 30 : 12));
            CHECK(high <= (ohm <= 0.15 ? 18 : 30));
        }
    }
}

// The voltage is all it knows then, so it starts too high
static void Start_on_the_charger_is_corrected_after_unplugging() {
    for (double ohm : OHMS) {
        for (double charge : {5, 40, 70}) {
            Device device(charge, ohm);
            device.Run(5, QUIET, true);
            device.Run(1, QUIET);
            device.climbs = 0;  // As above
            device.Run(20, QUIET);
            CHECK(device.climbs == 0);
            CHECK(std::fabs(device.Error()) <= 15);
        }
    }
}

// Unlike above, it charges for long enough to look settled.
static void Long_start_on_the_charger_is_corrected_after_unplugging() {
    for (double ohm : {0.1, 0.12, 0.15, 0.2, 0.25, 0.3}) {
        double before = 0, after = 0;
        for (double charge : {5, 15, 30, 45, 60, 75}) {
            for (int minutes : {10, 12, 15, 20, 30}) {
                Device device(charge, ohm);
                device.Run(minutes, QUIET, true);
                before = std::max(before, device.Error());
                device.Run(15, QUIET);
                after = std::max(after, device.Error());
            }
        }
        printf("  %.2f ohm: up to %.0f points high, %.0f after 15 minutes\n", ohm, before, after);
        CHECK(after <= (ohm <= 0.2 ? 18 : 30));
    }
}

static void Nonsense_is_unknown() {
    BatteryGauge gauge;
    CHECK(Feed(gauge, 0.02f).percent == BATTERY_UNKNOWN);  // Started with the switch off
    CHECK(Feed(gauge, 3.79f, 5).percent == 50);            // Switched on
    BatteryState off = Feed(gauge, 0.02f, 2);
    CHECK(off.percent == BATTERY_UNKNOWN && off.volts == 0.02f);
    CHECK(Feed(gauge, 3.97f).percent == 80);  // The battery may have been swapped, so nothing is remembered
    CHECK(Feed(gauge, 6.0f, 2).percent == BATTERY_UNKNOWN);
    CHECK(Feed(gauge, 3.2f).percent == 0);  // Empty is not unknown
}

int main() {
#define RUN(test) (printf("%s\n", #test), s_random.seed(1), test())
    RUN(Curve_is_like_a_lithium_cell);
    RUN(Steady_voltage_gives_a_steady_percentage);
    RUN(Bass_and_failed_samples_do_not_matter);
    RUN(One_wild_reading_is_ignored);
    RUN(Volts_follow_in_time_to_shut_down);
    RUN(Minutes_of_heavy_load_neither_stick_nor_climb);
    RUN(An_hour_of_heavy_load);
    RUN(Constant_heavy_load_reaches_zero_in_time);
    RUN(Whole_discharge_hardly_climbs_and_never_jumps);
    RUN(Charging_climbs_to_full_and_unplugging_does_not_climb);
    RUN(Partial_charge_is_close_after_unplugging);
    RUN(Start_on_the_charger_is_corrected_after_unplugging);
    RUN(Long_start_on_the_charger_is_corrected_after_unplugging);
    RUN(Nonsense_is_unknown);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
