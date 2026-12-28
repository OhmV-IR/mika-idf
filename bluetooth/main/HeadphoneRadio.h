/**
 * What ChipLogic needs from Bluetooth, so that tests/ can pretend to be headphones. Radio.cpp is the real one.
 */
#pragma once
#include <cstdint>
#include <string>

#include "BluetoothLink.h"

struct HeadphoneEvent {
    enum Type : uint8_t {
        FOUND,         // A scan found headphones: address, name (may be empty), value is the strength in dBm
        SCAN_ENDED,    // By itself, or after Scan(false)
        NAMED,         // The name of the headphones was told
        CONNECTED,     // Music can be sent. Also when the headphones did it
        DISCONNECTED,  // Or connecting failed. value: 1 if they did not answer at all
        PAIR_FAILED,
        HAS_VOLUME,    // The headphones have a volume of their own
        VOLUME,        // It was changed on the headphones. value: 0 to 127
        BUTTON,        // value: a LinkButtonType
        SOUND_ON,      // The headphones take sound now
        SOUND_OFF,     // They stopped, or would not start
    } type = SCAN_ENDED;
    BluetoothAddress address = {};
    int value = 0;
    std::string name;
};

// None of these wait. What comes of them is told in a HeadphoneEvent. All are for one task
class HeadphoneRadio {
    public:
        virtual void Scan(bool on) = 0;

        // Also pairs, if they are not paired yet. Never call it between Disconnect and its DISCONNECTED: the library then
        // forgets to answer, and ignores every later Connect too
        virtual void Connect(const BluetoothAddress& address) = 0;
        // DISCONNECTED may take 15 seconds, if they are out of range. While they are still connecting, the library ignores
        // this, and either DISCONNECTED or CONNECTED comes
        virtual void Disconnect(const BluetoothAddress& address) = 0;
        virtual void Forget(const BluetoothAddress& address) = 0;

        virtual void SetVolume(uint8_t volume) = 0;
        virtual void SetSound(bool on) = 0;

        // The library does not answer any more. The real one restarts the whole chip, so this does not return
        virtual void Restart() = 0;

    protected:
        ~HeadphoneRadio() = default;
};
