#include "../ui.h"

static void on_again(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_Relax_start();  /* This screen is gone now */
}

static void on_done(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_back();
}

static lv_obj_t * add_text(lv_obj_t * screen, lv_style_t * style, const char * text, lv_coord_t x, lv_coord_t y,
                           lv_coord_t width)
{
    lv_obj_t * label = lv_label_create(screen);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(label, text);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, width);
    return label;
}

/* Returns its label */
static lv_obj_t * add_button(lv_obj_t * screen, lv_coord_t x, const char * text, lv_color_t color, lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_obj_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(button, x, 252);
    lv_obj_set_size(button, 122, 48);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    return add_text(button, &ui_style_text_key, text, 0, 12, 122);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 58775:1127 */
    lv_obj_t * title = add_text(screen, &ui_style_text_title, "All done", 60, 15, 240);
    UI_NAME(title, "Title");

    /* Figma 58775:1128 */
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, &ui_img_mascot4);
    lv_obj_set_pos(mascot, 135, 50);
    UI_NAME(mascot, "Mascot");

    /* Figma 58775:1129 */
    lv_obj_t * message = add_text(screen, &ui_style_text_body,
                                  "That was a nice\nbreak. Take the\ncalm with you. :)", 40, 156, 280);
    UI_NAME(message, "Message");

    /* Figma 58775:1132 */
    lv_obj_t * again = add_button(screen, 52, "Again", ui_colors.accent_soft, on_again);
    UI_NAME(lv_obj_get_parent(again), "AgainButton");
    UI_NAME(again, "AgainLabel");

    /* Figma 58775:1134 */
    lv_obj_t * done = add_button(screen, 186, "Done", ui_colors.text_blue, on_done);
    lv_obj_set_style_text_color(done, ui_colors.background, 0);
    UI_NAME(lv_obj_get_parent(done), "DoneButton");
    UI_NAME(done, "DoneLabel");

    LV_UNUSED(title);
    LV_UNUSED(message);
    LV_UNUSED(again);
}

const ui_screen_t ui_RelaxEndScreen = {
    .name = "RelaxEndScreen",
    .create = create,
};
