// Tests for the idle timer, the brightness and the service that uses them, with a pretend backlight and clock.
// See CMakeLists.txt for how to run them.
#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "ScreenLogic.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>

using namespace std::chrono;
using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the service needs ----

static std::map<std::string, int32_t> s_stored;
static std::mutex s_store_mutex;

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char* key, int32_t* value) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    auto found = s_stored.find(key);
    if (found == s_stored.end()) {
        return false;
    }
    *value = found->second;
    return true;
}
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char* key, int32_t value) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    s_stored[key] = value;
    return true;
}
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

static std::atomic<uint32_t> s_duty = 0;
static std::atomic<uint32_t> s_biggest_step = 0;
static std::atomic<bool> s_backlight_works = true;
static std::atomic<bool> s_tasks_start = true;
static std::atomic<int> s_tasks = 0;

bool Backlight_Init() {
    s_duty = 0;
    return s_backlight_works;
}
void Set_Backlight(uint32_t duty) {
    const uint32_t before = s_duty.exchange(duty);
    const uint32_t step = duty > before ? duty - before : before - duty;
    if (step > s_biggest_step) {
        s_biggest_step = step;
    }
}

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    if (s_tasks_start) {
        s_tasks++;
        std::thread(run).detach();
    }
    return s_tasks_start;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ---- The idle timer, with a clock that only moves when told to ----

struct Device {
    IdleTimer idle;
    IdleTimer::Time now = IdleTimer::Time() + 1h;
    seconds dim_after = 20s;
    seconds off_after = 300s;

    Device() { idle.Wake(now); }

    ScreenState After(milliseconds time) {
        const auto end = now + time;
        while (now < end) {
            now = std::min(end, now + 100ms);
            idle.Update(dim_after, off_after, now);
        }
        return idle.State();
    }

    // A finger, read every 30 ms as LVGL does. True if the screen's content got any of it
    bool Finger(bool pressed, milliseconds time) {
        bool got_it = false;
        for (milliseconds t = 0ms; t < time; t += 30ms) {
            now += 30ms;
            got_it = (idle.Touch(pressed, now) && pressed) || got_it;
            idle.Update(dim_after, off_after, now);
        }
        return got_it;
    }

    bool Tap() {
        const bool got_it = Finger(true, 90ms);
        Finger(false, 150ms);
        return got_it;
    }
};

static void Dims_and_turns_off() {
    Device device;
    CHECK(device.After(19900ms) == SCREEN_ACTIVE);
    CHECK(device.After(100ms) == SCREEN_DIMMED);
    CHECK(device.After(279900ms) == SCREEN_DIMMED);
    CHECK(device.After(100ms) == SCREEN_OFF);
    CHECK(device.After(24h) == SCREEN_OFF);
}

static void Use_starts_the_time_again() {
    Device device;
    device.After(15s);
    CHECK(device.Tap());
    CHECK(device.After(15s) == SCREEN_ACTIVE);
    CHECK(!device.idle.Wake(device.now));  // The button. It was not dimmed, so the press counts
    CHECK(device.After(15s) == SCREEN_ACTIVE);
    CHECK(device.Finger(true, 60s));  // A finger that stays
    CHECK(device.idle.State() == SCREEN_ACTIVE);
    CHECK(device.After(20s) == SCREEN_DIMMED);
}

static void First_touch_only_wakes() {
    for (milliseconds idle : {milliseconds(30s), milliseconds(400s)}) {  // Dimmed, and off
        for (milliseconds held : {30ms, 90ms, 5000ms, 60000ms}) {
            Device device;
            CHECK(device.After(idle) != SCREEN_ACTIVE);
            CHECK(!device.Finger(true, held));
            CHECK(device.idle.State() == SCREEN_ACTIVE);
            CHECK(!device.Finger(false, 150ms));
            CHECK(device.Tap());
        }
    }
}

static void Waking_touch_that_is_missed_for_a_moment_is_still_the_same() {
    Device device;
    device.After(30s);
    for (int i = 0; i < 20; i++) {
        CHECK(!device.Finger(true, 90ms));
        CHECK(!device.Finger(false, 60ms));
    }
    device.Finger(false, 120ms);
    CHECK(device.Tap());
}

