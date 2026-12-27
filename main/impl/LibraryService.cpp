#include "LibraryService.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

#include "CardUse.h"
#include "Events.h"
#include "LibraryFiles.h"
#include "LibraryIndex.h"
#include "Services.h"
#include "SongTags.h"

// Uses only standard C++, so tests/ can run it on a PC.

using std::chrono::milliseconds;
using std::chrono::steady_clock;

static const char* const FOLDER = "/.mika";  // The dot keeps the scan out of it
static const char* const INDEX = "/.mika/library.bin";
static const char* const NEW_INDEX = "/.mika/library.new";

static constexpr int MAX_DEPTH = 32;  // Of folders. More would be a damaged card that goes in circles
static constexpr milliseconds PUBLISH_EVERY(500);
static constexpr size_t READ_AHEAD = 4096;

using Numbers = std::map<PsramString, uint32_t, std::less<>, PsramAllocator<std::pair<const PsramString, uint32_t>>>;

// Only the scan task changes these, and only while holding the mutex. So it may read them without it
static std::mutex s_mutex;
static SongRecords s_songs;               // In the order of their numbers
static Numbers s_paths;                   // The number of each path
static PsramVector<PsramString> s_folders;  // Playlist number - 1. Folders are never taken out
static Numbers s_folder_numbers;
static uint32_t s_next_number = 1;
static uint32_t s_listed = 0;  // Songs that are not damaged
static bool s_scanning = false;
static bool s_again = false;  // Something changed during the scan
static std::atomic<bool> s_leaving = false;  // Library_LeaveCard was called. Set while holding the mutex

// ---- The list ----

// Call with s_mutex held, so that the events are in the right order. Publishing never waits for a receiver
static void Publish() {
    Event event = {EVENT_LIBRARY, {}};
    event.library = {s_scanning, s_listed};
    Events_Publish(event);
}

static std::string_view Folder_Of(std::string_view path) {
    const size_t slash = path.rfind('/');
    return slash == 0 || slash == std::string_view::npos ? std::string_view("/") : path.substr(0, slash);
}

static std::string_view Name_Of(std::string_view path) {
    return path.substr(path.rfind('/') + 1);
}

static SongRecord* Find(uint32_t number) {
    const auto found = std::lower_bound(s_songs.begin(), s_songs.end(), number,
                                        [](const SongRecord& song, uint32_t wanted) { return song.id < wanted; });
    return found != s_songs.end() && found->id == number ? &*found : nullptr;
}

static SongRecord* Find(std::string_view path) {
    const auto found = s_paths.find(path);
    return found != s_paths.end() ? Find(found->second) : nullptr;
}

static void Add(SongRecord&& song) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const PsramString folder(Folder_Of(song.path));
    auto found = s_folder_numbers.find(folder);
    if (found == s_folder_numbers.end()) {
        s_folders.push_back(folder);
        found = s_folder_numbers.emplace(folder, static_cast<uint32_t>(s_folders.size())).first;
    }
    song.folder = found->second;
    song.id = s_next_number++;
    s_songs.push_back(std::move(song));
    s_listed += s_songs.back().damaged ? 0 : 1;
    s_paths[s_songs.back().path] = s_songs.back().id;
}

// The song keeps its number
static void Replace(SongRecord* old, SongRecord&& song) {
    std::lock_guard<std::mutex> lock(s_mutex);
    song.folder = old->folder;
    song.id = old->id;
    s_listed += (song.damaged ? 0 : 1) - (old->damaged ? 0 : 1);
    *old = std::move(song);
}

static size_t Remove_Unseen() {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (const SongRecord& song : s_songs) {
        if (!song.seen) {
            s_paths.erase(song.path);
            s_listed -= song.damaged ? 0 : 1;
        }
    }
    const auto kept = std::remove_if(s_songs.begin(), s_songs.end(), [](const SongRecord& song) { return !song.seen; });
    const size_t removed = s_songs.end() - kept;
    s_songs.erase(kept, s_songs.end());
    return removed;
}

// ---- The saved index ----

// Returns false if there is none that can be used. `unfinished` is true if it was never put in place
static bool Load_Index(bool* unfinished) {
    for (const char* path : {INDEX, NEW_INDEX}) {
        FILE* file = LibraryFiles_Open(path, "rb");
        if (file == NULL) {
            continue;
        }
        SongRecords songs;
        setvbuf(file, NULL, _IONBF, 0);  // LibraryIndex reads in big parts itself
        const bool complete = LibraryIndex_Read(file, &songs);
        fclose(file);
        if (!complete) {
            printf("Library: %s is damaged or old, ignoring it\n", path);
            continue;
        }
        for (SongRecord& song : songs) {
            if (s_paths.find(song.path) == s_paths.end()) {
                Add(std::move(song));
            }
        }
        *unfinished = path == NEW_INDEX;
        return true;
    }
    return false;
}

