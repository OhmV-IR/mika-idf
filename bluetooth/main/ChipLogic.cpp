#include "ChipLogic.h"

#include <algorithm>
#include <utility>

using namespace std::chrono_literals;

static constexpr uint8_t FIRMWARE = 1;  // Raise it with each version that is put on a chip

static constexpr auto TELL_EVERY = 1s;
static constexpr auto MIKA_GONE_AFTER = 5s;      // It says every second that it is there
static constexpr auto CONNECT_WITHIN = 25s;      // With pairing, which takes some headphones many seconds
static constexpr auto CLOSE_WITHIN = 30s;        // Up to 15 if they are out of range, or 30 while they pair
static constexpr int MOST_TIMEOUTS = 2;          // To connect. Usually the radio says that it failed
static constexpr auto SCAN_WITHIN = 40s;         // Longer than the radio takes
static constexpr auto SOUND_WITHIN = 3s;
static constexpr auto SOUND_AGAIN_AFTER = 500ms;
static constexpr auto QUIET_FOR = 30s;           // Until the headphones may rest. Starting again cuts off a moment
static constexpr auto OWN_VOLUME_ECHO = 700ms;   // Some headphones report the volume that was just set, rounded
static constexpr size_t MOST_DEVICES = 24;
static constexpr size_t DEVICES_AT_ONCE = 4;
static constexpr uint8_t VOLUME_AT_FIRST = 40;   // Of 127, until Mika says one

// Headphones that were just turned on or came back into range are found soon, without paging them all day
static constexpr int QUICK_TRIES = 6;
static constexpr auto QUICK_TRY_AFTER = 4s;
static constexpr auto TRY_AFTER = 20s;

ChipLogic::ChipLogic(HeadphoneRadio& radio, std::vector<PairedDevice> paired, uint8_t boot,
                     std::function<void(const std::vector<PairedDevice>&)> save, Time now)
    : radio(radio), save(std::move(save)), paired(std::move(paired)), tell_at(now), come_back_at(now), heard_at(now),
      quiet_since(now) {
    status.firmware = FIRMWARE;
    status.boot = boot;
    status.volume = LINK_UNKNOWN;
    status.battery = LINK_UNKNOWN;
    for (const PairedDevice& device : this->paired) {
        devices.push_back({{device.address, true, false, 0, device.name}, false});
    }
}

// ---- The headphones that are known ----

ChipLogic::Device* ChipLogic::Find(const BluetoothAddress& address) {
    const auto found = std::find_if(devices.begin(), devices.end(),
                                    [&](const Device& device) { return device.link.address == address; });
    return found == devices.end() ? nullptr : &*found;
}

ChipLogic::Device& ChipLogic::Known(const BluetoothAddress& address) {
    Device* const known = Find(address);
    return known != nullptr ? *known : devices.emplace_back(Device{{address, false, false, 0, ""}, false});
}

bool ChipLogic::Is_Paired(const BluetoothAddress& address) const {
    return std::any_of(paired.begin(), paired.end(), [&](const PairedDevice& device) { return device.address == address; });
}

// They are the ones that were used last now
void ChipLogic::Remember(const BluetoothAddress& address) {
    const std::vector<PairedDevice> before = paired;
    Device& device = Known(address);
    std::erase_if(paired, [&](const PairedDevice& other) { return other.address == address; });
    paired.insert(paired.begin(), {address, device.link.name});
    if (!device.link.paired) {
        device.link.paired = true;
        device.told = false;
    }
    while (paired.size() > MOST_PAIRED) {
        const BluetoothAddress oldest = paired.back().address;
        paired.pop_back();
        radio.Forget(oldest);
        Device& forgotten = Known(oldest);
        forgotten.link.paired = false;
        forgotten.told = false;
    }
    if (paired != before) {
        save(paired);
    }
}

// Not by reference, because it may be from the list that this changes
void ChipLogic::Forget(BluetoothAddress address) {
    if (std::erase_if(paired, [&](const PairedDevice& device) { return device.address == address; }) > 0) {
        save(paired);
    }
    radio.Forget(address);
    if (Device* const device = Find(address); device != nullptr) {
        device->link.paired = false;
        device->told = false;
    }
}

// ---- Connecting ----

