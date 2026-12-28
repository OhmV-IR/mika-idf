// See HeadphonesList.h. Runs on the UI task, so nothing here may wait.
#include "HeadphonesList.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

#include "BluetoothService.h"
#include "Messages.h"
#include "ui.h"  // LVGL UI (main/ui)

using Address = std::array<uint8_t, 6>;

// The headphones that the user chose last, for BluetoothStatusScreen
struct Chosen {
    ui_headphones_t headphones = {};
    bool followed = false;  // The screen is told how it goes. Not any more once the user has ended it
    bool begun = false;     // The chip works on it, or is done. What it says before that is about something else
    bool renewed = false;   // The failure that it tells is not from before
};
static Chosen s_chosen;

static bool s_scan_begins;       // The user asked for a scan, and the chip has not begun
static uint32_t s_question = 0;  // The open one about forgetting headphones. 0 if there is none
static Address s_forget;         // Those

static Address To_Address(const ui_headphones_t& headphones) {
    Address address;
    std::copy(std::begin(headphones.address), std::end(headphones.address), address.begin());
    return address;
}

static ui_headphones_t To_Shown(const BluetoothHeadphones& headphones, const BluetoothStatus& bluetooth) {
    ui_headphones_t shown = {};
    std::copy(headphones.address.begin(), headphones.address.end(), shown.address);
    snprintf(shown.name, sizeof(shown.name), "%s", headphones.name.c_str());
    shown.paired = headphones.paired;
    shown.connecting = headphones.current && bluetooth.state == BLUETOOTH_CONNECTING;
    shown.connected = headphones.current && bluetooth.state == BLUETOOTH_CONNECTED;
    shown.battery = shown.connected ? bluetooth.battery : static_cast<int8_t>(BATTERY_UNKNOWN);
    return shown;
}

// The chip can look for headphones and connect them
static bool Is_Usable(BluetoothState state) {
    return state == BLUETOOTH_READY || state == BLUETOOTH_CONNECTING || state == BLUETOOTH_CONNECTED;
}

// ---- What the screens show ----

static ui_bluetooth_t State_Shown(BluetoothState state) {
    switch (state) {
        case BLUETOOTH_MISSING:
        case BLUETOOTH_OFF:
            return UI_BLUETOOTH_OFF;
        case BLUETOOTH_STARTING:
            return UI_BLUETOOTH_STARTING;
        case BLUETOOTH_BROKEN:
            return UI_BLUETOOTH_BROKEN;
        case BLUETOOTH_OTHER_FIRMWARE:
            return UI_BLUETOOTH_OTHER_FIRMWARE;
        default:
            return UI_BLUETOOTH_ON;
    }
}

static ui_quick_bluetooth_t Quick_Shown(BluetoothState state) {
    switch (state) {
        case BLUETOOTH_MISSING:
            return UI_QUICK_BLUETOOTH_NONE;
        case BLUETOOTH_OFF:
            return UI_QUICK_BLUETOOTH_OFF;
        case BLUETOOTH_CONNECTING:
            return UI_QUICK_BLUETOOTH_CONNECTING;
        case BLUETOOTH_CONNECTED:
            return UI_QUICK_BLUETOOTH_CONNECTED;
        case BLUETOOTH_BROKEN:
        case BLUETOOTH_OTHER_FIRMWARE:
            return UI_QUICK_BLUETOOTH_FAILED;
        default:
            return UI_QUICK_BLUETOOTH_ON;
    }
}

static void Stop_Following() {
    s_chosen.followed = false;
    ui_BluetoothStatusScreen_stopped();
}

