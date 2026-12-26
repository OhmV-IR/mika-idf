#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Figma: PlaylistsScreen 129:271. Tapping a playlist plays it */
extern const ui_screen_t ui_PlaylistsScreen;

#define UI_NO_PLAYLIST UINT32_MAX

typedef struct {
    uint32_t id;       /* For ui_event_play_playlist */
    const char * name;
} ui_playlist_t;

/* Shows these playlists in this order. With none it says why: the card is still being looked through, or there is no
 * music. Copies what it needs. Does nothing while the screen is closed. */
void ui_PlaylistsScreen_set(const ui_playlist_t * playlists, uint32_t count, bool scanning);

/* Marks the playlist in use, or none with UI_NO_PLAYLIST. */
void ui_PlaylistsScreen_set_playing(uint32_t playlist);

#ifdef __cplusplus
}
#endif
