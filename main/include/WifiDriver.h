// The part of the Wi-Fi service that uses the radio. For the Wi-Fi service only, everything else uses WifiService.h.
// The tests have their own version. What happens is reported as EVENT_WIFI_WORK, never by waiting in these functions.
#pragma once
#include <cstdint>
#include <vector>

#include "WifiNetworks.h"

bool WifiDriver_Start();

// Ends with SCANNED, also if it is stopped. After that, always call WifiDriver_TakeFound, which also frees memory.
bool WifiDriver_Scan();
void WifiDriver_StopScan();
std::vector<WifiFound> WifiDriver_TakeFound();

// Tries once. Leads to LINKED when the password was right and then ADDRESSED when it can be used, or to UNLINKED.
bool WifiDriver_Connect(const WifiNetwork& network);
void WifiDriver_Disconnect();  // Leads to UNLINKED

// Leads to CHECKED with this number, unless a newer check replaces it. Can take a minute.
void WifiDriver_CheckInternet(uint32_t check);
