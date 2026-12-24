#include "ui_comp.h"

lv_obj_t * ui_add_text(lv_obj_t * parent, lv_style_t * style, const char * text,
                       lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_add_flag(box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    lv_obj_t * label = lv_label_create(box);
    lv_obj_add_style(label, style, 0);
    lv_label_set_text(label, text);
    return label;
}
