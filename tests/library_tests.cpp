// Tests for the music library and the tag reader. See CMakeLists.txt for how to run them.
// The card is a list of paths, each with a file on the PC behind it, so that long names, hidden files and a card that is
// pulled out can be tried on any PC. The music in it comes from library_samples/.
#include "CardUse.h"
#include "Events.h"
#include "LibraryFiles.h"
#include "LibraryIndex.h"
#include "LibraryService.h"
#include "Services.h"
#include "SongTags.h"
#include "esp_heap_caps.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <new>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

static int s_failures = 0;

#ifdef _MSC_VER
#pragma warning(disable : 4996)  // fopen is fine here
#endif

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- Counts what is in internal memory, which is everything that does not ask for PSRAM ----

static std::atomic<size_t> s_internal_bytes = 0;

void* operator new(size_t size) {
    char* memory = static_cast<char*>(std::malloc(size + PSRAM_HEADER));
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    *reinterpret_cast<size_t*>(memory) = size;
    s_internal_bytes += size;
    return memory + PSRAM_HEADER;
}

void operator delete(void* pointer) noexcept {
    if (pointer != nullptr) {
        char* memory = static_cast<char*>(pointer) - PSRAM_HEADER;
        s_internal_bytes -= *reinterpret_cast<size_t*>(memory);
        std::free(memory);
    }
}

void operator delete(void* pointer, size_t) noexcept {
    operator delete(pointer);
}

// ---- The card ----

struct Node {
    bool folder = false;
    bool hidden = false;
    fs::path file;  // On the PC
    uint32_t modified = 1;
};

static fs::path s_temporary;
static std::map<std::string, Node> s_card;
static bool s_card_there = true;
static std::set<std::string> s_broken;       // Folders that cannot be listed and files that cannot be opened
static std::vector<std::string> s_opened;    // Music files that were read
static std::vector<std::string> s_written;   // Everything that was written, made, removed or renamed
static std::function<void(const std::string&)> s_on_open;
static int s_files = 0;

static std::string Parent(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == 0 ? "/" : path.substr(0, slash);
}

static void Add_Folder(const std::string& path, bool hidden = false) {
    if (path == "/") {
        return;
    }
    Add_Folder(Parent(path));
    Node& node = s_card[path];
    node.folder = true;
    node.hidden = node.hidden || hidden;
}

static fs::path New_File() {
    return s_temporary / ("file" + std::to_string(s_files++));
}

static const fs::path SAMPLES = LIBRARY_SAMPLES;

// Puts a sample on the card. It is only read, so the sample itself stands behind it
static void Put(const std::string& path, const char* sample, bool hidden = false) {
    Add_Folder(Parent(path));
    s_card[path] = {false, hidden, SAMPLES / sample, 1};
}

static void Put_Bytes(const std::string& path, const std::string& contents) {
    Add_Folder(Parent(path));
    const fs::path file = New_File();
    std::ofstream(file, std::ios::binary).write(contents.data(), static_cast<std::streamsize>(contents.size()));
    s_card[path] = {false, false, file, 1};
}

