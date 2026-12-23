/**
 * @file ui.h
 * Entry point for the LVGL UI. Include this from application code and from screens.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

#include "ui_events.h"
#include "ui_screen.h"
#include "ui_theme.h"
#include "components/ui_comp.h"

/* Screens. Also add each one to SCREENS in ui.c */
#include "screens/ui_ClockScreen.h"
#include "screens/ui_QuickSettingsScreen.h"
#include "screens/ui_WelcomeScreen.h"

/* Images, drawn straight from flash */
LV_IMG_DECLARE(ui_img_mascot1);
LV_IMG_DECLARE(ui_img_mascot2);
LV_IMG_DECLARE(ui_img_mascot3);
LV_IMG_DECLARE(ui_img_mascot4);
LV_IMG_DECLARE(ui_img_mascot5);

/* Sets up the theme and screen manager, and opens the first screen. */
void ui_init(void);

/* Opens a screen by name, for example "ClockScreen", without sliding. Returns false if there is
 * no such screen. Used for device screenshots. */
bool ui_show_screen(const char * name);

#if defined(UI_SIM) || CONFIG_UI_SCREENSHOT
/* For tests: slides every screen open and closed again this many times, and returns how many bytes of the
 * LVGL heap were lost. wait must keep LVGL running for that long. */
int32_t ui_test_open_close(int times, void (*wait)(uint32_t ms));
#endif

#ifdef __cplusplus
}
#endif
