/* Figma 58768:836 */
#include "../ui.h"

#include "../ui_date.h"

static bool s_24_hour;

/* Valid only while the screen is open */
static lv_obj_t * s_list, * s_time, * s_date, * s_switch;

/* ---- Setting the clock by hand ----
 * The pickers are screens of their own, so what is chosen so far is kept here */
static ui_date_time_t s_entry;
static bool s_ask_time;  /* The date came first, and the time is still to be asked for */
static bool s_ask_date;  /* The other way around */
static bool s_known;     /* If the time was known when the user started */

static void done(void)
{
    ui_open(&ui_ClockSettingsScreen);  /* Closes every step */
}

static void on_date(int year, int month, int day);

/* The time is chosen, with s_entry.hour from 0 to 23 */
static void finish_time(void)
{
    if(s_ask_date) {
        ui_Date_open(s_entry.year, s_entry.month, s_entry.day, on_date);
        return;
    }
    if(s_known) {
        /* The day it is now, which may no longer be the one when the user started */
        ui_date_time_t now;
        if(ui_event_clock_now(&now)) {
            s_entry.year = now.year;
            s_entry.month = now.month;
            s_entry.day = now.day;
        }
    }
    ui_event_set_time(&s_entry);
    done();
}

static void on_am_pm(bool pm)
{
    s_entry.hour = s_entry.hour % 12 + (pm ? 12 : 0);
    finish_time();
}

/* hour is from 1 to 12, or from 0 to 23 with the 24 hour display */
static void on_clock_time(int hour, int minute)
{
    s_entry.minute = minute;
    if(s_24_hour) {
        s_entry.hour = hour;
        finish_time();
        return;
    }
    const int marked = s_known ? s_entry.hour >= 12 : -1;
    s_entry.hour = hour % 12 + (s_entry.hour >= 12 ? 12 : 0);  /* Kept for the pickers if the user goes back */
    ui_AmPm_open(hour, minute, marked, on_am_pm);
}

static void ask_time(void)
{
    const int hour = s_24_hour ? s_entry.hour : (s_entry.hour % 12 ? s_entry.hour % 12 : 12);
    ui_AlarmHourScreen_set_24_hour(s_24_hour);
    ui_AlarmTime_open(hour, s_entry.minute, on_clock_time);
}

static void on_date(int year, int month, int day)
{
    s_entry.year = year;
    s_entry.month = month;
    s_entry.day = day;
    if(s_ask_time) {
        ask_time();
        return;
    }
    if(s_known) ui_event_set_date(year, month, day);  /* Keeps the time of day */
    else ui_event_set_time(&s_entry);                 /* The time was asked for first */
    done();
}

/* What the pickers start with: the time now, or if it is unknown the first noon that can be set */
static void start_entry(void)
{
    s_known = ui_event_clock_now(&s_entry);
    if(!s_known) s_entry = (ui_date_time_t){.year = UI_DATE_FIRST_YEAR, .month = 1, .day = 1, .hour = 12};
}

static void on_time_row(lv_event_t * e)
{
    LV_UNUSED(e);
    start_entry();
    s_ask_time = false;
    s_ask_date = !s_known;
    ask_time();
}

static void on_date_row(lv_event_t * e)
{
    LV_UNUSED(e);
    start_entry();
    s_ask_date = false;
    s_ask_time = !s_known;
    ui_Date_open(s_entry.year, s_entry.month, s_entry.day, on_date);
}

/* ---- The page ---- */
static void describe_zone(int i, ui_detail_t * detail)
{
    LV_UNUSED(i);
    ui_zone_choice_t choice;
    ui_event_zone_choice(&choice);
    detail->name = "Time zone";
    detail->chevron = true;
#if CONFIG_MIKA_TIME_ZONE_LOOKUP
    const char * city = "Automatic";
#else
    const char * city = choice.found_city ? choice.found_city : "UTC";  /* What older firmware found, if it did */
#endif
    if(!choice.automatic) city = choice.region >= 0 ? ui_event_zone_city(choice.region, choice.city) : "Chosen by hand";
    lv_snprintf(detail->text, sizeof(detail->text), "%s", city);
}

static void on_zone_row(int i)
{
    LV_UNUSED(i);
    ui_open(&ui_TimezoneScreen);
}

static void show(void)
{
    ui_date_time_t now;
    char time[16] = "--:--";
    char date[24] = "--";
    if(ui_event_clock_now(&now)) {
        if(s_24_hour) lv_snprintf(time, sizeof(time), "%d:%02d", now.hour, now.minute);
        else {
            lv_snprintf(time, sizeof(time), "%d:%02d %s", now.hour % 12 ? now.hour % 12 : 12, now.minute,
                        now.hour < 12 ? "AM" : "PM");
        }
        lv_snprintf(date, sizeof(date), "%d %s %d", now.day, ui_month_name(now.month), now.year);
    }
    ui_SettingsRow_set_value(s_time, time);
    ui_SettingsRow_set_value(s_date, date);
    ui_SettingsRow_set_on(s_switch, s_24_hour);
    lv_obj_invalidate(s_list);  /* For the time zone row, which draws itself */
}

/* The page is told about the new setting, and then shows it */
static void on_switch_row(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_set_hour_24(!s_24_hour);
}

static void create(lv_obj_t * screen)
{
    static const ui_details_t ZONE = { .describe = describe_zone, .tapped = on_zone_row };

    s_list = ui_SettingsList_create(screen, "Clock");
    lv_obj_t * zone = ui_SettingsList_add_details(s_list, 1, &ZONE);
    s_time = ui_SettingsList_add_open(s_list, NULL, "Time", "", on_time_row, NULL);
    s_date = ui_SettingsList_add_open(s_list, NULL, "Date", "", on_date_row, NULL);
    s_switch = ui_SettingsList_add_switch(s_list, NULL, "24-hour time", on_switch_row, NULL);
    UI_NAME(zone, "TimeZoneRow");
    UI_NAME(s_time, "TimeRow");
    UI_NAME(s_date, "DateRow");
    UI_NAME(s_switch, "HourFormatRow");
    LV_UNUSED(zone);
    show();
}

void ui_ClockSettingsScreen_set_24_hour(bool on)
{
    s_24_hour = on;
    ui_ClockSettingsScreen_refresh();
}

void ui_ClockSettingsScreen_refresh(void)
{
    if(ui_is_open(&ui_ClockSettingsScreen)) show();
}

const ui_screen_t ui_ClockSettingsScreen = {
    .name = "ClockSettingsScreen",
    .create = create,
};
