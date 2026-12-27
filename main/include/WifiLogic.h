// Decides what the Wi-Fi service does next: which network to join, when to try again, and what went wrong.
// Everything else uses WifiService.h. Uses only standard C++, so tests/ can run it on a PC.
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "Events.h"
#include "WifiNetworks.h"

class WifiLogic {
    public:
        using Time = std::chrono::steady_clock::time_point;
        using Duration = std::chrono::steady_clock::duration;

        // What the user asks for
        void Join(const WifiNetwork& network, Time now);
        void Cancel(Time now);
        void Scan() { scan_wanted = true; }
        // Makes this network whenever no saved one can be joined. Without a name: not any more.
        // For the setup from a phone it is made at once, whatever is joined, and is still there while a network is joined
        // that the phone chose. It ends for good once that worked, or here, which also stops joining
        void Hotspot(const WifiNetwork& network, bool for_setup, Time now);

        // What the driver reports. See WifiDriver.h
        void Scanned(const std::vector<WifiFound>* new_found, Time now);  // Null if the scan failed
        void Linked(Time now);
        void Addressed(Time now);
        void Unlinked(uint8_t reason, Time now);
        void Checked(uint32_t number, bool online, Time now);

        // Drops the network and its password, whatever it is being used for
        void Forget(const std::string& name, Time now);
        void ForgetAll(Time now);

        // Call it first of all, after each of the functions above, and when NextUpdate has come.
        void Update(Time now);
        Time NextUpdate() const;

        const WifiStatus& Status() const { return status; }
        bool Scanning() const { return scanning || scan_wanted; }
        const std::vector<WifiFound>& Found() const { return found; }
        std::string Connected() const;  // The name of the network, or empty

    private:
        enum class Phase {
            RESTING,     // Until the next search
            SEARCHING,   // Scanning for saved networks
            LEAVING,     // The old network, before joining the target or resting
            LINKING,     // Joining the target
            ADDRESSING,  // Joined, waiting for an address
            TELLING,     // It has one. The phone on the hotspot hears that before the hotspot ends
            CHECKING,    // Is there internet?
            ONLINE,
            OFFLINE,     // Joined, but without internet
            HOTSPOT,     // The device's own network is on
        };

        bool Joining() const { return status.asked && status.state == WIFI_CONNECTING; }
        void Set_Status(WifiState state, bool asked, const std::string& name);
        void Go(Time now);
        void Connect(Time now);
        void Stop(Duration rest, Time now);
        void Rest(Duration rest, Time now);
        Duration Search_Delay();
        void Next_Candidate(Time now);
        void Attempt_Failed(WifiFailure failure, Time now);
        void Fail(WifiFailure failure, Time now);
        void Check(Time now);
        void Conclude(bool online, Time now);
        void Start_Scan(Time now);
        void Stop_Scan(Time now);
        void Scan_Ended(const std::vector<WifiFound>* new_found, Time now);
        void Start_Hotspot(Time now);
        void End_Hotspot(Time now);

        Phase phase = Phase::RESTING;
        Time deadline = {};  // When the phase ends if nothing happens
        WifiStatus status = {};

        WifiNetwork target;                    // The network that is being joined or used. No name if there is none
        bool was_joined = false;               // So cancelling a new check of its internet does not leave it
        std::vector<std::string> candidates;   // Saved networks to try after the target
        size_t attempts = 0;
        size_t wrong_passwords = 0;
        bool link_busy = false;                // Until the driver reports UNLINKED
        Duration rest_after_leaving = {};
        size_t searches = 0;                   // In vain, one after another
        size_t checks_offline = 0;
        uint32_t check = 0;
        Time joined_at = {};

        WifiNetwork hotspot;                   // To make when nothing can be joined. No name if that is not wanted
        bool setup = false;                    // It is for the setup from a phone
        bool hotspot_on = false;
        Time hotspot_retry = Time::max();      // When to try again to turn it off
        bool hotspot_next = false;             // The search for something to join was in vain

        bool scan_wanted = false;
        bool scanning = false;
        bool scan_stopping = false;            // The driver still reports it, which must not count for the next one
        Time scan_deadline = {};               // For both
        std::vector<WifiFound> found;
};
