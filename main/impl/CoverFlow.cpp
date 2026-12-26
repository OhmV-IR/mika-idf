// The albums of CoverFlowScreen, see the ui_event_album_ functions in main/ui/ui_events.h. All of it runs on the UI
// task, and nothing here waits: covers are loaded by their own task, and the player only takes a note.
#include "ui_events.h"

#include <iterator>
#include <string_view>

#include "CoverService.h"
#include "LibraryService.h"
#include "PlayerService.h"

namespace {

struct Album {
    uint32_t id = 0;  // Of its playlist in the library
    PsramString name;
    PsramString folder;
    PsramString first;  // The title of its first song, once first_known
    bool first_known = false;
};

struct Held {
    CoverPtr cover;  // The screen draws these pixels
    uint32_t album = 0;
};

}  // namespace

static PsramVector<Album> s_albums;
static Held s_held[UI_ALBUM_COVER_SLOTS][2];  // A medium and a large one for each slot
static PsramString s_playing;                 // What ui_event_album_song gave last, if the song plays

static bool Exists(int album) {
    return album >= 0 && static_cast<size_t>(album) < s_albums.size();
}

static bool In_Folder(const std::string& path, const PsramString& folder) {
    const size_t slash = path.rfind('/');
    const std::string_view parent = slash == 0 ? std::string_view("/") : std::string_view(path).substr(0, slash);
    return parent == std::string_view(folder);
}

int ui_event_albums(void) {
    s_albums.clear();
    for (const Playlist& playlist : Library_Playlists()) {
        if (playlist.id != LIBRARY_ALL_SONGS) {
            s_albums.push_back({playlist.id, PsramString(playlist.name.begin(), playlist.name.end()),
                                PsramString(playlist.path.begin(), playlist.path.end()), {}, false});
        }
    }
    return static_cast<int>(s_albums.size());
}

uint32_t ui_event_album_id(int album) {
    return Exists(album) ? s_albums[album].id : LIBRARY_ALL_SONGS;  // No album has that number
}

const char* ui_event_album_name(int album) {
    return Exists(album) ? s_albums[album].name.c_str() : "";
}

const char* ui_event_album_song(int album) {
    if (!Exists(album)) {
        return "";
    }
    Album& shown = s_albums[album];
    const PlayerEvent status = Player_Status();
    Song song;
    if (status.state != PLAYER_STOPPED && Library_Song(status.song, &song) && In_Folder(song.path, shown.folder)) {
        s_playing.assign(song.title.begin(), song.title.end());
        return s_playing.c_str();
    }
    if (!shown.first_known) {  // Once, because it sorts the album's songs
        const LibrarySongs songs = Library_Songs(shown.id);
        if (!songs.empty() && Library_Song(songs.front(), &song)) {
            shown.first.assign(song.title.begin(), song.title.end());
            shown.first_known = true;
        }
    }
    return shown.first.c_str();
}

int ui_event_album_playing(void) {
    const PlayerEvent status = Player_Status();
    Song song;
    if (status.song == LIBRARY_NO_SONG || !Library_Song(status.song, &song)) {
        return -1;
    }
    for (size_t i = 0; i < s_albums.size(); i++) {
        if (In_Folder(song.path, s_albums[i].folder)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

const uint16_t* ui_event_album_cover(int album, int slot, int size) {
    if (slot < 0 || slot >= static_cast<int>(std::size(s_held))) {
        return nullptr;
    }
    Held& held = s_held[slot][size == COVER_LARGE];
    if (!Exists(album)) {
        held = {};
        return nullptr;
    }
    const uint32_t id = s_albums[album].id;
    CoverPtr cover;
    // While it is loaded again, the one that is shown stays
    if (Cover_OfPlaylist(id, size, &cover) != COVER_LOADING || held.album != id) {
        held = {std::move(cover), id};
    }
    return held.cover ? held.cover->pixels.data() : nullptr;
}

void ui_event_album_play(int album) {
    if (Exists(album)) {
        Player_Play(s_albums[album].id, LIBRARY_NO_SONG);
    }
}

void ui_event_albums_closed(void) {
    for (auto& slot : s_held) {
        for (Held& held : slot) {
            held = {};
        }
    }
    s_albums.clear();
    s_albums.shrink_to_fit();
}
