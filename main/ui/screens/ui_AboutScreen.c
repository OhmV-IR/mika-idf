#include "../ui.h"

/* Valid only while the screen is open */
static lv_obj_t * s_version;
#if CONFIG_MIKA_BATTERY
static lv_obj_t * s_battery;
#endif

static void on_licences(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_LicencesScreen);
}

static void on_factory_reset(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_factory_reset();
}

static void create(lv_obj_t * screen)
{
    /* Figma 58716:473 */
    lv_obj_t * list = ui_SettingsList_create(screen, "About");
    s_version = ui_SettingsList_add_value(list, "Version", "");
#if CONFIG_MIKA_BATTERY
    s_battery = ui_SettingsList_add_value(list, "Battery", "unknown");
    UI_NAME(s_battery, "BatteryRow");
#endif
    lv_obj_t * licences = ui_SettingsList_add_open(list, NULL, "Licences", NULL, on_licences, NULL);
    lv_obj_t * reset = ui_SettingsList_add_open(list, NULL, "Factory reset", NULL, on_factory_reset, NULL);
    UI_NAME(s_version, "VersionRow");
    UI_NAME(licences, "LicencesRow");
    UI_NAME(reset, "FactoryResetRow");
    LV_UNUSED(licences);
    LV_UNUSED(reset);
}

void ui_AboutScreen_set_version(const char * version)
{
    if(!ui_is_open(&ui_AboutScreen)) return;
    ui_SettingsRow_set_value(s_version, version);
}

#if CONFIG_MIKA_BATTERY
void ui_AboutScreen_set_battery(int percent)
{
    if(!ui_is_open(&ui_AboutScreen)) return;
    char text[16] = "unknown";
    if(percent >= 0) lv_snprintf(text, sizeof(text), "%d%%", percent);
    ui_SettingsRow_set_value(s_battery, text);
}
#endif

const ui_screen_t ui_AboutScreen = {
    .name = "AboutScreen",
    .create = create,
};
