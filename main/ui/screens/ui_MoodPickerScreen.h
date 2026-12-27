/**
 * @file ui_MoodPickerScreen.h
 * Sad, neutral or happy: a tap on a face saves the mood of today, the mascot reacts, and then MoodChartScreen opens.
 * While the date is unknown there are no faces, and a button leads to the clock settings.
 * Figma: MoodPickerScreen, 129:262, and its states "saved-happy" (58773:894), "saved-neutral" (58773:910), "saved-sad"
 * (58773:926), "change" (58773:942) and "no-date" (58773:957).
 */
#pragma once
#include <stdbool.h>

#include "../ui_events.h"
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_MoodPickerScreen;

/* The mood that today has, which is then marked, or UI_MOOD_NONE. Does nothing while the screen is closed. Call it again
 * when any of this changes, such as at midnight. */
void ui_MoodPickerScreen_set_today(bool date_known, ui_mood_t mood);

#ifdef __cplusplus
}
#endif
