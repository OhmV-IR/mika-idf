#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_AboutScreen_set_version(const char * version);
void ui_AboutScreen_set_battery(int percent);  /* Negative if it is unknown */

extern const ui_screen_t ui_AboutScreen;

#ifdef __cplusplus
}
#endif
