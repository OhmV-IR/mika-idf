/**
 * @file ui_DateScreens.h
 * Asks for a date: the year on DateYearScreen, then the month on DateMonthScreen, then the day on DateDayScreen, which
 * only offers the days that the month has.
 *
 *   static void on_date(int year, int month, int day)
 *   {
 *       ...
 *       ui_open(...);  // The next step, or after the last one the screen that started it all, which closes every step
 *   }
 *
 *   ui_Date_open(2026, 12, 26, on_date);
 *
 * On all three, tapping the box, or swiping left above or below the numbers, goes on. Swiping right there goes back.
 */
#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The years that can be chosen, which are the ones that the clock can be set to */
#define UI_DATE_FIRST_YEAR 2026
#define UI_DATE_LAST_YEAR  2099

/* Opens DateYearScreen. The date is what to start with. The user can go back and forth between the three, and each keeps
 * what was chosen until this function is called again.
 * next gets the chosen date each time the user goes on from the day. That screen is still open then, so next opens
 * another. Going back from there shows the day again, as it was chosen.
 * If the user goes back from the year, the screen before it opens again and next is not called.
 * Does nothing if one of the three is already open. */
void ui_Date_open(int year, int month, int day, void (*next)(int year, int month, int day));

/* Use the function above. These are for the list of screens in ui.c, and for going back to them. */
extern const ui_screen_t ui_DateYearScreen;
extern const ui_screen_t ui_DateMonthScreen;
extern const ui_screen_t ui_DateDayScreen;

#ifdef UI_SIM
/* For ui-check: Figma shows the year before the first one too */
void ui_DateScreens_use_first_year(int year);
#endif

#ifdef __cplusplus
}
#endif
