/**
 * @file ui_MoodIntroScreen.h
 * The gentle question that starts a mood check-in. A tap anywhere but on the button goes on to MoodPickerScreen.
 * Figma: MoodIntroScreen, 129:263, and its states "from-menu" (58773:886) and "asked" (58773:878).
 */
#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opened by the user, from the app menu. */
extern const ui_screen_t ui_MoodIntroScreen;

/* The same question, when the device asks by itself. "Not today" and a swipe right skip the day. UiTask.cpp opens it. */
extern const ui_screen_t ui_MoodAskedScreen;

/* If any day has a mood. Then ui_MoodIntroScreen has a button to the chart. Does nothing while that is closed, and a newly
 * opened one has no button. */
void ui_MoodIntroScreen_set_history(bool history);

#ifdef __cplusplus
}
#endif