static std::string Contents(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static void Empty_Card() {
    s_card.clear();
    s_card_there = true;
    s_broken.clear();
    s_on_open = nullptr;
}

bool LibraryFiles_CardThere() {
    return s_card_there;
}

// Files and folders opened without a CardUse, which a card that is mounted meanwhile would pull away
static std::atomic<int> s_unheld = 0;
static void Check_Held() {
    if (card_use::users == 0) {
        s_unheld++;
    }
}

bool LibraryFiles_List(const char* folder, PsramVector<LibraryEntry>* entries) {
    Check_Held();
    if (!s_card_there || s_broken.count(folder) != 0) {
        return false;
    }
    for (const auto& [path, node] : s_card) {
        if (Parent(path) == folder) {
            const uint32_t size = node.folder ? 0 : static_cast<uint32_t>(fs::file_size(node.file));
            entries->push_back({PsramString(path.substr(path.rfind('/') + 1).c_str()), node.folder, node.hidden, size,
                                node.modified});
        }
    }
    return true;
}

FILE* LibraryFiles_Open(const char* path, const char* mode) {
    Check_Held();
    const bool music = std::string(path).rfind("/.mika/", 0) != 0;
    if (s_on_open && music) {
        s_on_open(path);
    }
    if (!s_card_there || s_broken.count(path) != 0) {
        return nullptr;
    }
    if (mode[0] == 'w') {
        const auto parent = s_card.find(Parent(path));
        if (parent == s_card.end() || !parent->second.folder) {
            return nullptr;
        }
        s_written.push_back(path);
        Node& node = s_card[path];
        node.file = New_File();
        return fopen(node.file.string().c_str(), mode);
    }
    const auto found = s_card.find(path);
    if (found == s_card.end()) {
        return nullptr;
    }
    if (music) {
        s_opened.push_back(path);
    }
    return fopen(found->second.file.string().c_str(), mode);
}

bool LibraryFiles_MakeFolder(const char* path) {
    if (!s_card_there) {
        return false;
    }
    if (s_card.count(path) == 0) {
        s_written.push_back(path);
        Add_Folder(path);
    }
    return s_card[path].folder;
}

bool LibraryFiles_Remove(const char* path) {
    if (!s_card_there || s_card.erase(path) == 0) {
        return false;
    }
    s_written.push_back(path);
    return true;
}

bool LibraryFiles_Rename(const char* from, const char* to) {
    const auto found = s_card.find(from);
    if (!s_card_there || found == s_card.end() || s_card.count(to) != 0) {
        return false;
    }
    s_written.push_back(to);
    s_card[to] = found->second;
    s_card.erase(found);
    return true;
}

// The task runs at once, on the calling thread
static bool s_task_fails = false;
bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    if (s_task_fails) {
        return false;
    }
    run();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ---- Helpers ----

static EventInbox s_inbox("test", {EVENT_LIBRARY});

static std::vector<LibraryState> Events() {
    std::vector<LibraryState> states;
    Event event;
    while (s_inbox.Receive(&event, 0)) {
        states.push_back(event.library);
    }
    return states;
}

// As after a restart of the device
static void Start() {
    s_opened.clear();
    s_written.clear();
    Events();
    CHECK(Library_Start());
}

static Song Get(const std::string& path) {
    Song song = {};
    CHECK(Library_Song(Library_Find(path), &song));
    return song;
}

static std::vector<std::string> Paths(uint32_t playlist) {
    std::vector<std::string> paths;
    for (uint32_t id : Library_Songs(playlist)) {
        Song song = {};
        CHECK(Library_Song(id, &song));
        paths.push_back(song.path);
    }
    return paths;
}

static Playlist Playlist_Of(const std::string& path) {
    for (const Playlist& playlist : Library_Playlists()) {
        if (playlist.id != LIBRARY_ALL_SONGS && playlist.path == path) {
            return playlist;
        }
    }
    printf("  no playlist %s\n", path.c_str());
    s_failures++;
    return {};
}

using Strings = std::vector<std::string>;

// ---- Tests ----

static void Reads_the_tags_of_each_format() {
    Empty_Card();
    struct Expected {
        const char* sample;
        const char* title;
        const char* artist;
        const char* album;
        int track;
        int seconds;
    };
    const Expected expected[] = {
        {"cbr.mp3", "Blue Train", "John Coltrane", "Blue Train", 1, 3},
        {"vbr.mp3", "Café Müller", "Zoë", "Ünd so", 2, 4},
        {"adts.aac", "Night Owl", "The Owls", "Nocturne", 3, 3},
        {"itunes.m4a", "Harvest Moon", "Neil", "Harvest", 4, 2},
        {"lossless.flac", "Quiet Sea", "Mara", "Tides", 5, 2},
        {"pcm.wav", "Beep", "Lab", "Signals", 6, 1},
        {"vorbis.ogg", "Orchard", "Fen", "Seasons", 7, 3},
        {"voice.opus", "Sonnet", "Reader", "Poems", 8, 2},
        {"flac-in.oga", "Wrapped", "Mara", "Tides", 9, 2},
        {"cover.mp3", "Cover", "", "", 0, 2},
        {"untagged.mp3", "untagged", "", "", 0, 2},  // The file's name
    };
    for (const Expected& e : expected) {
        Put(std::string("/") + e.sample, e.sample);
    }
    Start();
    for (const Expected& e : expected) {
        const Song song = Get(std::string("/") + e.sample);
        if (song.title != e.title || song.artist != e.artist || song.album != e.album || song.track != e.track ||
            song.seconds != static_cast<uint32_t>(e.seconds)) {
            printf("  %s: '%s' by '%s' on '%s', track %d, %u s\n", e.sample, song.title.c_str(), song.artist.c_str(),
                   song.album.c_str(), song.track, static_cast<unsigned>(song.seconds));
            s_failures++;
        }
    }
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == std::size(expected));
}

static void Finds_music_in_all_folders_and_nothing_hidden() {
    Empty_Card();
    Put("/root.mp3", "cbr.mp3");
    Put("/a/b/c/d/e/deep.FLAC", "lossless.flac");
    Put("/a/upper.M4a", "itunes.m4a");
    Put("/a/x.oga", "flac-in.oga");
    Put("/a/x.opus", "voice.opus");
    Put("/a/x.ogg", "vorbis.ogg");
    Put("/a/x.wav", "pcm.wav");
    Put("/a/x.aac", "adts.aac");
    Put("/hidden-file.mp3", "cbr.mp3", true);
    Put("/.dot.mp3", "cbr.mp3");
    Put("/a/._cbr.mp3", "cbr.mp3");  // What macOS leaves behind
    Put("/.Trashes/old.mp3", "cbr.mp3");
    Add_Folder("/System Volume Information", true);
    Put("/System Volume Information/system.mp3", "cbr.mp3");
    Put("/a/cover.jpg", "cbr.mp3");
    Put("/a/readme.txt", "cbr.mp3");
    Put("/a/noextension", "cbr.mp3");
    Put("/a/mp3", "cbr.mp3");
    Add_Folder("/folder.mp3");
    Start();
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 8);
    CHECK(s_opened.size() == 8);  // Nothing else was even opened
    for (const char* path : {"/root.mp3", "/a/b/c/d/e/deep.FLAC", "/a/upper.M4a", "/a/x.oga", "/a/x.opus", "/a/x.ogg",
                             "/a/x.wav", "/a/x.aac"}) {
        CHECK(Library_Find(path) != LIBRARY_NO_SONG);
    }
    const std::vector<Playlist> playlists = Library_Playlists();
    CHECK(playlists.size() == 4);
    CHECK(playlists[0].id == LIBRARY_ALL_SONGS && playlists[0].name == "All songs" && playlists[0].songs == 8);
    CHECK(playlists[1].path == "/" && playlists[1].name == "SD card" && playlists[1].songs == 1);
    CHECK(playlists[2].path == "/a" && playlists[2].name == "a" && playlists[2].songs == 6);
    CHECK(playlists[3].path == "/a/b/c/d/e" && playlists[3].name == "e" && playlists[3].songs == 1);
}

