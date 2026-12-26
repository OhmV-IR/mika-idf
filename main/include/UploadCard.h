// The part of the upload page that uses the SD card beyond what LibraryFiles.h does. For UploadFiles.cpp only.
// tests/ has its own version.
//
// Paths are from the card's root and start with '/'. Names are UTF-8.
#pragma once
#include <cstddef>
#include <cstdint>

#include "SongTags.h"

bool UploadCard_Free(uint64_t* bytes);

// Makes a new file, never writing over one. Returns a number for the functions below, or -1.
int UploadCard_Create(const char* path);
bool UploadCard_Write(int file, const void* data, size_t length);  // True once all of it is written
bool UploadCard_Sync(int file);   // Records on the card what was written, so that it can be deleted after a power cut
bool UploadCard_Close(int file);  // True once all of it is on the card. The number is free afterwards, also if false

// Whether the file looks like music of this format.
TagsResult UploadCard_CheckSong(const char* path, uint32_t size, AudioFormat format);
