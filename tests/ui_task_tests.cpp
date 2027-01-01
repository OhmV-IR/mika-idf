// Tests how the UI task joins messages, the idle timer and the touch panel, with a pretend LVGL and dialog. The real
// dialog is tested by tools/ui_check/sim/tests.c. See CMakeLists.txt for how to run them.
#include "AlarmList.h"
#include "ClockService.h"
#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "LVGL_Driver.h"
#include "LibraryService.h"
#include "MailboxService.h"
#include "Messages.h"
#include "MoodService.h"
#include "NowPlaying.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "HeadphonesList.h"
#include "StationList.h"
#include "TodoService.h"
#include "UiTask.h"
#include "SetupService.h"
#include "UploadService.h"
#include "WifiService.h"
#include "esp_app_desc.h"
#include "ui.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the UI task and the display service need ----

static bool s_headphones = false;
IntSetting& Audio_VolumeSetting() { return s_headphones ? SETTING_HEADPHONES_VOLUME : SETTING_VOLUME; }

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

bool Backlight_Init() { return true; }
void Set_Backlight(uint32_t) {}
bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

static lv_indev_drv_t s_driver;
static lv_indev_t s_indev = {&s_driver};
static bool s_pressed;           // What the touch panel sees
static int s_waits_for_release;  // How often LVGL was told to ignore the touch

bool LCD_Init() { return true; }
void Lvgl_Init() {}
static bool s_ui_made;
static int s_pictures, s_startups_done;
void ui_init() { s_ui_made = true; }
void ui_startup_done() { s_startups_done++; }
void lv_refr_now(lv_disp_t*) { s_pictures += s_ui_made; }  // Only counts once there is something to draw
void ui_ClockScreen_set_time(int, int) {}
const ui_screen_t ui_ClockScreen = {"ClockScreen"};
static bool s_clock_open;
static int s_calendar_asked;
static const char* s_event_shown;
void ui_event_calendar_now(ui_calendar_t* calendar) {
    s_calendar_asked++;
    calendar->name = "Lecture";
}
void ui_ClockScreen_set_event(const ui_calendar_t* calendar) { s_event_shown = calendar->name; }

static bool s_clock_24_hour, s_alarm_24_hour, s_repeat_24_hour, s_alarm_list_24_hour, s_clock_page_24_hour;
static int s_zone_refreshes, s_clock_page_refreshes;
void ui_ClockScreen_set_24_hour(bool on) { s_clock_24_hour = on; }
void ui_AlarmHourScreen_set_24_hour(bool on) { s_alarm_24_hour = on; }
void ui_AlarmRepeatScreen_set_24_hour(bool on) { s_repeat_24_hour = on; }
void ui_AlarmListScreen_set_24_hour(bool on) { s_alarm_list_24_hour = on; }
void ui_ClockSettingsScreen_set_24_hour(bool on) { s_clock_page_24_hour = on; }
static uint32_t s_timer_custom;
void ui_TimerSetScreen_set_custom(uint32_t seconds) { s_timer_custom = seconds; }
void ui_TimezoneScreen_refresh() { s_zone_refreshes++; }
void ui_ClockSettingsScreen_refresh() { s_clock_page_refreshes++; }
static int s_album_updates, s_cover_updates, s_song_updates;
static bool s_scanning;
void ui_CoverFlowScreen_update_albums(bool scanning) {
    s_album_updates++;
    s_scanning = scanning;
}
void ui_CoverFlowScreen_update_covers() { s_cover_updates++; }
void ui_CoverFlowScreen_update_song() { s_song_updates++; }

static int s_wifi_sets, s_wifi_stops;
static ui_wifi_state_t s_wifi_state;
static std::string s_wifi_name;
void ui_WifiStatusScreen_set(ui_wifi_state_t state, const char* name) {
    s_wifi_sets++;
    s_wifi_state = state;
    s_wifi_name = name;
}
void ui_WifiStatusScreen_stopped() { s_wifi_stops++; }
// The Wi-Fi service's list, and what the list screen got of it
static std::vector<WifiListItem> s_networks;
static std::vector<std::string> s_forgotten;
std::vector<WifiListItem> Wifi_Networks() { return s_networks; }
void Wifi_Forget(const std::string& name) { s_forgotten.push_back(name); }
const ui_screen_t ui_WifiListScreen = {"WifiListScreen"};
static bool s_list_open;
static int s_list_sets;
static std::vector<ui_wifi_network_t> s_list;
static bool s_list_scanning;
void ui_WifiListScreen_set(const ui_wifi_network_t* networks, int count, bool scanning) {
    s_list_sets++;
    s_list.assign(networks, networks + count);
    s_list_scanning = scanning;
}
// What quick settings shows
static int s_volume, s_brightness;
static bool s_muted;
static ui_wifi_t s_wifi;
static int s_quick_limit, s_sound_limit, s_bass, s_mid, s_treble;  // The limits, and the sound page
void ui_QuickSettingsScreen_set_volume_limit(int percent) { s_quick_limit = percent; }
void ui_SoundSettingsScreen_set_volume_limit(int percent) { s_sound_limit = percent; }
void ui_SoundSettingsScreen_set_tone(int bass, int mid, int treble) {
    s_bass = bass;
    s_mid = mid;
    s_treble = treble;
}
void ui_QuickSettingsScreen_set_volume(int percent, bool muted) {
    s_volume = percent;
    s_muted = muted;
}
void ui_QuickSettingsScreen_set_brightness(int percent) { s_brightness = percent; }
void ui_QuickSettingsScreen_set_wifi(ui_wifi_t wifi) { s_wifi = wifi; }
static std::string s_version;
static int s_battery, s_display_brightness, s_dim_after, s_off_after;
static ui_storage_t s_storage;
static const esp_app_desc_t APP = {"1.2.3"};
const esp_app_desc_t* esp_app_get_description() { return &APP; }
void ui_AboutScreen_set_version(const char* version) { s_version = version; }
void ui_AboutScreen_set_battery(int percent) { s_battery = percent; }
void ui_DisplaySettingsScreen_set_brightness(int percent) { s_display_brightness = percent; }
void ui_DisplaySettingsScreen_set_times(int dim_after, int off_after) {
    s_dim_after = dim_after;
    s_off_after = off_after;
}
void ui_StorageScreen_set(const ui_storage_t* storage) { s_storage = *storage; }
// What the home screen shows. NowPlaying.cpp has tests of its own
static int s_home_battery, s_music_shows;
static ui_wifi_t s_home_wifi;
void ui_NowPlayingScreen_set_battery(int percent) { s_home_battery = percent; }
void ui_NowPlayingScreen_set_wifi(ui_wifi_t wifi) { s_home_wifi = wifi; }
void NowPlaying_Show() { s_music_shows++; }

// What the alarm list hears of. AlarmList.cpp has tests of its own
static int s_alarm_shows;
static MessageAnswer s_alarm_answer;
void AlarmList_Show() { s_alarm_shows++; }
void AlarmList_Answer(const MessageAnswer& answer) { s_alarm_answer = answer; }

// The radio stations screen. StationList.cpp has tests of its own too
static int s_station_shows;
static std::vector<MessageAnswer> s_station_answers;
void StationList_Show() { s_station_shows++; }
void StationList_Answer(const MessageAnswer& answer) { s_station_answers.push_back(answer); }

// The headphones screens. HeadphonesList.cpp has tests of its own too
static std::vector<BluetoothState> s_bluetooth_shows;
static std::vector<MessageAnswer> s_headphones_answers;
void HeadphonesList_Show(const BluetoothStatus& bluetooth) { s_bluetooth_shows.push_back(bluetooth.state); }
void HeadphonesList_Answer(const MessageAnswer& answer) { s_headphones_answers.push_back(answer); }

