/**
 * @file ui_Spiral.h
 * The spiral of RelaxSpiralScreen: a pale line from the middle to the edge, of which the first part can be filled in.
 * Places on it are angles in radians, from 0 in the middle to UI_SPIRAL_END.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_SPIRAL_END 18.849556f  /* 3 turns */

/* Where Figma has it, on a screen of 360 x 360 with the background colour. Keeps 253 KB of PSRAM until it is deleted.
 * Without that memory it is not visible, and everything else works. */
lv_obj_t * ui_Spiral_create(lv_obj_t * parent);

/* Fills the line from the middle to here. It can only grow. Draws just what is new. */
void ui_Spiral_fill(lv_obj_t * spiral, float angle);

/* The colour of the filled part goes from dark (0) to pale (LV_OPA_COVER), as when it is finished */
void ui_Spiral_fade(lv_obj_t * spiral, lv_opa_t paleness);

/* The middle of the line there, on the screen */
void ui_Spiral_point(float angle, float * x, float * y);

/* Further along the line by this many px */
float ui_Spiral_ahead(float angle, float distance);

/* A finger that has filled the line up to angle is now at x, y. Returns up to where it has filled it. That is not
 * further when the finger is too far beside the line, or too far ahead. */
float ui_Spiral_follow(float angle, float x, float y);

#ifdef UI_SIM
extern bool ui_Spiral_no_memory;  /* For tests: pretend that there is none */
extern int ui_Spiral_drawings;    /* How many are in memory */
#endif

#ifdef __cplusplus
}
#endif
