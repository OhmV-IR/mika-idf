// What screens ask for, see main/ui/ui_events.h. Runs on the UI task, so nothing here may wait.
#include "ui_events.h"

#include <chrono>

#include "AlarmService.h"
#include "AudioService.h"
#include "Events.h"
#include "Messages.h"
#include "LibraryService.h"
#include "MailboxService.h"
#include "MoodService.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "Settings.h"
#include "TodoService.h"
#include "SetupService.h"
#include "UploadService.h"
#include "WifiService.h"

static void Publish_Command(EventType type) {
    Event event = {type, {}};
    Events_Publish(event);
}

#if CONFIG_MIKA_WIFI
void ui_event_wifi_cancel(void) {
    Wifi_Cancel();
}

bool ui_event_wifi_retry(void) {
    return Wifi_Retry();
}

void ui_event_wifi_scan(void) {
    // Not while the screen is off: nobody looks, and a scan takes power
    Event screen;
    if (!Events_Latest(EVENT_SCREEN, &screen) || screen.screen != SCREEN_OFF) {
        Wifi_Scan();
    }
}

void ui_event_wifi_join(const char* name, const char* password) {
    Wifi_Join(name, password);
}

bool ui_event_wifi_join_saved(const char* name) {
    return Wifi_JoinSaved(name);
}
#endif

#if CONFIG_MIKA_BLUETOOTH
void ui_event_set_bluetooth(bool on) {
    SETTING_BLUETOOTH.Set(on);
}
#endif

#if FEATURE_SOUND
void ui_event_set_volume(int percent) {
    Audio_VolumeSetting().Set(percent);
}

void ui_event_set_muted(bool muted) {
    SETTING_MUTED.Set(muted);
}
#endif

void ui_event_set_brightness(int percent) {
    SETTING_BRIGHTNESS.Set(percent);
}

void ui_event_set_dim_after(int seconds) {
    SETTING_DIM_AFTER.Set(seconds);
}

void ui_event_set_off_after(int seconds) {
    SETTING_OFF_AFTER.Set(seconds);
}

void ui_event_set_hour_24(bool on) {
    SETTING_HOUR_24.Set(on);
}

#if FEATURE_SOUND
void ui_event_set_volume_limit(int percent) {
    SETTING_VOLUME_LIMIT.Set(percent);
}
#endif

#if CONFIG_MIKA_TONE
void ui_event_set_bass(int decibels) {
    SETTING_BASS.Set(decibels);
}

void ui_event_set_mid(int decibels) {
    SETTING_MID.Set(decibels);
}

void ui_event_set_treble(int decibels) {
    SETTING_TREBLE.Set(decibels);
}

void ui_event_reset_tone(void) {
    SETTING_BASS.Set(BASS_DEFAULT);
    SETTING_MID.Set(MID_DEFAULT);
    SETTING_TREBLE.Set(TREBLE_DEFAULT);
}
#endif

#if CONFIG_MIKA_MUSIC
void ui_event_play_playlist(uint32_t playlist) {
    Player_Play(playlist, LIBRARY_NO_SONG);
}
#endif

void ui_event_measure_storage(void) {
    Publish_Command(EVENT_MEASURE_STORAGE);
}

void ui_event_factory_reset(void) {
    Publish_Command(EVENT_FACTORY_RESET);
}

#if CONFIG_MIKA_UPLOAD
void ui_event_upload_on(void) {
    Upload_TurnOn();
}

void ui_event_upload_off(void) {
    Upload_TurnOff();
}
#endif

#if CONFIG_MIKA_PHONE_SETUP
void ui_event_setup_on(void) {
    Setup_TurnOn();
}

void ui_event_setup_off(void) {
    Setup_TurnOff();
}
#endif

#if CONFIG_MIKA_TODO
void ui_event_todo_add(const char* text) {
    Todo_Add(text);
}

void ui_event_todo_edit(uint32_t id, const char* text) {
    Todo_Edit(id, text);
}

void ui_event_todo_tick(uint32_t id, bool ticked) {
    Todo_SetTicked(id, ticked);
}

