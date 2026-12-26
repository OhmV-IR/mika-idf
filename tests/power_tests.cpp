// Tests the low battery warnings and the shutdown, by playing back voltages to the real PowerService, BatteryGauge and
// Settings. See CMakeLists.txt for how to run them.
//
// A trace is a list of voltages at certain minutes, such as the ones the device prints each minute:
// "UI: 14:05, battery 3.92 V, 72%". The traces here are made up, not recorded from the board.
#include "AudioFile.h"
#include "AudioService.h"
#include "BatteryGauge.h"
#include "BatteryGuard.h"
#include "CoverService.h"
#include "Events.h"
#include "LibraryService.h"
#include "PowerBoard.h"
#include "PowerService.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "SystemService.h"
#include "UiTask.h"
#include "UploadService.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The board, the flash and the UI task ----

struct Point {
    double minute;
    float volts;
};

// What sits on top of the trace, sample by sample
enum Noise {
    QUIET,
    BASS,           // Two beats a second
    LOUD_PASSAGES,  // Bass, and every 2 minutes 5 seconds far below the trace
    FAILED_SAMPLES,  // Bass, and the driver returns 0 now and then
};

struct Asleep {};      // Thrown by the deep sleep, which never returns
struct TraceEnded {};

static std::vector<Point> s_trace;
static Noise s_noise;
static uint64_t s_ms;
static long s_sample;
static bool s_woke;
static std::vector<std::string> s_log;  // What happened, in order
static int s_ui_loops;
static void (*s_power_task)();

static float Trace_At(double minute) {
    for (size_t i = 1; i < s_trace.size(); i++) {
        if (minute <= s_trace[i].minute) {
            const Point& from = s_trace[i - 1];
            const Point& to = s_trace[i];
            return from.volts + (to.volts - from.volts) * (float)((minute - from.minute) / (to.minute - from.minute));
        }
    }
    return s_trace.back().volts;
}

void PowerBoard_Init() {}

float PowerBoard_BatteryVolts() {
    if (s_ms > s_trace.back().minute * 60000) {
        throw TraceEnded();
    }
    const long sample = s_sample++;
    float volts = Trace_At((double)s_ms / 60000);
    if (s_noise != QUIET && sample % 5 < 2) {
        volts -= 0.15f;
    }
    if (s_noise == LOUD_PASSAGES && s_ms % 120000 >= 60000 && s_ms % 120000 < 65000) {
        volts -= 0.6f;
    }
    if (s_noise == FAILED_SAMPLES && sample % 17 == 0) {
        volts = 0;
    }
    return volts;
}

// ---- What uses the SD card. Each lets go of it some time after it was asked to ----

enum User { PLAYER, AUDIO, LIBRARY, COVERS, UPLOAD, STORAGE_CHECK, USERS };
static constexpr uint64_t NEVER = UINT64_MAX;

static uint64_t s_takes[USERS];    // In ms
static uint64_t s_left_at[USERS];  // NEVER until asked to
static uint64_t s_asked_at;        // When the first was asked
static uint64_t s_slept_at;
static int s_sound_stops;

static void Leave(User user, const char* name) {
    s_asked_at = std::min(s_asked_at, s_ms);
    s_left_at[user] = s_takes[user] == NEVER ? NEVER : s_ms + s_takes[user];
    s_log.push_back(std::string("leave ") + name);
}
static bool Has_Left(User user) { return s_left_at[user] != NEVER && s_ms >= s_left_at[user]; }

void Audio_Stop() { s_sound_stops++; }
void Player_LeaveCard() { Leave(PLAYER, "player"); }
bool Player_HasLeftCard() { return Has_Left(PLAYER); }
void AudioFile_LeaveCard() { Leave(AUDIO, "audio"); }
bool AudioFile_HasLeftCard() { return Has_Left(AUDIO); }
void Library_LeaveCard() { Leave(LIBRARY, "library"); }
bool Library_HasLeftCard() { return Has_Left(LIBRARY); }
void Cover_LeaveCard() { Leave(COVERS, "covers"); }
bool Cover_HasLeftCard() { return Has_Left(COVERS); }
void Upload_LeaveCard() { Leave(UPLOAD, "upload"); }
bool Upload_HasLeftCard() { return Has_Left(UPLOAD); }
void System_LeaveCard() { Leave(STORAGE_CHECK, "storage check"); }
bool System_HasLeftCard() { return Has_Left(STORAGE_CHECK); }

