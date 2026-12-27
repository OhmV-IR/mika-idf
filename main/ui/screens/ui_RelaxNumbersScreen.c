/* Placeholder: only shows the instruction, and then waits to be skipped. Its content is still to be built from Figma. */
#include "../ui.h"

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 61:268 */
    lv_obj_t * text = lv_label_create(screen);
    lv_obj_add_style(text, &ui_style_text_instruction, 0);
    lv_obj_add_style(text, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(text, "Find the\nnumbers 1-10");
    lv_obj_set_pos(text, 65, 136);
    lv_obj_set_size(text, 224, 117);
    UI_NAME(text, "Instruction");

    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = text, .waits = true });
}

const ui_screen_t ui_RelaxNumbersScreen = {
    .name = "RelaxNumbersScreen",
    .create = create,
};
