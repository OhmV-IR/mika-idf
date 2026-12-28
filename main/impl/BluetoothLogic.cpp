#include "BluetoothLogic.h"

#include <algorithm>
#include <tuple>
#include <utility>

using namespace std::chrono_literals;

static constexpr auto START_WITHIN = 5s;      // The chip takes about 2 seconds
static constexpr auto PAUSE_FOR = 300ms;
static constexpr auto SILENT_AFTER = 5s;      // It says something every second
static constexpr auto LEAVE_WITHIN = 2s;
static constexpr auto GOODBYE_FOR = 200ms;     // For the message to the headphones to go out
static constexpr auto TRY_AGAIN_AFTER = 60s;  // When it is broken
static constexpr int TRIES = 2;               // To start it, before it counts as missing or broken
static constexpr auto SEND_AGAIN_AFTER = 300ms;
static constexpr auto ALIVE_EVERY = 1s;
static constexpr size_t MOST_COMMANDS = 8;

static int To_Percent(uint8_t volume) {
    return (volume * 100 + 63) / 127;
}

static uint8_t From_Percent(int percent) {
    return static_cast<uint8_t>((std::clamp(percent, 0, 100) * 127 + 50) / 100);
}

// ---- The chip itself ----

void BluetoothLogic::Go(Phase new_phase, Time new_deadline) {
    phase = new_phase;
    deadline = new_deadline;
    if (phase != Phase::RUNNING && phase != Phase::LEAVING) {
        Forget_Everything();
    }
}

// What the chip said, because it starts afresh
void BluetoothLogic::Forget_Everything() {
    chip = {};
    chip.volume = LINK_UNKNOWN;
    chip.battery = LINK_UNKNOWN;
    has_status = false;
    other_version = false;
    if (!devices.empty()) {
        devices.clear();
        list++;
    }
    commands.clear();
    connects_next.reset();
    last_number = 0;
    told_playing = false;
    alive_at = {};
    told_volume.reset();
    turned_volume.reset();
    forget_queued = false;
    failure = BLUETOOTH_NO_FAILURE;
}

void BluetoothLogic::No_Answer(Time now) {
    no_answers++;
    if (no_answers < TRIES) {
        Go(Phase::PAUSING, now + PAUSE_FOR);
        return;
    }
    no_answers = 0;
    forget_all = false;  // It failed
    if (present) {
        Go(Phase::BROKEN, now + TRY_AGAIN_AFTER);
    } else {
        Go(Phase::MISSING);
    }
}

// It restarted by itself, and knows nothing of what it was told. What the user asked for is asked again, because a screen
// waits for the answer
void BluetoothLogic::Start_Again() {
    const std::deque<Waiting> before = std::exchange(commands, {});
    const std::optional<BluetoothAddress> next = connects_next;
    const uint8_t number = last_number;
    Forget_Everything();
    last_number = number;  // It may have received one of those already since then
    if (next.has_value()) {
        Queue(LINK_CONNECT, *next);
    }
    for (const Waiting& waiting : before) {
        if (waiting.command.type != LINK_VOLUME && waiting.command.type != LINK_FORGET_ALL) {
            commands.push_back({waiting.command});  // Update asks for those two again itself
        }
    }
}

void BluetoothLogic::Carried_Out(const LinkCommand& command) {
    switch (command.type) {
        case LINK_FORGET_ALL:
            forget_all = false;
            forget_queued = false;
            connects_next.reset();
            break;
        case LINK_CONNECT:
            connects_next = command.address;
            break;
        case LINK_DISCONNECT:
            connects_next.reset();
            break;
        default:
            break;
    }
}

// ---- What it says ----

