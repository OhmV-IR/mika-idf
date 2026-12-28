/**
 * @file ui_BluetoothStatusScreen.h
 * The headphones that the user chose: connecting, connected with their battery, or what went wrong. Figma frames 58806:1430
 * (connecting), 58806:1444 and 58806:1463 (connected) and 58806:1481 (failed).
 *
 *   ui_event_headphones_connect(&headphones);  // See ui_events.h
 *   ui_open(&ui_BluetoothStatusScreen);
 *
 * HeadphonesList.cpp tells it how it goes. Cancel stops connecting and goes back, as does Disconnect. A swipe to the right
 * goes back too, and leaves the connection as it is.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_HEADPHONES_CONNECTING,
    UI_HEADPHONES_CONNECTED,
    UI_HEADPHONES_NOT_FOUND,
    UI_HEADPHONES_NOT_PAIRED,
    UI_HEADPHONES_NO_MUSIC,
} ui_headphones_state_t;

/* name is copied. battery is in percent, or -1 while it is unknown, and only shown while they are connected.
 * Unlike most setters, it also remembers this while the screen is closed. */
void ui_BluetoothStatusScreen_set(ui_headphones_state_t state, const char * name, int battery);

/* They are not connected any more, or Bluetooth is off. The screen goes back. If another one is
 * open now, that does not lead back to it any more. */
void ui_BluetoothStatusScreen_stopped(void);

extern const ui_screen_t ui_BluetoothStatusScreen;

#ifdef __cplusplus
}
#endif
