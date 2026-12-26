#include "UploadFiles.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "CardUse.h"
#include "LibraryIndex.h"
#include "UploadCard.h"

// Uses only standard C++, so tests/ can run it on a PC.

static const char* const PRIVATE_FOLDER = "/.mika";  // The library's. The dot keeps it out of the music area
static const char* const UPLOAD_FOLDER = "/.mika/upload";

// While a file arrives, its name ends in ".PRT". Before it is moved into its folder, it is renamed to ".RDY". FAT writes
// a move in two steps, so a power cut in between can leave both names on the same data, and deleting either one would
// then damage the other. So a clean-up only ever deletes ".PRT" files. Both names fit FAT's short form, which takes one
// write. A ".TO" file next to a ".RDY" one says where it goes, so that a clean-up can move it there. It is tried once:
// later, a file that is not there may have been deleted by the user, and its data used for something else
static const char* const ARRIVING = ".PRT";
static const char* const COMPLETE = ".RDY";
static const char* const DESTINATION = ".TO";

static constexpr size_t MAX_NAME = 255;  // In the 16-bit units of FAT's long names
static constexpr int MAX_DEPTH = 32;     // Of folders, as the library's scan
static constexpr uint64_t MAX_FILE = UINT32_MAX;

// ---- Names ----

// The length in 16-bit units, or SIZE_MAX if it is not proper UTF-8
static size_t Utf16_Length(std::string_view text) {
    size_t units = 0;
    for (size_t i = 0; i < text.size(); units++) {
        const uint8_t first = static_cast<uint8_t>(text[i]);
        const size_t length = first < 0x80 ? 1 : (first & 0xE0) == 0xC0 ? 2 : (first & 0xF0) == 0xE0 ? 3
                              : (first & 0xF8) == 0xF0 ? 4 : 0;
        if (length == 0 || length > text.size() - i) {
            return SIZE_MAX;
        }
        uint32_t code = length == 1 ? first : first & (0x7F >> length);
        for (size_t j = 1; j < length; j++) {
            const uint8_t next = static_cast<uint8_t>(text[i + j]);
            if ((next & 0xC0) != 0x80) {
                return SIZE_MAX;
            }
            code = code << 6 | (next & 0x3F);
        }
        static constexpr uint32_t LOWEST[] = {0, 0x80, 0x800, 0x10000};  // Less could be written shorter
        if (code < LOWEST[length - 1] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            return SIZE_MAX;
        }
        units += code > 0xFFFF ? 1 : 0;
        i += length;
    }
    return units;
}

// Of an entry that may exist: one part of a path, which is not hidden by its dot
static bool Is_Part(std::string_view name) {
    if (name.empty() || name[0] == '.' || Utf16_Length(name) > MAX_NAME) {
        return false;
    }
    return std::none_of(name.begin(), name.end(), [](char c) {
        return static_cast<uint8_t>(c) < 0x20 || c == 0x7F || c == '/' || c == '\\';
    });
}

// Of a new entry. FatFS drops dots and spaces at the end, so that "a." would be "a"
static bool Is_New_Name(std::string_view name) {
    return Is_Part(name) && name.find_first_of("*:<>|\"?") == std::string_view::npos && name.front() != ' ' &&
           name.back() != ' ' && name.back() != '.';
}

static char Lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

static bool Same_Ignoring_Case(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return Lower(x) == Lower(y); });
}

// Such as ".mp3". Empty without a dot
static std::string_view Ending_Of(std::string_view name) {
    const size_t dot = name.rfind('.');
    return dot == std::string_view::npos ? std::string_view() : name.substr(dot);
}

static bool Is_Cover(std::string_view name) {
    const std::string_view ending = Ending_Of(name);
    return Same_Ignoring_Case(ending, ".jpg") || Same_Ignoring_Case(ending, ".jpeg") ||
           Same_Ignoring_Case(ending, ".png");
}

static bool Is_Allowed(std::string_view name) {
    return AudioFormat_FromName(name) != AUDIO_UNKNOWN || Is_Cover(name);
}

// What computers leave in folders, which the user does not see or think of
static bool Is_Leftover(std::string_view name) {
    return name.substr(0, 2) == "._" || Same_Ignoring_Case(name, ".DS_Store") ||
           Same_Ignoring_Case(name, "Thumbs.db") || Same_Ignoring_Case(name, "desktop.ini");
}

static PsramString Join(std::string_view folder, std::string_view name) {
    PsramString path(folder);
    if (path != "/") {
        path += '/';
    }
    path += name;
    return path;
}

