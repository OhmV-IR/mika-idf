/**
 * @file ui_MoodChartScreen.h
 * The moods of a week, one face for each day. It opens on this week. A swipe left or "Earlier" goes a week back, and a
 * swipe right comes forward again and then leaves. A tap on today opens MoodPickerScreen.
 * Figma: MoodChartScreen, 129:264, and its states "partly" (58774:882) and "earlier" (58774:919).
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_MoodChartScreen;

/* Asks for the week again with ui_event_mood_week(). Call it when a mood or the date changed. Does nothing while the
 * screen is closed. */
void ui_MoodChartScreen_refresh(void);

#ifdef __cplusplus
}
#endif
