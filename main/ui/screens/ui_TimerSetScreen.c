/* Figma 58753:644 */
#include "../ui.h"

static uint32_t s_custom = 15 * 60;

/* ---- The running timer ----
 * TimerRunningScreen is opened here and nowhere else. This runs after a start, with started true, and when
 * TimerSetScreen opens while a timer runs or is paused, with started false. */
static void show_running_timer(bool started)
{
    /* TODO(ticket 1246): open TimerRunningScreen, in both cases. Until there is one, a start goes home, and the screen
     * that opens during a timer stays, so that another can be started */
    if(started) ui_open(&ui_NowPlayingScreen);
}

static void on_opened_during_timer(void * unused)
{
    LV_UNUSED(unused);
    show_running_timer(false);
}

static void start(uint32_t seconds)
{
    if(ui_event_timer_start(seconds)) show_running_timer(true);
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

static void on_preset(lv_event_t * e)
{
    const preset_t * preset = lv_event_get_user_data(e);
    start(preset->seconds);  /* The screen may be closed when this returns */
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

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 58753:646 */
    add_text(screen, &ui_style_text_title, "Timer", 60, 36, 240, 34, "Title");

    /* Figma 58753:647 to 58753:654 */
    for(size_t i = 0; i < sizeof(PRESETS) / sizeof(PRESETS[0]); i++) {
        const preset_t * preset = &PRESETS[i];
        lv_obj_t * button = add_button(screen, preset->x, preset->y, 122, 56, ui_colors.accent_soft,
                                       ui_colors.accent_mid);
        lv_obj_add_event_cb(button, on_preset, LV_EVENT_CLICKED, (void *)preset);
        UI_NAME(button, preset->layer);
        lv_obj_t * label = add_text(button, &ui_style_text_body, preset->text, 0, 15, 122, 27, preset->label_layer);
        lv_obj_add_style(label, &ui_style_text_black, 0);
    }

    /* Figma 58753:655, 58753:656 */
    lv_obj_t * custom = add_button(screen, 100, 230, 160, 48, ui_colors.text_blue, ui_colors.accent);
    lv_obj_add_event_cb(custom, on_custom, LV_EVENT_CLICKED, NULL);
    UI_NAME(custom, "CustomButton");
    lv_obj_t * label = add_text(custom, &ui_style_text_key, "Custom", 0, 12, 160, 24, "CustomLabel");
    lv_obj_set_style_text_color(label, ui_colors.background, 0);

    /* Figma 58753:657, the same picture as on the settings lists */
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, &ui_img_mascot_settings);
    lv_obj_set_pos(mascot, 158, 292);
    UI_NAME(mascot, "Mascot");

    /* Not from here, because the screen manager is still opening this screen */
    if(ui_event_timer_active()) lv_async_call(on_opened_during_timer, NULL);
}

static void destroy(void)
{
    lv_async_call_cancel(on_opened_during_timer, NULL);
}

void ui_TimerSetScreen_set_custom(uint32_t seconds)
{
    s_custom = seconds;
}

const ui_screen_t ui_TimerSetScreen = {
    .name = "TimerSetScreen",
    .create = create,
    .destroy = destroy,
};
