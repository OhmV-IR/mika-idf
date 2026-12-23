#include "Storage.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <utility>

#include "esp_littlefs.h"
#include "esp_partition.h"

#define ESP_LITTLEFS_RAW_API  // For lfs_mount, which unlike esp_littlefs says why it failed
#include "lfs.h"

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

struct Flash {
    const esp_partition_t* partition;
    bool read_failed;
};

static int Read_Flash(const lfs_config* config, lfs_block_t block, lfs_off_t offset, void* buffer, lfs_size_t size) {
    Flash* flash = static_cast<Flash*>(config->context);
    if (esp_partition_read(flash->partition, block * config->block_size + offset, buffer, size) != ESP_OK) {
        flash->read_failed = true;
        return LFS_ERR_IO;
    }
    return LFS_ERR_OK;
}

// Whether a LittleFS version newer than ours made this. In every version, a copy of the superblock starts
// each of the first two blocks, with "littlefs" at byte 8 and the version at byte 20.
static bool Is_Newer(const lfs_config* config) {
    for (lfs_block_t block = 0; block < 2; block++) {
        char start[24];
        uint32_t version;
        if (Read_Flash(config, block, 0, start, sizeof(start)) != LFS_ERR_OK) {
            continue;  // Reported by read_failed
        }
        memcpy(&version, start + 20, sizeof(version));
        if (memcmp(start + 8, "littlefs", 8) == 0 && version > LFS_DISK_VERSION) {
            return true;
        }
    }
    return false;
}

// Looks at the flash after a failed mount, without writing. Returns why there may be user data to keep, or NULL if the
// storage is certainly blank or damaged. Allocates nothing, so too little memory cannot look like damage.
static const char* Reason_To_Keep() {
    Flash flash = {};
    flash.partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PARTITION);
    if (flash.partition == NULL) {
        return "there is no storage partition";
    }
    char read_buffer[128];
    char write_buffer[128];  // Required, but mounting does not write
    char lookahead_buffer[8];
    lfs_config config = {};
    config.context = &flash;
    config.read = Read_Flash;
    config.prog = [](const lfs_config*, lfs_block_t, lfs_off_t, const void*, lfs_size_t) -> int { return LFS_ERR_IO; };
    config.erase = [](const lfs_config*, lfs_block_t) -> int { return LFS_ERR_IO; };
    config.sync = [](const lfs_config*) -> int { return LFS_ERR_IO; };
    config.read_size = sizeof(read_buffer);
    config.prog_size = sizeof(write_buffer);
    config.cache_size = sizeof(read_buffer);
    config.lookahead_size = sizeof(lookahead_buffer);
    config.read_buffer = read_buffer;
    config.prog_buffer = write_buffer;
    config.lookahead_buffer = lookahead_buffer;
    config.block_size = flash.partition->erase_size;
    config.block_count = flash.partition->size / flash.partition->erase_size;
    config.block_cycles = -1;

    const bool newer = Is_Newer(&config);
    lfs_t lfs = {};
    const int result = lfs_mount(&lfs, &config);
    if (result == LFS_ERR_OK) {
        lfs_unmount(&lfs);
    }
    if (newer) {
        return "newer firmware made it";
    }
    if (flash.read_failed) {
        return "the flash could not be read";
    }
    if (result == LFS_ERR_OK) {
        return "it looks healthy, so this may be temporary, such as too little memory";
    }
    // Any other error means intact data that this firmware cannot use, for example after the partition changed size
    return result == LFS_ERR_CORRUPT ? NULL : "it does not fit this firmware";
}

bool Storage_Start() {
    static constexpr int ATTEMPTS = 3;
    esp_err_t result = ESP_FAIL;
    const char* reason_to_keep = NULL;
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (attempt > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        result = Mount();
        if (result == ESP_OK) {
            break;
        }
        // One reason in any attempt is enough to keep the data
        const char* reason = Reason_To_Keep();
        if (reason != NULL) {
            reason_to_keep = reason;
        }
    }
    if (result != ESP_OK && reason_to_keep != NULL) {
        printf("Storage: not used until the next start, because %s (%s). Nothing was erased. "
               "To erase it and start empty: idf.py erase-user-data\n", reason_to_keep, esp_err_to_name(result));
        return false;
    }
    if (result != ESP_OK) {
        printf("Storage: blank or damaged, so formatting it. Any user data in it is lost\n");
        result = esp_littlefs_format(PARTITION);
        if (result == ESP_OK) {
            result = Mount();
        }
    }
    if (result != ESP_OK) {
        printf("Storage: formatting failed (%s)\n", esp_err_to_name(result));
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
