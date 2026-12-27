/**
 * @file ui_LibraryScreen.h
 * All songs by title, or the songs of one folder. A tap plays the list from that song, a long press offers "Play next",
 * and the A-Z button jumps by letter. Both lists come back to where they were left.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

extern const ui_screen_t ui_LibraryScreen;        /* All songs */
extern const ui_screen_t ui_LibraryFolderScreen;  /* One folder's. Open it with ui_LibraryScreen_open_folder */

/* Opens the songs of a folder, in track order. playlist as in the library, and name is its title, which is copied. */
void ui_LibraryScreen_open_folder(uint32_t playlist, const char * name);

/* Lists the songs again. Call it when the library has changed, and when either screen was just created. */
void ui_LibraryScreen_update(bool scanning);

/* The song that is marked as playing, or 0 */
void ui_LibraryScreen_set_playing(uint32_t song);