bool PowerBoard_WokeByButton() { return s_woke; }
void PowerBoard_CloseSdCard() {
    for (int user = 0; user < USERS; user++) {
        CHECK(Has_Left(static_cast<User>(user)));  // Nothing uses it any more
    }
    s_log.push_back("close SD card");
}
void PowerBoard_DeepSleep() {
    s_slept_at = s_ms;
    s_log.push_back("deep sleep");
    throw Asleep();
}
void PowerBoard_Wait(uint32_t ms) { s_ms += ms; }

static std::map<std::string, int32_t> s_flash;

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char* key, int32_t* value) {
    auto stored = s_flash.find(key);
    if (stored == s_flash.end()) {
        return false;
    }
    *value = stored->second;
    return true;
}
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char* key, int32_t value) {
    s_flash[key] = value;
    s_log.push_back(std::string("save ") + key);
    return true;
}
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() {
    s_flash.clear();
    return true;
}
bool SettingsStore_EraseFlash() { return true; }

// The settings task is not run: the tests save when it would have
bool Service_StartTask(const char* name, void (*run)(), uint32_t, unsigned) {
    if (strcmp(name, "Power") == 0) {
        s_power_task = run;
    }
    return true;
}

void Ui_Loop() { s_ui_loops++; }

// ---- One run of the device ----

static EventInbox s_news("Test", {EVENT_LOW_BATTERY});

struct Run {
    bool slept = false;
    bool started = false;  // Power_Start returned, so the other services start
    double minutes = 0;    // How long it ran
    std::vector<LowBattery> news;
    std::vector<double> news_at;  // In minutes

    // The percentages of the warnings, without the good night
    std::vector<int> Warnings() const {
        std::vector<int> warnings;
        for (const LowBattery& item : news) {
            if (!item.shutting_down) {
                warnings.push_back(item.percent);
            }
        }
        return warnings;
    }
};

static void Take_News(Run* run) {
    Event event;
    while (s_news.Receive(&event, 0)) {
        run->news.push_back(event.low_battery);
    }
}

// Powers up, or wakes, and runs until the trace ends or the device sleeps
static Run Boot(std::vector<Point> trace, Noise noise = BASS, bool woke = false) {
    s_trace = std::move(trace);
    s_noise = noise;
    s_woke = woke;
    s_ms = 0;
    s_sample = 0;
    s_ui_loops = 0;
    s_log.clear();
    std::fill(std::begin(s_left_at), std::end(s_left_at), NEVER);
    s_asked_at = NEVER;
    s_slept_at = 0;
    s_sound_stops = 0;
    s_power_task = nullptr;
    CHECK(Settings_Start());  // Loads what the last run saved

    Run run;
    try {
        run.started = Power_Start();
        CHECK(s_power_task != nullptr);
        SETTING_VOLUME.Set(SETTING_VOLUME.Get() == 60 ? 61 : 60);  // Changed by the user, and not yet written
        s_power_task();
    } catch (const Asleep&) {
        run.slept = true;
    } catch (const TraceEnded&) {
    }
    run.minutes = (double)s_ms / 60000;
    Take_News(&run);
    Settings_Save();  // What the settings task writes 3 seconds after a change
    return run;
}

static void New_Battery() {
    s_flash.clear();
}

static int Position(const char* what) {
    auto found = std::find(s_log.begin(), s_log.end(), what);
    return found == s_log.end() ? -1 : (int)(found - s_log.begin());
}

// ---- Tests ----

// From about 60% to empty in two and a half hours
static const std::vector<Point> DISCHARGE = {{0, 3.82f},  {40, 3.74f},  {80, 3.69f},  {100, 3.66f},
                                             {120, 3.60f}, {135, 3.50f}, {145, 3.38f}, {155, 3.20f}};

static void A_discharge_warns_at_20_and_10_once_and_then_shuts_down() {
    for (Noise noise : {QUIET, BASS, LOUD_PASSAGES, FAILED_SAMPLES}) {
        New_Battery();
        Run run = Boot(DISCHARGE, noise);
        CHECK(run.Warnings() == std::vector<int>({20, 10}));
        CHECK(run.slept);
        CHECK(run.news.size() == 3 && run.news.back().shutting_down && run.news.back().percent <= 10);
        CHECK(run.news.size() == 3 && run.news[0].number != run.news[1].number);
        // Not before the trace is near 3.4 V, and before the supply gives up at 3.3 V
        CHECK(Trace_At(run.minutes) < 3.43f && Trace_At(run.minutes) > 3.32f);
        printf("  %d: shut down after %.1f minutes, with the trace at %.2f V\n", (int)noise, run.minutes,
               Trace_At(run.minutes));
    }
}

