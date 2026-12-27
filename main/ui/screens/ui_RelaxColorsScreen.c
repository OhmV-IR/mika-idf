#include "../ui.h"

#define LOOKING_MS (30 * 1000)

static uint32_t s_time;     /* ms in the active phase */
static bool s_finger_down;  /* At the last tick */
static bool s_slid_here;    /* This touch began on RelaxControls, and slid off to cancel. It is not a tap on the picture */

static void on_press(lv_event_t * e)
{
    LV_UNUSED(e);
    s_slid_here = s_finger_down;
}

static void on_tap(lv_event_t * e)
{
    LV_UNUSED(e);
    if(s_slid_here) return;
    ui_Relax_finish(false);  /* Before the instruction has gone, taps do not get here */
}

static void start(void)
{
    s_time = 0;
    s_finger_down = false;
#ifdef UI_SIM
    /* The instruction is hidden now, and the frame of the active phase does not have it */
    lv_obj_t * plate = lv_obj_get_child(lv_scr_act(), 1);
    UI_NAME(plate, NULL);
    UI_NAME(lv_obj_get_child(plate, 0), NULL);
#endif
}

static void tick(uint32_t ms)
{
    s_finger_down = lv_indev_get_next(NULL)->proc.state == LV_INDEV_STATE_PRESSED;
    s_time += ms;
    if(s_time >= LOOKING_MS) ui_Relax_finish(false);
}

static void create(lv_obj_t * screen)
{
    lv_obj_add_event_cb(screen, on_press, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(screen, on_tap, LV_EVENT_CLICKED, NULL);

    /* Figma 58775:1052 and 58775:1056, a circle there. This fills the corners too, so that they do not show while the
     * screen slides */
    lv_obj_t * picture = lv_img_create(screen);
    lv_img_set_src(picture, &ui_img_relax_colours);
    UI_NAME(picture, "ColorImage");

    /* Figma 58775:1054 */
    lv_obj_t * plate = lv_obj_create(screen);
    lv_obj_remove_style_all(plate);
    lv_obj_clear_flag(plate, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(plate, ui_colors.background, 0);
    lv_obj_set_style_bg_opa(plate, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(plate, 40, 0);
    lv_obj_set_pos(plate, 44, 116);
    lv_obj_set_size(plate, 272, 140);
    UI_NAME(plate, "TextPlate");

    /* Figma 58775:1053, on the plate so that both fade together */
    lv_obj_t * text = lv_label_create(plate);
    lv_obj_add_style(text, &ui_style_text_instruction, 0);
    lv_obj_add_style(text, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(text, "Name all the\ncolours you\ncan see.");
    /* 1 px off the layer's box, because Figma places the lines between two pixels, 40.5 px apart */
    lv_obj_set_style_text_line_space(text, 1, 0);
    lv_obj_set_pos(text, 10, 11);
    lv_obj_set_size(text, 253, 152);
    UI_NAME(text, "Instruction");

    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = plate, .start = start, .tick = tick });
}

const ui_screen_t ui_RelaxColorsScreen = {
    .name = "RelaxColorsScreen",
    .create = create,
};
