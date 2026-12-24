#include "../ui.h"

/* Kept while the next screen is open, for when the user comes back */
static int s_hour = 3;  /* As in Figma, for a screenshot of the device */
static void (*s_next)(int hour);

static lv_obj_t * s_value;  /* Valid only while the screen is open */

/* The text is taller than its Figma box, so the label sits in an object of the box's size */
static lv_obj_t * add_text(lv_obj_t * screen, lv_style_t * style, const char * text,
                           lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * box = lv_obj_create(screen);
    lv_obj_remove_style_all(box);
    lv_obj_add_flag(box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    lv_obj_t * label = lv_label_create(box);
    lv_obj_add_style(label, style, 0);
    lv_label_set_text(label, text);
    return label;
}

static void show_hour(void)
{
    lv_label_set_text_fmt(s_value, "%d", s_hour);
}

static void on_changed(int hour)
{
    s_hour = hour;
    show_hour();
}

/* The screen may be closed when this returns */
static void go_on(int hour)
{
    if(s_next) s_next(hour);
}

static bool swipe(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    go_on(s_hour);
    return true;
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 102:261. Longer hours grow to the left, away from the colon */
    s_value = add_text(screen, &ui_style_text_digits, "3", 128, 28, 33, 43);
    lv_obj_align(s_value, LV_ALIGN_TOP_RIGHT, lv_txt_get_width("3", 1, &ui_font_mogra_38, 0, LV_TEXT_FLAG_NONE) - 33, 0);
    show_hour();
    UI_NAME(lv_obj_get_parent(s_value), "HourValue");

    /* Figma 102:262, 102:257 */
    lv_obj_t * colon = add_text(screen, &ui_style_text_digits, ":", 161, 28, 33, 43);
    lv_obj_t * title = add_text(screen, &ui_style_text_step, "Hour", 150, 109, 180, 25);
    UI_NAME(lv_obj_get_parent(colon), "Colon");
    UI_NAME(lv_obj_get_parent(title), "StepTitle");
    LV_UNUSED(colon);
    LV_UNUSED(title);

    /* Figma 102:245, 102:247, 102:249, 102:251, 102:253, 58698:322 */
    lv_obj_t * picker = ui_NumberPicker_create(screen, &(ui_number_picker_t){
        .min = 1, .max = 12, .value = s_hour,
        .x = {36, 91.125f, 168.75f, 239.625f, 301.5f}, .y = 158.625f,
        .changed = on_changed, .tapped = go_on,
    });
#ifdef UI_SIM
    static const char * const NAMES[] = {"HourOption1", "HourOption2", "HourOption3", "HourOption4", "HourOption5"};
    for(int i = 0; i < UI_NUMBER_PICKER_SHOWN; i++) UI_NAME(lv_obj_get_child(picker, i), NAMES[i]);
    UI_NAME(lv_obj_get_child(picker, -1), "SelectionBox");
#endif
    LV_UNUSED(picker);
}

void ui_AlarmHourScreen_open(int hour, void (*next)(int hour))
{
    if(ui_is_open(&ui_AlarmHourScreen)) return;
    s_hour = LV_CLAMP(1, hour, 12);
    s_next = next;
    ui_open(&ui_AlarmHourScreen);
}

const ui_screen_t ui_AlarmHourScreen = {
    .name = "AlarmHourScreen",
    .create = create,
    .swipe = swipe,
};
