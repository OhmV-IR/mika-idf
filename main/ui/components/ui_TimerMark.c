/* Figma 58753:680 */
#include "ui_TimerMark.h"

#include <string.h>

#include "../ui.h"

#define CHECK_MS   100
#define WIDTH      83
#define HEIGHT     28
#define TEXT_X     27  /* Of the box that the time is in the middle of */
#define TEXT_WIDTH 49
#define RING_WIDTH 4
#define REACH      10  /* Around it, because it is small */

/* Its children, in this order */
enum { RING, TIME };

void ui_format_time_left(char * text, size_t size, uint32_t ms)
{
    const int seconds = (int)(ms / 1000 + (ms % 1000 != 0));
    if(seconds < 3600) lv_snprintf(text, size, "%d:%02d", seconds / 60, seconds % 60);
    else lv_snprintf(text, size, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
}

void ui_format_timer(char * text, size_t size, const ui_timer_t * timer)
{
    if(timer->end == UI_TIMER_STOPS_AFTER_SONG && timer->seconds == 0) lv_snprintf(text, size, "--:--");
    else ui_format_time_left(text, size, timer->left_ms);
}

int ui_timer_angle(const ui_timer_t * timer)
{
    const uint64_t whole = (uint64_t)timer->seconds * 1000;
    if(timer->left_ms == 0 || whole == 0) return 0;
    return LV_CLAMP(1, (int)((360 * (uint64_t)timer->left_ms + whole / 2) / whole), 360);
}

static void update(lv_obj_t * mark)
{
    ui_timer_t timer;
    ui_event_timer_now(&timer);
    if(timer.state == UI_TIMER_NONE) {
        if(!lv_obj_has_flag(mark, LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(mark, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if(lv_obj_has_flag(mark, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(mark, LV_OBJ_FLAG_HIDDEN);
        UI_NAME(mark, "TimerMark");  /* Only now, because the frames of the screens do not have it */
    }

    lv_obj_t * ring = lv_obj_get_child(mark, RING);
    const uint16_t angle = (uint16_t)ui_timer_angle(&timer);
    if(lv_arc_get_angle_end(ring) != angle) lv_arc_set_end_angle(ring, angle);

    char text[16];
    ui_format_timer(text, sizeof(text), &timer);
    lv_obj_t * time = lv_obj_get_child(mark, TIME);
    if(strcmp(lv_label_get_text(time), text) == 0) return;
    lv_label_set_text(time, text);
    /* From 10 hours on, the time is wider than in Figma, and so is the mark */
    lv_point_t size;
    lv_txt_get_size(&size, text, &ui_font_mogra_12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const lv_coord_t width = LV_MAX(size.x, TEXT_WIDTH);
    lv_obj_set_width(time, width);
    lv_obj_set_width(mark, WIDTH + width - TEXT_WIDTH);
}

static void on_check(lv_timer_t * check)
{
    update(check->user_data);
}

static void on_deleted(lv_event_t * e)
{
    lv_timer_del(lv_event_get_user_data(e));
}

static void on_clicked(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_TimerRunningScreen);
}

lv_obj_t * ui_TimerMark_create(lv_obj_t * parent)
{
    lv_obj_t * mark = lv_obj_create(parent);
    lv_obj_remove_style_all(mark);
    lv_obj_clear_flag(mark, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(mark, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(mark, WIDTH, HEIGHT);
    lv_obj_set_ext_click_area(mark, REACH);
    lv_obj_set_style_radius(mark, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(mark, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_color(mark, ui_colors.accent_mid, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(mark, on_clicked, LV_EVENT_CLICKED, NULL);

    /* Figma 58753:681 and 58753:682 */
    lv_obj_t * ring = lv_arc_create(mark);
    lv_obj_remove_style_all(ring);
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(ring, 8, 6);
    lv_obj_set_size(ring, 16, 16);
    lv_arc_set_rotation(ring, 270);  /* It starts at the top */
    lv_arc_set_bg_angles(ring, 0, 360);
    lv_arc_set_angles(ring, 0, 0);
    lv_obj_set_style_arc_width(ring, RING_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_color(ring, ui_colors.track, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring, RING_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(ring, ui_colors.text_blue, LV_PART_INDICATOR);

    /* Figma 58753:683 */
    lv_obj_t * time = lv_label_create(mark);
    lv_obj_add_style(time, &ui_style_text_small, 0);
    lv_obj_add_style(time, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(time, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(time, "");
    lv_obj_set_pos(time, TEXT_X, 7);
    lv_obj_set_width(time, TEXT_WIDTH);

    lv_timer_t * check = lv_timer_create(on_check, CHECK_MS, mark);
    lv_obj_add_event_cb(mark, on_deleted, LV_EVENT_DELETE, check);
    update(mark);
    return mark;
}
