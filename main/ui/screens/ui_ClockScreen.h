#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_ClockScreen;

/* 24-hour time. Until this is called, a newly opened screen shows --:--. Does nothing while the screen is closed. */
void ui_ClockScreen_set_time(int hour, int minute);

#ifdef __cplusplus
}
#endif
