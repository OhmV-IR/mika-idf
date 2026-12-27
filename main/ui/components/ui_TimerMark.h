/**
 * @file ui_TimerMark.h
 * A small ring and the time left, for screens to show while there is a timer. A tap opens TimerRunningScreen.
 * It asks for the timer by itself, and hides while there is none.
 *
 *   lv_obj_t * mark = ui_TimerMark_create(screen);
 *   lv_obj_set_pos(mark, 222, 92);
 */
#pragma once

#include "lvgl.h"

#include "../ui_events.h"

#ifdef __cplusplus
extern "C" {
#endif

lv_obj_t * ui_TimerMark_create(lv_obj_t * parent);

/* ---- For everything that shows the timer ---- */

/* Such as "6:24" or "1:06:24". Rounded up, so that "0:00" is the end */
void ui_format_time_left(char * text, size_t size, uint32_t ms);

/* What is left of this timer, in the same way, or "--:--" while the length of the song that it waits for is unknown */
void ui_format_timer(char * text, size_t size, const ui_timer_t * timer);

/* How much of a ring is left, in degrees. 0 only at the end */
int ui_timer_angle(const ui_timer_t * timer);

#ifdef __cplusplus
}
#endif
