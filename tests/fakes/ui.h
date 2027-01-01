// Stands in for LVGL and main/ui for the tests: only what UiTask.cpp, NowPlaying.cpp, AlarmList.cpp, StationList.cpp and
// HeadphonesList.cpp use
#pragma once
#include <cstdint>

enum lv_indev_state_t { LV_INDEV_STATE_RELEASED, LV_INDEV_STATE_PRESSED };
#define LV_INDEV_STATE_REL LV_INDEV_STATE_RELEASED
#define LV_INDEV_STATE_PR LV_INDEV_STATE_PRESSED

struct lv_indev_data_t {
    lv_indev_state_t state;
};
struct lv_indev_drv_t {
    void (*read_cb)(lv_indev_drv_t* driver, lv_indev_data_t* data);
};
struct lv_indev_t {
    lv_indev_drv_t* driver;
};
lv_indev_t* lv_indev_get_next(lv_indev_t* indev);

struct ui_screen_t {
    const char* name;
};
struct ui_message_t {
    const char* title;
    const char* text;
    const char* button;
    const char* cancel;
    void (*closed)(bool confirmed);
};
enum ui_wifi_state_t {
    UI_WIFI_CONNECTING,
    UI_WIFI_CONNECTED,
    UI_WIFI_WRONG_PASSWORD,
    UI_WIFI_NOT_FOUND,
    UI_WIFI_NO_INTERNET,
};
enum ui_card_t { UI_CARD_READY, UI_CARD_NONE, UI_CARD_UNREADABLE, UI_CARD_UNKNOWN };
struct ui_storage_t {
    ui_card_t card;
    uint32_t card_used_kb, card_free_kb;
    bool internal_ready;
    uint32_t internal_used_kb, internal_free_kb;
};
enum ui_light_t { UI_LIGHT_ON, UI_LIGHT_DIMMED, UI_LIGHT_OFF };

struct ui_wifi_network_t {
    char name[33];
    uint8_t level;
    bool secured;
    bool supported;
    bool saved;
    bool connected;
    bool in_range;
};

extern const ui_screen_t ui_WifiListScreen;
void ui_WifiListScreen_set(const ui_wifi_network_t* networks, int count, bool scanning);
void ui_event_wifi_forget(const char* name, bool password);

enum ui_upload_state_t {
    UI_UPLOAD_STARTING,
    UI_UPLOAD_READY,
    UI_UPLOAD_HOTSPOT,
    UI_UPLOAD_RECEIVING,
    UI_UPLOAD_NO_CARD,
    UI_UPLOAD_UNREADABLE_CARD,
};
struct ui_upload_t {
    ui_upload_state_t state;
    const char* address;
    const char* pin;
    const char* network;
    const char* password;
    const char* file;
    int percent;
    int files;
};
extern const ui_screen_t ui_UploadScreen;
void ui_UploadScreen_set(const ui_upload_t* upload);
void ui_UploadScreen_stopped();

enum ui_setup_state_t { UI_SETUP_STARTING, UI_SETUP_WAITING, UI_SETUP_PHONE, UI_SETUP_JOINING, UI_SETUP_FAILED };
struct ui_setup_t {
    ui_setup_state_t state;
    ui_wifi_state_t failure;
    const char* network;
    const char* password;
    const char* address;
    const char* chosen;
};
extern const ui_screen_t ui_PhoneSetupScreen;
void ui_PhoneSetupScreen_set(const ui_setup_t* setup);
void ui_PhoneSetupScreen_ended(bool joined);

