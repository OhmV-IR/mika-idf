#pragma once
#include <lvgl.h>

#if CONFIG_UI_SCREENSHOT
#ifdef __cplusplus
extern "C" {
#endif

// Handles "shot", "screen <name>" and "openclose <times>" from the USB port. Call from the task that runs Lvgl_Loop.
void Screenshot_Poll(void);

// Call from the flush callback before the pixels are modified. Does nothing unless capturing.
void Screenshot_Flush(const lv_area_t *area, const lv_color_t *color_p);

#ifdef __cplusplus
}
#endif
#endif