void ChipLogic::Connect(const BluetoothAddress& address, bool user_asked, Time now) {
    asked = user_asked;
    pair_failed = false;
    state = LINK_CONNECTING;
    status.address = address;
    if (asked) {
        status.failure = LINK_NO_FAILURE;
        Set_Scan(false, now);
    }
    connect_waits = true;
    Follow_Connection(now);
}

void ChipLogic::Follow_Connection(Time now) {
    if (closing.has_value() && now >= restart_at) {
        closing.reset();
        radio.Restart();
        if (leaving) {
            Disconnected(false, now);
        }
    }
    if (state != LINK_CONNECTING || leaving) {
        return;
    }
    if (connect_waits) {
        if (!closing.has_value()) {
            connect_waits = false;
            give_up_at = now + CONNECT_WITHIN;
            radio.Connect(status.address);
        }
    } else if (now >= give_up_at) {
        Failed(false);
        if (++timeouts >= MOST_TIMEOUTS) {
            timeouts = 0;
            radio.Restart();
        }
        Leave(now);
    }
}

void ChipLogic::Hang_Up(const BluetoothAddress& address, Time now) {
    closing = address;
    restart_at = now + CLOSE_WITHIN;
    radio.Disconnect(address);
}

void ChipLogic::Leave(Time now) {
    leaving = true;
    if (std::exchange(sound_asked, false)) {
        status.sound = false;
        radio.SetSound(false);
    }
    if (std::exchange(connect_waits, false)) {
        Disconnected(false, now);  // It had not started
    } else {
        Hang_Up(status.address, now);
    }
}

void ChipLogic::Connected(const BluetoothAddress& address, Time now) {
    timeouts = 0;
    if (closing == address) {
        radio.Disconnect(address);  // It was ignored, because they were still connecting
        return;
    }
    const bool expected = state == LINK_CONNECTING && address == status.address && !leaving;
    if (state == LINK_CONNECTED && address == status.address) {
        return;
    }
    // Headphones often connect by themselves when they are turned on. Only those that were paired here may, and only while
    // the user is not choosing others
    const bool busy = state == LINK_CONNECTED || leaving || (state == LINK_CONNECTING && asked);
    if (!expected && (busy || !Is_Paired(address))) {
        Hang_Up(address, now);
        if (!Is_Paired(address)) {
            radio.Forget(address);  // The library lets most headphones pair without asking
        }
        return;
    }
    state = LINK_CONNECTED;
    connect_waits = false;
    status.address = address;
    status.failure = LINK_NO_FAILURE;
    status.sound = false;
    sound_asked = false;
    comes_back = true;
    tries = 0;
    pairs_again = false;
    Remember(address);
}

void ChipLogic::Disconnected(bool no_answer, Time now) {
    const LinkState before = std::exchange(state, LINK_IDLE);
    const bool left = std::exchange(leaving, false);
    status.sound = false;
    sound_asked = false;
    status.volume = LINK_UNKNOWN;
    status.battery = LINK_UNKNOWN;
    come_back_at = now + (tries < QUICK_TRIES ? QUICK_TRY_AFTER : TRY_AFTER);

    if (next.has_value()) {
        const BluetoothAddress address = *next;
        next.reset();
        pairs_again = false;
        Connect(address, true, now);
        return;
    }
    if (left || before != LINK_CONNECTING) {
        return;
    }
    timeouts = 0;
    if (asked && pair_failed && !pairs_again && Is_Paired(status.address)) {
        pairs_again = true;
        radio.Forget(status.address);
        Connect(status.address, true, now);
        return;
    }
    Failed(no_answer);
}

// To connect
void ChipLogic::Failed(bool no_answer) {
    if (!asked) {
        tries++;
        if (pair_failed) {
            comes_back = false;  // The headphones do not know this chip any more. The user can pair them again
        }
        return;
    }
    if (std::exchange(pairs_again, false)) {
        Forget(status.address);  // The radio already did
    }
    status.failure = pair_failed ? LINK_NOT_PAIRED : no_answer ? LINK_NOT_FOUND : LINK_NO_MUSIC;
}

// The headphones that were used last may be back
void ChipLogic::Come_Back(Time now) {
    const bool free = state == LINK_IDLE && !closing.has_value() && !status.scanning;
    if (free && comes_back && !paired.empty() && now >= come_back_at) {
        Connect(paired.front().address, false, now);
    }
}

// ---- Looking for headphones ----

