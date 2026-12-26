/**
 * The music library: every song on the SD card, found by a scan in the background after the start. It reads MP3, AAC,
 * M4A, FLAC, WAV, Ogg and Opus files in all folders, apart from hidden and system ones and those whose name starts with
 * a dot. A damaged file is left out, and so is one whose path is longer than 1024 bytes, which cannot be opened.
 *
 * Songs can be used as soon as they are found. After each EVENT_LIBRARY, ask again:
 *
 *   for (const Playlist& playlist : Library_Playlists()) { ... }  // "All songs", then each folder with songs
 *   const LibrarySongs songs = Library_Songs(LIBRARY_ALL_SONGS);  // In the order to play them
 *   Song song;
 *   if (Library_Song(songs[0], &song)) {
 *       SD_FS.open(song.path.c_str());  // Or fopen of "/sdcard" + song.path
 *   }
 *
 * The numbers of songs and playlists hold until the restart, also while the scan goes on, and are never used for
 * anything else. To remember a song for longer, save its path and look it up with Library_Find. At the start, it is found
 * once the saved library is loaded or the scan reaches it, so if it is not found, wait until `scanning` is false.
 * A song that is listed may be gone, or its card: cope with a file that does not open.
 *
 * The result is saved on the card, in the hidden folder "/.mika", which is all that the library writes. So the next start
 * lists the songs at once, and reads only new and changed files.
 *
 * All functions copy what they return, and are safe from any task, but not from an interrupt or the constructor of a
 * global variable. Library_Playlists and Library_Songs sort, so with thousands of songs call them when something
 * changed, not many times a second.
 */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "PsramAllocator.h"

constexpr uint32_t LIBRARY_ALL_SONGS = 0;  // The playlist with every song
constexpr uint32_t LIBRARY_NO_SONG = 0;

struct Song {
    uint32_t id;
    std::string path;    // From the card's root, such as "/Jazz/So What.mp3"
    std::string title;   // The file's name without the extension, if the file has no title
    std::string artist;  // Empty if unknown
    std::string album;   // Empty if unknown
    uint16_t track;      // 0 if unknown
    uint32_t seconds;    // 0 if unknown
};

struct Playlist {
    uint32_t id;
    std::string name;  // The folder's name, "SD card" for the card's root, or "All songs"
    std::string path;  // The folder, such as "/Jazz"
    uint32_t songs;    // How many
};

using LibrarySongs = PsramVector<uint32_t>;  // Numbers of songs

// Starts the scan. Call it after the card was mounted. True also without a card: the library is then empty.
bool Library_Start();

// Goes through the card again, in the background, after files on it were added, renamed or deleted. A renamed song gets a
// new number. While a scan runs, one more follows it. Does nothing without a card. Call it after Library_Start.
void Library_Rescan();

// For a shutdown, before the SD card is closed: a scan that is going on stops at the next file, without saving, and no
// other starts until the restart. An index that is being saved is finished first. Returns at once.
void Library_LeaveCard();
bool Library_HasLeftCard();  // True once no scan runs. Also if Library_Start was not called

// "All songs" first, then the folders that have songs of their own, in the order of their paths.
std::vector<Playlist> Library_Playlists();

// A folder's songs are in the order of their track numbers, then of their file names. All songs are in the order of
// their titles. Empty if there is no such playlist.
LibrarySongs Library_Songs(uint32_t playlist);

// False if there is no such song, any more.
bool Library_Song(uint32_t id, Song* song);

// The song with this path, or LIBRARY_NO_SONG.
uint32_t Library_Find(const std::string& path);
