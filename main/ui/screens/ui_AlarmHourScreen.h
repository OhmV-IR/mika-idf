/**
 * @file ui_AlarmHourScreen.h
 * Asks for an hour, from 1 to 12, or from 0 to 23 with 24 hours. For an hour and a minute, use ui_AlarmTime_open in
 * ui_AlarmMinuteScreen.h, which opens this screen first. For only an hour:
 *
 *   static void on_hour(int hour)
 *   {
 *       s_hour = hour;
 *       ui_back();  // Or ui_open(...), if there is more to ask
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

/* Offers 0 to 23 instead of 1 to 12, from the next ui_AlarmHourScreen_open. */
void ui_AlarmHourScreen_set_24_hour(bool on);

/* Use the function above. This is for the list of screens in ui.c, and for going back to it. */
extern const ui_screen_t ui_AlarmHourScreen;

#ifdef __cplusplus
}
#endif
