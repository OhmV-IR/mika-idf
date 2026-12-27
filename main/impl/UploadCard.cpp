#include "UploadCard.h"

#include <cstdio>
#include <fcntl.h>
#include <memory>
#include <string>
#include <unistd.h>

#include "esp_vfs_fat.h"

#include "LibraryFiles.h"
#include "PsramAllocator.h"

static PsramString Posix_Path(const char* path) {
    return PsramString("/sdcard") + path;
}

bool UploadCard_Free(uint64_t* bytes) {
    uint64_t total = 0;
    return esp_vfs_fat_info("/sdcard", &total, bytes) == ESP_OK;
}

int UploadCard_Create(const char* path) {
    return open(Posix_Path(path).c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
}

bool UploadCard_Write(int file, const void* data, size_t length) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    while (length > 0) {
        const ssize_t written = write(file, bytes, length);
        if (written <= 0) {  // Such as with a full card
            return false;
        }
        bytes += written;
        length -= written;
    }
    return true;
}

bool UploadCard_Sync(int file) {
    return fsync(file) == 0;
}

bool UploadCard_Close(int file) {
    return close(file) == 0;
}

TagsResult UploadCard_CheckSong(const char* path, uint32_t size, AudioFormat format) {
    FILE* file = LibraryFiles_Open(path, "rb");
    if (file == NULL) {
        return TAGS_UNREADABLE;
    }
    const auto tags = std::make_unique<SongTags>();
    const TagsResult result = SongTags_Read(file, size, format, tags.get());
    fclose(file);
    return result;
}
