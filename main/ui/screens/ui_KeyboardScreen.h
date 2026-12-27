/**
 * @file ui_KeyboardScreen.h
 * An on-screen keyboard that any screen can open to ask for a line of text:
 *
 *   static void on_password(const char * text) { ... }
 *
 *   static const ui_keyboard_t keyboard = {
 *       .prompt = "Password", .max_length = 63, .password = true, .confirmed = on_password,
 *   };
 *   ui_KeyboardScreen_open(&keyboard);
 *
 * It is an overlay, so the screen that opened it stays open below it.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_KEYBOARD_MAX_LENGTH 127

typedef struct {
    const char * prompt;     /* What to type. Two short lines fit, and the rest is cut off. May be NULL */
    const char * text;       /* Text to start with, ASCII only. May be NULL */
    uint16_t max_length;     /* No more characters than this can be typed. 0 means UI_KEYBOARD_MAX_LENGTH */
    bool password;           /* Shows dots, with a button to show the text */

    /* Gets the text, which may be empty, after the keyboard closed. The text is wiped when this returns, so copy it.
     * Not called if the user cancels, or if something else closes the keyboard. */
    void (*confirmed)(const char * text);
} ui_keyboard_t;

/* The strings are copied. Does nothing if the keyboard is already open. */
void ui_KeyboardScreen_open(const ui_keyboard_t * keyboard);

/* Use the function above. This is for the list of screens in ui.c. */
extern const ui_screen_t ui_KeyboardScreen;

#ifdef __cplusplus
}
#endif