extern const ui_screen_t ui_MessageDialog;
void ui_init();
void ui_startup_done();
struct lv_disp_t;
void lv_refr_now(lv_disp_t* disp);
bool ui_is_open(const ui_screen_t* screen);
void ui_event_opened();
void ui_ClockScreen_set_time(int hour, int minute);
void ui_ClockScreen_set_24_hour(bool on);
extern const ui_screen_t ui_ClockScreen;
struct ui_calendar_t {
    const char* name;
};
void ui_event_calendar_now(ui_calendar_t* calendar);
void ui_ClockScreen_set_event(const ui_calendar_t* calendar);
void ui_AlarmHourScreen_set_24_hour(bool on);
void ui_AlarmRepeatScreen_set_24_hour(bool on);
void ui_AlarmListScreen_set_24_hour(bool on);
void ui_ClockSettingsScreen_set_24_hour(bool on);
void ui_ClockSettingsScreen_refresh();
void ui_TimezoneScreen_refresh();
void ui_TimerSetScreen_set_custom(uint32_t seconds);
void ui_CoverFlowScreen_update_albums(bool scanning);
void ui_CoverFlowScreen_update_covers();
void ui_CoverFlowScreen_update_song();
void ui_WifiStatusScreen_set(ui_wifi_state_t state, const char* name);
void ui_WifiStatusScreen_stopped();
enum ui_wifi_t { UI_QUICK_WIFI_DISCONNECTED, UI_QUICK_WIFI_CONNECTING, UI_QUICK_WIFI_CONNECTED, UI_QUICK_WIFI_NO_INTERNET, UI_QUICK_WIFI_FAILED };
void ui_QuickSettingsScreen_set_volume(int percent, bool muted);
void ui_QuickSettingsScreen_set_volume_limit(int percent);
void ui_SoundSettingsScreen_set_tone(int bass, int mid, int treble);
void ui_SoundSettingsScreen_set_volume_limit(int percent);
void ui_QuickSettingsScreen_set_brightness(int percent);
void ui_QuickSettingsScreen_set_wifi(ui_wifi_t wifi);
void ui_AboutScreen_set_version(const char* version);
void ui_AboutScreen_set_battery(int percent);
#define UI_TODO_MAX 20
#define UI_TODO_LENGTH 40
struct ui_todo_t {
    uint32_t id;
    const char* text;
    bool ticked;
};
extern const ui_screen_t ui_ToDoScreen;
void ui_ToDoScreen_set(const ui_todo_t* items, int count);
#define UI_MAILS_MAX 10
struct ui_mail_t {
    uint32_t id;
    const char* text;
    bool unread;
    bool colours;
};
extern const ui_screen_t ui_MessagesScreen;
void ui_MessagesScreen_set(const ui_mail_t* mails, int count);
void ui_MessagesScreen_set_awake(bool awake);
void ui_MessagesSettingsScreen_set(bool messages, int bedtime, bool hour_24);
void ui_MessagesSettingsScreen_set_ask_mood(bool ask_mood);
void ui_ColorPickerScreen_refresh();
#define UI_THEME_ORIGINAL (-1)
void ui_theme_set(int hue);
void ui_NowPlayingScreen_set_unread(int count);
void ui_AppMenu_set_unread(int count);
void ui_DisplaySettingsScreen_set_brightness(int percent);
void ui_DisplaySettingsScreen_set_times(int dim_after, int off_after);
void ui_StorageScreen_set(const ui_storage_t* storage);
void ui_MessageDialog_open(const ui_message_t* message);
void ui_MessageDialog_set_light(ui_light_t light);
void ui_MessageDialog_ignore_finger();
void ui_drop_touch();

extern const ui_screen_t ui_KeyboardScreen;
extern const ui_screen_t ui_Screensaver;
void ui_open(const ui_screen_t* screen);
void ui_close_screensaver();
void ui_AppMenu_button();
extern const ui_screen_t ui_MoodIntroScreen;
extern const ui_screen_t ui_MoodAskedScreen;
extern const ui_screen_t ui_MoodPickerScreen;
extern const ui_screen_t ui_MoodChartScreen;
void ui_MoodIntroScreen_set_history(bool history);
enum ui_mood_t { UI_MOOD_NONE, UI_MOOD_SAD, UI_MOOD_NEUTRAL, UI_MOOD_HAPPY };
void ui_MoodPickerScreen_set_today(bool date_known, ui_mood_t mood);
struct ui_mood_week_t {
    ui_mood_t moods[7];
    int days;
    bool present;
    bool earlier;
    struct {
        int month, day;
    } first, last;
};
bool ui_event_mood_week(int weeks_ago, ui_mood_week_t* week);
void ui_event_clear_moods();
void ui_MoodChartScreen_refresh();
void ui_AppMenu_set_mood_chosen(bool chosen);
bool ui_Relax_is_running();
bool ui_Relax_is_open();
void ui_Relax_set_dark(bool dark);

extern const ui_screen_t ui_NowPlayingScreen;
#define UI_NOW_PLAYING_COVER 64
enum ui_music_t { UI_MUSIC_READY, UI_MUSIC_NO_CARD, UI_MUSIC_UNREADABLE, UI_MUSIC_SEARCHING, UI_MUSIC_NO_SONGS };
enum ui_repeat_t { UI_REPEAT_OFF, UI_REPEAT_ALL, UI_REPEAT_ONE };
struct ui_now_playing_t {
    ui_music_t music;
    bool chosen;
    const char* title;
    const char* artist;
    const uint16_t* cover;
    bool playing;
    bool shuffle;
    ui_repeat_t repeat;
    uint32_t position;
    uint32_t seconds;
};
void ui_NowPlayingScreen_set(const ui_now_playing_t* now);
enum ui_radio_state_t { UI_RADIO_STOPPED, UI_RADIO_CONNECTING, UI_RADIO_LIVE };
struct ui_radio_t {
    ui_radio_state_t state;
    const char* station;
    const char* song;
};
void ui_NowPlayingScreen_set_radio(const ui_radio_t* radio);
void ui_event_play_pause();
void ui_event_previous();
void ui_event_next();
void ui_event_set_shuffle(bool shuffle);
void ui_event_set_repeat(ui_repeat_t repeat);
void ui_event_seek(uint32_t seconds);
void ui_NowPlayingScreen_set_battery(int percent);
void ui_NowPlayingScreen_set_wifi(ui_wifi_t wifi);

