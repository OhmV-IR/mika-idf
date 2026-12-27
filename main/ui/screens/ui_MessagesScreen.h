/**
 * @file ui_MessagesScreen.h
 * The messages that the device leaves for the user, newest first. Their wording is in ../ui_message_texts.h. Messages
 * that were unread when the screen opened keep their mark until it closes.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_MAILS_MAX 10  /* MOST_MAILS in MailboxService.h */

typedef struct {
    uint32_t id;        /* Any number that stays with the message while the screen is open */
    const char * text;  /* Copied */
    bool unread;
    bool colours;       /* It gets a button to the colours */
} ui_mail_t;

extern const ui_screen_t ui_MessagesScreen;

/* Does nothing while the screen is closed. */
void ui_MessagesScreen_set(const ui_mail_t * mails, int count);

/* If the display is awake, so neither dimmed nor off. UiTask.cpp tells before LVGL runs, also while the screen is closed.
 * Once it is awake and nothing covers the screen, the user sees the messages. If any was unread, this then calls
 * ui_event_messages_read. */
void ui_MessagesScreen_set_awake(bool awake);

#ifdef __cplusplus
}
#endif
