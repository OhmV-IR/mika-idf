#include "../ui.h"

/* Kept while the next screen is open, for when the user comes back */
static int s_hour = 3, s_minute = 3;  /* As in Figma, for a screenshot of the device */
static void (*s_next)(int hour, int minute);

static lv_obj_t * s_value;  /* Valid only while the screen is open */

static void show_minute(void)
{
    lv_label_set_text_fmt(s_value, "%02d", s_minute);
}

static void on_changed(int minute)
{
    s_minute = minute;
    show_minute();
}

/* The screen may be closed when this returns */
static void go_on(int minute)
{
    if(s_next) s_next(s_hour, minute);
}

static bool swipe(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    go_on(s_minute);
    return true;
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 122:213. Longer hours grow to the left, away from the colon */
    lv_obj_t * hour = ui_add_text(screen, &ui_style_text_digits, "", 115, 24, 33, 43);
    lv_obj_align(hour, LV_ALIGN_TOP_RIGHT, lv_txt_get_width("3", 1, &ui_font_mogra_38, 0, LV_TEXT_FLAG_NONE) - 33, 0);
    lv_label_set_text_fmt(hour, "%d", s_hour);
    UI_NAME(lv_obj_get_parent(hour), "HourValue");

    /* Figma 122:215, 122:241, 102:244 */
    lv_obj_t * colon = ui_add_text(screen, &ui_style_text_digits, ":", 147, 24, 33, 43);
    s_value = ui_add_text(screen, &ui_style_text_digits, "", 179, 24, 80, 57);
    show_minute();
    lv_obj_t * title = ui_add_text(screen, &ui_style_text_step, "Minute", 133, 119, 131, 24);
    UI_NAME(lv_obj_get_parent(colon), "Colon");
    UI_NAME(lv_obj_get_parent(s_value), "MinuteValue");
    UI_NAME(lv_obj_get_parent(title), "StepTitle");
    LV_UNUSED(colon);
    LV_UNUSED(title);

    /* Figma 122:217, 122:219, 122:221, 122:227, 122:231, 58698:323.
     * y is 165.375 in Figma, which draws the numbers and the box 1 px lower than that rounds to */
    lv_obj_t * picker = ui_NumberPicker_create(screen, &(ui_number_picker_t){
        .min = 0, .max = 59, .value = s_minute, .leading_zeros = true,
        .x = {37.875f, 93, 152.625f, 219, 292.125f}, .y = 166,
        .changed = on_changed, .tapped = go_on,
    });
#ifdef UI_SIM
    static const char * const NAMES[] = {"MinuteOption1", "MinuteOption2", "MinuteOption3", "MinuteOption4", "MinuteOption5"};
    for(int i = 0; i < UI_NUMBER_PICKER_SHOWN; i++) UI_NAME(lv_obj_get_child(picker, i), NAMES[i]);
    UI_NAME(lv_obj_get_child(picker, -1), "SelectionBox");
#endif
    LV_UNUSED(picker);
}

/* Not only the first time, but also after going back to the hour. s_minute is then still what the user chose */
static void on_hour(int hour)
{
    s_hour = hour;
    ui_open(&ui_AlarmMinuteScreen);
}

void ui_AlarmTime_open(int hour, int minute, void (*next)(int hour, int minute))
{
    if(ui_is_open(&ui_AlarmHourScreen) || ui_is_open(&ui_AlarmMinuteScreen)) return;
    s_minute = LV_CLAMP(0, minute, 59);
    s_next = next;
    ui_AlarmHourScreen_open(hour, on_hour);
}

const ui_screen_t ui_AlarmMinuteScreen = {
    .name = "AlarmMinuteScreen",
    .create = create,
    .swipe = swipe,
};
