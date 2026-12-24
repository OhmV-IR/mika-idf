/**
 * @file ui_AlarmMinuteScreen.h
 * Asks for a minute from 00 to 59, below the hour that was chosen before it. The second step of an alarm, and of setting
 * the clock by hand:
 *
 *   static void on_minute(int minute)
 *   {
 *       s_minute = minute;
 *       ui_open(...);  // The next step, or after the last one the screen that started it all, which closes every step
 *   }
 *
 *   static void on_hour(int hour)
 *   {
 *       s_hour = hour;
 *       ui_AlarmMinuteScreen_open(s_hour, s_minute, on_minute);
 *   }
 *
 *   ui_AlarmHourScreen_open(s_hour, on_hour);
 *
 * Tapping the box, or swiping left above or below the numbers, goes on. Swiping right there goes back.
 */
#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* hour, from 1 to 12, is only shown. minute is the one to start with. next gets the chosen one each time the user goes on.
 * The screen is still open then, so next opens another. Going back from there shows this screen again with the chosen minute.
 * If the user goes back, the screen before this one opens again and next is not called. After AlarmHourScreen that is
 * the hour, with the choice kept.
 * Does nothing if the screen is already open. */
void ui_AlarmMinuteScreen_open(int hour, int minute, void (*next)(int minute));

/* Use the function above. This is for the list of screens in ui.c, and for going back to it. */
extern const ui_screen_t ui_AlarmMinuteScreen;

#ifdef __cplusplus
}
#endif
