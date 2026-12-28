/**
 * The speaker of the V1 board: a PCM5101A DAC on I2S, whose left output goes to an amplifier that is always on.
 * The same sound can go to the Bluetooth chip on the header instead: a second stream would need 23 KB more internal memory.
 * Only for the audio task. Everything else plays sound with main/include/AudioService.h, which also limits the volume.
 */
#pragma once
#include <cstddef>
#include <cstdint>

#define SPEAKER_BCK_PIN   48
#define SPEAKER_LRCK_PIN  38
#define SPEAKER_DATA_PIN  47

// The same three signals on the header, for the Bluetooth chip
#define HEADER_BCK_PIN    1
#define HEADER_LRCK_PIN   6
#define HEADER_DATA_PIN   7

// One of the buffers that the hardware plays from. Writing whole buffers is the most efficient.
constexpr size_t SPEAKER_BUFFER_FRAMES = 360;

// Starts sending silence, at 48000 Hz. False if that fails, and then the functions below fail too.
bool Speaker_Init();

// Plays what was written before, then changes the speed. The last thing written must fade to silence. On failure the
// old speed stays.
bool Speaker_SetSampleRate(uint32_t hz);

enum SpeakerPlace { SPEAKER_AMPLIFIER, SPEAKER_HEADER };

// Plays what was written before, then sends the sound to this place and silence to the other. The last thing written must
// fade to silence. It starts at the amplifier. The amplifier uses only the left samples, the header has both.
bool Speaker_SendTo(SpeakerPlace place);

// Adds samples to what is playing: left and right in turn, using the full range of int32_t. Waits until there is room.
// When nothing more is written, the speaker gets silence.
bool Speaker_Write(const int32_t* samples, size_t frames);
