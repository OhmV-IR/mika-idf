/* Not drawn in Figma: made of the same rows as the other pages */
#include "../ui.h"

#define MEASURE_MS 2000

/* Valid only while the screen is open */
#if CONFIG_MIKA_MUSIC
static lv_obj_t * s_card_used, * s_card_free;
#endif
static lv_obj_t * s_internal_used, * s_internal_free;
static lv_timer_t * s_timer;
static bool s_waiting;  /* For an answer. Asking again before that would only make a slow card slower */

static const char * size_text(uint32_t kb)
{
    static const char * const UNITS[] = { "KB", "MB", "GB" };
    static char text[24];
    uint32_t size = kb, tenths = 0;
    int unit = 0;
    for(; size >= 1024 && unit < 2; unit++) {
        tenths = size % 1024 * 10 / 1024;
        size /= 1024;
    }
    if(unit == 0) lv_snprintf(text, sizeof(text), "%u %s", (unsigned)size, UNITS[unit]);
    else lv_snprintf(text, sizeof(text), "%u.%u %s", (unsigned)size, (unsigned)tenths, UNITS[unit]);
    return text;
}

static void ask(void)
{
    if(s_waiting) return;
    s_waiting = true;
    ui_event_measure_storage();
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    ask();
}

static void create(lv_obj_t * screen)
{
    lv_obj_t * list = ui_SettingsList_create(screen, "Storage");
#if CONFIG_MIKA_MUSIC
    s_card_used = ui_SettingsList_add_value(list, "SD card used", "...");
    s_card_free = ui_SettingsList_add_value(list, "SD card free", "...");
#endif
    s_internal_used = ui_SettingsList_add_value(list, "Internal used", "...");
    s_internal_free = ui_SettingsList_add_value(list, "Internal free", "...");
    s_timer = lv_timer_create(on_timer, MEASURE_MS, NULL);
    s_waiting = false;
    ask();
}

static void destroy(void)
{
    lv_timer_del(s_timer);
}

/* Two rows, or only one that says what is wrong */
static void show(lv_obj_t * used, lv_obj_t * free, const char * label, uint32_t used_kb, uint32_t free_kb, const char * problem)
{
    char text[32];
    lv_snprintf(text, sizeof(text), problem ? "%s" : "%s used", label);
    ui_SettingsRow_set_label(used, text);
    ui_SettingsRow_set_value(used, problem ? problem : size_text(used_kb));
    ui_SettingsRow_set_visible(free, problem == NULL);
    if(!problem) ui_SettingsRow_set_value(free, size_text(free_kb));
}

void ui_StorageScreen_set(const ui_storage_t * storage)
{
    if(!ui_is_open(&ui_StorageScreen)) return;
    s_waiting = false;
#if CONFIG_MIKA_MUSIC
    static const char * const CARD_PROBLEMS[] = {
        [UI_CARD_READY] = NULL,
        [UI_CARD_NONE] = "no card",
        [UI_CARD_UNREADABLE] = "not readable",
        [UI_CARD_UNKNOWN] = "not available",
    };
    show(s_card_used, s_card_free, "SD card", storage->card_used_kb, storage->card_free_kb, CARD_PROBLEMS[storage->card]);
#endif
    show(s_internal_used, s_internal_free, "Internal", storage->internal_used_kb, storage->internal_free_kb,
         storage->internal_ready ? NULL : "not available");
}

const ui_screen_t ui_StorageScreen = {
    .name = "StorageScreen",
    .create = create,
    .destroy = destroy,
};
