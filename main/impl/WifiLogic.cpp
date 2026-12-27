#include "WifiLogic.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <optional>

#include "WifiDriver.h"

using std::chrono::seconds;

// How long each step may take before it counts as failed
static constexpr seconds SCAN_LIMIT(15);
static constexpr seconds SCAN_STOP_LIMIT(1);
static constexpr seconds LEAVE_LIMIT(3);
static constexpr seconds LINK_LIMIT(20);
static constexpr seconds ADDRESS_LIMIT(15);
static constexpr seconds CHECK_LIMIT(60);

static constexpr seconds TELL_TIME(3);  // The page asks every second

static constexpr seconds HOTSPOT_OFF_RETRY(5);

// Between searches for a saved network, and between checks for internet
static constexpr seconds DELAYS[] = {seconds(1),  seconds(5),  seconds(10),  seconds(20),
                                     seconds(40), seconds(80), seconds(160), seconds(300)};
static constexpr size_t LAST_DELAY = sizeof(DELAYS) / sizeof(DELAYS[0]) - 1;

// After losing a connection that lasted this long, the delays start from the beginning. Shorter ones may be a router
// that keeps throwing the device out
static constexpr seconds STABLE(60);

// A failed attempt can be bad luck, so the user's network gets a few before the device says that it failed
static constexpr size_t MOST_ATTEMPTS = 3;
static constexpr size_t MOST_WRONG_PASSWORDS = 2;
static constexpr seconds REST_AFTER_FAILURE(10);  // So that the user can try again before the device does something else

// From esp_wifi_types_generic.h, and explained in the "Wi-Fi Reason Code" section of ESP-IDF's Wi-Fi guide
static WifiFailure Failure(uint8_t reason) {
    switch (reason) {
        case 14:   // MIC_FAILURE
        case 15:   // 4WAY_HANDSHAKE_TIMEOUT
        case 202:  // AUTH_FAIL, such as with WPA3
        case 204:  // HANDSHAKE_TIMEOUT
        case 210:  // NO_AP_FOUND_W_COMPATIBLE_SECURITY, such as no password for a network that needs one
        case 211:  // NO_AP_FOUND_IN_AUTHMODE_THRESHOLD, such as a password for a network without one
            return WIFI_WRONG_PASSWORD;
        default:
            return WIFI_NOT_FOUND;
    }
}

