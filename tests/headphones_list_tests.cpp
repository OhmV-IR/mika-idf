// Tests what the screens for Bluetooth headphones are told, and what they ask for, with a pretend Bluetooth service, message
// and screens. The real screens are tested by tools/ui_check/sim/tests.c, and the real service by bluetooth_tests.cpp. See
// CMakeLists.txt for how to run them.
#include "BluetoothService.h"
#include "Events.h"
#include "HeadphonesList.h"
#include "Messages.h"
#include "ui.h"

#include <cstdio>
#include <string>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The Bluetooth service ----

using Address = std::array<uint8_t, 6>;
static const Address SONY = {1}, PIXEL = {2}, JBL = {3};

static std::vector<BluetoothHeadphones> s_devices;
static std::vector<std::string> s_asked;  // Such as "connect 2"

static std::string With_Number(const char* what, const Address& address) {
    return std::string(what) + " " + std::to_string(address[0]);
}

static BluetoothStatus s_bluetooth;

std::vector<BluetoothHeadphones> Bluetooth_List() { return s_devices; }
BluetoothStatus Bluetooth_Status() { return s_bluetooth; }
void Bluetooth_Scan(bool on) { s_asked.push_back(on ? "scan" : "no scan"); }
void Bluetooth_Connect(const Address& address) { s_asked.push_back(With_Number("connect", address)); }
void Bluetooth_Disconnect() { s_asked.push_back("disconnect"); }
void Bluetooth_Forget(const Address& address) { s_asked.push_back(With_Number("forget", address)); }

static std::vector<std::string> Asked() {
    std::vector<std::string> asked;
    asked.swap(s_asked);
    return asked;
}
using Texts = std::vector<std::string>;

// ---- Messages ----

static uint32_t s_questions = 40;
static std::string s_title, s_text, s_confirm;

uint32_t Message_Ask(const char* title, const char* text, const char* confirm, const char*) {
    s_title = title;
    s_text = text;
    s_confirm = confirm;
    return ++s_questions;
}

// ---- The screens ----

const ui_screen_t ui_BluetoothDevicesScreen = {"BluetoothDevicesScreen"}, ui_BluetoothAddScreen = {"BluetoothAddScreen"};
static bool s_devices_open, s_add_open;
static ui_bluetooth_t s_state;
static std::vector<ui_headphones_t> s_known, s_found;
static bool s_scanning;
static int s_add_stops, s_status_stops, s_status_sets;
static ui_headphones_state_t s_status;
static std::string s_name;
static int s_battery;
static ui_quick_bluetooth_t s_quick = UI_QUICK_BLUETOOTH_NONE;
static bool s_has_row, s_has_mark;

bool ui_is_open(const ui_screen_t* screen) {
    return (screen == &ui_BluetoothDevicesScreen && s_devices_open) || (screen == &ui_BluetoothAddScreen && s_add_open);
}
void ui_BluetoothDevicesScreen_set(ui_bluetooth_t state, const ui_headphones_t* headphones, int count) {
    s_state = state;
    s_known.assign(headphones, headphones + count);
}
void ui_BluetoothAddScreen_set(const ui_headphones_t* headphones, int count, bool scanning) {
    s_found.assign(headphones, headphones + count);
    s_scanning = scanning;
}
void ui_BluetoothAddScreen_stopped() { s_add_stops++; }
void ui_BluetoothStatusScreen_set(ui_headphones_state_t state, const char* name, int battery) {
    s_status_sets++;
    s_status = state;
    s_name = name;
    s_battery = battery;
}
void ui_BluetoothStatusScreen_stopped() { s_status_stops++; }
void ui_QuickSettingsScreen_set_bluetooth(ui_quick_bluetooth_t bluetooth) { s_quick = bluetooth; }
void ui_SettingsScreen_set_bluetooth(bool has_bluetooth) { s_has_row = has_bluetooth; }
void ui_NowPlayingScreen_set_headphones(bool on) { s_has_mark = on; }

// ---- Tests ----

static void Tell(BluetoothState state, BluetoothFailure failure = BLUETOOTH_NO_FAILURE, bool scanning = false,
                 int battery = BATTERY_UNKNOWN) {
    s_bluetooth = {state, failure, scanning, static_cast<int8_t>(battery), 0};
    HeadphonesList_Show(s_bluetooth);
}

static void Set_Current(const Address* address) {
    for (BluetoothHeadphones& device : s_devices) {
        device.current = address != nullptr && device.address == *address;
    }
}

