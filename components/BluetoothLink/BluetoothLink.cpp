#include "BluetoothLink.h"

#include <cstdio>

// Before the checksum and the encoding, a message is its version, one of these and its content
enum : uint8_t { TYPE_COMMAND = 1, TYPE_STATUS, TYPE_DEVICE, TYPE_BUTTON };

static constexpr size_t CHECKSUM_BYTES = 2;

// CRC-16/CCITT-FALSE. Finds every single fault of up to 16 bits in a row
static uint16_t Checksum(const uint8_t* data, size_t size) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; i++) {
        crc ^= static_cast<uint16_t>(data[i] << 8);
        for (int bit = 0; bit < 8; bit++) {
            crc = static_cast<uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0x1021 : crc << 1);
        }
    }
    return crc;
}

// ---- The content ----

namespace {

// Numbers have their lowest byte first
class Packer {
    public:
        explicit Packer(uint8_t type) : bytes({LINK_VERSION, type}) {}
        void Number(uint32_t value, size_t size) {
            for (size_t i = 0; i < size; i++) {
                bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
            }
        }
        void Address(const BluetoothAddress& address) { bytes.insert(bytes.end(), address.begin(), address.end()); }

        std::vector<uint8_t> bytes;
};

class Unpacker {
    public:
        Unpacker(const uint8_t* data, size_t size) : data(data), left(size) {}
        uint32_t Number(size_t size) {
            uint32_t value = 0;
            for (size_t i = 0; i < size; i++) {
                value |= static_cast<uint32_t>(Byte()) << (8 * i);
            }
            return value;
        }
        uint8_t Byte() {
            if (left == 0) {
                too_short = true;
                return 0;
            }
            left--;
            return *data++;
        }
        BluetoothAddress Address() {
            BluetoothAddress address;
            for (uint8_t& byte : address) {
                byte = Byte();
            }
            return address;
        }
        bool Flag() { return Byte() != 0; }
        std::string Rest() {
            std::string text(reinterpret_cast<const char*>(data), left);
            left = 0;
            return text;
        }
        // Everything was there, and nothing more
        bool Whole() const { return !too_short && left == 0; }

    private:
        const uint8_t* data;
        size_t left;
        bool too_short = false;
};

struct Pack {
    std::vector<uint8_t> operator()(const LinkCommand& command) const {
        Packer packer(TYPE_COMMAND);
        packer.Number(command.type, 1);
        packer.Number(command.number, 1);
        packer.Number(command.value, 1);
        packer.Address(command.address);
        return packer.bytes;
    }
    std::vector<uint8_t> operator()(const LinkStatus& status) const {
        Packer packer(TYPE_STATUS);
        packer.Number(status.firmware, 1);
        packer.Number(status.boot, 1);
        packer.Number(status.command, 1);
        packer.Number(status.state, 1);
        packer.Number(status.failure, 1);
        packer.Number(status.scanning ? 1 : 0, 1);
        packer.Number(status.sound ? 1 : 0, 1);
        packer.Address(status.address);
        packer.Number(status.volume, 1);
        packer.Number(status.volume_turns, 1);
        packer.Number(status.battery, 1);
        packer.Number(status.ran_empty, 2);
        packer.Number(status.overflowed, 2);
        packer.Number(status.longest_gap, 2);
        packer.Number(status.rate, 4);
        return packer.bytes;
    }
    std::vector<uint8_t> operator()(const LinkDevice& device) const {
        Packer packer(TYPE_DEVICE);
        packer.Address(device.address);
        packer.Number(device.paired ? 1 : 0, 1);
        packer.Number(device.found ? 1 : 0, 1);
        packer.Number(static_cast<uint8_t>(device.strength), 1);
        const std::string name = Link_CutName(device.name);
        packer.bytes.insert(packer.bytes.end(), name.begin(), name.end());
        return packer.bytes;
    }
    std::vector<uint8_t> operator()(const LinkButton& button) const {
        Packer packer(TYPE_BUTTON);
        packer.Number(button.type, 1);
        return packer.bytes;
    }
};

}  // namespace

