// Tests for Bluetooth headphones on Mika's side: its logic together with the logic of the chip itself, over wires that lose
// bytes and with restarts, and the service with a pretend player. See CMakeLists.txt for how to run them.
#include "AlarmService.h"
#include "AudioService.h"
#include "BluetoothDriver.h"
#include "BluetoothLogic.h"
#include "BluetoothService.h"
#include "ChipLogic.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static constexpr BluetoothAddress RED = {0x11, 0, 0, 0, 0, 1};
static constexpr BluetoothAddress BLUE = {0x22, 0, 0, 0, 0, 2};

// ---- A pretend chip: its real logic, with headphones that do what the test says ----

class PretendRadio : public HeadphoneRadio {
    public:
        // Headphones that are on answer at once, except while `slow`
        void Scan(bool on) override {
            if (on) {
                events.push_back({HeadphoneEvent::FOUND, BLUE, -60, "Blue"});
                events.push_back({HeadphoneEvent::FOUND, RED, -40, "Red"});
            }
        }
        void Connect(const BluetoothAddress& address) override {
            connects++;
            if (slow) {
                return;
            }
            if (address != on) {
                events.push_back({HeadphoneEvent::DISCONNECTED, address, 1, ""});
            } else {
                Joined(address);
            }
        }
        void Disconnect(const BluetoothAddress& address) override {
            events.push_back({HeadphoneEvent::DISCONNECTED, address, 0, ""});
        }
        void Forget(const BluetoothAddress&) override {}
        void SetVolume(uint8_t new_volume) override {
            volume = new_volume;
            volumes.push_back(new_volume);
        }
        void Restart() override { restarts++; }
        void SetSound(bool sound_on) override {
            sound = sound_on;
            events.push_back({sound_on ? HeadphoneEvent::SOUND_ON : HeadphoneEvent::SOUND_OFF, on, 0, ""});
        }

        void Joined(const BluetoothAddress& address) {
            events.push_back({HeadphoneEvent::CONNECTED, address, 0, ""});
            if (has_volume) {
                events.push_back({HeadphoneEvent::HAS_VOLUME, address, 0, ""});
            }
        }

        BluetoothAddress on = RED;  // The headphones that are turned on
        bool slow = false;
        bool has_volume = true;
        int volume = -1;
        std::vector<int> volumes;  // All that were asked for
        int restarts = 0;
        bool sound = false;
        int connects = 0;
        std::vector<HeadphoneEvent> events;
};

// Both ends of the wires, in bytes
class PretendChip {
    public:
        using Time = ChipLogic::Time;

        void Turn(bool turned_on, Time now) {
            on = turned_on;
            starts_at = now + 1500ms;
            logic.reset();
            radio.events.clear();
            radio.sound = false;
            to_mika.clear();
        }
        void From_Mika(const std::vector<uint8_t>& bytes, Time now) {
            for (const uint8_t byte : bytes) {
                const std::optional<LinkMessage> message = reader.Add(Damage(byte));
                if (message && logic) {
                    logic->Received(*message, now);
                }
            }
        }
        std::vector<uint8_t> To_Mika(Time now) {
            if (on && works && !logic && now >= starts_at) {
                logic = std::make_unique<ChipLogic>(radio, saved, ++boot,
                                                    [this](const std::vector<PairedDevice>& devices) { saved = devices; }, now);
            }
            if (!logic || hangs) {
                return {};
            }
            for (const HeadphoneEvent& event : std::exchange(radio.events, {})) {
                logic->Happened(event, now);
            }
            std::vector<uint8_t> bytes;
            for (LinkMessage& message : logic->Update(now)) {
                Link_Write(message, bytes);
            }
            for (uint8_t& byte : bytes) {
                byte = Damage(byte);
            }
            return bytes;
        }
        void Restart(Time now) {  // By itself, as after a crash
            const bool was_on = on;
            Turn(was_on, now);
        }

        PretendRadio radio;
        std::vector<PairedDevice> saved;
        bool on = false;
        bool works = true;   // There is a chip at all
        bool hangs = false;
        int damaged_per_1000 = 0;

    private:
        uint8_t Damage(uint8_t byte) {
            return random() % 1000 < static_cast<unsigned>(damaged_per_1000) ? static_cast<uint8_t>(random()) : byte;
        }