void ui_event_todo_full(void) {
    Message_Show("List is full", "Hold an item and clear its text to delete it, then add another.");
}
#endif

#if CONFIG_MIKA_TIMER
bool ui_event_timer_start(uint32_t seconds) {
    return Timer_Start(seconds);
}

void ui_event_set_timer_custom(int seconds) {
    SETTING_TIMER_CUSTOM.Set(seconds);
}

bool ui_event_timer_active(void) {
    const TimerState state = Timer_Status().state;
    return state == TIMER_RUNNING || state == TIMER_PAUSED;
}
#endif

#if CONFIG_MIKA_SLEEP_TIMER
ui_sound_t ui_event_sound_on(void) {
    const RadioState radio = Radio_Status().state;
    if (radio == RADIO_CONNECTING || radio == RADIO_PLAYING) {
        return UI_SOUND_RADIO;
    }
    return Player_Status().state == PLAYER_PLAYING ? UI_SOUND_MUSIC : UI_SOUND_NONE;
}

bool ui_event_sleep_timer_start(uint32_t seconds) {
    return SleepTimer_Start(seconds);
}

bool ui_event_sleep_timer_start_for_song(void) {
    return SleepTimer_StartForSong();
}
#endif

#if CONFIG_MIKA_TIMER
void ui_event_timer_now(ui_timer_t* timer) {
    std::chrono::milliseconds left = {};
    const TimerEvent now = Timer_Status(&left);
    switch (now.state) {
        case TIMER_IDLE:
            *timer = {UI_TIMER_NONE, 0, 0, UI_TIMER_RINGS};
            return;
        case TIMER_RUNNING:
            timer->state = UI_TIMER_RUNNING;
            break;
        case TIMER_PAUSED:
            timer->state = UI_TIMER_PAUSED;
            break;
        case TIMER_RINGING:
        case TIMER_FINISHED:
            timer->state = UI_TIMER_FINISHED;
            break;
    }
    timer->end = now.end == TIMER_STOPS_MUSIC        ? UI_TIMER_STOPS_MUSIC
                 : now.end == TIMER_STOPS_AFTER_SONG ? UI_TIMER_STOPS_AFTER_SONG
                                                     : UI_TIMER_RINGS;
    timer->seconds = now.seconds;
    timer->left_ms = static_cast<uint32_t>(left.count());
}

void ui_event_timer_pause(void) {
    Timer_Pause();
}

void ui_event_timer_resume(void) {
    Timer_Resume();
}

void ui_event_timer_cancel(void) {
    Timer_Cancel();
}
#endif

#if CONFIG_MIKA_MESSAGES
void ui_event_messages_read(void) {
    Mailbox_MarkRead();
}

void ui_event_set_messages(bool on) {
    SETTING_MESSAGES.Set(on);
}
#endif

#if CONFIG_MIKA_MOOD
void ui_event_set_ask_mood(bool on) {
    SETTING_ASK_MOOD.Set(on);
}
#endif

#if CONFIG_MIKA_MESSAGES
void ui_event_set_bedtime(int minute) {
    SETTING_BEDTIME.Set(minute);
}
#endif

#if CONFIG_MIKA_MOOD
void ui_event_mood_skip(void) {
    Mood_Skip();
}

bool ui_event_mood_choose(ui_mood_t mood) {
    switch (mood) {
        case UI_MOOD_SAD:
            return Mood_Choose(MOOD_SAD);
        case UI_MOOD_NEUTRAL:
            return Mood_Choose(MOOD_NEUTRAL);
        case UI_MOOD_HAPPY:
            return Mood_Choose(MOOD_HAPPY);
        default:
            return false;
    }
}
#endif

#if CONFIG_MIKA_COLOURS_EARNED
bool ui_event_colours_unlocked(int* days) {
    *days = Mailbox_TodoStreak();
    return Mailbox_ColoursUnlocked();
}
#endif

#if CONFIG_MIKA_COLOURS
void ui_event_set_theme(int hue) {
    SETTING_THEME.Set(hue);
}
#endif
