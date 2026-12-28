#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../ui_events.h"
#include "../ui_screen.h"
#include "ui_QuickSettingsScreen.h"  /* ui_wifi_t */

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_NowPlayingScreen;  /* The home screen */

#define UI_NOW_PLAYING_COVER 64  /* Pixels each way */

/* Whether there is music, and if not, why */
typedef enum {
    UI_MUSIC_READY,
    UI_MUSIC_NO_CARD,
    UI_MUSIC_UNREADABLE,  /* There is a card, but it cannot be read */
    UI_MUSIC_SEARCHING,   /* No song found yet */
    UI_MUSIC_NO_SONGS,
} ui_music_t;

typedef struct {
    ui_music_t music;       /* Unless it is UI_MUSIC_READY, only this counts */
    bool chosen;            /* There is a song. Without one, only shuffle and repeat below count */
    const char * title;
    const char * artist;    /* "" if unknown */
    const uint16_t * cover; /* RGB565, UI_NOW_PLAYING_COVER square, or NULL. Not copied: it must stay until the next call
                             * or until the screen is closed */
    bool playing;
    bool shuffle;
    ui_repeat_t repeat;
    uint32_t position;      /* Seconds into the song */
    uint32_t seconds;       /* Its length, 0 if unknown */
} ui_now_playing_t;

typedef enum {
    UI_RADIO_STOPPED,     /* Also after it gave up on a station */
    UI_RADIO_CONNECTING,  /* Also after a dropout */
    UI_RADIO_LIVE,
} ui_radio_state_t;

typedef struct {
    ui_radio_state_t state;
    const char * station;
    const char * song;      /* "" if the station does not send it. Only shown while it is live */
} ui_radio_t;

/* These do nothing while the screen is closed. The first two decide whether the screen shows the music or the radio.
 * percent is 0 to 100, or negative if unknown */
void ui_NowPlayingScreen_set(const ui_now_playing_t * now);
void ui_NowPlayingScreen_set_radio(const ui_radio_t * radio);
void ui_NowPlayingScreen_set_battery(int percent);
void ui_NowPlayingScreen_set_wifi(ui_wifi_t wifi);
void ui_NowPlayingScreen_set_headphones(bool on); /* The sound goes to headphones. Works while the screen is closed too */
void ui_NowPlayingScreen_set_unread(int count); /* Messages of the device. A mark that opens them shows while there are any */

#ifdef __cplusplus
}
#endif
