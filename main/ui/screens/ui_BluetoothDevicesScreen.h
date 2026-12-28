/**
 * @file ui_BluetoothDevicesScreen.h
 * Bluetooth headphones: a switch, those that are paired, and a way to add others. BluetoothAddScreen looks for new ones,
 * and BluetoothStatusScreen connects them. Figma frames 58806:1218 (off), 58806:1232 (list), 58806:1328 (scanning),
 * 58806:1340 (found) and 58806:1423 (none).
 *
 * Only a device with the added Bluetooth chip leads here, see bluetooth/README.md. As on WifiListScreen, nothing appears
 * under a finger, and the rows wait until nobody has used them for a second.
 */
#pragma once

#include <stdbool.h>

#include "../ui_events.h"
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_BLUETOOTH_OFF,
    UI_BLUETOOTH_STARTING,        /* Takes about 2 seconds */
    UI_BLUETOOTH_ON,
    UI_BLUETOOTH_BROKEN,          /* The chip does not answer */
    UI_BLUETOOTH_OTHER_FIRMWARE,  /* The chip's firmware does not fit this one */
} ui_bluetooth_t;

#define UI_HEADPHONES_MAX 16  /* On either list. The others are left out */

/* The paired headphones, in the order to show them. They are copied, and only shown while Bluetooth is on. Does nothing
 * while the screen is closed. */
void ui_BluetoothDevicesScreen_set(ui_bluetooth_t state, const ui_headphones_t * headphones, int count);

/* The headphones that were found so far, in the order to show them. They are copied. scanning is true while looking for
 * more. Does nothing while the screen is closed. */
void ui_BluetoothAddScreen_set(const ui_headphones_t * headphones, int count, bool scanning);

/* Bluetooth is off, or does not work any more. The screen goes back. */
void ui_BluetoothAddScreen_stopped(void);

extern const ui_screen_t ui_BluetoothDevicesScreen;
extern const ui_screen_t ui_BluetoothAddScreen;

#ifdef __cplusplus
}
#endif
