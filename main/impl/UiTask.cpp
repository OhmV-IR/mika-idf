#include "UiTask.h"

#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "Messages.h"
#include "UsbCommands.h"

#include "ui.h"  // LVGL UI (main/ui)

// List every event the screens show
static EventInbox s_inbox("UI", {EVENT_BATTERY, EVENT_CLOCK, EVENT_MESSAGE, EVENT_WIFI});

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

// Passes a value to the screens that show it. Also called with the newest event of each type when a
// screen opens, so only call functions here that set what a screen shows. They ignore closed screens.
static void Show(const Event& event) {
    switch (event.type) {
        case EVENT_CLOCK:
            ui_ClockScreen_set_time(event.clock.tm_hour, event.clock.tm_min);
            break;
        case EVENT_WIFI:
            Show_Wifi(event.wifi);
            break;
        default:
            break;
    }
}

void ui_event_opened(void) {
    Event event;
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
    UsbCommands_RunOnUi();
#endif
}
