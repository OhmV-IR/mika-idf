#include "UiTask.h"

#include <chrono>
#include <cstdio>
#include <vector>

#include "AlarmList.h"
#include "AlarmService.h"
#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "LibraryService.h"
#include "Messages.h"
#include "NowPlaying.h"
#include "Settings.h"
#include "StationList.h"
#include "TodoService.h"
#include "UploadService.h"
#include "UsbCommands.h"
#include "WifiService.h"

#include "esp_app_desc.h"
#include "ui.h"  // LVGL UI (main/ui)

// List every event the screens show
static EventInbox s_inbox("UI", {EVENT_ALARM, EVENT_ANSWER, EVENT_BATTERY, EVENT_BUTTON, EVENT_CLOCK,
                                 EVENT_CLOCK_CHANGE, EVENT_COVER, EVENT_LIBRARY, EVENT_MESSAGE, EVENT_PLAYER, EVENT_RADIO,
                                 EVENT_SETTING, EVENT_STORAGE, EVENT_TODO, EVENT_UPLOAD, EVENT_WIFI, EVENT_WIFI_LIST});

// The open question about forgetting a network. 0 if there is none
static uint32_t s_forget_question = 0;
static char s_forget_name[33];

// Only what the user chose to join. What the device does by itself is not news for WifiStatusScreen
static void Show_Wifi(const WifiStatus& wifi) {
    static const ui_wifi_state_t FAILURES[] = {UI_WIFI_WRONG_PASSWORD, UI_WIFI_NOT_FOUND, UI_WIFI_NO_INTERNET};
    if (!wifi.asked || wifi.state == WIFI_DISCONNECTED) {
        return;
    }
    const ui_wifi_state_t state = wifi.state == WIFI_CONNECTING  ? UI_WIFI_CONNECTING
                                  : wifi.state == WIFI_CONNECTED ? UI_WIFI_CONNECTED
                                                                 : FAILURES[wifi.failure];
    ui_WifiStatusScreen_set(state, wifi.name);
}

static void Show_Wifi_List(bool scanning) {
    if (!ui_is_open(&ui_WifiListScreen)) {
        return;
    }
    std::vector<ui_wifi_network_t> shown;
    for (const WifiListItem& item : Wifi_Networks()) {
        ui_wifi_network_t network = {};
        snprintf(network.name, sizeof(network.name), "%s", item.name.c_str());
        network.level = item.level;
        network.secured = item.security != WIFI_OPEN;
        network.supported = item.security != WIFI_UNSUPPORTED;
        network.saved = item.saved;
        network.connected = item.connected;
        network.in_range = item.in_range;
        shown.push_back(network);
    }
    ui_WifiListScreen_set(shown.data(), static_cast<int>(shown.size()), scanning);
}

void ui_event_wifi_forget(const char* name, bool password) {
    char text[sizeof(Message::text)];
    snprintf(s_forget_name, sizeof(s_forget_name), "%s", name);
    snprintf(text, sizeof(text), password ? "I will forget the password of %s." : "I will forget the network %s.",
             s_forget_name);
    s_forget_question = Message_Ask("Forget network?", text, "Forget");
}

void ui_event_ringing_stop(void) {
    Ringing_Stop();
}

void ui_event_ringing_snooze(void) {
    Ringing_Snooze();
}

static void Answer(const MessageAnswer& answer) {
    if (s_forget_question == 0 || answer.question != s_forget_question) {
        return;  // Somebody else's question
    }
    s_forget_question = 0;
    if (answer.confirmed) {
        Wifi_Forget(s_forget_name);
    }
}

static ui_wifi_t Wifi_Shown(const WifiStatus& wifi) {
    switch (wifi.state) {
        case WIFI_CONNECTING:
            return UI_QUICK_WIFI_CONNECTING;
        case WIFI_CONNECTED:
            return UI_QUICK_WIFI_CONNECTED;
        case WIFI_FAILED:
            return wifi.failure == WIFI_NO_INTERNET ? UI_QUICK_WIFI_NO_INTERNET : UI_QUICK_WIFI_FAILED;
        default:
            return UI_QUICK_WIFI_DISCONNECTED;
    }
}

