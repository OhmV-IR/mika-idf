/**
 * @file ui_DisplaySettingsScreen.h
 * The settings page for the display, and the two lists of times that open from it.
 */
#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Both show the present settings, on whichever of these screens is open. */
void ui_DisplaySettingsScreen_set_brightness(int percent);
void ui_DisplaySettingsScreen_set_times(int dim_after, int off_after);  /* Seconds */

extern const ui_screen_t ui_DisplaySettingsScreen;
extern const ui_screen_t ui_DimAfterScreen;
extern const ui_screen_t ui_TurnOffAfterScreen;

#ifdef __cplusplus
}
#endif
