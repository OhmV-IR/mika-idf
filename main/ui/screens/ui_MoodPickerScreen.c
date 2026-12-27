/* Placeholder: only the name of the screen, until ticket 1256 builds it from Figma 129:262. */
#include "../ui.h"

static void create(lv_obj_t * screen)
{
    lv_obj_t * label = lv_label_create(screen);
    lv_obj_add_style(label, &ui_style_text_body, 0);
    lv_label_set_text_static(label, "MoodPickerScreen");
    lv_obj_center(label);
}

const ui_screen_t ui_MoodPickerScreen = {
    .name = "MoodPickerScreen",
    .create = create,
};