static void Orders_songs_by_track_then_name() {
    Empty_Card();
    Put("/m/b.mp3", "cbr.mp3");  // Track 1
    Put("/m/a.mp3", "vbr.mp3");  // Track 2
    Put("/m/Track 10.mp3", "untagged.mp3");
    Put("/m/track 9.mp3", "untagged.mp3");
    Put("/m/Track 2.mp3", "untagged.mp3");
    Start();
    CHECK((Paths(Playlist_Of("/m").id) ==
           Strings{"/m/b.mp3", "/m/a.mp3", "/m/Track 2.mp3", "/m/track 9.mp3", "/m/Track 10.mp3"}));
    // All songs: by title
    CHECK((Paths(LIBRARY_ALL_SONGS) ==
           Strings{"/m/b.mp3", "/m/a.mp3", "/m/Track 2.mp3", "/m/track 9.mp3", "/m/Track 10.mp3"}));
    CHECK(Library_Songs(999).empty());
    Song song = {};
    CHECK(!Library_Song(LIBRARY_NO_SONG, &song) && !Library_Song(12345678, &song));
    CHECK(Library_Find("/m/none.mp3") == LIBRARY_NO_SONG);
}

static std::string Repeat(const std::string& part, int count) {
    std::string all;
    for (int i = 0; i < count; i++) {
        all += part;
    }
    return all;
}

static void Keeps_long_names_and_deep_paths() {
    Empty_Card();
    const std::string ascii = Repeat("a", 251);      // 255 characters with ".mp3"
    const std::string japanese = Repeat("音", 251);  // 753 bytes, 757 with ".mp3"
    const std::string folder = Repeat("é", 30);
    const std::string deep = "/" + folder + "/" + folder + "/Ω/four/five/six/" + japanese + ".mp3";
    Put("/" + ascii + ".mp3", "untagged.mp3");
    Put(deep, "untagged.mp3");
    const std::string too_long = "/" + japanese + "/" + japanese + ".mp3";  // More than can be opened
    Put(too_long, "untagged.mp3");
    CHECK(deep.size() > 800 && deep.size() <= LIBRARY_MAX_PATH && too_long.size() > LIBRARY_MAX_PATH);
    for (int start = 0; start < 2; start++) {  // Read from the files, then from the saved index
        Start();
        CHECK(s_opened.size() == (start == 0 ? 2u : 0u));
        CHECK(Get("/" + ascii + ".mp3").title == ascii);
        const Song song = Get(deep);
        CHECK(song.path == deep);
        CHECK(song.title == japanese);
        CHECK(Library_Find(too_long) == LIBRARY_NO_SONG);
        CHECK(Playlist_Of(Parent(deep)).name == "six");
    }
}

static void Reads_only_new_and_changed_files_at_the_next_start() {
    Empty_Card();
    Put("/a.mp3", "cbr.mp3");
    Put("/b.mp3", "vbr.mp3");
    Put("/c/c.flac", "lossless.flac");
    Put_Bytes("/damaged.flac", "not music");
    Start();
    CHECK(s_opened.size() == 4);
    CHECK(s_card.count("/.mika/library.bin") == 1 && s_card.count("/.mika/library.new") == 0);
    // Nothing but the index is written
    for (const std::string& path : s_written) {
        CHECK(path == "/.mika" || path == "/.mika/library.new" || path == "/.mika/library.bin");
    }
    const std::string saved = Contents(s_card["/.mika/library.bin"].file);

    Start();
    CHECK(s_opened.empty());   // Not even the damaged one
    CHECK(s_written.empty());  // Nothing changed, so nothing to save
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 3);
    CHECK(Get("/b.mp3").title == "Café Müller" && Get("/b.mp3").seconds == 4 && Get("/b.mp3").track == 2);
    CHECK(Get("/c/c.flac").album == "Tides");

    // Changed in size, changed in time only, removed and added
    Put("/a.mp3", "cover.mp3");
    s_card["/b.mp3"].modified = 2;
    s_card.erase("/c/c.flac");
    Put("/d.wav", "pcm.wav");
    Start();
    std::sort(s_opened.begin(), s_opened.end());
    CHECK((s_opened == Strings{"/a.mp3", "/b.mp3", "/d.wav"}));
    CHECK(Get("/a.mp3").title == "Cover");
    CHECK(Library_Find("/c/c.flac") == LIBRARY_NO_SONG);
    CHECK(Library_Playlists().size() == 2);  // The folder has no songs left
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 3);
    CHECK(Contents(s_card["/.mika/library.bin"].file) != saved);
    Start();
    CHECK(s_opened.empty() && s_written.empty());
}

static void Songs_can_be_used_while_the_scan_goes_on() {
    Empty_Card();
    for (int i = 0; i < 5; i++) {
        Put("/" + std::to_string(i) + ".mp3", "cbr.mp3");
    }
    int opened = 0;
    uint32_t first = LIBRARY_NO_SONG;
    s_on_open = [&](const std::string&) {
        opened++;
        if (opened == 3) {
            const LibrarySongs songs = Library_Songs(LIBRARY_ALL_SONGS);
            CHECK(songs.size() == 2);
            Song song = {};
            CHECK(Library_Song(songs[0], &song) && song.title == "Blue Train");
            first = songs[0];
            CHECK(Library_Playlists()[0].songs == 2);
            std::this_thread::sleep_for(std::chrono::milliseconds(600));  // Long enough for news of the progress
        }
    };
    Start();
    const std::vector<LibraryState> states = Events();
    CHECK(states.size() >= 3);
    CHECK(states.front().scanning && states.front().songs == 0);
    CHECK(std::any_of(states.begin(), states.end(),
                      [](const LibraryState& s) { return s.scanning && s.songs > 0 && s.songs < 5; }));
    CHECK(!states.back().scanning && states.back().songs == 5);
    Song song = {};
    CHECK(Library_Song(first, &song));  // It kept its number
}