        std::unique_ptr<ChipLogic> logic;
        LinkReader reader;
        Time starts_at = {};
        uint8_t boot = 0;
        std::vector<uint8_t> to_mika;
        std::mt19937 random{1};
};

// ---- The two logics together, in pretend time ----

class Both {
    public:
        void Wait(BluetoothLogic::Duration time) {
            for (const BluetoothLogic::Time end = now + time; now < end; now += 20ms) {
                std::vector<uint8_t> bytes;
                for (const LinkMessage& message : mika.Update(wish, now)) {
                    Link_Write(message, bytes);
                }
                // Here, as the service does: one that was turned since is not in the wish of the next Update
                const std::optional<int> volume = mika.TakeVolume();
                if (volume) {
                    wish.volume = *volume;
                }
                if (mika.Power() != power) {
                    power = mika.Power();
                    turns += power ? 1 : 0;
                    chip.Turn(power, now);
                    reader = {};
                }
                if (power) {
                    chip.From_Mika(bytes, now);
                    for (const uint8_t byte : chip.To_Mika(now)) {
                        const std::optional<LinkMessage> message = reader.Add(byte);
                        if (message) {
                            mika.Received(*message, now);
                        }
                    }
                }
                for (const LinkButtonType button : mika.TakeButtons()) {
                    buttons.push_back(button);
                }
            }
        }
        BluetoothState State() const { return mika.Status().state; }

        BluetoothLogic mika;
        PretendChip chip;
        BluetoothLogic::Wish wish = {true, false, 40};
        BluetoothLogic::Time now = BluetoothLogic::Time(1000s);
        std::vector<LinkButtonType> buttons;
        int turns = 0;

    private:
        LinkReader reader;
        bool power = false;
};

static void Test_No_Chip() {
    printf("A board without the chip\n");
    Both both;
    both.chip.works = false;
    both.wish.on = false;
    both.Wait(5s);
    CHECK(both.State() == BLUETOOTH_MISSING);
    both.Wait(60s);
    CHECK(both.State() == BLUETOOTH_MISSING);
    CHECK(both.mika.Resting() && !both.mika.Power());
    CHECK(both.turns == 2);
    both.wish.on = true;  // Somebody types "bt on"
    both.Wait(60s);
    CHECK(both.State() == BLUETOOTH_MISSING && !both.mika.Power());
    CHECK(both.turns == 4);
    both.mika.ForgetAll();
    both.Wait(1s);
    CHECK(!both.mika.Forgetting());
}

static void Test_Off_And_On() {
    printf("The chip is off while Bluetooth is off, but known\n");
    Both both;
    both.wish.on = false;
    both.Wait(3s);
    CHECK(both.State() == BLUETOOTH_OFF);
    CHECK(!both.chip.on && both.mika.Resting());
    both.wish.on = true;
    both.Wait(1s);
    CHECK(both.State() == BLUETOOTH_STARTING && both.chip.on);
    both.Wait(2s);
    CHECK(both.State() == BLUETOOTH_READY);

    printf("Pair and connect\n");
    both.mika.Ask(LINK_SCAN, {}, 1);
    both.Wait(200ms);
    CHECK(both.mika.Status().scanning);
    std::vector<BluetoothHeadphones> list = both.mika.List();
    CHECK(list.size() == 2 && list[0].name == "Red" && list[1].name == "Blue");  // The strongest first
    CHECK(!list[0].paired && list[0].found);
    const uint32_t number = both.mika.Status().list;
    both.Wait(3s);
    CHECK(both.mika.Status().list == number);
    both.mika.Ask(LINK_CONNECT, RED);
    both.Wait(300ms);
    CHECK(both.State() == BLUETOOTH_CONNECTED);
    CHECK(!both.mika.Status().scanning);
    CHECK(both.mika.Status().battery == BATTERY_UNKNOWN);
    list = both.mika.List();
    CHECK(list[0].address == RED && list[0].paired && list[0].current && !list[1].current);
    CHECK(both.mika.OwnVolume() && both.chip.radio.volume == 51);  // 40% of 127

    printf("Playing\n");
    both.wish.playing = true;
    both.Wait(60ms);
    CHECK(both.chip.radio.sound);
    both.Wait(10s);
    both.wish.playing = false;
    both.Wait(35s);
    CHECK(!both.chip.radio.sound);

    printf("Off: the headphones are told, and then the chip is off\n");
    both.wish.on = false;
    both.Wait(500ms);
    CHECK(both.State() == BLUETOOTH_OFF && !both.chip.on);
    CHECK(both.mika.List().empty());
    CHECK(both.chip.saved.size() == 1);
    both.wish.on = true;
    both.Wait(3s);
    CHECK(both.State() == BLUETOOTH_CONNECTED);  // By itself

    printf("Disconnect, forget\n");
    both.mika.Ask(LINK_DISCONNECT);
    both.Wait(60s);
    CHECK(both.State() == BLUETOOTH_READY);
    both.mika.Ask(LINK_FORGET, RED);
    both.Wait(1s);
    CHECK(both.chip.saved.empty());
    for (const BluetoothHeadphones& one : both.mika.List()) {
        CHECK(!one.paired);
    }
}

