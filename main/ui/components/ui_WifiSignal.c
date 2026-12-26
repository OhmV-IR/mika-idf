#include "../ui.h"

/* From the bottom up, so that the level is how many are lit */
static const struct {
    const lv_img_dsc_t * image;
    lv_coord_t x, y;
} PARTS[] = {
    {&ui_img_wifi_dot, 43, 72},
    {&ui_img_wifi_inner_arc, 19, 45},
    {&ui_img_wifi_outer_arc, 0, 18},
};
#define PART_COUNT (sizeof(PARTS) / sizeof(PARTS[0]))

lv_obj_t * ui_WifiSignal_create(lv_obj_t * parent)
{
    lv_obj_t * signal = lv_obj_create(parent);
    lv_obj_remove_style_all(signal);
    lv_obj_clear_flag(signal, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(signal, 108, 108);
    for(size_t i = 0; i < PART_COUNT; i++) {
        lv_obj_t * part = lv_img_create(signal);
        lv_img_set_src(part, PARTS[i].image);
        lv_obj_set_pos(part, PARTS[i].x, PARTS[i].y);
        lv_obj_set_style_img_recolor_opa(part, LV_OPA_COVER, 0);
    }
    ui_WifiSignal_set_level(signal, 0);
    return signal;
}

void ui_WifiSignal_set_level(lv_obj_t * signal, uint8_t level)
{
    for(size_t i = 0; i < PART_COUNT; i++) {
        lv_obj_set_style_img_recolor(lv_obj_get_child(signal, (int32_t)i), i < level ? ui_colors.icon : ui_colors.accent, 0);
    }
}
