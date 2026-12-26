/**
 * @file ui_WifiStatusScreen.h
 * Shows how joining a Wi-Fi network goes: connecting, connected, or what went wrong.
 *
 * To use it, join a network and then open the screen:
 *
 *   Wifi_Join(name, password);  // Or Wifi_JoinSaved(name), in main/impl
 *   ui_open(&ui_WifiStatusScreen);
 *
 * UiTask.cpp tells it what the Wi-Fi service reports. Cancel, and a swipe to the right, stop joining and go back.
 * Retry joins the same network again. Once connected, the screen goes back by itself.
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

/* The device no longer joins what the user chose, for example because that network was forgotten. A screen that still
 * shows connecting goes back. */
void ui_WifiStatusScreen_stopped(void);

extern const ui_screen_t ui_WifiStatusScreen;

#ifdef __cplusplus
}
#endif
