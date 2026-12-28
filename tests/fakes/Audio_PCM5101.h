// Stands in for the speaker driver
#pragma once
#include <cstddef>
#include <cstdint>

constexpr size_t SPEAKER_BUFFER_FRAMES = 360;

enum SpeakerPlace { SPEAKER_AMPLIFIER, SPEAKER_HEADER };

bool Speaker_Init();
bool Speaker_SendTo(SpeakerPlace place);
bool Speaker_SetSampleRate(uint32_t hz);
bool Speaker_Write(const int32_t* samples, size_t frames);
