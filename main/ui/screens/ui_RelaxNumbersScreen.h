/**
 * @file ui_RelaxNumbersScreen.h
 * Relax activity: find the numbers 1 to 10, in that order, with a tap on each. They are somewhere else every time.
 * Figma 129:255, 58775:1065 and 58775:1088.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_RelaxNumbersScreen;

#ifdef UI_SIM
/* For tests and pictures: the middle of the numbers from 1 to 10, from the next time it opens. NULL for chance again.
 * They must stay in memory. */
void ui_RelaxNumbersScreen_set_places(const lv_point_t * places);
#endif

#ifdef __cplusplus
}
#endif
