#include "LibraryFiles.h"
#include "LibraryIndex.h"

#include <cerrno>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "SD_Card.h"
#include "ff.h"

// Otherwise FatFS silently gives a long name in another script as its short form, such as "______~1.MP3".
// The project's CMakeLists.txt raises it
static_assert(FF_LFN_BUF >= 255 * 3, "A file name of 255 characters must fit, also in UTF-8");
// ESP-IDF builds the path for FatFS in a buffer of FILENAME_MAX + 3 bytes, and cuts off what does not fit
static_assert(FILENAME_MAX >= LIBRARY_MAX_PATH, "Every path that the library lists must be one that can be opened");

static PsramString Posix_Path(const char* path) {
    return PsramString("/sdcard") + path;
}

bool LibraryFiles_CardThere() {
    return SD_IsAvailable();
}

// Asks FatFS directly. readdir cuts names at 255 bytes, and does not say which files are hidden
bool LibraryFiles_List(const char* folder, PsramVector<LibraryEntry>* entries) {
    const int drive = SD_FatDrive();
    if (drive < 0) {
        return false;
    }
    const PsramString path = PsramString(std::to_string(drive).c_str()) + ":" + folder;
    const auto directory = std::make_unique<FF_DIR>();
    const auto info = std::make_unique<FILINFO>();  // Too big for the stack
    if (f_opendir(directory.get(), path.c_str()) != FR_OK) {
        return false;
    }
    // Closes it even if there is too little memory for the entries
    const std::unique_ptr<FF_DIR, FRESULT (*)(FF_DIR*)> closer(directory.get(), f_closedir);
    while (true) {
        if (f_readdir(directory.get(), info.get()) != FR_OK) {
            return false;
        }
        if (info->fname[0] == '\0') {
            return true;
        }
        entries->push_back({info->fname, (info->fattrib & AM_DIR) != 0, (info->fattrib & (AM_HID | AM_SYS)) != 0,
                            static_cast<uint32_t>(info->fsize),
                            static_cast<uint32_t>(info->fdate) << 16 | info->ftime});
    }
}

FILE* LibraryFiles_Open(const char* path, const char* mode) {
    return fopen(Posix_Path(path).c_str(), mode);
}

bool LibraryFiles_MakeFolder(const char* path) {
    return mkdir(Posix_Path(path).c_str(), 0775) == 0 || errno == EEXIST;
}

bool LibraryFiles_Remove(const char* path) {
    return unlink(Posix_Path(path).c_str()) == 0;
}

bool LibraryFiles_Rename(const char* from, const char* to) {
    return rename(Posix_Path(from).c_str(), Posix_Path(to).c_str()) == 0;
}
