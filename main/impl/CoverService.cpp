#include "CoverService.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <string_view>
#include <thread>

#include "CardUse.h"
#include "Events.h"
#include "LibraryFiles.h"
#include "LibraryService.h"
#include "PictureDecoder.h"
#include "Services.h"
#include "SongTags.h"

// Uses only standard C++, so tests/ can run it on a PC. Files on the card are only ever read.

using std::chrono::milliseconds;
using std::chrono::steady_clock;

static constexpr size_t CACHE_ENTRIES = 64;  // Also those without a picture, which take no pixels
static constexpr size_t MOST_WAITING = 32;
static constexpr size_t READ_AHEAD = 4096;
// While decoding, so that other tasks and the watchdog get their turn
static constexpr milliseconds WORK_FOR(20);
static constexpr milliseconds REST_FOR(2);
static constexpr milliseconds RETRY_AFTER(2000);  // When memory was short

namespace {

enum Kind : uint8_t { SONG, PLAYLIST, FOLDER };

struct Key {
    Kind kind = SONG;
    uint16_t size = 0;
    uint32_t id = 0;     // Of the song or playlist
    PsramString folder;  // Its path, for FOLDER
    bool operator==(const Key&) const = default;
};

struct Entry {
    Key key{};
    CoverPtr cover;      // Empty if there is no picture
    uint32_t used = 0;   // Higher is more recent
    bool stale = false;  // Read it again when it is next asked for
};

}  // namespace

static std::mutex s_mutex;
static PsramVector<Entry> s_cache;
static PsramVector<Key> s_waiting;  // The last is next
static Key s_loading;
static bool s_busy = false;       // s_loading is being loaded
static bool s_signalled = false;  // The task knows that something is waiting
static uint32_t s_used = 0;
static std::atomic<bool> s_leaving = false;  // Cover_LeaveCard was called. Set while holding the mutex
static bool s_retry = false;  // Memory was short, so ask again at s_retry_at. Only the task uses these two
static steady_clock::time_point s_retry_at;

static EventInbox s_inbox("Covers", {EVENT_LIBRARY, EVENT_COVER_WORK});

static void Publish(EventType type) {
    Events_Publish(Event{type, {}});
}

// ---- The cache. All of it with s_mutex held ----

static Entry* Find(const Key& key) {
    const auto found = std::find_if(s_cache.begin(), s_cache.end(), [&](const Entry& e) { return e.key == key; });
    return found != s_cache.end() ? &*found : nullptr;
}

// Of the pixels, each picture counted once however often it is in the cache
static size_t Cached_Bytes() {
    size_t bytes = 0;
    for (size_t i = 0; i < s_cache.size(); i++) {
        const Cover* cover = s_cache[i].cover.get();
        const bool counted = std::any_of(s_cache.begin(), s_cache.begin() + i,
                                         [&](const Entry& e) { return e.cover.get() == cover; });
        if (cover != nullptr && !counted) {
            bytes += cover->pixels.size() * sizeof(uint16_t);
        }
    }
    return bytes;
}

// Keeps a picture, or that there is none, and drops the ones used longest ago until the limits hold
static void Store(const Key& key, const CoverPtr& cover) {
    Entry* entry = Find(key);
    if (entry == nullptr) {
        s_cache.push_back({key, cover, ++s_used, false});
    } else {
        *entry = {key, cover, ++s_used, false};
    }
    while (s_cache.size() > CACHE_ENTRIES || Cached_Bytes() > COVER_CACHE_BYTES) {
        s_cache.erase(std::min_element(s_cache.begin(), s_cache.end(),
                                       [](const Entry& a, const Entry& b) { return a.used < b.used; }));
    }
}

static void Ask(const Key& key) {
    if (s_busy && s_loading == key) {
        return;
    }
    s_waiting.erase(std::remove(s_waiting.begin(), s_waiting.end(), key), s_waiting.end());
    s_waiting.push_back(key);
    if (s_waiting.size() > MOST_WAITING) {
        s_waiting.erase(s_waiting.begin());
    }
    if (!s_signalled) {
        s_signalled = true;
        Publish(EVENT_COVER_WORK);
    }
}

static CoverState Get(Kind kind, uint32_t id, int size, CoverPtr* cover) {
    cover->reset();
    if (size < 1 || size > COVER_MAX) {
        return COVER_NONE;
    }
    const Key key = {kind, static_cast<uint16_t>(size), id, {}};
    std::lock_guard<std::mutex> lock(s_mutex);
    Entry* entry = Find(key);
    if (entry == nullptr) {
        Ask(key);
        return COVER_LOADING;
    }
    entry->used = ++s_used;
    *cover = entry->cover;
    if (entry->stale) {
        Ask(key);
    }
    return *cover ? COVER_READY : COVER_NONE;
}

