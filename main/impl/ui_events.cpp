// What screens ask for, see main/ui/ui_events.h. Runs on the UI task, so nothing here may wait.
#include "ui_events.h"

#include "Events.h"
#include "Messages.h"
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