void ChipLogic::Set_Scan(bool on, Time now) {
    if (on == status.scanning) {
        return;
    }
    status.scanning = on;
    scan_until = now + SCAN_WITHIN;
    if (on) {
        for (Device& device : devices) {
            if (std::exchange(device.link.found, false)) {
                device.told = false;
            }
        }
    } else if (std::exchange(scan_runs, false)) {
        radio.Scan(false);
        come_back_at = std::max(come_back_at, Time(now + 1s));  // The radio needs a moment
    }
}

void ChipLogic::Follow_Scan(Time now) {
    if (status.scanning && !scan_runs && state != LINK_CONNECTING) {
        scan_runs = true;
        radio.Scan(true);
    }
    if (status.scanning && now >= scan_until) {
        Set_Scan(false, now);
    }
}

// ---- The sound ----

void ChipLogic::Follow_Sound(Time now) {
    if (playing && now - heard_at > MIKA_GONE_AFTER) {
        playing = false;
        quiet_since = now;
    }
    const bool wanted = state == LINK_CONNECTED && !leaving && (playing || (sound_asked && now - quiet_since < QUIET_FOR));
    if (wanted && !status.sound && (!sound_asked || now - sound_asked_at > SOUND_WITHIN)) {
        sound_asked = true;
        sound_asked_at = now;
        radio.SetSound(true);
    } else if (!wanted && sound_asked) {
        sound_asked = false;
        status.sound = false;
        radio.SetSound(false);
    }
}

// ---- What Mika asks, and what the radio tells ----

void ChipLogic::Carry_Out(const LinkCommand& command, Time now) {
    switch (command.type) {
        case LINK_ALIVE:
            if (playing && command.value == 0) {
                quiet_since = now;
            }
            playing = command.value != 0;
            break;
        case LINK_SCAN:
            Set_Scan(command.value != 0, now);
            break;
        case LINK_CONNECT:
            if (state != LINK_IDLE && command.address == status.address && !leaving) {
                asked = true;  // If it was only trying to come back, the user hears how it ends now
                status.failure = LINK_NO_FAILURE;
                Set_Scan(false, now);
                break;
            }
            status.failure = LINK_NO_FAILURE;
            if (state == LINK_IDLE) {
                pairs_again = false;
                Connect(command.address, true, now);
            } else {
                next = command.address;
                if (!leaving) {
                    Leave(now);
                }
            }
            break;
        case LINK_DISCONNECT:
            comes_back = false;
            next.reset();
            if (state != LINK_IDLE && !leaving) {
                Leave(now);
            }
            break;
        case LINK_FORGET:
            if (next == command.address) {
                next.reset();
            }
            if (state != LINK_IDLE && !leaving && command.address == status.address) {
                Leave(now);
            }
            Forget(command.address);
            break;
        case LINK_FORGET_ALL:
            next.reset();
            if (state != LINK_IDLE && !leaving) {
                Leave(now);
            }
            while (!paired.empty()) {
                Forget(paired.back().address);
            }
            break;
        case LINK_VOLUME:
            volume = std::min<uint8_t>(command.value, 127);
            if (status.volume != LINK_UNKNOWN && status.volume != volume) {
                status.volume = volume;
                volume_sent_at = now;
                radio.SetVolume(volume);
            }
            break;
    }
}

void ChipLogic::Received(const LinkMessage& message, Time now) {
    const auto* const command = std::get_if<LinkCommand>(&message);
    if (command == nullptr) {
        return;
    }
    heard_at = now;
    if (command->number != 0) {
        if (command->number == status.command) {
            tell_at = now;  // Mika repeats it, so it missed the status
            return;
        }
        status.command = command->number;
    }
    Carry_Out(*command, now);
}

