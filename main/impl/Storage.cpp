#include "Storage.h"

#include <cerrno>
#include <cstdio>
#include <mutex>
#include <unistd.h>
#include <utility>

#include "esp_littlefs.h"

static const char* const PARTITION = "storage";  // In partitions.csv and idf_ext.py
#define FOLDER "/storage"
static const char* const UNFINISHED_PATH = FOLDER "/.unfinished";

// Held while a file is open. LittleFS refuses to replace a file that another task has open.
static std::mutex s_mutex;
static bool s_mounted = false;

static esp_err_t Mount() {
    esp_vfs_littlefs_conf_t config = {};
    config.base_path = FOLDER;
    config.partition_label = PARTITION;
    return esp_vfs_littlefs_register(&config);
}

bool Storage_Start() {
    esp_err_t result = Mount();
    if (result == ESP_FAIL) {  // The other errors, such as a missing partition, say nothing about the contents
        printf("Storage: blank or unreadable, so formatting it. This erases all user data\n");
        result = esp_littlefs_format(PARTITION);
        if (result == ESP_OK) {
            result = Mount();
        }
    }
    if (result != ESP_OK) {
        printf("Storage: cannot be used (%s)\n", esp_err_to_name(result));
        return false;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    s_mounted = true;
    return true;
}

static bool Write(const char* path, const std::string& contents) {
    FILE* file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool written = fwrite(contents.data(), 1, contents.size(), file) == contents.size();
    // Do not leave the last write to fclose: if that one fails, esp_littlefs never closes the file
    written = fflush(file) == 0 && written;
    written = fsync(fileno(file)) == 0 && written;
    return fclose(file) == 0 && written;
}

bool Storage_Save(const char* name, const std::string& contents) {
    const std::string path = std::string(FOLDER "/") + name;
    std::lock_guard<std::mutex> lock(s_mutex);
    // Opening a file for writing empties it at once, so write a new one. Renaming it either happens completely
    // or not at all, also when power is cut
    if (s_mounted && Write(UNFINISHED_PATH, contents) && rename(UNFINISHED_PATH, path.c_str()) == 0) {
        return true;
    }
    printf("Storage: could not save %s (error %d), keeping the previous version\n", name, errno);
    remove(UNFINISHED_PATH);  // It may be what fills the storage
    return false;
}

StorageLoadResult Storage_Load(const char* name, std::string* contents) {
    const std::string path = std::string(FOLDER "/") + name;
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_mounted) {
        return STORAGE_ERROR;
    }
    FILE* file = fopen(path.c_str(), "rb");
    if (file == NULL) {
        if (errno == ENOENT) {
            return STORAGE_NO_FILE;
        }
        printf("Storage: could not open %s (error %d)\n", name, errno);
        return STORAGE_ERROR;
    }
    std::string loaded;
    char part[256];
    size_t size;
    do {
        size = fread(part, 1, sizeof(part), file);
        loaded.append(part, size);
    } while (size == sizeof(part));
    const bool complete = ferror(file) == 0;
    fclose(file);
    if (!complete) {
        printf("Storage: could not read %s\n", name);
        return STORAGE_ERROR;
    }
    *contents = std::move(loaded);
    return STORAGE_LOADED;
}
