/**
 * @file ui_AlarmMinuteScreen.h
 * Asks for a time: the hour on AlarmHourScreen, from 1 to 12 or with 24 hours from 0 to 23, and then the minute from
 * 00 to 59 on this screen, which shows the hour above it. For an alarm, and for setting the clock by hand:
 *
 *   static void on_time(int hour, int minute)
 *   {
 *       s_hour = hour;
 *       s_minute = minute;
 *       ui_open(...);  // The next step, or after the last one the screen that started it all, which closes every step
 *   }
 *
 *   ui_AlarmTime_open(s_hour, s_minute, on_time);
 *
 * On both screens, tapping the box, or swiping left above or below the numbers, goes on. Swiping right there goes back.
 */
#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opens AlarmHourScreen. hour and minute are what to start with. The user can go back and forth between the hour and the
 * minute, and both keep what was chosen until this function is called again.
 * next gets the chosen time each time the user goes on from the minute. This screen is still open then, so next opens
 * another. Going back from there shows the minute again, as it was chosen.
 * If the user goes back from the hour, the screen before it opens again and next is not called.
 * Does nothing if the hour or the minute is already open. */
void ui_AlarmTime_open(int hour, int minute, void (*next)(int hour, int minute));

/* Use the function above. This is for the list of screens in ui.c, and for going back to it. */
extern const ui_screen_t ui_AlarmMinuteScreen;

#ifdef __cplusplus
}
#endif