// The UI task is too busy to read the panel for a while, and the reads before and after that fail. The finger never left
static void Waking_touch_that_is_missed_while_the_UI_is_busy_is_still_the_same() {
    for (int misses = 2; misses <= 3; misses++) {
        for (milliseconds busy : {150ms, 1000ms}) {
            Device device;
            device.After(400s);
            CHECK(!device.Finger(true, 600ms));
            device.Finger(false, 30ms);
            device.now += busy;
            CHECK(!device.Finger(false, (misses - 1) * 30ms));
            CHECK(!device.Finger(true, 600ms));
            device.Finger(false, 150ms);
            CHECK(device.Tap());
        }
    }
}

static void Button_wakes_and_turns_off() {
    Device device;
    device.After(30s);
    CHECK(device.idle.Wake(device.now));
    CHECK(device.idle.State() == SCREEN_ACTIVE);
    CHECK(device.Tap());  // A touch after it counts

    device.idle.TurnOff();
    CHECK(device.After(1s) == SCREEN_OFF);
    CHECK(device.idle.Wake(device.now));
    CHECK(device.After(19s) == SCREEN_ACTIVE);

}

// The finger was there already, so only a new touch wakes the screen. A finger is often missed for one read
static void Finger_that_stays_when_the_screen_turns_off() {
    for (bool missed_before : {false, true}) {
        Device device;
        CHECK(device.Finger(true, 300ms));
        if (missed_before) {
            device.Finger(false, 30ms);
        }
        device.idle.TurnOff();
        bool got_it = false;
        for (int i = 0; i < 3600; i++) {  // An hour
            got_it = device.Finger(true, 990ms) || got_it;
            got_it = device.Finger(false, 30ms) || got_it;
        }
        CHECK(!got_it);
        CHECK(device.idle.State() == SCREEN_OFF);
        device.Finger(false, 150ms);
        CHECK(device.idle.State() == SCREEN_OFF);
        CHECK(!device.Tap());
        CHECK(device.idle.State() == SCREEN_ACTIVE);
        CHECK(device.Tap());
    }
}

// Lifting it must not look like the end of a tap to the screen's content
static void Finger_that_is_lifted_when_the_screen_turns_off() {
    Device device;
    CHECK(device.Finger(true, 60ms));
    device.idle.TurnOff();
    CHECK(!device.idle.Touch(false, device.now + 30ms));
}

// The screen turned off by the button, and on again, while the finger stayed
static void Finger_that_stays_when_the_screen_turns_off_and_on() {
    Device device;
    device.Finger(true, 300ms);
    device.idle.TurnOff();
    device.idle.Wake(device.now);
    CHECK(!device.Finger(true, 990ms) && !device.Finger(false, 30ms) && !device.Finger(true, 990ms));
    CHECK(device.idle.State() == SCREEN_ACTIVE);
    device.Finger(false, 150ms);
    CHECK(device.Tap());
}

// A finger keeps the screen awake, unless the UI task is too busy to read the touch panel for that long
static void Finger_that_stays_when_the_screen_dims() {
    for (bool missed_first : {false, true}) {
        Device device;
        device.Finger(true, 300ms);
        CHECK(device.After(20s) == SCREEN_DIMMED);
        if (missed_first) {
            device.Finger(false, 30ms);
        }
        for (int i = 0; i < 60; i++) {
            CHECK(!device.Finger(true, 990ms) && !device.Finger(false, 30ms));
        }
        CHECK(device.idle.State() == SCREEN_DIMMED);
        device.Finger(false, 150ms);
        CHECK(!device.Tap());
        CHECK(device.idle.State() == SCREEN_ACTIVE);
    }
}

static void Two_features_keep_it_awake() {
    Device device;
    device.idle.KeepAwake(AWAKE_RINGING, 10min, device.now);
    device.idle.KeepAwake(AWAKE_UPLOADING, 10min, device.now);
    CHECK(device.After(5min) == SCREEN_ACTIVE);
    device.idle.KeepAwake(AWAKE_RINGING, 0s, device.now);
    device.idle.KeepAwake(AWAKE_RINGING, 0s, device.now);  // Letting go twice doesn't let go for the other
    CHECK(device.After(4min) == SCREEN_ACTIVE);
    device.idle.KeepAwake(AWAKE_UPLOADING, 0s, device.now);
    CHECK(device.After(19900ms) == SCREEN_ACTIVE);  // The idle time starts when the last one lets go
    device.idle.KeepAwake(AWAKE_UPLOADING, 0s, device.now);
    CHECK(device.After(100ms) == SCREEN_DIMMED);
}

