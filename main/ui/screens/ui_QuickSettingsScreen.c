/* Placeholder: only shows that swiping down opens an overlay. Its content is still to be built from Figma. */
#include "../ui.h"

static void create(lv_obj_t * screen)
{
    lv_obj_t * title = lv_label_create(screen);
    lv_obj_add_style(title, &ui_style_text_title, 0);
    lv_label_set_text(title, "Quick settings");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -20);

    lv_obj_t * hint = lv_label_create(screen);
    lv_obj_add_style(hint, &ui_style_text_label, 0);
    lv_label_set_text(hint, "Swipe up to close");
    lv_obj_align(hint, LV_ALIGN_CENTER, 0, 20);
}

const ui_screen_t ui_QuickSettingsScreen = {
    .name = "QuickSettingsScreen",
    .create = create,
    .overlay = true,
};
