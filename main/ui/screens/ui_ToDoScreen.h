/**
 * @file ui_ToDoScreen.h
 * The daily checklist. A tap on a line ticks or unticks it, holding it changes its text, and clearing that text deletes
 * it. The keyboard button adds a line. main/impl/TodoService.cpp keeps the list: what the user does goes to the
 * ui_event_todo_ functions in ui_events.h, and every change comes back through ui_ToDoScreen_set.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_TODO_MAX    20  /* Lines. MOST_TODOS in TodoService.h */
#define UI_TODO_LENGTH 40  /* Bytes of a line's text. LONGEST_TODO */

typedef struct {
    uint32_t id;
    const char * text;  /* Shown in capitals, and in dots if it does not fit. Copied */
    bool ticked;
} ui_todo_t;

/* The whole list. Does nothing while the screen is closed. */
void ui_ToDoScreen_set(const ui_todo_t * items, int count);

extern const ui_screen_t ui_ToDoScreen;

#ifdef __cplusplus
}
#endif
