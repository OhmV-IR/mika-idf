// Tests how the UI task joins messages, the idle timer and the touch panel, with a pretend LVGL and dialog. The real
// dialog is tested by tools/ui_check/sim/tests.c. See CMakeLists.txt for how to run them.
#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "Messages.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "UiTask.h"
#include "ui.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the UI task and the display service need ----

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }

bool Backlight_Init() { return true; }
void Set_Backlight(uint32_t) {}
bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}

static lv_indev_drv_t s_driver;
static lv_indev_t s_indev = {&s_driver};
static bool s_pressed;           // What the touch panel sees
static int s_waits_for_release;  // How often LVGL was told to ignore the touch

bool LCD_Init() { return true; }
void Lvgl_Init() {}
void ui_init() {}
void ui_ClockScreen_set_time(int, int) {}
void Lvgl_Touchpad_Read(lv_indev_drv_t*, lv_indev_data_t* data) {
    data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
lv_indev_t* lv_indev_get_next(lv_indev_t* indev) { return indev == nullptr ? &s_indev : nullptr; }
lv_indev_t* lv_indev_get_act() { return &s_indev; }
void lv_indev_wait_release(lv_indev_t* indev) { s_waits_for_release += indev == &s_indev; }

// The dialog
const ui_screen_t ui_MessageDialog = {"MessageDialog"};
static bool s_open;
static std::string s_title;
static void (*s_closed)(bool confirmed);
static ui_light_t s_light = UI_LIGHT_ON;
static ui_light_t s_light_in_lvgl = UI_LIGHT_ON;  // What it was when LVGL last ran
static int s_ignored;

// The low battery screen, which takes the message's place
const ui_screen_t ui_LowBatteryScreen = {"LowBatteryScreen"};
static bool s_low_battery;
static int s_low_percent;
static bool s_shutting_down;
static void (*s_low_closed)();

bool ui_is_open(const ui_screen_t* screen) {
    return (screen == &ui_MessageDialog && s_open) || (screen == &ui_LowBatteryScreen && s_low_battery);
}
bool ui_LowBatteryScreen_open(int percent, bool shutting_down, void (*closed)()) {
    if (s_open && !shutting_down) {
        return false;
    }
    s_open = false;
    s_low_battery = true;
    s_low_percent = percent;
    s_shutting_down = shutting_down;
    s_low_closed = closed;
    return true;
}
void ui_MessageDialog_open(const ui_message_t* message) {
    s_open = true;
    s_title = message->title;
    s_closed = message->closed;
}
void ui_MessageDialog_set_light(ui_light_t light) { s_light = light; }
void ui_MessageDialog_ignore_finger() { s_ignored++; }
void Lvgl_Loop() { s_light_in_lvgl = s_light; }

static void Close(bool confirmed) {
    s_open = false;
    s_closed(confirmed);
}

static ScreenState Screen() {
    Event event;
    CHECK(Events_Latest(EVENT_SCREEN, &event));
    return event.screen;
}

static lv_indev_state_t Read(bool pressed) {
    s_pressed = pressed;
    lv_indev_data_t data = {};
    s_driver.read_cb(&s_driver, &data);
    return data.state;
}

// ---- Tests ----

static void A_message_wakes_the_screen() {
    for (bool question : {false, true}) {
        Display_TurnOff();
        Ui_Loop();
        CHECK(Screen() == SCREEN_OFF && s_light_in_lvgl == UI_LIGHT_OFF && !s_open);
        if (question) {
            Message_Ask("First", "", "Yes");
        } else {
            Message_Show("First", "");
        }
        CHECK(Screen() == SCREEN_OFF);  // Not while it only waits: the UI task can be busy
        Ui_Loop();
        CHECK(s_open && s_title == "First");
        CHECK(Screen() == SCREEN_ACTIVE && s_light_in_lvgl == UI_LIGHT_ON);

        // One that has to wait wakes it when its turn comes
        Display_TurnOff();
        Message_Show(question ? "Second" : "Other", "");
        Ui_Loop();
        CHECK(s_title == "First" && Screen() == SCREEN_OFF && s_light_in_lvgl == UI_LIGHT_OFF);
        Close(false);
        CHECK(s_open && s_title != "First" && Screen() == SCREEN_ACTIVE);
        Close(false);
        CHECK(!s_open);
    }
}

static void The_dialog_knows_the_light_although_the_inbox_is_full() {
    Display_Wake();
    Ui_Loop();
    CHECK(s_light_in_lvgl == UI_LIGHT_ON);
    Display_TurnOff();
    Event clock = {EVENT_CLOCK, {}};
    for (size_t i = 0; i < 2 * EventInbox::CAPACITY; i++) {
        Events_Publish(clock);
    }
    Ui_Loop();
    CHECK(s_light_in_lvgl == UI_LIGHT_OFF);
    Display_Wake();
    Ui_Loop();
    CHECK(s_light_in_lvgl == UI_LIGHT_ON);
}

static void A_finger_that_is_kept_from_LVGL_is_not_lifted() {
    Display_Wake();
    s_ignored = s_waits_for_release = 0;
    CHECK(Read(true) == LV_INDEV_STATE_PRESSED);
    CHECK(Read(true) == LV_INDEV_STATE_PRESSED);
    CHECK(s_ignored == 0);

    // The screen turns off and on again before the UI task runs, so only the reads show it
    Display_TurnOff();
    Display_Wake();
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED);
    CHECK(s_ignored == 1 && s_waits_for_release == 1);
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED);
    CHECK(s_ignored == 2);

    Read(false);
    std::this_thread::sleep_for(150ms);
    Read(false);
    s_ignored = 0;
    CHECK(Read(true) == LV_INDEV_STATE_PRESSED && s_ignored == 0);
    CHECK(Read(false) == LV_INDEV_STATE_RELEASED && s_ignored == 0);
    std::this_thread::sleep_for(150ms);
    Read(false);

    // The touch that wakes it
    Display_TurnOff();
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED && s_ignored == 1 && Screen() == SCREEN_ACTIVE);
    Read(false);
    std::this_thread::sleep_for(150ms);
    Read(false);
}