static std::optional<LinkMessage> Unpack(const uint8_t* data, size_t size) {
    Unpacker unpacker(data, size);
    switch (unpacker.Byte()) {
        case TYPE_COMMAND: {
            LinkCommand command = {};
            const uint8_t type = unpacker.Byte();
            command.number = unpacker.Byte();
            command.value = unpacker.Byte();
            command.address = unpacker.Address();
            if (!unpacker.Whole() || type < LINK_ALIVE || type > LINK_FORGET_ALL) {
                return std::nullopt;
            }
            command.type = static_cast<LinkCommandType>(type);
            return command;
        }
        case TYPE_STATUS: {
            LinkStatus status = {};
            status.firmware = unpacker.Byte();
            status.boot = unpacker.Byte();
            status.command = unpacker.Byte();
            const uint8_t state = unpacker.Byte();
            const uint8_t failure = unpacker.Byte();
            status.scanning = unpacker.Flag();
            status.sound = unpacker.Flag();
            status.address = unpacker.Address();
            status.volume = unpacker.Byte();
            status.volume_turns = unpacker.Byte();
            status.battery = unpacker.Byte();
            status.ran_empty = static_cast<uint16_t>(unpacker.Number(2));
            status.overflowed = static_cast<uint16_t>(unpacker.Number(2));
            status.longest_gap = static_cast<uint16_t>(unpacker.Number(2));
            status.rate = unpacker.Number(4);
            if (!unpacker.Whole() || state > LINK_CONNECTED || failure > LINK_NO_MUSIC) {
                return std::nullopt;
            }
            status.state = static_cast<LinkState>(state);
            status.failure = static_cast<LinkFailure>(failure);
            return status;
        }
        case TYPE_DEVICE: {
            LinkDevice device = {};
            device.address = unpacker.Address();
            device.paired = unpacker.Flag();
            device.found = unpacker.Flag();
            device.strength = static_cast<int8_t>(unpacker.Byte());
            device.name = Link_CutName(unpacker.Rest());
            if (!unpacker.Whole()) {
                return std::nullopt;
            }
            return device;
        }
        case TYPE_BUTTON: {
            const uint8_t type = unpacker.Byte();
            if (!unpacker.Whole() || type < LINK_BUTTON_PLAY || type > LINK_BUTTON_PREVIOUS) {
                return std::nullopt;
            }
            return LinkButton{static_cast<LinkButtonType>(type)};
        }
        default:
            return std::nullopt;
    }
}

// ---- The encoding: COBS, which takes one byte more and has no zeros ----

// Each piece starts with a byte that says how far away the next zero was. A message is too short for a piece of 255 bytes
void Link_Write(const LinkMessage& message, std::vector<uint8_t>& bytes) {
    std::vector<uint8_t> content = std::visit(Pack(), message);
    const uint16_t checksum = Checksum(content.data(), content.size());
    content.push_back(static_cast<uint8_t>(checksum));
    content.push_back(static_cast<uint8_t>(checksum >> 8));

    size_t piece = bytes.size();
    bytes.push_back(1);
    for (const uint8_t byte : content) {
        if (byte == 0) {
            piece = bytes.size();
            bytes.push_back(1);
        } else {
            bytes.push_back(byte);
            bytes[piece]++;
        }
    }
    bytes.push_back(0);
}

std::optional<LinkMessage> LinkReader::Add(uint8_t byte) {
    if (byte != 0) {
        if (size < LONGEST) {
            received[size] = byte;
        }
        size++;
        return std::nullopt;
    }
    if (size == 0) {
        return std::nullopt;  // Only the end of the one before, again
    }
    other_version = 0;
    std::optional<LinkMessage> message = Complete();
    size = 0;
    if (!message.has_value() && other_version == 0) {
        damaged++;
    }
    return message;
}

std::optional<LinkMessage> LinkReader::Complete() {
    if (size > LONGEST) {
        return std::nullopt;
    }
    std::array<uint8_t, LONGEST> content;
    size_t length = 0;
    size_t at = 0;
    while (at < size) {
        const size_t end = at + received[at];
        if (end > size) {
            return std::nullopt;
        }
        for (at++; at < end; at++) {
            content[length++] = received[at];
        }
        if (at < size) {
            content[length++] = 0;
        }
    }
    if (length < 2 + CHECKSUM_BYTES) {
        return std::nullopt;
    }
    length -= CHECKSUM_BYTES;
    if (Checksum(content.data(), length) != (content[length] | content[length + 1] << 8)) {
        return std::nullopt;
    }
    if (content[0] != LINK_VERSION) {
        other_version = content[0];
        return std::nullopt;
    }
    return Unpack(&content[1], length - 1);
}

// ---- Names and addresses ----

std::string Link_CutName(const std::string& name, size_t most) {
    std::string cut;
    for (const char letter : name) {
        const auto code = static_cast<unsigned char>(letter);
        if (code >= 0x20 && code != 0x7F) {
            cut.push_back(letter);
        }
    }
    if (cut.size() > most) {
        size_t end = most;
        while (end > 0 && (static_cast<unsigned char>(cut[end]) & 0xC0) == 0x80) {
            end--;  // In the middle of a letter of several bytes
        }
        cut.resize(end);
    }
    return cut;
}

std::string Link_AddressText(const BluetoothAddress& address) {
    char text[18];
    snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", address[0], address[1], address[2], address[3],
             address[4], address[5]);
    return text;
}
