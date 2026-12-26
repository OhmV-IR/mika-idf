/**
 * @file ui_WifiStatusScreen.h
 * Shows how joining a Wi-Fi network goes: connecting, connected, or what went wrong.
 *
 * To use it, join a network and then open the screen:
 *
 *   ui_event_wifi_join(name, "");  // Or ui_event_wifi_join_saved(name), see ui_events.h
 *   ui_open(&ui_WifiStatusScreen);
 *
 * For a network with a password, use ui_WifiStatusScreen_ask_password instead, which does both.
 *
 * UiTask.cpp tells it what the Wi-Fi service reports. Cancel, and a swipe to the right, stop joining and go back.
 * Retry joins the same network again, or after a wrong password asks for it again, with what was typed still there.
 * Once connected, the screen goes back by itself.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_WIFI_CONNECTING,
    UI_WIFI_CONNECTED,
    UI_WIFI_WRONG_PASSWORD,
    UI_WIFI_NOT_FOUND,
    UI_WIFI_NO_INTERNET,
} ui_wifi_state_t;

/* How joining the network that the user chose goes. name is copied.
 * Unlike most setters, it also remembers this while the screen is closed, because the service reports it only once. */
void ui_WifiStatusScreen_set(ui_wifi_state_t state, const char * name);

/* Asks for the password of the network on KeyboardScreen. When the user confirms, joins it and opens this screen.
 * name is copied. The password is kept until this screen closes, to correct a wrong one. */
void ui_WifiStatusScreen_ask_password(const char * name);

/* The device no longer joins what the user chose, for example because that network was forgotten. A screen that still
 * shows connecting goes back. */
void ui_WifiStatusScreen_stopped(void);

extern const ui_screen_t ui_WifiStatusScreen;

#ifdef __cplusplus
}
#endif
