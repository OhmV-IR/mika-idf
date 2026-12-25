// What screens ask for, see main/ui/ui_events.h. Runs on the UI task, so nothing here may wait.
#include "ui_events.h"

#include "Settings.h"

void ui_event_set_volume(int percent) {
    SETTING_VOLUME.Set(percent);
}

void ui_event_set_muted(bool muted) {
    SETTING_MUTED.Set(muted);
}

void ui_event_set_brightness(int percent) {
    SETTING_BRIGHTNESS.Set(percent);
}