// ---- Following a path ----

// Why something on the card did not work
static UploadResult Card_Error(UploadResult otherwise) {
    return LibraryFiles_CardThere() ? otherwise : UPLOAD_NO_CARD;
}

static UploadResult List_All(const PsramString& folder, PsramVector<LibraryEntry>* entries) {
    entries->clear();
    return LibraryFiles_List(folder.c_str(), entries) ? UPLOAD_OK : Card_Error(UPLOAD_FAILED);
}

struct Found {
    PsramString path = "/";  // As the card spells it
    bool folder = true;
    int depth = 0;  // 0 for the root
};

// Finds what a path from the browser means. Only what is in the music area is found
static UploadResult Resolve(std::string_view path, Found* found) {
    if (!LibraryFiles_CardThere()) {
        return UPLOAD_NO_CARD;
    }
    if (path.empty() || path[0] != '/' || path.size() > LIBRARY_MAX_PATH) {
        return UPLOAD_BAD_NAME;
    }
    *found = Found();
    PsramVector<LibraryEntry> entries;
    for (size_t at = 1; path.size() > 1 && at <= path.size();) {
        const size_t slash = std::min(path.find('/', at), path.size());
        const std::string_view name = path.substr(at, slash - at);
        at = slash + 1;
        if (!Is_Part(name) || found->depth >= MAX_DEPTH) {
            return UPLOAD_BAD_NAME;
        }
        if (!found->folder) {
            return UPLOAD_NOT_FOUND;
        }
        const UploadResult listed = List_All(found->path, &entries);
        if (listed != UPLOAD_OK) {
            return listed;
        }
        const auto entry = std::find_if(entries.begin(), entries.end(), [name](const LibraryEntry& e) {
            return std::string_view(e.name) == name;
        });
        if (entry == entries.end() || entry->hidden) {
            return UPLOAD_NOT_FOUND;
        }
        found->path = Join(found->path, name);
        found->folder = entry->folder;
        found->depth++;
    }
    return UPLOAD_OK;
}

static UploadResult Resolve_Folder(std::string_view path, Found* found) {
    const UploadResult result = Resolve(path, found);
    return result == UPLOAD_OK && !found->folder ? UPLOAD_NOT_FOUND : result;
}

// The entry with this name, also in other capitals, as FAT sees them as the same. NULL if there is none
static const LibraryEntry* Entry_Named(const PsramVector<LibraryEntry>& entries, std::string_view name) {
    const LibraryEntry* other = nullptr;
    for (const LibraryEntry& entry : entries) {
        if (std::string_view(entry.name) == name) {
            return &entry;
        }
        if (Same_Ignoring_Case(entry.name, name)) {
            other = &entry;
        }
    }
    return other;
}

// ---- What the page does ----

UploadResult UploadFiles_List(std::string_view folder, PsramVector<LibraryEntry>* entries) {
    Found found;
    UploadResult result = Resolve_Folder(folder, &found);
    if (result == UPLOAD_OK) {
        result = List_All(found.path, entries);
    }
    if (result != UPLOAD_OK) {
        return result;
    }
    std::erase_if(*entries, [&found](const LibraryEntry& entry) {
        return entry.hidden || !Is_Part(entry.name) || (!entry.folder && !Is_Allowed(entry.name)) ||
               Join(found.path, entry.name).size() > LIBRARY_MAX_PATH;
    });
    return UPLOAD_OK;
}

UploadResult UploadFiles_MakeFolder(std::string_view folder, std::string_view name, PsramString* made) {
    Found found;
    UploadResult result = Resolve_Folder(folder, &found);
    if (result != UPLOAD_OK) {
        return result;
    }
    if (!Is_New_Name(name) || found.depth >= MAX_DEPTH) {
        return UPLOAD_BAD_NAME;
    }
    const PsramString path = Join(found.path, name);
    if (path.size() > LIBRARY_MAX_PATH) {
        return UPLOAD_BAD_NAME;
    }
    PsramVector<LibraryEntry> entries;
    result = List_All(found.path, &entries);
    if (result != UPLOAD_OK) {
        return result;
    }
    const LibraryEntry* entry = Entry_Named(entries, name);
    const bool there = entry != nullptr;
    if (!there) {
        if (!LibraryFiles_MakeFolder(path.c_str())) {
            uint64_t free = 0;
            return Card_Error(UploadCard_Free(&free) && free < UPLOAD_RESERVE ? UPLOAD_CARD_FULL : UPLOAD_FAILED);
        }
        // That also succeeds if the name is the short form of another folder, so look for it
        result = List_All(found.path, &entries);
        if (result != UPLOAD_OK) {
            return result;
        }
        entry = Entry_Named(entries, name);
    }
    if (entry == nullptr || !entry->folder || entry->hidden || !Is_Part(entry->name)) {
        return UPLOAD_EXISTS;
    }
    *made = entry->name;
    return UPLOAD_OK;
}

