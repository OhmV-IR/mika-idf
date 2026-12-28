/**
 * Wi-Fi: scans, joins networks, remembers up to 8 of them, and reconnects by itself in the background.
 *
 * Joining a network from a screen:
 *
 *   Wifi_Join(name, password);  // Or Wifi_JoinSaved(name)
 *   ...
 *   case EVENT_WIFI:            // event.wifi.state goes from WIFI_CONNECTING to WIFI_CONNECTED or WIFI_FAILED
 *
 * EVENT_WIFI also tells what the device does by itself, and then `asked` is false. After a failure it goes back to the
 * saved networks 10 seconds later, so a screen that shows the failure ignores events in which `asked` is false.
 * WIFI_FAILED with WIFI_NO_INTERNET usually means that the network was joined and saved. The device then stays on it and
 * keeps checking, so WIFI_CONNECTED may still follow.
 *
 * Listing networks: call Wifi_Scan when the screen opens and now and then after that. After each EVENT_WIFI_LIST, get
 * the list with Wifi_Networks. A scan takes about 3 seconds, and waits while a network is being joined.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 * Passwords are never logged, and cannot be read back.
 *
 * Limits: 2.4 GHz only. No networks that need a user name or a login page: a login page counts as no internet. A network
 * that hides its name is not in the list by name. Wifi_Join can join it, but the device does not reconnect to it by itself.
 */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "Events.h"

bool Wifi_Start();

// Leaves the current network and joins this one. The password is empty for an open network. The network is saved once
// the password turned out to be right. Joining the network that is already connected only checks the internet again.
void Wifi_Join(const std::string& name, const std::string& password);

// Joins with the saved password. False if the network is not saved.
bool Wifi_JoinSaved(const std::string& name);

// Joins the network of the last Wifi_Join or Wifi_JoinSaved again, with the same password. False if there is none, or if
// it was forgotten since then.
bool Wifi_Retry();

// Stops joining, and goes back to the saved networks. Does nothing if the network is already connected, or failed.
void Wifi_Cancel();

// Forgets the network and its password, and stops joining it or leaves it. It is not saved again until the next
// Wifi_Join with its password.
void Wifi_Forget(const std::string& name);

// For the factory reset: forgets all networks, also the one that is being joined and the one for Wifi_Retry, and leaves
// the network in use. Wifi_Cancel is not enough: a join that just ends can still save its network then.
void Wifi_ForgetAll();

// Until Wifi_CloseHotspot, the device makes a network of its own whenever it cannot join a saved one. It looks for those
// first, at once. EVENT_WIFI tells with `hotspot` when the network is there. Nothing else is searched or joined meanwhile,
// apart from what the user joins, which ends it until that fails. Afterwards the device looks for the saved networks again.
// The password needs 8 to 63 characters. For the upload service only, so that whatever ends uploads also ends this.
void Wifi_OfferHotspot(const std::string& name, const std::string& password);

// For the setup service only: makes a network of the device's own at once, and leaves any other. Only one phone can join
// it. It stays while a network is joined and after that failed, so that the phone can try again. EVENT_WIFI tells with
// `joined` that it worked, and then it ends by itself within seconds.
void Wifi_OpenSetup(const std::string& name, const std::string& password);

// Ends the one with this name, unless something else has made another since. After Wifi_OpenSetup, this also stops joining.
void Wifi_CloseHotspot(const std::string& name);

// The results arrive as EVENT_WIFI_LIST with `scanning` false. If the scan fails, the previous results stay.
void Wifi_Scan();

enum WifiSecurity : uint8_t {
    WIFI_OPEN,
    WIFI_PASSWORD,
    WIFI_UNSUPPORTED,  // Needs a user name, or uses WEP. It cannot be joined
};

struct WifiListItem {
    std::string name;
    uint8_t level;  // Signal strength from 0 to 3
    WifiSecurity security;
    bool saved;
    bool connected;  // Also if the network has no internet
    bool in_range;   // False for a saved network that the last scan did not find
    bool operator==(const WifiListItem&) const = default;
};

// The networks that the last scan found and all saved ones, each name once. The connected one is first, then the
// strongest, and those out of range are last.
std::vector<WifiListItem> Wifi_Networks();
