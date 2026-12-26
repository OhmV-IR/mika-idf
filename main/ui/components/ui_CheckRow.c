#include "../ui.h"

#define TICK_SIZE   14
#define TICK_BORDER 2  /* 1.5 in Figma */
#define TEXT_X      20

static void show_tick(lv_obj_t * row)
{
    lv_obj_set_style_bg_opa(lv_obj_get_child(row, 0), ui_CheckRow_is_ticked(row) ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
}

static void on_changed(lv_event_t * e)
{
    show_tick(lv_event_get_target(e));
}

lv_obj_t * ui_CheckRow_create(lv_obj_t * parent, const char * text, bool ticked)
{
    /* Figma 58698:324 */
    lv_obj_t * row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CHECKABLE);  /* LVGL ticks and unticks it when it is tapped */
    lv_obj_set_size(row, 180, 32);
    if(ticked) lv_obj_add_state(row, LV_STATE_CHECKED);

    /* Figma 58698:325 */
    lv_obj_t * tick = lv_obj_create(row);
    lv_obj_remove_style_all(tick);
    lv_obj_clear_flag(tick, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(tick, 1, 9);
    lv_obj_set_size(tick, TICK_SIZE, TICK_SIZE);
    lv_obj_set_style_radius(tick, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(tick, TICK_BORDER, 0);
    lv_obj_set_style_border_color(tick, ui_colors.text_blue, 0);
    lv_obj_set_style_border_opa(tick, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(tick, ui_colors.text_blue, 0);

    /* Figma 58698:326 */
    lv_obj_t * label = lv_label_create(row);
    lv_obj_add_style(label, &ui_style_text_label, 0);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, TEXT_X, 6);

    lv_obj_add_event_cb(row, on_changed, LV_EVENT_VALUE_CHANGED, NULL);  /* The first, so before the caller's */
    show_tick(row);
    return row;
}

bool ui_CheckRow_is_ticked(const lv_obj_t * row)
{
    return lv_obj_has_state(row, LV_STATE_CHECKED);
}

void ui_CheckRow_set(lv_obj_t * row, const char * text, bool ticked)
{
    lv_label_set_text(lv_obj_get_child(row, 1), text);
    if(ticked) lv_obj_add_state(row, LV_STATE_CHECKED);
    else lv_obj_clear_state(row, LV_STATE_CHECKED);
    show_tick(row);
}

void ui_CheckRow_cut_long_text(lv_obj_t * row)
{
    lv_obj_t * label = lv_obj_get_child(row, 1);
    lv_obj_update_layout(row);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_size(label, (lv_coord_t)(lv_obj_get_width(row) - TEXT_X),
                    lv_obj_get_style_text_font(label, 0)->line_height);
}
