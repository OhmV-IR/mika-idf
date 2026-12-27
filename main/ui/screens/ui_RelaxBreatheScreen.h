/**
 * @file ui_RelaxBreatheScreen.h
 * Relax activity: breathe in and out with waves that rise and fall. Figma 129:253, 58775:976 and 58775:991.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_RelaxBreatheScreen;

#ifdef UI_SIM
/* For tests, while it is open: ms in the active phase, and where the edge of a wave is, in px from the top. The waves are
 * numbered from 0, the palest. */
uint32_t ui_RelaxBreatheScreen_time(void);
float ui_RelaxBreatheScreen_edge(int wave, int x);
#endif

#ifdef __cplusplus
}
#endif
