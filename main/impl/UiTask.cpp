#include "UiTask.h"

#include <chrono>

#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "Messages.h"
#include "Settings.h"
#include "UsbCommands.h"

#include "esp_app_desc.h"
#include "ui.h"  // LVGL UI (main/ui)

// List every event the screens show
static EventInbox s_inbox("UI", {EVENT_BATTERY, EVENT_CLOCK, EVENT_MESSAGE, EVENT_SETTING, EVENT_STORAGE, EVENT_WIFI});

// Only what the user chose to join. What the device does by itself is not news for WifiStatusScreen
static void Show_Wifi(const WifiStatus& wifi) {
    static const ui_wifi_state_t FAILURES[] = {UI_WIFI_WRONG_PASSWORD, UI_WIFI_NOT_FOUND, UI_WIFI_NO_INTERNET};
    if (!wifi.asked || wifi.state == WIFI_DISCONNECTED) {
        return;
    }
    const ui_wifi_state_t state = wifi.state == WIFI_CONNECTING  ? UI_WIFI_CONNECTING
                                  : wifi.state == WIFI_CONNECTED ? UI_WIFI_CONNECTED
                                                                 : FAILURES[wifi.failure];
    ui_WifiStatusScreen_set(state, wifi.name);
}

static ui_wifi_t Wifi_Shown(const WifiStatus& wifi) {
    switch (wifi.state) {
        case WIFI_CONNECTING:
            return UI_QUICK_WIFI_CONNECTING;
        case WIFI_CONNECTED:
            return UI_QUICK_WIFI_CONNECTED;
        case WIFI_FAILED:
            return wifi.failure == WIFI_NO_INTERNET ? UI_QUICK_WIFI_NO_INTERNET : UI_QUICK_WIFI_FAILED;
        default:
            return UI_QUICK_WIFI_DISCONNECTED;
    }
}

static ui_card_t Card(CardState card) {
    switch (card) {
        case STORAGE_CARD_READY:
            return UI_CARD_READY;
        case STORAGE_CARD_NONE:
            return UI_CARD_NONE;
        case STORAGE_CARD_UNREADABLE:
            return UI_CARD_UNREADABLE;
        default:
            return UI_CARD_UNKNOWN;
    }
}

static void Show_Storage(const StorageState& storage) {
    ui_storage_t shown = {};
    shown.card = Card(storage.card);
    shown.card_used_kb = storage.card_used_kb;
    shown.card_free_kb = storage.card_free_kb;
    shown.internal_ready = storage.internal_ready;
    shown.internal_used_kb = storage.internal_used_kb;
    shown.internal_free_kb = storage.internal_free_kb;
    ui_StorageScreen_set(&shown);
}

// All settings that a screen shows. Those that did not change cost next to nothing
static void Show_Settings() {
    ui_QuickSettingsScreen_set_volume(SETTING_VOLUME.Get(), SETTING_MUTED.Get());
    ui_QuickSettingsScreen_set_brightness(SETTING_BRIGHTNESS.Get());
    ui_DisplaySettingsScreen_set_brightness(SETTING_BRIGHTNESS.Get());
    ui_DisplaySettingsScreen_set_times(SETTING_DIM_AFTER.Get(), SETTING_OFF_AFTER.Get());
}

// Passes a value to the screens that show it. Also called with the newest event of each type when a
// screen opens, so only call functions here that set what a screen shows. They ignore closed screens.
static void Show(const Event& event) {
    switch (event.type) {
        case EVENT_CLOCK:
            ui_ClockScreen_set_time(event.clock.tm_hour, event.clock.tm_min);
            break;
        case EVENT_BATTERY:
            ui_AboutScreen_set_battery(event.battery.percent);
            break;
        case EVENT_SETTING:
            Show_Settings();
            break;
        case EVENT_STORAGE:
            Show_Storage(event.storage);
            break;
        case EVENT_WIFI:
            Show_Wifi(event.wifi);
            ui_QuickSettingsScreen_set_wifi(Wifi_Shown(event.wifi));
            break;
        default:
            break;
    }
}

void ui_event_opened(void) {
    ui_AboutScreen_set_version(esp_app_get_description()->version);
    Show_Settings();
    Event event;
    if (!Events_Latest(EVENT_WIFI, &event)) {
        ui_QuickSettingsScreen_set_wifi(UI_QUICK_WIFI_DISCONNECTED);  // The Wi-Fi service did not start, or not yet
    }
    for (int type = 0; type < EVENT_TYPE_COUNT; type++) {
        if (Events_Latest((EventType)type, &event)) {
            Show(event);
        }
    }
}

// Runs once for each event, on the UI task, so it may call LVGL and the functions in main/ui.
// Anything other than showing a value goes here, such as opening a screen when the battery is low.
static void OnEvent(const Event& event) {
    Show(event);

    // What the user chose is no longer being joined, such as after a forget. Not in Show, because what the screen
    // missed while it did not exist must not close it
    if (event.type == EVENT_WIFI && !event.wifi.asked) {
        ui_WifiStatusScreen_stopped();
    }

    // Log the battery once a minute, to follow it without a screen
    static std::chrono::steady_clock::time_point next_log = {};
    if (event.type == EVENT_BATTERY && std::chrono::steady_clock::now() >= next_log) {
        next_log = std::chrono::steady_clock::now() + std::chrono::minutes(1);
        const BatteryState& battery = event.battery;
        printf("UI: battery %.2f V, ", battery.volts);
        if (battery.percent == BATTERY_UNKNOWN) {
            printf("unknown %%\n");
        } else {
            printf("%d%%\n", battery.percent);
        }
    }
}

