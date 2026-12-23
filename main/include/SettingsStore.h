// The part of Settings that uses flash. For Settings.cpp only, everything else uses Settings.h.
// tests/settings_tests.cpp has its own version, which keeps the values in memory.
#pragma once
#include <cstdint>
#include <string>

bool SettingsStore_Open();

// False if there is no value of this type.
bool SettingsStore_Read(const char* key, int32_t* value);
bool SettingsStore_Read(const char* key, std::string* value);

// True once the value is safely stored. If it fails or power is cut, the previous value is kept.
bool SettingsStore_Write(const char* key, int32_t value);
bool SettingsStore_Write(const char* key, const std::string& value);

// Erases every setting, also ones that this firmware does not know.
bool SettingsStore_Erase();