// How it goes with the headphones that the user chose
static void Show_Chosen(const BluetoothStatus& bluetooth, const std::vector<BluetoothHeadphones>& list) {
    if (!s_chosen.followed) {
        return;
    }
    if (!Is_Usable(bluetooth.state)) {
        Stop_Following();
        return;
    }
    const Address address = To_Address(s_chosen.headphones);
    const auto found = std::find_if(list.begin(), list.end(), [&](const auto& one) { return one.address == address; });
    if (found != list.end()) {
        s_chosen.headphones = To_Shown(*found, bluetooth);  // Its name may be news too
    }
    const ui_headphones_t& chosen = s_chosen.headphones;
    if (found != list.end() && (chosen.connecting || chosen.connected)) {
        s_chosen.begun = true;
        ui_BluetoothStatusScreen_set(chosen.connected ? UI_HEADPHONES_CONNECTED : UI_HEADPHONES_CONNECTING, chosen.name,
                                     chosen.battery);
        return;
    }
    if (bluetooth.failure == BLUETOOTH_NO_FAILURE) {
        s_chosen.renewed = true;
        // Before it has begun, the chip may still be busy, such as with leaving other headphones
        if (s_chosen.begun && bluetooth.state == BLUETOOTH_READY) {
            Stop_Following();
        }
        return;
    }
    if (s_chosen.begun || s_chosen.renewed) {
        static constexpr ui_headphones_state_t FAILURES[] = {UI_HEADPHONES_NOT_FOUND, UI_HEADPHONES_NOT_FOUND,
                                                             UI_HEADPHONES_NOT_PAIRED, UI_HEADPHONES_NO_MUSIC};
        ui_BluetoothStatusScreen_set(FAILURES[bluetooth.failure], chosen.name, BATTERY_UNKNOWN);
    }
}

static void Show_Found(const BluetoothStatus& bluetooth, const std::vector<BluetoothHeadphones>& list) {
    if (bluetooth.scanning) {
        s_scan_begins = false;
    }
    if (!ui_is_open(&ui_BluetoothAddScreen)) {
        return;
    }
    if (!Is_Usable(bluetooth.state)) {
        ui_BluetoothAddScreen_stopped();
        return;
    }
    std::vector<ui_headphones_t> shown;
    for (const BluetoothHeadphones& headphones : list) {
        // Until the scan has begun, the list still has what an earlier one found
        if (headphones.found && !headphones.current && !s_scan_begins) {
            shown.push_back(To_Shown(headphones, bluetooth));
        }
    }
    ui_BluetoothAddScreen_set(shown.data(), static_cast<int>(shown.size()), bluetooth.scanning || s_scan_begins);
}

void HeadphonesList_Show(const BluetoothStatus& bluetooth) {
    ui_SettingsScreen_set_bluetooth(bluetooth.state != BLUETOOTH_MISSING);
    ui_QuickSettingsScreen_set_bluetooth(Quick_Shown(bluetooth.state));
    ui_NowPlayingScreen_set_headphones(bluetooth.state == BLUETOOTH_CONNECTED);

    const std::vector<BluetoothHeadphones> list = Bluetooth_List();
    Show_Chosen(bluetooth, list);
    Show_Found(bluetooth, list);
    if (ui_is_open(&ui_BluetoothDevicesScreen)) {
        std::vector<ui_headphones_t> known;
        for (const BluetoothHeadphones& headphones : list) {
            if (headphones.paired || headphones.current) {
                known.push_back(To_Shown(headphones, bluetooth));
            }
        }
        ui_BluetoothDevicesScreen_set(State_Shown(bluetooth.state), known.data(), static_cast<int>(known.size()));
    }
}

// ---- What they ask for ----

void ui_event_headphones_scan(bool on) {
    s_scan_begins = on;
    Bluetooth_Scan(on);
}

void ui_event_headphones_connect(const ui_headphones_t* headphones) {
    const bool begun = headphones->connecting || headphones->connected;
    s_chosen = {*headphones, true, begun, false};
    ui_BluetoothStatusScreen_set(headphones->connected ? UI_HEADPHONES_CONNECTED : UI_HEADPHONES_CONNECTING,
                                 headphones->name, headphones->battery);
    if (!begun) {
        Bluetooth_Connect(To_Address(*headphones));
    }
}

void ui_event_headphones_retry(void) {
    ui_headphones_t again = s_chosen.headphones;
    again.connecting = again.connected = false;
    ui_event_headphones_connect(&again);
    // They may have connected by themselves while the button was pressed. Then there is no more news to wait for
    HeadphonesList_Show(Bluetooth_Status());
}

void ui_event_headphones_disconnect(void) {
    s_chosen.followed = false;
    Bluetooth_Disconnect();
}

void ui_event_headphones_forget(const ui_headphones_t* headphones) {
    s_forget = To_Address(*headphones);
    char text[sizeof(Message::text)];
    snprintf(text, sizeof(text), "You will have to pair\n%s again.", headphones->name);
    s_question = Message_Ask("Forget headphones?", text, "Forget");
}

void HeadphonesList_Answer(const MessageAnswer& answer) {
    if (s_question == 0 || answer.question != s_question) {
        return;  // Somebody else's question
    }
    s_question = 0;
    if (answer.confirmed) {
        Bluetooth_Forget(s_forget);
    }
}
