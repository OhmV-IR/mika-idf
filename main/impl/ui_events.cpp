// What screens ask for, see main/ui/ui_events.h. Runs on the UI task, so nothing here may wait.
#include "ui_events.h"

#include "Events.h"
#include "LibraryService.h"
#include "PlayerService.h"
#include "Settings.h"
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

void ui_event_play_playlist(uint32_t playlist) {
    Player_Play(playlist, LIBRARY_NO_SONG);
}

void ui_event_measure_storage(void) {
    Publish_Command(EVENT_MEASURE_STORAGE);
}

void ui_event_factory_reset(void) {
    Publish_Command(EVENT_FACTORY_RESET);
}