UploadResult UploadFiles_Rename(std::string_view path, std::string_view name) {
    Found found;
    const UploadResult result = Resolve(path, &found);
    if (result != UPLOAD_OK) {
        return result;
    }
    if (found.depth == 0) {
        return UPLOAD_BAD_NAME;
    }
    const size_t slash = found.path.rfind('/');
    const PsramString parent = slash == 0 ? PsramString("/") : found.path.substr(0, slash);
    const std::string_view old_name = std::string_view(found.path).substr(slash + 1);
    if (!found.folder && !Is_Allowed(old_name)) {
        return UPLOAD_NOT_FOUND;
    }
    if (!Is_New_Name(name)) {
        return UPLOAD_BAD_NAME;
    }
    if (!found.folder && !Same_Ignoring_Case(Ending_Of(name), Ending_Of(old_name))) {
        return UPLOAD_WRONG_ENDING;
    }
    const PsramString to = Join(parent, name);
    if (to.size() > LIBRARY_MAX_PATH) {
        return UPLOAD_BAD_NAME;
    }
    if (name == old_name) {
        return UPLOAD_OK;
    }
    PsramVector<LibraryEntry> entries;
    const UploadResult listed = List_All(parent, &entries);
    if (listed != UPLOAD_OK) {
        return listed;
    }
    for (const LibraryEntry& entry : entries) {
        if (std::string_view(entry.name) != old_name && Same_Ignoring_Case(entry.name, name)) {
            return UPLOAD_EXISTS;
        }
    }
    // Never writes over anything, also not what FAT knows by this name and the check above did not
    return LibraryFiles_Rename(found.path.c_str(), to.c_str()) ? UPLOAD_OK : Card_Error(UPLOAD_FAILED);
}

// Deletes the music and covers of a folder, and then the folder itself if nothing is left in it
static void Remove_Folder(const PsramString& folder, int depth, uint32_t* removed, uint32_t* kept) {
    PsramVector<LibraryEntry> entries;
    if (depth > MAX_DEPTH || List_All(folder, &entries) != UPLOAD_OK) {
        (*kept)++;
        return;
    }
    const uint32_t kept_before = *kept;
    for (const LibraryEntry& entry : entries) {
        const PsramString path = Join(folder, entry.name);
        const bool visible = !entry.hidden && Is_Part(entry.name);
        if (entry.folder) {
            if (visible) {
                Remove_Folder(path, depth + 1, removed, kept);
            } else {
                (*kept)++;
            }
        } else if (Is_Leftover(entry.name)) {
            LibraryFiles_Remove(path.c_str());  // If that fails, the folder stays
        } else if (visible && Is_Allowed(entry.name) && LibraryFiles_Remove(path.c_str())) {
            (*removed)++;
        } else {
            (*kept)++;
        }
    }
    // Deletes a folder only if it is empty
    if (!LibraryFiles_Remove(folder.c_str()) && *kept == kept_before) {
        (*kept)++;
    }
}

UploadResult UploadFiles_Remove(std::string_view path, uint32_t* removed, uint32_t* kept) {
    *removed = 0;
    *kept = 0;
    Found found;
    const UploadResult result = Resolve(path, &found);
    if (result != UPLOAD_OK) {
        return result;
    }
    if (found.depth == 0) {
        return UPLOAD_BAD_NAME;
    }
    if (found.folder) {
        Remove_Folder(found.path, found.depth, removed, kept);
        return Card_Error(UPLOAD_OK);
    }
    if (!Is_Allowed(found.path)) {
        return UPLOAD_NOT_FOUND;
    }
    if (!LibraryFiles_Remove(found.path.c_str())) {
        return Card_Error(UPLOAD_FAILED);
    }
    *removed = 1;
    return UPLOAD_OK;
}

