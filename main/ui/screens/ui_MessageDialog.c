#include "../ui.h"

/* An error stays long enough to notice it and read it slowly: 9 seconds for "No SD card" */
#define NOTICE_MS      4000
#define READ_LETTER_MS 70

#define TOO_EARLY_MS   500  /* A touch this soon after the dialog appeared was meant for what was there before */
#define MAX_LINES      4
#define TICK_MS        250

static ui_message_t s_message;  /* Its strings are valid only in create() */

/* Valid only while the dialog is open */
static lv_obj_t * s_dialog;
static lv_timer_t * s_timer;    /* NULL for a question */
static int32_t s_time_left;     /* ms */
static uint32_t s_opened;

/* ---- Closing ---- */
static void destroy(void)
{
    if(s_timer) lv_timer_del(s_timer);
    s_timer = NULL;
    s_message = (ui_message_t){0};
}

static void close(bool confirmed)
{
    void (*closed)(bool) = s_message.closed;
    ui_close_message();
    if(closed) closed(confirmed);
}

static void on_main(lv_event_t * e)
{
    LV_UNUSED(e);
    close(true);
}

static void on_cancel(lv_event_t * e)
{
    LV_UNUSED(e);
    close(false);
}

static bool swipe(lv_dir_t direction)
{
    if(direction == LV_DIR_TOP) close(false);
    return true;
}

static void on_press(lv_event_t * e)
{
    if(lv_tick_elaps(s_opened) < TOO_EARLY_MS) lv_indev_wait_release(lv_event_get_indev(e));
}

static void on_tick(lv_timer_t * timer)
{
    /* Time does not count while something that opened later covers the dialog, such as an alarm */
    if(lv_obj_get_index(s_dialog) + 1 < lv_obj_get_child_cnt(lv_obj_get_parent(s_dialog))) return;
    s_time_left -= (int32_t)timer->period;
    if(s_time_left <= 0) close(false);
}

/* ---- Creating ---- */
static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, const char * text)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_label_set_text(label, text);
    return label;
}

/* LVGL counts the space at the end of a line, so centred lines are a little too far left. This makes each a line break.
 * Returns the height of the text. */
static lv_coord_t break_lines(lv_obj_t * label, const lv_font_t * font, lv_coord_t width)
{
    char * line = lv_label_get_text(label);  /* The label's own copy */
    lv_coord_t height = 0;
    while(line[0]) {
        const uint32_t length = _lv_txt_get_next_line(line, font, 0, width, NULL, LV_TEXT_FLAG_NONE);
        line += length;
        if(line[0] && line[-1] == ' ') line[-1] = '\n';
        height = (lv_coord_t)(height + font->line_height);
    }
    return height;
}

static lv_obj_t * add_picture(lv_obj_t * screen, const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(screen);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

/* Returns its label */
static lv_obj_t * add_button(lv_obj_t * screen, lv_coord_t x, const char * text, lv_color_t color, lv_event_cb_t clicked)
{
    const lv_coord_t width = 122, height = 48;
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(button, x, 252);
    lv_obj_set_size(button, width, height);
    lv_obj_add_event_cb(button, on_press, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t * label = add_text(button, &ui_style_text_key, text);
    lv_point_t size;
    lv_txt_get_size(&size, text, &ui_font_mogra_20, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_size(label, LV_MIN(size.x, width - 16), ui_font_mogra_20.line_height);
    lv_obj_center(label);
    return label;
}

static void create(lv_obj_t * screen)
{
    const bool question = s_message.cancel != NULL;
    const char * title = s_message.title ? s_message.title : "";
    const char * text = s_message.text ? s_message.text : "";

    s_dialog = screen;
    s_opened = lv_tick_get();
    lv_obj_add_event_cb(screen, on_press, LV_EVENT_PRESSED, NULL);
    UI_NAME(screen, "Background");

    /* Figma 58713:237, 58713:238, 58713:239 */
    lv_obj_t * mascot = add_picture(screen, &ui_img_mascot_small, 184, 24);
    UI_NAME(mascot, "Mascot");
    lv_obj_t * bubble = add_picture(screen, &ui_img_speech_bubble, 122, 14);
    UI_NAME(bubble, "SpeechBubble");
    lv_obj_t * speech = add_text(screen, &ui_style_text_body, question ? "?" : "!");
    lv_obj_add_style(speech, &ui_style_text_black, 0);
    lv_obj_set_pos(speech, 137, 18);
    lv_obj_set_size(speech, 32, ui_font_mogra_23.line_height);
    UI_NAME(speech, "SpeechText");

    /* Figma 58713:240 */
    lv_obj_t * title_label = add_text(screen, &ui_style_text_title, title);
    lv_obj_set_pos(title_label, 40, 88);
    lv_obj_set_size(title_label, 280, ui_font_mogra_28.line_height);
    UI_NAME(title_label, "Title");

    /* Figma 58713:241 */
    const lv_coord_t width = 304;
    lv_obj_t * text_label = add_text(screen, &ui_style_text_body, text);
    const lv_coord_t height = break_lines(text_label, &ui_font_mogra_23, width);
    lv_obj_set_pos(text_label, 28, 130);
    lv_obj_set_size(text_label, width, LV_MIN(height, MAX_LINES * ui_font_mogra_23.line_height));
    UI_NAME(text_label, "Message");

    /* Figma 58713:242, and 58713:251 and 58713:253 for a question */
    if(question) {
        lv_obj_t * cancel = add_button(screen, 52, s_message.cancel, ui_colors.accent_soft, on_cancel);
        UI_NAME(lv_obj_get_parent(cancel), "CancelButton");
        UI_NAME(cancel, "CancelLabel");
        LV_UNUSED(cancel);
    }
    lv_obj_t * main = add_button(screen, question ? 186 : 119, s_message.button ? s_message.button : "OK",
                                 ui_colors.text_blue, on_main);
    lv_obj_set_style_text_color(main, ui_colors.background, 0);
    UI_NAME(lv_obj_get_parent(main), "MainButton");
    UI_NAME(main, "MainLabel");

    if(!question) {
        s_time_left = NOTICE_MS + READ_LETTER_MS * (int32_t)(_lv_txt_get_encoded_length(title) + _lv_txt_get_encoded_length(text));
        s_timer = lv_timer_create(on_tick, TICK_MS, NULL);
    }

    LV_UNUSED(mascot);
    LV_UNUSED(bubble);
}

void ui_MessageDialog_open(const ui_message_t * message)
{
    if(ui_is_open(&ui_MessageDialog)) return;
    s_message = *message;
    ui_open(&ui_MessageDialog);
}

void ui_MessageDialog_close(void)
{
    if(ui_is_open(&ui_MessageDialog)) close(false);
}

const ui_screen_t ui_MessageDialog = {
    .name = "MessageDialog",
    .create = create,
    .destroy = destroy,
    .swipe = swipe,
    .message = true,
};
