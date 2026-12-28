// The wires to the Bluetooth chip. For the Bluetooth service only. The tests have their own version.
#pragma once
#include <cstddef>
#include <cstdint>

// Lets the chip run and listens to it, or turns it off. False if that fails, and then it is off
bool BluetoothDriver_Turn(bool on);

// Only takes the chip's power signal away, for a shutdown while the service may still be using it
void BluetoothDriver_CutPower();

// Waits up to this long for the first byte. Returns how many it got
size_t BluetoothDriver_Read(uint8_t* bytes, size_t most, uint32_t wait_ms);
void BluetoothDriver_Write(const uint8_t* bytes, size_t count);
