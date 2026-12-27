/**
 * @file ui_TimerRunningScreen.h
 * The timer that runs: the time left in a ring that drains, with Pause and Cancel. After it rang, Again starts it once
 * more. A sleep timer shows here too, and one for the end of a song can only be cancelled. Closing the screen leaves the
 * timer as it is, and ui_TimerMark.h leads back here.
 *
 * It asks for the timer by itself, with ui_event_timer_now, and goes back when there is none any more.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_TimerRunningScreen;

#ifdef __cplusplus
}
#endif