static void Saved_songs_are_listed_before_the_card_is_gone_through() {
    Empty_Card();
    Put("/a.mp3", "cbr.mp3");
    Put("/b.mp3", "vbr.mp3");
    Start();
    Put("/c.mp3", "cover.mp3");
    size_t listed = 0;
    s_on_open = [&](const std::string&) { listed = Library_Songs(LIBRARY_ALL_SONGS).size(); };
    Start();
    CHECK(listed == 2);
    const std::vector<LibraryState> states = Events();
    CHECK(std::any_of(states.begin(), states.end(), [](const LibraryState& s) { return s.scanning && s.songs == 2; }));
}

static void Leaves_damaged_files_out() {
    Empty_Card();
    const std::string garbage = Repeat("this is not music ", 500);
    for (const char* name : {"a.mp3", "a.aac", "a.m4a", "a.flac", "a.wav", "a.ogg", "a.opus"}) {
        Put_Bytes(std::string("/garbage/") + name, garbage);
        Put_Bytes(std::string("/empty/") + name, "");
    }
    const std::string m4a = Contents(SAMPLES / "itunes.m4a");
    Put_Bytes("/half-download.m4a", m4a.substr(0, m4a.size() / 2));
    Put_Bytes("/header-only.wav", "RIFF\x10\x00\x00\x00WAVE");
    Put_Bytes("/marker-only.flac", "fLaC");
    Put("/good.mp3", "cbr.mp3");
    Start();
    CHECK((Paths(LIBRARY_ALL_SONGS) == Strings{"/good.mp3"}));
    CHECK(Library_Find("/half-download.m4a") == LIBRARY_NO_SONG);
    CHECK(Library_Playlists().size() == 2);
    Start();
    CHECK(s_opened.empty());
}

static void Tries_a_file_it_could_not_read_again() {
    Empty_Card();
    Put("/a.mp3", "cbr.mp3");
    Put("/b.mp3", "cbr.mp3");
    s_broken.insert("/a.mp3");
    Start();
    CHECK((Paths(LIBRARY_ALL_SONGS) == Strings{"/b.mp3"}));
    s_broken.clear();
    Start();
    CHECK((s_opened == Strings{"/a.mp3"}));
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 2);
}

static void Keeps_the_songs_of_a_folder_it_cannot_list() {
    Empty_Card();
    Put("/bad/a.mp3", "cbr.mp3");
    Put("/bad/sub/b.mp3", "cbr.mp3");
    Put("/badger.mp3", "cbr.mp3");
    Start();
    s_broken.insert("/bad");
    s_card.erase("/badger.mp3");
    Start();
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 2);  // Those in the folder, not the removed one
    CHECK(Library_Find("/bad/sub/b.mp3") != LIBRARY_NO_SONG);
}

static void A_card_pulled_out_loses_nothing() {
    Empty_Card();
    Put("/a.mp3", "cbr.mp3");
    Put("/b.mp3", "cbr.mp3");
    Start();
    const std::string saved = Contents(s_card["/.mika/library.bin"].file);
    s_card["/a.mp3"].modified = 2;
    s_on_open = [](const std::string&) { s_card_there = false; };
    Start();
    CHECK(s_written.empty());
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 2);  // Nothing was removed
    const std::vector<LibraryState> states = Events();
    CHECK(!states.empty() && !states.back().scanning);
    s_card_there = true;
    s_on_open = nullptr;
    CHECK(Contents(s_card["/.mika/library.bin"].file) == saved);
}

static void Works_without_a_card() {
    Empty_Card();
    Put("/a.mp3", "cbr.mp3");
    s_card_there = false;
    Start();
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).empty());
    CHECK(Library_Playlists().size() == 1 && Library_Playlists()[0].songs == 0);
    const std::vector<LibraryState> states = Events();
    CHECK(states.size() == 1 && !states[0].scanning && states[0].songs == 0);
    CHECK(s_opened.empty() && s_written.empty());
}

static void Writes_nothing_on_a_card_without_music() {
    Empty_Card();
    Put("/photo.jpg", "cbr.mp3");
    Start();
    CHECK(s_written.empty());
}

static void Says_so_if_the_task_cannot_start() {
    Empty_Card();
    s_task_fails = true;
    Events();
    CHECK(!Library_Start());
    const std::vector<LibraryState> states = Events();
    CHECK(!states.empty() && !states.back().scanning);
    s_task_fails = false;
}

static void Survives_a_damaged_or_unfinished_index() {
    Empty_Card();
    Put("/a.mp3", "cbr.mp3");
    Put("/b.mp3", "vbr.mp3");
    Start();
    const std::string good = Contents(s_card["/.mika/library.bin"].file);

    // Power cut between removing the old one and renaming the new one
    s_card["/.mika/library.new"] = s_card["/.mika/library.bin"];
    s_card.erase("/.mika/library.bin");
    Start();
    CHECK(s_opened.empty());
    CHECK(s_card.count("/.mika/library.bin") == 1 && s_card.count("/.mika/library.new") == 0);

    // Any byte changed, or the end missing: read the files again, and save a good one
    for (size_t at : {size_t(0), size_t(5), size_t(9), size_t(12), good.size() / 2, good.size() - 1}) {
        for (bool cut : {false, true}) {
            std::string bad = good;
            if (cut) {
                bad.resize(at);
            } else {
                bad[at] = static_cast<char>(bad[at] ^ 0x41);
            }
            Put_Bytes("/.mika/library.bin", bad);
            Start();
            CHECK(s_opened.size() == 2);
            CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 2);
            CHECK(Contents(s_card["/.mika/library.bin"].file) == good);
        }
    }
    // A full card: the old index stays
    s_card["/a.mp3"].modified = 2;
    s_broken.insert("/.mika/library.new");
    Start();
    CHECK(Contents(s_card["/.mika/library.bin"].file) == good);
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 2);
}

