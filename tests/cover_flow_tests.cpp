// Tests what CoverFlowScreen asks for, with a pretend library, covers and player. See CMakeLists.txt for how to run them.
#include "CoverService.h"
#include "LibraryService.h"
#include "PlayerService.h"
#include "ui_events.h"

#include <cstdio>
#include <map>
#include <string>
#include <utility>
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

// Song 1 is in the root, songs 2 and 3 in /Jazz, and song 4 in /Rock/Jazz
static const std::vector<Song> SONGS = {
    {1, "/Alone.mp3", "Alone", "", "", 0, 0},
    {2, "/Jazz/So What.mp3", "So What", "", "", 1, 0},
    {3, "/Jazz/Blue.mp3", "Blue in Green", "", "", 2, 0},
    {4, "/Rock/Jazz/Riff.mp3", "Riff", "", "", 0, 0},
};

static std::vector<Playlist> s_playlists = {
    {LIBRARY_ALL_SONGS, "All songs", "/", 4},
    {1, "SD card", "/", 1},
    {2, "Jazz", "/Jazz", 2},
    {3, "Jazz", "/Rock/Jazz", 1},
};
static int s_sorted;  // How often the songs of a playlist were asked for

std::vector<Playlist> Library_Playlists() { return s_playlists; }

LibrarySongs Library_Songs(uint32_t playlist) {
    s_sorted++;
    if (playlist == 1) {
        return {1};
    }
    if (playlist == 2) {
        return {2, 3};
    }
    if (playlist == 3) {
        return {4};
    }
    return {};
}

bool Library_Song(uint32_t id, Song* song) {
    if (id < 1 || id > SONGS.size()) {
        return false;
    }
    *song = SONGS[id - 1];
    return true;
}

static PlayerEvent s_player = {};
PlayerEvent Player_Status() { return s_player; }

static std::vector<std::pair<uint32_t, uint32_t>> s_plays;
void Player_Play(uint32_t playlist, uint32_t song) { s_plays.push_back({playlist, song}); }

// The cache: what it has of each playlist and size
static std::map<std::pair<uint32_t, int>, std::pair<CoverState, CoverPtr>> s_cache;

CoverState Cover_OfPlaylist(uint32_t playlist, int size, CoverPtr* cover) {
    const auto found = s_cache.find({playlist, size});
    if (found == s_cache.end()) {
        cover->reset();
        return COVER_LOADING;
    }
    *cover = found->second.second;
    return found->second.first;
}

static std::weak_ptr<const Cover> Load(uint32_t playlist, int size) {
    auto cover = std::make_shared<Cover>();
    cover->size = size;
    cover->pixels.assign(static_cast<size_t>(size) * size, static_cast<uint16_t>(playlist));
    s_cache[{playlist, size}] = {COVER_READY, cover};
    return cover;
}

static void Song_Of(uint32_t song, PlayerState state) {
    s_player.song = song;
    s_player.state = state;
}

// ---- Tests ----

static void The_albums_are_the_folders_with_songs() {
    CHECK(ui_event_albums() == 3);
    CHECK(std::string(ui_event_album_name(0)) == "SD card" && ui_event_album_id(0) == 1);
    CHECK(std::string(ui_event_album_name(1)) == "Jazz" && ui_event_album_id(1) == 2);
    CHECK(std::string(ui_event_album_name(2)) == "Jazz" && ui_event_album_id(2) == 3);
    CHECK(std::string(ui_event_album_name(-1)).empty() && std::string(ui_event_album_name(3)).empty());
}

static void A_tap_plays_the_album_from_its_start() {
    ui_event_albums();
    s_plays.clear();
    ui_event_album_play(1);
    ui_event_album_play(3);
    ui_event_album_play(-1);
    CHECK(s_plays.size() == 1 && s_plays[0].first == 2 && s_plays[0].second == LIBRARY_NO_SONG);
}