static bool Password_Possible(const std::string& password) {
    if (password.size() == 64) {  // The key itself, in hexadecimal
        return std::all_of(password.begin(), password.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
    }
    return password.empty() || (password.size() >= 8 && password.size() <= 63);
}

void WifiLogic::Set_Status(WifiState state, bool asked, const std::string& name) {
    status = {};
    status.state = state;
    status.asked = asked;
    status.hotspot = hotspot_on;
    memcpy(status.name, name.data(), std::min(name.size(), sizeof(status.name) - 1));
}

std::string WifiLogic::Connected() const {
    const bool connected = phase == Phase::CHECKING || phase == Phase::ONLINE || phase == Phase::OFFLINE;
    return connected ? target.name : "";
}

void WifiLogic::Join(const WifiNetwork& network, Time now) {
    const bool same =
        !Connected().empty() && target.name == network.name && target.password == network.password;
    hotspot_next = false;
    if (phase == Phase::HOTSPOT) {
        if (!setup) {
            End_Hotspot(now);
        }
        phase = Phase::RESTING;
    }
    Set_Status(WIFI_CONNECTING, true, network.name);
    candidates.clear();
    attempts = 0;
    wrong_passwords = 0;
    if (same) {
        Check(now);
        return;
    }
    target = network;
    was_joined = false;
    if (network.name.empty() || network.name.size() > 32) {
        Fail(WIFI_NOT_FOUND, now);
    } else if (!Password_Possible(network.password)) {
        Fail(WIFI_WRONG_PASSWORD, now);
    } else {
        Go(now);
    }
}

void WifiLogic::Cancel(Time now) {
    if (!Joining()) {
        return;
    }
    if (was_joined) {  // Only its internet is being checked again
        status.asked = false;
        return;
    }
    Set_Status(WIFI_DISCONNECTED, false, "");
    searches = 0;
    Stop(seconds(0), now);
}

// Joins the target, after leaving the network that is in use
void WifiLogic::Go(Time now) {
    Stop_Scan(now);  // It would be in the way
    if (link_busy) {
        WifiDriver_Disconnect();
        phase = Phase::LEAVING;
        deadline = now + LEAVE_LIMIT;
    } else {
        Connect(now);
    }
}

void WifiLogic::Connect(Time now) {
    phase = Phase::LINKING;
    attempts++;
    link_busy = WifiDriver_Connect(target);
    deadline = link_busy ? now + LINK_LIMIT : now;  // Now means that Update takes it as a failure
}

// Leaves the network, if any, and then rests
void WifiLogic::Stop(Duration rest, Time now) {
    target = {};
    was_joined = false;
    if (link_busy) {
        WifiDriver_Disconnect();
        phase = Phase::LEAVING;
        deadline = now + LEAVE_LIMIT;
        rest_after_leaving = rest;
    } else {
        Rest(rest, now);
    }
}

void WifiLogic::Rest(Duration rest, Time now) {
    phase = Phase::RESTING;
    deadline = now + rest;
}

WifiLogic::Duration WifiLogic::Search_Delay() {
    const Duration delay = DELAYS[std::min(searches, LAST_DELAY)];
    searches++;
    return delay;
}

void WifiLogic::Next_Candidate(Time now) {
    while (!candidates.empty()) {
        const std::optional<WifiNetwork> network = SavedNetworks_Find(candidates.front());
        candidates.erase(candidates.begin());
        if (network) {  // Not forgotten in the meantime
            target = *network;
            was_joined = true;
            Set_Status(WIFI_CONNECTING, false, target.name);
            Go(now);
            return;
        }
    }
    if (status.state != WIFI_FAILED) {  // What the user asked for failed. That stays known until something else happens
        Set_Status(WIFI_DISCONNECTED, false, "");
    }
    hotspot_next = !hotspot.name.empty();
    Stop(hotspot_next ? Duration(0) : Search_Delay(), now);
}

void WifiLogic::Hotspot(const WifiNetwork& network, bool for_setup, Time now) {
    if (network == hotspot && for_setup == setup) {
        return;
    }
    const bool ends_setup = setup;
    hotspot = network;
    setup = for_setup;
    hotspot_next = false;
    if (setup || (ends_setup && phase != Phase::HOTSPOT)) {  // Now, whatever it is doing
        if (hotspot_on) {
            End_Hotspot(now);
        }
        Set_Status(WIFI_DISCONNECTED, false, "");
        candidates.clear();
        searches = 0;
        Stop(seconds(0), now);
    } else if (phase == Phase::HOTSPOT) {
        End_Hotspot(now);
        Set_Status(WIFI_DISCONNECTED, false, "");
        hotspot_next = !hotspot.name.empty();  // The same with another password
        searches = 0;
        Rest(seconds(0), now);
    } else if (phase == Phase::RESTING && !hotspot.name.empty()) {
        deadline = now;  // The next search can be minutes away
    }
}

void WifiLogic::Start_Hotspot(Time now) {
    hotspot_next = false;
    Stop_Scan(now);  // It would be in the way
    if (!WifiDriver_StartHotspot(hotspot, setup ? 1 : 2)) {  // One phone, or a phone and a computer
        End_Hotspot(now);
        Rest(Search_Delay(), now);  // And then all of it again
        return;
    }
    hotspot_retry = Time::max();
    hotspot_on = true;
    phase = Phase::HOTSPOT;
    deadline = Time::max();
    Set_Status(WIFI_DISCONNECTED, false, "");
}

// If this fails, networks can still be joined, so that does not wait for it
void WifiLogic::End_Hotspot(Time now) {
    hotspot_on = false;
    status.hotspot = false;
    hotspot_retry = WifiDriver_StopHotspot() ? Time::max() : now + HOTSPOT_OFF_RETRY;
}

void WifiLogic::Attempt_Failed(WifiFailure failure, Time now) {
    if (!Joining()) {
        Next_Candidate(now);
        return;
    }
    if (failure == WIFI_WRONG_PASSWORD) {
        wrong_passwords++;
    }
    if (attempts < MOST_ATTEMPTS && wrong_passwords < MOST_WRONG_PASSWORDS) {
        Go(now);
        return;
    }
    if (failure == WIFI_NO_INTERNET) {  // The password was right, but the router gave no address
        SavedNetworks_Add(target);
    }
    Fail(failure, now);
}

// What the user asked for failed
void WifiLogic::Fail(WifiFailure failure, Time now) {
    status.state = WIFI_FAILED;
    status.failure = failure;
    searches = 0;
    Stop(setup ? seconds(0) : REST_AFTER_FAILURE, now);
}

void WifiLogic::Check(Time now) {
    status.joined = false;
    phase = Phase::CHECKING;
    deadline = now + CHECK_LIMIT;
    WifiDriver_CheckInternet(++check);
}

void WifiLogic::Conclude(bool online, Time now) {
    if (Joining()) {
        SavedNetworks_Add(target);
    } else {
        SavedNetworks_Used(target.name);
    }
    was_joined = true;
    candidates.clear();
    searches = std::min<size_t>(searches, 2);
    if (online) {
        status.state = WIFI_CONNECTED;
        status.failure = {};
        checks_offline = 0;
        phase = Phase::ONLINE;
        deadline = Time::max();
    } else {
        status.state = WIFI_FAILED;
        status.failure = WIFI_NO_INTERNET;
        checks_offline = std::min(checks_offline + 1, LAST_DELAY);
        phase = Phase::OFFLINE;
        deadline = now + DELAYS[checks_offline];
    }
}

void WifiLogic::Stop_Scan(Time now) {
    if (!scanning) {
        return;
    }
    WifiDriver_StopScan();
    scanning = false;
    scan_stopping = true;
    scan_deadline = now + SCAN_STOP_LIMIT;
}

void WifiLogic::Scanned(const std::vector<WifiFound>* new_found, Time now) {
    if (scanning) {
        Scan_Ended(new_found, now);
    }
    scan_stopping = false;
}

void WifiLogic::Scan_Ended(const std::vector<WifiFound>* new_found, Time now) {
    scanning = false;
    if (new_found != nullptr) {
        found = Wifi_MergeFound(*new_found);
    }
    if (phase == Phase::SEARCHING) {
        candidates.clear();
        if (new_found != nullptr) {
            candidates = Wifi_KnownNetworks(found, SavedNetworks_Get());
        }
        Next_Candidate(now);
    }
}

void WifiLogic::Linked(Time now) {
    if (phase == Phase::LINKING) {
        phase = Phase::ADDRESSING;
        deadline = now + ADDRESS_LIMIT;
    }
}

void WifiLogic::Addressed(Time now) {
    if (phase != Phase::LINKING && phase != Phase::ADDRESSING) {
        return;
    }
    joined_at = now;
    checks_offline = 0;
    if (hotspot_on) {
        phase = Phase::TELLING;
        deadline = now + TELL_TIME;
        status.joined = true;
        hotspot = {};
        setup = false;
    } else {
        Check(now);
    }
    if (std::none_of(found.begin(), found.end(), [&](const WifiFound& each) { return each.name == target.name; })) {
        scan_wanted = true;  // To have its signal strength in the list
    }
}

void WifiLogic::Unlinked(uint8_t reason, Time now) {
    link_busy = false;
    switch (phase) {
        case Phase::RESTING:
        case Phase::SEARCHING:
        case Phase::HOTSPOT:
            break;
        case Phase::LEAVING:
            if (!target.name.empty()) {
                Connect(now);
            } else {
                Rest(rest_after_leaving, now);
            }
            break;
        case Phase::LINKING:
            Attempt_Failed(Failure(reason), now);
            break;
        case Phase::ADDRESSING:
        case Phase::TELLING:
            status.joined = false;
            Attempt_Failed(WIFI_NOT_FOUND, now);
            break;
        case Phase::CHECKING:
        case Phase::ONLINE:
        case Phase::OFFLINE:
            if (Joining()) {
                Attempt_Failed(WIFI_NOT_FOUND, now);
                break;
            }
            if (now - joined_at >= STABLE) {
                searches = 0;
            }
            Set_Status(WIFI_DISCONNECTED, false, "");
            Stop(Search_Delay(), now);
            break;
    }
}

void WifiLogic::Checked(uint32_t number, bool online, Time now) {
    if (phase == Phase::CHECKING && number == check) {
        Conclude(online, now);
    }
}

void WifiLogic::Forget(const std::string& name, Time now) {
    if (!name.empty() && target.name == name) {
        ForgetAll(now);  // Nothing else is remembered here
    }
}

void WifiLogic::ForgetAll(Time now) {
    if (phase == Phase::HOTSPOT) {  // Nothing is being joined
        return;
    }
    Set_Status(WIFI_DISCONNECTED, false, "");
    candidates.clear();
    Stop(seconds(0), now);
}

void WifiLogic::Start_Scan(Time now) {
    scan_wanted = false;
    if (!scanning) {
        scanning = WifiDriver_Scan();
        scan_deadline = now + SCAN_LIMIT;
    }
    if (!scanning && phase == Phase::SEARCHING) {
        candidates.clear();
        Next_Candidate(now);
    }
}

void WifiLogic::Update(Time now) {
    if (scanning && now >= scan_deadline) {
        Stop_Scan(now);
        Scan_Ended(nullptr, now);
    } else if (scan_stopping && now >= scan_deadline) {  // The driver had nothing to stop, so it did not report it
        scan_stopping = false;
    }
    // It is not wanted any more, but the network that it was for was lost, cancelled or forgotten right after joining it
    if (now >= hotspot_retry || (hotspot_on && hotspot.name.empty() && phase != Phase::TELLING)) {
        End_Hotspot(now);
    }
    if (now >= deadline) {
        deadline = Time::max();
        switch (phase) {
            case Phase::RESTING:
                if (setup && hotspot_on) {  // What the phone chose could not be joined, which the status still tells
                    phase = Phase::HOTSPOT;
                } else if (!hotspot.name.empty() && (setup || hotspot_next || SavedNetworks_Get().empty())) {
                    Start_Hotspot(now);
                } else if (!SavedNetworks_Get().empty()) {  // Otherwise wait until the user joins a network
                    phase = Phase::SEARCHING;
                    scan_wanted = true;
                }
                break;
            case Phase::LEAVING:
                Unlinked(0, now);  // The driver had nothing to leave, so it did not report it
                break;
            case Phase::LINKING:
                Attempt_Failed(WIFI_NOT_FOUND, now);
                break;
            case Phase::ADDRESSING:
                Attempt_Failed(WIFI_NO_INTERNET, now);
                break;
            case Phase::TELLING:
                End_Hotspot(now);
                Check(now);
                break;
            case Phase::CHECKING:
                Conclude(false, now);
                break;
            case Phase::OFFLINE:
                Check(now);
                break;
            case Phase::SEARCHING:
            case Phase::ONLINE:
            case Phase::HOTSPOT:
                break;
        }
    }
    const bool can_scan = phase == Phase::RESTING || phase == Phase::SEARCHING || phase == Phase::ONLINE ||
                          phase == Phase::OFFLINE || (phase == Phase::HOTSPOT && setup);
    if (scan_wanted && can_scan && !scan_stopping) {
        Start_Scan(now);
    }
}

WifiLogic::Time WifiLogic::NextUpdate() const {
    const Time next = std::min(deadline, hotspot_retry);
    return scanning || scan_stopping ? std::min(next, scan_deadline) : next;
}