void Lvgl_Touchpad_Read(lv_indev_drv_t*, lv_indev_data_t* data) {
    data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
lv_indev_t* lv_indev_get_next(lv_indev_t* indev) { return indev == nullptr ? &s_indev : nullptr; }

// The to-do list and its screen
static std::vector<Todo> s_todos;
static std::string s_todos_shown;  // As the screen got them last
static bool s_todo_open;
std::vector<Todo> Todo_Get() { return s_todos; }
const ui_screen_t ui_ToDoScreen = {"ToDoScreen"};
void ui_ToDoScreen_set(const ui_todo_t* items, int count) {
    s_todos_shown.clear();
    for (int i = 0; i < count; i++) {
        s_todos_shown += std::to_string(items[i].id) + (items[i].ticked ? "+" : "-") + items[i].text + ";";
    }
}

// The upload screen, and the service behind it
const ui_screen_t ui_UploadScreen = {"UploadScreen"};
static bool s_upload_open;
static int s_upload_sets, s_upload_stops;
static ui_upload_state_t s_upload_state;
static std::string s_upload_texts;
static int s_upload_percent;
static UploadInfo s_upload;
UploadInfo Upload_Info() { return s_upload; }
void ui_UploadScreen_set(const ui_upload_t* upload) {
    s_upload_sets++;
    s_upload_state = upload->state;
    s_upload_texts = std::string(upload->address) + " " + upload->pin + " " + upload->network + " " + upload->password +
                     " " + upload->file + " " + std::to_string(upload->files);
    s_upload_percent = upload->percent;
}
void ui_UploadScreen_stopped() { s_upload_stops++; }

// The screen for setting up from a phone, and the service behind it
const ui_screen_t ui_PhoneSetupScreen = {"PhoneSetupScreen"};
static bool s_setup_open;
static int s_setup_sets;
static std::string s_setup_ends;
static ui_setup_state_t s_setup_state;
static ui_wifi_state_t s_setup_failure;
static std::string s_setup_texts;
static SetupInfo s_setup;
SetupInfo Setup_Info() { return s_setup; }
void ui_PhoneSetupScreen_set(const ui_setup_t* setup) {
    s_setup_sets++;
    s_setup_state = setup->state;
    s_setup_failure = setup->failure;
    s_setup_texts = std::string(setup->network) + " " + setup->password + " " + setup->address + " " + setup->chosen;
}
void ui_PhoneSetupScreen_ended(bool joined) { s_setup_ends += joined ? "joined;" : "back;"; }

// The messages of the device, and the screens that show them
static std::vector<MailboxItem> s_mails;
static std::string s_mails_shown;  // As the screen got them last
static bool s_mails_open;
static int s_home_unread, s_menu_unread;
std::vector<MailboxItem> Mailbox_Get() { return s_mails; }
int Mailbox_Unread() {
    int unread = 0;
    for (const MailboxItem& mail : s_mails) {
        unread += mail.unread;
    }
    return unread;
}
const ui_screen_t ui_MessagesScreen = {"MessagesScreen"};
void ui_MessagesScreen_set(const ui_mail_t* mails, int count) {
    s_mails_shown.clear();
    for (int i = 0; i < count; i++) {
        s_mails_shown += std::to_string(mails[i].id) + (mails[i].unread ? "!" : ".") + (mails[i].colours ? "c" : "") +
                         mails[i].text + ";";
    }
}
static int s_theme = -2, s_picker_refreshes;
void ui_theme_set(int hue) { s_theme = hue; }
void ui_ColorPickerScreen_refresh() { s_picker_refreshes++; }
static bool s_mails_awake;
static bool s_alarm_shown, s_alarm_shown_first;  // Before the messages count as seen
void ui_MessagesScreen_set_awake(bool awake) {
    if (awake && !s_mails_awake) {
        s_alarm_shown_first = s_alarm_shown;
    }
    s_mails_awake = awake;
}
void ui_NowPlayingScreen_set_unread(int count) { s_home_unread = count; }
void ui_AppMenu_set_unread(int count) { s_menu_unread = count; }
static bool s_messages_on, s_ask_mood, s_messages_24_hour;
static int s_bedtime;
void ui_MessagesSettingsScreen_set_ask_mood(bool ask_mood) { s_ask_mood = ask_mood; }
void ui_MessagesSettingsScreen_set(bool messages, int bedtime, bool hour_24) {
    s_messages_on = messages;
    s_bedtime = bedtime;
    s_messages_24_hour = hour_24;
}

// The dialog
const ui_screen_t ui_MessageDialog = {"MessageDialog"};
static bool s_open;
static std::string s_title, s_text;
static void (*s_closed)(bool confirmed);
static ui_light_t s_light = UI_LIGHT_ON;
static ui_light_t s_light_in_lvgl = UI_LIGHT_ON;  // What it was when LVGL last ran
static int s_ignored;

// The low battery screen, which takes the message's place
const ui_screen_t ui_LowBatteryScreen = {"LowBatteryScreen"};
static bool s_low_battery;
static int s_low_percent;
static bool s_shutting_down;
static void (*s_low_closed)();

// The screensaver and the keyboard
const ui_screen_t ui_Screensaver = {"Screensaver"};
const ui_screen_t ui_KeyboardScreen = {"KeyboardScreen"};
static bool s_screensaver, s_keyboard;

// The mood service, and its screens
const ui_screen_t ui_MoodIntroScreen = {"MoodIntroScreen"};
const ui_screen_t ui_MoodAskedScreen = {"MoodAskedScreen"};
const ui_screen_t ui_MoodPickerScreen = {"MoodPickerScreen"};
const ui_screen_t ui_MoodChartScreen = {"MoodChartScreen"};
static const ui_screen_t* s_mood_open;  // Which of these is
static int s_mood_asked;                // How often the question opened
static bool s_mood_due, s_mood_history, s_mood_button;
static int s_mood_calls, s_mood_busy;   // How often Mood_Ask was called, and with something in the way
bool Mood_Ask(bool ui_busy) {
    s_mood_calls++;
    s_mood_busy += ui_busy;
    return s_mood_due && !ui_busy;
}
bool Mood_HasHistory() { return s_mood_history; }
void ui_MoodIntroScreen_set_history(bool history) { s_mood_button = history; }
static bool s_clock_known, s_date_shown;
static std::optional<Mood> s_mood_today;
static ui_mood_t s_mood_shown;
bool Clock_Now(time_t*) { return s_clock_known; }
std::optional<Mood> Mood_Today() { return s_mood_today; }
void ui_MoodPickerScreen_set_today(bool date_known, ui_mood_t mood) {
    s_date_shown = date_known;
    s_mood_shown = mood;
}
static int s_chart_refreshes, s_mood_clears;
static bool s_mood_chosen;
static std::optional<MoodWeek> s_mood_week;
static int s_weeks_ago;
void ui_MoodChartScreen_refresh() { s_chart_refreshes++; }
void ui_AppMenu_set_mood_chosen(bool chosen) { s_mood_chosen = chosen; }
std::optional<MoodWeek> Mood_Week(int weeks_ago) {
    s_weeks_ago = weeks_ago;
    return s_mood_week;
}
void Mood_Clear() { s_mood_clears++; }
static int s_screensaver_opens;
void ui_open(const ui_screen_t* screen) {
    if (screen == &ui_MoodAskedScreen) {
        CHECK(!s_screensaver);  // It would be below that
        s_mood_asked++;
        return;
    }
    CHECK(screen == &ui_Screensaver);  // The UI task opens nothing else this way
    s_screensaver = true;
    s_screensaver_opens++;
}
void ui_close_screensaver() { s_screensaver = false; }

// The app menu
static int s_menu_presses;
void ui_AppMenu_button() { s_menu_presses++; }

// The ringing screen, and the alarm service behind it
static ui_ringing_t s_ringing;
static int s_ringing_shows, s_stops, s_snoozes;
void ui_RingingScreen_show(const ui_ringing_t* ringing) {
    s_ringing = *ringing;
    s_ringing_shows++;
    s_alarm_shown = ringing->alarm;
}
void Ringing_Stop() { s_stops++; }
void Ringing_Snooze() { s_snoozes++; }

// The relax session
static bool s_relaxing;
bool ui_Relax_is_running() { return s_relaxing; }
static bool s_relax_open;  // Also a session that has ended, until its activity is gone
bool ui_Relax_is_open() { return s_relax_open; }
static bool s_relax_dark;
void ui_Relax_set_dark(bool dark) { s_relax_dark = dark; }

// The playlists screen, and the library it shows
const ui_screen_t ui_PlaylistsScreen = {"PlaylistsScreen"};
static bool s_playlists_open;
static std::vector<Playlist> s_library = {{LIBRARY_ALL_SONGS, "All songs", "/", 0}};
static int s_listings, s_playlist_sets;
static std::string s_playlists_shown;  // "number name," for each
static bool s_playlists_scanning;
static uint32_t s_playing = UI_NO_PLAYLIST;

std::vector<Playlist> Library_Playlists() {
    s_listings++;
    return s_library;
}
void ui_PlaylistsScreen_set(const ui_playlist_t* playlists, uint32_t count, bool scanning) {
    s_playlist_sets++;
    s_playlists_shown.clear();
    for (uint32_t i = 0; i < count; i++) {
        s_playlists_shown += std::to_string(playlists[i].id) + " " + playlists[i].name + ",";
    }
    s_playlists_scanning = scanning;
}
void ui_PlaylistsScreen_set_playing(uint32_t playlist) { s_playing = playlist; }

// The library screen, which asks for the songs itself
const ui_screen_t ui_LibraryScreen = {"LibraryScreen"};
static int s_song_updates_of_library;
static bool s_songs_scanning;
static uint32_t s_song_marked;
void ui_LibraryScreen_update(bool scanning) {
    s_song_updates_of_library++;
    s_songs_scanning = scanning;
}
void ui_LibraryScreen_set_playing(uint32_t song) { s_song_marked = song; }

bool ui_is_open(const ui_screen_t* screen) {
    return (screen == &ui_MessageDialog && s_open) || (screen == &ui_LowBatteryScreen && s_low_battery) ||
           (screen == &ui_PlaylistsScreen && s_playlists_open) || (screen == &ui_WifiListScreen && s_list_open) ||
           (screen == &ui_ToDoScreen && s_todo_open) || (screen == &ui_Screensaver && s_screensaver) ||
           (screen == &ui_KeyboardScreen && s_keyboard) || (screen == &ui_UploadScreen && s_upload_open) ||
           (screen == &ui_PhoneSetupScreen && s_setup_open) || (screen == &ui_ClockScreen && s_clock_open) ||
           (screen == &ui_MessagesScreen && s_mails_open) || (s_mood_open != nullptr && screen == s_mood_open);
}
bool ui_LowBatteryScreen_open(int percent, bool shutting_down, void (*closed)()) {
    if (s_open && !shutting_down) {
        return false;
    }
    s_open = false;
    s_low_battery = true;
    s_low_percent = percent;
    s_shutting_down = shutting_down;
    s_low_closed = closed;
    return true;
}
void ui_MessageDialog_open(const ui_message_t* message) {
    s_open = true;
    s_title = message->title;
    s_text = message->text;
    s_closed = message->closed;
}
void ui_MessageDialog_set_light(ui_light_t light) { s_light = light; }
void ui_MessageDialog_ignore_finger() { s_ignored++; }
void ui_drop_touch() { s_waits_for_release++; }
void Lvgl_Loop() { s_light_in_lvgl = s_light; }

static void Close(bool confirmed) {
    s_open = false;
    s_closed(confirmed);
}

static ScreenState Screen() {
    Event event;
    CHECK(Events_Latest(EVENT_SCREEN, &event));
    return event.screen;
}

static lv_indev_state_t Read(bool pressed) {
    s_pressed = pressed;
    lv_indev_data_t data = {};
    s_driver.read_cb(&s_driver, &data);
    return data.state;
}

// It takes several reads, because one can fail
static void Lift() {
    for (int i = 0; i < 4; i++) {
        Read(false);
        std::this_thread::sleep_for(40ms);
    }
}

// ---- Tests ----

// Right after Ui_Start, which drew WelcomeScreen
static void Startup_problems_show_after_the_welcome_screen() {
    CHECK(s_pictures == 1);  // Without waiting for Ui_Loop, which the other services keep waiting
    Message_Show("No SD card", "");
    CHECK(!s_open && s_startups_done == 0);
    Ui_StartupDone();
    CHECK(s_startups_done == 1);
    Ui_Loop();
    CHECK(s_open && s_title == "No SD card");
    Close(false);
}

static void A_message_wakes_the_screen() {
    for (bool question : {false, true}) {
        Display_TurnOff();
        Ui_Loop();
        CHECK(Screen() == SCREEN_OFF && s_light_in_lvgl == UI_LIGHT_OFF && !s_open);
        if (question) {
            Message_Ask("First", "", "Yes");
        } else {
            Message_Show("First", "");
        }
        CHECK(Screen() == SCREEN_OFF);  // Not while it only waits: the UI task can be busy
        Ui_Loop();
        CHECK(s_open && s_title == "First");
        CHECK(Screen() == SCREEN_ACTIVE && s_light_in_lvgl == UI_LIGHT_ON);

        // One that has to wait wakes it when its turn comes
        Display_TurnOff();
        Message_Show(question ? "Second" : "Other", "");
        Ui_Loop();
        CHECK(s_title == "First" && Screen() == SCREEN_OFF && s_light_in_lvgl == UI_LIGHT_OFF);
        Close(false);
        CHECK(s_open && s_title != "First" && Screen() == SCREEN_ACTIVE);
        Close(false);
        CHECK(!s_open);
    }
}

static void The_dialog_and_relax_know_the_light_although_the_inbox_is_full() {
    Display_Wake();
    Ui_Loop();
    CHECK(s_light_in_lvgl == UI_LIGHT_ON);
    Display_TurnOff();
    Event clock = {EVENT_CLOCK, {}};
    for (size_t i = 0; i < 2 * EventInbox::CAPACITY; i++) {
        Events_Publish(clock);
    }
    Ui_Loop();
    CHECK(s_light_in_lvgl == UI_LIGHT_OFF && s_relax_dark);
    Display_Wake();
    Ui_Loop();
    CHECK(s_light_in_lvgl == UI_LIGHT_ON && !s_relax_dark);
}

static void A_finger_that_is_kept_from_LVGL_is_not_lifted() {
    Display_Wake();
    s_ignored = s_waits_for_release = 0;
    CHECK(Read(true) == LV_INDEV_STATE_PRESSED);
    CHECK(Read(true) == LV_INDEV_STATE_PRESSED);
    CHECK(s_ignored == 0);

    // The screen turns off and on again before the UI task runs, so only the reads show it
    Display_TurnOff();
    Display_Wake();
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED);
    CHECK(s_ignored == 1 && s_waits_for_release == 1);
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED);
    CHECK(s_ignored == 2);

    Lift();
    s_ignored = 0;
    CHECK(Read(true) == LV_INDEV_STATE_PRESSED && s_ignored == 0);
    CHECK(Read(false) == LV_INDEV_STATE_RELEASED && s_ignored == 0);
    Lift();

    // The touch that wakes it
    Display_TurnOff();
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED && s_ignored == 1 && Screen() == SCREEN_ACTIVE);
    Lift();
}

