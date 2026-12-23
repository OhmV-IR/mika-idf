#include "UiTask.h"

#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "Screenshot.h"

#include "ui.h"  // LVGL UI (main/ui)

// List every event the screens show
static EventInbox s_inbox("UI", {EVENT_BATTERY, EVENT_CLOCK});

// Runs on the UI task, so it may call LVGL and the functions in main/ui
static void OnEvent(const Event& event) {
    // There are no screens yet, so log the time and battery once a minute
    static int last_minute = -1;
    if (event.type == EVENT_CLOCK && event.clock.tm_min != last_minute) {
        last_minute = event.clock.tm_min;
        Event battery;
        float volts = Events_Latest(EVENT_BATTERY, &battery) ? battery.battery.volts : 0;
        printf("UI: %02d:%02d, battery %.2f V\n", event.clock.tm_hour, event.clock.tm_min, volts);
    }
}

bool Ui_Start() {
    Backlight_Init();
    bool lcd_ready = LCD_Init();
    Set_Backlight(100);
    Lvgl_Init();

    // TODO: enable once main/ui has an implementation
    // ui_init();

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
