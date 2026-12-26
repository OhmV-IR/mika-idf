/**
 * @file ui_ClockSettingsScreen.h
 * The Clock page of settings: the time zone, the time and date, which can be set by hand, and the 24 hour display. What
 * it shows comes from ../ui_events.h.
 *
 * Setting the time asks for the hour, the minute and, without the 24 hour display, AM / PM. Setting the date asks for the
 * year, the month and the day. While the time is unknown, either one also asks for the other, because a clock needs both.
 */
#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Also the screen to open for "Clock settings" from elsewhere, such as from a screen that needs the time */
extern const ui_screen_t ui_ClockSettingsScreen;

/* 24-hour time, off at the start. Also updates what the page shows. */
void ui_ClockSettingsScreen_set_24_hour(bool on);

/* A minute passed, or the time or the time zone changed. Does nothing while the screen is closed. */
void ui_ClockSettingsScreen_refresh(void);

#ifdef __cplusplus
}
#endif
