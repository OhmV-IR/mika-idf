/* Self-test screen: one correct version and three with a deliberate mistake. */
#include "fixture.h"
#include "components/ui_comp.h"

lv_obj_t * fixture_create(fixture_variant_t variant)
{
    lv_obj_t * scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x101820), 0);

    lv_obj_t * card = lv_obj_create(scr);
    lv_obj_remove_style_all(card);
    lv_obj_set_pos(card, 60, 90);
    lv_obj_set_size(card, 240, 180);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x243447), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    UI_NAME(card, "Card");

    if(variant != FIX_MISSING) {
        lv_obj_t * title = lv_label_create(card);
        lv_label_set_text(title, "Now playing");
        lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(title, lv_color_white(), 0);
        lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);
        UI_NAME(title, "Title");
    }

    lv_obj_t * btn = lv_obj_create(card);
    lv_obj_remove_style_all(btn);
    lv_obj_set_pos(btn, 90, variant == FIX_MOVED ? 86 : 80);
    lv_obj_set_size(btn, 60, 60);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(variant == FIX_COLOR ? 0xDD2B4A : 0x2BDDCE), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    UI_NAME(btn, "PlayButton");
    return scr;
}
