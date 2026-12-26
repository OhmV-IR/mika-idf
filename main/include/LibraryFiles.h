// The part of the library that uses the SD card. For LibraryService.cpp, LibraryIndex.cpp and CoverService.cpp only,
// everything else uses LibraryService.h. tests/library_tests.cpp and tests/cover_tests.cpp have their own versions,
// which use folders on the PC.
//
// Paths are from the card's root and start with '/', such as "/Jazz/So What.mp3". Names are UTF-8.
#pragma once
#include <cstdint>
#include <cstdio>

#include "PsramAllocator.h"

struct LibraryEntry {
    PsramString name;
    bool folder;
    bool hidden;  // Has the attribute "hidden" or "system"
    uint32_t size;
    uint32_t modified;  // Only ever compared, to see whether the file changed
};

bool LibraryFiles_CardThere();

// Adds everything in the folder, with full names, to `entries`. False if the folder could not be read to its end.
bool LibraryFiles_List(const char* folder, PsramVector<LibraryEntry>* entries);

// As fopen, and NULL if it fails.
FILE* LibraryFiles_Open(const char* path, const char* mode);

// True if the folder now exists.
bool LibraryFiles_MakeFolder(const char* path);
bool LibraryFiles_Remove(const char* path);
bool LibraryFiles_Rename(const char* from, const char* to);  // Fails if `to` exists
