/* The startup screen, which is empty without CONFIG_MIKA_WELCOME. ui_startup_done() leaves it. */
#include "../ui.h"

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
#if CONFIG_MIKA_WELCOME

    /* Figma 122:211. The text is taller than its Figma box, so the label sits in an object of the box's size */
    lv_obj_t * hello = lv_obj_create(screen);
    lv_obj_remove_style_all(hello);
    lv_obj_add_flag(hello, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_clear_flag(hello, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(hello, 110, 114);
    lv_obj_set_size(hello, 141, 66);
    lv_obj_t * label = lv_label_create(hello);
    lv_obj_set_style_text_font(label, &ui_font_festive_79, 0);
    lv_obj_set_style_text_color(label, ui_colors.text, 0);
    lv_obj_set_style_text_letter_space(label, 4, 0);
    lv_label_set_text(label, "hello");
    UI_NAME(hello, "Hello");
#endif
}

/* Startup is over before LVGL first reads a touch, so only tests swipe here */
static bool swipe(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    ui_open(&ui_ClockScreen);
    return true;
}

const ui_screen_t ui_WelcomeScreen = {
    .name = "WelcomeScreen",
    .create = create,
    .swipe = swipe,
};
