#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_QuickSettingsScreen;

/* What the Wi-Fi shortcut shows */
typedef enum {
    UI_QUICK_WIFI_DISCONNECTED,  /* Pale */
    UI_QUICK_WIFI_CONNECTING,    /* Fades in and out */
    UI_QUICK_WIFI_CONNECTED,     /* Dark, as in Figma */
    UI_QUICK_WIFI_NO_INTERNET,   /* Dark with a red cross */
    UI_QUICK_WIFI_FAILED,        /* Pale with a red cross */
} ui_wifi_t;

/* What the Bluetooth shortcut shows */
typedef enum {
    UI_QUICK_BLUETOOTH_NONE,        /* The device has no Bluetooth chip, so there is no shortcut */
    UI_QUICK_BLUETOOTH_OFF,         /* Pale */
    UI_QUICK_BLUETOOTH_ON,          /* Dark */
    UI_QUICK_BLUETOOTH_CONNECTING,  /* Fades in and out */
    UI_QUICK_BLUETOOTH_CONNECTED,   /* Dark, and the volume has the icon of headphones */
    UI_QUICK_BLUETOOTH_FAILED,      /* Pale with a red cross: the chip does not work */
} ui_quick_bluetooth_t;

/* These do nothing while the pop-up is closed. percent is 0 to 100 for the volume, and 5 to 100 for the brightness. The
 * volume slider stops at the volume limit, so set that first. */
void ui_QuickSettingsScreen_set_volume_limit(int percent);
void ui_QuickSettingsScreen_set_volume(int percent, bool muted);
void ui_QuickSettingsScreen_set_brightness(int percent);
void ui_QuickSettingsScreen_set_wifi(ui_wifi_t wifi);

/* Also works while the pop-up is closed, so that it opens with the right shortcuts. */
void ui_QuickSettingsScreen_set_bluetooth(ui_quick_bluetooth_t bluetooth);

#ifdef __cplusplus
}
#endif