// Also finds where it goes
static UploadResult Check(std::string_view folder, std::string_view name, uint64_t size, PsramString* path) {
    Found found;
    UploadResult result = Resolve_Folder(folder, &found);
    if (result != UPLOAD_OK) {
        return result;
    }
    if (!Is_New_Name(name)) {
        return UPLOAD_BAD_NAME;
    }
    if (!Is_Allowed(name)) {
        return UPLOAD_UNSUPPORTED;
    }
    *path = Join(found.path, name);
    if (path->size() > LIBRARY_MAX_PATH) {
        return UPLOAD_BAD_NAME;
    }
    if (size == 0) {
        return UPLOAD_EMPTY;
    }
    if (size > MAX_FILE) {
        return UPLOAD_TOO_BIG;
    }
    PsramVector<LibraryEntry> entries;
    result = List_All(found.path, &entries);
    if (result != UPLOAD_OK) {
        return result;
    }
    if (Entry_Named(entries, name) != nullptr) {
        return UPLOAD_EXISTS;
    }
    uint64_t free = 0;
    if (!UploadCard_Free(&free)) {
        return Card_Error(UPLOAD_FAILED);
    }
    return free < size + UPLOAD_RESERVE ? UPLOAD_CARD_FULL : UPLOAD_OK;
}

UploadResult UploadFiles_Check(std::string_view folder, std::string_view name, uint64_t size) {
    PsramString path;
    return Check(folder, name, size, &path);
}

// ---- Receiving a file ----

// A name in the upload folder that no file has, whatever it ends in
static bool New_Temporary(PsramString* without_ending) {
    PsramVector<LibraryEntry> entries;
    if (!LibraryFiles_MakeFolder(PRIVATE_FOLDER) || !LibraryFiles_MakeFolder(UPLOAD_FOLDER) ||
        List_All(UPLOAD_FOLDER, &entries) != UPLOAD_OK) {
        return false;
    }
    uint32_t highest = 0;
    for (const LibraryEntry& entry : entries) {
        uint32_t number = 0;
        for (size_t i = 0; i < entry.name.size() && i < 8 && entry.name[i] >= '0' && entry.name[i] <= '9'; i++) {
            number = number * 10 + (entry.name[i] - '0');
        }
        highest = std::max(highest, number);
    }
    char name[16];
    snprintf(name, sizeof(name), "%08u", static_cast<unsigned>((highest + 1) % 100000000));
    *without_ending = Join(UPLOAD_FOLDER, name);
    return true;
}