// With the shortest times: dimmed after 5 seconds and off after 10
static void A_question_does_not_keep_the_screen_on() {
    SETTING_DIM_AFTER.Set(5);
    SETTING_OFF_AFTER.Set(10);
    CHECK(Display_Start());
    Message_Ask("Forgotten", "", "Yes");
    bool dimmed = false;
    const auto start = std::chrono::steady_clock::now();
    while (s_light_in_lvgl != UI_LIGHT_OFF && std::chrono::steady_clock::now() - start < 15s) {
        Ui_Loop();
        dimmed = dimmed || s_light_in_lvgl == UI_LIGHT_DIMMED;
        std::this_thread::sleep_for(5ms);
    }
    CHECK(std::chrono::steady_clock::now() - start > 9s);
    CHECK(dimmed && s_light_in_lvgl == UI_LIGHT_OFF && s_open && s_title == "Forgotten");
}

static void Publish_Low_Battery(uint32_t number, int percent, bool shutting_down) {
    Event event = {EVENT_LOW_BATTERY, {}};
    event.low_battery = {number, (uint8_t)percent, shutting_down};
    Events_Publish(event);
}

static void Dismiss_Warning() {
    s_low_battery = false;
    s_low_closed();
}

static void A_low_battery_warning_wakes_the_screen_and_shows_once() {
    if (s_open) {
        Close(false);  // Left by the test before
    }
    Display_TurnOff();
    Ui_Loop();
    Publish_Low_Battery(1, 20, false);
    Ui_Loop();
    CHECK(s_low_battery && s_low_percent == 20 && !s_shutting_down);
    CHECK(Screen() == SCREEN_ACTIVE);
    // A message waits while it shows, and follows when it closes
    Message_Show("Later", "");
    Ui_Loop();
    CHECK(!s_open);
    Dismiss_Warning();
    CHECK(s_open && s_title == "Later");
    Close(false);
    Ui_Loop();
    CHECK(!s_low_battery);  // Only once

    // It waits for a message, also when the inbox overflows with other events in the meantime
    Message_Show("First", "");
    Ui_Loop();
    Publish_Low_Battery(2, 10, false);
    Event clock = {EVENT_CLOCK, {}};
    for (size_t i = 0; i < 2 * EventInbox::CAPACITY; i++) {
        Events_Publish(clock);
    }
    Ui_Loop();
    CHECK(s_open && !s_low_battery);
    Close(false);
    Ui_Loop();
    CHECK(s_low_battery && s_low_percent == 10);
    Dismiss_Warning();

    // Saying good night does not wait
    Message_Ask("Question", "", "Yes");
    Ui_Loop();
    CHECK(s_open);
    Display_TurnOff();
    Publish_Low_Battery(3, 3, true);
    Ui_Loop();
    CHECK(s_low_battery && s_shutting_down && !s_open && Screen() == SCREEN_ACTIVE);
}

int main() {
    g_started = true;  // See refusing_mutex.h
    CHECK(Ui_Start());
    Display_Wake();
#define RUN(test) (printf("%s\n", #test), test())
    RUN(A_message_wakes_the_screen);
    RUN(The_dialog_knows_the_light_although_the_inbox_is_full);
    RUN(A_finger_that_is_kept_from_LVGL_is_not_lifted);
    RUN(A_question_does_not_keep_the_screen_on);
    RUN(A_low_battery_warning_wakes_the_screen_and_shows_once);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The display's task is still running
}