void BluetoothLogic::Received_Status(const LinkStatus& status, Time now) {
    if (has_status && status.boot != chip.boot) {
        Start_Again();
    }
    if (has_status && status.volume_turns != chip.volume_turns && status.volume != LINK_UNKNOWN) {
        turned_volume = told_volume = To_Percent(status.volume);
        std::erase_if(commands, [](const Waiting& waiting) { return waiting.command.type == LINK_VOLUME; });
    }
    if (status.state != chip.state || status.address != chip.address) {
        list++;
    }
    chip = status;
    has_status = true;
    present = true;
    no_answers = 0;
    heard_at = now;
    if (!commands.empty() && chip.command == commands.front().command.number) {
        Carried_Out(commands.front().command);
        commands.pop_front();
    }
    if (chip.failure != LINK_NO_FAILURE || (chip.state != LINK_IDLE && chip.address == connects_next)) {
        connects_next.reset();
    }
    // Commands that the chip has not carried out yet, such as another try, make its last failure an old one
    const bool asked_again = std::any_of(commands.begin(), commands.end(), [](const Waiting& waiting) {
        return waiting.command.type == LINK_CONNECT || waiting.command.type == LINK_SCAN;
    });
    if (!asked_again && !chip.scanning) {
        static constexpr BluetoothFailure FAILURES[] = {BLUETOOTH_NO_FAILURE, BLUETOOTH_NOT_FOUND, BLUETOOTH_NOT_PAIRED,
                                                        BLUETOOTH_NO_MUSIC};
        failure = FAILURES[chip.failure];
    } else {
        failure = BLUETOOTH_NO_FAILURE;
    }
}

void BluetoothLogic::Received_Device(const LinkDevice& device) {
    const auto known = std::find_if(devices.begin(), devices.end(),
                                    [&](const LinkDevice& other) { return other.address == device.address; });
    if (!device.paired && !device.found) {
        if (known != devices.end()) {
            devices.erase(known);
            list++;
        }
    } else if (known == devices.end()) {
        devices.push_back(device);
        list++;
    } else if (*known != device) {
        *known = device;
        list++;
    }
}

void BluetoothLogic::Received(const LinkMessage& message, Time now) {
    if (!Power()) {
        return;
    }
    if (const auto* const status = std::get_if<LinkStatus>(&message); status != nullptr) {
        Received_Status(*status, now);
    } else if (const auto* const device = std::get_if<LinkDevice>(&message); device != nullptr && has_status) {
        Received_Device(*device);
    } else if (const auto* const button = std::get_if<LinkButton>(&message); button != nullptr) {
        buttons.push_back(button->type);
    }
}

void BluetoothLogic::OtherVersion() {
    other_version = Power();
}

std::vector<LinkButtonType> BluetoothLogic::TakeButtons() {
    return std::exchange(buttons, {});
}

std::optional<int> BluetoothLogic::TakeVolume() {
    return std::exchange(turned_volume, std::nullopt);
}

// ---- What to tell it ----

void BluetoothLogic::Queue(LinkCommandType type, const BluetoothAddress& address, uint8_t value) {
    if (commands.size() >= MOST_COMMANDS) {
        return;
    }
    last_number = last_number == UINT8_MAX ? 1 : last_number + 1;
    commands.push_back({{type, last_number, value, address}});
}

void BluetoothLogic::Ask(LinkCommandType type, const BluetoothAddress& address, uint8_t value) {
    if (phase != Phase::RUNNING) {
        return;
    }
    failure = BLUETOOTH_NO_FAILURE;
    Queue(type, address, value);
}

void BluetoothLogic::Send_Commands(const Wish& wish, Time now, std::vector<LinkMessage>& messages) {
    // A volume that was turned on the headphones is not in the wish before it is taken
    if (!turned_volume.has_value() && told_volume != wish.volume) {
        // One that is still waiting to be sent for the first time takes the new value
        const auto waiting = std::find_if(commands.begin(), commands.end(), [](const Waiting& one) {
            return one.command.type == LINK_VOLUME && one.send_at == Time{};
        });
        if (waiting != commands.end()) {
            waiting->command.value = From_Percent(wish.volume);
            told_volume = wish.volume;
        } else if (commands.size() < MOST_COMMANDS) {
            Queue(LINK_VOLUME, {}, From_Percent(wish.volume));
            told_volume = wish.volume;
        }
    }
    if (forget_all && !forget_queued && commands.size() < MOST_COMMANDS) {
        Queue(LINK_FORGET_ALL);
        forget_queued = true;
    }
    if (now >= alive_at || told_playing != wish.playing) {
        told_playing = wish.playing;
        alive_at = now + ALIVE_EVERY;
        messages.emplace_back(LinkCommand{LINK_ALIVE, 0, wish.playing ? uint8_t{1} : uint8_t{0}, {}});
    }
    if (!commands.empty() && now >= commands.front().send_at) {
        commands.front().send_at = now + SEND_AGAIN_AFTER;
        messages.emplace_back(commands.front().command);
    }
}

