#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The fonts and libraries in the firmware. Tapping one opens ui_LicenceScreen with its licence notice. */
extern const ui_screen_t ui_LicencesScreen;
extern const ui_screen_t ui_LicenceScreen;

#ifdef UI_SIM
/* For tests: the text of line block i that is on ui_LicenceScreen now, and which part of the notice comes first. */
const char * ui_LicenceScreen_block(int i);
int ui_LicenceScreen_first_block(void);
#endif

#ifdef __cplusplus
}
#endif