static void A_screen_that_opens_shows_the_present_values() {
    Event battery = {EVENT_BATTERY, {}};
    battery.battery = {3.9f, 64};
    Event storage = {EVENT_STORAGE, {}};
    storage.storage = {STORAGE_CARD_UNREADABLE, 1, 2, true, 3, 4};
    Events_Publish(battery);
    Events_Publish(storage);
    SETTING_BRIGHTNESS.Set(35);
    SETTING_DIM_AFTER.Set(30);
    SETTING_OFF_AFTER.Set(600);
    SETTING_VOLUME.Set(7);  // The newest event is about another setting
    s_battery = s_display_brightness = s_dim_after = s_off_after = 0;
    s_storage = {};
    ui_event_opened();
    CHECK(s_version == "1.2.3" && s_battery == 64);
    CHECK(s_display_brightness == 35 && s_dim_after == 30 && s_off_after == 600);
    CHECK(s_storage.card == UI_CARD_UNREADABLE && s_storage.card_used_kb == 1 && s_storage.card_free_kb == 2);
    CHECK(s_storage.internal_ready && s_storage.internal_used_kb == 3 && s_storage.internal_free_kb == 4);

    // Changed by something else while it is open
    Ui_Loop();
    SETTING_BRIGHTNESS.Set(90);
    battery.battery.percent = BATTERY_UNKNOWN;
    Events_Publish(battery);
    Ui_Loop();
    CHECK(s_display_brightness == 90 && s_battery < 0);
}

static void The_to_do_screen_shows_the_list_and_its_changes() {
    s_todos = {{1, "A", false}, {2, "B", true}};
    ui_event_opened();  // Another screen
    CHECK(s_todos_shown.empty());
    s_todo_open = true;
    Event event = {EVENT_TODO, {}};
    Events_Publish(event);
    Ui_Loop();
    CHECK(s_todos_shown == "1-A;2+B;");
    s_todos = {{2, "B", false}};
    Events_Publish(event);
    Ui_Loop();
    CHECK(s_todos_shown == "2-B;");
    s_todos_shown.clear();
    ui_event_opened();  // Opening it again shows the list
    CHECK(s_todos_shown == "2-B;");
    s_todo_open = false;
}

static void Messages_and_how_many_are_unread_are_shown() {
    s_mails = {{2, "B", true, true}, {1, "A", false, false}};
    Events_Publish({EVENT_MAILBOX, {}});
    Ui_Loop();
    CHECK(s_home_unread == 1 && s_menu_unread == 1 && s_mails_shown.empty());  // The screen is closed
    s_home_unread = s_menu_unread = 0;
    s_mails_open = true;
    ui_event_opened();
    CHECK(s_home_unread == 1 && s_menu_unread == 1 && s_mails_shown == "2!cB;1.A;");
    s_mails = {{2, "B", false, true}};
    Events_Publish({EVENT_MAILBOX, {}});
    Ui_Loop();
    CHECK(s_home_unread == 0 && s_menu_unread == 0 && s_mails_shown == "2.cB;");
    s_mails_open = false;

    // Its page of settings
    CHECK(s_messages_on && s_ask_mood && s_bedtime == 20 * 60 + 30 && !s_messages_24_hour);
    SETTING_MESSAGES.Set(false);
    SETTING_ASK_MOOD.Set(false);
    SETTING_BEDTIME.Set(5);
    SETTING_HOUR_24.Set(true);
    Ui_Loop();
    CHECK(!s_messages_on && !s_ask_mood && s_bedtime == 5 && s_messages_24_hour);
    SETTING_HOUR_24.Set(false);
}

