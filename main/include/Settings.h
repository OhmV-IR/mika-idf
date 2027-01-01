/**
 * Settings: preferences such as the volume. They are kept in internal flash (NVS), so they survive restarts and
 * `idf.py flash`. User data such as to-dos goes in files instead.
 *
 *     int volume = SETTING_VOLUME.Get();
 *     SETTING_VOLUME.Set(60);
 *
 * Set works at once, and never waits for flash. It publishes EVENT_SETTING, so that the service that uses the setting
 * can apply it, and the change is written to flash 3 seconds after the last one. Writing flash wears it and holds up
 * both processor cores, which can disturb audio.
 *
 * Get and Set are safe from any task, but not from an interrupt. Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "AudioEngine.h"  // For TONE_MOST_DB

// The name of a setting in flash. One that is too long for NVS does not compile.
struct SettingKey {
    const char* text;
    consteval SettingKey(const char* text) : text(text) {
        size_t length = 0;
        while (text[length] != '\0') {
            length++;
        }
        if (length < 1 || length > 15) {
            throw "A key has 1 to 15 characters";
        }
    }
};

// What all settings have in common. To see which one an event is about: event.setting == &SETTING_VOLUME
class Setting {
    public:
        Setting(const Setting&) = delete;
        Setting& operator=(const Setting&) = delete;

    protected:
        explicit Setting(SettingKey key);
        ~Setting() = default;

        const char* const key;
        bool changed = false;  // Since it was last written to flash

    private:
        friend bool Settings_Start();
        friend bool Settings_Save();
        friend void Settings_Reset();

        virtual void Load() = 0;
        virtual bool Write() = 0;    // Only if it changed. False if that failed
        virtual bool Restore() = 0;  // The default. True if that is a different value

        Setting* const next;
};

template <typename T>
class TypedSetting : public Setting {
    public:
        T Get() const;

    protected:
        TypedSetting(SettingKey key, T default_value);
        ~TypedSetting() = default;
        void Change(T new_value);

    private:
        virtual bool Allows(const T& new_value) const = 0;
        void Load() override;
        bool Write() override;
        bool Restore() override;

        const T default_value;
        T value;
};

class IntSetting final : public TypedSetting<int32_t> {
    public:
        IntSetting(SettingKey key, int32_t default_value, int32_t lowest, int32_t highest);
        void Set(int32_t new_value);  // Outside the range, it becomes the lowest or highest

    private:
        bool Allows(const int32_t& new_value) const override;

        const int32_t lowest;
        const int32_t highest;
};

class BoolSetting final : public TypedSetting<int32_t> {
    public:
        BoolSetting(SettingKey key, bool default_value);
        bool Get() const;
        void Set(bool new_value);

    private:
        bool Allows(const int32_t& new_value) const override;
};

class TextSetting final : public TypedSetting<std::string> {
    public:
        TextSetting(SettingKey key, const char* default_value, size_t max_length);
        // False, and nothing changes, if the text is too long or contains a zero byte.
        bool Set(const std::string& new_value);

    private:
        bool Allows(const std::string& new_value) const override;

        const size_t max_length;
};

// Defaults that menuconfig has as a switch
#if CONFIG_MIKA_DEFAULT_HOUR_24
constexpr bool HOUR_24_DEFAULT = true;
#else
constexpr bool HOUR_24_DEFAULT = false;
#endif
#if CONFIG_MIKA_DEFAULT_FAHRENHEIT
constexpr bool FAHRENHEIT_DEFAULT = true;
#else
constexpr bool FAHRENHEIT_DEFAULT = false;
#endif
#if CONFIG_MIKA_DEFAULT_MESSAGES
constexpr bool MESSAGES_DEFAULT = true;
#else
constexpr bool MESSAGES_DEFAULT = false;
#endif
#if CONFIG_MIKA_DEFAULT_ASK_MOOD
constexpr bool ASK_MOOD_DEFAULT = true;
#else
constexpr bool ASK_MOOD_DEFAULT = false;
#endif

// ---- Every setting: add yours here ----
// The defaults that a user of menuconfig may want to choose are CONFIG_MIKA_DEFAULT_... there. A setting of a feature that
// this firmware leaves out does not exist here. What older firmware stored for it stays in flash until a factory reset, and
// counts again once the feature is back.
//
// A stored value that is not allowed (any more) is ignored, and the default is used.
// Changing a key makes devices forget the value they have stored.

#if FEATURE_SOUND
inline IntSetting SETTING_VOLUME("volume", CONFIG_MIKA_DEFAULT_VOLUME, 0, 100);  // Percent
inline BoolSetting SETTING_MUTED("muted", false);                                // Keeps the volume for later
#endif
inline IntSetting SETTING_BRIGHTNESS("brightness", CONFIG_MIKA_DEFAULT_BRIGHTNESS, 5, 100);  // Percent. Below 5 the screen
                                                                                             // is unreadable

// Seconds without use until the screen dims, and until it turns off. Both count from the last use, so a settings page
// should only offer times to turn off that are longer than the time to dim: otherwise the screen turns off without
// dimming first. Any whole number in the range works, such as 10, 20, 30, 60, 120 and 300 to dim, and 60, 120, 300,
// 600, 1800 and 3600 to turn off. There is no value for never.
inline IntSetting SETTING_DIM_AFTER("dim_after", CONFIG_MIKA_DEFAULT_DIM_AFTER, 5, 600);
inline IntSetting SETTING_OFF_AFTER("off_after", CONFIG_MIKA_DEFAULT_OFF_AFTER, 10, 3600);

#if CONFIG_MIKA_BLUETOOTH
// Bluetooth headphones: whether the added chip is on, and their volume in percent, apart from that of the speaker. See
// BluetoothService.h
inline BoolSetting SETTING_BLUETOOTH("bluetooth", false);
inline IntSetting SETTING_HEADPHONES_VOLUME("phones_volume", CONFIG_MIKA_DEFAULT_HEADPHONES_VOLUME, 0, 100);
#endif

#if FEATURE_SOUND
// The loudest the volume goes, in the same percent, also on headphones. 100 is the speaker's safe maximum, which nothing
// goes beyond
inline IntSetting SETTING_VOLUME_LIMIT("vol_limit", CONFIG_MIKA_DEFAULT_VOLUME_LIMIT, 20, 100);
#endif

#if CONFIG_MIKA_TONE
// The tone controls, in decibels. 0 leaves the sound as it is. The defaults are what the reset button goes back to
constexpr int32_t BASS_DEFAULT = 0, MID_DEFAULT = 0, TREBLE_DEFAULT = 0;
inline IntSetting SETTING_BASS("bass", BASS_DEFAULT, -TONE_MOST_DB, TONE_MOST_DB);
inline IntSetting SETTING_MID("mid", MID_DEFAULT, -TONE_MOST_DB, TONE_MOST_DB);
inline IntSetting SETTING_TREBLE("treble", TREBLE_DEFAULT, -TONE_MOST_DB, TONE_MOST_DB);
#endif

#if CONFIG_MIKA_MUSIC
// How the music player goes on. Repeat is a RepeatMode of Events.h: off, all, one
inline BoolSetting SETTING_SHUFFLE("shuffle", false);
inline IntSetting SETTING_REPEAT("repeat", 0, 0, 2);
#endif

#if CONFIG_MIKA_WIFI
// The saved Wi-Fi networks and their passwords. Only for WifiNetworks.cpp, everything else uses WifiService.h
inline TextSetting SETTING_WIFI_NETWORKS("wifi_networks", "", 8 * (1 + 32 + 1 + 64));
#endif

#if CONFIG_MIKA_BATTERY
// The lowest battery warning given in this discharge, so that a restart does not repeat it. Only for PowerService.cpp
inline IntSetting SETTING_BATTERY_WARNED("batt_warned", 0, 0, 20);
#endif

// The time zone chosen by hand, empty for automatic, and the last one that was found. Only for TimeZoneService.cpp,
// everything else uses TimeZoneService.h
inline TextSetting SETTING_TIME_ZONE("time_zone", CONFIG_MIKA_DEFAULT_TIME_ZONE, 64);
inline TextSetting SETTING_ZONE_FOUND("zone_found", "", 64);

// The time of day as 19:41 instead of 7:41 PM. It changes only how times are shown and picked
inline BoolSetting SETTING_HOUR_24("hour_24", HOUR_24_DEFAULT);

#if CONFIG_MIKA_MOOD
inline BoolSetting SETTING_ASK_MOOD("ask_mood", ASK_MOOD_DEFAULT);  // Whether the device asks for a mood by itself
#endif

#if CONFIG_MIKA_MESSAGES
// The messages that the device leaves, see MailboxService.h, and when it says that it is bedtime
inline BoolSetting SETTING_MESSAGES("messages", MESSAGES_DEFAULT);
inline IntSetting SETTING_BEDTIME("bedtime", CONFIG_MIKA_DEFAULT_BEDTIME, 0, 24 * 60 - 1);  // Minutes since midnight,
                                                                                               // local time
#endif

#if CONFIG_MIKA_COLOURS
// The colour of all screens: a hue in degrees, or -1 for the original colours. ColorPickerScreen changes it, once the
// to-do list has unlocked that, see Mailbox_ColoursUnlocked
inline IntSetting SETTING_THEME("theme", CONFIG_MIKA_DEFAULT_COLOUR, -1, 359);
#endif

#if CONFIG_MIKA_TIMER
// The last custom time of the timer, in seconds, which TimerSetScreen offers again
inline IntSetting SETTING_TIMER_CUSTOM("timer_custom", 15 * 60, 5, 24 * 60 * 60);
#endif

#if CONFIG_MIKA_WEATHER
// The place whose weather is shown, if it was chosen by hand, otherwise empty. Only for WeatherService.cpp, everything else
// uses WeatherService.h. And temperatures in Fahrenheit instead of Celsius
inline TextSetting SETTING_WEATHER_PLACE("weather_place", "", 144);
inline BoolSetting SETTING_FAHRENHEIT("fahrenheit", FAHRENHEIT_DEFAULT);
#endif

#if CONFIG_MIKA_CALENDAR
// The private link of the calendar, or empty. Whoever has it can read the calendar, so it is as secret as a password: only
// for CalendarService.cpp, and never in a log, on a screen or in an answer. Everything else uses CalendarService.h
inline TextSetting SETTING_CALENDAR_LINK("calendar_link", "", 1024);
#endif

// ---------------------------------------

// Loads the settings. Start it before the services that use them. If it fails, settings still work until the restart.
bool Settings_Start();

// Writes pending changes now, for example before a shutdown. True once everything is safely stored.
// Waits for flash, so do not call it from the UI task while the device is in use. The caller's stack must be in
// internal memory, as Service_StartTask's is.
bool Settings_Save();

// Restores every default, at once. The stored values are erased 3 seconds later, or by Settings_Save.
void Settings_Reset();

// For the factory reset, as its last step: a reset that also really erases the flash, because the stored values, such as
// passwords, can otherwise still be read from the chip. If true, no setting is saved any more, so restart now. If false,
// settings go on working, with their defaults, and the stored values are erased later if possible.
// If power is cut during this, each setting is as it was or has its default. Waits for flash, as Settings_Save does.
bool Settings_EraseFlash();
