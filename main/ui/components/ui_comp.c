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

void ui_format_duration(char * text, size_t size, uint32_t seconds)
{
    static const char * const UNITS[] = {"h", "min", "s"};
    const int parts[] = {(int)(seconds / 3600), (int)(seconds / 60 % 60), (int)(seconds % 60)};
    size_t length = 0;
    text[0] = '\0';
    for(int i = 0; i < 3; i++) {
        if(parts[i] == 0 || length >= size) continue;
        length += (size_t)lv_snprintf(text + length, size - length, "%s%d %s", length ? " " : "", parts[i], UNITS[i]);
    }
}
