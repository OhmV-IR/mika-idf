/**
 * Small files that survive restarts and `idf.py flash`: to-dos, alarms, radio stations and similar.
 * Settings and Wi-Fi networks go in NVS instead, and music stays on the SD card.
 *
 * There are 512 KB in total, so keep files small. A save takes about 0.1 seconds, or a few times that while others are
 * saving, so do not save from the UI task. It also uses 3.5 KB of stack: start a task that saves with 8192 bytes, as
 * Service_StartTask's default is too small.
 */
#pragma once
#include <string>

// Formats the storage only if it is blank or damaged beyond use, and logs that. If it fails for any other reason, such as
// a failed read, data from newer firmware or a partition that became smaller, nothing is erased, the log says why, and
// saving and loading fail until a later start succeeds.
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
