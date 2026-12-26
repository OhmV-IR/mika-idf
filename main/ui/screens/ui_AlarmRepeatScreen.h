/**
 * @file ui_AlarmRepeatScreen.h
 * Asks for an alarm: the hour and the minute on their pickers, and then AM / PM and the days to repeat on this screen.
 * For a new alarm and for changing one:
 *
 *   static void on_alarm(const ui_alarm_t * alarm)
 *   {
 *       s_alarm = *alarm;  // Save it
 *       ui_open(&ui_AlarmListScreen);  // The screen that started it all, which closes every step
 *   }
 *
 *   ui_Alarm_open(&s_alarm, on_alarm);
 *
 * On this screen, tapping AM or PM chooses it, and there is a box around the chosen one. Tapping a day ticks or unticks
 * it. The tick on the right finishes. Swiping right goes back to the minute.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The bit of a day in ui_alarm_t.days, from 0 for Monday to 6 for Sunday */
#define UI_ALARM_DAY(day) (1u << (day))

typedef struct {
    int hour;      /* 0 to 23, whatever the display shows */
    int minute;    /* 0 to 59 */
    uint8_t days;  /* The days it repeats on, as UI_ALARM_DAY bits. 0: once only */
} ui_alarm_t;

/* Opens AlarmHourScreen. alarm is what to start with, and is copied. The user can go back and forth between the three
 * screens, and each keeps what was chosen until this function is called again.
 * done gets the result when the user finishes. alarm is only valid during the call. This screen is still open then, so
 * done opens another. If it opens one from before the hour, every step closes at once.
 * If the user goes back from the hour, the screen before it opens again and done is not called.
 * Does nothing if one of the three screens is already open. */
void ui_Alarm_open(const ui_alarm_t * alarm, void (*done)(const ui_alarm_t * alarm));

/* With the 24 hour display on, AM / PM are hidden and the time at the top is in 24 hour form. Off at the start.
 * AlarmHourScreen only offers 1 to 12 so far, so until it offers 0 to 23 as well, the hour chosen there stays in the
 * half of the day that it was in. */
void ui_AlarmRepeatScreen_set_24_hour(bool on);

/* Use ui_Alarm_open. This is for the list of screens in ui.c, and for going back to it. */
extern const ui_screen_t ui_AlarmRepeatScreen;

#ifdef __cplusplus
}
#endif
