/* Figma 58753:644. Not in Figma: the "Stop music" button, in the mascot's place while there is something to stop, and
 * SleepTimerScreen that it opens, which is laid out the same */
#include "../ui.h"

#define FOR_SONG 0    /* In place of the seconds: until the song ends */
#define CHECK_MS 200  /* How often to look whether something plays */

static uint32_t s_custom = 15 * 60;

/* Valid only while one of the screens is open */
static lv_obj_t * s_mascot;
#if CONFIG_MIKA_SLEEP_TIMER
static lv_timer_t * s_check;
static lv_obj_t * s_stop_music;  /* Of TimerSetScreen */
static lv_obj_t * s_for_song;    /* Of SleepTimerScreen */

static uint32_t s_sleep_custom = 45 * 60;
#endif

/* Going back from the running timer leads home, and not to the screens that asked for the time */
static void show_running(bool started)
{
    if(started) ui_open_over(&ui_TimerRunningScreen, &UI_HOME);
}

static void start(uint32_t seconds)
{
    show_running(ui_event_timer_start(seconds));
}

/* ---- Buttons ---- */
typedef struct {
    uint32_t seconds;
    const char * text;
    const char * layer, * label_layer;
    lv_coord_t x, y;
} preset_t;

static const preset_t PRESETS[] = {
    {1 * 60,  "1 min",  "Preset1Button",  "Preset1Label",  52,  86},
    {5 * 60,  "5 min",  "Preset5Button",  "Preset5Label",  186, 86},
    {10 * 60, "10 min", "Preset10Button", "Preset10Label", 52,  154},
    {25 * 60, "25 min", "Preset25Button", "Preset25Label", 186, 154},
};
#define PRESET_COUNT (sizeof(PRESETS) / sizeof(PRESETS[0]))

/* The screen may be closed when these return */
static void on_preset(lv_event_t * e)
{
    const preset_t * preset = lv_event_get_user_data(e);
    start(preset->seconds);
}

/* Each time the user goes on from the last of the custom screens */
static void on_custom_time(uint32_t seconds)
{
    s_custom = seconds;
    ui_event_set_timer_custom((int)seconds);
    start(seconds);
}

static void on_custom(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_TimerCustom_open(s_custom, on_custom_time);
}

/* A centred text of a Figma layer, black unless a color is set on the label afterwards */
static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, const char * text, lv_coord_t x, lv_coord_t y,
                           lv_coord_t width, lv_coord_t height, const char * layer)
{
    lv_obj_t * label = ui_add_text(parent, style, text, x, y, width, height);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    UI_NAME(lv_obj_get_parent(label), layer);
    LV_UNUSED(layer);
    return label;
}

/* A pill that is all one touch target */
static lv_obj_t * add_button(lv_obj_t * screen, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height,
                             lv_color_t color, lv_color_t pressed)
{
    lv_obj_t * button = lv_obj_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_color(button, pressed, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    return button;
}

/* What both screens have. Returns the button of the last preset */
static lv_obj_t * create_choices(lv_obj_t * screen, const char * title, const preset_t * presets,
                                 lv_event_cb_t preset_clicked, lv_event_cb_t custom_clicked)
{
    UI_NAME(screen, "Background");

    /* Figma 58753:646 */
    add_text(screen, &ui_style_text_title, title, 60, 36, 240, 34, "Title");

    /* Figma 58753:647 to 58753:654 */
    lv_obj_t * button = NULL;
    for(size_t i = 0; i < PRESET_COUNT; i++) {
        const preset_t * preset = &presets[i];
        button = add_button(screen, preset->x, preset->y, 122, 56, ui_colors.accent_soft, ui_colors.accent_mid);
        lv_obj_add_event_cb(button, preset_clicked, LV_EVENT_CLICKED, (void *)preset);
        UI_NAME(button, preset->layer);
        const bool longer = preset->seconds == FOR_SONG;  /* Smaller, so that it fits */
        lv_obj_t * label = add_text(button, longer ? &ui_style_text_label : &ui_style_text_body, preset->text, 0,
                                    longer ? 18 : 15, 122, longer ? 20 : 27, preset->label_layer);
        lv_obj_add_style(label, &ui_style_text_black, 0);
    }

    /* Figma 58753:655, 58753:656 */
    lv_obj_t * custom = add_button(screen, 100, 230, 160, 48, ui_colors.text_blue, ui_colors.accent);
    lv_obj_add_event_cb(custom, custom_clicked, LV_EVENT_CLICKED, NULL);
    UI_NAME(custom, "CustomButton");
    lv_obj_t * label = add_text(custom, &ui_style_text_key, "Custom", 0, 12, 160, 24, "CustomLabel");
    lv_obj_set_style_text_color(label, ui_colors.background, 0);

    /* Figma 58753:657, the same picture as on the settings lists */
    s_mascot = lv_img_create(screen);
    lv_img_set_src(s_mascot, &ui_img_mascot_settings);
    lv_obj_set_pos(s_mascot, 158, 292);
    UI_NAME(s_mascot, "Mascot");
    return button;
}

/* ---- The sleep timer ---- */
#if CONFIG_MIKA_SLEEP_TIMER

/* In the same places. The song is the last */
static const preset_t SLEEP_PRESETS[PRESET_COUNT] = {
    {15 * 60,  "15 min",      "Sleep15Button",   "Sleep15Label",   52,  86},
    {30 * 60,  "30 min",      "Sleep30Button",   "Sleep30Label",   186, 86},
    {60 * 60,  "1 hour",      "Sleep60Button",   "Sleep60Label",   52,  154},
    {FOR_SONG, "End of song", "SleepSongButton", "SleepSongLabel", 186, 154},
};

static void start_sleep(uint32_t seconds)
{
    show_running(seconds == FOR_SONG ? ui_event_sleep_timer_start_for_song() : ui_event_sleep_timer_start(seconds));
}

static void on_sleep_preset(lv_event_t * e)
{
    const preset_t * preset = lv_event_get_user_data(e);
    start_sleep(preset->seconds);
}

static void on_sleep_custom_time(uint32_t seconds)
{
    s_sleep_custom = seconds;
    start_sleep(seconds);
}

static void on_sleep_custom(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_TimerCustom_open(s_sleep_custom, on_sleep_custom_time);
}

static void on_stop_music(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_SleepTimerScreen);
}