static ui_card_t Card(CardState card) {
    switch (card) {
        case STORAGE_CARD_READY:
            return UI_CARD_READY;
        case STORAGE_CARD_NONE:
            return UI_CARD_NONE;
        case STORAGE_CARD_UNREADABLE:
            return UI_CARD_UNREADABLE;
        default:
            return UI_CARD_UNKNOWN;
    }
}

static void Show_Storage(const StorageState& storage) {
    ui_storage_t shown = {};
    shown.card = Card(storage.card);
    shown.card_used_kb = storage.card_used_kb;
    shown.card_free_kb = storage.card_free_kb;
    shown.internal_ready = storage.internal_ready;
    shown.internal_used_kb = storage.internal_used_kb;
    shown.internal_free_kb = storage.internal_free_kb;
    ui_StorageScreen_set(&shown);
}

// All settings that a screen shows. Those that did not change cost next to nothing
static void Show_Settings() {
    ui_QuickSettingsScreen_set_volume_limit(SETTING_VOLUME_LIMIT.Get());  // Before the volume, which stops at it
    ui_QuickSettingsScreen_set_volume(SETTING_VOLUME.Get(), SETTING_MUTED.Get());
    ui_QuickSettingsScreen_set_brightness(SETTING_BRIGHTNESS.Get());
    ui_DisplaySettingsScreen_set_brightness(SETTING_BRIGHTNESS.Get());
    ui_DisplaySettingsScreen_set_times(SETTING_DIM_AFTER.Get(), SETTING_OFF_AFTER.Get());
    const bool hour_24 = SETTING_HOUR_24.Get();
    ui_ClockScreen_set_24_hour(hour_24);
    ui_AlarmHourScreen_set_24_hour(hour_24);
    ui_AlarmRepeatScreen_set_24_hour(hour_24);
    ui_AlarmListScreen_set_24_hour(hour_24);
    ui_ClockSettingsScreen_set_24_hour(hour_24);  // Also for the time zone on it
    ui_TimezoneScreen_refresh();                  // Also for the choice and the zone that was found
    ui_SoundSettingsScreen_set_tone(SETTING_BASS.Get(), SETTING_MID.Get(), SETTING_TREBLE.Get());
    ui_SoundSettingsScreen_set_volume_limit(SETTING_VOLUME_LIMIT.Get());
    ui_TimerSetScreen_set_custom(SETTING_TIMER_CUSTOM.Get());
}

static bool Scanning() {
    Event event;
    return Events_Latest(EVENT_LIBRARY, &event) && event.library.scanning;
}

// Only while the screen is open, because listing them sorts
static void Show_Playlists() {
    if (!ui_is_open(&ui_PlaylistsScreen)) {
        return;
    }
    const std::vector<Playlist> playlists = Library_Playlists();
    std::vector<ui_playlist_t> shown;
    if (playlists.front().songs > 0) {  // "All songs". Without any, there is nothing to choose
        for (const Playlist& playlist : playlists) {
            shown.push_back({playlist.id, playlist.name.c_str()});
        }
    }
    ui_PlaylistsScreen_set(shown.data(), static_cast<uint32_t>(shown.size()), Scanning());
}

static_assert(UI_TODO_MAX == MOST_TODOS && UI_TODO_LENGTH == LONGEST_TODO, "The screen must take the whole list");

static void Show_Todos() {
    if (!ui_is_open(&ui_ToDoScreen)) {  // The list is copied to be read
        return;
    }
    const std::vector<Todo> todos = Todo_Get();
    ui_todo_t shown[UI_TODO_MAX];
    int count = 0;
    for (const Todo& todo : todos) {
        shown[count++] = {todo.id, todo.text.c_str(), todo.ticked};
    }
    ui_ToDoScreen_set(shown, count);
}

static ui_upload_state_t Upload_Shown(const UploadInfo& info) {
    if (info.status.receiving) {
        return UI_UPLOAD_RECEIVING;
    }
    Event player;  // It watches the card
    if (Events_Latest(EVENT_PLAYER, &player) && player.player.card != STORAGE_CARD_READY) {
        return player.player.card == STORAGE_CARD_NONE ? UI_UPLOAD_NO_CARD : UI_UPLOAD_UNREADABLE_CARD;
    }
    if (info.address.empty()) {
        return UI_UPLOAD_STARTING;
    }
    return info.hotspot ? UI_UPLOAD_HOTSPOT : UI_UPLOAD_READY;
}

