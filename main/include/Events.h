/**
 * Events: how services tell the rest of the app that something changed, and how screens ask
 * services to do something. "Adding a service" in docs/feature-design.md shows how to use them.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <bitset>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <initializer_list>

enum EventType : uint8_t {
    EVENT_BATTERY,  // Event::battery, every few seconds
    EVENT_CLOCK,    // Event::clock, every second, once the time can be trusted. See ClockService.h
    EVENT_CLOCK_CHANGE,  // Event::clock_change, right after EVENT_CLOCK when the time jumped, or the minute or day changed
    EVENT_SETTING,  // Event::setting, when it has changed. See Settings.h
    EVENT_SCREEN,   // Event::screen, when it dims, turns off or wakes. See DisplayService.h
    EVENT_LIBRARY,  // Event::library, while songs are found, and when a scan starts or ends. See LibraryService.h
    EVENT_MESSAGE,  // A message is waiting to be shown. Only for the UI task: use Messages.h to show one
    EVENT_ANSWER,   // Event::answer, when the user answered a question. See Messages.h
    EVENT_BUTTON,   // Event::button, when a button was pressed. See InputService.h
    EVENT_AUDIO,    // Something must play or stop. Only for the audio task: use AudioService.h to play sound
    EVENT_STORAGE,  // Event::storage, some time after EVENT_MEASURE_STORAGE
    EVENT_MEASURE_STORAGE,  // Asks SystemService how full the SD card and the internal storage are
    EVENT_FACTORY_RESET,    // Asks SystemService to erase everything. It asks the user first
    EVENT_WIFI,       // Event::wifi, when joining a network makes progress or the connection changes. See WifiService.h
    EVENT_WIFI_LIST,  // Event::wifi_list, when Wifi_Networks changed, or a scan starts or ends
    EVENT_WIFI_WORK,  // Event::wifi_work. Only for the Wi-Fi service
    EVENT_RADIO,      // Event::radio, when web radio starts, stops or changes station, and when its names or list change
    EVENT_COVER,       // A cover was loaded, or may have changed: ask again. See CoverService.h
    EVENT_COVER_WORK,  // Only for the cover service
    EVENT_UPLOAD,     // Event::upload, when uploads are turned on or off and while a file arrives. See UploadService.h
    EVENT_UPLOAD_WORK,  // No payload. Only for the upload service
    EVENT_SETUP,      // Event::setup, while Wi-Fi is set up from a phone. See SetupService.h
    EVENT_LOW_BATTERY,  // Event::low_battery, when the user must be told that the battery is low. See PowerService.h
    EVENT_PLAYER,       // Event::player, when the music player changes, and every second while it plays. See PlayerService.h
    EVENT_PLAYER_WORK,  // No payload. Only for the player service
    EVENT_ALARM,        // Event::alarm, when an alarm or the timer starts or stops ringing, and when Alarm_List changes
    EVENT_TIMER,        // Event::timer, when the timer changes, and every second while it runs. See AlarmService.h
    EVENT_ALARM_WORK,   // No payload. Only for the alarm service
    EVENT_TODO,       // The to-do list changed: Todo_Get has the new one. See TodoService.h
    EVENT_MOOD,       // What is remembered about moods changed. See MoodService.h
    EVENT_MAILBOX,    // The messages of the device changed, or the colours are unlocked now. See MailboxService.h
    EVENT_BLUETOOTH,       // Event::bluetooth, when headphones connect or anything else about them changes. See BluetoothService.h
    EVENT_BLUETOOTH_WORK,  // No payload. Only for the Bluetooth service
    EVENT_TYPE_COUNT
};

class Setting;

enum ScreenState : uint8_t { SCREEN_ACTIVE, SCREEN_DIMMED, SCREEN_OFF };

constexpr int BATTERY_UNKNOWN = -1;

struct BatteryState {
    float volts;  // Averaged over about a minute. While percent is BATTERY_UNKNOWN, ignore it: it may be near zero
    int percent;  // Rough, 0 to 100. BATTERY_UNKNOWN if the voltage makes no sense, such as with the switch off
};

struct ClockChange {
    bool jumped;  // The time was set. Also true the first time
    bool minute;  // Of local time, as is the day. If the day changed, so did the minute
    bool day;
};

enum RadioState : uint8_t { RADIO_STOPPED, RADIO_CONNECTING, RADIO_PLAYING, RADIO_FAILED };
enum RadioFailure : uint8_t { RADIO_UNAVAILABLE, RADIO_NO_WIFI };

struct RadioEvent {
    RadioState state;
    RadioFailure failure;  // Only if the state is RADIO_FAILED
    uint8_t station;       // In Radio_Stations. See RadioService.h
};

enum CardState : uint8_t {
    STORAGE_CARD_READY,
    STORAGE_CARD_NONE,
    STORAGE_CARD_UNREADABLE,  // Not FAT32, or damaged
    STORAGE_CARD_UNKNOWN,     // A fault on our side
};

enum PlayerState : uint8_t { PLAYER_STOPPED, PLAYER_PAUSED, PLAYER_PLAYING };
enum RepeatMode : uint8_t { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE };

struct PlayerEvent {
    PlayerState state;
    RepeatMode repeat;
    bool shuffle;
    uint32_t song;      // In the library, or 0 if there is none
    uint32_t position;  // Seconds into the song
    uint32_t seconds;   // The song's length, 0 if unknown
    CardState card;     // The music's SD card, as the player last saw it
    uint32_t playlist;  // The one of Library_Playlists that was chosen to play. It means something only with a song
    bool operator==(const PlayerEvent&) const = default;
};

struct AlarmEvent {
    bool alarm;      // An alarm is ringing
    bool timer;      // The timer is ringing
    uint8_t hour;    // Of the alarm that started ringing last, local time
    uint8_t minute;
    uint32_t list;   // A new number each time Alarm_List changes
    bool operator==(const AlarmEvent&) const = default;
};

enum TimerState : uint8_t {
    TIMER_IDLE,
    TIMER_RUNNING,
    TIMER_PAUSED,
    TIMER_RINGING,
    TIMER_FINISHED,  // It rang, and is offered again for a while. See TIMER_OFFERED_FOR
};

// What the timer does at its end. The last two make it a sleep timer, which fades the music out before and never rings
enum TimerEnd : uint8_t {
    TIMER_RINGS,
    TIMER_STOPS_MUSIC,
    TIMER_STOPS_AFTER_SONG,  // It has no time of its own, but that of the song that plays
};

struct TimerEvent {
    TimerState state;
    uint32_t seconds;  // How long it was set to, or the song is, 0 if unknown. Stays after it rang, to start it again
    uint32_t left;     // Seconds, rounded up
    TimerEnd end;
    bool operator==(const TimerEvent&) const = default;
};

struct LibraryState {
    bool scanning;
    uint32_t songs;  // How many there are now
};

struct MessageAnswer {
    uint32_t question;  // The number that Message_Ask returned
    bool confirmed;
};

enum Button : uint8_t { BUTTON_BOOT, BUTTON_COUNT };
enum PressKind : uint8_t { PRESS_SINGLE, PRESS_DOUBLE, PRESS_LONG, PRESS_KIND_COUNT };

struct ButtonPress {
    Button button;
    PressKind kind;
    bool ringing;  // An alarm or the timer was ringing when it was pressed. Then it only ends that, see AlarmService.h
};

struct StorageState {
    CardState card;
    uint32_t card_used_kb, card_free_kb;  // Only if it is STORAGE_CARD_READY
    bool internal_ready;
    uint32_t internal_used_kb, internal_free_kb;  // Only if it is ready
};

enum WifiState : uint8_t { WIFI_DISCONNECTED, WIFI_CONNECTING, WIFI_CONNECTED, WIFI_FAILED };
enum WifiFailure : uint8_t { WIFI_WRONG_PASSWORD, WIFI_NOT_FOUND, WIFI_NO_INTERNET };

struct WifiStatus {
    WifiState state;
    WifiFailure failure;  // Only if the state is WIFI_FAILED
    bool asked : 1;       // The user is joining this network. False if the device reconnects by itself
    bool hotspot : 1;     // The device's own network is on, so it is not on another. See Wifi_OfferHotspot
    bool joined : 1;      // While WIFI_CONNECTING after Wifi_OpenSetup: it worked, and the hotspot ends within seconds
    char name[33];        // Empty if disconnected
    bool operator==(const WifiStatus&) const = default;
};

struct WifiList {
    bool scanning;
};

struct WifiWork {
    enum : uint8_t { REQUEST, SCANNED, LINKED, ADDRESSED, UNLINKED, CHECKED } type;
    uint8_t detail;  // SCANNED: 1 if it worked. UNLINKED: the reason. CHECKED: 1 if there is internet
    uint32_t check;  // CHECKED: which one
};

enum UploadState : uint8_t { UPLOAD_OFF, UPLOAD_STARTING, UPLOAD_ON, UPLOAD_SERVER_FAILED };

struct UploadStatus {
    UploadState state;
    bool receiving;     // A file is arriving
    uint32_t received;  // Bytes of that file, or of the last one
    uint32_t size;      // Of that file
    uint32_t files;     // Added since uploads were turned on
};

enum SetupState : uint8_t {
    SETUP_OFF,       // Also after a while without use
    SETUP_STARTING,
    SETUP_WAITING,   // For a phone to join the device's own network
    SETUP_PHONE,     // One did, and somebody chooses a network on it
    SETUP_JOINING,   // The network that was chosen
    SETUP_FAILED,    // Why is in SetupStatus::failure. The phone can try again
    SETUP_JOINED,    // Done, and off. EVENT_WIFI tells whether there is internet
    SETUP_BROKEN,    // It could not start, and is off
};

struct SetupStatus {
    SetupState state;
    WifiFailure failure;  // Only if the state is SETUP_FAILED
    bool operator==(const SetupStatus&) const = default;
};

enum BluetoothState : uint8_t {
    BLUETOOTH_MISSING,   // This board has no Bluetooth chip, or it was not looked for yet. Then nothing shows Bluetooth
    BLUETOOTH_OFF,
    BLUETOOTH_STARTING,
    BLUETOOTH_READY,     // No headphones are connected
    BLUETOOTH_CONNECTING,
    BLUETOOTH_CONNECTED,  // The sound goes to them
    BLUETOOTH_BROKEN,     // The chip does not answer any more. It is tried again now and then
    BLUETOOTH_OTHER_FIRMWARE,  // The chip's firmware does not fit this one, so it must be updated
};

enum BluetoothFailure : uint8_t {
    BLUETOOTH_NO_FAILURE,
    BLUETOOTH_NOT_FOUND,   // The headphones did not answer: off, too far away, or connected to something else
    BLUETOOTH_NOT_PAIRED,  // They refused
    BLUETOOTH_NO_MUSIC,    // They answered, but do not take music
};

struct BluetoothStatus {
    BluetoothState state;
    BluetoothFailure failure;  // Why the last Bluetooth_Connect failed. Until the next one or a scan
    bool scanning;
    int8_t battery;            // Of the connected headphones, in percent. BATTERY_UNKNOWN if they do not tell
    uint32_t list;             // A new number each time that Bluetooth_List changes
    bool operator==(const BluetoothStatus&) const = default;
};

struct LowBattery {
    uint32_t number;     // A new one each time, so that the screen shows each warning once
    uint8_t percent;
    bool shutting_down;  // The device is saving and about to sleep. Otherwise it is a warning
};

// Events are copied into every inbox, so keep payloads small and free of pointers to data that can go away. For anything
// big, such as a song title, publish that it changed and let the service hand out a copy.
struct Event {
    EventType type;
    union {
        BatteryState battery;
        LibraryState library;
        struct tm clock;  // Local time
        ClockChange clock_change;
        const Setting* setting;  // Which one. Its Get has the new value
        ScreenState screen;
        MessageAnswer answer;
        ButtonPress button;
        StorageState storage;
        WifiStatus wifi;
        WifiList wifi_list;
        WifiWork wifi_work;
        RadioEvent radio;
        UploadStatus upload;
        SetupStatus setup;
        LowBattery low_battery;
        PlayerEvent player;
        AlarmEvent alarm;
        TimerEvent timer;
        BluetoothStatus bluetooth;
    };
};
// Every inbox holds many events, in internal memory, and the newest of each type is kept there too. So with 4 bytes more in
// this one, there would be about 1 KB less for everything else
static_assert(sizeof(WifiStatus) <= sizeof(struct tm), "The time must stay the biggest payload");

// Sends the event to every inbox that asked for its type. Never waits for a receiver.
// Safe from any task, but not from an interrupt or the constructor of a global variable.
void Events_Publish(const Event& event);

// Copies the newest event of this type, for example to fill in a screen that just opened.
// False if there has not been one yet. Safe from any task.
bool Events_Latest(EventType type, Event* event);

constexpr uint32_t EVENT_WAIT_FOREVER = UINT32_MAX;

// Holds the events one task has yet to handle. Make it a static variable, in a file or in a
// function, and call Receive from that task only. If the task falls behind, the oldest events are
// dropped to make room.
class EventInbox {
    public:
        static constexpr size_t CAPACITY = 16;

        EventInbox(const char* name, std::initializer_list<EventType> types);
        ~EventInbox();
        EventInbox(const EventInbox&) = delete;
        EventInbox& operator=(const EventInbox&) = delete;

        // Takes the oldest event, waiting up to wait_ms for one. False if none came.
        bool Receive(Event* event, uint32_t wait_ms);

    private:
        friend void Events_Publish(const Event& event);
        void Push(const Event& event);

        const char* const name;
        std::bitset<EVENT_TYPE_COUNT> types;
        std::condition_variable arrived;
        Event queue[CAPACITY];
        size_t first = 0;
        size_t count = 0;
        size_t dropped = 0;
        EventInbox* next = nullptr;
};
