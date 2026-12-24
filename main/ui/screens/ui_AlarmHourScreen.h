/**
 * @file ui_AlarmHourScreen.h
 * Asks for an hour from 1 to 12. The first step of an alarm, and of setting the clock by hand:
 *
 *   static void on_hour(int hour)
 *   {
 *       s_hour = hour;
 *       ui_AlarmMinuteScreen_open(hour, s_minute, on_minute);  // Or ui_back(), if there is nothing more to ask
 *   }
 *
 *   ui_AlarmHourScreen_open(s_hour, on_hour);
 *
 * Tapping the box, or swiping left above or below the numbers, goes on. Swiping right there cancels.
 */
#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* hour is the one to start with. next gets the chosen one each time the user goes on. The screen is still open then, so
 * next opens another. Going back from there shows this screen again with the chosen hour. After the last step,
 * ui_open(...) with the screen that started it all closes every step at once.
 * If the user cancels, the screen before this one opens again and next is not called.
 * Does nothing if the screen is already open. */
void ui_AlarmHourScreen_open(int hour, void (*next)(int hour));

/* Use the function above. This is for the list of screens in ui.c, and for going back to it. */
extern const ui_screen_t ui_AlarmHourScreen;

#ifdef __cplusplus
}
#endif