static void Feature_that_never_lets_go() {
    Device device;
    device.idle.KeepAwake(AWAKE_UPLOADING, hours(1000), device.now);
    CHECK(device.After(15min + 19s) == SCREEN_ACTIVE);
    CHECK(device.After(1s) == SCREEN_DIMMED);
    CHECK(device.After(280s) == SCREEN_OFF);

    Device busy;
    for (int i = 0; i < 100; i++) {  // Longer is possible by asking again
        busy.idle.KeepAwake(AWAKE_UPLOADING, 60s, busy.now);
        CHECK(busy.After(50s) == SCREEN_ACTIVE);
    }
    busy.idle.KeepAwake(AWAKE_UPLOADING, 5s, busy.now);  // The newest time counts, also if it is shorter
    CHECK(busy.After(24s) == SCREEN_ACTIVE);
    CHECK(busy.After(1s) == SCREEN_DIMMED);
}

static void Keeping_awake_neither_wakes_nor_prevents_turning_off() {
    Device device;
    device.After(30s);
    device.idle.KeepAwake(AWAKE_UPLOADING, 10min, device.now);
    CHECK(device.After(9min) == SCREEN_DIMMED);
    device.idle.TurnOff();
    CHECK(device.After(1s) == SCREEN_OFF);
    device.idle.Wake(device.now);
    CHECK(device.After(50s) == SCREEN_ACTIVE);
}

static void Times_can_change_at_any_moment() {
    Device device;
    device.After(15s);
    device.dim_after = 10s;
    CHECK(device.After(100ms) == SCREEN_DIMMED);
    device.dim_after = 600s;  // It takes a touch to wake it, not a longer time
    CHECK(device.After(100ms) == SCREEN_DIMMED);
    device.Tap();
    device.off_after = 10s;  // Shorter than the time to dim
    CHECK(device.After(9500ms) == SCREEN_ACTIVE);
    CHECK(device.After(500ms) == SCREEN_OFF);
}

static void Works_for_years() {
    Device device;
    device.now += hours(24 * 365 * 20);
    device.idle.Update(20s, 300s, device.now);
    CHECK(device.idle.State() == SCREEN_OFF);
    CHECK(!device.Tap());
    CHECK(device.After(19s) == SCREEN_ACTIVE);
    CHECK(device.After(2s) == SCREEN_DIMMED);
}

// ---- Brightness ----

static void Steps_look_even() {
    // The other way around, from the light to how bright it looks
    auto looks = [](uint32_t duty) {
        const double light = duty / (double)Backlight_MAX;
        return light > 0.008856 ? 116 * std::cbrt(light) - 16 : 903.3 * light;
    };
    double smallest = 100;
    double biggest = 0;
    for (int percent = 5; percent < 100; percent++) {
        const double step = looks(Screen_Duty((float)percent + 1, Backlight_MAX)) -
                            looks(Screen_Duty((float)percent, Backlight_MAX));
        smallest = std::min(smallest, step);
        biggest = std::max(biggest, step);
    }
    printf("  a step of 1%% looks like %.2f to %.2f%%\n", smallest, biggest);
    CHECK(smallest > 0.8 && biggest < 1.2);
    CHECK(Screen_Duty(0, Backlight_MAX) == 0);
    CHECK(Screen_Duty(5, Backlight_MAX) > 20);
    CHECK(Screen_Duty(100, Backlight_MAX) == Backlight_MAX);
}

static void Dimmed_is_never_brighter() {
    for (int32_t brightness = 5; brightness <= 100; brightness++) {
        const float dimmed = Screen_Level(SCREEN_DIMMED, brightness);
        CHECK(dimmed >= 5 && dimmed <= (float)brightness);
        CHECK(brightness == 5 || dimmed < (float)brightness);
        CHECK(Screen_Level(SCREEN_ACTIVE, brightness) == (float)brightness);
        CHECK(Screen_Level(SCREEN_OFF, brightness) == 0);
    }
}

// ---- The service, with the real clock ----

static uint32_t Duty(ScreenState state) {
    return Screen_Duty(Screen_Level(state, SETTING_BRIGHTNESS.Get()), Backlight_MAX);
}

static bool Becomes(uint32_t duty, milliseconds within) {
    const auto end = steady_clock::now() + within;
    while (s_duty != duty && steady_clock::now() < end) {
        std::this_thread::sleep_for(1ms);
    }
    return s_duty == duty;
}