static void The_colour_of_the_user_is_shown() {
    ui_event_opened();  // As after the first screen is made
    CHECK(s_theme == UI_THEME_ORIGINAL);
    SETTING_THEME.Set(338);
    Ui_Loop();
    CHECK(s_theme == 338);
    s_theme = -2;
    ui_event_opened();
    CHECK(s_theme == 338);
    SETTING_THEME.Set(UI_THEME_ORIGINAL);
    Ui_Loop();
    CHECK(s_theme == UI_THEME_ORIGINAL);

    // What can unlock the colours, or end the days in a row
    for (const EventType type : {EVENT_TODO, EVENT_MAILBOX, EVENT_CLOCK_CHANGE}) {
        s_picker_refreshes = 0;
        Events_Publish({type, {}});
        Ui_Loop();
        CHECK(s_picker_refreshes == 1);
    }
}

static void Publish_Playing(uint32_t playlist, uint32_t song) {
    Event event = {EVENT_PLAYER, {}};
    event.player.state = PLAYER_PLAYING;
    event.player.playlist = playlist;
    event.player.song = song;
    Events_Publish(event);
    Ui_Loop();
}

static void Publish_Library(bool scanning, uint32_t songs) {
    s_library.front().songs = songs;
    Event event = {EVENT_LIBRARY, {}};
    event.library = {scanning, songs};
    Events_Publish(event);
    Ui_Loop();
}

static void The_playlists_screen_shows_the_library_and_the_one_in_use() {
    s_playlists_open = true;
    ui_event_opened();  // Before the library said anything
    CHECK(s_playlist_sets == 1 && s_playlists_shown.empty() && !s_playlists_scanning);

    s_playlists_open = false;
    s_listings = 0;
    Publish_Library(true, 0);
    CHECK(s_listings == 0);  // Listing sorts, so not while nobody looks

    s_playlists_open = true;
    ui_event_opened();
    CHECK(s_playlists_shown.empty() && s_playlists_scanning);
    s_library.push_back({3, "Jazz", "/Jazz", 2});
    Publish_Library(false, 2);
    CHECK(s_playlists_shown == "0 All songs,3 Jazz," && !s_playlists_scanning);

    Publish_Playing(3, 8);
    CHECK(s_playing == 3);
    Publish_Playing(LIBRARY_ALL_SONGS, 8);
    CHECK(s_playing == LIBRARY_ALL_SONGS);
    Publish_Playing(LIBRARY_ALL_SONGS, LIBRARY_NO_SONG);  // Nothing is chosen
    CHECK(s_playing == UI_NO_PLAYLIST);

    Publish_Playing(3, 8);
    s_playing = UI_NO_PLAYLIST;
    s_playlists_shown.clear();
    ui_event_opened();  // Opening it again shows the newest
    CHECK(s_playing == 3 && s_playlists_shown == "0 All songs,3 Jazz,");
    s_playlists_open = false;
}

static void The_library_screen_hears_of_the_library_and_the_player() {
    Publish_Library(true, 1);
    CHECK(s_songs_scanning);
    const int updates = s_song_updates_of_library;
    Publish_Library(false, 2);
    CHECK(s_song_updates_of_library == updates + 1 && !s_songs_scanning);

    Publish_Playing(LIBRARY_ALL_SONGS, 8);
    CHECK(s_song_marked == 8);
    Event event = {EVENT_PLAYER, {}};  // After the last song: still the song of the queue, but it does not play
    event.player.state = PLAYER_STOPPED;
    event.player.song = 8;
    Events_Publish(event);
    Ui_Loop();
    CHECK(s_song_marked == LIBRARY_NO_SONG);
}

static void Publish_Wifi(WifiState state, WifiFailure failure, bool asked) {
    Event event = {EVENT_WIFI, {}};
    event.wifi = {state, failure, asked, false, false, "Home"};
    Events_Publish(event);
    Ui_Loop();
}

static void The_status_screen_follows_what_the_user_chose() {
    s_wifi_sets = s_wifi_stops = 0;  // Earlier tests publish Wi-Fi events too
    Publish_Wifi(WIFI_CONNECTING, {}, true);
    CHECK(s_wifi_sets == 1 && s_wifi_state == UI_WIFI_CONNECTING && s_wifi_name == "Home");
    Publish_Wifi(WIFI_FAILED, WIFI_WRONG_PASSWORD, true);
    CHECK(s_wifi_state == UI_WIFI_WRONG_PASSWORD);
    Publish_Wifi(WIFI_FAILED, WIFI_NOT_FOUND, true);
    CHECK(s_wifi_state == UI_WIFI_NOT_FOUND);
    Publish_Wifi(WIFI_FAILED, WIFI_NO_INTERNET, true);
    CHECK(s_wifi_state == UI_WIFI_NO_INTERNET);
    Publish_Wifi(WIFI_CONNECTED, {}, true);
    CHECK(s_wifi_sets == 5 && s_wifi_state == UI_WIFI_CONNECTED && s_wifi_stops == 0);

    // What the device does by itself is not shown, but ends what the screen showed as connecting
    Publish_Wifi(WIFI_DISCONNECTED, {}, false);
    Publish_Wifi(WIFI_CONNECTING, {}, false);
    CHECK(s_wifi_sets == 5 && s_wifi_stops == 2);
    ui_event_opened();  // A screen that opens later does not end it
    CHECK(s_wifi_sets == 5 && s_wifi_stops == 2);
}

static void Quick_settings_shows_the_settings_and_the_connection() {
    ui_event_opened();  // Before there was any Wi-Fi event
    CHECK(s_volume == 50 && !s_muted && s_brightness == 100 && s_wifi == UI_QUICK_WIFI_DISCONNECTED);
    SETTING_VOLUME.Set(30);
    SETTING_MUTED.Set(true);
    SETTING_BRIGHTNESS.Set(60);
    Ui_Loop();
    CHECK(s_volume == 30 && s_muted && s_brightness == 60);

    // The slider is that of the headphones while they are connected
    CHECK(s_bluetooth_shows.empty());  // Without a chip there is never an event
    s_headphones = true;
    Event connected = {EVENT_BLUETOOTH, {}};
    connected.bluetooth.state = BLUETOOTH_CONNECTED;
    Events_Publish(connected);
    Ui_Loop();
    CHECK(s_volume == SETTING_HEADPHONES_VOLUME.Get() && s_volume != 30);
    CHECK(s_bluetooth_shows == std::vector<BluetoothState>{BLUETOOTH_CONNECTED});
    ui_event_opened();  // A screen that opens later shows them too
    CHECK(s_bluetooth_shows.size() == 2 && s_bluetooth_shows.back() == BLUETOOTH_CONNECTED);
    s_headphones = false;
    connected.bluetooth.state = BLUETOOTH_READY;
    Events_Publish(connected);
    Ui_Loop();
    CHECK(s_bluetooth_shows.size() == 3 && s_bluetooth_shows.back() == BLUETOOTH_READY);
    CHECK(s_volume == 30);
    SETTING_VOLUME_LIMIT.Set(80);
    SETTING_BASS.Set(2);
    SETTING_MID.Set(-1);
    SETTING_TREBLE.Set(5);
    Ui_Loop();
    CHECK(s_quick_limit == 80 && s_sound_limit == 80 && s_bass == 2 && s_mid == -1 && s_treble == 5);
    s_quick_limit = s_sound_limit = s_bass = s_mid = s_treble = 0;
    ui_event_opened();  // A page that opens later shows them too
    CHECK(s_quick_limit == 80 && s_sound_limit == 80 && s_bass == 2 && s_mid == -1 && s_treble == 5);

    Event event = {EVENT_WIFI, {}};
    event.wifi.state = WIFI_FAILED;
    event.wifi.failure = WIFI_NO_INTERNET;
    Events_Publish(event);
    Ui_Loop();
    CHECK(s_wifi == UI_QUICK_WIFI_NO_INTERNET);
    event.wifi.state = WIFI_CONNECTED;
    Events_Publish(event);
    Ui_Loop();
    CHECK(s_wifi == UI_QUICK_WIFI_CONNECTED);
    s_wifi = UI_QUICK_WIFI_DISCONNECTED;
    ui_event_opened();  // Opening it again shows the newest
    CHECK(s_wifi == UI_QUICK_WIFI_CONNECTED);
}

static void Turning_off_without_dimming_opens_no_screensaver() {
    Display_Wake();
    Ui_Loop();
    CHECK(!s_screensaver && s_mails_awake);
    Display_TurnOff();  // Turned off without dimming, such as by a long press: nothing to cover
    Ui_Loop();
    CHECK(!s_screensaver && !s_mails_awake);
    Display_Wake();
    Ui_Loop();
    CHECK(s_mails_awake);
}

