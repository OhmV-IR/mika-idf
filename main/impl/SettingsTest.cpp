// For ui_SettingsTestScreen, see there. Not in normal firmware.
#include "sdkconfig.h"

#if CONFIG_UI_SETTINGS_TEST

#include <atomic>
#include <string>

#include "nvs.h"

#include "Services.h"
#include "Settings.h"
#include "Storage.h"
#include "ui.h"

static const char* const FILE_NAME = "settings-test.txt";

static std::atomic<bool> s_busy = false;
static std::atomic<bool> s_looked = false;
static std::atomic<bool> s_user_data = false;
static std::atomic<bool> s_settings = false;

// Reads flash, and not what the services remember
static void Look() {
    std::string contents;
    s_user_data = Storage_Load(FILE_NAME, &contents) != STORAGE_NO_FILE;
    nvs_iterator_t found = NULL;
    s_settings = nvs_entry_find("nvs", "settings", NVS_TYPE_ANY, &found) == ESP_OK;
    nvs_release_iterator(found);
    s_looked = true;
    s_busy = false;
}

static void Save() {
    Storage_Save(FILE_NAME, "Buy milk");
    Look();
}

void ui_event_test_save(void) {
    SETTING_BRIGHTNESS.Set(SETTING_BRIGHTNESS.Get() == 80 ? 70 : 80);  // The settings service stores them after 3 seconds
    SETTING_DIM_AFTER.Set(60);
    if (!s_busy.exchange(true) && !Service_StartTask("Test", Save, 8192)) {
        s_busy = false;
    }
}

void ui_event_test_look(void) {
    if (s_looked) {
        ui_SettingsTestScreen_set(s_user_data, s_settings);
    }
    if (!s_busy.exchange(true) && !Service_StartTask("Test", Look, 8192)) {
        s_busy = false;
    }
}

#endif