static void The_song_is_the_one_that_plays_or_else_the_first() {
    ui_event_albums();
    Song_Of(0, PLAYER_STOPPED);
    s_sorted = 0;
    CHECK(std::string(ui_event_album_song(1)) == "So What");
    CHECK(std::string(ui_event_album_song(1)) == "So What" && s_sorted == 1);  // Looked up once
    CHECK(ui_event_album_playing() == -1);

    Song_Of(3, PLAYER_PLAYING);
    CHECK(std::string(ui_event_album_song(1)) == "Blue in Green");
    CHECK(std::string(ui_event_album_song(0)) == "Alone" && std::string(ui_event_album_song(2)) == "Riff");
    CHECK(ui_event_album_playing() == 1);
    Song_Of(3, PLAYER_PAUSED);
    CHECK(std::string(ui_event_album_song(1)) == "Blue in Green");
    Song_Of(3, PLAYER_STOPPED);  // Nothing plays it, but the queue is still on it
    CHECK(std::string(ui_event_album_song(1)) == "So What" && ui_event_album_playing() == 1);
    Song_Of(1, PLAYER_PLAYING);  // In the root
    CHECK(ui_event_album_playing() == 0);
    Song_Of(4, PLAYER_PLAYING);  // Not the other folder of the same name
    CHECK(ui_event_album_playing() == 2 && std::string(ui_event_album_song(1)) == "So What");
    CHECK(std::string(ui_event_album_song(5)).empty());
}

static void A_cover_is_kept_for_as_long_as_its_slot_shows_it() {
    ui_event_albums();
    CHECK(ui_event_album_cover(1, 0, COVER_MEDIUM) == nullptr);  // Not there yet

    std::weak_ptr<const Cover> medium = Load(2, COVER_MEDIUM);
    std::weak_ptr<const Cover> large = Load(2, COVER_LARGE);
    const uint16_t* pixels = ui_event_album_cover(1, 0, COVER_MEDIUM);
    CHECK(pixels == medium.lock()->pixels.data());
    CHECK(ui_event_album_cover(1, 0, COVER_LARGE) == large.lock()->pixels.data());

    s_cache.clear();  // The cache drops them, and is loading again
    CHECK(!medium.expired() && !large.expired());
    CHECK(ui_event_album_cover(1, 0, COVER_MEDIUM) == pixels);  // What is shown stays
    CHECK(ui_event_album_cover(-1, 0, COVER_LARGE) == nullptr && large.expired() && !medium.expired());

    // The slot goes to another album, whose cover is not there: the old one is let go, not shown for it
    CHECK(ui_event_album_cover(2, 0, COVER_MEDIUM) == nullptr && medium.expired());

    s_cache[{3, COVER_MEDIUM}] = {COVER_NONE, nullptr};
    CHECK(ui_event_album_cover(2, 0, COVER_MEDIUM) == nullptr);
    CHECK(ui_event_album_cover(0, -1, COVER_MEDIUM) == nullptr);
    CHECK(ui_event_album_cover(0, UI_ALBUM_COVER_SLOTS, COVER_MEDIUM) == nullptr);
}

static void Closing_lets_go_of_everything() {
    ui_event_albums();
    std::weak_ptr<const Cover> first = Load(1, COVER_MEDIUM);
    std::weak_ptr<const Cover> last = Load(3, COVER_LARGE);
    ui_event_album_cover(0, 0, COVER_MEDIUM);
    ui_event_album_cover(2, UI_ALBUM_COVER_SLOTS - 1, COVER_LARGE);
    s_cache.clear();
    CHECK(!first.expired() && !last.expired());
    ui_event_albums_closed();
    CHECK(first.expired() && last.expired());
    CHECK(std::string(ui_event_album_name(0)).empty());
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(The_albums_are_the_folders_with_songs);
    RUN(A_tap_plays_the_album_from_its_start);
    RUN(The_song_is_the_one_that_plays_or_else_the_first);
    RUN(A_cover_is_kept_for_as_long_as_its_slot_shows_it);
    RUN(Closing_lets_go_of_everything);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
