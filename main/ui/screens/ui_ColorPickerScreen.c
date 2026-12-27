/* Placeholder: only shows that the button of a message opens it. Its content is still to be built from Figma. */
#include "../ui.h"

static void create(lv_obj_t * screen)
{
    lv_obj_t * title = lv_label_create(screen);
    lv_obj_add_style(title, &ui_style_text_title, 0);
    lv_label_set_text(title, "Colours");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -20);

    lv_obj_t * hint = lv_label_create(screen);
    lv_obj_add_style(hint, &ui_style_text_label, 0);
    lv_label_set_text(hint, "Coming soon");
    lv_obj_align(hint, LV_ALIGN_CENTER, 0, 20);
}

const ui_screen_t ui_ColorPickerScreen = {
    .name = "ColorPickerScreen",
    .create = create,
};
