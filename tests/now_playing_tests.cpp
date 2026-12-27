// Tests what the home screen is filled with and what its controls ask of the player and the radio, with a pretend player,
// radio, library, cover service and screen. The real screen is tested by tools/ui_check/sim/tests.c. See CMakeLists.txt for how to run
// them.
#include "CoverService.h"
#include "Events.h"
#include "LibraryService.h"
#include "NowPlaying.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "ui.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The player ----

static PlayerEvent s_player;
static std::vector<std::string> s_asked;

PlayerEvent Player_Status() { return s_player; }
void Player_Toggle() { s_asked.push_back("toggle"); }
void Player_Next() { s_asked.push_back("next"); }
void Player_Previous() { s_asked.push_back("previous"); }
void Player_Seek(uint32_t seconds) { s_asked.push_back("seek " + std::to_string(seconds)); }
void Player_SetShuffle(bool shuffle) { s_asked.push_back(shuffle ? "shuffle on" : "shuffle off"); }
void Player_SetRepeat(RepeatMode repeat) { s_asked.push_back("repeat " + std::to_string(static_cast<int>(repeat))); }

// ---- The radio ----

static RadioStatus s_radio;

RadioStatus Radio_Status() { return s_radio; }
void Radio_Play(size_t station) { s_asked.push_back("radio play " + std::to_string(station)); }
void Radio_Next() { s_asked.push_back("radio next"); }
void Radio_Previous() { s_asked.push_back("radio previous"); }
void Radio_Stop() { s_asked.push_back("radio stop"); }

// ---- The library and the covers ----

bool Library_Song(uint32_t id, Song* song) {
    if (id != 7 && id != 8) {
        return false;
    }
    *song = {id, "/a.mp3", id == 7 ? "Yellow" : "Trouble", id == 7 ? "Cold play" : "", "", 0, 176};
    return true;
}

static CoverPtr s_cover;  // Of song 7, once loaded

CoverState Cover_OfSong(uint32_t song, int size, CoverPtr* cover) {
    CHECK(size == COVER_SMALL);
    *cover = song == 7 ? s_cover : nullptr;
    return *cover ? COVER_READY : COVER_LOADING;
}

// ---- The screen ----

const ui_screen_t ui_NowPlayingScreen = {"NowPlayingScreen"};
static bool s_open = true;
static ui_now_playing_t s_shown;
static std::string s_title, s_artist;
static int s_sets, s_radio_sets;
static ui_radio_state_t s_radio_state;
static std::string s_station, s_radio_song;

bool ui_is_open(const ui_screen_t* screen) { return screen == &ui_NowPlayingScreen && s_open; }

void ui_NowPlayingScreen_set(const ui_now_playing_t* now) {
    s_sets++;
    s_shown = *now;
    s_title = now->title ? now->title : "";
    s_artist = now->artist ? now->artist : "";
}

void ui_NowPlayingScreen_set_radio(const ui_radio_t* radio) {
    s_radio_sets++;
    s_radio_state = radio->state;
    s_station = radio->station;
    s_radio_song = radio->song;
}

// ---- Tests ----

static void Library(bool scanning, uint32_t songs) {
    Event event = {EVENT_LIBRARY, {}};
    event.library = {scanning, songs};
    Events_Publish(event);
}

static void Without_music_it_says_why() {
    s_player = {};
    NowPlaying_Show();  // The library has said nothing yet
    CHECK(s_shown.music == UI_MUSIC_SEARCHING && !s_shown.chosen);
    Library(true, 0);
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_SEARCHING);
    Library(false, 0);
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_NO_SONGS);
    Library(true, 3);  // Songs can be played while more are looked for
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_READY && !s_shown.chosen);

    // The library goes on listing the songs of a card that was taken out
    s_player.song = 7;
    s_player.card = STORAGE_CARD_NONE;
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_NO_CARD && !s_shown.chosen);
    s_player.card = STORAGE_CARD_UNREADABLE;
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_UNREADABLE);
    s_player.card = STORAGE_CARD_UNKNOWN;
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_UNREADABLE);
}

