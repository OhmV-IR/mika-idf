/**
 * @file ui_date.h
 * The rules of the calendar, and the names of the months. Plain C without LVGL, so that tests/ can use it too.
 */
#pragma once

/* month is from 1 to 12 */
static inline int ui_days_in_month(int year, int month)
{
    static const int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if(month < 1 || month > 12) return 31;
    if(month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) return 29;
    return DAYS[month - 1];
}

/* Such as "Jan" */
static inline const char * ui_month_name(int month)
{
    static const char * const NAMES[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                           "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return month >= 1 && month <= 12 ? NAMES[month - 1] : "";
}