static void Shutting_down_saves_closes_the_card_and_sleeps() {
    New_Battery();
    Run run = Boot(DISCHARGE);
    CHECK(run.slept);
    const int saved = Position("save volume");
    const int closed = Position("close SD card");
    const int slept = Position("deep sleep");
    CHECK(saved >= 0 && saved < closed && closed < slept && slept == (int)s_log.size() - 1);
    CHECK(s_flash["volume"] == SETTING_VOLUME.Get());
    CHECK(s_ui_loops == 0);  // The UI task runs by itself then
}

static void Everything_that_uses_the_card_is_stopped_first() {
    New_Battery();
    Run run = Boot(DISCHARGE);
    CHECK(run.slept && s_sound_stops == 1);
    const int closed = Position("close SD card");
    for (const char* user : {"leave player", "leave audio", "leave library", "leave covers", "leave upload",
                             "leave storage check"}) {
        CHECK(Position(user) >= 0 && Position(user) < closed);
    }
    CHECK(Position("leave player") < Position("leave audio"));  // It must know why the sound stops
    CHECK(s_slept_at - s_asked_at == 5000);  // All had let go before the screen had said goodbye
}

// At the start it runs before the services that use the card, which is how it also runs here: with a battery too low
static void Waits_for_a_slow_card_user() {
    for (int user = 0; user < USERS; user++) {
        for (bool at_start : {false, true}) {
            New_Battery();
            s_takes[user] = 12000;
            Run run = at_start ? Boot({{0, 3.30f}, {1, 3.30f}}, QUIET) : Boot(DISCHARGE);
            s_takes[user] = 0;
            CHECK(run.slept && run.started == !at_start);
            CHECK(Position("close SD card") >= 0);
            CHECK(s_slept_at - s_asked_at >= 12000 && s_slept_at - s_asked_at <= 12100);
        }
    }
}

static void One_that_never_answers_does_not_keep_it_awake() {
    for (int user = 0; user < USERS; user++) {
        for (bool at_start : {false, true}) {
            New_Battery();
            s_takes[user] = NEVER;
            Run run = at_start ? Boot({{0, 3.30f}, {1, 3.30f}}, QUIET) : Boot(DISCHARGE);
            s_takes[user] = 0;
            CHECK(run.slept);
            CHECK(Position("close SD card") < 0);  // It stays mounted
            CHECK(Position("save volume") >= 0 || at_start);
            CHECK(s_slept_at - s_asked_at == 15000);
            if (at_start) {
                CHECK(s_ui_loops >= 3000);  // The screen is kept going all that time
            }
        }
    }
}

static void Loud_sound_does_not_shut_down() {
    // Half an hour at each level, with dips far below the shutdown voltage
    for (float volts : {3.90f, 3.70f, 3.60f, 3.52f}) {
        New_Battery();
        Run run = Boot({{0, volts}, {30, volts}}, LOUD_PASSAGES);
        CHECK(!run.slept);
    }
    // Longer dips: 20 seconds at 3.1 V, from a battery with a few percent left
    New_Battery();
    std::vector<Point> trace = {{0, 3.52f}};
    for (double minute = 5; minute < 30; minute += 5) {
        trace.insert(trace.end(), {{minute, 3.52f}, {minute + 0.01, 3.1f}, {minute + 0.34, 3.1f}, {minute + 0.35, 3.52f}});
    }
    trace.push_back({30, 3.52f});
    CHECK(!Boot(trace).slept);
}

static void The_switch_off_on_USB_does_nothing() {
    New_Battery();
    Run run = Boot({{0, 0.02f}, {30, 0.02f}}, QUIET);
    CHECK(!run.slept && run.started && run.news.empty());
    // Switched off while running
    New_Battery();
    run = Boot({{0, 3.8f}, {10, 3.8f}, {10.01, 0.02f}, {30, 0.02f}}, QUIET);
    CHECK(!run.slept && run.news.empty());
}

static void The_button_wakes_it_and_it_sleeps_again_if_still_too_low() {
    for (float volts : {3.30f, 3.45f, 3.55f}) {
        New_Battery();
        Run run = Boot({{0, volts}, {1, volts}}, FAILED_SAMPLES, true);
        CHECK(run.slept && !run.started);
        CHECK(run.news.size() == 1 && run.news[0].shutting_down && run.news[0].percent <= 5);
        CHECK(s_ui_loops > 500);  // The screen is kept going, for about 5 seconds
        CHECK(run.minutes < 0.2);
        CHECK(Position("close SD card") >= 0 && Position("close SD card") < Position("deep sleep"));
    }
    // Charged in the meantime
    New_Battery();
    Run run = Boot({{0, 3.80f}, {5, 3.80f}}, BASS, true);
    CHECK(!run.slept && run.started && run.news.empty());
}

