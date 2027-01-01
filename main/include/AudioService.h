/**
 * Plays sound. One thing plays at a time: starting another fades out the first, and the newest request wins.
 *
 * To change the volume, only Set SETTING_MUTED or the setting of Audio_VolumeSetting. The audio task applies it at once,
 * without clicks, also while a slider moves. The same goes for the tone (SETTING_BASS, SETTING_MID and SETTING_TREBLE) and the volume limit
 * (SETTING_VOLUME_LIMIT). The volume has an upper limit to protect the speaker, see LIMIT_DB in AudioEngine.cpp, which
 * neither the volume limit nor the tone can raise.
 *
 * To play a new kind of sound, write an AudioSource (see AudioEngine.h) and pass it to Audio_Play. TestSound.cpp is a
 * short example, and AudioFile.cpp shows one that has to wait for its data.
 *
 * These functions are quick and safe from any task, but not from an interrupt. They do nothing if audio did not start.
 */
#pragma once
#include "AudioEngine.h"

class IntSetting;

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

// For something that goes on playing, such as web radio, to tell whether it still has the speaker. "Asked for" means by
// Audio_Play, Audio_PlayFile, Audio_PlayTestSound or Audio_Stop.

// True if this source was asked for last, also if it has finished since or could not start.
bool Audio_IsCurrent(const AudioSource& source);

// Plays it again from the start. False, and nothing happens, if something else was asked for since.
bool Audio_PlayAgain(AudioSource& source);

// Fades out and stops, only if this source was asked for last.
void Audio_StopIf(const AudioSource& source);

// ---- Headphones ----

enum AudioHeadphones : uint8_t {
    AUDIO_NO_HEADPHONES,
    AUDIO_HEADPHONES,
    AUDIO_HEADPHONES_WITH_VOLUME,  // They turn the sound down themselves, to Audio_HeadphonesVolume
};

// Sends the sound to the Bluetooth chip, or back to the speaker. What plays goes on there, so pause it first if it must not
// be heard. Alarms and the timer always play from the speaker, see AudioSource::OnlyOnSpeaker. For BluetoothService.cpp.
void Audio_SetHeadphones(AudioHeadphones headphones);

#if CONFIG_MIKA_BLUETOOTH
bool Audio_HasHeadphones();

// Something plays on the headphones now
bool Audio_PlaysOnHeadphones();
#else
inline bool Audio_HasHeadphones() {
    return false;
}

inline bool Audio_PlaysOnHeadphones() {
    return false;
}
#endif

// The volume of where the sound goes: SETTING_VOLUME for the speaker, or SETTING_HEADPHONES_VOLUME
IntSetting& Audio_VolumeSetting();

// SETTING_HEADPHONES_VOLUME, but at most the volume limit
int Audio_HeadphonesVolume();
