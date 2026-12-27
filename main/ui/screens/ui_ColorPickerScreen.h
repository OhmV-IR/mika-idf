/**
 * @file ui_ColorPickerScreen.h
 * Chooses the colour of the whole device. Dragging over the gradient shows the new colours on the panel below it. "Keep it"
 * gives them to every screen and goes back, as does "Back to original" with those of Figma. "Cancel", or leaving in any
 * other way, changes nothing. ui_theme.h makes the colours.
 *
 * Until the to-do list unlocked it, the screen shows how far that is instead. Figma frames 58776:1018 (opened), 58776:1025
 * (choosing) and 58776:1037 (locked).
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Asks ui_event_colours_unlocked() again. Call it when that may have changed. */
void ui_ColorPickerScreen_refresh(void);

extern const ui_screen_t ui_ColorPickerScreen;

#ifdef __cplusplus
}
#endif
