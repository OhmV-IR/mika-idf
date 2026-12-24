/**
 * Plays sound. One thing plays at a time: starting another fades out the first, and the newest request wins.
 *
 * To change the volume, only Set SETTING_VOLUME or SETTING_MUTED. The audio task applies it at once, without clicks, also
 * while a slider moves. The volume has an upper limit to protect the speaker, see LIMIT_DB in AudioEngine.cpp.
 *
 * To play a new kind of sound, write an AudioSource (see AudioEngine.h) and pass it to Audio_Play. TestSound.cpp is a
 * short example, and AudioFile.cpp shows one that has to wait for its data.
 *
 * These functions are quick and safe from any task, but not from an interrupt. They do nothing if audio did not start.
 */
#pragma once
#include "AudioEngine.h"

// Starts the speaker. If it fails, the user is told, and everything else keeps working.
bool Audio_Start();

// Plays this source, which must never go away, such as a global variable.
void Audio_Play(AudioSource& source);

// Plays the built-in test sound, which needs no SD card.
void Audio_PlayTestSound();

// Plays a file from the SD card, such as "/A.mp3". One that cannot be played is logged and gives no sound.
void Audio_PlayFile(const char* path);

// Fades out and stops.
void Audio_Stop();
