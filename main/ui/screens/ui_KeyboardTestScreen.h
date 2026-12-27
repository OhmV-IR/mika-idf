#pragma once
#include "../ui_screen.h"

/* Times how long it takes to type a password on KeyboardScreen, and shows if it was right.
 * Opens at startup when CONFIG_UI_KEYBOARD_TEST is on. Otherwise it is not in the firmware. */
#if defined(UI_SIM) || CONFIG_UI_KEYBOARD_TEST
extern const ui_screen_t ui_KeyboardTestScreen;
#endif
