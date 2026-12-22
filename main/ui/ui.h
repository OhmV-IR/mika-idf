/**
 * @file ui.h
 * Entry point for the LVGL UI. Include this from application code.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

#include "ui_events.h"
#include "components/ui_comp.h"

/* Screens */
#include "screens/ui_HomeScreen.h"

/* Images: add LV_IMG_DECLARE(...) lines here */

/* Creates all screens and loads the first one. Not implemented yet. */
void ui_init(void);
void ui_destroy(void);

/* Loads a screen by name, for example "HomeScreen". Returns false if there is
 * no such screen. Used for device screenshots. Not implemented yet. */
bool ui_show_screen(const char * name);

#ifdef __cplusplus
}
#endif
