#include "ui_RelaxControls.h"

#include "../ui.h"

#define BUTTON 44  /* px */
#define ICON   24

static lv_obj_t * add_button(lv_obj_t * controls, lv_coord_t x, const lv_img_dsc_t * image, lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_obj_create(controls);
    lv_obj_remove_style_all(button);
    /* Without PRESS_LOCK, a line that begins on a button and leaves it does not click it, but goes to the activity */
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent_mid, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_pos(button, x, 0);
    lv_obj_set_size(button, BUTTON, BUTTON);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t * icon = lv_img_create(button);
    lv_img_set_src(icon, image);
    lv_obj_set_style_img_recolor(icon, ui_colors.text_blue, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
    lv_obj_set_pos(icon, (BUTTON - ICON) / 2, (BUTTON - ICON) / 2);
    return button;
}

lv_obj_t * ui_RelaxControls_create(lv_obj_t * parent, lv_event_cb_t leave, lv_event_cb_t skip)
{
    /* Figma 58773:871 */
    lv_obj_t * controls = lv_obj_create(parent);
    lv_obj_remove_style_all(controls);
    lv_obj_clear_flag(controls, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);  /* Beside the buttons, touches go through */
    lv_obj_set_pos(controls, 130, 290);
    lv_obj_set_size(controls, 100, BUTTON);
    UI_NAME(controls, "RelaxControls");

    add_button(controls, 0, &ui_img_relax_leave, leave);  /* Figma 58773:872 */
    add_button(controls, 56, &ui_img_relax_skip, skip);   /* Figma 58773:875 */
    return controls;
}
