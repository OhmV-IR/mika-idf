#include "UiTask.h"

#include <chrono>
#include <cstdio>
#include <vector>

#include "AlarmList.h"
#include "AlarmService.h"
#include "AudioService.h"
#include "ClockService.h"
#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "HeadphonesList.h"
#include "LVGL_Driver.h"
#include "LibraryService.h"
#include "MailboxService.h"
#include "Messages.h"
#include "MoodService.h"
#include "NowPlaying.h"
#include "Settings.h"
#include "SetupService.h"
#include "StationList.h"
#include "TodoService.h"
#include "UploadService.h"
#include "UsbCommands.h"
#include "WifiService.h"

#include "esp_app_desc.h"
#include "ui.h"  // LVGL UI (main/ui)

// List every event the screens show. Those of a feature that is off never come
static EventInbox s_inbox("UI", {EVENT_ALARM, EVENT_ANSWER, EVENT_BATTERY, EVENT_BLUETOOTH, EVENT_BUTTON, EVENT_CLOCK,
                                 EVENT_CLOCK_CHANGE, EVENT_COVER, EVENT_LIBRARY, EVENT_MAILBOX, EVENT_MESSAGE, EVENT_MOOD,
                                 EVENT_PLAYER, EVENT_RADIO, EVENT_SETTING, EVENT_SETUP, EVENT_STORAGE, EVENT_TODO,
                                 EVENT_UPLOAD, EVENT_WIFI, EVENT_WIFI_LIST});

#if CONFIG_MIKA_WIFI
// The open question about forgetting a network. 0 if there is none
static uint32_t s_forget_question = 0;
static char s_forget_name[33];

static const ui_wifi_state_t FAILURES[] = {UI_WIFI_WRONG_PASSWORD, UI_WIFI_NOT_FOUND, UI_WIFI_NO_INTERNET};  // By WifiFailure

// Only what the user chose to join. What the device does by itself is not news for WifiStatusScreen
static void Show_Wifi(const WifiStatus& wifi) {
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
#endif

#if FEATURE_RINGING
void ui_event_ringing_stop(void) {
    Ringing_Stop();
}

void ui_event_ringing_snooze(void) {
    Ringing_Snooze();
}
#endif

#if CONFIG_MIKA_MOOD
// The open question about clearing the moods. 0 if there is none
static uint32_t s_clear_question = 0;

void ui_event_clear_moods(void) {
    s_clear_question = Message_Ask("Clear moods?", "This erases every mood you have saved. I cannot bring them back.", "Clear");
}
#endif

#if CONFIG_MIKA_WIFI || CONFIG_MIKA_MOOD
// True if this is the answer to that question, which is then no longer open
static bool Is_Answer(const MessageAnswer& answer, uint32_t* question) {
    if (*question == 0 || answer.question != *question) {
        return false;
    }
    *question = 0;
    return true;
}
#endif

static void Answer([[maybe_unused]] const MessageAnswer& answer) {
#if CONFIG_MIKA_WIFI
    if (Is_Answer(answer, &s_forget_question) && answer.confirmed) {
        Wifi_Forget(s_forget_name);
    }
#endif
#if CONFIG_MIKA_MOOD
    if (Is_Answer(answer, &s_clear_question) && answer.confirmed) {
        Mood_Clear();
    }
#endif
#if CONFIG_MIKA_ALARMS
    AlarmList_Answer(answer);
#endif
#if CONFIG_MIKA_RADIO
    StationList_Answer(answer);
#endif
#if CONFIG_MIKA_BLUETOOTH
    HeadphonesList_Answer(answer);
#endif
}

#if CONFIG_MIKA_WIFI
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
#endif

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
    // Called as soon as WelcomeScreen exists, so everything else opens in these colours
#if CONFIG_MIKA_COLOURS
    ui_theme_set(SETTING_THEME.Get());
#else
    ui_theme_set(CONFIG_MIKA_DEFAULT_COLOUR);
#endif
#if FEATURE_SOUND
    ui_QuickSettingsScreen_set_volume_limit(SETTING_VOLUME_LIMIT.Get());  // Before the volume, which stops at it
    ui_QuickSettingsScreen_set_volume(Audio_VolumeSetting().Get(), SETTING_MUTED.Get());
    ui_SoundSettingsScreen_set_volume_limit(SETTING_VOLUME_LIMIT.Get());
#endif
#if CONFIG_MIKA_TONE
    ui_SoundSettingsScreen_set_tone(SETTING_BASS.Get(), SETTING_MID.Get(), SETTING_TREBLE.Get());
#endif
    ui_QuickSettingsScreen_set_brightness(SETTING_BRIGHTNESS.Get());
    ui_DisplaySettingsScreen_set_brightness(SETTING_BRIGHTNESS.Get());
    ui_DisplaySettingsScreen_set_times(SETTING_DIM_AFTER.Get(), SETTING_OFF_AFTER.Get());
    const bool hour_24 = SETTING_HOUR_24.Get();
    ui_ClockScreen_set_24_hour(hour_24);
    ui_AlarmHourScreen_set_24_hour(hour_24);
#if CONFIG_MIKA_ALARMS
    ui_AlarmRepeatScreen_set_24_hour(hour_24);
    ui_AlarmListScreen_set_24_hour(hour_24);
#endif
    ui_ClockSettingsScreen_set_24_hour(hour_24);  // Also for the time zone on it
    ui_TimezoneScreen_refresh();                  // Also for the choice and the zone that was found
#if CONFIG_MIKA_TIMER
    ui_TimerSetScreen_set_custom(SETTING_TIMER_CUSTOM.Get());
#endif
#if CONFIG_MIKA_MESSAGES
    ui_MessagesSettingsScreen_set(SETTING_MESSAGES.Get(), SETTING_BEDTIME.Get(), hour_24);
#endif
#if CONFIG_MIKA_MOOD
    ui_MessagesSettingsScreen_set_ask_mood(SETTING_ASK_MOOD.Get());
#endif
}

