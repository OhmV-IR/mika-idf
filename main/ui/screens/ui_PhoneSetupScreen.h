/**
 * @file ui_PhoneSetupScreen.h
 * Set up Wi-Fi from a phone. Figma frames 58790:1206 (waiting), 58790:1215 (phone-connected), 58790:1229 (joining) and
 * 58790:1241 (failed).
 *
 * The device's own network is on while this screen is open: it calls ui_event_setup_on when it opens and
 * ui_event_setup_off when it closes, whatever closes it.
 */
#pragma once

#include "../ui_screen.h"
#include "ui_WifiStatusScreen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_SETUP_STARTING,  /* The device's own network is not there yet */
    UI_SETUP_WAITING,   /* The QR code joins it */
    UI_SETUP_PHONE,     /* A phone did */
    UI_SETUP_JOINING,   /* What was chosen on the phone */
    UI_SETUP_FAILED,
} ui_setup_state_t;

typedef struct {
    ui_setup_state_t state;
    ui_wifi_state_t failure;  /* What went wrong. Only with UI_SETUP_FAILED */
    const char * network;     /* The device's own, and its password. Without letters that a QR code needs a backslash for */
    const char * password;
    const char * address;     /* Of the page, such as "http://192.168.4.1" */
    const char * chosen;      /* The network that is being joined, or could not be */
} ui_setup_t;

extern const ui_screen_t ui_PhoneSetupScreen;

/* Copies the texts. Does nothing while the screen is closed. */
void ui_PhoneSetupScreen_set(const ui_setup_t * setup);

/* The setup has ended. If it worked, WifiStatusScreen takes this one's place, and otherwise this one goes back. */
void ui_PhoneSetupScreen_ended(bool joined);

#ifdef __cplusplus
}
#endif
