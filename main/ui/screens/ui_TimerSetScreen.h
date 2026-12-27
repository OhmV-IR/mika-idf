/**
 * @file ui_TimerSetScreen.h
 * Starts a timer: one tap for 1, 5, 10 or 25 minutes, or Custom for a time from 5 seconds to 24 hours, which the screens
 * of ui_TimerCustomScreens.h ask for and which is kept for next time. While music or the radio plays, "Stop music" leads
 * to SleepTimerScreen, where the same choices have the sound fade out and stop instead of ringing, after 15, 30 or 60
 * minutes, at the end of the song, or after a custom time. That one is kept until a restart.
 * While a timer runs or is paused, opening either opens TimerRunningScreen.
 */
#pragma once

#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The custom time of last time, which Custom starts with. Also while the screen is closed. */
void ui_TimerSetScreen_set_custom(uint32_t seconds);

extern const ui_screen_t ui_TimerSetScreen;
extern const ui_screen_t ui_SleepTimerScreen;

#ifdef __cplusplus
}
#endif
