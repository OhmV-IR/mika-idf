/**
 * @file ui_UploadScreen.h
 * Add music from a phone or computer. The upload page is on while this screen is open: it calls ui_event_upload_on when
 * it opens and ui_event_upload_off when it closes, whatever closes it.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_UPLOAD_STARTING,         /* No address yet: the device looks for a network, or makes its own */
    UI_UPLOAD_READY,            /* The QR code opens the page */
    UI_UPLOAD_HOTSPOT,          /* The QR code joins the device's own network */
    UI_UPLOAD_RECEIVING,        /* A file is arriving */
    UI_UPLOAD_NO_CARD,
    UI_UPLOAD_UNREADABLE_CARD,
} ui_upload_state_t;

typedef struct {
    ui_upload_state_t state;
    const char * address;           /* Such as "http://192.168.1.20" */
    const char * pin;               /* 6 digits */
    const char * network;           /* The device's own, and its password */
    const char * password;
    const char * file;              /* The name of the one that is arriving, or "" */
    int percent;                    /* Of that file, or of the last one */
    int files;                      /* Added since the screen opened */
} ui_upload_t;

extern const ui_screen_t ui_UploadScreen;

/* Copies the texts. After a file, its progress stays for a moment, so that the screen is calm between two files. */
void ui_UploadScreen_set(const ui_upload_t * upload);

/* Uploads were turned off, so the screen goes back. */
void ui_UploadScreen_stopped(void);

#ifdef __cplusplus
}
#endif
