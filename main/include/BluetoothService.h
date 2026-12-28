/**
 * Bluetooth headphones, through the added chip on the header (see bluetooth/README.md). A board without that chip works as
 * before, and its state stays BLUETOOTH_MISSING.
 *
 *   SETTING_BLUETOOTH.Set(true);  // Turns the chip on. It connects to the last headphones by itself
 *   Bluetooth_Scan(true);
 *   ...
 *   case EVENT_BLUETOOTH:  // event.bluetooth has the state. When its list number is new, ask for Bluetooth_List again
 *       Bluetooth_Connect(headphones.address);  // Pairs first, if they are not paired
 *
 * While headphones are connected, all sound goes to them, except alarms and the timer. When they disconnect, the music
 * pauses, instead of going on from the speaker. The volume of the headphones is SETTING_HEADPHONES_VOLUME, which also follows
 * their own volume buttons. Their other buttons play, pause and skip.
 *
 * All functions are safe from any task, but not from an interrupt or the constructor of a global variable. All are quick
 * except Bluetooth_ForgetAll.
 */
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Events.h"

struct BluetoothHeadphones {
    std::array<uint8_t, 6> address;  // Tells them apart
    std::string name;                // Their address, if they have not told their name
    bool paired;
    bool found;      // By the last scan
    bool current;    // Connecting or connected
    int8_t strength;  // Of the signal, in dBm, if found
    bool operator==(const BluetoothHeadphones&) const = default;
};

bool Bluetooth_Start();

BluetoothStatus Bluetooth_Status();

// First the current ones, then the other paired ones, then those that were found, the strongest signal first
std::vector<BluetoothHeadphones> Bluetooth_List();

// Looks for headphones for about 30 seconds, or stops that. They must be in pairing mode to be found
void Bluetooth_Scan(bool on);

void Bluetooth_Connect(const std::array<uint8_t, 6>& address);

// They stay paired, but do not connect by themselves until Bluetooth is turned on again
void Bluetooth_Disconnect();

void Bluetooth_Forget(const std::array<uint8_t, 6>& address);

// For the factory reset: the chip forgets all headphones. Turns it on for that if needed, and waits until it is done, up to
// 10 seconds. False if it may not be done
bool Bluetooth_ForgetAll();
