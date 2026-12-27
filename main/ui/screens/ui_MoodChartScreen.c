/* Placeholder: only the name of the screen, until ticket 1257 builds it from Figma 129:264. */
#include "../ui.h"

static void create(lv_obj_t * screen)
{
    lv_obj_t * label = lv_label_create(screen);
    lv_obj_add_style(label, &ui_style_text_body, 0);
    lv_label_set_text_static(label, "MoodChartScreen");
    lv_obj_center(label);
}

const ui_screen_t ui_MoodChartScreen = {
    .name = "MoodChartScreen",
    .create = create,
};
