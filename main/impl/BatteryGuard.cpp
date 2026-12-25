#include "BatteryGuard.h"

#include "BatteryGauge.h"

BatteryAdvice BatteryGuard::Check(const BatteryState& state) {
    if (state.percent == BATTERY_UNKNOWN) {
        low_readings = 0;
        return BATTERY_FINE;
    }
    if (state.volts > SHUTDOWN_VOLTS) {
        low_readings = 0;
    } else if (++low_readings >= LOW_READINGS) {
        return BATTERY_SHUT_DOWN;
    }

    if (state.percent >= CHARGED_PERCENT) {
        warned = 0;
    }
    int level = 0;
    if (state.percent <= LAST_WARNING) {
        level = LAST_WARNING;
    } else if (state.percent <= FIRST_WARNING) {
        level = FIRST_WARNING;
    }
    if (level == 0 || (warned != 0 && level >= warned)) {
        return BATTERY_FINE;
    }
    warned = level;
    return BATTERY_WARN;
}

bool Battery_TooLowToStart(float volts, bool after_shutdown) {
    if (!Battery_IsReal(volts)) {
        return false;
    }
    return after_shutdown ? volts < RESTART_VOLTS : volts <= SHUTDOWN_VOLTS;
}
