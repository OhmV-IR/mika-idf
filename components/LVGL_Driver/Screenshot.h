#pragma once
#include <lvgl.h>

#if CONFIG_UI_SCREENSHOT
#ifdef __cplusplus
extern "C" {
#endif

// Runs "shot", "screen <name>", "openclose <times>" or "slides <times>". False if the command is something else.
// Call from the task that runs Lvgl_Loop, after the USB driver is installed.
bool Screenshot_Command(const char *command);

// Call from the flush callback before the pixels are modified. Does nothing unless capturing.
void Screenshot_Flush(const lv_area_t *area, const lv_color_t *color_p);

// Call when LVGL starts drawing a frame, and when the last part of it has been handed to the display.
void Screenshot_Frame_Starts(lv_disp_drv_t *disp_drv);
void Screenshot_Frame_Ends(void);

#ifdef __cplusplus
}
#endif
#endif
