/**
 * Bluetooth itself: finds, pairs and connects headphones, and sends them the sound of MikaSound.h. Uses the Bluedroid
 * library of ESP-IDF, which only the original ESP32 can use to send music.
 */
#pragma once
#include <cstdint>
#include <vector>

#include "HeadphoneRadio.h"

// Call it once, before everything else. Storage (NVS) must be ready. False if Bluetooth does not start
bool Radio_Start();

// Forgets the pairings with all others. The power can be cut in the middle of forgetting one
void Radio_KeepOnly(const std::vector<BluetoothAddress>& paired);

HeadphoneRadio& Radio_Get();

// Waits up to this long for something to happen. False if nothing did
bool Radio_Wait(HeadphoneEvent* event, uint32_t wait_ms);
