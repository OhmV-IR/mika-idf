// What NowPlayingScreen shows and what its controls ask for, see NowPlaying.h and main/ui/ui_events.h. Runs on the UI
// task, so nothing here may wait.
#include "NowPlaying.h"

#include "CoverService.h"
#include "Events.h"
#include "LibraryService.h"
#include "PlayerService.h"
#include "ui.h"  // LVGL UI (main/ui)

static_assert(UI_NOW_PLAYING_COVER == COVER_SMALL);

static ui_music_t Music(CardState card) {
    if (card == STORAGE_CARD_NONE) {
        return UI_MUSIC_NO_CARD;
    }
    if (card != STORAGE_CARD_READY) {
        return UI_MUSIC_UNREADABLE;
    }
    // Also before the library has said anything
    Event event;
    if (!Events_Latest(EVENT_LIBRARY, &event)) {
        return UI_MUSIC_SEARCHING;
    }
    if (event.library.songs > 0) {
        return UI_MUSIC_READY;
    }
    return event.library.scanning ? UI_MUSIC_SEARCHING : UI_MUSIC_NO_SONGS;
}

void NowPlaying_Show() {
    static CoverPtr s_cover;  // The screen draws these pixels, so they are kept as long as it shows them
    if (!ui_is_open(&ui_NowPlayingScreen)) {
        s_cover.reset();
        return;
    }

    const PlayerEvent player = Player_Status();
    ui_now_playing_t shown = {};
    shown.music = Music(player.card);
    shown.playing = player.state == PLAYER_PLAYING;
    shown.shuffle = player.shuffle;
    shown.repeat = player.repeat == REPEAT_ALL   ? UI_REPEAT_ALL
                   : player.repeat == REPEAT_ONE ? UI_REPEAT_ONE
                                                 : UI_REPEAT_OFF;
    shown.position = player.position;
    shown.seconds = player.seconds;

    Song song;
    CoverPtr cover;
    if (shown.music == UI_MUSIC_READY && Library_Song(player.song, &song)) {
        shown.chosen = true;
        shown.title = song.title.c_str();
        shown.artist = song.artist.c_str();
        Cover_OfSong(player.song, COVER_SMALL, &cover);
        shown.cover = cover ? cover->pixels.data() : nullptr;
    }
    ui_NowPlayingScreen_set(&shown);
    s_cover = cover;  // Only now, because the screen drew the one before until here
}

void ui_event_play_pause(void) {
    Player_Toggle();
}

void ui_event_previous(void) {
    Player_Previous();
}

void ui_event_next(void) {
    Player_Next();
}

void ui_event_set_shuffle(bool shuffle) {
    Player_SetShuffle(shuffle);
}

void ui_event_set_repeat(ui_repeat_t repeat) {
    Player_SetRepeat(repeat == UI_REPEAT_ALL ? REPEAT_ALL : repeat == UI_REPEAT_ONE ? REPEAT_ONE : REPEAT_OFF);
}

void ui_event_seek(uint32_t seconds) {
    Player_Seek(seconds);
}