static void set_hidden(lv_obj_t * obj, bool hidden)
{
    if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;
    if(hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* There is only something to stop while it plays */
static void offer_stop_music(lv_timer_t * check)
{
    LV_UNUSED(check);
    const bool plays = ui_event_sound_on() != UI_SOUND_NONE;
    set_hidden(s_stop_music, !plays);
    if(plays) UI_NAME(s_stop_music, "StopMusicButton");  /* Only now, because the frame does not have it */
    set_hidden(s_mascot, plays);
}

static void add_stop_music(lv_obj_t * screen)
{
    s_stop_music = add_button(screen, 110, 288, 140, 40, ui_colors.accent_soft, ui_colors.accent_mid);
    lv_obj_add_event_cb(s_stop_music, on_stop_music, LV_EVENT_CLICKED, NULL);
    lv_obj_t * label = add_text(s_stop_music, &ui_style_text_label, "Stop music", 0, 10, 140, 20, NULL);
    lv_obj_add_style(label, &ui_style_text_black, 0);
    lv_obj_add_flag(s_stop_music, LV_OBJ_FLAG_HIDDEN);

    offer_stop_music(NULL);
    s_check = lv_timer_create(offer_stop_music, CHECK_MS, NULL);
}

/* The radio has no songs that end. The button then shows faded, and a tap does nothing */
static void offer_end_of_song(lv_timer_t * check)
{
    LV_UNUSED(check);
    const bool song = ui_event_sound_on() == UI_SOUND_MUSIC;
    if(lv_obj_has_flag(s_for_song, LV_OBJ_FLAG_CLICKABLE) == song) return;
    if(song) lv_obj_add_flag(s_for_song, LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_clear_flag(s_for_song, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t * label = lv_obj_get_child(lv_obj_get_child(s_for_song, 0), 0);
    lv_obj_set_style_text_opa(label, song ? LV_OPA_COVER : LV_OPA_40, 0);
}

static void create_sleep(lv_obj_t * screen)
{
    s_for_song = create_choices(screen, "Stop music", SLEEP_PRESETS, on_sleep_preset, on_sleep_custom);
    offer_end_of_song(NULL);
    s_check = lv_timer_create(offer_end_of_song, CHECK_MS, NULL);
}

static void destroy(void)
{
    lv_timer_del(s_check);
}
#endif

/* ---- The screens ---- */
static void create(lv_obj_t * screen)
{
    create_choices(screen, "Timer", PRESETS, on_preset, on_custom);
#if CONFIG_MIKA_SLEEP_TIMER
    add_stop_music(screen);
#endif
}

/* A timer that runs or is paused is shown first. Another can be started after cancelling it */
static const ui_screen_t * instead(void)
{
    return ui_event_timer_active() ? &ui_TimerRunningScreen : NULL;
}

void ui_TimerSetScreen_set_custom(uint32_t seconds)
{
    s_custom = seconds;
}

const ui_screen_t ui_TimerSetScreen = {
    .name = "TimerSetScreen",
    .create = create,
#if CONFIG_MIKA_SLEEP_TIMER
    .destroy = destroy,
#endif
    .instead = instead,
};

#if CONFIG_MIKA_SLEEP_TIMER
const ui_screen_t ui_SleepTimerScreen = {
    .name = "SleepTimerScreen",
    .create = create_sleep,
    .destroy = destroy,
    .instead = instead,
};
#endif