static void The_song_follows_the_player() {
    Library(false, 3);
    s_player = {PLAYER_PLAYING, REPEAT_ALL, true, 7, 84, 176, STORAGE_CARD_READY};
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_READY && s_shown.chosen);
    CHECK(s_title == "Yellow" && s_artist == "Cold play");
    CHECK(s_shown.playing && s_shown.shuffle && s_shown.repeat == UI_REPEAT_ALL);
    CHECK(s_shown.position == 84 && s_shown.seconds == 176);
    CHECK(s_shown.cover == nullptr);  // Still loading

    auto cover = std::make_shared<Cover>();
    cover->size = COVER_SMALL;
    cover->pixels.assign(COVER_SMALL * COVER_SMALL, 0x1234);
    s_cover = cover;
    NowPlaying_Show();
    CHECK(s_shown.cover == cover->pixels.data());

    // The screen's pixels stay, also when the cache lets go of them
    const std::weak_ptr<const Cover> kept = s_cover;
    cover.reset();
    s_cover.reset();
    CHECK(!kept.expired());

    s_player = {PLAYER_PAUSED, REPEAT_ONE, false, 8, 0, 0, STORAGE_CARD_READY};
    NowPlaying_Show();
    CHECK(s_title == "Trouble" && s_artist.empty() && s_shown.cover == nullptr && kept.expired());
    CHECK(!s_shown.playing && !s_shown.shuffle && s_shown.repeat == UI_REPEAT_ONE);
    CHECK(s_shown.position == 0 && s_shown.seconds == 0);

    s_player = {PLAYER_STOPPED, REPEAT_OFF, false, 99, 0, 0, STORAGE_CARD_READY};  // A song that is gone
    NowPlaying_Show();
    CHECK(s_shown.music == UI_MUSIC_READY && !s_shown.chosen && !s_shown.playing && s_shown.repeat == UI_REPEAT_OFF);
}

static void A_closed_screen_is_left_alone_and_its_cover_freed() {
    auto cover = std::make_shared<Cover>();
    cover->pixels.assign(COVER_SMALL * COVER_SMALL, 0);
    s_cover = cover;
    s_player = {PLAYER_PLAYING, REPEAT_OFF, false, 7, 1, 176, STORAGE_CARD_READY};
    NowPlaying_Show();
    const std::weak_ptr<const Cover> kept = s_cover;
    cover.reset();
    s_cover.reset();
    const int sets = s_sets;
    s_open = false;
    NowPlaying_Show();
    CHECK(s_sets == sets && kept.expired());
    s_open = true;
}

static void The_controls_steer_the_player() {
    s_asked.clear();
    ui_event_play_pause();
    ui_event_previous();
    ui_event_next();
    ui_event_set_shuffle(true);
    ui_event_set_shuffle(false);
    ui_event_set_repeat(UI_REPEAT_ALL);
    ui_event_set_repeat(UI_REPEAT_ONE);
    ui_event_set_repeat(UI_REPEAT_OFF);
    ui_event_seek(42);
    CHECK((s_asked == std::vector<std::string>{"toggle", "previous", "next", "shuffle on", "shuffle off", "repeat 1",
                                               "repeat 2", "repeat 0", "seek 42"}));
}

// What the screen shows after everything there is to show was asked for
static bool Shows_radio() {
    const int music = s_sets, radio = s_radio_sets;
    NowPlaying_Show();
    CHECK(s_sets + s_radio_sets == music + radio + (s_open ? 1 : 0));
    return s_radio_sets > radio;
}

