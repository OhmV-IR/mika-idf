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

// SettingsStore_Erase only marks the values as erased, and they can still be read from the chip. This really erases the
// whole NVS partition, including what others keep in it. If true, NVS is closed and everything that uses it fails until
// the restart. If false, NVS is open again if possible, but what was in it may be gone.
// Call SettingsStore_Erase first: then no old value can come back if power is cut during this.
bool SettingsStore_EraseFlash();