#if CONFIG_MIKA_MUSIC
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
#endif

#if CONFIG_MIKA_TODO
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
#endif

#if CONFIG_MIKA_UPLOAD
static ui_upload_state_t Upload_Shown(const UploadInfo& info) {
    if (info.status.receiving) {
        return UI_UPLOAD_RECEIVING;
    }
#if CONFIG_MIKA_MUSIC
    Event player;  // It watches the card
    if (Events_Latest(EVENT_PLAYER, &player) && player.player.card != STORAGE_CARD_READY) {
        return player.player.card == STORAGE_CARD_NONE ? UI_UPLOAD_NO_CARD : UI_UPLOAD_UNREADABLE_CARD;
    }
#endif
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
#endif

#if CONFIG_MIKA_PHONE_SETUP
static void Show_Setup() {
    if (!ui_is_open(&ui_PhoneSetupScreen)) {
        return;
    }
    const SetupInfo info = Setup_Info();
    ui_setup_t shown = {};
    switch (info.status.state) {
        case SETUP_STARTING:
            shown.state = UI_SETUP_STARTING;
            break;
        case SETUP_WAITING:
            shown.state = UI_SETUP_WAITING;
            break;
        case SETUP_PHONE:
            shown.state = UI_SETUP_PHONE;
            break;
        case SETUP_JOINING:
            shown.state = UI_SETUP_JOINING;
            break;
        case SETUP_FAILED:
            shown.state = UI_SETUP_FAILED;
            shown.failure = FAILURES[info.status.failure];
            break;
        default:  // It has ended, so the screen closes. See Close_Setup_Screen
            return;
    }
    shown.network = info.network.c_str();
    shown.password = info.password.c_str();
    shown.address = info.address.c_str();
    shown.chosen = info.chosen.c_str();
    ui_PhoneSetupScreen_set(&shown);
}
#endif

#if CONFIG_MIKA_MOOD
static ui_mood_t Mood_Shown(std::optional<Mood> mood) {
    if (!mood) {
        return UI_MOOD_NONE;
    }
    switch (*mood) {
        case MOOD_SAD:
            return UI_MOOD_SAD;
        case MOOD_NEUTRAL:
            return UI_MOOD_NEUTRAL;
        default:
            return UI_MOOD_HAPPY;
    }
}

bool ui_event_mood_week(int weeks_ago, ui_mood_week_t* week) {
    const std::optional<MoodWeek> found = Mood_Week(weeks_ago);
    if (!found) {
        return false;
    }
    for (size_t i = 0; i < found->moods.size(); i++) {
        week->moods[i] = Mood_Shown(found->moods[i]);
    }
    week->days = found->days;
    week->present = found->present;
    week->earlier = found->earlier;
    const std::chrono::year_month_day first(found->monday);
    const std::chrono::year_month_day last(found->monday + std::chrono::days(6));
    week->first = {(int)(unsigned)first.month(), (int)(unsigned)first.day()};
    week->last = {(int)(unsigned)last.month(), (int)(unsigned)last.day()};
    return true;
}

static void Show_Mood() {
    time_t utc = 0;
    const ui_mood_t today = Mood_Shown(Mood_Today());
    ui_MoodPickerScreen_set_today(Clock_Now(&utc), today);
    ui_MoodIntroScreen_set_history(Mood_HasHistory());
    ui_MoodChartScreen_refresh();
    ui_AppMenu_set_mood_chosen(today != UI_MOOD_NONE);
}
#endif

#if CONFIG_MIKA_MESSAGES
static_assert(UI_MAILS_MAX == MOST_MAILS, "The screen must take every message");

static void Show_Mailbox() {
    const int unread = Mailbox_Unread();
#if FEATURE_PLAYBACK
    ui_NowPlayingScreen_set_unread(unread);
#endif
    ui_AppMenu_set_unread(unread);
    if (!ui_is_open(&ui_MessagesScreen)) {  // The texts are copied to be read
        return;
    }
    const std::vector<MailboxItem> items = Mailbox_Get();
    ui_mail_t shown[UI_MAILS_MAX];
    int count = 0;
    for (const MailboxItem& item : items) {
        shown[count++] = {item.id, item.text.c_str(), item.unread, item.colours};
    }
    ui_MessagesScreen_set(shown, count);
}
#endif

#if CONFIG_MIKA_CALENDAR
// Below the time. Every second, because the calendar does not say when it was read, and one event follows on another
static void Show_Next_Event() {
#if CONFIG_MIKA_SCREENSAVER
    const bool open = ui_is_open(&ui_ClockScreen) || ui_is_open(&ui_Screensaver);
#else
    const bool open = ui_is_open(&ui_ClockScreen);
#endif
    if (open) {
        ui_calendar_t calendar;
        ui_event_calendar_now(&calendar);
        ui_ClockScreen_set_event(&calendar);
    }
}
#endif

// Passes a value to the screens that show it. Also called with the newest event of each type when a
// screen opens, so only call functions here that set what a screen shows. They ignore closed screens.
static void Show(const Event& event) {
    switch (event.type) {
        case EVENT_CLOCK:
            ui_ClockScreen_set_time(event.clock.tm_hour, event.clock.tm_min);
#if CONFIG_MIKA_CALENDAR
            Show_Next_Event();
#endif
            break;
        case EVENT_CLOCK_CHANGE:
            // These show times without seconds, so once a minute is enough
            ui_TimezoneScreen_refresh();
            ui_ClockSettingsScreen_refresh();
#if CONFIG_MIKA_ALARMS
            AlarmList_Show();
#endif
#if CONFIG_MIKA_COLOURS_EARNED
            ui_ColorPickerScreen_refresh();
#endif
#if CONFIG_MIKA_MOOD
            Show_Mood();  // The date can be known now, or it can be another day
#endif
            break;
        case EVENT_SETTING:
            Show_Settings();
            break;
        case EVENT_STORAGE:
            Show_Storage(event.storage);
            break;
#if CONFIG_MIKA_ALARMS
        case EVENT_ALARM:
            AlarmList_Show();
            break;
#endif
#if CONFIG_MIKA_BATTERY
        case EVENT_BATTERY:
            ui_AboutScreen_set_battery(event.battery.percent);
#if FEATURE_PLAYBACK
            ui_NowPlayingScreen_set_battery(event.battery.percent);
#endif
            break;
#endif
#if CONFIG_MIKA_BLUETOOTH
        case EVENT_BLUETOOTH:
            HeadphonesList_Show(event.bluetooth);
            Show_Settings();  // The volume is that of the headphones while they are connected
            break;
#endif
#if CONFIG_MIKA_MUSIC
        case EVENT_LIBRARY:
            Show_Playlists();
            ui_LibraryScreen_update(event.library.scanning);
#if CONFIG_MIKA_COVER_FLOW
            ui_CoverFlowScreen_update_albums(event.library.scanning);
#endif
            NowPlaying_Show();
            break;
        case EVENT_PLAYER:  // Without a song, no playlist is in use
            ui_PlaylistsScreen_set_playing(event.player.song != LIBRARY_NO_SONG ? event.player.playlist : UI_NO_PLAYLIST);
            ui_LibraryScreen_set_playing(event.player.state != PLAYER_STOPPED ? event.player.song : LIBRARY_NO_SONG);
#if CONFIG_MIKA_COVER_FLOW
            ui_CoverFlowScreen_update_song();
#endif
            NowPlaying_Show();
#if CONFIG_MIKA_UPLOAD
            Show_Upload();  // For the card
#endif
            break;
#endif
#if CONFIG_MIKA_COVERS
        case EVENT_COVER:
#if CONFIG_MIKA_COVER_FLOW
            ui_CoverFlowScreen_update_covers();
#endif
            NowPlaying_Show();
            break;
#endif
#if CONFIG_MIKA_RADIO
        case EVENT_RADIO:
            StationList_Show();
            NowPlaying_Show();
            break;
#endif
#if CONFIG_MIKA_MOOD
        case EVENT_MOOD:
            Show_Mood();
            break;
#endif
#if CONFIG_MIKA_TODO
        case EVENT_TODO:
            Show_Todos();
#if CONFIG_MIKA_COLOURS_EARNED
            ui_ColorPickerScreen_refresh();  // The days in a row
#endif
            break;
#endif
#if CONFIG_MIKA_MESSAGES
        case EVENT_MAILBOX:
            Show_Mailbox();
#if CONFIG_MIKA_COLOURS_EARNED
            ui_ColorPickerScreen_refresh();  // Whether it is unlocked
#endif
            break;
#endif
#if CONFIG_MIKA_UPLOAD
        case EVENT_UPLOAD:
            Show_Upload();
            break;
#endif
#if CONFIG_MIKA_PHONE_SETUP
        case EVENT_SETUP:
            Show_Setup();
            break;
#endif
#if CONFIG_MIKA_WIFI
        case EVENT_WIFI:
            Show_Wifi(event.wifi);
            ui_QuickSettingsScreen_set_wifi(Wifi_Shown(event.wifi));
#if FEATURE_PLAYBACK
            ui_NowPlayingScreen_set_wifi(Wifi_Shown(event.wifi));
#endif
#if CONFIG_MIKA_RADIO
            StationList_Show();
#endif
            break;
        case EVENT_WIFI_LIST:
            Show_Wifi_List(event.wifi_list.scanning);
            break;
#endif
        default:
            break;
    }
}

void ui_event_opened(void) {
    ui_AboutScreen_set_version(esp_app_get_description()->version);
    Show_Settings();
#if FEATURE_PLAYBACK
    NowPlaying_Show();  // Also before the player and the library have said anything
#endif
#if CONFIG_MIKA_MOOD
    Show_Mood();  // Also if neither the mood service nor the clock has said anything
#endif
    Event event;
#if CONFIG_MIKA_WIFI
    if (!Events_Latest(EVENT_WIFI, &event)) {
        ui_QuickSettingsScreen_set_wifi(UI_QUICK_WIFI_DISCONNECTED);  // The Wi-Fi service did not start, or not yet
    }
#endif
#if CONFIG_MIKA_MUSIC
    if (!Events_Latest(EVENT_LIBRARY, &event)) {
        Show_Playlists();  // The same for the library
        ui_LibraryScreen_update(false);
    }
#endif
#if CONFIG_MIKA_ALARMS
    if (!Events_Latest(EVENT_ALARM, &event)) {
        AlarmList_Show();  // And for the alarms
    }
#endif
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
#if CONFIG_MIKA_WIFI
    if (event.type == EVENT_WIFI && !event.wifi.asked) {
        ui_WifiStatusScreen_stopped();
    }
#endif

    if (event.type == EVENT_ANSWER) {
        Answer(event.answer);
    }

    // Any press ends what rings. Otherwise the player or the radio takes the double press, and InputService the long one
    if (event.type == EVENT_BUTTON) {
#if FEATURE_RINGING
        if (event.button.ringing) {
            Ringing_Snooze();
        }
#endif
        if (!event.button.ringing && event.button.kind == PRESS_SINGLE) {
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
#if CONFIG_MIKA_BATTERY
    if (ui_is_open(&ui_LowBatteryScreen)) {
        return;
    }
#endif
    if (ui_is_open(&ui_MessageDialog) || !Messages_Next(&message)) {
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

#if CONFIG_MIKA_BATTERY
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
#endif

// Tells the message and MessagesScreen how bright the screen is, and the relax session whether it is off. Not done when
// EVENT_SCREEN arrives, because a full inbox may have dropped it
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
#if CONFIG_MIKA_RELAX
    ui_Relax_set_dark(event.screen == SCREEN_OFF);
#endif
#if CONFIG_MIKA_MESSAGES
    ui_MessagesScreen_set_awake(event.screen == SCREEN_ACTIVE);
#endif
}

#if CONFIG_MIKA_MOOD
// Asks for a mood when the screen woke, if it is time to. Not while the user looks at moods already. If that is the
// question itself, such as one that was left open yesterday, it stays as it is and counts as asked
static void Ask_Mood() {
    if (ui_is_open(&ui_MoodPickerScreen) || ui_is_open(&ui_MoodChartScreen)) {
        return;
    }
    bool busy = ui_is_open(&ui_MessageDialog);
#if FEATURE_KEYBOARD
    busy = busy || ui_is_open(&ui_KeyboardScreen);
#endif
#if CONFIG_MIKA_BATTERY
    busy = busy || ui_is_open(&ui_LowBatteryScreen);
#endif
#if CONFIG_MIKA_RELAX
    busy = busy || ui_Relax_is_open();
#endif
    if (Mood_Ask(busy) && !ui_is_open(&ui_MoodIntroScreen)) {
        ui_open(&ui_MoodAskedScreen);
    }
}
#endif

#if FEATURE_RINGING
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
#endif

#if CONFIG_MIKA_SCREENSAVER || CONFIG_MIKA_MOOD
// The screensaver covers what is open when the display dims, and goes when it wakes, which is also when to ask for a mood.
// Only a change does either, so that a screen that is shown by name while dimmed, such as for a screenshot, stays in view.
// Also not done when EVENT_SCREEN arrives, as above
static void Update_Screensaver() {
    static ScreenState seen = SCREEN_ACTIVE;
    Event event;
    if (!Events_Latest(EVENT_SCREEN, &event) || event.screen == seen) {
        return;
    }
    seen = event.screen;
#if CONFIG_MIKA_SCREENSAVER
    if (seen == SCREEN_ACTIVE) {
        ui_close_screensaver();
    } else if (seen == SCREEN_DIMMED) {
        ui_open(&ui_Screensaver);
    }
#endif
#if CONFIG_MIKA_MOOD
    if (seen == SCREEN_ACTIVE) {
        Ask_Mood();
    }
#endif
}
#endif

#if CONFIG_MIKA_UPLOAD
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
#endif

#if CONFIG_MIKA_PHONE_SETUP
// The same for PhoneSetupScreen, whose place WifiStatusScreen takes if the setup worked
static void Close_Setup_Screen() {
    static bool closing = false;
    Event event = {EVENT_SETUP, {}};
    const bool open = ui_is_open(&ui_PhoneSetupScreen) && Events_Latest(EVENT_SETUP, &event);
    const SetupState state = event.setup.state;
    const bool ended = open && (state == SETUP_OFF || state == SETUP_JOINED || state == SETUP_BROKEN);
    if (ended && !closing) {
        if (state == SETUP_BROKEN) {
            Message_Show("Setup failed", "I could not make my own Wi-Fi. Please try again.");
        }
        ui_PhoneSetupScreen_ended(state == SETUP_JOINED);
    }
    closing = ended;
}
#endif

#if FEATURE_KEYBOARD
// The screen must not dim, and so the screensaver not appear, while the user types. An open keyboard counts as typing.
// DisplayService limits that to 15 minutes, so that a forgotten one does not drain the battery
static void Stay_Awake_While_Typing() {
    static bool typing = false;
    if (ui_is_open(&ui_KeyboardScreen) != typing) {
        typing = !typing;
        Display_KeepAwake(AWAKE_TYPING, std::chrono::minutes(typing ? 15 : 0));
    }
}
#endif

#if CONFIG_MIKA_RELAX
// Nor during a relax session, which ends by itself when nobody touches it. There is no limit to one that is in use, so
// the time is short and starts again now and then
static void Stay_Awake_While_Relaxing() {
    static constexpr std::chrono::seconds HOLD(10);
    static bool relaxing = false;
    static std::chrono::steady_clock::time_point held;
    const auto now = std::chrono::steady_clock::now();
    if (ui_Relax_is_running()) {
        if (!relaxing || now - held > HOLD / 2) {
            relaxing = true;
            held = now;
            Display_KeepAwake(AWAKE_RELAXING, HOLD);
        }
    } else if (relaxing) {
        relaxing = false;
        Display_KeepAwake(AWAKE_RELAXING, std::chrono::seconds(0));
    }
}
#endif

// Tells the idle timer about touches, and keeps those from LVGL that must do nothing, such as one that wakes the screen
static void Read_Touch(lv_indev_drv_t* driver, lv_indev_data_t* data) {
    Lvgl_Touchpad_Read(driver, data);
    if (!Display_Touch(data->state == LV_INDEV_STATE_PR)) {
        data->state = LV_INDEV_STATE_REL;
        // If LVGL already had the touch, because the screen turned off during it, this makes sure it is not a click
        ui_drop_touch();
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
#if CONFIG_MIKA_BATTERY
    Show_Low_Battery();
#endif
#if CONFIG_MIKA_SCREENSAVER || CONFIG_MIKA_MOOD
    Update_Screensaver();
#endif
#if FEATURE_RINGING
    Update_Ringing();
#endif
    Update_Light();
#if CONFIG_MIKA_UPLOAD
    Close_Upload_Screen();
#endif
#if CONFIG_MIKA_PHONE_SETUP
    Close_Setup_Screen();
#endif
    Lvgl_Loop();
#if FEATURE_KEYBOARD
    Stay_Awake_While_Typing();  // After LVGL, which opens and closes the keyboard
#endif
#if CONFIG_MIKA_RELAX
    Stay_Awake_While_Relaxing();
#endif

#if CONFIG_UI_SCREENSHOT
    UsbCommands_RunOnUi();
#endif
}
