/**
 * @file ui_CoverFlowScreen.h
 * The albums as a row of covers to drag, and a bar to go through them fast. A tap on the middle cover plays it.
 * An album is a folder of the card with songs. The albums and their covers come from the ui_event_album_ functions in
 * ui_events.h. Figma 129:259.
 */
#pragma once

#include "lvgl.h"
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_CoverFlowScreen;

/* The songs of the card changed, or a scan of it started or ended. All three ignore a closed screen. */
void ui_CoverFlowScreen_update_albums(bool scanning);
void ui_CoverFlowScreen_update_covers(void);  /* A cover was loaded, or changed */
void ui_CoverFlowScreen_update_song(void);    /* The player's song changed */

#ifdef __cplusplus
}
#endif
