#include "Storage.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <utility>

#include "esp_littlefs.h"
#include "esp_partition.h"

#include "Services.h"

#define ESP_LITTLEFS_RAW_API  // For lfs_mount, see Inspect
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

enum Contents {
    CONTENTS_USABLE,
    CONTENTS_BLANK_OR_DAMAGED,  // Certainly nothing that can be used
    CONTENTS_KEEP,              // There may be user data, but it cannot be used now
};

// Looks at the partition without writing to it. esp_littlefs reports every failed mount in the same way, and mounts a
// storage that is larger than its partition, which then loses saves. Allocates nothing, so that too little memory
// cannot look like damage. `reason` is set for CONTENTS_KEEP.
static Contents Inspect(const char** reason) {
    Flash flash = {};
    flash.partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PARTITION);
    if (flash.partition == NULL) {
        *reason = "there is no storage partition";
        return CONTENTS_KEEP;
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
    config.block_cycles = -1;

    const lfs_size_t partition_blocks = flash.partition->size / flash.partition->erase_size;
    config.block_count = partition_blocks;
    lfs_t lfs = {};
    int result = lfs_mount(&lfs, &config);
    if (result == LFS_ERR_OK && lfs.root[0] == static_cast<lfs_block_t>(-1)) {
        result = LFS_ERR_CORRUPT;  // A block from the middle of a storage, so the partition has moved
    }
    if (result == LFS_ERR_INVAL) {
        // The superblock is intact, checksum included, but does not match. Accept any size, to find out why.
        // Not done at first, because without a superblock LittleFS would then divide by zero
        config.block_count = 0;
        lfs = {};
        result = lfs_mount(&lfs, &config);
        if (lfs.block_count > partition_blocks) {  // Known even if the mount failed at a later block
            *reason = "it was made for a larger partition. To keep the data, restore the size in partitions.csv";
            return CONTENTS_KEEP;
        }
    }
    if (flash.read_failed) {
        *reason = "the flash could not be read";
        return CONTENTS_KEEP;
    }
    switch (result) {
        case LFS_ERR_OK:
            return CONTENTS_USABLE;
        case LFS_ERR_CORRUPT:
        case LFS_ERR_NOENT:  // As above, a block from the middle of a storage
            return CONTENTS_BLANK_OR_DAMAGED;
        default:
            *reason = "it was made by other firmware, probably newer";
            return CONTENTS_KEEP;
    }
}

static void Set_Mounted() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_mounted = true;
}

bool Storage_Start() {
    static constexpr int ATTEMPTS = 3;
    bool keep = false;  // Once is enough
    const char* reason = NULL;
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (attempt > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        const Contents contents = Inspect(&reason);
        if (contents == CONTENTS_BLANK_OR_DAMAGED) {
            continue;
        }
        keep = true;
        if (contents == CONTENTS_USABLE) {
            if (Mount() == ESP_OK) {
                Set_Mounted();
                return true;
            }
            reason = "it could not be opened, perhaps because of too little memory";
        }
    }
    if (keep) {
        printf("Storage: not used, because %s. Nothing was erased. "
               "To erase it and start empty: idf.py erase-user-data\n", reason);
        return false;
    }
    printf("Storage: blank or damaged, so formatting it. Any user data in it is lost\n");
    esp_err_t result = esp_littlefs_format(PARTITION);
    if (result == ESP_OK) {
        result = Mount();
    }
    if (result != ESP_OK) {
        printf("Storage: formatting failed (%s)\n", esp_err_to_name(result));
        return false;
    }
    Set_Mounted();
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

static bool Save(const char* name, const std::string& contents) {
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

bool Storage_Save(const char* name, const std::string& contents) {
    bool saved = false;
    return Service_UseFlash([&] { saved = Save(name, contents); }) && saved;
}

static StorageLoadResult Load(const char* name, std::string* contents) {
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
    // Closes the file even if there is too little memory for its contents. While open, it could not be replaced
    const std::unique_ptr<FILE, int (*)(FILE*)> closer(file, fclose);
    std::string loaded;
    char part[256];
    size_t size;
    do {
        size = fread(part, 1, sizeof(part), file);
        loaded.append(part, size);
    } while (size == sizeof(part));
    if (ferror(file) != 0) {
        printf("Storage: could not read %s\n", name);
        return STORAGE_ERROR;
    }
    *contents = std::move(loaded);
    return STORAGE_LOADED;
}

StorageLoadResult Storage_Load(const char* name, std::string* contents) {
    StorageLoadResult result = STORAGE_ERROR;
    Service_UseFlash([&] { result = Load(name, contents); });
    return result;
}

bool Storage_GetUsage(size_t* used, size_t* total) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_mounted && esp_littlefs_info(PARTITION, total, used) == ESP_OK;
}

bool Storage_Erase() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_mounted) {
        s_mounted = false;
        esp_vfs_littlefs_unregister(PARTITION);
    }
    const esp_partition_t* partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PARTITION);
    if (partition == NULL) {
        printf("Storage: there is no storage partition to erase\n");
        return false;
    }
    // The first two blocks each say where all files are, and the one with the newest revision is used. LittleFS accepts a
    // block up to the first checksum that is wrong, so half erasing one could bring back an old list, which points at
    // blocks that have something else in them by now. So first spoil the start of each, the old one first, which makes
    // all of it invalid. A power cut then leaves either all files or a storage that counts as blank
    const size_t block = partition->erase_size;
    uint32_t revisions[2] = {};
    esp_partition_read(partition, 0, &revisions[0], sizeof(revisions[0]));
    esp_partition_read(partition, block, &revisions[1], sizeof(revisions[1]));
    const size_t oldest = (int32_t)(revisions[0] - revisions[1]) < 0 ? 0 : block;  // LittleFS compares them like this too
    static const uint8_t ZEROS[16] = {};  // Zeros can be written over anything
    esp_err_t result = esp_partition_write(partition, oldest, ZEROS, sizeof(ZEROS));
    if (result == ESP_OK) {
        result = esp_partition_write(partition, block - oldest, ZEROS, sizeof(ZEROS));
    }
    if (result == ESP_OK) {
        result = esp_partition_erase_range(partition, 0, partition->size);
    }
    if (result != ESP_OK) {
        printf("Storage: could not erase it (%s)\n", esp_err_to_name(result));
        return false;
    }
    printf("Storage: erased\n");
    return true;
}