static void Test_Failure() {
    printf("Why it failed, until the next try\n");
    Both both;
    both.Wait(3s);
    both.mika.Ask(LINK_CONNECT, BLUE);
    both.Wait(1s);
    CHECK(both.State() == BLUETOOTH_READY && both.mika.Status().failure == BLUETOOTH_NOT_FOUND);
    both.Wait(30s);
    CHECK(both.mika.Status().failure == BLUETOOTH_NOT_FOUND);
    both.chip.radio.slow = true;
    both.mika.Ask(LINK_CONNECT, BLUE);
    CHECK(both.mika.Status().failure == BLUETOOTH_NO_FAILURE);
    both.Wait(1s);
    CHECK(both.State() == BLUETOOTH_CONNECTING && both.mika.Status().failure == BLUETOOTH_NO_FAILURE);
    both.Wait(30s);
    CHECK(both.State() == BLUETOOTH_READY && both.mika.Status().failure == BLUETOOTH_NO_MUSIC);
    both.mika.Ask(LINK_SCAN, {}, 1);
    CHECK(both.mika.Status().failure == BLUETOOTH_NO_FAILURE);
    both.Wait(2s);
    CHECK(both.mika.Status().failure == BLUETOOTH_NO_FAILURE);
}

static void Test_Volume() {
    printf("The volume follows the headphones, and Mika\n");
    Both both;
    both.chip.saved = {{RED, "Red"}};
    both.wish.volume = 30;
    both.Wait(4s);
    CHECK(both.State() == BLUETOOTH_CONNECTED && both.chip.radio.volume == 38);
    both.chip.radio.volumes.clear();
    for (int step = 0; step < 127; step++) {
        both.chip.radio.events.push_back({HeadphoneEvent::VOLUME, RED, step, ""});
        both.chip.radio.volume = step;
        both.Wait(100ms);
        CHECK(std::abs(both.wish.volume * 127 - step * 100) <= 64);
    }
    CHECK(both.chip.radio.volumes.empty());  // Mika does not answer with the old one, or a slightly different one
    for (int percent = 0; percent <= 100; percent++) {
        both.wish.volume = percent;
        both.Wait(20ms);
    }
    both.Wait(1s);
    CHECK(both.chip.radio.volume == 127);
    CHECK(both.wish.volume == 100);

    printf("Headphones without a volume of their own\n");
    Both second;
    second.chip.saved = {{RED, "Red"}};
    second.chip.radio.has_volume = false;
    second.Wait(4s);
    CHECK(second.State() == BLUETOOTH_CONNECTED && !second.mika.OwnVolume());
    CHECK(second.chip.radio.volume == -1);
}

static void Test_Restarts() {
    printf("The chip restarts by itself\n");
    Both both;
    both.chip.saved = {{RED, "Red"}};
    both.Wait(4s);
    CHECK(both.State() == BLUETOOTH_CONNECTED);
    const int turns = both.turns;
    both.chip.Restart(both.now);
    both.Wait(3s);
    CHECK(both.State() == BLUETOOTH_CONNECTED && both.turns == turns);
    CHECK(both.mika.List().size() == 1);

    printf("The chip hangs, so Mika restarts it\n");
    both.chip.hangs = true;
    both.Wait(5s);
    CHECK(both.State() == BLUETOOTH_STARTING);
    both.chip.hangs = false;
    both.Wait(3s);
    CHECK(both.State() == BLUETOOTH_CONNECTED && both.turns == turns + 1);

    printf("It breaks, and is tried again now and then\n");
    both.chip.works = false;
    both.chip.Restart(both.now);
    both.Wait(20s);
    CHECK(both.State() == BLUETOOTH_BROKEN && !both.chip.on);
    both.chip.works = true;
    both.Wait(63s);
    CHECK(both.State() == BLUETOOTH_CONNECTED);

    printf("Mika restarts, which turns the chip off too\n");
    both.mika = {};
    both.Wait(4s);
    CHECK(both.State() == BLUETOOTH_CONNECTED);
}

