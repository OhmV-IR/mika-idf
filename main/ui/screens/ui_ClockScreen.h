#pragma once
#include "../ui_events.h"
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_ClockScreen;

/* ClockScreen over whatever is open, for while the device is left alone. UiTask.cpp opens it when the display dims and
 * closes it with ui_close_screensaver() when the display wakes. */
extern const ui_screen_t ui_Screensaver;

/* 24-hour time, on both. Until this is called, a newly opened one shows --:--. Does nothing while both are closed. */
void ui_ClockScreen_set_time(int hour, int minute);

/* The next event of the calendar in a line below the time, on both. Without one today there is no line. */
void ui_ClockScreen_set_event(const ui_calendar_t * calendar);

/* Shows 19:41 instead of 7:41, from the next ui_ClockScreen_set_time. */
void ui_ClockScreen_set_24_hour(bool on);

#ifdef __cplusplus
}
#endif
