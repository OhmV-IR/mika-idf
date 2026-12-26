/**
 * Plays files from the SD card, using the ESP32-audioI2S library to decode them. Only for AudioService.cpp.
 */
#pragma once
#include "AudioEngine.h"

// Prepares the decoder and its task. False if there is too little memory, and then no file plays.
bool AudioFile_Init();

// The source for files. Its Start plays the file that was chosen last.
AudioSource& AudioFile_Source();
void AudioFile_Choose(const char* path);
