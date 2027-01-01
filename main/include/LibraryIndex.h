/**
 * The saved form of the library, so that only new and changed files are read at the next start. It is a cache: if it is
 * missing, damaged or from an older version, the files are read again. For LibraryService.cpp.
 *
 * Change VERSION in LibraryIndex.cpp when SongTags reads files differently, so that all of them are read again.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstdint>
#include <cstdio>

#include "PsramAllocator.h"

constexpr size_t LIBRARY_MAX_PATH = 1024;  // In bytes. A longer one cannot be opened with fopen or SD_FS
constexpr size_t LIBRARY_MAX_SONGS = CONFIG_MIKA_MOST_SONGS;

struct SongRecord {
    PsramString path;  // From the card's root
    PsramString title, artist, album;
    uint32_t size = 0;      // Of the file, to see whether it changed
    uint32_t modified = 0;  // As well
    uint32_t seconds = 0;
    uint16_t track = 0;
    bool damaged = false;  // Not a song. Kept, so that it is not read again while it does not change

    // Not saved
    uint32_t id = 0;
    uint32_t folder = 0;  // Of its playlist
    bool seen = false;    // By the scan that is going on
};

using SongRecords = PsramVector<SongRecord>;

bool LibraryIndex_Write(FILE* file, const SongRecords& songs);

// False if the file is not a complete index, and then `songs` is to be ignored.
bool LibraryIndex_Read(FILE* file, SongRecords* songs);