static void Holds_2000_songs_in_PSRAM() {
    Empty_Card();
    const char* const samples[] = {"cbr.mp3", "vbr.mp3", "lossless.flac", "itunes.m4a", "vorbis.ogg"};
    for (int i = 0; i < 2000; i++) {
        char path[128];
        snprintf(path, sizeof(path), "/Some Artist %02d/An Album With a Long Name/%02d A Song Title %04d%s", i / 100,
                 i % 100, i, strrchr(samples[i % 5], '.'));
        Put(path, samples[i % 5]);
    }
    for (int start = 0; start < 2; start++) {
        s_opened.clear();
        s_written.clear();
        Events();
        // From an empty library, to measure what this one takes
        s_card_there = false;
        Library_Start();
        s_card_there = true;
        const size_t internal_before = s_internal_bytes;
        const size_t psram_before = g_psram_bytes;
        const auto before = std::chrono::steady_clock::now();
        Library_Start();
        const auto took = std::chrono::steady_clock::now() - before;
        std::vector<std::string>().swap(s_opened);
        std::vector<std::string>().swap(s_written);
        const long long internal = static_cast<long long>(s_internal_bytes) - static_cast<long long>(internal_before);
        const size_t psram = g_psram_bytes - psram_before;
        printf("  2000 songs: %u KB in PSRAM, %lld bytes more elsewhere, %lld ms on this PC\n",
               static_cast<unsigned>(psram / 1024), internal,
               static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(took).count()));
        CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 2000);
        CHECK(Library_Playlists().size() == 21);
        CHECK(psram > 100 * 1024 && psram < 2 * 1024 * 1024);
        CHECK(internal < 4096);  // The test's own list of the card accounts for this
    }
}

static void Stops_safely_when_memory_runs_out() {
    Empty_Card();
    for (int i = 0; i < 200; i++) {
        Put("/music/a song with a long enough name " + std::to_string(i) + ".mp3", "cbr.mp3");
    }
    s_card_there = false;
    Library_Start();
    s_card_there = true;
    g_psram_limit = g_psram_bytes + 40 * 1024;
    Start();
    const size_t listed = Library_Songs(LIBRARY_ALL_SONGS).size();
    g_psram_limit = SIZE_MAX;
    CHECK(listed > 0 && listed < 200);
    CHECK(s_written.empty());
    const std::vector<LibraryState> states = Events();
    CHECK(!states.empty() && !states.back().scanning);
}

// ---- The tag reader alone ----

static TagsResult Parse(const std::string& contents, AudioFormat format, SongTags* tags) {
    const fs::path file = s_temporary / "tags";
    std::ofstream(file, std::ios::binary).write(contents.data(), static_cast<std::streamsize>(contents.size()));
    FILE* in = fopen(file.string().c_str(), "rb");
    CHECK(in != nullptr);
    const TagsResult result = SongTags_Read(in, static_cast<uint32_t>(contents.size()), format, tags);
    fclose(in);
    return result;
}

static std::string Big(uint32_t number, int bytes = 4) {
    std::string out;
    for (int i = bytes - 1; i >= 0; i--) {
        out += static_cast<char>(number >> (8 * i));
    }
    return out;
}

static std::string Little(uint32_t number, int bytes = 4) {
    std::string out;
    for (int i = 0; i < bytes; i++) {
        out += static_cast<char>(number >> (8 * i));
    }
    return out;
}

static std::string Syncsafe(uint32_t number) {
    return {static_cast<char>(number >> 21 & 0x7F), static_cast<char>(number >> 14 & 0x7F),
            static_cast<char>(number >> 7 & 0x7F), static_cast<char>(number & 0x7F)};
}

static std::string Id3(int version, int flags, const std::string& frames) {
    return "ID3" + std::string{static_cast<char>(version), 0, static_cast<char>(flags)} +
           Syncsafe(static_cast<uint32_t>(frames.size())) + frames;
}

static std::string Frame(const std::string& id, const std::string& content, int version = 3, int format = 0) {
    if (version == 2) {
        return id + Big(static_cast<uint32_t>(content.size()), 3) + content;
    }
    const uint32_t size = static_cast<uint32_t>(content.size());
    return id + (version == 4 ? Syncsafe(size) : Big(size)) + std::string{0, static_cast<char>(format)} + content;
}

// MPEG 1 layer 3, 128 kbit/s at 44100 Hz: 417 bytes and 1152 samples each
static std::string Mp3_Frames(int count) {
    std::string frame = "\xFF\xFB\x90\x44";
    frame.resize(417, '\0');
    return Repeat(frame, count);
}

