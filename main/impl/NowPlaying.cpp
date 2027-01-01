// What NowPlayingScreen shows and what its controls ask for, see NowPlaying.h and main/ui/ui_events.h. Runs on the UI
// task, so nothing here may wait.
#include "NowPlaying.h"

#include "CoverService.h"
#include "Events.h"
#include "LibraryService.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "ui.h"  // LVGL UI (main/ui)

// Without one of the two, Player_Status and the like are in the headers and say that it is never on

static_assert(UI_NOW_PLAYING_COVER == COVER_SMALL);

#if CONFIG_MIKA_MUSIC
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
#endif

static bool Is_On(const RadioStatus& radio) {
    return radio.state == RADIO_CONNECTING || radio.state == RADIO_PLAYING;
}

#if CONFIG_MIKA_MUSIC
static bool s_is_radio = false;  // The radio played last, and not music. The screen shows it, also once it is stopped
#else
static constexpr bool s_is_radio = true;
#endif

#if CONFIG_MIKA_RADIO
static void Show_Radio(const RadioStatus& radio) {
    ui_radio_t shown = {};
    shown.state = radio.state == RADIO_PLAYING ? UI_RADIO_LIVE : Is_On(radio) ? UI_RADIO_CONNECTING : UI_RADIO_STOPPED;
    shown.station = radio.name.c_str();
    shown.song = radio.title.c_str();
    ui_NowPlayingScreen_set_radio(&shown);
}
#endif

#if CONFIG_MIKA_MUSIC
void NowPlaying_Show() {
    static CoverPtr s_cover;  // The screen draws these pixels, so they are kept as long as it shows them
    const PlayerEvent player = Player_Status();
    const RadioStatus radio = Radio_Status();
    // For a moment after one of them starts, the other still thinks that it plays
    if (Is_On(radio)) {
        s_is_radio = true;
    } else if (player.state == PLAYER_PLAYING || radio.name.empty()) {  // No name: every station was removed
        s_is_radio = false;
    }
    if (!ui_is_open(&ui_NowPlayingScreen)) {
        s_cover.reset();
        return;
    }
#if CONFIG_MIKA_RADIO
    if (s_is_radio) {
        Show_Radio(radio);
        s_cover.reset();
        return;
    }
#endif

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
#else
void NowPlaying_Show() {
    if (ui_is_open(&ui_NowPlayingScreen)) {
        Show_Radio(Radio_Status());
    }
}
#endif

void ui_event_play_pause(void) {
#if CONFIG_MIKA_MUSIC
    if (!s_is_radio) {
        Player_Toggle();
        return;
    }
#endif
    const RadioStatus radio = Radio_Status();
    if (Is_On(radio)) {
        Radio_Stop();
    } else {
        Radio_Play(radio.station);
    }
}

void ui_event_previous(void) {
    if (s_is_radio) {
        Radio_Previous();
        return;
    }
#if CONFIG_MIKA_MUSIC
    Player_Previous();
#endif
}

void ui_event_next(void) {
    if (s_is_radio) {
        Radio_Next();
        return;
    }
#if CONFIG_MIKA_MUSIC
    Player_Next();
#endif
}

#if CONFIG_MIKA_MUSIC
void ui_event_set_shuffle(bool shuffle) {
    Player_SetShuffle(shuffle);
}

void ui_event_set_repeat(ui_repeat_t repeat) {
    Player_SetRepeat(repeat == UI_REPEAT_ALL ? REPEAT_ALL : repeat == UI_REPEAT_ONE ? REPEAT_ONE : REPEAT_OFF);
}

void ui_event_seek(uint32_t seconds) {
    Player_Seek(seconds);
}
#endif
