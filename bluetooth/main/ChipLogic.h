/**
 * Decides what the Bluetooth chip does: carries out what Mika asks, connects to the last headphones again when they come
 * back, and tells Mika how it goes. Uses only standard C++, so tests/ can run it on a PC, together with Mika's side.
 */
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "BluetoothLink.h"
#include "HeadphoneRadio.h"

struct PairedDevice {
    BluetoothAddress address;
    std::string name;
    bool operator==(const PairedDevice&) const = default;
};

class ChipLogic {
    public:
        using Clock = std::chrono::steady_clock;
        using Time = Clock::time_point;

        static constexpr size_t MOST_PAIRED = 8;  // Another one makes it forget the one that was used longest ago

        // `paired` starts with the headphones that were used last. `save` stores that list, whenever it changes. `boot` is
        // any number, as LinkStatus::boot
        ChipLogic(HeadphoneRadio& radio, std::vector<PairedDevice> paired, uint8_t boot,
                  std::function<void(const std::vector<PairedDevice>&)> save, Time now);

        void Received(const LinkMessage& message, Time now);
        void Happened(const HeadphoneEvent& event, Time now);

        // Call it often, also when nothing happened. Returns what to send to Mika now
        std::vector<LinkMessage> Update(Time now);

        // How well the sound arrives, for the status. Only those numbers are used
        void SetHealth(const LinkStatus& health);

    private:
        struct Device {
            LinkDevice link;
            bool told = false;  // Mika was sent it as it is now
        };

        void Carry_Out(const LinkCommand& command, Time now);
        void Connect(const BluetoothAddress& address, bool asked, Time now);
        void Connected(const BluetoothAddress& address);
        void Disconnected(bool no_answer, Time now);
        void Forget(BluetoothAddress address);
        void Leave(Time now);
        void Set_Scan(bool on, Time now);
        void Follow_Scan(Time now);
        void Follow_Sound(Time now);
        void Come_Back(Time now);
        Device* Find(const BluetoothAddress& address);
        Device& Known(const BluetoothAddress& address);
        bool Is_Paired(const BluetoothAddress& address) const;
        void Remember(const BluetoothAddress& address);

        HeadphoneRadio& radio;
        const std::function<void(const std::vector<PairedDevice>&)> save;
        std::vector<PairedDevice> paired;  // The one that was used last comes first
        std::vector<Device> devices;       // Those and the ones that were found
        size_t next_device = 0;            // To repeat to Mika

        LinkStatus status = {};            // Its state is the one that Mika is told
        LinkStatus told = {};
        std::vector<LinkButton> buttons;   // To tell
        Time tell_at;

        LinkState state = LINK_IDLE;  // What really goes on. Mika is not told of tries to come back
        bool asked = false;        // The user asked for this connection. Otherwise it is a try to come back
        bool pair_failed = false;
        bool pairs_again = false;  // The old pairing did not work, so it was forgotten and this is a new one
        bool leaving = false;      // Disconnect was called, and it is not done
        Time give_up_at = {};      // While connecting or leaving
        std::optional<BluetoothAddress> next;  // To connect to once the present one is gone

        bool comes_back = true;    // Until the user disconnects
        Time come_back_at;
        int tries = 0;

        bool scan_runs = false;    // status.scanning is what Mika asked for. It waits for a try to come back to end
        Time scan_until = {};

        bool playing = false;      // Mika plays something
        Time heard_at;             // When Mika last said so
        Time quiet_since;          // When it stopped playing
        bool sound_asked = false;  // SetSound(true) was called last
        Time sound_asked_at = {};

        uint8_t volume = LINK_UNKNOWN;  // That Mika wants. status.volume is only known if the headphones have one
        Time volume_sent_at = {};
};