static void Start_Test() {
    s_devices = {{SONY, "WH-1000XM4", true, false, false, 0}, {PIXEL, "Pixel Buds", true, false, false, 0}};
    s_devices_open = s_add_open = false;
    ui_event_headphones_disconnect();  // Nothing is followed any more
    ui_event_headphones_scan(false);
    s_asked.clear();
    s_known.clear();
    s_found.clear();
    s_add_stops = s_status_stops = s_status_sets = 0;
}

static ui_headphones_t Row(const Address& address) {
    s_devices_open = true;
    Tell(BLUETOOTH_READY);
    for (const ui_headphones_t& headphones : s_known) {
        if (headphones.address[0] == address[0]) {
            return headphones;
        }
    }
    return {};
}

static void Everything_is_hidden_without_a_chip() {
    struct {
        BluetoothState state;
        ui_quick_bluetooth_t quick;
        bool row, mark;
        ui_bluetooth_t screen;
    } const CASES[] = {
        {BLUETOOTH_OFF, UI_QUICK_BLUETOOTH_OFF, true, false, UI_BLUETOOTH_OFF},
        {BLUETOOTH_STARTING, UI_QUICK_BLUETOOTH_ON, true, false, UI_BLUETOOTH_STARTING},
        {BLUETOOTH_READY, UI_QUICK_BLUETOOTH_ON, true, false, UI_BLUETOOTH_ON},
        {BLUETOOTH_CONNECTING, UI_QUICK_BLUETOOTH_CONNECTING, true, false, UI_BLUETOOTH_ON},
        {BLUETOOTH_CONNECTED, UI_QUICK_BLUETOOTH_CONNECTED, true, true, UI_BLUETOOTH_ON},
        {BLUETOOTH_BROKEN, UI_QUICK_BLUETOOTH_FAILED, true, false, UI_BLUETOOTH_BROKEN},
        {BLUETOOTH_OTHER_FIRMWARE, UI_QUICK_BLUETOOTH_FAILED, true, false, UI_BLUETOOTH_OTHER_FIRMWARE},
        {BLUETOOTH_MISSING, UI_QUICK_BLUETOOTH_NONE, false, false, UI_BLUETOOTH_OFF},
    };
    s_devices_open = true;
    for (const auto& one : CASES) {
        Tell(one.state);
        CHECK(s_quick == one.quick && s_has_row == one.row && s_has_mark == one.mark && s_state == one.screen);
    }
}

static void The_list_has_the_paired_ones_and_the_battery() {
    s_devices.push_back({JBL, "JBL", false, true, false, -50});
    s_devices_open = true;
    Set_Current(&SONY);
    Tell(BLUETOOTH_CONNECTED, BLUETOOTH_NO_FAILURE, false, 80);
    CHECK(s_known.size() == 2);  // Not the one that was only found
    CHECK(std::string(s_known[0].name) == "WH-1000XM4" && s_known[0].connected && !s_known[0].connecting &&
          s_known[0].paired && s_known[0].battery == 80);
    CHECK(!s_known[1].connected && s_known[1].paired && s_known[1].battery == -1);

    Set_Current(&JBL);  // It is being paired, so it is in the list already
    Tell(BLUETOOTH_CONNECTING);
    CHECK(s_known.size() == 3 && s_known[2].connecting && !s_known[2].connected && !s_known[2].paired);

    s_devices[0].name = "A name with exactly 32 letters..";
    Tell(BLUETOOTH_READY);
    CHECK(std::string(s_known[0].name) == s_devices[0].name);
}

static void Only_what_this_scan_found_is_shown() {
    s_devices.push_back({JBL, "JBL", false, true, false, -50});  // By an earlier scan
    s_add_open = true;
    ui_event_headphones_scan(true);
    CHECK(Asked() == Texts{"scan"});
    Tell(BLUETOOTH_READY);  // The chip has not begun
    CHECK(s_scanning && s_found.empty());
    s_devices.pop_back();
    Tell(BLUETOOTH_READY, BLUETOOTH_NO_FAILURE, true);
    CHECK(s_scanning && s_found.empty());

    s_devices.push_back({JBL, "JBL", false, true, false, -50});
    s_devices[1].found = true;  // In pairing mode again, such as after they were paired with something else
    s_devices[0].found = true;
    Set_Current(&SONY);
    Tell(BLUETOOTH_CONNECTED, BLUETOOTH_NO_FAILURE, true);
    CHECK(s_scanning && s_found.size() == 2 && s_found[0].address[0] == 2 && s_found[1].address[0] == 3);
    Tell(BLUETOOTH_CONNECTED);
    CHECK(!s_scanning && s_found.size() == 2);
    CHECK(s_add_stops == 0);
    for (const BluetoothState state : {BLUETOOTH_OFF, BLUETOOTH_STARTING, BLUETOOTH_BROKEN}) {
        s_add_stops = 0;
        Tell(state);
        CHECK(s_add_stops == 1);
    }
}

