/* Not drawn in Figma. Made of the same rows as the other settings pages. */
#include "../ui.h"

/* Valid only while the screen is open */
static lv_obj_t * s_limit;

#if CONFIG_MIKA_TONE
#define MOST_DB 6  /* As TONE_MOST_DB in main/include/AudioEngine.h */
#define BANDS   3
#define NOT_SHOWN (MOST_DB + 1)

/* Valid only while the screen is open */
static lv_obj_t * s_tone[BANDS];
static int s_decibels[BANDS];  /* What each slider says */

/* The sliders go from 0 to 100, with 0 dB in the middle */
static int decibels_at(int percent)
{
    return (percent * 2 * MOST_DB + 50) / 100 - MOST_DB;
}

static int percent_at(int decibels)
{
    return ((decibels + MOST_DB) * 100 + MOST_DB) / (2 * MOST_DB);
}

static void describe_decibels(int percent, char * text, size_t size)
{
    const int decibels = decibels_at(percent);
    lv_snprintf(text, (uint32_t)size, decibels > 0 ? "+%d dB" : "%d dB", decibels);
}

static void moved(int band, int percent, void (*set)(int decibels))
{
    s_decibels[band] = decibels_at(percent);
    set(s_decibels[band]);
}

static void on_bass(int percent) { moved(0, percent, ui_event_set_bass); }
static void on_mid(int percent) { moved(1, percent, ui_event_set_mid); }
static void on_treble(int percent) { moved(2, percent, ui_event_set_treble); }

static void on_reset(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_reset_tone();  /* The sliders follow the settings */
}

static void add_tone(lv_obj_t * list)
{
    static const ui_slider_t TONE[BANDS] = {
        { .label = "Bass",   .moved = on_bass,   .describe = describe_decibels },
        { .label = "Mid",    .moved = on_mid,    .describe = describe_decibels },
        { .label = "Treble", .moved = on_treble, .describe = describe_decibels },
    };
    static const char * const ROWS[BANDS] = { "BassRow", "MidRow", "TrebleRow" };

    for(int i = 0; i < BANDS; i++) {
        s_tone[i] = ui_SettingsList_add_slider(list, &TONE[i]);
        s_decibels[i] = NOT_SHOWN;  /* The slider is at its lowest until the settings are filled in */
        UI_NAME(s_tone[i], ROWS[i]);
    }
    LV_UNUSED(ROWS);
    lv_obj_t * reset = ui_SettingsList_add_choice(list, "Reset tone", on_reset, NULL);
    UI_NAME(reset, "ResetRow");
    LV_UNUSED(reset);
}

void ui_SoundSettingsScreen_set_tone(int bass, int mid, int treble)
{
    if(!ui_is_open(&ui_SoundSettingsScreen)) return;
    const int decibels[BANDS] = { bass, mid, treble };
    for(int i = 0; i < BANDS; i++) {
        /* Not when the slider says so already, or the handle would jump from under the finger to the middle of its step */
        if(decibels[i] == s_decibels[i]) continue;
        s_decibels[i] = decibels[i];
        ui_SettingsRow_set_percent(s_tone[i], percent_at(decibels[i]));
    }
}
#endif

static void create(lv_obj_t * screen)
{
    static const ui_slider_t LIMIT = { .label = "Volume limit", .lowest = 20, .moved = ui_event_set_volume_limit };

    lv_obj_t * list = ui_SettingsList_create(screen, "Sound");
#if CONFIG_MIKA_TONE
    add_tone(list);
#endif
    s_limit = ui_SettingsList_add_slider(list, &LIMIT);
    UI_NAME(s_limit, "LimitRow");
}

void ui_SoundSettingsScreen_set_volume_limit(int percent)
{
    if(!ui_is_open(&ui_SoundSettingsScreen)) return;
    ui_SettingsRow_set_percent(s_limit, percent);
}

const ui_screen_t ui_SoundSettingsScreen = {
    .name = "SoundSettingsScreen",
    .create = create,
};
