#include "../ui.h"

#define DAYS 7

/* The box around the chosen one of AM and PM, like the box around the chosen number on the pickers */
#define BOX_WIDTH  72
#define BOX_HEIGHT 48
#define BOX_BORDER 3
#define BOX_Y      77

/* Kept while another screen is open, for when the user comes back */
static ui_alarm_t s_alarm = {.hour = 3, .minute = 42};  /* As in Figma, for a screenshot of the device */
static bool s_24_hour;
static bool s_picked_24;  /* How the hour is asked for, since ui_Alarm_open */
static void (*s_done)(const ui_alarm_t * alarm);

/* Valid only while the screen is open */
static lv_obj_t * s_hour;
static lv_obj_t * s_boxes[2];    /* AM and PM */
static lv_obj_t * s_options[2];  /* Their texts */

static void show(void)
{
    const int hour_12 = s_alarm.hour % 12 ? s_alarm.hour % 12 : 12;
    lv_label_set_text_fmt(s_hour, "%d", s_24_hour ? s_alarm.hour : hour_12);
    for(int pm = 0; pm < 2; pm++) {
        if((s_alarm.hour >= 12) == pm) lv_obj_add_state(s_boxes[pm], LV_STATE_CHECKED);
        else lv_obj_clear_state(s_boxes[pm], LV_STATE_CHECKED);
        if(s_24_hour) {
            lv_obj_add_flag(s_boxes[pm], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_options[pm], LV_OBJ_FLAG_HIDDEN);
        }
        else {
            lv_obj_clear_flag(s_boxes[pm], LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(s_options[pm], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void on_option(lv_event_t * e)
{
    const bool pm = lv_event_get_target(e) == s_boxes[1];
    s_alarm.hour = s_alarm.hour % 12 + (pm ? 12 : 0);
    show();
}

static void on_day(lv_event_t * e)
{
    const uint8_t day = (uint8_t)UI_ALARM_DAY((uintptr_t)lv_event_get_user_data(e));
    if(ui_CheckRow_is_ticked(lv_event_get_target(e))) s_alarm.days |= day;
    else s_alarm.days &= (uint8_t)~day;
}

static void on_done(lv_event_t * e)
{
    LV_UNUSED(e);
    const ui_alarm_t alarm = s_alarm;
    if(s_done) s_done(&alarm);  /* The screen may be closed when this returns */
}

static lv_obj_t * add_box(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    return box;
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 122:248. Longer hours grow to the left, away from the colon */
    s_hour = ui_add_text(screen, &ui_style_text_digits, "", 129, 24, 33, 43);
    lv_obj_align(s_hour, LV_ALIGN_TOP_RIGHT, lv_txt_get_width("3", 1, &ui_font_mogra_38, 0, LV_TEXT_FLAG_NONE) - 33, 0);
    UI_NAME(lv_obj_get_parent(s_hour), "HourValue");

    /* Figma 122:250, 122:252 */
    lv_obj_t * colon = ui_add_text(screen, &ui_style_text_digits, ":", 164, 20, 33, 43);
    lv_obj_t * minute = ui_add_text(screen, &ui_style_text_digits, "", 186, 24, 80, 57);
    lv_label_set_text_fmt(minute, "%02d", s_alarm.minute);
    UI_NAME(lv_obj_get_parent(colon), "Colon");
    UI_NAME(lv_obj_get_parent(minute), "MinuteValue");
    LV_UNUSED(colon);  /* Only named in the PC build */

    /* Figma 122:245, 122:246. The rows of days are created later, so they win where the boxes' reach covers them */
    static const char * const OPTIONS[2] = {"AM", "Pm"};  /* As in Figma */
    static const lv_coord_t BOX_X[2] = {55, 233};         /* Around the letters, the same distance from the middle */
    static const lv_coord_t TEXT_X[2] = {66, 240};
    for(int pm = 0; pm < 2; pm++) {
        s_boxes[pm] = add_box(screen, BOX_X[pm], BOX_Y, BOX_WIDTH, BOX_HEIGHT);
        lv_obj_set_style_border_width(s_boxes[pm], BOX_BORDER, 0);
        lv_obj_set_style_border_color(s_boxes[pm], ui_colors.accent, 0);
        lv_obj_set_style_border_opa(s_boxes[pm], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_opa(s_boxes[pm], LV_OPA_COVER, LV_STATE_CHECKED);
        lv_obj_set_ext_click_area(s_boxes[pm], 8);
        lv_obj_add_event_cb(s_boxes[pm], on_option, LV_EVENT_CLICKED, NULL);

        lv_obj_t * text = ui_add_text(screen, &ui_style_text_digits, OPTIONS[pm], TEXT_X[pm], 81, 113, 57);
        s_options[pm] = lv_obj_get_parent(text);
    }
    UI_NAME(s_options[0], "AmOption");
    UI_NAME(s_options[1], "PmOption");

    /* Figma 58698:345 to 58698:363 */
    static const struct { const char * text; const char * layer; } ROWS[DAYS] = {
        {"MONDAY", "DayRow1"}, {"TUESDAY", "DayRow2"}, {"WEDNESDAY", "DayRow3"}, {"THURSDAY", "DayRow4"},
        {"FRIDAY", "DayRow5"}, {"SATURDAY", "DayRow6"}, {"SUNDAY", "DayRow7"},
    };
    for(int day = 0; day < DAYS; day++) {
        lv_obj_t * row = ui_CheckRow_create(screen, ROWS[day].text, s_alarm.days & UI_ALARM_DAY(day));
        lv_obj_set_pos(row, 123, (lv_coord_t)(119 + 32 * day));
        lv_obj_set_width(row, 140);
        lv_obj_add_event_cb(row, on_day, LV_EVENT_VALUE_CHANGED,
                            (void *)(uintptr_t)day);  // NOLINT(performance-no-int-to-ptr): only kept, never followed
        UI_NAME(row, ROWS[day].layer);
    }

    /* Figma 123:482, a Material checkbox that is ticked: the button that finishes. Its purple is Material's */
    lv_obj_t * done = add_box(screen, 266, 218, 44, 50);
    lv_obj_add_event_cb(done, on_done, LV_EVENT_CLICKED, NULL);
    UI_NAME(done, "Checkbox");

    lv_obj_t * square = add_box(done, 11, 15, 20, 20);
    lv_obj_clear_flag(square, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(square, 2, 0);
    lv_obj_set_style_bg_color(square, lv_color_hex(0x6750A4), 0);
    lv_obj_set_style_bg_opa(square, LV_OPA_COVER, 0);

    lv_obj_t * tick = lv_img_create(done);
    lv_img_set_src(tick, &ui_img_save);
    lv_obj_set_style_img_recolor(tick, lv_color_white(), 0);
    lv_obj_set_style_img_recolor_opa(tick, LV_OPA_COVER, 0);
    lv_obj_set_pos(tick, 15, 19);

    show();
}

void ui_AlarmRepeatScreen_set_24_hour(bool on)
{
    s_24_hour = on;
    if(ui_is_open(&ui_AlarmRepeatScreen)) show();
}

/* Each time the user goes on from the minute. With an hour from 1 to 12, AM or PM stays as it was */
static void on_time(int hour, int minute)
{
    s_alarm.hour = s_picked_24 ? hour : hour % 12 + (s_alarm.hour >= 12 ? 12 : 0);
    s_alarm.minute = minute;
    ui_open(&ui_AlarmRepeatScreen);
}

void ui_Alarm_open(const ui_alarm_t * alarm, void (*done)(const ui_alarm_t * alarm))
{
    if(ui_is_open(&ui_AlarmHourScreen) || ui_is_open(&ui_AlarmMinuteScreen) || ui_is_open(&ui_AlarmRepeatScreen)) return;
    s_alarm.hour = LV_CLAMP(0, alarm->hour, 23);
    s_alarm.minute = LV_CLAMP(0, alarm->minute, 59);
    s_alarm.days = alarm->days & (uint8_t)(UI_ALARM_DAY(DAYS) - 1);
    s_done = done;
    s_picked_24 = s_24_hour;
    const int hour_12 = s_alarm.hour % 12 ? s_alarm.hour % 12 : 12;
    ui_AlarmHourScreen_set_24_hour(s_picked_24);
    ui_AlarmTime_open(s_picked_24 ? s_alarm.hour : hour_12, s_alarm.minute, on_time);
}

const ui_screen_t ui_AlarmRepeatScreen = {
    .name = "AlarmRepeatScreen",
    .create = create,
};
