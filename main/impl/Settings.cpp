#include "Settings.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>

#include "Events.h"
#include "Services.h"
#include "SettingsStore.h"

using std::chrono::steady_clock;

static constexpr std::chrono::seconds SAVE_DELAY(3);
static constexpr std::chrono::seconds RETRY_DELAY(60);  // After a write failed, for example because NVS is full

// Held by the task that is writing flash. A task that needs both locks takes this one first.
static std::mutex s_flash_mutex;

// Held while using anything below, or the value of any setting. Never held while writing flash, so Get and Set are
// quick. Publishing an event while holding it is safe, because that never waits for a receiver.
static std::mutex s_mutex;
static std::condition_variable s_wake;
static bool s_unsaved = false;
static bool s_erase = false;  // Erase the stored values before writing the changes
static bool s_closed = false;  // The flash was erased for a factory reset, so save nothing until the restart
static steady_clock::time_point s_save_at;

// Settings are global variables, so this must be ready before any constructor runs. It changes only in those.
static constinit Setting* s_settings = nullptr;

Setting::Setting(SettingKey key) : key(key.text), next(s_settings) {
    s_settings = this;
}

// The two functions below are called with s_mutex held

static void Save_After(steady_clock::duration delay) {
    s_unsaved = true;
    s_save_at = steady_clock::now() + delay;
    s_wake.notify_one();
}

static void Publish(const Setting* setting) {
    Event event = {EVENT_SETTING, {}};
    event.setting = setting;
    Events_Publish(event);
}

template <typename T>
TypedSetting<T>::TypedSetting(SettingKey key, T default_value)
    : Setting(key), default_value(std::move(default_value)), value(this->default_value) {}

template <typename T>
T TypedSetting<T>::Get() const {
    std::lock_guard<std::mutex> lock(s_mutex);
    return value;
}

template <typename T>
void TypedSetting<T>::Change(T new_value) {
    std::lock_guard<std::mutex> lock(s_mutex);
    // Without an event for the same value, a listener that corrects a setting cannot keep triggering itself
    if (new_value != value) {
        value = std::move(new_value);
        changed = true;
        Save_After(SAVE_DELAY);
        Publish(this);
    }
}

template <typename T>
void TypedSetting<T>::Load() {
    T stored = {};
    bool usable = SettingsStore_Read(key, &stored);
    if (usable && !Allows(stored)) {
        printf("Settings: the stored value of %s is not allowed, using the default\n", key);
        usable = false;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    value = usable ? std::move(stored) : default_value;
}

template <typename T>
bool TypedSetting<T>::Write() {
    T new_value = {};
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        // After a reset during this save, the next save erases everything first. Writing now would lose the change then
        if (!changed || s_erase) {
            return true;
        }
        new_value = value;
        changed = false;  // A change from now on is written next time
    }
    if (SettingsStore_Write(key, new_value)) {
        return true;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    changed = true;
    return false;
}

template <typename T>
bool TypedSetting<T>::Restore() {
    changed = false;
    if (value == default_value) {
        return false;
    }
    value = default_value;
    return true;
}

template class TypedSetting<int32_t>;
template class TypedSetting<std::string>;

IntSetting::IntSetting(SettingKey key, int32_t default_value, int32_t lowest, int32_t highest)
    : TypedSetting(key, default_value), lowest(lowest), highest(highest) {}

void IntSetting::Set(int32_t new_value) {
    Change(std::clamp(new_value, lowest, highest));
}

bool IntSetting::Allows(const int32_t& new_value) const {
    return new_value >= lowest && new_value <= highest;
}

BoolSetting::BoolSetting(SettingKey key, bool default_value) : TypedSetting(key, default_value ? 1 : 0) {}

bool BoolSetting::Get() const {
    return TypedSetting::Get() != 0;
}

void BoolSetting::Set(bool new_value) {
    Change(new_value ? 1 : 0);
}

bool BoolSetting::Allows(const int32_t& new_value) const {
    return new_value == 0 || new_value == 1;
}

TextSetting::TextSetting(SettingKey key, const char* default_value, size_t max_length)
    : TypedSetting(key, default_value), max_length(max_length) {}

bool TextSetting::Set(const std::string& new_value) {
    if (!Allows(new_value)) {
        return false;
    }
    Change(new_value);
    return true;
}

bool TextSetting::Allows(const std::string& new_value) const {
    return new_value.size() <= max_length && new_value.find('\0') == std::string::npos;
}

bool Settings_Save() {
    std::lock_guard<std::mutex> flash_lock(s_flash_mutex);
    bool erase = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_unsaved) {
            return true;
        }
        s_unsaved = false;
        if (s_closed) {
            return false;
        }
        erase = std::exchange(s_erase, false);
    }
    bool erased = !erase || SettingsStore_Erase();
    bool saved = erased;
    if (erased) {
        for (Setting* setting = s_settings; setting != nullptr; setting = setting->next) {
            saved = setting->Write() && saved;
        }
    }
    if (saved) {
        printf("Settings: saved\n");
        return true;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    s_erase = s_erase || !erased;
    if (!s_unsaved) {  // Otherwise a new change has already set a time
        Save_After(RETRY_DELAY);
    }
    return false;
}

void Settings_Reset() {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (Setting* setting = s_settings; setting != nullptr; setting = setting->next) {
        if (setting->Restore()) {
            Publish(setting);
        }
    }
    s_erase = true;
    Save_After(SAVE_DELAY);
}

bool Settings_EraseFlash() {
    std::lock_guard<std::mutex> flash_lock(s_flash_mutex);  // The settings task waits until this is done
    Settings_Reset();
    const bool erased = SettingsStore_Erase() && SettingsStore_EraseFlash();
    std::lock_guard<std::mutex> lock(s_mutex);
    s_closed = erased;
    return erased;  // If it failed, the next save tries to erase the stored values, as after any reset
}

static void Settings_Run() {
    while (true) {
        {
            std::unique_lock<std::mutex> lock(s_mutex);
            while (!s_unsaved || steady_clock::now() < s_save_at) {
                if (s_unsaved) {
                    s_wake.wait_until(lock, s_save_at);
                } else {
                    s_wake.wait(lock);
                }
            }
        }
        Settings_Save();
    }
}

bool Settings_Start() {
    for (Setting* setting = s_settings; setting != nullptr; setting = setting->next) {
        for (Setting* other = setting->next; other != nullptr; other = other->next) {
            if (strcmp(setting->key, other->key) == 0) {
                printf("Settings: two settings have the key %s\n", setting->key);
                return false;
            }
        }
    }
    if (!SettingsStore_Open()) {
        return false;
    }
    for (Setting* setting = s_settings; setting != nullptr; setting = setting->next) {
        setting->Load();
    }
    return Service_StartTask("Settings", Settings_Run);
}