// The screens wait for an answer to what the user asked for
static void Test_Asking_During_A_Restart() {
    printf("The chip restarts by itself, and is asked something before it is back\n");
    Both both;
    both.chip.saved = {{BLUE, "Blue"}, {RED, "Red"}};
    both.chip.radio.on = {9};  // None of them
    both.Wait(70s);
    CHECK(both.State() == BLUETOOTH_READY);
    both.chip.Restart(both.now);
    both.Wait(100ms);
    both.chip.radio.on = RED;
    both.mika.Ask(LINK_CONNECT, RED);
    both.Wait(3s);
    CHECK(both.State() == BLUETOOTH_CONNECTED && both.mika.Chip().address == RED && both.turns == 1);

    both.chip.Restart(both.now);
    both.Wait(100ms);
    both.mika.Ask(LINK_FORGET, BLUE);
    both.mika.Ask(LINK_SCAN, {}, 1);
    both.Wait(3s);
    CHECK(both.mika.Status().scanning && both.chip.saved.size() == 1);
    both.mika.Ask(LINK_SCAN, {}, 0);
    both.Wait(200ms);
    CHECK(!both.mika.Status().scanning);
}

static void Test_Other_Firmware() {
    printf("The chip has firmware for another protocol\n");
    Both both;
    both.Wait(1s);
    both.mika.OtherVersion();
    both.Wait(100ms);
    CHECK(both.State() == BLUETOOTH_OTHER_FIRMWARE && !both.chip.on);
    both.Wait(300s);
    CHECK(both.State() == BLUETOOTH_OTHER_FIRMWARE);
    both.wish.on = false;
    both.Wait(100ms);
    CHECK(both.State() == BLUETOOTH_OFF);
    both.wish.on = true;  // After it was updated
    both.Wait(3s);
    CHECK(both.State() == BLUETOOTH_READY);
}

static void Test_Bad_Wires() {
    printf("Everything still works while one byte in fifty is damaged\n");
    Both both;
    both.chip.saved = {{RED, "Red"}};
    both.chip.damaged_per_1000 = 20;
    both.Wait(8s);
    CHECK(both.State() == BLUETOOTH_CONNECTED);
    int connected = 0;
    for (int round = 0; round < 50; round++) {
        both.mika.Ask(LINK_DISCONNECT);
        both.Wait(4s);
        CHECK(both.State() == BLUETOOTH_READY);
        both.mika.Ask(LINK_CONNECT, RED);
        both.Wait(4s);
        connected += both.State() == BLUETOOTH_CONNECTED ? 1 : 0;
        CHECK(both.mika.List().size() <= 1);
    }
    CHECK(connected >= 49);
    both.wish.volume = 90;
    both.Wait(5s);
    CHECK(both.chip.radio.volume == 114);
}

static void Test_Forget_All() {
    printf("The factory reset, with Bluetooth off and on\n");
    for (const bool on : {false, true}) {
        Both both;
        both.chip.saved = {{RED, "Red"}, {BLUE, "Blue"}};
        both.wish.on = on;
        both.Wait(5s);
        both.mika.ForgetAll();
        both.Wait(3s);
        CHECK(!both.mika.Forgetting());
        CHECK(both.chip.saved.empty());
        CHECK(both.State() == (on ? BLUETOOTH_READY : BLUETOOTH_OFF));
    }
    printf("If the chip does not answer, it ends too\n");
    Both both;
    both.wish.on = false;
    both.Wait(5s);
    both.chip.works = false;
    both.mika.ForgetAll();
    both.Wait(12s);
    CHECK(!both.mika.Forgetting());
    CHECK(both.State() != BLUETOOTH_READY);
}

