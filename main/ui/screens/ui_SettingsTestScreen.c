/* A test, not a screen of the design: see ui_SettingsTestScreen.h */
#include "../ui.h"

#if defined(UI_SIM) || CONFIG_UI_SETTINGS_TEST

static lv_obj_t * s_user_data, * s_settings;  /* Valid only while the screen is open */
static lv_timer_t * s_timer;

static void on_save(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_test_save();
}

static void on_open(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_SettingsScreen);
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    ui_event_test_look();
}

static void create(lv_obj_t * screen)
{
    lv_obj_t * list = ui_SettingsList_create(screen, "Settings test");
    s_user_data = ui_SettingsList_add_value(list, "User data", "...");
    s_settings = ui_SettingsList_add_value(list, "Settings", "...");
    ui_SettingsList_add_open(list, NULL, "Save something", NULL, on_save, NULL);
    ui_SettingsList_add_open(list, NULL, "Open settings", NULL, on_open, NULL);
    s_timer = lv_timer_create(on_timer, 1000, NULL);
    ui_event_test_look();
}

static void destroy(void)
{
    lv_timer_del(s_timer);
}

void ui_SettingsTestScreen_set(bool user_data_stored, bool settings_stored)
{
    if(!ui_is_open(&ui_SettingsTestScreen)) return;
    ui_SettingsRow_set_value(s_user_data, user_data_stored ? "stored" : "none stored");
    ui_SettingsRow_set_value(s_settings, settings_stored ? "stored" : "none stored");
}

const ui_screen_t ui_SettingsTestScreen = {
    .name = "SettingsTestScreen",
    .create = create,
    .destroy = destroy,
};

#endif
