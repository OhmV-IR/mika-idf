// The list of LibraryScreen, see the ui_event_song functions in main/ui/ui_events.h. All of it runs on the UI task, and
// nothing here waits: the player only takes a note.
#include "ui_events.h"

#include <algorithm>
#include <string>

#include "LibraryService.h"
#include "PlayerService.h"

static_assert(UI_ALL_SONGS == LIBRARY_ALL_SONGS, "The screen means all songs by it");

static LibrarySongs s_songs;  // Numbers only, so thousands cost little
static Song s_song;           // Whose texts ui_event_song gave last

int ui_event_songs(uint32_t playlist) {
    s_songs = Library_Songs(playlist);
    return static_cast<int>(s_songs.size());
}

bool ui_event_song(int song, ui_song_t* info) {
    if (song < 0 || static_cast<size_t>(song) >= s_songs.size() || !Library_Song(s_songs[song], &s_song)) {
        return false;
    }
    *info = {s_song.id, s_song.title.c_str(), s_song.artist.c_str()};
    return true;
}

int ui_event_song_position(uint32_t id) {
    const auto found = std::find(s_songs.begin(), s_songs.end(), id);
    return found != s_songs.end() ? static_cast<int>(found - s_songs.begin()) : -1;
}

// The library compares titles byte by byte, with capitals as small letters, so what comes before 'a' is the top of the
// list and what comes after 'z', such as accented letters, is its end
static int Letter_Of(const std::string& title) {
    unsigned char first = title.empty() ? 0 : static_cast<unsigned char>(title[0]);
    if (first >= 'A' && first <= 'Z') {
        first = static_cast<unsigned char>(first - 'A' + 'a');
    }
    return first < 'a' ? 0 : first <= 'z' ? first - 'a' + 1 : UI_SONG_LETTERS - 1;
}

int ui_event_song_letter(int letter) {
    // The titles are sorted, so the letters are in order. Songs that are gone since they were listed are stepped over
    Song song;
    size_t low = 0;
    size_t high = s_songs.size();
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        size_t found = middle;
        while (found < high && !Library_Song(s_songs[found], &song)) {
            found++;
        }
        if (found < high && Letter_Of(song.title) < letter) {
            low = found + 1;
        } else {
            high = middle;
        }
    }
    while (low < s_songs.size() && !Library_Song(s_songs[low], &song)) {
        low++;
    }
    return low < s_songs.size() && Letter_Of(song.title) == letter ? static_cast<int>(low) : -1;
}

void ui_event_song_play(uint32_t playlist, uint32_t id) {
    Player_Play(playlist, id);
}

void ui_event_song_play_next(uint32_t id) {
    Player_PlayNext(id);
}

void ui_event_songs_closed(void) {
    LibrarySongs().swap(s_songs);
    s_song = {};
}