static void Reads_the_older_and_rarer_kinds_of_tags() {
    SongTags tags;
    // ID3v2.2, with UTF-16 in both byte orders, and Latin-1 with a quote that Windows added
    const std::string v22 = Id3(2, 0,
                                Frame("TT2", std::string("\x01\xFF\xFE", 3) + std::string("H\0i\0", 4), 2) +
                                    Frame("TP1", std::string("\x01\xFE\xFF\0Y\0o", 7), 2) +
                                    Frame("TAL", std::string("\0Don\x92t caf\xE9", 11), 2) +
                                    Frame("TRK", std::string("\0 12/20", 7), 2));
    CHECK(Parse(v22 + Mp3_Frames(100), AUDIO_MP3, &tags) == TAGS_READ);
    CHECK(tags.title == "Hi" && tags.artist == "Yo" && tags.album == "Don’t café" && tags.track == 12);
    CHECK(tags.seconds == 3);  // 100 frames of 1152 samples

    // UTF-16 with a pair of halves, and unsynchronisation, which puts a zero after the 0xFF of the byte order mark
    const std::string v23 = Id3(3, 0x80,
                                std::string("TIT2\0\0\0\x07\0\0", 10) +
                                    std::string("\x01\xFF\0\xFE\x3C\xD8\xB5\xDF", 8));
    CHECK(Parse(v23 + Mp3_Frames(10), AUDIO_MP3, &tags) == TAGS_READ);
    CHECK(tags.title == "🎵");

    // ID3v2.4 with a second header, a length before a frame's text, and a second tag
    const std::string v24 = Id3(4, 0x40,
                                Syncsafe(6) + std::string("\x01\x00", 2) +
                                    Frame("APIC", Repeat("x", 5000), 4) +
                                    Frame("TIT2", Syncsafe(6) + "\x03Title", 4, 0x01) +
                                    Frame("TLEN", std::string("\0", 1) + "65500", 4)) +
                            Id3(3, 0, Frame("TPE1", std::string("\0Second", 7)) + Frame("TIT2", "\3Other"));
    CHECK(Parse(v24 + Mp3_Frames(10), AUDIO_MP3, &tags) == TAGS_READ);
    CHECK(tags.title == "Title" && tags.artist == "Second");

    // Only the old tag at the end
    std::string v1 = "TAG" + std::string("Old Title") + std::string(21, '\0') + "Old Artist";
    v1.resize(3 + 30 + 30, '\0');
    v1 += "Old Album";
    v1.resize(125, '\0');
    v1 += std::string("\0\x07\x0C", 3);
    CHECK(Parse(Mp3_Frames(10) + v1, AUDIO_MP3, &tags) == TAGS_READ);
    CHECK(tags.title == "Old Title" && tags.artist == "Old Artist" && tags.album == "Old Album" && tags.track == 7);

    // Line breaks and control characters become spaces, and bytes that are not UTF-8 are replaced
    CHECK(Parse(Id3(3, 0, Frame("TIT2", "\x03  two\nlines\xC3 \t")) + Mp3_Frames(5), AUDIO_MP3, &tags) == TAGS_READ);
    CHECK(tags.title == "two lines�");
    CHECK(Parse(Id3(3, 0, Frame("TIT2", "\x03" + Repeat("é", 1000))) + Mp3_Frames(5), AUDIO_MP3, &tags) == TAGS_READ);
    CHECK(tags.title == Repeat("é", SONG_TAG_MAX / 2));  // Cut between characters

    // The count of frames that Fraunhofer's encoder writes
    std::string vbri = Mp3_Frames(20);
    vbri.replace(36, 18, "VBRI" + std::string(10, '\0') + Big(1000));
    CHECK(Parse(vbri, AUDIO_MP3, &tags) == TAGS_READ);
    CHECK(tags.seconds == 26);
}

static std::string Chunk(const std::string& id, const std::string& content) {
    return id + Little(static_cast<uint32_t>(content.size())) + content + std::string(content.size() % 2, '\0');
}

static std::string Box(const std::string& type, const std::string& content) {
    return Big(static_cast<uint32_t>(content.size() + 8)) + type + content;
}

static std::string Ogg_Pages(uint32_t serial, const std::string& packet, int flags, uint64_t granule) {
    std::string pages;
    size_t at = 0;
    bool done = false;
    while (!done) {
        std::string lengths;
        const size_t start = at;
        while (lengths.size() < 255 && !done) {
            const size_t length = std::min<size_t>(255, packet.size() - at);
            lengths += static_cast<char>(length);
            at += length;
            done = length < 255;
        }
        pages += "OggS" + std::string{0, static_cast<char>(start == 0 ? flags : 1)} +
                 Little(static_cast<uint32_t>(done ? granule : UINT64_MAX)) +
                 Little(static_cast<uint32_t>((done ? granule : UINT64_MAX) >> 32)) + Little(serial) + Little(0) +
                 Little(0) + static_cast<char>(lengths.size()) + lengths + packet.substr(start, at - start);
    }
    return pages;
}

static std::string Comments(const std::vector<std::string>& comments) {
    std::string out = Little(4) + "test" + Little(static_cast<uint32_t>(comments.size()));
    for (const std::string& comment : comments) {
        out += Little(static_cast<uint32_t>(comment.size())) + comment;
    }
    return out;
}

