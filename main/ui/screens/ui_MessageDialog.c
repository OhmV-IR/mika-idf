#include "../ui.h"

#include <string.h>

/* An error stays long enough to notice it and read it slowly: 9 seconds for "No SD card" */
#define NOTICE_MS      4000
#define READ_LETTER_MS 70

#define TOO_EARLY_MS   500  /* A touch this soon after the dialog became visible was meant for what was there before */
#define MAX_LINES      4

/* A finger counts as lifted only after being gone this long, and for this many reads, because the UI task can be too busy
 * to read for a while. The touch driver already keeps a finger through reads that fail for a short time. This is on top of
 * that, as an answer may erase everything: for reads that fail for longer, and a chip that misses a finger for a moment. */
#define LIFTED_MS      100
#define LIFTED_READS   4

#define WATCH_MS       10   /* Less than LVGL's time between two reads of the touch panel, so that none is missed */

static ui_message_t s_message;  /* Its strings are valid only in create() */
static ui_light_t s_light = UI_LIGHT_ON;

/* Valid only while the dialog is open */
static lv_obj_t * s_dialog;
static lv_obj_t * s_main, * s_cancel;  /* The buttons. s_cancel is NULL for an error */
static lv_timer_t * s_timer;
static int32_t s_time, s_time_left;    /* ms, for an error */
static uint32_t s_watched;             /* When on_watch last ran */
static bool s_usable;                  /* Nothing covers the dialog, and the display is on */
static uint32_t s_usable_since;

/* ---- The finger ----
 * An answer may erase everything, so it is not left to LVGL's clicks. Those also come when the finger slid off the button
 * or was there before the button was, and when the touch panel misses a finger that rests on it. Here a
 * button counts only if the finger went down on it after the dialog was usable for a while, stayed on it, and is really
 * gone. Otherwise nothing happens. */
static struct {
    bool down;
    bool in_time;         /* It went down when the dialog had been usable for long enough, and that did not change since */
    lv_obj_t * button;    /* The one it went down on, or NULL when it left that or swiped */
    int missed;           /* How many reads in a row saw no finger */
    uint32_t missed_since;
    uint32_t read;        /* When the touch panel was last read */
} s_finger;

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

static bool swipe(lv_dir_t direction)
{
    s_finger.button = NULL;
    if(direction == LV_DIR_TOP && s_finger.in_time) close(false);
    return true;
}

/* ---- Watching the finger ---- */
static bool is_on(const lv_obj_t * button, const lv_point_t * point)
{
    lv_area_t area;
    if(!button) return false;
    lv_obj_get_coords(button, &area);
    return _lv_area_is_point_on(&area, point, 0);
}

/* Returns the button that was pressed, if any, once for each touch */
static lv_obj_t * watch_finger(void)
{
    const lv_indev_t * indev = lv_indev_get_next(NULL);  /* The touch panel is the only input device */
    if(!indev || indev->driver->read_timer->last_run == s_finger.read) return NULL;
    const uint32_t read_before = s_finger.read;  /* A new finger can have come at any time since then */
    s_finger.read = indev->driver->read_timer->last_run;

    /* What was read, even while the screen manager ignores the touch */
    if(indev->proc.state == LV_INDEV_STATE_PRESSED) {
        const lv_point_t * point = &indev->proc.types.pointer.act_point;
        if(!s_finger.down) {
            s_finger.down = true;
            s_finger.in_time = (int32_t)(read_before - s_usable_since) >= TOO_EARLY_MS;
            s_finger.button = !s_finger.in_time ? NULL : is_on(s_main, point) ? s_main : is_on(s_cancel, point) ? s_cancel : NULL;
        }
        else if(!is_on(s_finger.button, point)) {
            s_finger.button = NULL;
        }
        s_finger.missed = 0;
        return NULL;
    }

    if(!s_finger.down) return NULL;
    if(s_finger.missed++ == 0) s_finger.missed_since = s_finger.read;
    if(s_finger.missed < LIFTED_READS || s_finger.read - s_finger.missed_since < LIFTED_MS) return NULL;
    s_finger.down = false;
    return s_finger.button;
}