static void The_radio_takes_the_place_of_the_music_and_back() {
    s_player = {PLAYER_PLAYING, REPEAT_OFF, false, 7, 1, 176, STORAGE_CARD_READY};
    s_radio = {RADIO_STOPPED, {}, 0, "FIP", "", ""};
    CHECK(!Shows_radio());  // There is a station, but nobody played it

    // A station starts. The player only notices a moment later
    s_radio = {RADIO_CONNECTING, {}, 1, "Radio Paradise", "", ""};
    CHECK(Shows_radio() && s_radio_state == UI_RADIO_CONNECTING && s_station == "Radio Paradise");
    s_player.state = PLAYER_PAUSED;
    CHECK(Shows_radio());
    s_radio = {RADIO_PLAYING, {}, 1, "Radio Paradise", "RP Main Mix", "Miles Davis - So What"};
    CHECK(Shows_radio() && s_radio_state == UI_RADIO_LIVE && s_station == "Radio Paradise");
    CHECK(s_radio_song == "Miles Davis - So What");
    s_radio.title.clear();  // Many stations send none
    CHECK(Shows_radio() && s_radio_song.empty());

    // It stays while it is stopped, given up or silenced by an alarm
    s_radio.state = RADIO_STOPPED;
    CHECK(Shows_radio() && s_radio_state == UI_RADIO_STOPPED && s_station == "Radio Paradise");
    s_radio.state = RADIO_FAILED;
    CHECK(Shows_radio() && s_radio_state == UI_RADIO_STOPPED);

    // Music starts. The radio only notices a moment later
    s_radio.state = RADIO_PLAYING;
    CHECK(Shows_radio());
    s_player.state = PLAYER_PLAYING;
    s_radio.state = RADIO_STOPPED;
    CHECK(!Shows_radio() && s_title == "Yellow" && s_shown.playing);
    s_player.state = PLAYER_PAUSED;
    CHECK(!Shows_radio());
}

static void What_played_last_is_known_when_the_screen_opens() {
    s_open = false;
    s_player.state = PLAYER_PAUSED;
    s_radio = {RADIO_PLAYING, {}, 0, "FIP", "", ""};
    CHECK(!Shows_radio());
    s_radio.state = RADIO_STOPPED;
    s_open = true;
    CHECK(Shows_radio() && s_station == "FIP");

    s_open = false;
    s_player.state = PLAYER_PLAYING;
    Shows_radio();
    s_player.state = PLAYER_PAUSED;
    s_open = true;
    CHECK(!Shows_radio());
}

static void Without_a_card_the_radio_still_shows() {
    s_player = {};
    s_player.card = STORAGE_CARD_NONE;
    s_radio = {RADIO_PLAYING, {}, 0, "FIP", "", ""};
    CHECK(Shows_radio());
    s_radio = {};  // Every station was removed
    CHECK(!Shows_radio() && s_shown.music == UI_MUSIC_NO_CARD);
}

static void The_controls_steer_the_radio_while_it_shows() {
    s_asked.clear();
    s_radio = {RADIO_CONNECTING, {}, 2, "Swiss Jazz", "", ""};
    CHECK(Shows_radio());
    ui_event_play_pause();
    s_radio.state = RADIO_PLAYING;
    ui_event_play_pause();
    s_radio.state = RADIO_STOPPED;
    ui_event_play_pause();
    s_radio.state = RADIO_FAILED;
    ui_event_play_pause();
    ui_event_next();
    ui_event_previous();
    s_player.state = PLAYER_PLAYING;
    CHECK(!Shows_radio());
    ui_event_play_pause();
    ui_event_next();
    ui_event_previous();
    CHECK((s_asked == std::vector<std::string>{"radio stop", "radio stop", "radio play 2", "radio play 2", "radio next",
                                               "radio previous", "toggle", "next", "previous"}));
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Without_music_it_says_why);
    RUN(The_song_follows_the_player);
    RUN(A_closed_screen_is_left_alone_and_its_cover_freed);
    RUN(The_controls_steer_the_player);
    RUN(The_radio_takes_the_place_of_the_music_and_back);
    RUN(What_played_last_is_known_when_the_screen_opens);
    RUN(Without_a_card_the_radio_still_shows);
    RUN(The_controls_steer_the_radio_while_it_shows);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