static void Reads_tags_from_other_layouts() {
    SongTags tags;
    // WAV with Latin-1 in INFO, an odd chunk, and an ID3 tag that counts for more
    const std::string format = Little(1, 2) + Little(1, 2) + Little(8000) + Little(16000) + Little(2, 2) + Little(16, 2);
    const std::string wave = "WAVE" + Chunk("junk", "abc") + Chunk("fmt ", format) +
                             Chunk("LIST", "INFO" + Chunk("INAM", "Info title") + Chunk("IART", "Ren\xE9") +
                                               Chunk("ITRK", "3")) +
                             Chunk("data", std::string(48000, '\0')) + Chunk("id3 ", Id3(3, 0, Frame("TIT2", "\3Id3")));
    CHECK(Parse("RIFF" + Little(static_cast<uint32_t>(wave.size())) + wave, AUDIO_WAV, &tags) == TAGS_READ);
    CHECK(tags.title == "Id3" && tags.artist == "René" && tags.track == 3 && tags.seconds == 3);

    // M4A as QuickTime writes it: meta without version, a size of 64 bits, and only an album artist
    const std::string item = Box("\251nam", Box("data", Big(2) + Big(0) + std::string("\0O\0k", 4)));
    const std::string meta = Box("meta", Box("hdlr", std::string(8, '\0')) +
                                             Box("ilst", item + Box("aART", Box("data", Big(1) + Big(0) + "Band"))));
    const std::string mvhd = Box("mvhd", Big(0) + Big(0) + Big(0) + Big(600) + Big(36000));
    const std::string mdat = Big(1) + "mdat" + Big(0) + Big(16 + 100) + std::string(100, '\0');
    CHECK(Parse(Box("ftyp", "qt  ") + mdat + Box("moov", mvhd + meta), AUDIO_M4A, &tags) == TAGS_READ);
    CHECK(tags.title == "Ok" && tags.artist == "Band" && tags.seconds == 60);

    // Ogg with a video stream first, and a picture of many pages before the title
    const std::string vorbis = std::string("\x01vorbis", 7) + Little(0) + '\x01' + Little(44100) + std::string(14, '\0');
    const std::string comments =
        "\x03vorbis" + Comments({"METADATA_BLOCK_PICTURE=" + Repeat("A", 200000), "title=After", "TrackNumber=4"});
    const std::string ogg = Ogg_Pages(1, "\x80theora", 2, 0) + Ogg_Pages(2, vorbis, 2, 0) + Ogg_Pages(2, comments, 0, 0) +
                            Ogg_Pages(2, "sound", 4, 441000) + Ogg_Pages(1, "picture", 4, 999999999);
    CHECK(Parse(ogg, AUDIO_OGG, &tags) == TAGS_READ);
    CHECK(tags.title == "After" && tags.track == 4 && tags.seconds == 10);
}

// Every sample cut short at many places, and with bytes changed at random: it must never crash or hang
static void Survives_damage_anywhere() {
    std::mt19937 random(1218);
    int parsed = 0;
    for (const fs::directory_entry& sample : fs::directory_iterator(SAMPLES)) {
        const AudioFormat format = AudioFormat_FromName(sample.path().filename().string());
        if (format == AUDIO_UNKNOWN) {
            continue;
        }
        const std::string original = Contents(sample.path());
        SongTags tags;
        for (size_t length = 0; length < original.size(); length += length < 300 ? 1 : 193) {
            Parse(original.substr(0, length), format, &tags);
            CHECK(tags.title.size() <= SONG_TAG_MAX && tags.album.size() <= SONG_TAG_MAX);
            parsed++;
        }
        for (int i = 0; i < 200; i++) {
            std::string damaged = original;
            const int changes = 1 + static_cast<int>(random() % 8);
            for (int change = 0; change < changes; change++) {
                // Mostly near the start, where the headers are
                const size_t at = random() % (i % 2 == 0 ? std::min<size_t>(damaged.size(), 200) : damaged.size());
                const char values[] = {0, 1, static_cast<char>(0x7F), static_cast<char>(0xFF),
                                       static_cast<char>(random())};
                damaged[at] = values[random() % 5];
            }
            Parse(damaged, format, &tags);
            parsed++;
        }
    }
    CHECK(parsed > 4000);
    // A file that is shorter than the folder said
    const fs::path file = s_temporary / "short";
    std::ofstream(file, std::ios::binary) << Contents(SAMPLES / "cbr.mp3").substr(0, 100);
    FILE* in = fopen(file.string().c_str(), "rb");
    SongTags tags;
    CHECK(SongTags_Read(in, 100000, AUDIO_MP3, &tags) == TAGS_UNREADABLE);
    fclose(in);
}

static void A_rescan_finds_what_changed() {
    Empty_Card();
    Put("/Jazz/one.mp3", "cbr.mp3");
    Put("/Jazz/two.mp3", "vbr.mp3");
    Start();
    const uint32_t one = Library_Find("/Jazz/one.mp3");
    const uint32_t two = Library_Find("/Jazz/two.mp3");

    Put("/Jazz/three.flac", "lossless.flac");
    Put("/New/four.wav", "pcm.wav");
    CHECK(LibraryFiles_Rename("/Jazz/two.mp3", "/Jazz/renamed.mp3"));
    s_opened.clear();
    Events();
    Library_Rescan();
    CHECK((s_opened == Strings{"/Jazz/renamed.mp3", "/Jazz/three.flac", "/New/four.wav"}));
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 4);
    CHECK(Library_Find("/Jazz/one.mp3") == one);  // Keeps its number
    CHECK(Library_Find("/Jazz/two.mp3") == LIBRARY_NO_SONG);
    CHECK(Library_Find("/Jazz/renamed.mp3") > two);
    CHECK(Playlist_Of("/New").songs == 1);
    const std::vector<LibraryState> states = Events();
    CHECK(!states.empty() && states.front().scanning && !states.back().scanning && states.back().songs == 4);

    // The saved list, which now holds the deleted song, is not read again by a rescan
    CHECK(LibraryFiles_Remove("/Jazz/one.mp3"));
    Library_Rescan();
    CHECK(Library_Find("/Jazz/one.mp3") == LIBRARY_NO_SONG && Library_Songs(LIBRARY_ALL_SONGS).size() == 3);
    Start();  // And the next start reads what the rescan saved
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 3 && s_opened.empty());

    // Asked for during a scan, one more follows
    Put("/Jazz/five.mp3", "cbr.mp3");
    s_on_open = [](const std::string& path) {
        if (path == "/Jazz/five.mp3") {
            s_on_open = nullptr;
            Put("/A/six.mp3", "cbr.mp3");  // In a folder that the scan has been through
            Library_Rescan();
        }
    };
    Add_Folder("/A");
    s_opened.clear();
    Library_Rescan();
    CHECK((s_opened == Strings{"/Jazz/five.mp3", "/A/six.mp3"}));
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 5);

    // Without a card, or a task, nothing is lost
    s_card_there = false;
    Events();
    Library_Rescan();
    CHECK(Events().empty() && Library_Songs(LIBRARY_ALL_SONGS).size() == 5);
    s_card_there = true;
    s_task_fails = true;
    Library_Rescan();
    s_task_fails = false;
    const std::vector<LibraryState> failed = Events();
    CHECK(!failed.empty() && !failed.back().scanning && failed.back().songs == 5);
}

