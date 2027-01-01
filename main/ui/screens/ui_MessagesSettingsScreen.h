/**
 * @file ui_MessagesSettingsScreen.h
 * The Messages page of settings: whether the device leaves messages, whether it asks for a mood by itself, when it says
 * that it is bedtime, and erasing all moods. It has only what this firmware has.
 *
 * Choosing the bedtime asks for the hour, the minute and, without the 24-hour display, AM / PM.
 */
#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_MessagesSettingsScreen;

/* What the page shows, also from the next time that it opens. bedtime is in minutes since midnight */
void ui_MessagesSettingsScreen_set(bool messages, int bedtime, bool hour_24);
void ui_MessagesSettingsScreen_set_ask_mood(bool ask_mood);

#ifdef __cplusplus
}
#endif
