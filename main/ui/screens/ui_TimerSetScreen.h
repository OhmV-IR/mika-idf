/**
 * @file ui_TimerSetScreen.h
 * Starts a timer: one tap for 1, 5, 10 or 25 minutes, or Custom for a time from 5 seconds to 24 hours, which the screens
 * of ui_TimerCustomScreens.h ask for and which is kept for next time. The new timer replaces the one there was.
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

#ifdef __cplusplus
}
#endif
