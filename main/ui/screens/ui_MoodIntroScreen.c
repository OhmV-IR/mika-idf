#include "../ui.h"

#define TOO_EARLY_MS 500  /* A tap this soon after the device asked was meant for what was there before */
#define TOUCH_AROUND 10   /* The button is only 40 px high, and a tap next to it starts */

/* Valid only while a screen of these is open */
static lv_obj_t * s_screen;
static lv_obj_t * s_button;  /* NULL if there is none */
static uint32_t s_opened;

static bool too_early(void)
{
    return ui_is_open(&ui_MoodAskedScreen) && lv_tick_elaps(s_opened) < TOO_EARLY_MS;
}

static void on_start(lv_event_t * e)
{
    LV_UNUSED(e);
    if(!too_early()) ui_open(&ui_MoodPickerScreen);
}

static void on_later(lv_event_t * e)
{
    LV_UNUSED(e);
    if(too_early()) return;
    ui_event_mood_skip();
    ui_back();
}

static void on_chart(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_MoodChartScreen);
}

static lv_obj_t * add_text(lv_obj_t * screen, const char * text)
{
    lv_obj_t * label = lv_label_create(screen);
    lv_obj_add_style(label, &ui_style_text_title, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(label, text);
    return label;
}

/* Figma 58773:884, 58773:892. Its label is the only child */
static lv_obj_t * add_button(const char * text, lv_event_cb_t clicked)
{
    s_button = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_button);
    lv_obj_clear_flag(s_button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_button, 120, 252);
    lv_obj_set_size(s_button, 120, 40);
    lv_obj_set_ext_click_area(s_button, TOUCH_AROUND);
    lv_obj_set_style_radius(s_button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_button, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_color(s_button, ui_colors.accent_mid, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(s_button, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(s_button, clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t * label = lv_label_create(s_button);
    lv_obj_add_style(label, &ui_style_text_label, 0);
    lv_obj_add_style(label, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(label, text);
    lv_obj_set_pos(label, 0, 10);
    lv_obj_set_width(label, 120);
    return label;
}

static void create(lv_obj_t * screen)
{
    s_screen = screen;
    s_button = NULL;
    s_opened = lv_tick_get();
    UI_NAME(screen, "Background");
    lv_obj_add_event_cb(screen, on_start, LV_EVENT_CLICKED, NULL);

    /* Figma 112:302, 58773:880, 58773:888 */
    lv_obj_t * question = ui_CurvedTitle_create(screen, &(ui_curved_title_t){
        .text = "How is your", .style = &ui_style_text_title, .size = 28.125f,
        .x = 87.75f, .y = 22.5f, .width = 184.5f, .height = 87.75f,
    });
    UI_NAME(question, "QuestionLine1");
    LV_UNUSED(question);

    /* Figma 112:304, 58773:881, 58773:889 */
    lv_obj_t * going = add_text(screen, "day going");
    lv_obj_set_pos(going, 88, 53);
    lv_obj_set_size(going, 195, 57);
    UI_NAME(going, "QuestionLine2");

    /* Figma 112:307, 58773:883, 58773:891 */
    lv_obj_t * promise = add_text(screen, "It will only take 1\nminute I promise.\n:P");
    lv_obj_set_pos(promise, 63, 138);
    lv_obj_set_size(promise, 248, 126);
    UI_NAME(promise, "PromiseText");

    /* Figma 112:306, 58773:882, 58773:890 */
    lv_obj_t * start = add_text(screen, "Click to start");
    lv_obj_set_pos(start, 63, 303);
    lv_obj_set_size(start, 234, 40);
    UI_NAME(start, "StartText");
}

static void create_asked(lv_obj_t * screen)
{
    create(screen);
    lv_obj_t * label = add_button("Not today", on_later);
    UI_NAME(s_button, "LaterButton");
    UI_NAME(label, "LaterLabel");
    LV_UNUSED(label);
}

static bool swipe_asked(lv_dir_t direction)
{
    if(direction == LV_DIR_RIGHT) ui_event_mood_skip();
    return false;  /* So a swipe right also goes back */
}

void ui_MoodIntroScreen_set_history(bool history)
{
    if(!ui_is_open(&ui_MoodIntroScreen) || history == (s_button != NULL)) return;
    if(!history) {
        lv_obj_del(s_button);
        s_button = NULL;
        return;
    }
    lv_obj_t * label = add_button("See chart", on_chart);
    UI_NAME(s_button, "ChartButton");
    UI_NAME(label, "ChartLabel");
    LV_UNUSED(label);
}

const ui_screen_t ui_MoodIntroScreen = {
    .name = "MoodIntroScreen",
    .create = create,
};

const ui_screen_t ui_MoodAskedScreen = {
    .name = "MoodAskedScreen",
    .create = create_asked,
    .swipe = swipe_asked,
};