static void Switching_on_with_an_empty_battery() {
    New_Battery();
    Run run = Boot({{0, 3.35f}, {1, 3.35f}}, QUIET);
    CHECK(run.slept && !run.started && run.news.size() == 1);
    // A little left is enough for a start that is not from a shutdown
    run = Boot({{0, 3.55f}, {5, 3.55f}}, QUIET);
    CHECK(!run.slept && run.started);
}

static void A_restart_does_not_repeat_a_warning() {
    New_Battery();
    CHECK(Boot({{0, 3.68f}, {5, 3.68f}}, QUIET).Warnings() == std::vector<int>({20}));
    CHECK(Boot({{0, 3.68f}, {5, 3.68f}}, QUIET).Warnings().empty());
    CHECK(Boot({{0, 3.71f}, {5, 3.71f}}, QUIET).Warnings().empty());  // Rested a little
    CHECK(Boot({{0, 3.68f}, {5, 3.68f}}, QUIET).Warnings().empty());
    CHECK(Boot({{0, 3.62f}, {5, 3.62f}}, QUIET).Warnings().size() == 1);  // 10% or less
    CHECK(Boot({{0, 3.62f}, {5, 3.62f}}, QUIET).Warnings().empty());
    CHECK(Boot({{0, 3.90f}, {5, 3.90f}}, QUIET).Warnings().empty());  // Charged
    CHECK(Boot({{0, 3.68f}, {5, 3.68f}}, QUIET).Warnings() == std::vector<int>({20}));
}

static void Charging_starts_a_new_discharge() {
    New_Battery();
    Run run = Boot({{0, 3.71f}, {20, 3.66f}, {40, 3.66f}, {41, 3.95f}, {110, 4.08f}, {120, 3.90f}, {270, 3.66f},
                    {290, 3.66f}},
                   QUIET);
    CHECK(run.Warnings() == std::vector<int>({20, 20}));
    CHECK(!run.slept);
}

static void The_guard_needs_several_low_readings_in_a_row() {
    BatteryGuard guard;
    for (int i = 0; i < 100; i++) {  // Never enough in a row
        const float volts = i % BatteryGuard::LOW_READINGS == 0 ? 3.45f : 3.35f;
        CHECK(guard.Check({volts, 15}) != BATTERY_SHUT_DOWN);
    }
    CHECK(guard.Check({3.45f, 15}) == BATTERY_FINE);
    for (int i = 1; i < BatteryGuard::LOW_READINGS; i++) {
        CHECK(guard.Check({SHUTDOWN_VOLTS, 15}) != BATTERY_SHUT_DOWN);
    }
    CHECK(guard.Check({SHUTDOWN_VOLTS, 15}) == BATTERY_SHUT_DOWN);
    // A voltage that makes no sense says nothing
    CHECK(guard.Check({0.02f, BATTERY_UNKNOWN}) == BATTERY_FINE);
    CHECK(guard.Check({3.35f, 15}) == BATTERY_FINE);

    // Below 10% at once: one warning, not two
    BatteryGuard sudden;
    CHECK(sudden.Check({3.6f, 7}) == BATTERY_WARN && sudden.Warned() == BatteryGuard::LAST_WARNING);
    CHECK(sudden.Check({3.6f, 15}) == BATTERY_FINE);
    CHECK(sudden.Check({3.9f, BatteryGuard::CHARGED_PERCENT}) == BATTERY_FINE && sudden.Warned() == 0);
}

int main() {
    g_started = true;  // See refusing_mutex.h
#define RUN(test) (printf("%s\n", #test), test())
    RUN(A_discharge_warns_at_20_and_10_once_and_then_shuts_down);
    RUN(Shutting_down_saves_closes_the_card_and_sleeps);
    RUN(Everything_that_uses_the_card_is_stopped_first);
    RUN(Waits_for_a_slow_card_user);
    RUN(One_that_never_answers_does_not_keep_it_awake);
    RUN(Loud_sound_does_not_shut_down);
    RUN(The_switch_off_on_USB_does_nothing);
    RUN(The_button_wakes_it_and_it_sleeps_again_if_still_too_low);
    RUN(Switching_on_with_an_empty_battery);
    RUN(A_restart_does_not_repeat_a_warning);
    RUN(Charging_starts_a_new_discharge);
    RUN(The_guard_needs_several_low_readings_in_a_row);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
