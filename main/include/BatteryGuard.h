/**
 * What to do about a battery that runs low: warn at 20% and at 10%, and shut down before it runs out.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstdint>

#include "Events.h"

// The device shuts down at this voltage, measured under load. BatteryGauge counts 3.3 V as empty, because the 3.3 V
// supply cannot keep up below that. This leaves 0.1 V for the minute by which BatteryState::volts is behind.
constexpr float SHUTDOWN_VOLTS = 3.40f;

// After such a shutdown the battery must reach this before the device starts again. A cell that rests recovers by
// some tenths of a volt without holding any more charge, and would only run for a moment.
constexpr float RESTART_VOLTS = 3.60f;

enum BatteryAdvice : uint8_t { BATTERY_FINE, BATTERY_WARN, BATTERY_SHUT_DOWN };

class BatteryGuard {
    public:
        static constexpr int FIRST_WARNING = 20;  // Percent
        static constexpr int LAST_WARNING = 10;
        // From this percentage on, the battery counts as charged, so that both warnings are given again. It is well above
        // the first warning, because the percentage can start higher after a restart without any charging.
        static constexpr int CHARGED_PERCENT = 35;
        // In a row at or below SHUTDOWN_VOLTS, so half a minute. BatteryGauge leaves out dips of a few seconds, and
        // volts is an average over about a minute, so loud sound does not shut down a battery that has something left
        static constexpr int LOW_READINGS = 6;

        // warned: what Warned returned before a restart, so that a warning is not given twice for the same discharge
        explicit BatteryGuard(int warned = 0) : warned(warned) {}

        // Call with every reading of BatteryGauge
        BatteryAdvice Check(const BatteryState& state);

        // The lowest warning given in this discharge: FIRST_WARNING, LAST_WARNING, or 0 for none
        int Warned() const { return warned; }

    private:
        int warned;
        int low_readings = 0;
};

// Whether to go straight back to sleep instead of starting. volts is measured just after power up, under little load.
// after_shutdown: the button woke the device from a shutdown. False if the voltage makes no sense, such as with the
// switch off on USB.
bool Battery_TooLowToStart(float volts, bool after_shutdown);