CoverState Cover_OfSong(uint32_t song, int size, CoverPtr* cover) {
    if (song == LIBRARY_NO_SONG) {
        cover->reset();
        return COVER_NONE;
    }
    return Get(SONG, song, size, cover);
}

CoverState Cover_OfPlaylist(uint32_t playlist, int size, CoverPtr* cover) {
    if (playlist == LIBRARY_ALL_SONGS) {
        cover->reset();
        return COVER_NONE;
    }
    return Get(PLAYLIST, playlist, size, cover);
}

// ---- Loading, in the task ----

namespace {

class FileStream final : public PictureStream {
    public:
        explicit FileStream(FILE* file) : file(file) {}
        size_t Read(uint8_t* buffer, size_t length) override { return fread(buffer, 1, length, file); }

    private:
        FILE* const file;
};

// A file on the card that is open for reading, with its buffer in PSRAM
class File {
    public:
        explicit File(const PsramString& path) : ahead(READ_AHEAD), file(LibraryFiles_Open(path.c_str(), "rb")) {
            if (file != NULL) {
                setvbuf(file, ahead.data(), _IOFBF, ahead.size());
            }
        }
        ~File() {
            if (file != NULL) {
                fclose(file);
            }
        }
        File(const File&) = delete;
        File& operator=(const File&) = delete;

    private:
        PsramVector<char> ahead;

    public:
        FILE* const file;  // NULL if it could not be opened
};

}  // namespace

// The picture from a stream at this size, or nothing if it cannot be used
static CoverPtr Decode(PictureStream& stream, int size) {
    const auto cover = std::allocate_shared<Cover>(PsramAllocator<Cover>());
    cover->size = size;
    cover->pixels.resize(static_cast<size_t>(size) * size);
    steady_clock::time_point rested = steady_clock::now();
    const bool decoded = Picture_Decode(stream, size, cover->pixels.data(), [&rested] {
        if (steady_clock::now() - rested >= WORK_FOR) {
            std::this_thread::sleep_for(REST_FOR);
            rested = steady_clock::now();
        }
    });
    return decoded ? cover : nullptr;
}

static CoverPtr Picture_In_Song(const PsramString& path, int size) {
    File song(path);
    if (song.file == NULL || fseek(song.file, 0, SEEK_END) != 0) {
        return nullptr;
    }
    const long length = ftell(song.file);
    if (length <= 0) {
        return nullptr;
    }
    CoverPtr cover;
    SongTags_ReadPicture(song.file, static_cast<uint32_t>(length), AudioFormat_FromName(path),
                         [&](PictureStream& picture) {
                             cover = Decode(picture, size);
                             if (!cover) {
                                 printf("Covers: a picture in %s is damaged, too big or of another kind\n",
                                        path.c_str());
                             }
                             return cover != nullptr;
                         });
    return cover;
}

