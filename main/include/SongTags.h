/**
 * Reads the title, artist, album, track number and length of a music file, for the library, and the pictures in it,
 * for CoverService.
 *
 *   MP3         ID3v2.2 to 2.4 and ID3v1
 *   AAC         ADTS, with the same tags as MP3. Its length is an estimate
 *   M4A         The tags that iTunes writes
 *   FLAC, Ogg   Vorbis comments, also for Opus and FLAC inside Ogg
 *   WAV         LIST INFO and ID3v2
 *
 * Pictures are read from ID3v2 (APIC and PIC), the covr atom of M4A, and the picture blocks of FLAC and Ogg.
 *
 * A damaged file or tag never makes it crash, read outside the file or loop forever.
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>

#include "PictureDecoder.h"

enum AudioFormat : uint8_t {
    AUDIO_UNKNOWN,  // Not a music file
    AUDIO_MP3,
    AUDIO_AAC,
    AUDIO_M4A,
    AUDIO_FLAC,
    AUDIO_WAV,
    AUDIO_OGG,  // Also .oga and .opus
};

// From the extension, in capitals or not.
AudioFormat AudioFormat_FromName(std::string_view name);

// The texts are UTF-8 on one line, at most SONG_TAG_MAX bytes, and empty if the file does not say.
constexpr size_t SONG_TAG_MAX = 765;

struct SongTags {
    std::string title;
    std::string artist;
    std::string album;
    uint16_t track = 0;    // 0 if unknown
    uint32_t seconds = 0;  // 0 if unknown
};

enum TagsResult : uint8_t {
    TAGS_READ,        // It looks like music. Any of the tags may still be empty
    TAGS_DAMAGED,     // This is not a file that can be played
    TAGS_UNREADABLE,  // Reading failed, so nothing is known about the file
};

// `size` is that of the file, which must be open for reading.
TagsResult SongTags_Read(FILE* file, uint32_t size, AudioFormat format, SongTags* tags);

// Calls `use` with each picture in the file, as it is stored, until it returns true: front covers first, then the
// others, and at most 4. True if `use` did. `size` is that of the file, which must be open for reading.
bool SongTags_ReadPicture(FILE* file, uint32_t size, AudioFormat format,
                          const std::function<bool(PictureStream&)>& use);