static void Run_For(std::chrono::milliseconds time) {
    const auto end = std::chrono::steady_clock::now() + time;
    while (std::chrono::steady_clock::now() < end) {
        Ui_Loop();
        std::this_thread::sleep_for(5ms);
    }
}

// With the shortest time to dim, 5 seconds. Needs the display's task
static void The_screensaver_appears_when_idle_and_goes_on_a_touch() {
    s_low_battery = false;  // Left by the test before, and no message opens while it shows
    SETTING_DIM_AFTER.Set(5);
    SETTING_OFF_AFTER.Set(600);
    Display_Wake();
    s_screensaver_opens = 0;
    Run_For(4s);
    CHECK(!s_screensaver);
    Run_For(1500ms);
    CHECK(s_screensaver && Screen() == SCREEN_DIMMED && !s_mails_awake);

    // Closed by something else, such as ui_show_screen: it stays closed until the screen dims again
    ui_close_screensaver();
    Run_For(200ms);
    CHECK(!s_screensaver && s_screensaver_opens == 1);
    Display_Wake();
    Run_For(5500ms);
    CHECK(s_screensaver && s_screensaver_opens == 2);

    // The touch that wakes does nothing else
    CHECK(Read(true) == LV_INDEV_STATE_RELEASED);
    Run_For(100ms);
    CHECK(!s_screensaver && Screen() == SCREEN_ACTIVE);
    Lift();

    // A press of the button does this
    Run_For(5500ms);
    CHECK(s_screensaver);
    Display_Wake();
    Run_For(100ms);
    CHECK(!s_screensaver);

    // It stays when the backlight goes off, and goes when something wakes the screen, such as a message
    Run_For(5500ms);
    CHECK(s_screensaver);
    Display_TurnOff();
    Run_For(100ms);
    CHECK(s_screensaver && Screen() == SCREEN_OFF);
    Message_Show("Wake", "");
    Run_For(100ms);
    CHECK(!s_screensaver && Screen() == SCREEN_ACTIVE && s_open);
    Close(false);
}

static void The_screensaver_does_not_appear_while_typing() {
    SETTING_DIM_AFTER.Set(5);
    SETTING_OFF_AFTER.Set(600);
    Display_Wake();
    s_keyboard = true;
    Run_For(6s);
    CHECK(!s_screensaver && Screen() == SCREEN_ACTIVE);

    // The idle time starts again when the keyboard closes
    s_keyboard = false;
    Run_For(4s);
    CHECK(!s_screensaver);
    Run_For(1500ms);
    CHECK(s_screensaver);
    Display_Wake();
    Run_For(100ms);
}

static void The_radio_stations_follow_the_radio_and_the_connection() {
    for (const EventType type : {EVENT_RADIO, EVENT_WIFI}) {
        const int shows = s_station_shows;
        Events_Publish({type, {}});
        Ui_Loop();
        CHECK(s_station_shows == shows + 1);
    }
    s_station_answers.clear();
    s_headphones_answers.clear();
    const uint32_t question = Message_Ask("Remove station?", "", "Remove");
    Ui_Loop();
    Close(true);
    Ui_Loop();
    CHECK(s_station_answers.size() == 1 && s_station_answers[0].question == question && s_station_answers[0].confirmed);
    CHECK(s_headphones_answers.size() == 1 && s_headphones_answers[0].question == question);  // It gets every answer too
}

static void The_screensaver_does_not_appear_during_a_relax_session() {
    SETTING_DIM_AFTER.Set(5);
    SETTING_OFF_AFTER.Set(600);
    Display_Wake();
    s_relaxing = true;
    Run_For(17s);  // Longer than one hold and the time to dim together, so it is renewed
    CHECK(!s_screensaver && Screen() == SCREEN_ACTIVE);

    // The idle time starts again when the session ends
    s_relaxing = false;
    Run_For(4s);
    CHECK(!s_screensaver);
    Run_For(1500ms);
    CHECK(s_screensaver);
    Display_Wake();
    Run_For(100ms);
}

static void The_home_screen_follows_the_music_the_battery_and_the_connection() {
    for (const EventType type : {EVENT_PLAYER, EVENT_LIBRARY, EVENT_COVER, EVENT_RADIO}) {
        const int shows = s_music_shows;
        Events_Publish({type, {}});
        Ui_Loop();
        CHECK(s_music_shows == shows + 1);
    }
    const int shows = s_music_shows;
    ui_event_opened();
    CHECK(s_music_shows > shows);

    Event battery = {EVENT_BATTERY, {}};
    battery.battery = {3.7f, 41};
    Events_Publish(battery);
    Event wifi = {EVENT_WIFI, {}};
    wifi.wifi.state = WIFI_CONNECTED;
    Events_Publish(wifi);
    Ui_Loop();
    CHECK(s_home_battery == 41 && s_home_wifi == UI_QUICK_WIFI_CONNECTED);
}

static void The_cover_flow_hears_of_the_library_covers_and_player() {
    s_album_updates = s_cover_updates = s_song_updates = 0;
    Event library = {EVENT_LIBRARY, {}};
    library.library = {true, 3};
    Events_Publish(library);
    Events_Publish(Event{EVENT_COVER, {}});
    Events_Publish(Event{EVENT_PLAYER, {}});
    Ui_Loop();
    CHECK(s_album_updates == 1 && s_scanning && s_cover_updates == 1 && s_song_updates == 1);
    ui_event_opened();  // A screen that opens gets the newest of each
    CHECK(s_album_updates == 2 && s_cover_updates == 2 && s_song_updates == 2);
}

static void Publish_List(bool scanning) {
    Event event = {EVENT_WIFI_LIST, {}};
    event.wifi_list = {scanning};
    Events_Publish(event);
    Ui_Loop();
}

static void The_list_screen_gets_the_networks() {
    s_networks = {{"Home", 3, WIFI_PASSWORD, true, true, true},
                  {"Cafe", 1, WIFI_OPEN, false, false, true},
                  {"A name that is exactly 32 bytes!", 2, WIFI_UNSUPPORTED, false, false, true},
                  {"Away", 0, WIFI_PASSWORD, true, false, false}};
    s_list_sets = 0;
    Publish_List(true);
    CHECK(s_list_sets == 0);  // Not while it is closed

    s_list_open = true;
    ui_event_opened();  // Opening it shows the newest
    CHECK(s_list_sets == 1 && s_list_scanning && s_list.size() == 4);
    if (s_list.size() == 4) {
        CHECK(std::string(s_list[0].name) == "Home" && s_list[0].level == 3 && s_list[0].secured);
        CHECK(s_list[0].saved && s_list[0].connected && s_list[0].supported && s_list[0].in_range);
        CHECK(!s_list[1].secured && s_list[1].supported && !s_list[1].saved && !s_list[1].connected);
        CHECK(std::string(s_list[2].name) == "A name that is exactly 32 bytes!" && !s_list[2].supported);
        CHECK(s_list[2].secured);
        CHECK(s_list[3].saved && !s_list[3].in_range && s_list[3].level == 0);
    }

    s_networks.resize(1);
    Publish_List(false);
    CHECK(s_list_sets == 2 && !s_list_scanning && s_list.size() == 1);
    s_list_open = false;
}

static void A_network_is_forgotten_only_after_a_yes() {
    if (s_open) {
        Close(false);  // Left by the test before
        Ui_Loop();
    }
    for (bool yes : {false, true}) {
        ui_event_wifi_forget("Home", true);
        CHECK(!s_open && s_forgotten.empty());
        Ui_Loop();
        CHECK(s_open && s_title == "Forget network?" && s_text == "I will forget the password of Home.");
        Close(yes);
        Ui_Loop();
        CHECK(s_forgotten.size() == (yes ? 1u : 0u));
    }
    CHECK(s_forgotten.size() == 1 && s_forgotten[0] == "Home");

    // An open network has no password, and the yes to another question forgets nothing
    s_forgotten.clear();
    ui_event_wifi_forget("Cafe", false);
    Ui_Loop();
    CHECK(s_text == "I will forget the network Cafe.");
    Close(false);
    Ui_Loop();
    Message_Ask("Factory reset?", "", "Erase");
    Ui_Loop();
    Close(true);
    Ui_Loop();
    CHECK(s_forgotten.empty());
}