static bool Received(EventInbox& inbox, ScreenState state, uint32_t wait_ms = 0) {
    Event event;
    return inbox.Receive(&event, wait_ms) && event.type == EVENT_SCREEN && event.screen == state;
}

static void Service_controls_the_backlight() {
    EventInbox inbox("test", {EVENT_SCREEN});
    s_backlight_works = false;
    CHECK(!Display_Start());  // Backlight_Init has left the backlight on, and nothing may change that
    CHECK(s_tasks == 0 && s_duty == 0);
    s_backlight_works = true;

    s_tasks_start = false;
    CHECK(!Display_Start());
    CHECK(s_duty == Duty(SCREEN_ACTIVE));  // Without its task, the screen is still on
    CHECK(Received(inbox, SCREEN_ACTIVE));
    CHECK(!Received(inbox, SCREEN_ACTIVE));
    s_tasks_start = true;

    SETTING_BRIGHTNESS.Set(60);
    CHECK(Settings_Save());
    SETTING_BRIGHTNESS.Set(100);
    CHECK(Settings_Start());  // As a restart does
    CHECK(SETTING_BRIGHTNESS.Get() == 60);
    CHECK(Display_Start());
    CHECK(Becomes(Duty(SCREEN_ACTIVE), 2s));

    for (int percent = 60; percent >= 5; percent--) {  // Dragging a slider
        SETTING_BRIGHTNESS.Set(percent);
        CHECK(Becomes(Duty(SCREEN_ACTIVE), 1s));
    }
    SETTING_BRIGHTNESS.Set(100);
    CHECK(Becomes(Backlight_MAX, 2s));

    s_biggest_step = 0;
    Display_TurnOff();
    CHECK(Becomes(0, 5s));
    printf("  biggest step while turning off: %.1f%% of the light\n", s_biggest_step * 100.0 / Backlight_MAX);
    CHECK(s_biggest_step < Backlight_MAX / 8);  // Gradually
    CHECK(Received(inbox, SCREEN_OFF));
    SETTING_BRIGHTNESS.Set(80);
    std::this_thread::sleep_for(300ms);
    CHECK(s_duty == 0);

    CHECK(!Display_Touch(true));
    CHECK(Received(inbox, SCREEN_ACTIVE));
    CHECK(Becomes(Duty(SCREEN_ACTIVE), 2s));
    Display_Touch(false);

    SETTING_DIM_AFTER.Set(1);  // Becomes 5
    CHECK(!Display_Wake());
    CHECK(Received(inbox, SCREEN_DIMMED, 7000));
    CHECK(Becomes(Duty(SCREEN_DIMMED), 3s));
    SETTING_BRIGHTNESS.Set(50);
    CHECK(Becomes(Duty(SCREEN_DIMMED), 2s) && s_duty < Duty(SCREEN_ACTIVE));
    CHECK(Display_Wake());
    CHECK(Received(inbox, SCREEN_ACTIVE));
    CHECK(Becomes(Duty(SCREEN_ACTIVE), 2s));

    Display_KeepAwake(AWAKE_RINGING, 60s);
    Event event;
    CHECK(!inbox.Receive(&event, 6000));
}

int main() {
    g_started = true;  // See refusing_mutex.h
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Dims_and_turns_off);
    RUN(Use_starts_the_time_again);
    RUN(First_touch_only_wakes);
    RUN(Waking_touch_that_is_missed_for_a_moment_is_still_the_same);
    RUN(Waking_touch_that_is_missed_while_the_UI_is_busy_is_still_the_same);
    RUN(Button_wakes_and_turns_off);
    RUN(Finger_that_stays_when_the_screen_turns_off);
    RUN(Finger_that_is_lifted_when_the_screen_turns_off);
    RUN(Finger_that_stays_when_the_screen_turns_off_and_on);
    RUN(Finger_that_stays_when_the_screen_dims);
    RUN(Two_features_keep_it_awake);
    RUN(Feature_that_never_lets_go);
    RUN(Keeping_awake_neither_wakes_nor_prevents_turning_off);
    RUN(Times_can_change_at_any_moment);
    RUN(Works_for_years);
    RUN(Steps_look_even);
    RUN(Dimmed_is_never_brighter);
    RUN(Service_controls_the_backlight);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The service's task is still running
}
