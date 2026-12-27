#include "PlayerCommands.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "LibraryService.h"
#include "PlayerService.h"

static void Print_Playlists() {
    const std::vector<Playlist> playlists = Library_Playlists();
    for (size_t i = 0; i < playlists.size(); i++) {
        printf("  %u  %s (%u songs)\n", static_cast<unsigned>(i + 1), playlists[i].path.c_str(),
               static_cast<unsigned>(playlists[i].songs));
    }
}

static void Print_Song(const char* start, uint32_t id) {
    Song song;
    if (Library_Song(id, &song)) {
        printf("%s%s\n", start, song.path.c_str());
    }
}

static void Print_Status() {
    static const char* const STATES[] = {"stopped", "paused", "playing"};
    static const char* const REPEATS[] = {"off", "all", "one"};
    const PlayerEvent status = Player_Status();
    printf("Music: %s, %u of %u s, shuffle %s, repeat %s\n", STATES[status.state],
           static_cast<unsigned>(status.position), static_cast<unsigned>(status.seconds), status.shuffle ? "on" : "off",
           REPEATS[status.repeat]);
    Print_Song("  ", status.song);
}

// The number after what was read so far, from 1, or 0 if there is none
static size_t Number(std::istringstream& words) {
    std::string word;
    words >> word;
    const long number = std::strtol(word.c_str(), nullptr, 10);
    return number > 0 ? static_cast<size_t>(number) : 0;
}

// The playlist and song with these numbers, as "music list" shows them. The song can be left out
static bool Chosen(std::istringstream& words, uint32_t* playlist, uint32_t* song) {
    const std::vector<Playlist> playlists = Library_Playlists();
    const size_t list = Number(words);
    if (list < 1 || list > playlists.size()) {
        printf("There is no such playlist, see music list\n");
        return false;
    }
    *playlist = playlists[list - 1].id;
    *song = LIBRARY_NO_SONG;
    const size_t number = Number(words);
    const LibrarySongs songs = Library_Songs(*playlist);
    if (number > songs.size()) {
        printf("There is no such song, see music list %u\n", static_cast<unsigned>(list));
        return false;
    }
    if (number > 0) {
        *song = songs[number - 1];
    }
    return true;
}

static void List(std::istringstream& words) {
    const size_t list = Number(words);
    const std::vector<Playlist> playlists = Library_Playlists();
    if (list < 1 || list > playlists.size()) {
        Print_Playlists();
        return;
    }
    const LibrarySongs songs = Library_Songs(playlists[list - 1].id);
    for (size_t i = 0; i < songs.size(); i++) {
        printf("  %u  ", static_cast<unsigned>(i + 1));
        Print_Song("", songs[i]);
    }
}

bool PlayerCommands_Handle(const std::string& line) {
    std::istringstream words(line);
    std::string word;
    words >> word;
    if (word != "music") {
        return false;
    }
    std::string what;
    std::string how;
    words >> what;
    uint32_t playlist = 0;
    uint32_t song = 0;
    if (what == "list") {
        List(words);
    } else if (what == "play") {
        if ((words >> std::ws).eof()) {
            Player_Resume();
        } else if (Chosen(words, &playlist, &song)) {
            Player_Play(playlist, song);
        }
    } else if (what == "pause") {
        Player_Pause();
    } else if (what == "toggle") {
        Player_Toggle();
    } else if (what == "next") {
        Player_Next();
    } else if (what == "previous") {
        Player_Previous();
    } else if (what == "seek") {
        std::string seconds;
        words >> seconds;
        Player_Seek(static_cast<uint32_t>(std::strtoul(seconds.c_str(), nullptr, 10)));
    } else if (what == "add") {
        if (Chosen(words, &playlist, &song) && song != LIBRARY_NO_SONG) {
            Player_PlayNext(song);
        }
    } else if (what == "shuffle" && words >> how && (how == "on" || how == "off")) {
        Player_SetShuffle(how == "on");
    } else if (what == "repeat" && words >> how && (how == "off" || how == "all" || how == "one")) {
        Player_SetRepeat(how == "off" ? REPEAT_OFF : how == "all" ? REPEAT_ALL : REPEAT_ONE);
    } else if (what == "status") {
        Print_Status();
    } else {
        printf("music list [playlist]           The playlists, or the songs of one\n"
               "music play [<playlist> [song]]  Play on, or a playlist from a song\n"
               "music pause, toggle             Pause, or play and pause\n"
               "music next, previous            Change song\n"
               "music seek <seconds>            Jump in the song\n"
               "music add <playlist> <song>     Play it next\n"
               "music shuffle on|off\n"
               "music repeat off|all|one\n"
               "music status                    What plays now\n");
    }
    return true;
}
