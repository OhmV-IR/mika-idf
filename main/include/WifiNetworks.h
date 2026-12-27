// The networks that the Wi-Fi service saved or found. For the Wi-Fi service only, everything else uses WifiService.h.
// Uses only standard C++, so tests/ can run it on a PC.
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "WifiService.h"

struct WifiNetwork {
    std::string name;
    std::string password;  // Empty for an open network
    bool operator==(const WifiNetwork&) const = default;
};

struct WifiFound {
    std::string name;
    int signal;  // dBm, so -50 is stronger than -80
    WifiSecurity security;
};

// ---- Saved, the last one used first. Safe from any task ----

static constexpr size_t MOST_SAVED_NETWORKS = 8;

std::vector<WifiNetwork> SavedNetworks_Get();
std::optional<WifiNetwork> SavedNetworks_Find(const std::string& name);

// Replaces the password if the network was already saved. If there are too many, the one unused for longest is forgotten.
// Does nothing if the network was forgotten and SavedNetworks_TakeForgotten has not returned it yet, or the same for all.
void SavedNetworks_Add(const WifiNetwork& network);
void SavedNetworks_Used(const std::string& name);  // Does nothing if it is not saved

// The network may be in use, or about to be saved, also if it is not saved now. So until the Wi-Fi task knows and stops
// using it, it cannot be saved again.
void SavedNetworks_Forget(const std::string& name);
std::vector<std::string> SavedNetworks_TakeForgotten();

// The same for every network, also those that are not known here. The second one is true if they were forgotten since then.
void SavedNetworks_ForgetAll();
bool SavedNetworks_TakeForgotAll();

// ---- Found by a scan ----

// One entry for each name, the strongest first. A router with several antennas, or several routers, send the same name.
std::vector<WifiFound> Wifi_MergeFound(const std::vector<WifiFound>& found);

// The names of the saved networks that were found, the strongest first. `found` comes from Wifi_MergeFound.
std::vector<std::string> Wifi_KnownNetworks(const std::vector<WifiFound>& found, const std::vector<WifiNetwork>& saved);

// What Wifi_Networks returns. `connected` is empty if there is no connection.
std::vector<WifiListItem> Wifi_MakeList(const std::vector<WifiFound>& found, const std::vector<WifiNetwork>& saved,
                                        const std::string& connected);
