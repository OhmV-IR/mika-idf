#include "../ui.h"

static void on_tap(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_Relax_start();  /* This screen is gone now */
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    lv_obj_add_event_cb(screen, on_tap, LV_EVENT_CLICKED, NULL);

    /* Figma 31:161. Its light changes no colour by more than 1 of 255, so nothing is drawn. The object is
     * only here to be compared with the layer */
    lv_obj_t * glow = lv_obj_create(screen);
    lv_obj_remove_style_all(glow);
    lv_obj_clear_flag(glow, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(glow, -19, 0);
    lv_obj_set_size(glow, 360, 360);
    UI_NAME(glow, "Glow");

    /* Figma 110:203 */
    lv_obj_t * start = ui_CurvedTitle_create(screen, &(ui_curved_title_t){
        .text = "Tap to start", .style = &ui_style_text_title, .size = 28.125f,
        .x = 77.625f, .y = 16.875f, .width = 196.875f, .height = 128.25f,
    });
    UI_NAME(start, "StartText");
    LV_UNUSED(start);

    /* Figma 110:195 */
    lv_obj_t * ready = lv_label_create(screen);
    lv_obj_add_style(ready, &ui_style_text_instruction, 0);
    lv_obj_set_style_text_align(ready, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(ready, "Ready to\nrelax");
    lv_obj_set_pos(ready, 92, 135);
    lv_obj_set_size(ready, 168, 118);
    UI_NAME(ready, "ReadyText");
}

const ui_screen_t ui_RelaxStartScreen = {
    .name = "RelaxStartScreen",
    .create = create,
};
