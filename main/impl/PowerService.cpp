#include "PowerService.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

#include "AudioFile.h"
#include "AudioService.h"
#include "BatteryGauge.h"
#include "BatteryGuard.h"
#include "CoverService.h"
#include "Events.h"
#include "LibraryService.h"
#include "PlayerService.h"
#include "PowerBoard.h"
#include "Services.h"
#include "Settings.h"
#include "SystemService.h"
#include "UiTask.h"
#include "UploadService.h"

static constexpr uint32_t GOODBYE_MS = 5000;  // How long the screen says goodbye
static constexpr uint32_t UI_PERIOD_MS = 5;

#if CONFIG_MIKA_MUSIC
// How much longer than that it waits for the SD card to be let go. An upload can take about 10 seconds to stop
static constexpr uint32_t CARD_WAIT_MS = 10000;
static constexpr uint32_t CARD_POLL_MS = 100;
#endif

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

#if FEATURE_SOUND
// The one place where a shutdown stops the sound
static void Stop_Audio() {
    Audio_Stop();          // Fades out. Web radio notices and stays stopped
#if FEATURE_PLAYBACK
    AudioFile_LeaveCard();  // Closes the file, and opens no other, whatever is asked to play from here on
#endif
}
#endif

#if CONFIG_MIKA_MUSIC
// Everything that reads or writes the SD card. Something new that does goes here
struct CardUser {
    const char* name;
    void (*leave)();     // Returns at once, and is safe before the service has started
    bool (*has_left)();  // True once it has nothing open on the card
};

static const CardUser CARD_USERS[] = {
    {"music player", Player_LeaveCard, Player_HasLeftCard},  // First, so that it knows why the sound stops
    {"audio player", Stop_Audio, AudioFile_HasLeftCard},
    {"library", Library_LeaveCard, Library_HasLeftCard},
#if CONFIG_MIKA_COVERS
    {"cover loader", Cover_LeaveCard, Cover_HasLeftCard},
#endif
#if CONFIG_MIKA_UPLOAD
    {"upload page", Upload_LeaveCard, Upload_HasLeftCard},
#endif
    {"storage check", System_LeaveCard, System_HasLeftCard},
};
#endif

static void Save_Settings() {
    if (!Settings_Save()) {
        printf("Power: the settings could not be saved\n");
    }
}

#if CONFIG_MIKA_MUSIC
static bool Card_Is_Free() {
    return std::all_of(std::begin(CARD_USERS), std::end(CARD_USERS),
                       [](const CardUser& user) { return user.has_left(); });
}

// Waits for the users of the card, and then closes it. If one does not answer, the card stays mounted: closing it under
// a task that uses it could crash, and writes nothing that sleeping would lose
static void Close_Sd_Card(void (*wait)(uint32_t ms)) {
    for (uint32_t waited = 0; !Card_Is_Free() && waited < CARD_WAIT_MS; waited += CARD_POLL_MS) {
        wait(CARD_POLL_MS);
    }
    bool free = true;
    for (const CardUser& user : CARD_USERS) {
        if (!user.has_left()) {
            printf("Power: the %s still uses the SD card, so it is not closed\n", user.name);
            free = false;
        }
    }
    if (free) {
        PowerBoard_CloseSdCard();
    }
}
#endif

// Never returns. `wait` passes the time in which the screen says goodbye
static void Shut_Down(int percent, void (*wait)(uint32_t ms)) {
    printf("Power: the battery is empty, shutting down\n");
    Publish_Low_Battery(percent, true);
    Save_Settings();  // First, in case the power does not last
#if CONFIG_MIKA_MUSIC
    for (const CardUser& user : CARD_USERS) {
        user.leave();  // All at once, so that they stop while the screen says goodbye
    }
#elif FEATURE_SOUND
    Stop_Audio();
#endif
    wait(GOODBYE_MS);
    Save_Settings();  // In case something changed meanwhile
#if CONFIG_MIKA_MUSIC
    Close_Sd_Card(wait);
#endif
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
