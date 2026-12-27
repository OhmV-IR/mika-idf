/**
 * @file ui_WifiSignal.h
 * The Figma component WifiSignal (58730:405), scaled up to 108 x 108: a dot and two arcs.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A new one has no part lit */
lv_obj_t * ui_WifiSignal_create(lv_obj_t * parent);

/* 1 lights the dot, 2 also the arc above it, and 3 all of it. 0 lights nothing */
void ui_WifiSignal_set_level(lv_obj_t * signal, uint8_t level);

#ifdef __cplusplus
}
#endif