struct ui_playlist_t {
    uint32_t id;
    const char* name;
};
#define UI_NO_PLAYLIST UINT32_MAX
extern const ui_screen_t ui_PlaylistsScreen;
void ui_PlaylistsScreen_set(const ui_playlist_t* playlists, uint32_t count, bool scanning);
void ui_PlaylistsScreen_set_playing(uint32_t playlist);

#define UI_ALARM_MAX 10
struct ui_alarm_t {
    int hour, minute;
    uint8_t days;
};
struct ui_alarm_item_t {
    uint32_t id;
    ui_alarm_t at;
    bool on;
};
extern const ui_screen_t ui_AlarmListScreen;
void ui_AlarmListScreen_set(const ui_alarm_item_t* alarms, int count, bool clock_known, int next_minutes);
void ui_event_alarm_add(int hour, int minute, uint8_t days);
void ui_event_alarm_change(uint32_t id, int hour, int minute, uint8_t days);
void ui_event_alarm_turn(uint32_t id, bool on);
void ui_event_alarm_delete(uint32_t id);
void ui_event_alarm_full();

struct ui_ringing_t {
    bool alarm, timer;
    uint8_t hour, minute;
    bool hour_24;
    uint32_t timer_seconds;
};
void ui_RingingScreen_show(const ui_ringing_t* ringing);
void ui_event_ringing_stop();
void ui_event_ringing_snooze();

extern const ui_screen_t ui_LibraryScreen;
void ui_LibraryScreen_update(bool scanning);
void ui_LibraryScreen_set_playing(uint32_t song);

#define UI_STATIONS_MAX 32
#define UI_STATION_NAME_LENGTH 64
extern const ui_screen_t ui_RadioStationsScreen;
void ui_RadioStationsScreen_set(const char* const* names, int count, bool wifi);
void ui_RadioStationsScreen_set_playing(int station, bool connecting);
bool ui_event_radio_play(int station);
void ui_event_radio_remove(int station);

extern const ui_screen_t ui_LowBatteryScreen;
bool ui_LowBatteryScreen_open(int percent, bool shutting_down, void (*closed)());

// ---- Bluetooth headphones ----
struct ui_headphones_t {
    uint8_t address[6];
    char name[33];
    bool paired;
    bool connecting, connected;
    int8_t battery;
};
enum ui_bluetooth_t {
    UI_BLUETOOTH_OFF,
    UI_BLUETOOTH_STARTING,
    UI_BLUETOOTH_ON,
    UI_BLUETOOTH_BROKEN,
    UI_BLUETOOTH_OTHER_FIRMWARE,
};
enum ui_headphones_state_t {
    UI_HEADPHONES_CONNECTING,
    UI_HEADPHONES_CONNECTED,
    UI_HEADPHONES_NOT_FOUND,
    UI_HEADPHONES_NOT_PAIRED,
    UI_HEADPHONES_NO_MUSIC,
};
enum ui_quick_bluetooth_t {
    UI_QUICK_BLUETOOTH_NONE,
    UI_QUICK_BLUETOOTH_OFF,
    UI_QUICK_BLUETOOTH_ON,
    UI_QUICK_BLUETOOTH_CONNECTING,
    UI_QUICK_BLUETOOTH_CONNECTED,
    UI_QUICK_BLUETOOTH_FAILED,
};
extern const ui_screen_t ui_BluetoothDevicesScreen, ui_BluetoothAddScreen;
void ui_BluetoothDevicesScreen_set(ui_bluetooth_t state, const ui_headphones_t* headphones, int count);
void ui_BluetoothAddScreen_set(const ui_headphones_t* headphones, int count, bool scanning);
void ui_BluetoothAddScreen_stopped();
void ui_BluetoothStatusScreen_set(ui_headphones_state_t state, const char* name, int battery);
void ui_BluetoothStatusScreen_stopped();
void ui_QuickSettingsScreen_set_bluetooth(ui_quick_bluetooth_t bluetooth);
void ui_SettingsScreen_set_bluetooth(bool has_bluetooth);
void ui_NowPlayingScreen_set_headphones(bool on);
void ui_event_headphones_scan(bool on);
void ui_event_headphones_connect(const ui_headphones_t* headphones);
void ui_event_headphones_retry();
void ui_event_headphones_disconnect();
void ui_event_headphones_forget(const ui_headphones_t* headphones);
