/**
 * Covers: the pictures of songs and playlists, decoded and resized in a task of its own, and a cache of the last ones.
 *
 * A song's cover is the picture inside its file, else an image in its folder named cover, folder, front, albumart or
 * album (.jpg, .jpeg or .png). A playlist's is such an image in its folder, else the picture inside its first song.
 * "All songs" has none. See PictureDecoder.h for which pictures can be used. One that cannot is passed over.
 *
 * Asking never waits. After each EVENT_COVER and EVENT_LIBRARY, ask again for the covers that are on screen:
 *
 *   static CoverPtr s_shown;  // The widget draws these pixels, so keep them as long as it shows them
 *   CoverPtr cover;
 *   Cover_OfSong(song, COVER_SMALL, &cover);
 *   ui_Cover_set(widget, cover ? cover->pixels.data() : nullptr, COVER_SMALL);  // NULL shows the placeholder
 *   s_shown = cover;
 *
 * ui_Cover_create in main/ui/components/ui_Cover.h makes the widget. The one asked for last is loaded first, so ask
 * for the most important one last, and only ask for what is on screen. At most 32 wait, and older ones are forgotten.
 *
 * The cache holds at most COVER_CACHE_BYTES of pixels. What it drops stays in memory while someone holds its CoverPtr.
 * When there is too little memory for a picture, it stays COVER_LOADING, and an EVENT_COVER follows a few seconds later,
 * so that it is asked for again.
 *
 * When a scan of the card ends, each cover is read again the next time it is asked for, and until then the old one is
 * given.
 *
 * All functions are safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>

#include "PsramAllocator.h"

// The sizes of the Figma frames. Any from 1 to COVER_MAX can be asked for
constexpr int COVER_SMALL = 64;    // NowPlayingScreen
constexpr int COVER_MEDIUM = 88;   // CoverFlowScreen, at the sides
constexpr int COVER_LARGE = 105;   // CoverFlowScreen, the chosen one
constexpr int COVER_MAX = 360;

struct Cover {
    int size;                      // Pixels each way
    PsramVector<uint16_t> pixels;  // size * size in RGB565, row by row, as LVGL draws them
};

using CoverPtr = std::shared_ptr<const Cover>;

enum CoverState : uint8_t {
    COVER_LOADING,  // Ask again after the next EVENT_COVER
    COVER_READY,
    COVER_NONE,  // There is no picture that can be used: show the placeholder
};

#if CONFIG_MIKA_COVERS
constexpr size_t COVER_CACHE_BYTES = CONFIG_MIKA_COVER_CACHE_KB * 1024;

// Starts the task.
bool Cover_Start();

// The cover of a song or playlist, by its number in LibraryService.h. `cover` gets the picture if the state is
// COVER_READY, and is empty otherwise.
CoverState Cover_OfSong(uint32_t song, int size, CoverPtr* cover);
CoverState Cover_OfPlaylist(uint32_t playlist, int size, CoverPtr* cover);

// For a shutdown, before the SD card is closed: no more covers are loaded until the restart. Returns at once.
void Cover_LeaveCard();
bool Cover_HasLeftCard();  // True once the one that was loading is done. Also if Cover_Start was not called

// What the task does, again and again: waits up to wait_ms for something to do and then does all there is. For the
// task itself and for tests/.
void Cover_Work(uint32_t wait_ms);

#else  // Without covers, everything shows the placeholder

inline CoverState Cover_OfSong(uint32_t, int, CoverPtr* cover) {
    cover->reset();
    return COVER_NONE;
}
#endif