// Writes a new file and then puts it in the place of the old one. If power is cut, one of the two can still be read
static bool Save_Index() {
    if (!LibraryFiles_MakeFolder(FOLDER)) {
        return false;
    }
    FILE* file = LibraryFiles_Open(NEW_INDEX, "wb");
    if (file == NULL) {
        return false;
    }
    setvbuf(file, NULL, _IONBF, 0);
    bool written = LibraryIndex_Write(file, s_songs);
    written = fflush(file) == 0 && written;
    written = fclose(file) == 0 && written;  // Also writes it to the card
    if (!written) {
        LibraryFiles_Remove(NEW_INDEX);  // It may be what fills the card
        return false;
    }
    LibraryFiles_Remove(INDEX);  // A file cannot be renamed over another one on FAT
    return LibraryFiles_Rename(NEW_INDEX, INDEX);
}

// ---- The scan ----

namespace {

struct Scan {
    uint32_t read = 0;   // Files
    bool changed = false;  // Something to save
    bool full = false;
    steady_clock::time_point published = steady_clock::now();
    char ahead[READ_AHEAD] = {};
};

}  // namespace

static PsramString Join(std::string_view folder, std::string_view name) {
    PsramString path(folder);
    if (path != "/") {
        path += '/';
    }
    path += name;
    return path;
}

// Reads a new or changed file. False if the card is gone
static bool Read_Song(Scan& scan, const PsramString& path, const LibraryEntry& entry, AudioFormat format) {
    SongRecord* old = Find(path);
    if (old != nullptr && old->size == entry.size && old->modified == entry.modified) {
        old->seen = true;  // No need for the mutex, as only this task uses it
        return true;
    }
    SongTags tags;
    TagsResult result = TAGS_UNREADABLE;
    FILE* file = LibraryFiles_Open(path.c_str(), "rb");
    if (file != NULL) {
        setvbuf(file, scan.ahead, _IOFBF, sizeof(scan.ahead));
        result = SongTags_Read(file, entry.size, format, &tags);
        fclose(file);
    }
    if (result == TAGS_UNREADABLE) {  // Not remembered, so it is tried again at the next start
        printf("Library: could not read %s\n", path.c_str());
        return LibraryFiles_CardThere();
    }
    if (old == nullptr && s_songs.size() >= LIBRARY_MAX_SONGS) {
        if (!scan.full) {
            printf("Library: only the first %u songs are listed\n", static_cast<unsigned>(LIBRARY_MAX_SONGS));
            scan.full = true;
        }
        return true;
    }
    SongRecord song;
    song.path = path;
    song.damaged = result == TAGS_DAMAGED;
    if (!song.damaged) {
        const std::string_view name = Name_Of(path);
        song.title = tags.title.empty() ? PsramString(name.substr(0, name.rfind('.'))) : PsramString(tags.title.c_str());
        song.artist = tags.artist.c_str();
        song.album = tags.album.c_str();
        song.track = tags.track;
        song.seconds = tags.seconds;
    } else {
        printf("Library: skipping %s, which is damaged\n", path.c_str());
    }
    song.size = entry.size;
    song.modified = entry.modified;
    song.seen = true;
    scan.read++;
    scan.changed = true;
    if (old != nullptr) {
        Replace(old, std::move(song));
    } else {
        Add(std::move(song));
    }
    return true;
}

// What could not be listed is not gone
static void Keep_Folder(const PsramString& folder) {
    const PsramString prefix = folder + "/";
    for (auto it = s_paths.lower_bound(prefix); it != s_paths.end() && it->first.compare(0, prefix.size(), prefix) == 0;
         ++it) {
        Find(it->second)->seen = true;
    }
}