static void Test_Buttons() {
    printf("Buttons\n");
    Both both;
    both.chip.saved = {{RED, "Red"}};
    both.Wait(4s);
    for (const LinkButtonType button : {LINK_BUTTON_PLAY, LINK_BUTTON_NEXT, LINK_BUTTON_NEXT, LINK_BUTTON_PREVIOUS}) {
        both.chip.radio.events.push_back({HeadphoneEvent::BUTTON, RED, button, ""});
    }
    both.Wait(100ms);
    CHECK((both.buttons ==
           std::vector<LinkButtonType>{LINK_BUTTON_PLAY, LINK_BUTTON_NEXT, LINK_BUTTON_NEXT, LINK_BUTTON_PREVIOUS}));
}

// ---- What the service needs ----

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}
bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack, unsigned priority) {
    return Service_StartTask(name, run, stack, priority);
}

static std::mutex s_wires;
static PretendChip s_chip;

bool BluetoothDriver_Turn(bool on) {
    std::lock_guard<std::mutex> lock(s_wires);
    s_chip.Turn(on, ChipLogic::Clock::now());
    return true;
}
size_t BluetoothDriver_Read(uint8_t* bytes, size_t most, uint32_t wait_ms) {
    static std::deque<uint8_t> s_waiting;
    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    std::lock_guard<std::mutex> lock(s_wires);
    for (const uint8_t byte : s_chip.To_Mika(ChipLogic::Clock::now())) {
        s_waiting.push_back(byte);
    }
    size_t count = 0;
    while (count < most && !s_waiting.empty()) {
        bytes[count++] = s_waiting.front();
        s_waiting.pop_front();
    }
    return count;
}
void BluetoothDriver_Write(const uint8_t* bytes, size_t count) {
    std::lock_guard<std::mutex> lock(s_wires);
    s_chip.From_Mika({bytes, bytes + count}, ChipLogic::Clock::now());
}

// The player, which takes a moment to pause, and the sound. Writes down what happens, in order
static std::mutex s_log_mutex;
static std::vector<std::string> s_log;
static std::atomic<bool> s_plays = false;
static std::atomic<bool> s_pauses = true;  // The player obeys
static std::atomic<RadioState> s_radio = RADIO_STOPPED;
static std::atomic<AudioHeadphones> s_headphones = AUDIO_NO_HEADPHONES;

static void Log(const std::string& what) {
    std::lock_guard<std::mutex> lock(s_log_mutex);
    s_log.push_back(what);
}
static std::vector<std::string> Take_Log() {
    std::lock_guard<std::mutex> lock(s_log_mutex);
    return std::exchange(s_log, {});
}

void Audio_SetHeadphones(AudioHeadphones headphones) {
    s_headphones = headphones;
    Log(headphones == AUDIO_NO_HEADPHONES ? (s_plays ? "speaker while playing" : "speaker") : "headphones");
}
bool Audio_PlaysOnHeadphones() { return s_plays && s_headphones != AUDIO_NO_HEADPHONES; }
int Audio_HeadphonesVolume() { return SETTING_HEADPHONES_VOLUME.Get(); }
void Audio_Stop() {
    s_plays = false;
    Log("stop");
}
void Player_PauseAll() {
    Log("pause");
    if (s_pauses) {
        std::thread([] {
            std::this_thread::sleep_for(100ms);
            s_plays = false;
        }).detach();
    }
}
void Player_ToggleAll() { Log("toggle"); }
void Player_Next() { Log("next song"); }
void Player_Previous() { Log("previous song"); }
void Radio_Next() { Log("next station"); }
void Radio_Previous() { Log("previous station"); }
RadioStatus Radio_Status() { return {s_radio, RADIO_NO_WIFI, 0, "", "", ""}; }
void Ringing_Snooze() { Log("snooze"); }

static bool Soon(const std::function<bool()>& condition, std::chrono::milliseconds most = 5s) {
    const auto end = std::chrono::steady_clock::now() + most;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(5ms);
    }
    return true;
}
static bool Soon_State(BluetoothState state) {
    return Soon([&] { return Bluetooth_Status().state == state; });
}
static void Happen(const HeadphoneEvent& event) {
    std::lock_guard<std::mutex> lock(s_wires);
    s_chip.radio.events.push_back(event);
}

