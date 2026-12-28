#include "BluetoothCommands.h"

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <vector>

#include "BluetoothLogic.h"
#include "BluetoothService.h"
#include "Settings.h"

static void Print_List() {
    const std::vector<BluetoothHeadphones> list = Bluetooth_List();
    for (size_t i = 0; i < list.size(); i++) {
        printf("  %u  %-32s  %s%s%s", static_cast<unsigned>(i + 1), list[i].name.c_str(),
               Link_AddressText(list[i].address).c_str(), list[i].paired ? ", paired" : "",
               list[i].current ? ", current" : "");
        if (list[i].found) {
            printf(", %d dBm", list[i].strength);
        }
        printf("\n");
    }
    if (list.empty()) {
        printf("No headphones, try bt scan\n");
    }
}

static void Print_Status() {
    static const char* const STATES[] = {"no chip", "off",       "starting", "ready",
                                         "connecting", "connected", "the chip does not answer", "the chip has other firmware"};
    static const char* const FAILURES[] = {"", ", not found", ", they refused to pair", ", they take no music"};
    const BluetoothStatus status = Bluetooth_Status();
    printf("Bluetooth: %s%s%s\n", STATES[status.state], FAILURES[status.failure], status.scanning ? ", scanning" : "");
    const LinkStatus chip = Bluetooth_Chip();
    if (chip.firmware != 0) {
        printf("  Chip firmware %u, protocol %u, sound %s, %u Hz, volume %u of 127 (255: they have none), battery %d%%\n",
               chip.firmware, LINK_VERSION, chip.sound ? "on" : "off", static_cast<unsigned>(chip.rate), chip.volume,
               status.battery);
        printf("  Ran empty %u times, overflowed %u times, longest gap %u ms in the last minutes\n", chip.ran_empty,
               chip.overflowed, chip.longest_gap);
    }
}

// The headphones with the number at the end of the line, as "bt list" shows them
static std::optional<BluetoothHeadphones> Chosen(const std::string& line, size_t start) {
    const long number = std::strtol(line.c_str() + start, nullptr, 10);
    const std::vector<BluetoothHeadphones> list = Bluetooth_List();
    if (number < 1 || static_cast<size_t>(number) > list.size()) {
        printf("There are no such headphones, see bt list\n");
        return std::nullopt;
    }
    return list[static_cast<size_t>(number - 1)];
}

bool BluetoothCommands_Handle(const std::string& line) {
    if (line != "bt" && line.rfind("bt ", 0) != 0) {
        return false;
    }
    if (line == "bt on" || line == "bt off") {
        SETTING_BLUETOOTH.Set(line == "bt on");
    } else if (line == "bt scan") {
        Bluetooth_Scan(true);
    } else if (line == "bt list") {
        Print_List();
    } else if (line.rfind("bt connect ", 0) == 0) {
        const std::optional<BluetoothHeadphones> headphones = Chosen(line, 11);
        if (headphones) {
            Bluetooth_Connect(headphones->address);
        }
    } else if (line == "bt disconnect") {
        Bluetooth_Disconnect();
    } else if (line.rfind("bt forget ", 0) == 0) {
        const std::optional<BluetoothHeadphones> headphones = Chosen(line, 10);
        if (headphones) {
            Bluetooth_Forget(headphones->address);
        }
    } else if (line.rfind("bt volume ", 0) == 0) {
        SETTING_HEADPHONES_VOLUME.Set(static_cast<int32_t>(std::strtol(line.c_str() + 10, nullptr, 10)));
    } else if (line == "bt status") {
        Print_Status();
    } else {
        printf("bt on, bt off         Turn Bluetooth on or off\n"
               "bt scan               Look for headphones that are in pairing mode, for 30 seconds\n"
               "bt list               Those that are paired or were found\n"
               "bt connect <number>   Connect to them, and pair first if needed\n"
               "bt disconnect         Disconnect\n"
               "bt forget <number>    They are not paired any more\n"
               "bt volume <percent>   The volume of the headphones\n"
               "bt status             The state, and how well the sound arrives\n");
    }
    return true;
}