std::vector<LinkMessage> BluetoothLogic::Update(const Wish& wish, Time now) {
    const bool turned_on = wish.on && !was_on;
    was_on = wish.on;
    const bool on = wish.on || forget_all;
    std::vector<LinkMessage> messages;

    if (Power() && other_version) {
        present = true;
        forget_all = false;
        Go(Phase::OTHER_FIRMWARE);
        return messages;
    }
    switch (phase) {
        case Phase::LOOKING:
            Go(Phase::PAUSING, now + PAUSE_FOR);  // It may still be on from before Mika restarted
            break;
        case Phase::MISSING:
            forget_all = false;
            if (turned_on) {  // Somebody expects one, so look again
                Go(Phase::STARTING, now + START_WITHIN);
            }
            break;
        case Phase::OFF:
            if (on) {
                Go(Phase::STARTING, now + START_WITHIN);
            }
            break;
        case Phase::OTHER_FIRMWARE:
            forget_all = false;
            if (!wish.on) {
                Go(Phase::OFF);
            }
            break;
        case Phase::PAUSING:
            if (now >= deadline) {
                Go(Phase::STARTING, now + START_WITHIN);
            }
            break;
        case Phase::BROKEN:
            if (!on) {
                Go(Phase::OFF);
            } else if (now >= deadline || forget_all) {
                Go(Phase::STARTING, now + START_WITHIN);
            }
            break;
        case Phase::STARTING:
            if (has_status) {
                phase = Phase::RUNNING;
                deadline = Time::max();
            } else if (now >= deadline) {
                No_Answer(now);
            }
            break;
        case Phase::RUNNING:
            if (now - heard_at >= SILENT_AFTER) {
                Go(Phase::PAUSING, now + PAUSE_FOR);
            } else if (!on) {
                if (chip.state == LINK_IDLE) {
                    Go(Phase::OFF);
                } else {
                    // So that the headphones know at once, and do not say that the connection was lost
                    commands.clear();
                    Queue(LINK_DISCONNECT);
                    Go(Phase::LEAVING, now + LEAVE_WITHIN);
                }
            }
            break;
        case Phase::LEAVING:
            if (chip.state == LINK_IDLE) {
                deadline = std::min(deadline, Time(now + GOODBYE_FOR));
            }
            if (now >= deadline) {
                Go(on ? Phase::PAUSING : Phase::OFF, now + PAUSE_FOR);
            }
            break;
    }
    if (phase == Phase::RUNNING || phase == Phase::LEAVING) {
        Send_Commands(wish, now, messages);
    }
    return messages;
}

// ---- For everything else ----

BluetoothStatus BluetoothLogic::Status() const {
    static constexpr BluetoothState STATES[] = {BLUETOOTH_READY, BLUETOOTH_CONNECTING, BLUETOOTH_CONNECTED};
    BluetoothStatus status = {BLUETOOTH_MISSING, failure, false, BATTERY_UNKNOWN, list};
    if (!present) {
        return status;
    }
    switch (phase) {
        case Phase::RUNNING:
            if (!was_on) {  // Only to look for the chip, or to make it forget
                status.state = BLUETOOTH_OFF;
                break;
            }
            status.state = STATES[chip.state];
            status.scanning = chip.scanning;
            if (chip.state == LINK_CONNECTED && chip.battery <= 100) {
                status.battery = static_cast<int8_t>(chip.battery);
            }
            break;
        case Phase::PAUSING:
        case Phase::STARTING:
            status.state = was_on ? BLUETOOTH_STARTING : BLUETOOTH_OFF;
            break;
        case Phase::BROKEN:
            status.state = BLUETOOTH_BROKEN;
            break;
        case Phase::OTHER_FIRMWARE:
            status.state = BLUETOOTH_OTHER_FIRMWARE;
            break;
        default:
            status.state = BLUETOOTH_OFF;
            break;
    }
    return status;
}

std::vector<BluetoothHeadphones> BluetoothLogic::List() const {
    std::vector<BluetoothHeadphones> shown;
    shown.reserve(devices.size());
    for (const LinkDevice& device : devices) {
        shown.push_back({device.address, device.name.empty() ? Link_AddressText(device.address) : device.name,
                         device.paired, device.found, chip.state != LINK_IDLE && device.address == chip.address,
                         device.strength});
    }
    std::stable_sort(shown.begin(), shown.end(), [](const BluetoothHeadphones& a, const BluetoothHeadphones& b) {
        const auto order = [](const BluetoothHeadphones& one) {
            return std::make_tuple(!one.current, !one.paired, one.paired ? 0 : -one.strength);
        };
        return order(a) < order(b);
    });
    return shown;
}