// Goes through every folder. False if it could not finish, so that nothing is known about what was not found
static bool Walk(Scan& scan) {
    PsramVector<std::pair<PsramString, int>> folders = {{"/", 0}};  // And how deep they are
    PsramVector<LibraryEntry> entries;
    uint32_t files = 0;
    while (!folders.empty()) {
        if (s_leaving) {
            return false;
        }
        const PsramString folder = std::move(folders.back().first);
        const int depth = folders.back().second;
        folders.pop_back();
        entries.clear();
        if (!LibraryFiles_List(folder.c_str(), &entries)) {
            if (folder == "/" || !LibraryFiles_CardThere()) {
                return false;
            }
            printf("Library: could not list %s\n", folder.c_str());
            Keep_Folder(folder);
        }
        std::sort(entries.begin(), entries.end(),
                  [](const LibraryEntry& a, const LibraryEntry& b) { return a.name < b.name; });
        const size_t first_subfolder = folders.size();
        for (const LibraryEntry& entry : entries) {
            if (s_leaving) {
                return false;
            }
            if (entry.hidden || entry.name.empty() || entry.name[0] == '.') {
                continue;
            }
            const PsramString path = Join(folder, entry.name);
            const AudioFormat format = entry.folder ? AUDIO_UNKNOWN : AudioFormat_FromName(entry.name);
            if (path.size() > LIBRARY_MAX_PATH) {
                printf("Library: skipping a path that is too long, in %s\n", folder.c_str());
            } else if (entry.folder) {
                if (depth < MAX_DEPTH) {
                    folders.emplace_back(path, depth + 1);
                }
            } else if (format != AUDIO_UNKNOWN) {
                if (!Read_Song(scan, path, entry, format)) {
                    return false;
                }
                if (++files % 32 == 0) {
                    std::this_thread::sleep_for(milliseconds(1));  // Files that did not change need no wait for the card
                }
                if (steady_clock::now() - scan.published >= PUBLISH_EVERY) {
                    scan.published = steady_clock::now();
                    std::lock_guard<std::mutex> lock(s_mutex);
                    Publish();
                }
            }
        }
        // The last one is taken next, so turn them around to go in order
        std::reverse(folders.begin() + first_subfolder, folders.end());
    }
    return true;
}

static uint32_t Milliseconds_Since(steady_clock::time_point start) {
    return static_cast<uint32_t>(std::chrono::duration_cast<milliseconds>(steady_clock::now() - start).count());
}

static void Scan_Card(bool load) {
    const steady_clock::time_point start = steady_clock::now();
    const auto scan = std::make_unique<Scan>();  // Too big for the stack
    bool unfinished = false;
    for (SongRecord& song : s_songs) {
        song.seen = false;  // Only this task uses it
    }
    if (load && Load_Index(&unfinished)) {
        printf("Library: %u saved songs listed after %u ms\n", static_cast<unsigned>(s_listed),
               static_cast<unsigned>(Milliseconds_Since(start)));
        scan->changed = unfinished;
        std::lock_guard<std::mutex> lock(s_mutex);
        Publish();
    }
    if (!Walk(*scan) || !LibraryFiles_CardThere()) {
        if (!s_leaving) {
            printf("Library: the card could not be read, so the scan stopped\n");
        }
        return;
    }
    scan->changed = Remove_Unseen() > 0 || scan->changed;
    printf("Library: %u songs in %u folders after %u ms, %u files read\n", static_cast<unsigned>(s_listed),
           static_cast<unsigned>(s_folders.size()), static_cast<unsigned>(Milliseconds_Since(start)),
           static_cast<unsigned>(scan->read));
    if (scan->changed && !Save_Index()) {
        printf("Library: could not save it on the card, so the next start reads the files again\n");
    }
}

// Scans until nothing changed during the last scan. Only the first scan after the start loads the saved list, which a
// later one would take deleted songs from
static void Scan_Run(bool load) {
    for (bool again = true; again; load = false) {
        try {
            const CardUse use;  // It reads the songs, and writes the index
            Scan_Card(load);
        } catch (const std::bad_alloc&) {
            printf("Library: too little memory, so not every song is listed\n");
        }
        std::lock_guard<std::mutex> lock(s_mutex);
        again = s_again && !s_leaving;
        s_again = false;
        s_scanning = again;
        Publish();
    }
}

static void Library_Run() {
    Scan_Run(true);
}

static void Rescan_Run() {
    Scan_Run(false);
}

// 8192 bytes for the files. Below the other services, so that a long scan holds none of them up
static bool Start_Scan(void (*run)()) {
    if (Service_StartTaskInPsram("Library", run, 8192, 1)) {
        return true;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    s_scanning = false;
    Publish();
    return false;
}

void Library_Rescan() {
    if (s_leaving || !LibraryFiles_CardThere()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_leaving) {
            return;
        }
        if (s_scanning) {
            s_again = true;
            return;
        }
        s_scanning = true;
        Publish();
    }
    Start_Scan(Rescan_Run);
}

void Library_LeaveCard() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_leaving = true;
}

bool Library_HasLeftCard() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_leaving && !s_scanning;
}