static bool Looks_Like_Picture(const uint8_t* data, size_t length) {
    static constexpr uint8_t JPEG[] = {0xFF, 0xD8, 0xFF};
    static constexpr uint8_t PNG[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    return (length >= sizeof(JPEG) && memcmp(data, JPEG, sizeof(JPEG)) == 0) ||
           (length >= sizeof(PNG) && memcmp(data, PNG, sizeof(PNG)) == 0);
}

static bool Write_Destination(const PsramString& file, const PsramString& path) {
    const int number = UploadCard_Create(file.c_str());
    if (number < 0) {
        return false;
    }
    const bool written = UploadCard_Write(number, path.data(), path.size());
    return UploadCard_Close(number) && written;
}

// Moves a complete file to where its ".TO" file says, if that is a place for it and nothing is there
static bool Finish_Move(const PsramString& complete, const PsramString& destination) {
    FILE* file = LibraryFiles_Open(destination.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    PsramString path(LIBRARY_MAX_PATH + 1, '\0');
    path.resize(fread(path.data(), 1, path.size(), file));
    fclose(file);
    const size_t slash = path.rfind('/');
    if (slash == PsramString::npos || path.size() > LIBRARY_MAX_PATH) {
        return false;
    }
    const std::string_view name = std::string_view(path).substr(slash + 1);
    Found found;
    PsramVector<LibraryEntry> entries;
    if (!Is_New_Name(name) || !Is_Allowed(name) ||
        Resolve_Folder(slash == 0 ? std::string_view("/") : std::string_view(path).substr(0, slash), &found) !=
            UPLOAD_OK ||
        List_All(found.path, &entries) != UPLOAD_OK || Entry_Named(entries, name) != nullptr) {
        return false;
    }
    return LibraryFiles_Rename(complete.c_str(), Join(found.path, name).c_str());
}

// Writes what arrives into the file
static UploadResult Fill(int file, uint64_t size, bool cover, UploadSource& source) {
    PsramVector<uint8_t> chunk(UPLOAD_CHUNK);
    for (uint64_t written = 0; written < size;) {
        const size_t wanted = static_cast<size_t>(std::min<uint64_t>(chunk.size(), size - written));
        // Whole chunks, which are whole sectors: those go to the card without a copy in between
        for (size_t have = 0; have < wanted;) {
            const int count = source.Read(chunk.data() + have, wanted - have);
            if (count <= 0) {
                return count < 0 ? UPLOAD_STOPPED : UPLOAD_LOST;
            }
            have += count;
        }
        if (written == 0 && cover && !Looks_Like_Picture(chunk.data(), wanted)) {
            return UPLOAD_DAMAGED;
        }
        if (!UploadCard_Write(file, chunk.data(), wanted) || (written == 0 && !UploadCard_Sync(file))) {
            uint64_t free = 0;
            return Card_Error(UploadCard_Free(&free) && free < UPLOAD_RESERVE ? UPLOAD_CARD_FULL : UPLOAD_FAILED);
        }
        written += wanted;
    }
    return UPLOAD_OK;
}

UploadResult UploadFiles_Receive(std::string_view folder, std::string_view name, uint64_t size, UploadSource& source) {
    PsramString path;
    UploadResult result = Check(folder, name, size, &path);
    if (result != UPLOAD_OK) {
        return result;
    }
    PsramString temporary;
    if (!New_Temporary(&temporary)) {
        return Card_Error(UPLOAD_FAILED);
    }
    const PsramString arriving = temporary + ARRIVING;
    const PsramString complete = temporary + COMPLETE;
    const PsramString destination = temporary + DESTINATION;
    const int file = UploadCard_Create(arriving.c_str());
    if (file < 0) {
        return Card_Error(UPLOAD_FAILED);
    }
    const AudioFormat format = AudioFormat_FromName(name);
    try {
        result = Fill(file, size, format == AUDIO_UNKNOWN, source);
    } catch (const std::bad_alloc&) {
        result = UPLOAD_FAILED;
    }
    if (!UploadCard_Close(file) && result == UPLOAD_OK) {
        result = Card_Error(UPLOAD_FAILED);
    }
    if (result == UPLOAD_OK && format != AUDIO_UNKNOWN) {
        const TagsResult tags = UploadCard_CheckSong(arriving.c_str(), static_cast<uint32_t>(size), format);
        result = tags == TAGS_READ ? UPLOAD_OK : tags == TAGS_DAMAGED ? UPLOAD_DAMAGED : Card_Error(UPLOAD_FAILED);
    }
    if (result != UPLOAD_OK || !Write_Destination(destination, path) ||
        !LibraryFiles_Rename(arriving.c_str(), complete.c_str())) {
        LibraryFiles_Remove(arriving.c_str());
        LibraryFiles_Remove(destination.c_str());
        return result != UPLOAD_OK ? result : Card_Error(UPLOAD_FAILED);
    }
    if (LibraryFiles_Rename(complete.c_str(), path.c_str())) {
        LibraryFiles_Remove(destination.c_str());
        return UPLOAD_OK;
    }
    // Delete it only if it is certainly not in its folder as well, see COMPLETE
    Found found;
    const UploadResult there = Resolve(path, &found);
    if (there == UPLOAD_NOT_FOUND) {
        LibraryFiles_Remove(complete.c_str());
    }
    LibraryFiles_Remove(destination.c_str());  // The upload is reported as failed, so no clean-up is to add it later
    return Card_Error(there == UPLOAD_OK ? UPLOAD_EXISTS : UPLOAD_FAILED);
}

bool UploadFiles_CleanUp() {
    const CardUse use;
    PsramVector<LibraryEntry> entries;
    if (!LibraryFiles_CardThere() || !LibraryFiles_List(UPLOAD_FOLDER, &entries)) {
        return false;  // Most likely there never was an upload
    }
    bool added = false;
    for (const LibraryEntry& entry : entries) {
        if (entry.folder) {
            continue;
        }
        const PsramString path = Join(UPLOAD_FOLDER, entry.name);
        const std::string_view ending = Ending_Of(entry.name);
        if (Same_Ignoring_Case(ending, ARRIVING)) {
            printf("Upload: deleting what is left of an upload that was cut off\n");
            LibraryFiles_Remove(path.c_str());
        } else if (Same_Ignoring_Case(ending, DESTINATION)) {
            const PsramString complete = path.substr(0, path.size() - ending.size()) + COMPLETE;
            if (Finish_Move(complete, path)) {
                printf("Upload: added a file that the power cut off after it had arrived\n");
                added = true;
            }
            LibraryFiles_Remove(path.c_str());
        }
    }
    return added;
}