static void Show_Upload() {
    if (!ui_is_open(&ui_UploadScreen)) {
        return;
    }
    const UploadInfo info = Upload_Info();
    ui_upload_t shown = {};
    shown.state = Upload_Shown(info);
    shown.address = info.address.c_str();
    shown.pin = info.pin.c_str();
    shown.network = info.network.c_str();
    shown.password = info.password.c_str();
    shown.file = info.file.c_str();
    shown.percent = info.status.size > 0 ? static_cast<int>(100ULL * info.status.received / info.status.size) : 0;
    shown.files = static_cast<int>(info.status.files);
    ui_UploadScreen_set(&shown);
}

// Passes a value to the screens that show it. Also called with the newest event of each type when a
// screen opens, so only call functions here that set what a screen shows. They ignore closed screens.
static void Show(const Event& event) {
    switch (event.type) {
        case EVENT_CLOCK:
            ui_ClockScreen_set_time(event.clock.tm_hour, event.clock.tm_min);
            break;
        case EVENT_CLOCK_CHANGE:
            // These show times without seconds, so once a minute is enough
            ui_TimezoneScreen_refresh();
            ui_ClockSettingsScreen_refresh();
            AlarmList_Show();
            break;
        case EVENT_ALARM:
            AlarmList_Show();
            break;
        case EVENT_BATTERY:
            ui_AboutScreen_set_battery(event.battery.percent);
            ui_NowPlayingScreen_set_battery(event.battery.percent);
            break;
        case EVENT_LIBRARY:
            Show_Playlists();
            ui_LibraryScreen_update(event.library.scanning);
            ui_CoverFlowScreen_update_albums(event.library.scanning);
            NowPlaying_Show();
            break;
        case EVENT_PLAYER:  // Without a song, no playlist is in use
            ui_PlaylistsScreen_set_playing(event.player.song != LIBRARY_NO_SONG ? event.player.playlist : UI_NO_PLAYLIST);
            ui_LibraryScreen_set_playing(event.player.state != PLAYER_STOPPED ? event.player.song : LIBRARY_NO_SONG);
            ui_CoverFlowScreen_update_song();
            NowPlaying_Show();
            Show_Upload();  // For the card
            break;
        case EVENT_RADIO:
            StationList_Show();
            NowPlaying_Show();
            break;
        case EVENT_SETTING:
            Show_Settings();
            break;
        case EVENT_STORAGE:
            Show_Storage(event.storage);
            break;
        case EVENT_TODO:
            Show_Todos();
            break;
        case EVENT_UPLOAD:
            Show_Upload();
            break;
        case EVENT_WIFI:
            Show_Wifi(event.wifi);
            ui_QuickSettingsScreen_set_wifi(Wifi_Shown(event.wifi));
            ui_NowPlayingScreen_set_wifi(Wifi_Shown(event.wifi));
            StationList_Show();
            break;
        case EVENT_COVER:
            ui_CoverFlowScreen_update_covers();
            NowPlaying_Show();
            break;
        case EVENT_WIFI_LIST:
            Show_Wifi_List(event.wifi_list.scanning);
            break;
        default:
            break;
    }
}

void ui_event_opened(void) {
    ui_AboutScreen_set_version(esp_app_get_description()->version);
    Show_Settings();
    NowPlaying_Show();  // Also before the player and the library have said anything
    Event event;
    if (!Events_Latest(EVENT_WIFI, &event)) {
        ui_QuickSettingsScreen_set_wifi(UI_QUICK_WIFI_DISCONNECTED);  // The Wi-Fi service did not start, or not yet
    }
    if (!Events_Latest(EVENT_LIBRARY, &event)) {
        Show_Playlists();  // The same for the library
        ui_LibraryScreen_update(false);
    }
    if (!Events_Latest(EVENT_ALARM, &event)) {
        AlarmList_Show();  // And for the alarms
    }
    for (int type = 0; type < EVENT_TYPE_COUNT; type++) {
        if (Events_Latest((EventType)type, &event)) {
            Show(event);
        }
    }
}

