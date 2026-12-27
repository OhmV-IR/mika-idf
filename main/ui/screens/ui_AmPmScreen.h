/**
 * @file ui_AmPmScreen.h
 * Asks if a time is in the morning or in the afternoon: the step after the minute picker, without the 24 hour display.
 * Tapping AM or PM chooses it at once. Swiping right goes back.
 *
 *   ui_AmPm_open(3, 5, 1, on_am_pm);  // 3:05, with a tick on PM
 */
#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* hour is from 1 to 12, and is shown with minute at the top. The tick is on AM for a marked of 0, on PM for 1, and on
 * neither for -1. next gets the choice. This screen is still open then, so next opens another. */
void ui_AmPm_open(int hour, int minute, int marked, void (*next)(bool pm));

/* Use the function above. This is for the list of screens in ui.c. */
extern const ui_screen_t ui_AmPmScreen;

#ifdef __cplusplus
}
#endif
