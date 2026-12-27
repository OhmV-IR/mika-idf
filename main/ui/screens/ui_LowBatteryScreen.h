/**
 * @file ui_LowBatteryScreen.h
 * Warns that the battery is low, or says good night before the device turns itself off, on top of whatever is open.
 *
 * Do not call this from a service: PowerService publishes EVENT_LOW_BATTERY, and UiTask.cpp calls this for it.
 */
#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* percent: what the battery picture shows.
 *
 * A warning stays until a tap, or a swipe up or right, and then closed is called, if it is not NULL. What is below
 * stays as it was. It takes the place of a message, so while a message is open it returns false and does nothing: try
 * again later.
 *
 * With shutting_down it always shows, closing an open message without an answer, and nothing closes it. */
bool ui_LowBatteryScreen_open(int percent, bool shutting_down, void (*closed)(void));

/* Use the function above. This is for the list of screens in ui.c, and for ui_is_open(). */
extern const ui_screen_t ui_LowBatteryScreen;

#ifdef __cplusplus
}
#endif