static void Times_follow_the_12_or_24_hour_setting_and_the_minute() {
    ui_event_opened();
    Ui_Loop();
    CHECK(!s_clock_24_hour && !s_alarm_24_hour && !s_repeat_24_hour && !s_clock_page_24_hour);

    s_zone_refreshes = 0;
    SETTING_HOUR_24.Set(true);
    Ui_Loop();
    CHECK(s_clock_24_hour && s_alarm_24_hour && s_repeat_24_hour && s_clock_page_24_hour && s_zone_refreshes == 1);
    CHECK(s_alarm_list_24_hour);

    // A screen that opens gets it too
    s_clock_24_hour = s_alarm_24_hour = s_repeat_24_hour = s_clock_page_24_hour = false;
    ui_event_opened();
    CHECK(s_clock_24_hour && s_alarm_24_hour && s_repeat_24_hour && s_clock_page_24_hour);

    // Once a minute, and not every second
    s_zone_refreshes = s_clock_page_refreshes = 0;
    Event clock = {EVENT_CLOCK, {}};
    Events_Publish(clock);
    Ui_Loop();
    CHECK(s_zone_refreshes == 0 && s_clock_page_refreshes == 0);
    Event change = {EVENT_CLOCK_CHANGE, {}};
    change.clock_change = {false, true, false};
    Events_Publish(change);
    Ui_Loop();
    CHECK(s_zone_refreshes == 1 && s_clock_page_refreshes == 1);
    SETTING_HOUR_24.Set(false);
    Ui_Loop();
    CHECK(!s_clock_24_hour && !s_alarm_24_hour && !s_repeat_24_hour && !s_clock_page_24_hour);
}

// Reading it copies names, so nobody asks while no clock is there
static void The_clock_shows_the_next_event() {
    Events_Publish({EVENT_CLOCK, {}});
    Ui_Loop();
    CHECK(s_calendar_asked == 0 && s_event_shown == nullptr);
    s_clock_open = true;
    ui_event_opened();
    Ui_Loop();
    CHECK(s_calendar_asked >= 1 && std::string(s_event_shown) == "Lecture");  // At once, not a second later
    const int before = s_calendar_asked;
    Events_Publish({EVENT_CLOCK, {}});
    Ui_Loop();
    CHECK(s_calendar_asked == before + 1);
    s_clock_open = false;
}

static void The_timer_screen_gets_the_last_custom_time() {
    ui_event_opened();
    CHECK(s_timer_custom == 15 * 60);
    SETTING_TIMER_CUSTOM.Set(4679);
    Ui_Loop();
    CHECK(s_timer_custom == 4679);
}

// With the shortest times: dimmed after 5 seconds and off after 10
static void A_question_does_not_keep_the_screen_on() {
    SETTING_DIM_AFTER.Set(5);
    SETTING_OFF_AFTER.Set(10);
    CHECK(Display_Start());
    Message_Ask("Forgotten", "", "Yes");
    bool dimmed = false;
    const auto start = std::chrono::steady_clock::now();
    while (s_light_in_lvgl != UI_LIGHT_OFF && std::chrono::steady_clock::now() - start < 15s) {
        Ui_Loop();
        dimmed = dimmed || s_light_in_lvgl == UI_LIGHT_DIMMED;
        std::this_thread::sleep_for(5ms);
    }
    CHECK(std::chrono::steady_clock::now() - start > 9s);
    CHECK(dimmed && s_light_in_lvgl == UI_LIGHT_OFF && s_open && s_title == "Forgotten");
}

static void Publish_Low_Battery(uint32_t number, int percent, bool shutting_down) {
    Event event = {EVENT_LOW_BATTERY, {}};
    event.low_battery = {number, (uint8_t)percent, shutting_down};
    Events_Publish(event);
}

static void Dismiss_Warning() {
    s_low_battery = false;
    s_low_closed();
}

static void A_low_battery_warning_wakes_the_screen_and_shows_once() {
    if (s_open) {
        Close(false);  // Left by the test before
    }
    Display_TurnOff();
    Ui_Loop();
    Publish_Low_Battery(1, 20, false);
    Ui_Loop();
    CHECK(s_low_battery && s_low_percent == 20 && !s_shutting_down);
    CHECK(Screen() == SCREEN_ACTIVE);
    // A message waits while it shows, and follows when it closes
    Message_Show("Later", "");
    Ui_Loop();
    CHECK(!s_open);
    Dismiss_Warning();
    CHECK(s_open && s_title == "Later");
    Close(false);
    Ui_Loop();
    CHECK(!s_low_battery);  // Only once

    // It waits for a message, also when the inbox overflows with other events in the meantime
    Message_Show("First", "");
    Ui_Loop();
    Publish_Low_Battery(2, 10, false);
    Event clock = {EVENT_CLOCK, {}};
    for (size_t i = 0; i < 2 * EventInbox::CAPACITY; i++) {
        Events_Publish(clock);
    }
    Ui_Loop();
    CHECK(s_open && !s_low_battery);
    Close(false);
    Ui_Loop();
    CHECK(s_low_battery && s_low_percent == 10);
    Dismiss_Warning();

    // Saying good night does not wait
    Message_Ask("Question", "", "Yes");
    Ui_Loop();
    CHECK(s_open);
    Display_TurnOff();
    Publish_Low_Battery(3, 3, true);
    Ui_Loop();
    CHECK(s_low_battery && s_shutting_down && !s_open && Screen() == SCREEN_ACTIVE);
}

static void Only_a_single_press_is_for_the_menu() {
    const int before = s_menu_presses;
    for (const PressKind kind : {PRESS_DOUBLE, PRESS_LONG}) {
        Event event = {EVENT_BUTTON, {}};
        event.button = {BUTTON_BOOT, kind};
        Events_Publish(event);
    }
    Ui_Loop();
    CHECK(s_menu_presses == before);
    Event event = {EVENT_BUTTON, {}};
    event.button = {BUTTON_BOOT, PRESS_SINGLE};
    Events_Publish(event);
    Ui_Loop();
    CHECK(s_menu_presses == before + 1);
    Ui_Loop();  // Once for each press
    CHECK(s_menu_presses == before + 1);
}

static void Publish_Alarm(bool alarm, bool timer, uint32_t list = 0) {
    Event event = {EVENT_ALARM, {}};
    event.alarm = {alarm, timer, 6, 30, list};
    Events_Publish(event);
}

static void The_alarm_list_hears_of_the_alarms_the_minute_and_the_answers() {
    s_alarm_shows = 0;
    ui_event_opened();  // Also before the alarm service has said anything
    CHECK(s_alarm_shows > 0);
    Ui_Loop();

    s_alarm_shows = 0;
    Publish_Alarm(false, false, 7);
    Ui_Loop();
    CHECK(s_alarm_shows == 1);
    Event change = {EVENT_CLOCK_CHANGE, {}};  // The first time, or another minute
    change.clock_change = {true, true, true};
    Events_Publish(change);
    Ui_Loop();
    CHECK(s_alarm_shows == 2);

    Event answer = {EVENT_ANSWER, {}};
    answer.answer = {12345, true};
    Events_Publish(answer);
    Ui_Loop();
    CHECK(s_alarm_answer.question == 12345 && s_alarm_answer.confirmed);
}

static void The_ringing_screen_follows_what_rings() {
    SETTING_HOUR_24.Set(false);
    Ui_Loop();
    const int before = s_ringing_shows;
    Publish_Alarm(false, false, 1);  // Only the list of alarms changed
    Ui_Loop();
    CHECK(s_ringing_shows == before);

    Publish_Alarm(true, false, 1);
    Ui_Loop();
    CHECK(s_ringing_shows == before + 1 && s_ringing.alarm && !s_ringing.timer);
    CHECK(s_ringing.hour == 6 && s_ringing.minute == 30 && !s_ringing.hour_24);
    Publish_Alarm(true, false, 2);  // The same again, to the eye
    Ui_Loop();
    Ui_Loop();
    CHECK(s_ringing_shows == before + 1);

    SETTING_HOUR_24.Set(true);
    Ui_Loop();
    CHECK(s_ringing_shows == before + 2 && s_ringing.hour_24);

    // The timer joins, and says for how long it was set, also with a full inbox
    Event timer = {EVENT_TIMER, {}};
    timer.timer = {TIMER_RINGING, 600, 0};
    Events_Publish(timer);
    Publish_Alarm(true, true, 2);
    Event clock = {EVENT_CLOCK, {}};
    for (size_t i = 0; i < 2 * EventInbox::CAPACITY; i++) {
        Events_Publish(clock);
    }
    Ui_Loop();
    CHECK(s_ringing_shows == before + 3 && s_ringing.alarm && s_ringing.timer && s_ringing.timer_seconds == 600);

    ui_event_ringing_stop();
    ui_event_ringing_snooze();
    CHECK(s_stops == 1 && s_snoozes == 1);

    Publish_Alarm(false, false, 2);
    Ui_Loop();
    CHECK(s_ringing_shows == before + 4 && !s_ringing.alarm && !s_ringing.timer);
    SETTING_HOUR_24.Set(false);
    Ui_Loop();
    CHECK(s_ringing_shows == before + 4);  // Nothing is shown, so nothing changes
}

static void An_alarm_that_wakes_the_screen_shows_before_messages_count_as_seen() {
    Display_TurnOff();
    Ui_Loop();
    CHECK(!s_mails_awake);
    s_alarm_shown_first = false;
    Publish_Alarm(true, false);  // In this order, as the alarm service does
    Display_Wake();
    Ui_Loop();
    CHECK(s_mails_awake && s_alarm_shown_first);
    Publish_Alarm(false, false);
    Ui_Loop();
    CHECK(!s_alarm_shown);
}

