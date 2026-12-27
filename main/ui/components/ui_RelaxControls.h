/**
 * @file ui_RelaxControls.h
 * The two buttons on every relax activity: the cross leaves the session, and the arrow skips to the next activity.
 * Figma 58773:871. ui_relax.c adds them, so activities do not.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Placed as in the design, on a parent that fills the screen. */
lv_obj_t * ui_RelaxControls_create(lv_obj_t * parent, lv_event_cb_t leave, lv_event_cb_t skip);

#ifdef __cplusplus
}
#endif