// Runs once for each event, on the UI task, so it may call LVGL and the functions in main/ui.
// Anything other than showing a value goes here, such as opening a screen when the battery is low.
static void OnEvent(const Event& event) {
    Show(event);

    // What the user chose is no longer being joined, such as after a forget. Not in Show, because what the screen
    // missed while it did not exist must not close it
    if (event.type == EVENT_WIFI && !event.wifi.asked) {
        ui_WifiStatusScreen_stopped();
    }

    if (event.type == EVENT_ANSWER) {
        Answer(event.answer);
        AlarmList_Answer(event.answer);
        StationList_Answer(event.answer);
    }

    // Any press ends what rings. Otherwise the player takes the double press, and InputService the long one
    if (event.type == EVENT_BUTTON) {
        if (event.button.ringing) {
            Ringing_Snooze();
        } else if (event.button.kind == PRESS_SINGLE) {
            ui_AppMenu_button();
        }
    }

    // Log the battery once a minute, to follow it without a screen
    static std::chrono::steady_clock::time_point next_log = {};
    if (event.type == EVENT_BATTERY && std::chrono::steady_clock::now() >= next_log) {
        next_log = std::chrono::steady_clock::now() + std::chrono::minutes(1);
        const BatteryState& battery = event.battery;
        printf("UI: battery %.2f V, ", battery.volts);
        if (battery.percent == BATTERY_UNKNOWN) {
            printf("unknown %%\n");
        } else {
            printf("%d%%\n", battery.percent);
        }
    }
}

// Shows the message that has waited longest, unless one is open, or the low battery screen, which is in the same place.
// That wakes the screen, or the message would be missed.
// While one is open, others do not wake the screen: if it is off, nobody has read the open one either.
static void Show_Message() {
    static Message message;
    if (ui_is_open(&ui_MessageDialog) || ui_is_open(&ui_LowBatteryScreen) || !Messages_Next(&message)) {
        return;
    }
    ui_message_t dialog = {};
    dialog.title = message.title;
    dialog.text = message.text;
    dialog.button = message.button;
    dialog.cancel = message.question ? message.cancel : NULL;
    dialog.closed = [](bool confirmed) {
        Messages_Closed(message.number, confirmed);
        Show_Message();
    };
    Display_Wake();
    ui_MessageDialog_open(&dialog);
}

// Shows the newest news of a low battery, once. Not taken from the inbox, because a full one may drop it. A warning
// waits while a message is open
static void Show_Low_Battery() {
    static uint32_t woken = 0;
    static uint32_t shown = 0;
    Event event;
    if (!Events_Latest(EVENT_LOW_BATTERY, &event) || event.low_battery.number == shown) {
        return;
    }
    if (woken != event.low_battery.number) {
        woken = event.low_battery.number;
        Display_Wake();
    }
    if (ui_LowBatteryScreen_open(event.low_battery.percent, event.low_battery.shutting_down, Show_Message)) {
        shown = event.low_battery.number;
    }
}

// Tells the message how bright the screen is. Not done when EVENT_SCREEN arrives, because a full inbox may have dropped it
static void Update_Light() {
    Event event;
    if (!Events_Latest(EVENT_SCREEN, &event)) {
        return;
    }
    switch (event.screen) {
        case SCREEN_ACTIVE:
            ui_MessageDialog_set_light(UI_LIGHT_ON);
            break;
        case SCREEN_DIMMED:
            ui_MessageDialog_set_light(UI_LIGHT_DIMMED);
            break;
        case SCREEN_OFF:
            ui_MessageDialog_set_light(UI_LIGHT_OFF);
            break;
    }
}

// Shows the ringing screen while something rings. Not done when EVENT_ALARM arrives, because a full inbox may have
// dropped it. Only a change opens or closes it, so that a tool can show it by name for a picture
static void Update_Ringing() {
    static AlarmEvent shown = {};
    static bool shown_hour_24 = false;
    Event event;
    AlarmEvent now = {};
    if (Events_Latest(EVENT_ALARM, &event) && (event.alarm.alarm || event.alarm.timer)) {
        now = event.alarm;
        now.list = 0;  // Which alarms there are does not change what is shown
    }
    const bool hour_24 = SETTING_HOUR_24.Get();
    if (now == shown && (hour_24 == shown_hour_24 || !(now.alarm || now.timer))) {
        return;
    }
    shown = now;
    shown_hour_24 = hour_24;

    ui_ringing_t ringing = {};
    ringing.alarm = now.alarm;
    ringing.timer = now.timer;
    ringing.hour = now.hour;
    ringing.minute = now.minute;
    ringing.hour_24 = hour_24;
    if (now.timer && Events_Latest(EVENT_TIMER, &event)) {
        ringing.timer_seconds = event.timer.seconds;
    }
    ui_RingingScreen_show(&ringing);
}

