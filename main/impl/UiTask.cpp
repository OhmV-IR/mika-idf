#include "UiTask.h"

#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "Messages.h"
#include "Screenshot.h"
#include "Settings.h"

#include "ui.h"  // LVGL UI (main/ui)

// List every event the screens show
static EventInbox s_inbox("UI", {EVENT_BATTERY, EVENT_CLOCK, EVENT_MESSAGE, EVENT_SETTING, EVENT_WIFI});

static ui_wifi_t Wifi_Shown(const WifiStatus& wifi) {
    switch (wifi.state) {
        case WIFI_CONNECTING:
            return UI_WIFI_CONNECTING;
        case WIFI_CONNECTED:
            return UI_WIFI_CONNECTED;
        case WIFI_FAILED:
            return wifi.failure == WIFI_NO_INTERNET ? UI_WIFI_NO_INTERNET : UI_WIFI_FAILED;
        default:
            return UI_WIFI_DISCONNECTED;
    }
}

// All settings that a screen shows. Those that did not change cost next to nothing
static void Show_Settings() {
    ui_QuickSettingsScreen_set_volume(SETTING_VOLUME.Get(), SETTING_MUTED.Get());
    ui_QuickSettingsScreen_set_brightness(SETTING_BRIGHTNESS.Get());
}

// Passes a value to the screens that show it. Also called with the newest event of each type when a
// screen opens, so only call functions here that set what a screen shows. They ignore closed screens.
static void Show(const Event& event) {
    switch (event.type) {
        case EVENT_CLOCK:
            ui_ClockScreen_set_time(event.clock.tm_hour, event.clock.tm_min);
            break;
        case EVENT_SETTING:
            Show_Settings();
            break;
        case EVENT_WIFI:
            ui_QuickSettingsScreen_set_wifi(Wifi_Shown(event.wifi));
            break;
        default:
            break;
    }
}

void ui_event_opened(void) {
    Show_Settings();
    Event event;
    if (!Events_Latest(EVENT_WIFI, &event)) {
        ui_QuickSettingsScreen_set_wifi(UI_WIFI_DISCONNECTED);  // The Wi-Fi service did not start, or not yet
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

    // No screen shows the battery yet, so log it once a minute
    static int last_minute = -1;
    if (event.type == EVENT_CLOCK && event.clock.tm_min != last_minute) {
        last_minute = event.clock.tm_min;
        Event latest;
        BatteryState battery = {0, BATTERY_UNKNOWN};
        if (Events_Latest(EVENT_BATTERY, &latest)) {
            battery = latest.battery;
        }
        printf("UI: %02d:%02d, battery %.2f V, ", event.clock.tm_hour, event.clock.tm_min, battery.volts);
        if (battery.percent == BATTERY_UNKNOWN) {
            printf("unknown %%\n");
        } else {
            printf("%d%%\n", battery.percent);
        }
    }
}

// Shows the message that has waited longest, unless one is open. That wakes the screen, or the message would be missed.
// While one is open, others do not wake the screen: if it is off, nobody has read the open one either.
static void Show_Message() {
    static Message message;
    if (ui_is_open(&ui_MessageDialog) || !Messages_Next(&message)) {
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
    Update_Light();
    Lvgl_Loop();

#if CONFIG_UI_SCREENSHOT
    Screenshot_Poll();
#endif
}
