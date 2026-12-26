/**
 * @file ui_SoundSettingsScreen.h
 * The settings page for the sound: bass, mid and treble with a button that resets them, and the volume limit.
 */
#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* These do nothing while the page is closed. The tone is in decibels, -6 to 6, and the limit is 20 to 100 percent. */
void ui_SoundSettingsScreen_set_tone(int bass, int mid, int treble);
void ui_SoundSettingsScreen_set_volume_limit(int percent);

extern const ui_screen_t ui_SoundSettingsScreen;

#ifdef __cplusplus
}
#endif
