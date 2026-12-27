// Tests what LibraryScreen asks for, with a pretend library and player. See CMakeLists.txt for how to run them.
#include "LibraryService.h"
#include "PlayerService.h"
#include "ui_events.h"

#include <cstdio>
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

// ---- The pretend services ----

// Song i + 1 has title s_titles[i]. They are in the order in which the library sorts titles. "" for one that is gone
static std::vector<std::string> s_titles = {"1999",   "[Intro]", "_blank", "africa",       "Autumn Leaves", "Better Together",
                                            "Delta",  "yellow",  "Zoo",    "\xC3\x89t\xC3\xA9", "\xC5\xB6"};
static uint32_t s_played_playlist, s_played_song, s_next_song;

LibrarySongs Library_Songs(uint32_t playlist) {
    LibrarySongs songs;
    if (playlist == LIBRARY_ALL_SONGS) {
        for (uint32_t i = 0; i < s_titles.size(); i++) {
            songs.push_back(i + 1);
        }
    } else if (playlist == 3) {
        songs = {5, 2};
    }
    return songs;
}

bool Library_Song(uint32_t id, Song* song) {
    if (id < 1 || id > s_titles.size() || s_titles[id - 1].empty()) {
        return false;
    }
    *song = {id, "", s_titles[id - 1], id == 4 ? "Toto" : "", "", 0, 0};
    return true;
}

void Player_Play(uint32_t playlist, uint32_t song) {
    s_played_playlist = playlist;
    s_played_song = song;
}

void Player_PlayNext(uint32_t song) { s_next_song = song; }

// ---- Tests ----

static void The_songs_come_by_their_number_in_the_list() {
    CHECK(ui_event_songs(UI_ALL_SONGS) == 11);
    ui_song_t song;
    CHECK(ui_event_song(3, &song) && song.id == 4 && std::string(song.title) == "africa");
    CHECK(std::string(song.artist) == "Toto");
    CHECK(!ui_event_song(-1, &song) && !ui_event_song(11, &song));
    CHECK(ui_event_song_position(4) == 3 && ui_event_song_position(99) == -1);

    CHECK(ui_event_songs(3) == 2);
    CHECK(ui_event_song(0, &song) && song.id == 5);
    CHECK(ui_event_song_position(2) == 1 && ui_event_song_position(4) == -1);

    ui_event_songs_closed();
    CHECK(!ui_event_song(0, &song) && ui_event_song_position(2) == -1);
}

static void Letters_point_at_their_first_song() {
    ui_event_songs(UI_ALL_SONGS);
    CHECK(ui_event_song_letter(0) == 0);                          // Digits and the symbols before 'a'
    CHECK(ui_event_song_letter(1) == 3);                          // Capitals and small letters are the same
    CHECK(ui_event_song_letter(2) == 5);
    CHECK(ui_event_song_letter(3) == -1);                         // No song starts with C
    CHECK(ui_event_song_letter(4) == 6);
    CHECK(ui_event_song_letter('Y' - 'A' + 1) == 7);
    CHECK(ui_event_song_letter('Z' - 'A' + 1) == 8);
    CHECK(ui_event_song_letter(UI_SONG_LETTERS - 1) == 9);        // Accented letters come after Z

    s_titles[5] = "";  // Gone since the songs were listed
    CHECK(ui_event_song_letter(4) == 6);
    CHECK(ui_event_song_letter(2) == -1);
    s_titles[5] = "Better Together";
}

static void Without_songs_no_letter_has_one() {
    CHECK(ui_event_songs(99) == 0);
    for (int letter = 0; letter < UI_SONG_LETTERS; letter++) {
        CHECK(ui_event_song_letter(letter) == -1);
    }
}

static void Choosing_a_song_tells_the_player() {
    ui_event_song_play(3, 5);
    CHECK(s_played_playlist == 3 && s_played_song == 5);
    ui_event_song_play_next(2);
    CHECK(s_next_song == 2);
}

#define RUN(test) (printf("%s\n", #test), test())

int main() {
    RUN(The_songs_come_by_their_number_in_the_list);
    RUN(Letters_point_at_their_first_song);
    RUN(Without_songs_no_letter_has_one);
    RUN(Choosing_a_song_tells_the_player);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
