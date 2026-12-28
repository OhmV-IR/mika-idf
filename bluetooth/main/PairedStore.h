/**
 * Keeps the list of paired headphones in flash. The keys of each pairing are kept there by the Bluetooth library itself.
 */
#pragma once
#include <vector>

#include "ChipLogic.h"

// Gets the flash ready, also for the library. False if that fails
bool PairedStore_Start();

std::vector<PairedDevice> PairedStore_Load();

// Holds up both cores for some milliseconds
void PairedStore_Save(const std::vector<PairedDevice>& devices);
