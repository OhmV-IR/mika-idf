/**
 * @file ui_HomeScreen.h
 * Template screen: copy this header for each new screen.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_HomeScreen_screen_init(void);
void ui_HomeScreen_screen_destroy(void);

extern lv_obj_t * ui_HomeScreen;
/* Declare the screen's widgets here */

#ifdef __cplusplus
}
#endif