// Last, because it is for good
static void A_shutdown_stops_the_scan_and_saves_nothing_half_done() {
    Empty_Card();
    Put("/a/1.mp3", "cbr.mp3");
    Put("/a/2.mp3", "cbr.mp3");
    Put("/b/3.mp3", "cbr.mp3");
    Start();
    const std::string saved = Contents(s_card["/.mika/library.bin"].file);

    Put("/0.mp3", "vbr.mp3");
    Put("/c/4.mp3", "vbr.mp3");
    static bool left_while_scanning;
    s_on_open = [](const std::string&) {
        Library_LeaveCard();
        left_while_scanning = Library_HasLeftCard();
    };
    s_opened.clear();
    s_written.clear();
    Events();
    Library_Rescan();
    CHECK(!left_while_scanning);  // The file that is being read is still open
    CHECK(Library_HasLeftCard());
    CHECK(s_opened == Strings{"/0.mp3"});  // The one it was at, and no other
    CHECK(s_written.empty() && Contents(s_card["/.mika/library.bin"].file) == saved);
    CHECK(Library_Songs(LIBRARY_ALL_SONGS).size() == 4);  // None is taken for gone
    const std::vector<LibraryState> events = Events();
    CHECK(!events.empty() && !events.back().scanning);

    s_on_open = nullptr;
    s_opened.clear();
    Library_Rescan();
    CHECK(s_opened.empty() && s_written.empty() && Events().empty());
    Start();  // Also a start of the service that comes late
    CHECK(s_opened.empty() && s_written.empty() && Library_HasLeftCard());
}

int main(int argc, char**) {
    g_started = true;  // See refusing_mutex.h
    if (argc > 1) {  // A shutdown at the start of the device, before the library
        Library_LeaveCard();
        CHECK(Library_HasLeftCard());
        printf("%d failures\n", s_failures);
        return s_failures == 0 ? 0 : 1;
    }
    s_temporary = fs::temp_directory_path() /
                  ("mika_library_tests_" +
                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(s_temporary);

    const std::pair<const char*, void (*)()> tests[] = {
        {"Reads_the_tags_of_each_format", Reads_the_tags_of_each_format},
        {"Finds_music_in_all_folders_and_nothing_hidden", Finds_music_in_all_folders_and_nothing_hidden},
        {"Orders_songs_by_track_then_name", Orders_songs_by_track_then_name},
        {"Keeps_long_names_and_deep_paths", Keeps_long_names_and_deep_paths},
        {"Reads_only_new_and_changed_files_at_the_next_start", Reads_only_new_and_changed_files_at_the_next_start},
        {"Songs_can_be_used_while_the_scan_goes_on", Songs_can_be_used_while_the_scan_goes_on},
        {"Saved_songs_are_listed_before_the_card_is_gone_through",
         Saved_songs_are_listed_before_the_card_is_gone_through},
        {"Leaves_damaged_files_out", Leaves_damaged_files_out},
        {"Tries_a_file_it_could_not_read_again", Tries_a_file_it_could_not_read_again},
        {"Keeps_the_songs_of_a_folder_it_cannot_list", Keeps_the_songs_of_a_folder_it_cannot_list},
        {"A_card_pulled_out_loses_nothing", A_card_pulled_out_loses_nothing},
        {"Works_without_a_card", Works_without_a_card},
        {"Writes_nothing_on_a_card_without_music", Writes_nothing_on_a_card_without_music},
        {"Says_so_if_the_task_cannot_start", Says_so_if_the_task_cannot_start},
        {"Survives_a_damaged_or_unfinished_index", Survives_a_damaged_or_unfinished_index},
        {"Holds_2000_songs_in_PSRAM", Holds_2000_songs_in_PSRAM},
        {"Stops_safely_when_memory_runs_out", Stops_safely_when_memory_runs_out},
        {"Reads_the_older_and_rarer_kinds_of_tags", Reads_the_older_and_rarer_kinds_of_tags},
        {"Reads_tags_from_other_layouts", Reads_tags_from_other_layouts},
        {"Survives_damage_anywhere", Survives_damage_anywhere},
        {"A_rescan_finds_what_changed", A_rescan_finds_what_changed},
        {"A_shutdown_stops_the_scan_and_saves_nothing_half_done", A_shutdown_stops_the_scan_and_saves_nothing_half_done},
    };
    for (const auto& [name, test] : tests) {
        const int before = s_failures;
        test();
        printf("%s %s\n", s_failures == before ? "ok    " : "FAILED", name);
        fflush(stdout);
    }

    CHECK(s_unheld == 0);  // Every user of the card holds it while something is open
    fs::remove_all(s_temporary);
    printf("%d failures\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
