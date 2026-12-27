/**
 * @file ui_AppMenuScreen.h
 * Every feature of the device, opened by the button, as pages of 3 x 3. Figma frames 58757:719 (page 1) and 58757:720
 * (page 2). Swiping left goes to the next page, and swiping right is back, as everywhere.
 *
 * A new feature needs one line in ENTRIES in ui_AppMenuScreen.c.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char * name;           /* Below the icon */
    const char * layer;          /* Its name in Figma */
    const lv_img_dsc_t * icon;   /* 32 x 32, alpha only */
    const ui_screen_t * screen;  /* What a tap opens */
} ui_menu_entry_t;

/* What a single press of the device button does: opens the menu from any screen, and in the menu returns to
 * NowPlayingScreen. Does nothing while a message is open, which covers the screen and must be answered. */
void ui_AppMenu_button(void);

/* How many messages of the device are unread, which the Messages entry shows. Does nothing while the menu is closed. */
void ui_AppMenu_set_unread(int count);

/* Whether today has a mood. The Mood entry then opens the chart, and not the question. Works while the menu is closed too. */
void ui_AppMenu_set_mood_chosen(bool chosen);

#ifdef UI_SIM
/* For ui-check: shows these in place of the features that exist, from the next time the menu opens. 
 * The entries must stay in memory. With NULL, only so many of those that exist, or all of them with 0. */
void ui_AppMenu_set_entries(const ui_menu_entry_t * entries, int count);
#endif

extern const ui_screen_t ui_AppMenuScreen;  /* Page 1 */
extern const ui_screen_t ui_AppMenuPage2;

#ifdef __cplusplus
}
#endif
