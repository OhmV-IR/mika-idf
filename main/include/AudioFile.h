/**
 * Plays files from the SD card and web streams, using the ESP32-audioI2S library to decode them. Files are only for
 * AudioService.cpp, streams only for RadioService.cpp. There is one decoder, so starting one source ends the other.
 */
#pragma once
#include <chrono>
#include <cstdint>
#include <string>

#include "AudioEngine.h"

// Prepares the decoder and its task. False if there is too little memory, and then no file plays.
bool AudioFile_Init();

// For a shutdown, before the SD card is closed: closes the file that is open, and opens nothing more until the restart.
// Returns at once. Sound that is decoded already can still be played, so a fade out stays clean.
void AudioFile_LeaveCard();
bool AudioFile_HasLeftCard();  // True once no file is open. Also if AudioFile_Init was not called

// For the sleep timer: files and streams get quieter from now on, are silent after this time, and stay silent until
// AudioFile_EndFade. No setting changes, and other sounds, such as an alarm, are as loud as ever. Safe from any task
void AudioFile_FadeOut(std::chrono::milliseconds over);
void AudioFile_EndFade();  // They are as loud as the volume says again

// The source for files. Its Start plays the file that was chosen last.
AudioSource& AudioFile_Source();

// Chooses the file for the next Start, and how far into the song it begins. To jump there, `seconds` says how long the
// song is, or 0 if unknown, and then the decoder's estimate is used. A file that does not allow a jump plays from the
// beginning. Returns a number for this attempt, to find it in the status.
uint32_t AudioFile_Choose(const char* path, uint32_t start_ms = 0, uint32_t seconds = 0);

// Holds the sound of this attempt where it is, or lets it go on. The file stays open: stop the source to close it.
void AudioFile_Pause(uint32_t attempt, bool paused);

struct FileStatus {
    uint32_t chosen;       // The number that the last AudioFile_Choose returned
    uint32_t attempt;      // The one that Start began last, and that the rest is about. 0 before any
    bool sound;            // Some of it was played
    bool ended;            // There is no more: the end of the file, or it cannot be played
    uint32_t position_ms;  // In the song, up to what was played
    uint32_t seconds;      // The length that was chosen, or else the decoder's estimate. 0 if unknown
};

// Safe from any task
FileStatus AudioFile_FileStatus();

// ---- Web streams ----

enum StreamState : uint8_t {
    STREAM_OPENING,  // Connecting
    STREAM_OPEN,     // Connected. Sound has arrived once `received` is not 0
    STREAM_ENDED,    // It failed, or ended
};

struct StreamStatus {
    uint32_t attempt;     // The number from AudioFile_ChooseStream of the address that was opened last. 0 before any
    StreamState state;
    uint32_t received;    // Frames of sound since it was opened
    std::string station;  // What the station calls itself. Empty until it says
    std::string title;    // The current song, the same
};

// The source for streams. Its Start connects to the address that was chosen last.
AudioSource& AudioFile_Stream();

// Chooses the address for the next Start, which may be a playlist. An empty one connects to nothing, which is needed
// without Wi-Fi. Returns a number for this attempt, to find it in the status.
uint32_t AudioFile_ChooseStream(const char* url);

// Safe from any task
StreamStatus AudioFile_StreamStatus();
