#include "DisplayService.h"

#include <algorithm>
#include <mutex>
#include <optional>

#include "Display_ST77916.h"
#include "Events.h"
#include "ScreenLogic.h"
#include "Services.h"
#include "Settings.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;

static constexpr uint32_t FADE_STEP_MS = 10;
static constexpr uint32_t CHECK_PERIOD_MS = 100;  // How late the screen can dim. An event is handled at once

// The brightness changes gradually, by this many percent per millisecond at most
static constexpr float FADE_UP = 0.5f;     // Also while a slider moves, in both directions
static constexpr float FADE_DOWN = 0.15f;  // To dimmed or off

// Held while using anything below
static std::mutex s_mutex;
static IdleTimer s_idle;
static std::optional<ScreenState> s_published;

// Both only mean that the backlight may have to change
static EventInbox s_inbox("Display", {EVENT_SCREEN, EVENT_SETTING});

// Call it with s_mutex held, so that the events are in the right order. Publishing never waits for a receiver
static void Publish_Change() {
    if (s_published != s_idle.State()) {
        s_published = s_idle.State();
        Event event = {EVENT_SCREEN, {}};
        event.screen = s_idle.State();
        Events_Publish(event);
    }
}

bool Display_Wake() {
    std::lock_guard<std::mutex> lock(s_mutex);
    const bool woke = s_idle.Wake(steady_clock::now());
    Publish_Change();
    return woke;
}

void Display_TurnOff() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_idle.TurnOff();
    Publish_Change();
}

void Display_KeepAwake(AwakeReason reason, seconds time) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_idle.KeepAwake(reason, time, steady_clock::now());
}

bool Display_Touch(bool pressed) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const bool for_content = s_idle.Touch(pressed, steady_clock::now());
    Publish_Change();
    return for_content;
}

static ScreenState Update() {
    const seconds dim_after(SETTING_DIM_AFTER.Get());
    const seconds off_after(SETTING_OFF_AFTER.Get());
    std::lock_guard<std::mutex> lock(s_mutex);
    s_idle.Update(dim_after, off_after, steady_clock::now());
    Publish_Change();
    return s_idle.State();
}

static void Display_Run() {
    float level = 0;
    uint32_t duty = 0;
    bool fading = false;
    auto last_step = steady_clock::now();
    while (true) {
        Event event;
        s_inbox.Receive(&event, fading ? FADE_STEP_MS : CHECK_PERIOD_MS);

        const ScreenState state = Update();
        const float target = Screen_Level(state, SETTING_BRIGHTNESS.Get());

        // A late step may be bigger, but not so big that it shows
        const auto now = steady_clock::now();
        const auto elapsed = std::min<steady_clock::duration>(now - last_step, milliseconds(2 * FADE_STEP_MS));
        last_step = now;
        const float most = std::chrono::duration<float, std::milli>(elapsed).count() *
                           (state == SCREEN_ACTIVE ? FADE_UP : FADE_DOWN);
        level = std::clamp(target, level - most, level + most);
        fading = level != target;

        const uint32_t new_duty = Screen_Duty(level, Backlight_MAX);
        if (new_duty != duty) {
            duty = new_duty;
            Set_Backlight(duty);
        }
    }
}

bool Display_Start() {
    const bool backlight_works = Backlight_Init();
    Display_Wake();
    if (!backlight_works) {
        return false;
    }
    if (!Service_StartTaskInPsram("Display", Display_Run)) {
        Set_Backlight(Screen_Duty(Screen_Level(SCREEN_ACTIVE, SETTING_BRIGHTNESS.Get()), Backlight_MAX));
        return false;
    }
    return true;
}