// 0 for the names that are preferred most, or -1 if it is not a cover
static int Rank(std::string_view name) {
    static constexpr std::string_view NAMES[] = {"cover", "folder", "front", "albumart", "album"};
    const size_t dot = name.rfind('.');
    if (dot == std::string_view::npos) {
        return -1;
    }
    const auto is = [](std::string_view text, std::string_view lower) {
        return text.size() == lower.size() && std::equal(text.begin(), text.end(), lower.begin(), [](char a, char b) {
                   return (a >= 'A' && a <= 'Z' ? a - 'A' + 'a' : a) == b;
               });
    };
    const std::string_view extension = name.substr(dot + 1);
    if (!is(extension, "jpg") && !is(extension, "jpeg") && !is(extension, "png")) {
        return -1;
    }
    for (size_t i = 0; i < std::size(NAMES); i++) {
        if (is(name.substr(0, dot), NAMES[i])) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// The image in a folder, from the cache if it was read before. Its songs share it
static CoverPtr Picture_In_Folder(const PsramString& folder, int size) {
    const Key key = {FOLDER, static_cast<uint16_t>(size), 0, folder};
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        Entry* entry = Find(key);
        if (entry != nullptr && !entry->stale) {
            entry->used = ++s_used;
            return entry->cover;
        }
    }
    CoverPtr cover;
    PsramVector<LibraryEntry> entries;
    if (LibraryFiles_List(folder.c_str(), &entries)) {
        // Hidden ones too, as Windows hides the images that it makes
        const auto other = [](const LibraryEntry& e) { return e.folder || e.size == 0 || Rank(e.name) < 0; };
        entries.erase(std::remove_if(entries.begin(), entries.end(), other), entries.end());
        std::sort(entries.begin(), entries.end(), [](const LibraryEntry& a, const LibraryEntry& b) {
            return Rank(a.name) != Rank(b.name) ? Rank(a.name) < Rank(b.name) : a.name < b.name;
        });
        for (size_t i = 0; i < entries.size() && !cover && !s_leaving; i++) {
            const PsramString path = (folder == "/" ? folder : folder + "/") + entries[i].name;
            File image(path);
            if (image.file != NULL) {
                FileStream stream(image.file);
                cover = Decode(stream, size);
                if (!cover) {
                    printf("Covers: %s is damaged, too big or of another kind\n", path.c_str());
                }
            }
        }
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    Store(key, cover);
    return cover;
}

static CoverPtr Load(const Key& key) {
    const CardUse use;  // It opens files and folders on the card
    Song song;
    if (key.kind == SONG) {
        if (!Library_Song(key.id, &song)) {
            return nullptr;
        }
        const PsramString path(song.path.begin(), song.path.end());
        CoverPtr cover = Picture_In_Song(path, key.size);
        if (!cover) {
            const size_t slash = path.rfind('/');
            cover = Picture_In_Folder(slash == 0 ? PsramString("/") : path.substr(0, slash), key.size);
        }
        return cover;
    }
    for (const Playlist& playlist : Library_Playlists()) {
        if (playlist.id != key.id) {
            continue;
        }
        CoverPtr cover = Picture_In_Folder(PsramString(playlist.path.begin(), playlist.path.end()), key.size);
        if (cover) {
            return cover;
        }
        const LibrarySongs songs = Library_Songs(key.id);
        if (songs.empty() || !Library_Song(songs.front(), &song)) {
            break;
        }
        return Picture_In_Song(PsramString(song.path.begin(), song.path.end()), key.size);
    }
    return nullptr;
}

// A scan that ended may have found changed files, so everything is to be read again
static void Handle(const Event& event) {
    if (event.type != EVENT_LIBRARY || event.library.scanning) {
        return;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    for (Entry& entry : s_cache) {
        entry.stale = true;
    }
    Publish(EVENT_COVER);
}

static bool Take_Next() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_leaving || s_waiting.empty()) {
        s_signalled = false;
        return false;
    }
    s_loading = s_waiting.back();
    s_waiting.pop_back();
    s_busy = true;
    return true;
}

// Loads all that waits. A cover for which there was too little memory is not kept as one without a picture, so that it
// is loaded when it is asked for again
static void Load_Waiting() {
    Event event;
    while (Take_Next()) {
        const steady_clock::time_point start = steady_clock::now();
        CoverPtr cover;
        bool short_of_memory = false;
        try {
            cover = Load(s_loading);
        } catch (const std::bad_alloc&) {
            short_of_memory = true;
        }
        if (cover) {
            printf("Covers: one of %d pixels loaded in %u ms\n", cover->size,
                   static_cast<unsigned>(std::chrono::duration_cast<milliseconds>(steady_clock::now() - start).count()));
        }
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_busy = false;
            if (!short_of_memory) {
                try {
                    Store(s_loading, cover);
                    Publish(EVENT_COVER);
                } catch (const std::bad_alloc&) {
                    short_of_memory = true;
                }
            }
        }
        if (short_of_memory) {
            printf("Covers: too little memory for a picture\n");
            if (!s_retry) {
                s_retry = true;
                s_retry_at = steady_clock::now() + RETRY_AFTER;
            }
        }
        while (s_inbox.Receive(&event, 0)) {
            Handle(event);
        }
    }
}

void Cover_LeaveCard() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_leaving = true;
}

bool Cover_HasLeftCard() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_leaving && !s_busy;
}

void Cover_Work(uint32_t wait_ms) {
    if (s_retry) {
        const auto left = std::chrono::ceil<milliseconds>(s_retry_at - steady_clock::now()).count();
        wait_ms = static_cast<uint32_t>(std::clamp<int64_t>(left, 0, wait_ms));
    }
    Event event;
    if (s_inbox.Receive(&event, wait_ms)) {
        do {
            Handle(event);
        } while (s_inbox.Receive(&event, 0));
        Load_Waiting();
    }
    if (s_retry && steady_clock::now() >= s_retry_at) {
        s_retry = false;
        Publish(EVENT_COVER);  // Whoever still shows the placeholder asks again
    }
}

static void Cover_Run() {
    while (true) {
        Cover_Work(EVENT_WAIT_FOREVER);
    }
}

bool Cover_Start() {
    try {
        std::lock_guard<std::mutex> lock(s_mutex);
        // Empty at the start of the device. tests/ start again, as after a restart
        s_cache.clear();
        s_waiting.clear();
        s_busy = false;
        s_signalled = false;
        s_retry = false;
        // All the room that they will need, so that asking for a cover never runs out of memory
        s_cache.reserve(CACHE_ENTRIES + 1);
        s_waiting.reserve(MOST_WAITING + 1);
    } catch (const std::bad_alloc&) {
        return false;
    }
    // Below the other services, so that a big picture holds none of them up. The stack is as big as the library's,
    // which also reads files, as a picture is read from the card from deep inside its decoder
    return Service_StartTaskInPsram("Covers", Cover_Run, 8192, 1);
}
