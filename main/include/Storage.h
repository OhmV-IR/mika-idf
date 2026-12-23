/**
 * Small files that survive restarts and `idf.py flash`: to-dos, alarms, radio stations and similar.
 * Settings and Wi-Fi networks go in NVS instead, and music stays on the SD card.
 *
 * There are 512 KB in total, so keep files small. Any task made with Service_StartTask may call these.
 */
#pragma once
#include <string>

// Formats the storage only if it is blank or unreadable, and logs that.
bool Storage_Start();

// Replaces the file called `name`, such as "todo.json". The name cannot contain folders.
// If the save fails or power is cut, the previous version is kept. True once the new one is safely stored.
bool Storage_Save(const char* name, const std::string& contents);

enum StorageLoadResult {
    STORAGE_LOADED,
    STORAGE_NO_FILE,  // Never saved, so start with the defaults
    STORAGE_ERROR,    // There may be a file, so do not save the defaults over it
};

// Only changes `contents` if the result is STORAGE_LOADED.
StorageLoadResult Storage_Load(const char* name, std::string* contents);
