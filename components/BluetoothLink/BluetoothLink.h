/**
 * What Mika and the added Bluetooth chip say to each other, over two wires at LINK_BAUD. Both firmwares use this file, so
 * that they always agree. bluetooth/README.md describes each byte.
 *
 *     Link_Write(LinkMessage(command), bytes);  // Adds the bytes to send to the end of this vector
 *     LinkReader reader;
 *     std::optional<LinkMessage> message = reader.Add(byte);  // For each byte that arrives
 *
 * Each message ends with a zero byte, and has none inside. So after a damaged one, or a restart of either side, the next is
 * read correctly again. Each has the version of this protocol and a checksum, and one that is wrong is thrown away. Nothing
 * depends on a single message arriving:
 *   - The chip repeats its status every second, and its list of headphones bit by bit
 *   - Mika repeats a command until the status has its number
 *   - Mika says every second whether it plays
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// Raise it when a message changes. Two sides with different versions do not understand each other, and Mika says so
constexpr uint8_t LINK_VERSION = 1;
constexpr int LINK_BAUD = 115200;
constexpr size_t LINK_LONGEST_NAME = 32;  // Bytes. A longer name is cut between two letters

using BluetoothAddress = std::array<uint8_t, 6>;

// ---- From Mika to the chip ----

enum LinkCommandType : uint8_t {
    LINK_ALIVE = 1,   // value: 1 while Mika plays something for the headphones. Every second, and when that changes
    LINK_SCAN,        // value: 1 to look for headphones, 0 to stop. Stops by itself too
    LINK_CONNECT,     // To the headphones with this address. Pairs with them first if they are not paired
    LINK_DISCONNECT,  // And do not connect again by itself
    LINK_FORGET,      // The headphones with this address are not paired any more
    LINK_VOLUME,      // value: 0 to 127, for headphones that have a volume of their own
    LINK_FORGET_ALL,  // For the factory reset
};

struct LinkCommand {
    LinkCommandType type;
    uint8_t number;  // Counts commands, from 1 to 255 and around. 0 for LINK_ALIVE, which is not repeated
    uint8_t value;
    BluetoothAddress address;
    bool operator==(const LinkCommand&) const = default;
};

// ---- From the chip to Mika ----

enum LinkState : uint8_t { LINK_IDLE, LINK_CONNECTING, LINK_CONNECTED };

enum LinkFailure : uint8_t {
    LINK_NO_FAILURE,
    LINK_NOT_FOUND,   // The headphones did not answer: off, too far away, or connected to something else
    LINK_NOT_PAIRED,  // They refused to pair
    LINK_NO_MUSIC,    // They answered, but playing music on them could not be set up
};

constexpr uint8_t LINK_UNKNOWN = 255;  // For the volume and the battery

struct LinkStatus {
    uint8_t firmware;      // Counts versions of the chip's firmware
    uint8_t boot;          // A random number, chosen when the chip starts. Another one means that it has restarted
    uint8_t command;       // The number of the last command that was carried out, 0 if none yet
    LinkState state;
    LinkFailure failure;   // Why the last LINK_CONNECT failed. Until the next one
    bool scanning;
    bool sound;            // Sound is on its way to the headphones
    BluetoothAddress address;  // Of the headphones that it is connecting or connected to
    uint8_t volume;        // 0 to 127. LINK_UNKNOWN if the headphones have none of their own, or none are connected
    uint8_t volume_turns;  // Counts how often the volume was changed on the headphones themselves
    uint8_t battery;       // Percent, or LINK_UNKNOWN
    // How well the sound arrives. Counted since the chip started
    uint16_t ran_empty;    // Times that there was no sound to send
    uint16_t overflowed;   // Times that sound was thrown away
    uint16_t longest_gap;  // Between two pieces that the headphones took, in milliseconds. Over the last minute or less
    uint32_t rate;         // Hz of the sound from Mika, 0 if none was heard yet
    bool operator==(const LinkStatus&) const = default;
};

struct LinkDevice {
    BluetoothAddress address = {};
    bool paired = false;
    bool found = false;   // By the last scan. With neither, the chip has forgotten them
    int8_t strength = 0;  // Of the signal, in dBm, if found
    std::string name;  // UTF-8. Empty if they have not told it yet
    bool operator==(const LinkDevice&) const = default;
};

enum LinkButtonType : uint8_t { LINK_BUTTON_PLAY = 1, LINK_BUTTON_PAUSE, LINK_BUTTON_NEXT, LINK_BUTTON_PREVIOUS };

// A button of the headphones was pressed. Sent once
struct LinkButton {
    LinkButtonType type;
    bool operator==(const LinkButton&) const = default;
};

using LinkMessage = std::variant<LinkCommand, LinkStatus, LinkDevice, LinkButton>;

// Adds the message to these bytes
void Link_Write(const LinkMessage& message, std::vector<uint8_t>& bytes);

class LinkReader {
    public:
        // The message that this byte completes, if it does and the message is whole
        std::optional<LinkMessage> Add(uint8_t byte);

        uint32_t Damaged() const { return damaged; }  // Messages that were thrown away

        // Not 0 if the last message was whole, but of another version of this protocol: which one
        uint8_t OtherVersion() const { return other_version; }

    private:
        static constexpr size_t LONGEST = 64;

        std::optional<LinkMessage> Complete();

        std::array<uint8_t, LONGEST> received = {};
        size_t size = 0;      // May be more than fits, and then the message is damaged
        uint32_t damaged = 0;
        uint8_t other_version = 0;
};

// Cuts a name to at most this many bytes, between two letters, and leaves out control characters
std::string Link_CutName(const std::string& name, size_t most = LINK_LONGEST_NAME);

// "12:34:56:78:9A:BC", for logs, commands and headphones without a name
std::string Link_AddressText(const BluetoothAddress& address);
