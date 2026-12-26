#include "WifiNetworks.h"

#include <algorithm>
#include <mutex>
#include <utility>

#include "Settings.h"

// Held while changing the setting, so that two tasks do not undo each other's change
static std::mutex s_mutex;
static std::vector<std::string> s_forgotten;  // The Wi-Fi task does not know yet
static bool s_forgot_all = false;             // The same

// The setting is a text without zero bytes, and a name may contain any other byte. So each network is the length of
// its name plus one, the name, the length of its password plus one, and the password

static void Append(std::string* text, const std::string& part) {
    text->push_back(static_cast<char>(part.size() + 1));
    text->append(part);
}

static bool Take(const std::string& text, size_t* position, std::string* part) {
    if (*position >= text.size()) {
        return false;
    }
    const size_t length = static_cast<unsigned char>(text[*position]) - 1;
    if (length > text.size() - *position - 1) {
        return false;
    }
    *part = text.substr(*position + 1, length);
    *position += 1 + length;
    return true;
}

std::vector<WifiNetwork> SavedNetworks_Get() {
    const std::string text = SETTING_WIFI_NETWORKS.Get();
    std::vector<WifiNetwork> networks;
    size_t position = 0;
    WifiNetwork network;
    while (Take(text, &position, &network.name) && Take(text, &position, &network.password)) {
        networks.push_back(network);
    }
    return networks;
}

static void Set(const std::vector<WifiNetwork>& networks) {
    std::string text;
    for (const WifiNetwork& network : networks) {
        Append(&text, network.name);
        Append(&text, network.password);
    }
    SETTING_WIFI_NETWORKS.Set(text);
}

static std::vector<WifiNetwork>::iterator Find(std::vector<WifiNetwork>& networks, const std::string& name) {
    return std::find_if(networks.begin(), networks.end(), [&](const WifiNetwork& each) { return each.name == name; });
}

std::optional<WifiNetwork> SavedNetworks_Find(const std::string& name) {
    std::vector<WifiNetwork> networks = SavedNetworks_Get();
    const auto place = Find(networks, name);
    return place == networks.end() ? std::nullopt : std::optional<WifiNetwork>(*place);
}

void SavedNetworks_Add(const WifiNetwork& network) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_forgot_all || std::find(s_forgotten.begin(), s_forgotten.end(), network.name) != s_forgotten.end()) {
        return;
    }
    std::vector<WifiNetwork> networks = SavedNetworks_Get();
    const auto place = Find(networks, network.name);
    if (place != networks.end()) {
        networks.erase(place);
    }
    networks.insert(networks.begin(), network);
    if (networks.size() > MOST_SAVED_NETWORKS) {
        networks.resize(MOST_SAVED_NETWORKS);
    }
    Set(networks);
}

void SavedNetworks_Used(const std::string& name) {
    std::lock_guard<std::mutex> lock(s_mutex);
    std::vector<WifiNetwork> networks = SavedNetworks_Get();
    const auto place = Find(networks, name);
    if (place != networks.end()) {
        std::rotate(networks.begin(), place, place + 1);
        Set(networks);
    }
}

void SavedNetworks_Forget(const std::string& name) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (std::find(s_forgotten.begin(), s_forgotten.end(), name) == s_forgotten.end()) {
        s_forgotten.push_back(name);
    }
    std::vector<WifiNetwork> networks = SavedNetworks_Get();
    const auto place = Find(networks, name);
    if (place != networks.end()) {
        networks.erase(place);
        Set(networks);
    }
}

std::vector<std::string> SavedNetworks_TakeForgotten() {
    std::lock_guard<std::mutex> lock(s_mutex);
    std::vector<std::string> forgotten;
    forgotten.swap(s_forgotten);
    return forgotten;
}

void SavedNetworks_ForgetAll() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_forgot_all = true;
    Set({});
}

bool SavedNetworks_TakeForgotAll() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return std::exchange(s_forgot_all, false);
}

// If somebody else uses the same name, prefer the network that needs a password: it is less likely to be a fake
static int Preference(WifiSecurity security) {
    switch (security) {
        case WIFI_PASSWORD:
            return 2;
        case WIFI_OPEN:
            return 1;
        default:
            return 0;
    }
}

std::vector<WifiFound> Wifi_MergeFound(const std::vector<WifiFound>& found) {
    std::vector<WifiFound> merged;
    for (const WifiFound& network : found) {
        if (network.name.empty()) {  // A router that hides its name
            continue;
        }
        const auto same = std::find_if(merged.begin(), merged.end(),
                                       [&](const WifiFound& other) { return other.name == network.name; });
        if (same == merged.end()) {
            merged.push_back(network);
            continue;
        }
        const int better = Preference(network.security) - Preference(same->security);
        if (better > 0 || (better == 0 && network.signal > same->signal)) {
            *same = network;
        }
    }
    std::stable_sort(merged.begin(), merged.end(),
                     [](const WifiFound& a, const WifiFound& b) { return a.signal > b.signal; });
    return merged;
}

std::vector<std::string> Wifi_KnownNetworks(const std::vector<WifiFound>& found, const std::vector<WifiNetwork>& saved) {
    std::vector<std::string> known;
    for (const WifiFound& network : found) {
        for (const WifiNetwork& each : saved) {
            // Never join an open network by itself because it has the name of one with a password
            const WifiSecurity expected = each.password.empty() ? WIFI_OPEN : WIFI_PASSWORD;
            if (each.name == network.name && network.security == expected) {
                known.push_back(each.name);
            }
        }
    }
    return known;
}

static uint8_t Level(int signal) {
    if (signal >= -55) {
        return 3;
    }
    if (signal >= -67) {
        return 2;
    }
    return signal >= -78 ? 1 : 0;
}

std::vector<WifiListItem> Wifi_MakeList(const std::vector<WifiFound>& found, const std::vector<WifiNetwork>& saved,
                                        const std::string& connected) {
    std::vector<WifiListItem> list;
    list.reserve(found.size() + saved.size());
    for (const WifiFound& network : found) {
        list.push_back({network.name, Level(network.signal), network.security, false, false, true});
    }
    for (const WifiNetwork& network : saved) {
        const auto same = std::find_if(list.begin(), list.end(),
                                       [&](const WifiListItem& item) { return item.name == network.name; });
        if (same != list.end()) {
            same->saved = true;
        } else {
            list.push_back({network.name, 0, network.password.empty() ? WIFI_OPEN : WIFI_PASSWORD, true, false, false});
        }
    }
    const auto current = std::find_if(list.begin(), list.end(),
                                      [&](const WifiListItem& item) { return item.name == connected; });
    if (current != list.end()) {
        current->connected = true;
        current->in_range = true;
        std::rotate(list.begin(), current, current + 1);
    }
    return list;
}