static void Any_press_while_something_rings_snoozes_and_is_not_for_the_menu() {
    const int menu = s_menu_presses;
    const int snoozes = s_snoozes;
    for (const PressKind kind : {PRESS_SINGLE, PRESS_DOUBLE, PRESS_LONG}) {
        Event event = {EVENT_BUTTON, {}};
        event.button = {BUTTON_BOOT, kind, true};
        Events_Publish(event);
    }
    Ui_Loop();
    CHECK(s_snoozes == snoozes + 3 && s_menu_presses == menu);
}

static void Publish_Upload() {
    Event event = {EVENT_UPLOAD, {}};
    event.upload = s_upload.status;
    Events_Publish(event);
    Ui_Loop();
}

static void Put_Card(CardState card) {
    Event event = {EVENT_PLAYER, {}};
    event.player.card = card;
    Events_Publish(event);
    Ui_Loop();
}

static void The_upload_screen_follows_uploads_and_the_card() {
    Put_Card(STORAGE_CARD_READY);
    s_upload = {};
    s_upload.status.state = UPLOAD_STARTING;
    Publish_Upload();
    CHECK(s_upload_sets == 0);  // Not open
    s_upload_open = true;
    ui_event_opened();
    CHECK(s_upload_sets > 0 && s_upload_state == UI_UPLOAD_STARTING);

    s_upload.status.state = UPLOAD_ON;
    s_upload.pin = "123456";
    Publish_Upload();
    CHECK(s_upload_state == UI_UPLOAD_STARTING);  // No address yet
    s_upload.address = "http://10.0.0.5";
    Publish_Upload();
    CHECK(s_upload_state == UI_UPLOAD_READY && s_upload_texts == "http://10.0.0.5 123456    0");
    s_upload.hotspot = true;
    s_upload.network = "Mine";
    s_upload.password = "secret";
    Publish_Upload();
    CHECK(s_upload_state == UI_UPLOAD_HOTSPOT && s_upload_texts == "http://10.0.0.5 123456 Mine secret  0");

    s_upload.file = "song.flac";
    s_upload.status.receiving = true;
    s_upload.status.received = 3000000000U;
    s_upload.status.size = 4000000000U;
    s_upload.status.files = 2;
    Publish_Upload();
    CHECK(s_upload_state == UI_UPLOAD_RECEIVING && s_upload_percent == 75);
    CHECK(s_upload_texts == "http://10.0.0.5 123456 Mine secret song.flac 2");
    s_upload.status.receiving = false;

    Put_Card(STORAGE_CARD_NONE);
    CHECK(s_upload_state == UI_UPLOAD_NO_CARD);
    Put_Card(STORAGE_CARD_UNREADABLE);
    CHECK(s_upload_state == UI_UPLOAD_UNREADABLE_CARD);
    Put_Card(STORAGE_CARD_READY);
    CHECK(s_upload_state == UI_UPLOAD_HOTSPOT);
}

static void The_upload_screen_closes_when_uploads_end() {
    CHECK(s_upload_stops == 0);
    s_upload = {};  // UPLOAD_OFF
    Event off = {EVENT_UPLOAD, {}};
    Events_Publish(off);
    Event clock = {EVENT_CLOCK, {}};
    for (size_t i = 0; i < 2 * EventInbox::CAPACITY; i++) {  // Pushes it out of the inbox
        Events_Publish(clock);
    }
    Ui_Loop();
    Ui_Loop();
    CHECK(s_upload_stops == 1 && !s_open);

    s_upload_open = false;
    Ui_Loop();
    s_upload.status.state = UPLOAD_STARTING;
    Publish_Upload();
    s_upload_open = true;
    Ui_Loop();
    CHECK(s_upload_stops == 1);
    s_upload.status.state = UPLOAD_SERVER_FAILED;
    Publish_Upload();
    Ui_Loop();
    CHECK(s_upload_stops == 2 && s_open && s_title == "Upload failed");
    Close(false);
    Ui_Loop();
    CHECK(!s_open);  // Once is enough
    s_upload_open = false;
    Ui_Loop();
}

static void Publish_Setup(SetupState state, WifiFailure failure = {}) {
    s_setup.status = {state, failure};
    Event event = {EVENT_SETUP, {}};
    event.setup = s_setup.status;
    Events_Publish(event);
    Ui_Loop();
}

static void The_phone_setup_screen_follows_the_setup() {
    Publish_Setup(SETUP_STARTING);
    CHECK(s_setup_sets == 0);  // It is closed
    s_setup_open = true;
    ui_event_opened();
    CHECK(s_setup_sets == 1 && s_setup_state == UI_SETUP_STARTING);
    s_setup = {{}, "Mika-abcd", "own-password", "http://192.168.4.1", "Home"};
    Publish_Setup(SETUP_WAITING);
    CHECK(s_setup_state == UI_SETUP_WAITING && s_setup_texts == "Mika-abcd own-password http://192.168.4.1 Home");
    Publish_Setup(SETUP_PHONE);
    CHECK(s_setup_state == UI_SETUP_PHONE);
    Publish_Setup(SETUP_JOINING);
    CHECK(s_setup_state == UI_SETUP_JOINING);
    Publish_Setup(SETUP_FAILED, WIFI_NOT_FOUND);
    CHECK(s_setup_state == UI_SETUP_FAILED && s_setup_failure == UI_WIFI_NOT_FOUND);
    Publish_Setup(SETUP_FAILED, WIFI_WRONG_PASSWORD);
    CHECK(s_setup_failure == UI_WIFI_WRONG_PASSWORD && s_setup_ends.empty() && s_setup_sets == 6);

    Publish_Setup(SETUP_JOINED);
    Ui_Loop();
    CHECK(s_setup_ends == "joined;" && s_setup_sets == 6 && !s_open);  // Once
    for (const SetupState state : {SETUP_OFF, SETUP_BROKEN}) {
        s_setup_ends.clear();
        s_setup_open = false;
        Publish_Setup(SETUP_STARTING);
        s_setup_open = true;
        Ui_Loop();
        CHECK(s_setup_ends.empty());
        Publish_Setup(state);
        Ui_Loop();
        CHECK(s_setup_ends == "back;" && s_open == (state == SETUP_BROKEN));
    }
    CHECK(s_title == "Setup failed");
    Close(false);
    s_setup_open = false;
    Ui_Loop();
}

static void Ringing_does_not_disturb_the_upload_screen() {
    s_upload = {};
    s_upload.status.state = UPLOAD_ON;
    s_upload.status.receiving = true;
    s_upload.status.received = 10;
    s_upload.status.size = 100;
    Publish_Upload();
    s_upload_open = true;
    ui_event_opened();
    CHECK(s_upload_state == UI_UPLOAD_RECEIVING && s_upload_percent == 10);

    const int stops = s_upload_stops;
    const int menu = s_menu_presses;
    Publish_Alarm(true, false);
    Ui_Loop();
    CHECK(s_ringing.alarm);
    s_upload.status.received = 50;
    Publish_Upload();
    CHECK(s_upload_percent == 50);  // Below the ringing screen
    Event button = {EVENT_BUTTON, {}};
    button.button = {BUTTON_BOOT, PRESS_SINGLE, true};
    Events_Publish(button);
    Ui_Loop();
    CHECK(s_menu_presses == menu && s_upload_stops == stops);  // The menu would end the upload

    const int shows = s_ringing_shows;
    s_upload = {};  // UPLOAD_OFF
    Publish_Upload();
    Ui_Loop();
    CHECK(s_upload_stops == stops + 1 && s_ringing_shows == shows && s_ringing.alarm);
    Publish_Alarm(false, false);
    s_upload_open = false;
    Ui_Loop();
    CHECK(!s_ringing.alarm);
}

// Turns the screen off and on, as a touch or the button does
static void Sleep_And_Wake() {
    Display_TurnOff();
    Ui_Loop();
    Display_Wake();
    Ui_Loop();
}

static void The_mood_question_opens_when_the_screen_wakes() {
    s_mood_due = true;
    s_mood_calls = s_mood_busy = s_mood_asked = 0;
    Ui_Loop();
    CHECK(s_mood_calls == 0);  // It has been on all the time
    Display_TurnOff();
    Ui_Loop();
    CHECK(s_mood_calls == 0);
    Display_Wake();
    Ui_Loop();
    Ui_Loop();
    CHECK(s_mood_calls == 1 && s_mood_asked == 1);  // Once for each wake

    s_mood_due = false;
    Sleep_And_Wake();
    CHECK(s_mood_calls == 2 && s_mood_asked == 1);

    // From dimmed too, once the screensaver is gone
    s_mood_due = true;
    SETTING_DIM_AFTER.Set(5);
    SETTING_OFF_AFTER.Set(600);
    Run_For(5500ms);
    CHECK(s_screensaver && s_mood_asked == 1);
    Display_Wake();
    Ui_Loop();
    CHECK(!s_screensaver && s_mood_asked == 2);
}

