/* Figma 58753:658 and 58753:669. Not in Figma: once the timer has rung it says "0:00", with Close and Again, and a sleep
 * timer says that the music stops. While that waits for the end of a song, Cancel is the only button */
#include <string.h>

#include "../ui.h"

#define CHECK_MS   30   /* About as often as LVGL draws, so that a short timer drains smoothly too */
#define RING_SIZE  340
#define RING_WIDTH 14
/* Degrees that a round end takes up. Figma has it inside the angle, and LVGL adds it */
#define ROUND_END  2
#define CANCEL_X   62
#define BUTTON_WIDTH 112
#define TOO_EARLY_MS 500  /* A tap this soon after RingingScreen went was a second one on its Stop */

/* Valid only while the screen is open */
static lv_obj_t * s_ring;
static lv_obj_t * s_time;
static lv_obj_t * s_caption;
static lv_obj_t * s_cancel;  /* The labels of the buttons */
static lv_obj_t * s_main;
static lv_timer_t * s_check;

static ui_timer_t s_timer;   /* What it shows */
static uint32_t s_covered;   /* When RingingScreen was last over it */

static void set_text(lv_obj_t * label, const char * text)
{
    if(strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);  /* Or it is drawn again */
}

static void show_ring(void)
{
    const int angle = ui_timer_angle(&s_timer);
    if(angle == 0) {
        if(!lv_obj_has_flag(s_ring, LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(s_ring, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if(lv_obj_has_flag(s_ring, LV_OBJ_FLAG_HIDDEN)) lv_obj_clear_flag(s_ring, LV_OBJ_FLAG_HIDDEN);
    /* The last of it is a dot */
    const uint16_t end = (uint16_t)LV_MAX(angle - ROUND_END, ROUND_END + 1);
    if(lv_arc_get_angle_end(s_ring) != end) lv_arc_set_end_angle(s_ring, end);
}

/* The button that this label is on */
static lv_obj_t * button_of(lv_obj_t * label)
{
    return lv_obj_get_parent(lv_obj_get_parent(label));
}

static void show(void)
{
    char text[32];
    show_ring();
    ui_format_timer(text, sizeof(text), &s_timer);
    set_text(s_time, text);

    const bool paused = s_timer.state == UI_TIMER_PAUSED;
    const bool over = s_timer.state == UI_TIMER_FINISHED || s_timer.state == UI_TIMER_NONE;
    if(paused) {
        lv_snprintf(text, sizeof(text), "Paused");
    }
    else if(!over && s_timer.end != UI_TIMER_RINGS) {
        lv_snprintf(text, sizeof(text), s_timer.end == UI_TIMER_STOPS_MUSIC ? "until the music stops" : "until this song ends");
    }
    else if(s_timer.seconds == 0) {
        text[0] = '\0';
    }
    else {
        lv_snprintf(text, sizeof(text), "of ");
        ui_format_duration(text + 3, sizeof(text) - 3, s_timer.seconds);
    }
    if(strcmp(lv_label_get_text(s_caption), text) != 0) {
        lv_label_set_text(s_caption, text);
        lv_obj_set_style_text_color(s_caption, paused ? ui_colors.text : ui_colors.text_blue, 0);
    }
    set_text(s_cancel, over ? "Close" : "Cancel");
    set_text(s_main, over ? "Again" : paused ? "Resume" : "Pause");

    /* The end of a song cannot be put off */
    const bool alone = !over && s_timer.end == UI_TIMER_STOPS_AFTER_SONG;
    lv_obj_t * main_button = button_of(s_main);
    if(lv_obj_has_flag(main_button, LV_OBJ_FLAG_HIDDEN) == alone) return;
    if(alone) lv_obj_add_flag(main_button, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(main_button, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_x(button_of(s_cancel), alone ? (LV_HOR_RES - BUTTON_WIDTH) / 2 : CANCEL_X);
}

/* The screen may be closed when this returns */
static void update(void)
{
    ui_timer_t now;
    ui_event_timer_now(&now);
    /* Cancelled, or it rang a while ago. An overlay goes first, because ui_back would close that. Opened by its name
     * without a timer, the screen stays */
    if(now.state == UI_TIMER_NONE && s_timer.state != UI_TIMER_NONE) {
        if(ui_has_overlay()) return;
        s_timer = now;
        ui_back();
        return;
    }
    s_timer = now;
    show();
}

static void on_check(lv_timer_t * check)
{
    LV_UNUSED(check);
    if(ui_is_open(&ui_RingingScreen)) s_covered = lv_tick_get();
    update();
}

static bool too_early(void)
{
    return lv_tick_elaps(s_covered) < TOO_EARLY_MS;
}

/* Close does the same, so that a timer that rang is not offered again */
static void on_cancel(lv_event_t * e)
{
    LV_UNUSED(e);
    if(too_early()) return;
    if(s_timer.state == UI_TIMER_NONE) {
        ui_back();
        return;
    }
    ui_event_timer_cancel();
    update();
}

static void on_main(lv_event_t * e)
{
    LV_UNUSED(e);
    if(too_early()) return;
    switch(s_timer.state) {
        case UI_TIMER_RUNNING:
            ui_event_timer_pause();
            break;
        case UI_TIMER_PAUSED:
            ui_event_timer_resume();
            break;
        default:
            ui_event_timer_start(s_timer.seconds);
            break;
    }
    update();
}

/* A centred text of a Figma layer */
static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                           lv_coord_t height, const char * layer)
{
    lv_obj_t * label = ui_add_text(parent, style, "", x, y, width, height);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    UI_NAME(lv_obj_get_parent(label), layer);
    LV_UNUSED(layer);
    return label;
}

/* Returns its label */
static lv_obj_t * add_button(lv_obj_t * screen, lv_coord_t x, lv_color_t color, lv_color_t pressed, lv_event_cb_t clicked,
                             const char * layer, const char * label_layer)
{
    lv_obj_t * button = lv_obj_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(button, x, 216);
    lv_obj_set_size(button, BUTTON_WIDTH, 48);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_color(button, pressed, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    UI_NAME(button, layer);
    LV_UNUSED(layer);
    return add_text(button, &ui_style_text_key, 0, 12, BUTTON_WIDTH, 24, label_layer);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 58753:660 */
    lv_obj_t * track = lv_obj_create(screen);
    lv_obj_remove_style_all(track);
    lv_obj_clear_flag(track, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(track, 10, 10);
    lv_obj_set_size(track, RING_SIZE, RING_SIZE);
    lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(track, RING_WIDTH, 0);
    lv_obj_set_style_border_color(track, ui_colors.track, 0);
    lv_obj_set_style_border_opa(track, LV_OPA_COVER, 0);
    UI_NAME(track, "RingTrack");

    /* Figma 58753:661. It starts at the top, and its other end comes back to there */
    s_ring = lv_arc_create(screen);
    lv_obj_remove_style_all(s_ring);
    lv_obj_clear_flag(s_ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_ring, 10, 10);
    lv_obj_set_size(s_ring, RING_SIZE, RING_SIZE);
    lv_arc_set_rotation(s_ring, 270);
    lv_arc_set_bg_angles(s_ring, 0, 360);
    lv_arc_set_angles(s_ring, ROUND_END, ROUND_END + 1);
    lv_obj_set_style_arc_width(s_ring, 0, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_ring, RING_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_ring, ui_colors.accent, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_ring, true, LV_PART_INDICATOR);
    UI_NAME(s_ring, "RingTimeLeft");

    /* Figma 58753:663 and 58753:664 */
    s_time = add_text(screen, &ui_style_text_time, 60, 120, 240, 47, "TimeLeft");
    s_caption = add_text(screen, &ui_style_text_body, 60, 172, 240, 23, "Caption");
    lv_obj_set_style_text_font(s_caption, &ui_font_mogra_19, 0);

    /* Figma 58753:665 to 58753:668 */
    s_cancel = add_button(screen, CANCEL_X, ui_colors.accent_soft, ui_colors.accent_mid, on_cancel, "CancelButton",
                          "CancelLabel");
    s_main = add_button(screen, 186, ui_colors.text_blue, ui_colors.accent, on_main, "MainButton", "MainLabel");
    lv_obj_set_style_text_color(s_main, ui_colors.background, 0);

    /* Figma 58753:684 */
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, &ui_img_mascot_timer);
    lv_obj_set_pos(mascot, 148, 44);
    UI_NAME(mascot, "Mascot");

    s_covered = lv_tick_get() - TOO_EARLY_MS;
    ui_event_timer_now(&s_timer);
    show();
    s_check = lv_timer_create(on_check, CHECK_MS, NULL);
}

static void destroy(void)
{
    lv_timer_del(s_check);
}

const ui_screen_t ui_TimerRunningScreen = {
    .name = "TimerRunningScreen",
    .create = create,
    .destroy = destroy,
};
