/**
 * @file ui_TimerCustomScreens.h
 * Asks how long a timer should run, from 5 seconds to 24 hours: the hours on TimerHoursScreen, then the minutes on
 * TimerMinutesScreen, then the seconds on TimerSecondsScreen. Figma has no frames for these; they are laid out like the
 * date screens. The time at the top is the whole one as it stands.
 *
 *   static void on_time(uint32_t seconds) { ... }  // Then ui_open the next screen, which closes every step
 *
 *   ui_TimerCustom_open(5 * 60, on_time);
 *
 * Nothing outside the range can be chosen: with 0 hours and 0 minutes the seconds start at 5, and going on with 24 hours
 * is the last step, as no minutes or seconds can be added to it.
 *
 * On all three, tapping the box, or swiping left above or below the numbers, goes on. Swiping right there goes back.
 */
#pragma once

#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opens TimerHoursScreen. seconds is what to start with. The user can go back and forth between the three, and each
 * keeps what was chosen until this function is called again.
 * next gets the chosen time each time the user goes on from the last step. That screen is still open then, so next opens
 * another. If the user goes back from the hours, the screen before them opens again and next is not called.
 * Does nothing if one of the three is already open. */
void ui_TimerCustom_open(uint32_t seconds, void (*next)(uint32_t seconds));

/* Use the function above. These are for the list of screens in ui.c, and for going back to them. */
extern const ui_screen_t ui_TimerHoursScreen;
extern const ui_screen_t ui_TimerMinutesScreen;
extern const ui_screen_t ui_TimerSecondsScreen;

#ifdef __cplusplus
}
#endif
