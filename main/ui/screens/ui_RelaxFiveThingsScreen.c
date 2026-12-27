/* Placeholder: only shows the instruction, and then waits to be skipped. Its content is still to be built from Figma. */
#include "../ui.h"

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 57:209 */
    lv_obj_t * text = lv_label_create(screen);
    lv_obj_add_style(text, &ui_style_text_instruction, 0);
    lv_obj_add_style(text, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(text, "Name 5 things\nyou can see");
    lv_obj_set_pos(text, 32, 145);
    lv_obj_set_size(text, 306, 141);
    UI_NAME(text, "Instruction");

    /* The text stays during the active phase, so nothing fades */
    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = NULL, .waits = true });
}

const ui_screen_t ui_RelaxFiveThingsScreen = {
    .name = "RelaxFiveThingsScreen",
    .create = create,
};
