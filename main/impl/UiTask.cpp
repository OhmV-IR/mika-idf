#include "UiTask.h"

#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "Screenshot.h"

#include "ui.h"  // LVGL UI (main/ui)

// List every event the screens show
static EventInbox s_inbox("UI", {EVENT_BATTERY, EVENT_CLOCK});

// Passes a value to the screens that show it. Also called with the newest event of each type when a
// screen opens, so only call functions here that set what a screen shows. They ignore closed screens.
static void Show(const Event& event) {
    switch (event.type) {
        case EVENT_CLOCK:
            ui_ClockScreen_set_time(event.clock.tm_hour, event.clock.tm_min);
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

bool Ui_Start() {
    Backlight_Init();
    bool lcd_ready = LCD_Init();
    Set_Backlight(100);
    Lvgl_Init();

    ui_init();
    return lcd_ready;
}

void Ui_Loop() {
    Event event;
    while (s_inbox.Receive(&event, 0)) {
        OnEvent(event);
    }
    Lvgl_Loop();

#if CONFIG_UI_SCREENSHOT
    Screenshot_Poll();
#endif
}