static void Connecting_is_followed_until_it_works() {
    const ui_headphones_t sony = Row(SONY);
    ui_event_headphones_connect(&sony);
    CHECK(Asked() == Texts{"connect 1"});
    CHECK(s_status == UI_HEADPHONES_CONNECTING && s_name == "WH-1000XM4");  // At once, for the screen that opens now
    Tell(BLUETOOTH_READY);  // It has not begun, which is not the end
    CHECK(s_status_stops == 0 && s_status == UI_HEADPHONES_CONNECTING);
    Set_Current(&SONY);
    Tell(BLUETOOTH_CONNECTING);
    CHECK(s_status == UI_HEADPHONES_CONNECTING);
    Tell(BLUETOOTH_CONNECTED);
    CHECK(s_status == UI_HEADPHONES_CONNECTED && s_battery == -1);
    Tell(BLUETOOTH_CONNECTED, BLUETOOTH_NO_FAILURE, false, 60);  // They tell it a moment later
    CHECK(s_status == UI_HEADPHONES_CONNECTED && s_battery == 60 && s_status_stops == 0);

    Set_Current(nullptr);  // They were turned off
    Tell(BLUETOOTH_READY);
    CHECK(s_status_stops == 1);
    const int sets = s_status_sets;
    Set_Current(&PIXEL);  // Others connect by themselves later, which is no news for the screen
    Tell(BLUETOOTH_CONNECTED);
    CHECK(s_status_sets == sets && s_status_stops == 1);
}

static void A_failure_is_told_but_not_an_old_one() {
    const ui_headphones_t sony = Row(SONY);
    ui_event_headphones_connect(&sony);
    Tell(BLUETOOTH_READY);
    Set_Current(&SONY);
    Tell(BLUETOOTH_CONNECTING);
    Set_Current(nullptr);
    Tell(BLUETOOTH_READY, BLUETOOTH_NOT_FOUND);
    CHECK(s_status == UI_HEADPHONES_NOT_FOUND && s_name == "WH-1000XM4" && s_status_stops == 0);
    Tell(BLUETOOTH_READY, BLUETOOTH_NOT_FOUND);  // Something else changed
    CHECK(s_status == UI_HEADPHONES_NOT_FOUND && s_status_stops == 0);

    Asked();
    ui_event_headphones_retry();
    CHECK(Asked() == Texts{"connect 1"} && s_status == UI_HEADPHONES_CONNECTING);
    Tell(BLUETOOTH_READY, BLUETOOTH_NOT_FOUND);  // Still that of the first try
    CHECK(s_status == UI_HEADPHONES_CONNECTING);
    Tell(BLUETOOTH_READY);
    Tell(BLUETOOTH_READY, BLUETOOTH_NOT_PAIRED);  // So quick that it was never seen to connect
    CHECK(s_status == UI_HEADPHONES_NOT_PAIRED && s_status_stops == 0);

    ui_event_headphones_retry();
    Tell(BLUETOOTH_READY);
    Set_Current(&SONY);
    Tell(BLUETOOTH_CONNECTING);
    Set_Current(nullptr);
    Tell(BLUETOOTH_READY, BLUETOOTH_NO_MUSIC);
    CHECK(s_status == UI_HEADPHONES_NO_MUSIC && s_status_stops == 0);
}

static void They_connect_by_themselves_while_Retry_is_pressed() {
    const ui_headphones_t sony = Row(SONY);
    ui_event_headphones_connect(&sony);
    Tell(BLUETOOTH_READY);
    Tell(BLUETOOTH_READY, BLUETOOTH_NOT_FOUND);
    CHECK(s_status == UI_HEADPHONES_NOT_FOUND);
    Set_Current(&SONY);
    Tell(BLUETOOTH_CONNECTED, BLUETOOTH_NO_FAILURE, false, 70);
    ui_event_headphones_retry();  // Nothing changes any more, so nothing else would tell
    CHECK(s_status == UI_HEADPHONES_CONNECTED && s_battery == 70 && s_status_stops == 0);
}

