#include "../ui.h"

#include <string.h>

lv_obj_t * ui_QrCode_create(lv_obj_t * parent, lv_coord_t y, lv_coord_t size, lv_coord_t modules)
{
    lv_obj_t * card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(card, (lv_coord_t)((LV_HOR_RES - size) / 2), y);
    lv_obj_set_size(card, size, size);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_bg_color(card, lv_color_white(), 0);  /* Not from the theme: a code must be black on white */
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    UI_NAME(card, "QrCode");

    lv_obj_t * code = lv_qrcode_create(card, modules, lv_color_black(), lv_color_white());
    lv_obj_center(code);
    return code;
}

void ui_QrCode_set(lv_obj_t * code, const char * text)
{
    if(lv_qrcode_update(code, text, (uint32_t)strlen(text)) != LV_RES_OK) UI_ERROR("No QR code for %s", text);
}