/* A button looks pressed while letting go would press it */
static void show_pressed(lv_obj_t * button)
{
    if(!button) return;
    if(s_finger.down && s_finger.button == button) lv_obj_add_state(button, LV_STATE_PRESSED);
    else lv_obj_clear_state(button, LV_STATE_PRESSED);
}

static void on_watch(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    const int32_t passed = (int32_t)lv_tick_elaps(s_watched);
    s_watched = lv_tick_get();

    /* Something that opened later may cover the dialog, such as an alarm */
    const bool covered = lv_obj_get_index(s_dialog) + 1 < lv_obj_get_child_cnt(lv_obj_get_parent(s_dialog));
    const bool hidden = covered || s_light == UI_LIGHT_OFF;
    const bool was_usable = s_usable;
    s_usable = !hidden && s_light == UI_LIGHT_ON;
    if(!s_usable || !was_usable) {
        s_usable_since = s_watched;
        ui_MessageDialog_ignore_finger();
    }

    const lv_obj_t * pressed = watch_finger();
    show_pressed(s_main);
    show_pressed(s_cancel);
    if(pressed) {
        close(pressed == s_main);
        return;
    }
    if(s_cancel) return;  /* A question waits */
    if(hidden) {
        s_time_left = s_time;
        return;
    }
    s_time_left -= LV_MIN(passed, 250);  /* Less if the UI was too busy to show anything */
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
static lv_obj_t * add_button(lv_obj_t * screen, lv_coord_t x, const char * text, lv_color_t color)
{
    const lv_coord_t width = 122, height = 48;
    lv_obj_t * button = lv_obj_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);  /* on_watch takes care of touches */
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(button, x, 252);
    lv_obj_set_size(button, width, height);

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
    s_usable = true;  /* on_watch corrects it */
    s_usable_since = s_watched = lv_tick_get();
    memset(&s_finger, 0, sizeof(s_finger));
    s_finger.down = true;  /* Until proved otherwise, a finger has been there since before the dialog */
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
    lv_obj_t * text_label = add_text(screen, &ui_style_text_body, "");
    lv_label_set_long_mode(text_label, LV_LABEL_LONG_WRAP);  /* Or a line break in the text would be cut off with dots now */
    lv_label_set_text(text_label, text);
    const lv_coord_t height = break_lines(text_label, &ui_font_mogra_23, width);
    lv_obj_set_pos(text_label, 28, 130);
    lv_obj_set_size(text_label, width, LV_MIN(height, MAX_LINES * ui_font_mogra_23.line_height));
    lv_label_set_long_mode(text_label, LV_LABEL_LONG_DOT);
    UI_NAME(text_label, "Message");

    /* Figma 58713:242, and 58713:251 and 58713:253 for a question */
    s_cancel = NULL;
    if(question) {
        lv_obj_t * cancel = add_button(screen, 52, s_message.cancel, ui_colors.accent_soft);
        s_cancel = lv_obj_get_parent(cancel);
        UI_NAME(s_cancel, "CancelButton");
        UI_NAME(cancel, "CancelLabel");
    }
    lv_obj_t * main = add_button(screen, question ? 186 : 119, s_message.button ? s_message.button : "OK", ui_colors.text_blue);
    lv_obj_set_style_text_color(main, ui_colors.background, 0);
    s_main = lv_obj_get_parent(main);
    UI_NAME(s_main, "MainButton");
    UI_NAME(main, "MainLabel");

    s_time = s_time_left = NOTICE_MS + READ_LETTER_MS * (int32_t)(_lv_txt_get_encoded_length(title) + _lv_txt_get_encoded_length(text));
    s_timer = lv_timer_create(on_watch, WATCH_MS, NULL);

    LV_UNUSED(mascot);
    LV_UNUSED(bubble);
}

void ui_MessageDialog_open(const ui_message_t * message)
{
    if(ui_is_open(&ui_MessageDialog)) return;
    s_message = *message;
    ui_open(&ui_MessageDialog);
}

void ui_MessageDialog_set_light(ui_light_t light)
{
    if(light == s_light) return;
    s_light = light;
    s_usable = false;  /* So that on_watch notices, also if it changes back at once */
    ui_MessageDialog_ignore_finger();
}

void ui_MessageDialog_ignore_finger(void)
{
    s_finger.in_time = false;
    s_finger.button = NULL;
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
