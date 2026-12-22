/**
 * @file ui_comp.h
 * Declarations for reusable widgets shared between screens.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * UI_NAME(obj, "Figma layer name") links an object to its Figma layer so that
 * tools/ui_check can compare the two. It does nothing in the firmware.
 */
#ifdef UI_SIM
void ui_sim_name(lv_obj_t * obj, const char * name);
#define UI_NAME(obj, name) ui_sim_name((obj), (name))
#else
#define UI_NAME(obj, name) ((void)0)
#endif

/* Example: lv_obj_t * ui_Component_create(lv_obj_t * parent); */

#ifdef __cplusplus
}
#endif
