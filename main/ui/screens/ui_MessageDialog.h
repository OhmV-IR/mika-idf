/**
 * @file ui_MessageDialog.h
 * Shows an error, or asks a question, on top of whatever is open.
 *
 * Do not call this to show a message: use Message_Show or Message_Ask in main/include/Messages.h, which also work from
 * other tasks and queue messages. UiTask.cpp calls this for them.
 */
#pragma once
#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Text that does not fit ends in dots. */
typedef struct {
    const char * title;   /* One line */
    const char * text;    /* Up to 4 lines, about 90 characters */
    const char * button;  /* NULL means "OK" */
    const char * cancel;  /* The left button of a question. NULL for an error, which has one button and closes by itself */

    /* Called once, after the dialog closed. May open the next one.
     * confirmed: true if the user pressed the main button, and not the left one, and did not swipe up. */
    void (*closed)(bool confirmed);
} ui_message_t;

/* The strings are copied. Does nothing if a message is already open. */
void ui_MessageDialog_open(const ui_message_t * message);

/* Closes it as if the user swiped it away. */
void ui_MessageDialog_close(void);

/* Use the functions above. This is for the list of screens in ui.c, and for ui_is_open(). */
extern const ui_screen_t ui_MessageDialog;

#ifdef __cplusplus
}
#endif
