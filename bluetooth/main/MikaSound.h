/**
 * The sound that Mika sends over three wires (I2S), ready for the headphones. Mika makes the clock, so this side only
 * listens.
 */
#pragma once
#include <cstddef>

#include "BluetoothLink.h"
#include "Retimer.h"

// Starts listening. False if that fails
bool MikaSound_Start();

// Gets the next sound for the headphones, or silence. Never waits
void MikaSound_Read(Frame* out, size_t count);

// The headphones take no sound for now
void MikaSound_Pause();

// How well it goes. Fills in only those numbers
void MikaSound_Health(LinkStatus* status);