// The screensaver covers what is open when the display dims, and goes when it wakes. Only a change does either, so that a
// screen that is shown by name while dimmed, such as for a screenshot, stays in view. Also not done when EVENT_SCREEN
// arrives, as above
static void Update_Screensaver() {
    static ScreenState seen = SCREEN_ACTIVE;
    Event event;
    if (!Events_Latest(EVENT_SCREEN, &event) || event.screen == seen) {
        return;
    }
    seen = event.screen;
    if (seen == SCREEN_ACTIVE) {
        ui_close_screensaver();
    } else if (seen == SCREEN_DIMMED) {
        ui_open(&ui_Screensaver);
    }
}

// UploadScreen closes when uploads end without it: after a while without use, or because they could not start. Not done
// when EVENT_UPLOAD arrives, as above
static void Close_Upload_Screen() {
    static bool closing = false;
    Event event = {EVENT_UPLOAD, {}};
    const bool ended = ui_is_open(&ui_UploadScreen) && Events_Latest(EVENT_UPLOAD, &event) &&
                       (event.upload.state == UPLOAD_OFF || event.upload.state == UPLOAD_SERVER_FAILED);
    if (ended && !closing) {
        if (event.upload.state == UPLOAD_SERVER_FAILED) {
            Message_Show("Upload failed", "I could not turn on the upload page. Please try again.");
        }
        ui_UploadScreen_stopped();
    }
    closing = ended;
}

// The screen must not dim, and so the screensaver not appear, while the user types. An open keyboard counts as typing.
// DisplayService limits that to 15 minutes, so that a forgotten one does not drain the battery
static void Stay_Awake_While_Typing() {
    static bool typing = false;
    if (ui_is_open(&ui_KeyboardScreen) != typing) {
        typing = !typing;
        Display_KeepAwake(AWAKE_TYPING, std::chrono::minutes(typing ? 15 : 0));
    }
}

// Tells the idle timer about touches, and keeps those from LVGL that must do nothing, such as one that wakes the screen
static void Read_Touch(lv_indev_drv_t* driver, lv_indev_data_t* data) {
    Lvgl_Touchpad_Read(driver, data);
    if (!Display_Touch(data->state == LV_INDEV_STATE_PR)) {
        data->state = LV_INDEV_STATE_REL;
        // If LVGL already had the touch, because the screen turned off during it, this makes sure it is not a click
        lv_indev_wait_release(lv_indev_get_act());
        ui_MessageDialog_ignore_finger();  // It does not use LVGL's clicks
    }
}

// How long after power on, apart from the bootloader, to record how long startup takes
static long long Since_Start_Ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool Ui_Start() {
    bool lcd_ready = LCD_Init();
    Lvgl_Init();
    lv_indev_get_next(NULL)->driver->read_cb = Read_Touch;  // The touch panel is the only input device

    ui_init();
    if (lcd_ready) {
        // Now, and not in loop(): the services that follow keep this task for seconds. The panel holds random pixels
        // until this replaces them, and the backlight is still off
        lv_refr_now(NULL);
        printf("UI: first picture drawn after %lld ms\n", Since_Start_Ms());
    }
    return lcd_ready;
}

void Ui_StartupDone() {
    ui_startup_done();
    printf("UI: ready after %lld ms\n", Since_Start_Ms());
}

void Ui_Loop() {
    Event event;
    while (s_inbox.Receive(&event, 0)) {
        OnEvent(event);
        Show_Message();  // After every event, because a full inbox may have dropped EVENT_MESSAGE
    }
    Show_Low_Battery();
    Update_Screensaver();
    Update_Ringing();
    Update_Light();
    Close_Upload_Screen();
    Lvgl_Loop();
    Stay_Awake_While_Typing();  // After LVGL, which opens and closes the keyboard

#if CONFIG_UI_SCREENSHOT
    UsbCommands_RunOnUi();
#endif
}