void ChipLogic::Happened(const HeadphoneEvent& event, Time now) {
    const bool current = state != LINK_IDLE && event.address == status.address;
    switch (event.type) {
        case HeadphoneEvent::FOUND: {
            if (!status.scanning || (Find(event.address) == nullptr && devices.size() >= MOST_DEVICES)) {
                break;
            }
            Device& device = Known(event.address);
            const auto strength = static_cast<int8_t>(std::clamp(event.value, -127, 0));
            const std::string name = event.name.empty() ? device.link.name : Link_CutName(event.name);
            if (!device.link.found || device.link.name != name) {
                device.told = false;
            }
            device.link.found = true;
            device.link.strength = strength;
            device.link.name = name;
            break;
        }
        case HeadphoneEvent::SCAN_ENDED:
            if (scan_runs) {
                scan_runs = false;
                status.scanning = false;
            }
            break;
        case HeadphoneEvent::NAMED: {
            Device* const device = Find(event.address);
            const std::string name = Link_CutName(event.name);
            if (device == nullptr || name.empty() || device->link.name == name) {
                break;
            }
            device->link.name = name;
            device->told = false;
            for (PairedDevice& one : paired) {
                if (one.address == event.address) {
                    one.name = name;
                    save(paired);
                }
            }
            break;
        }
        case HeadphoneEvent::CONNECTED:
            Connected(event.address, now);
            break;
        case HeadphoneEvent::DISCONNECTED:
            if (closing == event.address) {
                closing.reset();
            }
            if (!current || (connect_waits && !leaving)) {
                break;
            }
            if (state == LINK_CONNECTING && !leaving && closing.has_value()) {
                connect_waits = true;  // The radio refused, because others that are not wanted were connected
            } else {
                Disconnected(event.value != 0, now);
            }
            break;
        case HeadphoneEvent::PAIR_FAILED:
            pair_failed = pair_failed || (current && state == LINK_CONNECTING);
            break;
        case HeadphoneEvent::HAS_VOLUME:
            if (current && state == LINK_CONNECTED && status.volume == LINK_UNKNOWN) {
                status.volume = volume == LINK_UNKNOWN ? VOLUME_AT_FIRST : volume;
                volume_sent_at = now;
                radio.SetVolume(status.volume);
            }
            break;
        case HeadphoneEvent::VOLUME:
            if (current && status.volume != LINK_UNKNOWN && now - volume_sent_at > OWN_VOLUME_ECHO &&
                event.value != status.volume) {
                volume = status.volume = static_cast<uint8_t>(std::clamp(event.value, 0, 127));
                status.volume_turns++;
            }
            break;
        case HeadphoneEvent::BUTTON:
            if (state == LINK_CONNECTED) {
                buttons.push_back({static_cast<LinkButtonType>(event.value)});
            }
            break;
        case HeadphoneEvent::SOUND_ON:
            status.sound = state == LINK_CONNECTED && sound_asked;
            break;
        case HeadphoneEvent::SOUND_OFF:
            status.sound = false;
            sound_asked_at = now - SOUND_WITHIN + SOUND_AGAIN_AFTER;  // If it is wanted, Follow_Sound asks again then
            break;
    }
}

// ---- What to tell Mika ----

void ChipLogic::SetHealth(const LinkStatus& health) {
    status.ran_empty = health.ran_empty;
    status.overflowed = health.overflowed;
    status.longest_gap = health.longest_gap;
    status.rate = health.rate;
}

std::vector<LinkMessage> ChipLogic::Update(Time now) {
    Follow_Connection(now);
    Follow_Scan(now);
    Come_Back(now);
    Follow_Sound(now);
    status.state = state == LINK_CONNECTING && !asked ? LINK_IDLE : state;
    if (leaving) {
        status.state = next.has_value() ? LINK_CONNECTING : LINK_IDLE;
    }

    std::vector<LinkMessage> messages;
    for (const LinkButton& button : std::exchange(buttons, {})) {
        messages.emplace_back(button);
    }

    const bool repeat = now >= tell_at;
    // The numbers for the health change all the time, and can wait
    LinkStatus same_health = told;
    same_health.ran_empty = status.ran_empty;
    same_health.overflowed = status.overflowed;
    same_health.longest_gap = status.longest_gap;
    same_health.rate = status.rate;
    if (repeat || same_health != status) {
        told = status;
        tell_at = now + TELL_EVERY;
        messages.emplace_back(status);
        if (next.has_value()) {
            std::get<LinkStatus>(messages.back()).address = *next;
        }
    }

    if (repeat && !devices.empty()) {
        next_device = (next_device + 1) % devices.size();
        devices[next_device].told = false;
    }
    size_t sent = 0;
    for (Device& device : devices) {
        if (!device.told && sent < DEVICES_AT_ONCE) {
            device.told = true;
            messages.emplace_back(device.link);
            sent++;
        }
    }
    std::erase_if(devices, [](const Device& device) { return device.told && !device.link.paired && !device.link.found; });
    return messages;
}