// Shows the message that has waited longest, unless one is open, or the low battery screen, which is in the same place.
// That wakes the screen, or the message would be missed.
// While one is open, others do not wake the screen: if it is off, nobody has read the open one either.
static void Show_Message() {
    static Message message;
    if (ui_is_open(&ui_MessageDialog) || ui_is_open(&ui_LowBatteryScreen) || !Messages_Next(&message)) {
        return;
    }
    ui_message_t dialog = {};
    dialog.title = message.title;
    dialog.text = message.text;
    dialog.button = message.button;
    dialog.cancel = message.question ? message.cancel : NULL;
    dialog.closed = [](bool confirmed) {
        Messages_Closed(message.number, confirmed);
        Show_Message();
    };
    Display_Wake();
    ui_MessageDialog_open(&dialog);
}

// Shows the newest news of a low battery, once. Not taken from the inbox, because a full one may drop it. A warning
// waits while a message is open
static void Show_Low_Battery() {
    static uint32_t woken = 0;
    static uint32_t shown = 0;
    Event event;
    if (!Events_Latest(EVENT_LOW_BATTERY, &event) || event.low_battery.number == shown) {
        return;
    }
    if (woken != event.low_battery.number) {
        woken = event.low_battery.number;
        Display_Wake();
    }
    if (ui_LowBatteryScreen_open(event.low_battery.percent, event.low_battery.shutting_down, Show_Message)) {
        shown = event.low_battery.number;
    }
}

// Tells the message how bright the screen is. Not done when EVENT_SCREEN arrives, because a full inbox may have dropped it
static void Update_Light() {
    Event event;
    if (!Events_Latest(EVENT_SCREEN, &event)) {
        return;
    }
    switch (event.screen) {
        case SCREEN_ACTIVE:
            ui_MessageDialog_set_light(UI_LIGHT_ON);
            break;
        case SCREEN_DIMMED:
            ui_MessageDialog_set_light(UI_LIGHT_DIMMED);
            break;
        case SCREEN_OFF:
            ui_MessageDialog_set_light(UI_LIGHT_OFF);
            break;
    }
}

// The screensaver covers what is open when the display dims, and goes when it wakes. Only a change does either, so that a
// screen that is shown by name while dimmed, such as for a screenshot, stays in view. Also not done when EVENT_SCREEN
// arrives, as above
static void Update_Screensaver() {
    static ScreenState seen = SCREEN_ACTIVE;
    Event event;
    if (!Events_Latest(EVENT_SCREEN, &event) || event.screen == seen) {
        return;
    }
    seen = event.screen;
    if (seen == SCREEN_ACTIVE) {
        ui_close_screensaver();
    } else if (seen == SCREEN_DIMMED) {
        ui_open(&ui_Screensaver);
    }
}

// The screen must not dim, and so the screensaver not appear, while the user types. An open keyboard counts as typing.
// DisplayService limits that to 15 minutes, so that a forgotten one does not drain the battery
static void Stay_Awake_While_Typing() {
    static bool typing = false;
    if (ui_is_open(&ui_KeyboardScreen) != typing) {
        typing = !typing;
        Display_KeepAwake(AWAKE_TYPING, std::chrono::minutes(typing ? 15 : 0));
    }
}

// Tells the idle timer about touches, and keeps those from LVGL that must do nothing, such as one that wakes the screen
static void Read_Touch(lv_indev_drv_t* driver, lv_indev_data_t* data) {
    Lvgl_Touchpad_Read(driver, data);
    if (!Display_Touch(data->state == LV_INDEV_STATE_PR)) {
        data->state = LV_INDEV_STATE_REL;
        // If LVGL already had the touch, because the screen turned off during it, this makes sure it is not a click
        lv_indev_wait_release(lv_indev_get_act());
        ui_MessageDialog_ignore_finger();  // It does not use LVGL's clicks
    }
}

bool Ui_Start() {
    bool lcd_ready = LCD_Init();
    Lvgl_Init();
    lv_indev_get_next(NULL)->driver->read_cb = Read_Touch;  // The touch panel is the only input device

    ui_init();
    return lcd_ready;
}

void Ui_Loop() {
    Event event;
    while (s_inbox.Receive(&event, 0)) {
        OnEvent(event);
        Show_Message();  // After every event, because a full inbox may have dropped EVENT_MESSAGE
    }
    Show_Low_Battery();
    Update_Screensaver();
    Update_Light();
    Lvgl_Loop();
    Stay_Awake_While_Typing();  // After LVGL, which opens and closes the keyboard

#if CONFIG_UI_SCREENSHOT
    UsbCommands_RunOnUi();
#endif
}
