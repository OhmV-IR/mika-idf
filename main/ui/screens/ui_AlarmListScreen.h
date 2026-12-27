/**
 * @file ui_AlarmListScreen.h
 * All alarms, to add, change, turn on or off and delete them. Figma frames 58760:777 (list), 58764:842 (scrolled),
 * 58760:799 (empty) and 58760:806 (clock-not-set).
 *
 * A tap on an alarm changes it on the screens of ui_Alarm_open, and so does "Add alarm" for a new one. A long press asks
 * whether to delete it. The switch takes touches in the last 96 px of the row. What the user asks for goes to the
 * ui_event_alarm functions of ../ui_events.h, and comes back through ui_AlarmListScreen_set.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"
#include "ui_AlarmRepeatScreen.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_ALARM_MAX 10

typedef struct {
    uint32_t id;    /* Stays the same while the list changes */
    ui_alarm_t at;
    bool on;
} ui_alarm_item_t;

/* The alarms, in the order to show them. They are copied. Does nothing while the screen is closed.
 * clock_known: without the time no alarm can ring, so the screen says so in place of the list.
 * next_minutes: how long until the next one rings, or -1 if none is on. */
void ui_AlarmListScreen_set(const ui_alarm_item_t * alarms, int count, bool clock_known, int next_minutes);

/* 24-hour time, off at the start. */
void ui_AlarmListScreen_set_24_hour(bool on);

extern const ui_screen_t ui_AlarmListScreen;

#ifdef __cplusplus
}
#endif
