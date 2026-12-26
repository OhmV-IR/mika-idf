#include "PowerService.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

#include "BatteryGauge.h"
#include "BatteryGuard.h"
#include "Events.h"
#include "PowerBoard.h"
#include "Services.h"
#include "Settings.h"
#include "UiTask.h"

static constexpr uint32_t GOODBYE_MS = 5000;  // How long the screen says goodbye
static constexpr uint32_t UI_PERIOD_MS = 5;

// For the voltage at the start, before the gauge has a reading
static constexpr int START_SAMPLES = 9;
static constexpr uint32_t START_PERIOD_MS = 20;

static BatteryGauge s_gauge;
static BatteryGuard s_guard;

static void Publish_Low_Battery(int percent, bool shutting_down) {
    static uint32_t number = 0;
    Event event = {EVENT_LOW_BATTERY, {}};
    event.low_battery = {++number, (uint8_t)percent, shutting_down};
    Events_Publish(event);
}

// The one place where a shutdown stops the sound
static void Stop_Audio() {
    // The audio service is not here yet (ticket 1202). Call its Audio_Stop() here. It only asks for a fade out, and the
    // SD card is closed GOODBYE_MS later, by when a file that was playing is closed
}

static void Save_Settings() {
    if (!Settings_Save()) {
        printf("Power: the settings could not be saved\n");
    }
}

// Never returns. `wait` passes the time in which the screen says goodbye
static void Shut_Down(int percent, void (*wait)(uint32_t ms)) {
    printf("Power: the battery is empty, shutting down\n");
    Publish_Low_Battery(percent, true);
    Save_Settings();  // First, in case the power does not last
    Stop_Audio();
    wait(GOODBYE_MS);
    Save_Settings();  // In case something changed meanwhile
    PowerBoard_CloseSdCard();
    PowerBoard_DeepSleep();
}

// Keeps the screen going while the UI task is here and not in loop()
static void Run_Ui(uint32_t ms) {
    for (uint32_t passed = 0; passed < ms; passed += UI_PERIOD_MS) {
        Ui_Loop();
        PowerBoard_Wait(UI_PERIOD_MS);
    }
}

static void Check_Battery(const BatteryState& state) {
    const BatteryAdvice advice = s_guard.Check(state);
    SETTING_BATTERY_WARNED.Set(s_guard.Warned());
    if (advice == BATTERY_WARN) {
        printf("Power: the battery is low, %d%%\n", state.percent);
        Publish_Low_Battery(state.percent, false);
    } else if (advice == BATTERY_SHUT_DOWN) {
        // The percentage can be behind the voltage, and "empty" next to a higher number looks wrong
        Shut_Down(std::min(state.percent, (int)std::lround(Battery_Percent(state.volts))), PowerBoard_Wait);
    }
}

static void Power_Run() {
    while (true) {
        Event event = {EVENT_BATTERY, {}};
        if (s_gauge.AddSample(PowerBoard_BatteryVolts(), &event.battery)) {
            Events_Publish(event);
            Check_Battery(event.battery);
        }
        PowerBoard_Wait(BatteryGauge::SAMPLE_PERIOD_MS);
    }
}

// The middle one of a few samples, so that a failed one does not matter
static float Volts_At_Start() {
    float samples[START_SAMPLES];
    for (float& sample : samples) {
        sample = PowerBoard_BatteryVolts();
        PowerBoard_Wait(START_PERIOD_MS);
    }
    std::nth_element(std::begin(samples), samples + START_SAMPLES / 2, std::end(samples));
    return samples[START_SAMPLES / 2];
}

bool Power_Start() {
    PowerBoard_Init();
    s_gauge = BatteryGauge();
    s_guard = BatteryGuard(SETTING_BATTERY_WARNED.Get());
    const float volts = Volts_At_Start();
    if (Battery_TooLowToStart(volts, PowerBoard_WokeByButton())) {
        Shut_Down((int)std::lround(Battery_Percent(volts)), Run_Ui);
    }
    return Service_StartTask("Power", Power_Run);
}
