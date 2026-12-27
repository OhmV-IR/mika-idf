#include "../ui.h"

/* Seconds. The last time to turn off is longer than every time to dim, so there is always one to choose */
static const int DIM_TIMES[] = { 10, 20, 30, 60, 120, 300 };
static const int OFF_TIMES[] = { 60, 120, 300, 600, 1800, 3600 };
#define TIME_COUNT 6
_Static_assert(sizeof(DIM_TIMES) == TIME_COUNT * sizeof(int) && sizeof(OFF_TIMES) == TIME_COUNT * sizeof(int), "Count them");

static int s_dim_after, s_off_after;

/* Valid only while the screen is open */
static lv_obj_t * s_brightness, * s_dim, * s_turn_off;  /* On the page */
static lv_obj_t * s_list, * s_times[TIME_COUNT];        /* On a list of times */

static const char * time_text(int seconds)
{
    static char text[16];
    if(seconds < 60 || seconds % 60) lv_snprintf(text, sizeof(text), "%d sec", seconds);
    else if(seconds < 3600 || seconds % 3600) lv_snprintf(text, sizeof(text), "%d min", seconds / 60);
    else lv_snprintf(text, sizeof(text), seconds == 3600 ? "%d hour" : "%d hours", seconds / 3600);
    return text;
}

/* ---- The page ---- */
static void on_dim(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_DimAfterScreen);
}

static void on_turn_off(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_TurnOffAfterScreen);
}

static void create(lv_obj_t * screen)
{
    static const ui_slider_t BRIGHTNESS = { .label = "Brightness", .lowest = 5, .moved = ui_event_set_brightness };

    /* Figma 58716:444 */
    lv_obj_t * list = ui_SettingsList_create(screen, "Display");
    s_brightness = ui_SettingsList_add_slider(list, &BRIGHTNESS);
    s_dim = ui_SettingsList_add_open(list, NULL, "Dim after", "", on_dim, NULL);
    s_turn_off = ui_SettingsList_add_open(list, NULL, "Turn off after", "", on_turn_off, NULL);
    UI_NAME(s_brightness, "BrightnessRow");
    UI_NAME(s_dim, "DimRow");
    UI_NAME(s_turn_off, "TurnOffRow");
}

/* ---- Lists of times ----
 * Not drawn in Figma. The present time is marked, and tapping one chooses it and goes back. */
static void on_dim_time(lv_event_t * e)
{
    const int seconds = *(const int *)lv_event_get_user_data(e);
    /* Or the screen would turn off without dimming first. The page that this goes back to shows both times */
    if(s_off_after <= seconds) {
        int i = 0;
        while(OFF_TIMES[i] <= seconds) i++;
        ui_event_set_off_after(OFF_TIMES[i]);
    }
    ui_event_set_dim_after(seconds);
    ui_back();
}

static void on_off_time(lv_event_t * e)
{
    ui_event_set_off_after(*(const int *)lv_event_get_user_data(e));
    ui_back();
}

static void create_times(lv_obj_t * screen, const char * title, const int * times, lv_event_cb_t tapped)
{
    s_list = ui_SettingsList_create(screen, title);
    for(int i = 0; i < TIME_COUNT; i++) {
        s_times[i] = ui_SettingsList_add_choice(s_list, time_text(times[i]), tapped, (void *)&times[i]);
    }
}

static void create_dim_after(lv_obj_t * screen) { create_times(screen, "Dim after", DIM_TIMES, on_dim_time); }
static void create_turn_off_after(lv_obj_t * screen) { create_times(screen, "Turn off after", OFF_TIMES, on_off_time); }

static void mark(const int * times, int present)
{
    for(int i = 0; i < TIME_COUNT; i++) {
        const bool chosen = times[i] == present;
        if(chosen == lv_obj_has_state(s_times[i], LV_STATE_CHECKED)) continue;
        ui_SettingsRow_set_marked(s_times[i], chosen);
        if(chosen) ui_SettingsList_show(s_list, s_times[i]);
    }
}

/* ---- Present settings ---- */
void ui_DisplaySettingsScreen_set_brightness(int percent)
{
    if(!ui_is_open(&ui_DisplaySettingsScreen)) return;
    ui_SettingsRow_set_percent(s_brightness, percent);
}

void ui_DisplaySettingsScreen_set_times(int dim_after, int off_after)
{
    s_dim_after = dim_after;
    s_off_after = off_after;
    if(ui_is_open(&ui_DisplaySettingsScreen)) {
        ui_SettingsRow_set_value(s_dim, time_text(dim_after));
        ui_SettingsRow_set_value(s_turn_off, time_text(off_after));
    }
    if(ui_is_open(&ui_DimAfterScreen)) mark(DIM_TIMES, dim_after);
    if(ui_is_open(&ui_TurnOffAfterScreen)) {
        /* Only times that are longer than the time to dim */
        for(int i = 0; i < TIME_COUNT; i++) ui_SettingsRow_set_visible(s_times[i], OFF_TIMES[i] > dim_after);
        mark(OFF_TIMES, off_after);
    }
}

const ui_screen_t ui_DisplaySettingsScreen = {
    .name = "DisplaySettingsScreen",
    .create = create,
};

const ui_screen_t ui_DimAfterScreen = {
    .name = "DimAfterScreen",
    .create = create_dim_after,
};

const ui_screen_t ui_TurnOffAfterScreen = {
    .name = "TurnOffAfterScreen",
    .create = create_turn_off_after,
};
