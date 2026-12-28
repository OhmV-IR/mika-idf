// Decides how Mika uses the Bluetooth chip: when it is on, what to tell it, and what its answers mean. Everything else uses
// BluetoothService.h. Uses only standard C++, so tests/ can run it on a PC, together with the logic of the chip itself.
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "BluetoothLink.h"
#include "BluetoothService.h"

class BluetoothLogic {
    public:
        using Time = std::chrono::steady_clock::time_point;
        using Duration = std::chrono::steady_clock::duration;

        // What Mika wants now
        struct Wish {
            bool on;
            bool playing;  // On the headphones
            int volume;    // Of the headphones, in percent
        };

        // The user asks for something. Does nothing if the chip is not ready
        void Ask(LinkCommandType type, const BluetoothAddress& address = {}, uint8_t value = 0);

        // Turns the chip on for it if needed. Done when Forgetting is false. It may have failed
        void ForgetAll() { forget_all = true; }
        bool Forgetting() const { return forget_all; }

        void Received(const LinkMessage& message, Time now);
        void OtherVersion();  // A message in another version of the protocol came

        // Call it often. Returns what to send now
        std::vector<LinkMessage> Update(const Wish& wish, Time now);

        // The chip must be on. When this changes, everything that was received before counts for nothing
        bool Power() const { return phase == Phase::STARTING || phase == Phase::RUNNING || phase == Phase::LEAVING; }

        // Nothing happens until the wish or something else changes
        bool Resting() const { return phase == Phase::MISSING || phase == Phase::OFF || phase == Phase::OTHER_FIRMWARE; }

        BluetoothStatus Status() const;
        std::vector<BluetoothHeadphones> List() const;
        const LinkStatus& Chip() const { return chip; }  // As it was told last

        // The headphones turn the sound down themselves
        bool OwnVolume() const { return chip.volume != LINK_UNKNOWN; }

        // What happened on the headphones since the last call: buttons, and the new volume in percent if it was turned
        std::vector<LinkButtonType> TakeButtons();
        std::optional<int> TakeVolume();

    private:
        enum class Phase {
            LOOKING,    // For a chip, at the start
            MISSING,    // There is none
            OFF,
            PAUSING,    // Off for a moment, so that it starts afresh
            STARTING,
            RUNNING,
            LEAVING,    // It disconnects the headphones before it is turned off
            BROKEN,     // Does not answer
            OTHER_FIRMWARE,
        };

        void Go(Phase new_phase, Time new_deadline = Time::max());
        void No_Answer(Time now);
        void Forget_Everything();
        void Start_Again();
        void Carried_Out(const LinkCommand& command);
        void Queue(LinkCommandType type, const BluetoothAddress& address = {}, uint8_t value = 0);
        void Received_Status(const LinkStatus& status, Time now);
        void Received_Device(const LinkDevice& device);
        void Send_Commands(const Wish& wish, Time now, std::vector<LinkMessage>& messages);

        Phase phase = Phase::LOOKING;
        Time deadline = {};     // When the phase ends, if nothing else ends it
        bool present = false;   // The chip has answered since Mika started
            bool was_on = false;    // The last wish
        int no_answers = 0;     // One after another
        bool other_version = false;

        LinkStatus chip = {};   // What it said last
        bool has_status = false;
        Time heard_at = {};
        std::vector<LinkDevice> devices;
        uint32_t list = 0;
        BluetoothFailure failure = BLUETOOTH_NO_FAILURE;

        struct Waiting {
            LinkCommand command;
            Time send_at = {};
        };
        std::deque<Waiting> commands;  // The first is sent until the chip confirms it
        std::optional<BluetoothAddress> connects_next;  // Once it has left the headphones that it is connected to
        uint8_t last_number = 0;
        bool told_playing = false;
        Time alive_at = {};
        std::optional<int> told_volume;  // Percent. The chip has it, or it is among the commands

        bool forget_all = false;
        bool forget_queued = false;
        std::vector<LinkButtonType> buttons;
        std::optional<int> turned_volume;
};

// For BluetoothCommands.cpp: what the chip said last, with how well the sound arrives
LinkStatus Bluetooth_Chip();
