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

/**
 * UI_ERROR(format, ...) is for mistakes in the code of a screen, such as text that its font cannot show. It fails
 * tools/ui_check. The firmware carries on, so do something sensible after it.
 */
#ifdef UI_SIM
void ui_sim_error(const char * format, ...);
#define UI_ERROR(...) ui_sim_error(__VA_ARGS__)
#else
#define UI_ERROR(...) LV_LOG_WARN(__VA_ARGS__)
#endif

#ifdef __cplusplus
}
#endif