bool Library_Start() {
    const bool card = !s_leaving && LibraryFiles_CardThere();
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        // Empty at the start of the device. tests/ start again, as after a restart
        s_songs.clear();
        s_paths.clear();
        s_folders.clear();
        s_folder_numbers.clear();
        s_listed = 0;
        s_scanning = card;
        s_again = false;
        Publish();
    }
    return !card || Start_Scan(Library_Run);
}

// ---- For other tasks ----

// Capitals count like small letters, and numbers by their value, so "2" comes before "10"
static int Compare_Names(std::string_view a, std::string_view b) {
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    const auto lower = [](char c) { return static_cast<unsigned char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); };
    size_t i = 0;
    size_t j = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            while (i < a.size() && a[i] == '0') {
                i++;
            }
            while (j < b.size() && b[j] == '0') {
                j++;
            }
            size_t end_a = i;
            size_t end_b = j;
            while (end_a < a.size() && digit(a[end_a])) {
                end_a++;
            }
            while (end_b < b.size() && digit(b[end_b])) {
                end_b++;
            }
            int order = static_cast<int>(end_a - i) - static_cast<int>(end_b - j);  // The longer number is larger
            order = order != 0 ? order : a.substr(i, end_a - i).compare(b.substr(j, end_b - j));
            if (order != 0) {
                return order;
            }
            i = end_a;
            j = end_b;
        } else if (lower(a[i]) != lower(b[j])) {
            return lower(a[i]) - lower(b[j]);
        } else {
            i++;
            j++;
        }
    }
    return static_cast<int>(a.size() - i) - static_cast<int>(b.size() - j);
}

static bool By_Title(const SongRecord* a, const SongRecord* b) {
    int order = Compare_Names(a->title, b->title);
    order = order != 0 ? order : Compare_Names(a->artist, b->artist);
    return order != 0 ? order < 0 : a->path < b->path;
}

static bool By_Track(const SongRecord* a, const SongRecord* b) {
    const uint32_t first = a->track != 0 ? a->track : UINT32_MAX;  // Without a number: after the others
    const uint32_t second = b->track != 0 ? b->track : UINT32_MAX;
    if (first != second) {
        return first < second;
    }
    const int order = Compare_Names(Name_Of(a->path), Name_Of(b->path));
    return order != 0 ? order < 0 : a->path < b->path;
}

std::vector<Playlist> Library_Playlists() {
    std::lock_guard<std::mutex> lock(s_mutex);
    PsramVector<uint32_t> counts(s_folders.size());
    for (const SongRecord& song : s_songs) {
        counts[song.folder - 1] += song.damaged ? 0 : 1;
    }
    std::vector<Playlist> playlists = {{LIBRARY_ALL_SONGS, "All songs", "/", s_listed}};
    for (size_t i = 0; i < s_folders.size(); i++) {
        if (counts[i] == 0) {
            continue;
        }
        const std::string_view path = s_folders[i];
        playlists.push_back({static_cast<uint32_t>(i + 1),
                             path == "/" ? std::string("SD card") : std::string(Name_Of(path)), std::string(path),
                             counts[i]});
    }
    std::sort(playlists.begin() + 1, playlists.end(),
              [](const Playlist& a, const Playlist& b) { return Compare_Names(a.path, b.path) < 0; });
    return playlists;
}

LibrarySongs Library_Songs(uint32_t playlist) {
    std::lock_guard<std::mutex> lock(s_mutex);
    PsramVector<const SongRecord*> songs;
    for (const SongRecord& song : s_songs) {
        if (!song.damaged && (playlist == LIBRARY_ALL_SONGS || song.folder == playlist)) {
            songs.push_back(&song);
        }
    }
    std::sort(songs.begin(), songs.end(), playlist == LIBRARY_ALL_SONGS ? By_Title : By_Track);
    LibrarySongs numbers;
    numbers.reserve(songs.size());
    for (const SongRecord* song : songs) {
        numbers.push_back(song->id);
    }
    return numbers;
}

bool Library_Song(uint32_t id, Song* song) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const SongRecord* found = Find(id);
    if (found == nullptr || found->damaged) {
        return false;
    }
    *song = {id,
             std::string(found->path.begin(), found->path.end()),
             std::string(found->title.begin(), found->title.end()),
             std::string(found->artist.begin(), found->artist.end()),
             std::string(found->album.begin(), found->album.end()),
             found->track,
             found->seconds};
    return true;
}

uint32_t Library_Find(const std::string& path) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const SongRecord* found = Find(std::string_view(path));
    return found != nullptr && !found->damaged ? found->id : LIBRARY_NO_SONG;
}
