#include "BluetoothService.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>
#include <utility>

#include "AlarmService.h"
#include "AudioService.h"
#include "BluetoothDriver.h"
#include "BluetoothLogic.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "Services.h"
#include "Settings.h"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

static constexpr uint32_t READ_WAIT_MS = 20;      // So that is how long a command waits at most
static constexpr uint32_t PAUSED_WAIT_MS = 100;   // While the chip is off, and something is still to come
static constexpr auto FORGET_WITHIN = 10s;
// When headphones disconnect, how long the music has to pause until it is stopped
static constexpr auto PAUSE_WITHIN = 2s;
static constexpr auto PAUSE_CHECK_EVERY = 20ms;

static EventInbox s_inbox("Bluetooth", {EVENT_BLUETOOTH_WORK, EVENT_SETTING});

// Held while using the ones below. Never held during any work
static std::mutex s_mutex;
static BluetoothLogic s_logic;
static BluetoothStatus s_status = {BLUETOOTH_MISSING, BLUETOOTH_NO_FAILURE, false, BATTERY_UNKNOWN, 0};
static std::condition_variable s_forgotten;

static std::atomic<bool> s_started = false;

// ---- What happens on the headphones. Only for the task ----

// The same as a double press of the button on the device, which goes on with the radio if that is what was paused
static void Press(LinkButtonType button) {
#if FEATURE_RINGING
    Event event;
    if (Events_Latest(EVENT_ALARM, &event) && (event.alarm.alarm || event.alarm.timer)) {
        Ringing_Snooze();  // As with the button of the device, which then only does that
        return;
    }
#endif
#if CONFIG_MIKA_MUSIC
    const RadioState radio = Radio_Status().state;
    const bool radio_plays = radio == RADIO_PLAYING || radio == RADIO_CONNECTING;
#endif
    switch (button) {
        case LINK_BUTTON_PLAY:  // Many headphones do not know whether something plays, and send this for both
            Player_ToggleAll();
            break;
        case LINK_BUTTON_PAUSE:  // Also when they are taken off, so it never starts anything
            Player_PauseAll();
            break;
        case LINK_BUTTON_NEXT:
#if CONFIG_MIKA_MUSIC
            radio_plays ? Radio_Next() : Player_Next();
#else
            Radio_Next();
#endif
            break;
        case LINK_BUTTON_PREVIOUS:
#if CONFIG_MIKA_MUSIC
            radio_plays ? Radio_Previous() : Player_Previous();
#else
            Radio_Previous();
#endif
            break;
    }
}

// Before the sound goes back to the speaker, so that the music does not suddenly blare out of it
static void Pause_Music() {
    Player_PauseAll();
    const Clock::time_point start = Clock::now();
    do {
        std::this_thread::sleep_for(PAUSE_CHECK_EVERY);
        if (Clock::now() - start > PAUSE_WITHIN) {
            printf("Bluetooth: the music did not pause, so it is stopped\n");
            Audio_Stop();
            break;
        }
    } while (Audio_PlaysOnHeadphones());
}

static void Move_Sound(AudioHeadphones headphones) {
    static AudioHeadphones s_now = AUDIO_NO_HEADPHONES;
    if (headphones == s_now) {
        return;
    }
    if (headphones == AUDIO_NO_HEADPHONES) {
        Pause_Music();
    }
    s_now = headphones;
    Audio_SetHeadphones(headphones);
}

// ---- The task ----

// Gets what the chip says, waiting a little for it
static void Listen(LinkReader& reader) {
    uint8_t bytes[128];
    const size_t count = BluetoothDriver_Read(bytes, sizeof(bytes), READ_WAIT_MS);
    const Clock::time_point now = Clock::now();
    std::lock_guard<std::mutex> lock(s_mutex);
    for (size_t i = 0; i < count; i++) {
        const std::optional<LinkMessage> message = reader.Add(bytes[i]);
        if (message.has_value()) {
            s_logic.Received(*message, now);
        } else if (reader.OtherVersion() != 0) {
            s_logic.OtherVersion();
        }
    }
}

