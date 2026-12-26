// Stands in for LVGL and main/ui in ui_task_tests.cpp: only what UiTask.cpp uses
#pragma once
#include <cstdint>

enum lv_indev_state_t { LV_INDEV_STATE_RELEASED, LV_INDEV_STATE_PRESSED };
#define LV_INDEV_STATE_REL LV_INDEV_STATE_RELEASED
#define LV_INDEV_STATE_PR LV_INDEV_STATE_PRESSED

struct lv_indev_data_t {
    lv_indev_state_t state;
};
struct lv_indev_drv_t {
    void (*read_cb)(lv_indev_drv_t* driver, lv_indev_data_t* data);
};
struct lv_indev_t {
    lv_indev_drv_t* driver;
};
lv_indev_t* lv_indev_get_next(lv_indev_t* indev);
lv_indev_t* lv_indev_get_act();
void lv_indev_wait_release(lv_indev_t* indev);

struct ui_screen_t {
    const char* name;
};
struct ui_message_t {
    const char* title;
    const char* text;
    const char* button;
    const char* cancel;
    void (*closed)(bool confirmed);
};
enum ui_card_t { UI_CARD_READY, UI_CARD_NONE, UI_CARD_UNREADABLE, UI_CARD_UNKNOWN };
struct ui_storage_t {
    ui_card_t card;
    uint32_t card_used_kb, card_free_kb;
    bool internal_ready;
    uint32_t internal_used_kb, internal_free_kb;
};
enum ui_light_t { UI_LIGHT_ON, UI_LIGHT_DIMMED, UI_LIGHT_OFF };

extern const ui_screen_t ui_MessageDialog;
void ui_init();
bool ui_is_open(const ui_screen_t* screen);
void ui_event_opened();
void ui_ClockScreen_set_time(int hour, int minute);
void ui_ClockScreen_set_24_hour(bool on);
void ui_AlarmHourScreen_set_24_hour(bool on);
void ui_TimezoneScreen_refresh();
void ui_AboutScreen_set_version(const char* version);
void ui_AboutScreen_set_battery(int percent);
void ui_DisplaySettingsScreen_set_brightness(int percent);
void ui_DisplaySettingsScreen_set_times(int dim_after, int off_after);
void ui_StorageScreen_set(const ui_storage_t* storage);
void ui_MessageDialog_open(const ui_message_t* message);
void ui_MessageDialog_set_light(ui_light_t light);
void ui_MessageDialog_ignore_finger();
