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
#include "esp_app_desc.h"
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
bool SettingsStore_EraseFlash() { return true; }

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

static bool s_clock_24_hour, s_alarm_24_hour;
static int s_zone_refreshes;
void ui_ClockScreen_set_24_hour(bool on) { s_clock_24_hour = on; }
void ui_AlarmHourScreen_set_24_hour(bool on) { s_alarm_24_hour = on; }
void ui_TimezoneScreen_refresh() { s_zone_refreshes++; }

static std::string s_version;
static int s_battery, s_brightness, s_dim_after, s_off_after;
static ui_storage_t s_storage;
static const esp_app_desc_t APP = {"1.2.3"};
const esp_app_desc_t* esp_app_get_description() { return &APP; }
void ui_AboutScreen_set_version(const char* version) { s_version = version; }
void ui_AboutScreen_set_battery(int percent) { s_battery = percent; }
void ui_DisplaySettingsScreen_set_brightness(int percent) { s_brightness = percent; }
void ui_DisplaySettingsScreen_set_times(int dim_after, int off_after) {
    s_dim_after = dim_after;
    s_off_after = off_after;
}
void ui_StorageScreen_set(const ui_storage_t* storage) { s_storage = *storage; }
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

bool ui_is_open(const ui_screen_t* screen) { return screen == &ui_MessageDialog && s_open; }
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

// It takes several reads, because one can fail
static void Lift() {
    for (int i = 0; i < 4; i++) {
        Read(false);
        std::this_thread::sleep_for(40ms);
    }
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

    Lift();
    s_ignored = 0;
    CHECK(Read(true) == LV_INDEV_STATE_PRESSED && s_ignored == 0);
    CHECK(Read(false) == LV_INDEV_STATE_RELEASED && s_ignored == 0);
    Lift();

    // The touch that wakes it
    Display_TurnOff();
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED && s_ignored == 1 && Screen() == SCREEN_ACTIVE);
    Lift();
}

static void A_screen_that_opens_shows_the_present_values() {
    Event battery = {EVENT_BATTERY, {}};
    battery.battery = {3.9f, 64};
    Event storage = {EVENT_STORAGE, {}};
    storage.storage = {STORAGE_CARD_UNREADABLE, 1, 2, true, 3, 4};
    Events_Publish(battery);
    Events_Publish(storage);
    SETTING_BRIGHTNESS.Set(35);
    SETTING_DIM_AFTER.Set(30);
    SETTING_OFF_AFTER.Set(600);
    SETTING_VOLUME.Set(7);  // The newest event is about another setting
    s_battery = s_brightness = s_dim_after = s_off_after = 0;
    s_storage = {};
    ui_event_opened();
    CHECK(s_version == "1.2.3" && s_battery == 64);
    CHECK(s_brightness == 35 && s_dim_after == 30 && s_off_after == 600);
    CHECK(s_storage.card == UI_CARD_UNREADABLE && s_storage.card_used_kb == 1 && s_storage.card_free_kb == 2);
    CHECK(s_storage.internal_ready && s_storage.internal_used_kb == 3 && s_storage.internal_free_kb == 4);

    // Changed by something else while it is open
    Ui_Loop();
    SETTING_BRIGHTNESS.Set(90);
    battery.battery.percent = BATTERY_UNKNOWN;
    Events_Publish(battery);
    Ui_Loop();
    CHECK(s_brightness == 90 && s_battery < 0);
}

static void Times_follow_the_12_or_24_hour_setting_and_the_minute() {
    ui_event_opened();
    Ui_Loop();
    CHECK(!s_clock_24_hour && !s_alarm_24_hour);

    s_zone_refreshes = 0;
    SETTING_HOUR_24.Set(true);
    Ui_Loop();
    CHECK(s_clock_24_hour && s_alarm_24_hour && s_zone_refreshes == 1);

    // A screen that opens gets it too
    s_clock_24_hour = s_alarm_24_hour = false;
    ui_event_opened();
    CHECK(s_clock_24_hour && s_alarm_24_hour);

    // Once a minute, and not every second
    s_zone_refreshes = 0;
    Event clock = {EVENT_CLOCK, {}};
    Events_Publish(clock);
    Ui_Loop();
    CHECK(s_zone_refreshes == 0);
    Event change = {EVENT_CLOCK_CHANGE, {}};
    change.clock_change = {false, true, false};
    Events_Publish(change);
    Ui_Loop();
    CHECK(s_zone_refreshes == 1);
    SETTING_HOUR_24.Set(false);
    Ui_Loop();
    CHECK(!s_clock_24_hour && !s_alarm_24_hour);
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

int main() {
    g_started = true;  // See refusing_mutex.h
    CHECK(Ui_Start());
    Display_Wake();
#define RUN(test) (printf("%s\n", #test), test())
    RUN(A_message_wakes_the_screen);
    RUN(The_dialog_knows_the_light_although_the_inbox_is_full);
    RUN(A_finger_that_is_kept_from_LVGL_is_not_lifted);
    RUN(A_screen_that_opens_shows_the_present_values);
    RUN(Times_follow_the_12_or_24_hour_setting_and_the_minute);
    RUN(A_question_does_not_keep_the_screen_on);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The display's task is still running
}
