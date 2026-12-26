/**
 * Plays files from the SD card and web streams, using the ESP32-audioI2S library to decode them. Files are only for
 * AudioService.cpp, streams only for RadioService.cpp. There is one decoder, so starting one source ends the other.
 */
#pragma once
#include <cstdint>
#include <string>

#include "AudioEngine.h"

// Prepares the decoder and its task. False if there is too little memory, and then no file plays.
bool AudioFile_Init();

// For a shutdown, before the SD card is closed: closes the file that is open, and opens nothing more until the restart.
// Returns at once. Sound that is decoded already can still be played, so a fade out stays clean.
void AudioFile_LeaveCard();
bool AudioFile_HasLeftCard();  // True once no file is open. Also if AudioFile_Init was not called

// The source for files. Its Start plays the file that was chosen last.
AudioSource& AudioFile_Source();
void AudioFile_Choose(const char* path);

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