static void The_mood_question_does_not_interrupt() {
    s_mood_due = true;
    s_mood_calls = s_mood_busy = s_mood_asked = 0;
    s_keyboard = true;
    Sleep_And_Wake();
    CHECK(s_mood_calls == 1 && s_mood_busy == 1);
    s_keyboard = false;
    Ui_Loop();
    CHECK(s_mood_calls == 1);  // Not as soon as the user is done, but at the next wake

    // A message that wakes the screen, and one that was open already
    Display_TurnOff();
    Ui_Loop();
    Message_Show("Wake", "");
    Ui_Loop();
    CHECK(s_open && Screen() == SCREEN_ACTIVE && s_mood_calls == 2 && s_mood_busy == 2);
    Sleep_And_Wake();
    CHECK(s_mood_busy == 3);
    Close(false);

    Display_TurnOff();
    Ui_Loop();
    Publish_Low_Battery(100, 10, false);
    Ui_Loop();
    CHECK(s_low_battery && Screen() == SCREEN_ACTIVE && s_mood_calls == 4 && s_mood_busy == 4);
    Dismiss_Warning();

    // The button can turn the screen off and on during a relax session, which may have ended in the dark
    s_relax_open = true;
    Sleep_And_Wake();
    CHECK(s_mood_calls == 5 && s_mood_busy == 5);
    s_relax_open = false;

    // While the user looks at moods, it does not even count as asked
    for (const ui_screen_t* screen : {&ui_MoodPickerScreen, &ui_MoodChartScreen}) {
        s_mood_open = screen;
        Sleep_And_Wake();
        CHECK(s_mood_calls == 5 && s_mood_asked == 0);
    }
    // The question that the user opened stays, and counts
    s_mood_open = &ui_MoodIntroScreen;
    Sleep_And_Wake();
    CHECK(s_mood_calls == 6 && s_mood_busy == 5 && s_mood_asked == 0);
    s_mood_open = nullptr;
    Sleep_And_Wake();
    CHECK(s_mood_asked == 1);
    s_mood_due = false;
}

static void The_mood_intro_gets_its_button_when_there_is_history() {
    ui_event_opened();
    CHECK(!s_mood_button);
    s_mood_history = true;
    ui_event_opened();
    CHECK(s_mood_button);
}

static void The_mood_picker_follows_the_date_and_the_mood() {
    ui_event_opened();
    CHECK(!s_date_shown && s_mood_shown == UI_MOOD_NONE);

    // The time becomes known while it is open
    s_clock_known = true;
    Events_Publish({EVENT_CLOCK_CHANGE, {}});
    Ui_Loop();
    CHECK(s_date_shown && s_mood_shown == UI_MOOD_NONE);

    // A mood is chosen
    static const struct {
        Mood mood;
        ui_mood_t shown;
    } MOODS[] = {{MOOD_SAD, UI_MOOD_SAD}, {MOOD_NEUTRAL, UI_MOOD_NEUTRAL}, {MOOD_HAPPY, UI_MOOD_HAPPY}};
    for (const auto& [mood, shown] : MOODS) {
        s_mood_today = mood;
        Events_Publish({EVENT_MOOD, {}});
        Ui_Loop();
        CHECK(s_mood_shown == shown && s_mood_chosen);
    }
    s_mood_shown = UI_MOOD_NONE;
    ui_event_opened();
    CHECK(s_date_shown && s_mood_shown == UI_MOOD_HAPPY);

    // Midnight
    s_mood_today.reset();
    s_chart_refreshes = 0;
    Events_Publish({EVENT_CLOCK_CHANGE, {}});
    Ui_Loop();
    CHECK(s_date_shown && s_mood_shown == UI_MOOD_NONE && !s_mood_chosen && s_chart_refreshes == 1);
}

static void The_mood_chart_gets_its_weeks() {
    ui_mood_week_t week = {};
    CHECK(!ui_event_mood_week(0, &week));
    s_mood_week = MoodWeek{};
    s_mood_week->monday = std::chrono::year(2026) / 12 / 28;
    s_mood_week->moods = {MOOD_SAD, std::nullopt, MOOD_NEUTRAL, MOOD_HAPPY};
    s_mood_week->days = 4;
    s_mood_week->earlier = true;
    CHECK(ui_event_mood_week(2, &week) && s_weeks_ago == 2);
    CHECK(week.days == 4 && week.earlier && !week.present);
    CHECK(week.moods[0] == UI_MOOD_SAD && week.moods[1] == UI_MOOD_NONE && week.moods[2] == UI_MOOD_NEUTRAL &&
          week.moods[3] == UI_MOOD_HAPPY && week.moods[4] == UI_MOOD_NONE);
    CHECK(week.first.month == 12 && week.first.day == 28 && week.last.month == 1 && week.last.day == 3);
}

static void Moods_are_cleared_only_after_a_yes() {
    if (s_open) {
        Close(false);  // Left by the test before
        Ui_Loop();
    }
    s_forgotten.clear();
    for (const bool yes : {false, true}) {
        ui_event_clear_moods();
        ui_event_clear_moods();  // The same question
        Ui_Loop();
        CHECK(s_open && s_title == "Clear moods?" && s_mood_clears == 0);
        CHECK(s_text == "This erases every mood you have saved. I cannot bring them back.");
        Close(yes);
        Ui_Loop();
        CHECK(!s_open && s_mood_clears == (yes ? 1 : 0) && s_forgotten.empty());
    }

    // The yes to another question clears nothing
    ui_event_wifi_forget("Home", true);
    Ui_Loop();
    Close(true);
    Ui_Loop();
    CHECK(s_mood_clears == 1 && s_forgotten.size() == 1);
}

int main() {
    g_started = true;  // See refusing_mutex.h
    CHECK(Ui_Start());
    Display_Wake();
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Startup_problems_show_after_the_welcome_screen);
    RUN(A_message_wakes_the_screen);
    RUN(The_dialog_and_relax_know_the_light_although_the_inbox_is_full);
    RUN(A_finger_that_is_kept_from_LVGL_is_not_lifted);
    RUN(Quick_settings_shows_the_settings_and_the_connection);
    RUN(The_status_screen_follows_what_the_user_chose);
    RUN(The_playlists_screen_shows_the_library_and_the_one_in_use);
    RUN(The_library_screen_hears_of_the_library_and_the_player);
    RUN(A_screen_that_opens_shows_the_present_values);
    RUN(Times_follow_the_12_or_24_hour_setting_and_the_minute);
    RUN(The_clock_shows_the_next_event);
    RUN(The_timer_screen_gets_the_last_custom_time);
    RUN(The_to_do_screen_shows_the_list_and_its_changes);
    RUN(Messages_and_how_many_are_unread_are_shown);
    RUN(The_colour_of_the_user_is_shown);
    RUN(The_home_screen_follows_the_music_the_battery_and_the_connection);
    RUN(The_radio_stations_follow_the_radio_and_the_connection);
    RUN(The_cover_flow_hears_of_the_library_covers_and_player);
    RUN(The_list_screen_gets_the_networks);
    RUN(A_network_is_forgotten_only_after_a_yes);
    RUN(Turning_off_without_dimming_opens_no_screensaver);
    RUN(A_question_does_not_keep_the_screen_on);
    RUN(A_low_battery_warning_wakes_the_screen_and_shows_once);
    RUN(The_screensaver_appears_when_idle_and_goes_on_a_touch);
    RUN(The_screensaver_does_not_appear_while_typing);
    RUN(The_screensaver_does_not_appear_during_a_relax_session);
    RUN(Only_a_single_press_is_for_the_menu);
    RUN(The_alarm_list_hears_of_the_alarms_the_minute_and_the_answers);
    RUN(The_ringing_screen_follows_what_rings);
    RUN(An_alarm_that_wakes_the_screen_shows_before_messages_count_as_seen);
    RUN(Any_press_while_something_rings_snoozes_and_is_not_for_the_menu);
    RUN(The_upload_screen_follows_uploads_and_the_card);
    RUN(The_upload_screen_closes_when_uploads_end);
    RUN(Ringing_does_not_disturb_the_upload_screen);
    RUN(The_phone_setup_screen_follows_the_setup);
    RUN(The_mood_question_opens_when_the_screen_wakes);
    RUN(The_mood_question_does_not_interrupt);
    RUN(The_mood_intro_gets_its_button_when_there_is_history);
    RUN(The_mood_picker_follows_the_date_and_the_mood);
    RUN(The_mood_chart_gets_its_weeks);
    RUN(Moods_are_cleared_only_after_a_yes);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The display's task is still running
}
