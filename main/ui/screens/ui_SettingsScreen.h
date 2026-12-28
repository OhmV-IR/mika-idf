/**
 * @file ui_SettingsScreen.h
 * The list of settings pages. To add a page, write it like any other screen, and add it to PAGES in ui_SettingsScreen.c.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char * label;
    const char * layer;           /* The row's name in Figma, for ui-check */
    const lv_img_dsc_t * icon;
    const ui_screen_t * screen;   /* What tapping the row opens */
} ui_settings_page_t;

/* The screen of page i, or NULL after the last one. */
const ui_screen_t * ui_SettingsScreen_page(size_t i);

/* Whether the device has a Bluetooth chip. Otherwise the list has no page for it. Works while the screen is closed too. */
void ui_SettingsScreen_set_bluetooth(bool has_bluetooth);

#ifdef UI_SIM
/* For ui-check: shows these pages from the next time it opens, to compare with Figma, which also has pages that are
 * not built yet. NULL shows the real ones again. */
void ui_SettingsScreen_use_pages(const ui_settings_page_t * pages, size_t count);
#endif

extern const ui_screen_t ui_SettingsScreen;

#ifdef __cplusplus
}
#endif
