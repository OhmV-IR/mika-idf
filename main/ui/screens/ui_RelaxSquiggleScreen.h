/**
 * @file ui_RelaxSquiggleScreen.h
 * Relax activity: follow a wandering line with your mind. A dot goes along it once, from its left end to its right end in
 * 40 seconds, and leaves a darker trail. Then the activity is done. Nothing to touch. Figma 129:256 and 58775:1111.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_RelaxSquiggleScreen;

#ifdef UI_SIM
/* For tests: pretends that there is no memory for the drawings of the line, and counts those that exist */
extern bool ui_RelaxSquiggle_no_memory;
extern int ui_RelaxSquiggle_maps;
#endif

#ifdef __cplusplus
}
#endif