static void Changing_to_other_headphones() {
    Set_Current(&SONY);
    s_devices_open = true;
    Tell(BLUETOOTH_CONNECTED);
    const ui_headphones_t pixel = s_known[1];
    ui_event_headphones_connect(&pixel);
    CHECK(Asked() == Texts{"connect 2"});
    Tell(BLUETOOTH_CONNECTED);  // Still the first ones
    CHECK(s_status == UI_HEADPHONES_CONNECTING && s_name == "Pixel Buds");
    Tell(BLUETOOTH_CONNECTING);  // The chip leaves them
    Set_Current(nullptr);
    Tell(BLUETOOTH_READY);
    CHECK(s_status == UI_HEADPHONES_CONNECTING && s_status_stops == 0);
    Set_Current(&PIXEL);
    Tell(BLUETOOTH_CONNECTING);
    Tell(BLUETOOTH_CONNECTED);
    CHECK(s_status == UI_HEADPHONES_CONNECTED && s_name == "Pixel Buds" && s_status_stops == 0);
}

static void Connected_ones_open_without_connecting_again() {
    Set_Current(&SONY);
    s_devices_open = true;
    Tell(BLUETOOTH_CONNECTED, BLUETOOTH_NO_FAILURE, false, 80);
    const ui_headphones_t sony = s_known[0];
    ui_event_headphones_connect(&sony);
    CHECK(Asked().empty());
    CHECK(s_status == UI_HEADPHONES_CONNECTED && s_battery == 80);
    Tell(BLUETOOTH_CONNECTED, BLUETOOTH_NO_FAILURE, false, 79);
    CHECK(s_battery == 79);

    ui_event_headphones_disconnect();
    CHECK(Asked() == Texts{"disconnect"});
    const int sets = s_status_sets;
    Tell(BLUETOOTH_CONNECTED);  // It takes a moment
    Set_Current(nullptr);
    Tell(BLUETOOTH_READY);
    CHECK(s_status_sets == sets && s_status_stops == 0);  // The screen went back by itself
}

static void The_status_ends_when_Bluetooth_does() {
    const ui_headphones_t sony = Row(SONY);
    for (const BluetoothState state : {BLUETOOTH_OFF, BLUETOOTH_STARTING, BLUETOOTH_BROKEN, BLUETOOTH_OTHER_FIRMWARE}) {
        s_status_stops = 0;
        ui_event_headphones_connect(&sony);
        Tell(BLUETOOTH_READY);
        CHECK(s_status_stops == 0);
        Tell(state);
        CHECK(s_status_stops == 1);
        Tell(state);
        CHECK(s_status_stops == 1);  // Once
    }
}

static void Forgetting_asks_first() {
    const ui_headphones_t pixel = Row(PIXEL);
    ui_event_headphones_forget(&pixel);
    CHECK(s_title == "Forget headphones?" && s_text == "You will have to pair\nPixel Buds again." && s_confirm == "Forget");
    HeadphonesList_Answer({s_questions + 7, true});  // Somebody else's
    CHECK(Asked().empty());
    HeadphonesList_Answer({s_questions, false});
    CHECK(Asked().empty());
    HeadphonesList_Answer({s_questions, true});  // Each question is answered once
    CHECK(Asked().empty());

    ui_event_headphones_forget(&pixel);
    s_devices.erase(s_devices.begin());  // Whatever has changed since, it is about the same ones
    HeadphonesList_Answer({s_questions, true});
    CHECK(Asked() == Texts{"forget 2"});
}

#define RUN(test)       \
    do {                \
        puts(#test);    \
        Start_Test();   \
        test();         \
    } while (0)

int main() {
    RUN(Everything_is_hidden_without_a_chip);
    RUN(The_list_has_the_paired_ones_and_the_battery);
    RUN(Only_what_this_scan_found_is_shown);
    RUN(Connecting_is_followed_until_it_works);
    RUN(A_failure_is_told_but_not_an_old_one);
    RUN(They_connect_by_themselves_while_Retry_is_pressed);
    RUN(Changing_to_other_headphones);
    RUN(Connected_ones_open_without_connecting_again);
    RUN(The_status_ends_when_Bluetooth_does);
    RUN(Forgetting_asks_first);
    printf(s_failures == 0 ? "All passed\n" : "%d failed\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
