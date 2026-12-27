/**
 * What the upload page may do on the SD card, which holds the user's only music. For UploadApi.cpp and UploadService.cpp
 * only.
 *
 * Every name and path comes from a browser, so none of them is trusted:
 *
 * - A path is followed one folder at a time, and each part must be a name exactly as the folder lists it. So "..", a
 *   backslash, another spelling and FAT's short names, such as "MIKA~1" for "/.mika", lead nowhere.
 * - Hidden and system entries and names that start with a dot are not part of the music area, and cannot be reached.
 * - Only music and cover pictures can be added, renamed or deleted. Nothing is ever written over.
 * - A file arrives in "/.mika/upload" and is moved into its folder once it is complete and on the card.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "LibraryFiles.h"
#include "PsramAllocator.h"

constexpr uint64_t UPLOAD_RESERVE = 1024 * 1024;  // Left free on the card, for the library's saved list
constexpr size_t UPLOAD_CHUNK = 16 * 1024;        // Written this much at a time, from PSRAM

enum UploadResult : uint8_t {
    UPLOAD_OK,
    UPLOAD_NO_CARD,
    UPLOAD_BAD_NAME,
    UPLOAD_NOT_FOUND,
    UPLOAD_EXISTS,
    UPLOAD_UNSUPPORTED,   // Neither music nor a cover picture
    UPLOAD_WRONG_ENDING,  // A rename must keep what comes after the last dot
    UPLOAD_DAMAGED,       // The ending says music or a picture, the contents do not
    UPLOAD_EMPTY,
    UPLOAD_TOO_BIG,       // For FAT32, whatever is free
    UPLOAD_CARD_FULL,
    UPLOAD_LOST,          // The connection was lost
    UPLOAD_STOPPED,       // Uploads were turned off
    UPLOAD_FAILED,        // The card could not be read or written
};

// Where the bytes of an uploaded file come from.
class UploadSource {
    public:
        // Waits for up to `length` bytes and returns how many came. 0 if the connection was lost, -1 to stop.
        virtual int Read(uint8_t* data, size_t length) = 0;
        virtual void Trusted() {}  // Called once the request is known to have the right PIN

    protected:
        ~UploadSource() = default;
};

// The folders, music files and cover pictures in a folder such as "/" or "/Jazz", in no particular order.
UploadResult UploadFiles_List(std::string_view folder, PsramVector<LibraryEntry>* entries);

// UPLOAD_OK also if the folder is there already. `made` is its name, which may differ in capitals.
UploadResult UploadFiles_MakeFolder(std::string_view folder, std::string_view name, PsramString* made);

// A new name for a folder or file, which stays where it is.
UploadResult UploadFiles_Rename(std::string_view path, std::string_view name);

// A folder is deleted with the music and cover pictures in it and in its folders. What else it holds stays, and so do the
// folders around that: `kept` counts it. `removed` counts the files that were deleted.
UploadResult UploadFiles_Remove(std::string_view path, uint32_t* removed, uint32_t* kept);

// Whether a file of this size could be added, before it is sent.
UploadResult UploadFiles_Check(std::string_view folder, std::string_view name, uint64_t size);

// Adds a file of `size` bytes. Unless the result is UPLOAD_OK, nothing is added and nothing else is changed.
UploadResult UploadFiles_Receive(std::string_view folder, std::string_view name, uint64_t size, UploadSource& source);

// Sees to what uploads left behind that were cut off by the power: what was still arriving is deleted, and a file that
// was complete is moved into its folder. True if one was. Not while a file is being received.
bool UploadFiles_CleanUp();
