#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

/* Opens the settings, which normal firmware cannot do before it has an app menu, and shows whether anything is stored in
 * flash, to see that a factory reset erased it. Opens at startup when CONFIG_UI_SETTINGS_TEST is on. Otherwise it is not
 * in the firmware. */
#if defined(UI_SIM) || CONFIG_UI_SETTINGS_TEST

#ifdef __cplusplus
extern "C" {
#endif

void ui_SettingsTestScreen_set(bool user_data_stored, bool settings_stored);

/* In main/impl/SettingsTest.cpp */
void ui_event_test_save(void);   /* Saves user data, and changes settings */
void ui_event_test_look(void);   /* Looks what is stored now, and calls the function above, at once or next time */

extern const ui_screen_t ui_SettingsTestScreen;

#ifdef __cplusplus
}
#endif

#endif
