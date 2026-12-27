// What screens ask for, see main/ui/ui_events.h. Runs on the UI task, so nothing here may wait.
#include "ui_events.h"

#include "Events.h"
#include "Messages.h"
#include "LibraryService.h"
#include "MailboxService.h"
#include "MoodService.h"
#include "PlayerService.h"
#include "Settings.h"
#include "TodoService.h"
#include "WifiService.h"

static void Publish_Command(EventType type) {
    Event event = {type, {}};
    Events_Publish(event);
}

void ui_event_wifi_cancel(void) {
    Wifi_Cancel();
}

bool ui_event_wifi_retry(void) {
    return Wifi_Retry();
}

// Not while the screen is off: nobody looks, and a scan takes power
void ui_event_wifi_scan(void) {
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

void ui_event_set_volume(int percent) {
    SETTING_VOLUME.Set(percent);
}

void ui_event_set_muted(bool muted) {
    SETTING_MUTED.Set(muted);
}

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

void ui_event_set_volume_limit(int percent) {
    SETTING_VOLUME_LIMIT.Set(percent);
}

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

void ui_event_play_playlist(uint32_t playlist) {
    Player_Play(playlist, LIBRARY_NO_SONG);
}

void ui_event_measure_storage(void) {
    Publish_Command(EVENT_MEASURE_STORAGE);
}

void ui_event_factory_reset(void) {
    Publish_Command(EVENT_FACTORY_RESET);
}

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

void ui_event_messages_read(void) {
    Mailbox_MarkRead();
}

void ui_event_set_messages(bool on) {
    SETTING_MESSAGES.Set(on);
}

void ui_event_set_ask_mood(bool on) {
    SETTING_ASK_MOOD.Set(on);
}

void ui_event_set_bedtime(int minute) {
    SETTING_BEDTIME.Set(minute);
}

void ui_event_clear_moods(void) {
    // TODO: ticket 1257 keeps the moods. Ask with Message_Ask, as in MessageDialog:clear-moods in Figma, and erase them
}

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

bool ui_event_colours_unlocked(int* days) {
    *days = Mailbox_TodoStreak();
    return Mailbox_ColoursUnlocked();
}

void ui_event_set_theme(int hue) {
    SETTING_THEME.Set(hue);
}