static void Test_Service() {
    printf("The service: sound moves to the headphones, and pauses before it moves back\n");
    s_chip.saved = {{RED, "Red"}};
    static EventInbox s_inbox("Test", {EVENT_BLUETOOTH});
    CHECK(Bluetooth_Start());
    CHECK(Soon_State(BLUETOOTH_OFF));
    SETTING_BLUETOOTH.Set(true);
    CHECK(Soon_State(BLUETOOTH_CONNECTED));
    CHECK(Soon([] { return s_headphones == AUDIO_HEADPHONES_WITH_VOLUME; }));
    CHECK(Bluetooth_List().size() == 1);
    Event event;
    CHECK(s_inbox.Receive(&event, 1000) && event.bluetooth.state == BLUETOOTH_OFF);
    CHECK(Events_Latest(EVENT_BLUETOOTH, &event) && event.bluetooth.state == BLUETOOTH_CONNECTED);
    Take_Log();

    s_plays = true;
    CHECK(Soon([] {
        std::lock_guard<std::mutex> lock(s_wires);
        return s_chip.radio.sound;
    }));
    {
        std::lock_guard<std::mutex> lock(s_wires);
        s_chip.radio.on = {};  // Turned off
    }
    Happen({HeadphoneEvent::DISCONNECTED, RED, 0, ""});
    CHECK(Soon([] { return s_headphones == AUDIO_NO_HEADPHONES; }));
    CHECK(Take_Log() == (std::vector<std::string>{"pause", "speaker"}));

    printf("They come back\n");
    s_radio = RADIO_PLAYING;
    {
        std::lock_guard<std::mutex> lock(s_wires);
        s_chip.radio.on = RED;
        s_chip.radio.Joined(RED);
    }
    CHECK(Soon([] { return s_headphones == AUDIO_HEADPHONES_WITH_VOLUME; }));
    std::this_thread::sleep_for(800ms);
    Take_Log();

    printf("Buttons and volume\n");
    for (const int button : {LINK_BUTTON_PLAY, LINK_BUTTON_PAUSE, LINK_BUTTON_NEXT, LINK_BUTTON_PREVIOUS}) {
        Happen({HeadphoneEvent::BUTTON, RED, button, ""});
    }
    std::this_thread::sleep_for(200ms);
    CHECK(Take_Log() == (std::vector<std::string>{"toggle", "pause", "next station", "previous station"}));
    s_radio = RADIO_STOPPED;
    Happen({HeadphoneEvent::BUTTON, RED, LINK_BUTTON_NEXT, ""});
    std::this_thread::sleep_for(200ms);
    Event ringing = {EVENT_ALARM, {}};
    ringing.alarm = {true, false, 7, 0, 0};
    Events_Publish(ringing);
    Happen({HeadphoneEvent::BUTTON, RED, LINK_BUTTON_NEXT, ""});
    std::this_thread::sleep_for(200ms);
    CHECK(Take_Log() == (std::vector<std::string>{"next song", "snooze"}));
    const int speaker = SETTING_VOLUME.Get();
    {
        std::lock_guard<std::mutex> lock(s_wires);
        s_chip.radio.volumes.clear();
    }
    for (const int turned : {59, 67, 75, 127}) {
        Happen({HeadphoneEvent::VOLUME, RED, turned, ""});
        std::this_thread::sleep_for(200ms);
        CHECK(SETTING_HEADPHONES_VOLUME.Get() == (turned * 100 + 63) / 127);
    }
    {
        std::lock_guard<std::mutex> lock(s_wires);
        CHECK(s_chip.radio.volumes.empty());
    }
    CHECK(SETTING_VOLUME.Get() == speaker);

    printf("A player that does not pause is stopped, never moved while it plays\n");
    s_plays = true;
    s_pauses = false;
    SETTING_BLUETOOTH.Set(false);
    CHECK(Soon([] { return s_headphones == AUDIO_NO_HEADPHONES; }));
    CHECK(Take_Log() == (std::vector<std::string>{"pause", "stop", "speaker"}));
    CHECK(Soon_State(BLUETOOTH_OFF));

    printf("The factory reset\n");
    CHECK(Bluetooth_ForgetAll());
    std::lock_guard<std::mutex> lock(s_wires);
    CHECK(s_chip.saved.empty());
}

int main() {
    g_started = true;
    Test_No_Chip();
    Test_Off_And_On();
    Test_Failure();
    Test_Volume();
    Test_Restarts();
    Test_Asking_During_A_Restart();
    Test_Other_Firmware();
    Test_Bad_Wires();
    Test_Forget_All();
    Test_Buttons();
    Test_Service();
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's task never ends
}
