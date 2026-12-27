/**
 * @file ui_RingingScreen.h
 * An alarm or the timer going off. Figma frames 58760:814 and 58760:823. It covers everything, also messages, and leaves
 * what it covers as it was.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What rings */
typedef struct {
    bool alarm, timer;       /* Nothing rings if both are false */
    uint8_t hour, minute;    /* Of the alarm, local time, the hour 0 to 23 */
    bool hour_24;            /* How to show that time */
    uint32_t timer_seconds;  /* How long the timer was set to */
} ui_ringing_t;

extern const ui_screen_t ui_RingingScreen;

/* Opens it, or changes what it shows, and closes it if nothing rings. Its buttons call ui_event_ringing_stop and
 * ui_event_ringing_snooze, and close nothing themselves. */
void ui_RingingScreen_show(const ui_ringing_t * ringing);

#ifdef __cplusplus
}
#endif