static void Bluetooth_Run() {
    LinkReader reader;
    bool powered = false;
    BluetoothStatus told = s_status;
    BluetoothDriver_Turn(false);  // It may still be on from before Mika restarted
    while (true) {
        const BluetoothLogic::Wish wish = {SETTING_BLUETOOTH.Get(), Audio_PlaysOnHeadphones(), Audio_HeadphonesVolume()};
        std::vector<LinkMessage> messages;
        BluetoothStatus status = {};
        std::vector<LinkButtonType> buttons;
        std::optional<int> volume;
        AudioHeadphones headphones = AUDIO_NO_HEADPHONES;
        bool power = false;
        bool resting = false;
        bool forgetting = false;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            messages = s_logic.Update(wish, Clock::now());
            status = s_status = s_logic.Status();
            buttons = s_logic.TakeButtons();
            volume = s_logic.TakeVolume();
            power = s_logic.Power();
            resting = s_logic.Resting();
            forgetting = s_logic.Forgetting();
            if (status.state == BLUETOOTH_CONNECTED) {
                headphones = s_logic.OwnVolume() ? AUDIO_HEADPHONES_WITH_VOLUME : AUDIO_HEADPHONES;
            }
        }
        if (!forgetting) {
            s_forgotten.notify_all();
        }
        if (power != powered) {
            powered = power;
            reader = {};
            BluetoothDriver_Turn(power);  // If it fails, the chip does not answer, which is noticed
        }
        std::vector<uint8_t> bytes;
        for (const LinkMessage& message : messages) {
            Link_Write(message, bytes);
        }
        if (powered && !bytes.empty()) {
            BluetoothDriver_Write(bytes.data(), bytes.size());
        }
        Move_Sound(headphones);
        if (status != told) {
            told = status;
            Event event = {EVENT_BLUETOOTH, {}};
            event.bluetooth = status;
            Events_Publish(event);
        }
        if (volume.has_value()) {
            SETTING_HEADPHONES_VOLUME.Set(*volume);
        }
        for (const LinkButtonType button : buttons) {
            Press(button);
        }

        Event event;
        if (powered) {
            Listen(reader);
            while (s_inbox.Receive(&event, 0)) {
                // It only means that something may have changed
            }
        } else {
            s_inbox.Receive(&event, resting && !forgetting ? EVENT_WAIT_FOREVER : PAUSED_WAIT_MS);
        }
    }
}

// ---- For the other tasks ----

static void Ask(LinkCommandType type, const BluetoothAddress& address = {}, uint8_t value = 0) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_logic.Ask(type, address, value);
}

BluetoothStatus Bluetooth_Status() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_status;
}

std::vector<BluetoothHeadphones> Bluetooth_List() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_logic.List();
}

LinkStatus Bluetooth_Chip() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_logic.Chip();
}

void Bluetooth_Scan(bool on) {
    Ask(LINK_SCAN, {}, on ? 1 : 0);
}

void Bluetooth_Connect(const std::array<uint8_t, 6>& address) {
    Ask(LINK_CONNECT, address);
}

void Bluetooth_Disconnect() {
    Ask(LINK_DISCONNECT);
}

void Bluetooth_Forget(const std::array<uint8_t, 6>& address) {
    Ask(LINK_FORGET, address);
}

bool Bluetooth_ForgetAll() {
    std::unique_lock<std::mutex> lock(s_mutex);
    if (!s_started || s_status.state == BLUETOOTH_MISSING) {
        return true;
    }
    s_logic.ForgetAll();
    Events_Publish({EVENT_BLUETOOTH_WORK, {}});
    return s_forgotten.wait_for(lock, FORGET_WITHIN, [] { return !s_logic.Forgetting(); }) &&
           s_status.state != BLUETOOTH_BROKEN && s_status.state != BLUETOOTH_OTHER_FIRMWARE;
}

bool Bluetooth_Start() {
    s_started = Service_StartTaskInPsram("Bluetooth", Bluetooth_Run, 6144);
    return s_started;
}
