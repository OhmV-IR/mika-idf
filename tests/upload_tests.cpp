// Tests for the upload page: what a browser may do on the SD card, the requests, and turning uploads on and off.
// See CMakeLists.txt for how to run them.
//
// The pretend card finds names as FAT does: in any capitals, by their short form such as "MIKA~1", without the dots and
// spaces at the end, and with a backslash between folders. So a name that is passed on unchecked would get through here
// as it would on the card.
#include "CardUse.h"
#include "DisplayService.h"
#include "Events.h"
#include "LibraryFiles.h"
#include "LibraryService.h"
#include "RadioService.h"
#include "Services.h"
#include "UploadApi.h"
#include "UploadCard.h"
#include "UploadFiles.h"
#include "UploadLimit.h"
#include "UploadServer.h"
#include "UploadService.h"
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
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _MSC_VER
#pragma warning(disable : 4996)  // fopen is fine here
#endif

using namespace std::chrono_literals;
namespace fs = std::filesystem;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The card ----

struct Node {
    bool folder = false;
    bool hidden = false;
    std::string data;
    std::string alias;  // FAT's short name
    bool operator==(const Node&) const = default;
};

static std::map<std::string, Node> s_card;  // By the full path
static bool s_there = true;
static uint64_t s_free = 0;
static int s_writes_left = -1;  // Writes until they fail, -1 for never
static bool s_write_pulls_card = false;
static std::string s_rename_fails;  // Renaming to a path with this ending fails
static std::vector<std::string> s_log;  // Everything that changed the card

static std::string Upper(std::string text) {
    for (char& c : text) {
        c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    }
    return text;
}

static std::string Name_Of(const std::string& path) { return path.substr(path.rfind('/') + 1); }
static std::string Parent_Of(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == 0 ? "/" : path.substr(0, slash);
}
static std::string Join(const std::string& folder, const std::string& name) {
    return folder == "/" ? "/" + name : folder + "/" + name;
}

// As FatFS reads a path: the path it means, whether or not that exists. Empty if it is no path at all
static std::string Fat_Path(const std::string& path) {
    std::string found = "/";
    std::string part;
    for (size_t i = 0; i <= path.size(); i++) {
        const char c = i < path.size() ? path[i] : '/';
        if (c != '/' && c != '\\' && static_cast<unsigned char>(c) >= ' ') {
            part += c;
            continue;
        }
        if (!part.empty()) {
            while (!part.empty() && (part.back() == '.' || part.back() == ' ')) {
                part.pop_back();
            }
            if (part.empty()) {
                return "";
            }
            std::string next = Join(found, part);
            for (const auto& [other, node] : s_card) {
                if (Parent_Of(other) == found &&
                    (Upper(Name_Of(other)) == Upper(part) || (!node.alias.empty() && Upper(node.alias) == Upper(part)))) {
                    next = other;
                }
            }
            found = next;
            part.clear();
        }
        if (static_cast<unsigned char>(c) < ' ') {
            break;  // FatFS takes it as the end
        }
    }
    return found;
}

static bool Is_Folder(const std::string& path) {
    return path == "/" || (s_card.count(path) != 0 && s_card[path].folder);
}

static void Add_Folder(const std::string& path, bool hidden = false, const std::string& alias = "") {
    if (path == "/") {
        return;
    }
    if (s_card.count(path) == 0) {
        Add_Folder(Parent_Of(path));
        s_card[path] = {true, hidden, "", alias};
    }
}

static void Add_File(const std::string& path, const std::string& data, bool hidden = false,
                     const std::string& alias = "") {
    Add_Folder(Parent_Of(path));
    s_card[path] = {false, hidden, data, alias};
}

static std::string Sample(const char* name) {
    std::ifstream in(fs::path(LIBRARY_SAMPLES) / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static const std::string JPEG = "\xFF\xD8\xFF\xE0 a picture";

static void Empty_Card() {
    s_card.clear();
    s_there = true;
    s_free = 100 * 1024 * 1024;
    s_writes_left = -1;
    s_write_pulls_card = false;
    s_rename_fails.clear();
    s_log.clear();
}

// A card with music, and things that the page must not reach
static void Usual_Card() {
    Empty_Card();
    Add_File("/loose.mp3", "loose");
    Add_File("/Jazz/So What.mp3", "so what");
    Add_File("/Jazz/cover.jpg", JPEG);
    Add_File("/Jazz/notes.txt", "my notes");
    Add_Folder("/.mika", false, "MIKA~1");
    Add_File("/.mika/library.bin", "index");
    Add_Folder("/System Volume Information", true, "SYSTEM~1");
    Add_File("/System Volume Information/IndexerVolumeGuid", "guid");
    Add_File("/secret.mp3", "hidden", true);
    Add_File("/.dot.mp3", "dot");
    Add_File("/A very long name.mp3", "long", false, "AVERYL~1.MP3");
}

bool LibraryFiles_CardThere() {
    return s_there;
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
    const std::string at = Fat_Path(folder);
    if (!s_there || at.empty() || !Is_Folder(at)) {
        return false;
    }
    for (const auto& [path, node] : s_card) {
        if (Parent_Of(path) == at) {
            entries->push_back({PsramString(Name_Of(path).c_str()), node.folder, node.hidden,
                                static_cast<uint32_t>(node.data.size()), 1});
        }
    }
    return true;
}

static fs::path s_temporary;

FILE* LibraryFiles_Open(const char* path, const char*) {
    Check_Held();
    const std::string at = Fat_Path(path);
    if (!s_there || s_card.count(at) == 0 || s_card[at].folder) {
        return nullptr;
    }
    const fs::path copy = s_temporary / "opened";
    std::ofstream(copy, std::ios::binary) << s_card[at].data;
    return fopen(copy.string().c_str(), "rb");
}

bool LibraryFiles_MakeFolder(const char* path) {
    const std::string at = Fat_Path(path);
    if (!s_there || at.empty()) {
        return false;
    }
    if (s_card.count(at) != 0) {
        return true;  // As LibraryFiles.cpp: there is something of this name
    }
    if (!Is_Folder(Parent_Of(at))) {
        return false;
    }
    s_log.push_back("folder " + at);
    s_card[at] = {true, false, "", ""};
    return true;
}

bool LibraryFiles_Remove(const char* path) {
    const std::string at = Fat_Path(path);
    if (!s_there || s_card.count(at) == 0) {
        return false;
    }
    for (const auto& [other, node] : s_card) {
        if (Parent_Of(other) == at) {
            return false;  // Not empty
        }
    }
    s_log.push_back("remove " + at);
    s_card.erase(at);
    return true;
}

bool LibraryFiles_Rename(const char* from, const char* to) {
    const std::string old = Fat_Path(from);
    const std::string target = Fat_Path(to);
    const std::string wanted = to;
    if (!s_there || s_card.count(old) == 0 || target.empty() || (s_card.count(target) != 0 && target != old) ||
        (!s_rename_fails.empty() && wanted.size() >= s_rename_fails.size() &&
         wanted.compare(wanted.size() - s_rename_fails.size(), std::string::npos, s_rename_fails) == 0)) {
        return false;
    }
    // The new name as it was asked for, which matters for a change of capitals only
    const std::string at = Join(Parent_Of(target), Name_Of(wanted));
    std::map<std::string, Node> moved;
    for (auto it = s_card.begin(); it != s_card.end();) {
        if (it->first == old || it->first.rfind(old + "/", 0) == 0) {
            moved[at + it->first.substr(old.size())] = it->second;
            it = s_card.erase(it);
        } else {
            ++it;
        }
    }
    s_card.insert(moved.begin(), moved.end());
    s_log.push_back("rename " + old + " to " + at);
    return true;
}

bool UploadCard_Free(uint64_t* bytes) {
    *bytes = s_free;
    return s_there;
}

static std::map<int, std::string> s_open;
static int s_next_file = 3;
static int s_syncs = 0;

int UploadCard_Create(const char* path) {
    Check_Held();
    const std::string at = Fat_Path(path);
    if (!s_there || at.empty() || s_card.count(at) != 0 || !Is_Folder(Parent_Of(at))) {
        return -1;
    }
    s_log.push_back("create " + at);
    s_card[at] = {false, false, "", ""};
    s_open[s_next_file] = at;
    return s_next_file++;
}

bool UploadCard_Write(int file, const void* data, size_t length) {
    if (s_writes_left == 0 && s_write_pulls_card) {
        s_there = false;
    }
    if (!s_there || s_writes_left == 0 || length > s_free) {
        s_free = length > s_free ? 0 : s_free;
        return false;
    }
    s_writes_left -= s_writes_left > 0 ? 1 : 0;
    s_free -= length;
    s_card[s_open.at(file)].data.append(static_cast<const char*>(data), length);
    return true;
}

bool UploadCard_Sync(int) {
    s_syncs++;
    return s_there;
}

bool UploadCard_Close(int file) {
    CHECK(s_open.erase(file) == 1);
    return s_there;
}

TagsResult UploadCard_CheckSong(const char* path, uint32_t size, AudioFormat format) {
    const std::string at = Fat_Path(path);
    CHECK(s_card.count(at) != 0 && s_card[at].data.size() == size);
    const fs::path copy = s_temporary / "checked";
    std::ofstream(copy, std::ios::binary) << s_card[at].data;
    FILE* file = fopen(copy.string().c_str(), "rb");
    SongTags tags;
    const TagsResult result = SongTags_Read(file, size, format, &tags);
    fclose(file);
    return result;
}

// ---- Around the service ----

static std::atomic<int> s_rescans = 0;
void Library_Rescan() { s_rescans++; }

static std::atomic<int> s_awake_time = 0;  // Seconds, of the newest hold for an upload
void Display_KeepAwake(AwakeReason reason, std::chrono::seconds time) {
    if (reason == AWAKE_UPLOADING) {
        s_awake_time = static_cast<int>(time.count());
    }
}

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

static std::atomic<bool> s_server_works = true;
static std::atomic<bool> s_serving = false;
static std::atomic<int> s_starts = 0;
static std::mutex s_address_mutex;
static std::string s_address = "http://192.168.1.20";
static std::atomic<uint32_t> s_random = 1234567;

bool UploadServer_Start() {
    CHECK(!s_serving);
    s_serving = s_server_works.load();
    s_starts += s_serving ? 1 : 0;
    return s_serving;
}
// Like the real one, it returns once no request is being handled
static std::atomic<bool> s_request_running = false;
static std::atomic<bool> s_stopping = false;
void UploadServer_Stop() {
    CHECK(s_serving);
    s_stopping = true;
    while (s_request_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    s_stopping = false;
    s_serving = false;
}
std::string UploadServer_Address(bool hotspot) {
    std::lock_guard<std::mutex> lock(s_address_mutex);
    return hotspot ? "http://192.168.4.1" : s_address;
}

// The Wi-Fi service: the hotspot as it was last asked for
static std::mutex s_hotspot_mutex;
static std::string s_hotspot;  // Name and password. Empty if there is none
static int s_offers = 0;
void Wifi_OfferHotspot(const std::string& name, const std::string& password) {
    CHECK(s_serving);  // Nothing to reach on it otherwise
    std::lock_guard<std::mutex> lock(s_hotspot_mutex);
    s_hotspot = name + " " + password;
    s_offers++;
}
void Wifi_CloseHotspot(const std::string& name) {
    CHECK(!s_serving);  // Its last answers still need the network
    std::lock_guard<std::mutex> lock(s_hotspot_mutex);
    CHECK(s_hotspot.empty() || s_hotspot.starts_with(name + " "));
    s_hotspot.clear();
}
static std::string Hotspot() {
    std::lock_guard<std::mutex> lock(s_hotspot_mutex);
    return s_hotspot;
}
uint32_t UploadServer_Random() { return s_random += 7654321; }

// ---- Requests ----

static bool s_holds_card = false;  // The request's body is only read while the card is held

// The body of a request, which arrives in pieces
struct Wire : WebSource {
    std::string data;
    size_t at = 0;
    size_t piece = 1000;
    size_t lost_after = SIZE_MAX;  // Bytes
    size_t stopped_after = SIZE_MAX;
    bool trusted = false;
    void Trusted() override { trusted = true; }
    int Read(uint8_t* buffer, size_t length) override {
        if (s_holds_card) {
            CHECK(!CardMount().Allowed());  // Also while it waits for data, so that no card is mounted
        }
        if (at >= stopped_after) {
            return -1;
        }
        if (at >= lost_after || at >= data.size()) {
            return 0;
        }
        const size_t count = std::min({length, piece, data.size() - at, lost_after - at, stopped_after - at});
        memcpy(buffer, data.data() + at, count);
        at += count;
        return static_cast<int>(count);
    }
};

struct Watcher : UploadWatcher {
    int used = 0;
    int changed = 0;
    int stored = 0;
    int given_up = 0;
    uint64_t received = 0;
    uint64_t size = 0;
    void Used() override { used++; }
    void Receiving(std::string_view, uint64_t so_far, uint64_t total) override {
        CHECK(so_far >= received || so_far == 0);
        CHECK(so_far <= total);
        received = so_far;
        size = total;
    }
    void Received(bool ok) override { (ok ? stored : given_up)++; }
    void Changed() override { changed++; }
};

static Watcher s_watcher;

static WebReply Send(const char* request, Wire& body, const char* pin = "123456") {
    const std::string path = std::string("/api/") + request;
    s_holds_card = true;
    const WebReply reply = UploadApi_Handle({path, pin, body.data.size(), &body});
    s_holds_card = false;
    return reply;
}

static WebReply Post(const char* request, const std::string& text, const char* pin = "123456") {
    Wire body;
    body.data = text;
    return Send(request, body, pin);
}

static Wire File(const std::string& folder, const std::string& name, const std::string& contents) {
    Wire wire;
    wire.data = folder + "\n" + name + "\n" + contents;
    return wire;
}

static WebReply Upload(const std::string& folder, const std::string& name, const std::string& contents) {
    Wire wire = File(folder, name, contents);
    return Send("upload", wire);
}

static bool Has(const WebReply& reply, const std::string& text) {
    return std::string(reply.body.c_str()).find(text) != std::string::npos;
}

static void Fresh() {
    Usual_Card();
    s_watcher = Watcher();
    UploadApi_Start("123456", &s_watcher);
}

// Files in the upload folder
static std::vector<std::string> Temporaries() {
    std::vector<std::string> paths;
    for (const auto& [path, node] : s_card) {
        if (path.rfind("/.mika/upload/", 0) == 0) {
            paths.push_back(path);
        }
    }
    return paths;
}

// The card without the folders for uploading
static std::map<std::string, Node> Music() {
    std::map<std::string, Node> card = s_card;
    card.erase("/.mika/upload");
    return card;
}

// ---- Tests ----

static void Adds_music_and_covers() {
    Fresh();
    const std::string song = Sample("cbr.mp3");
    CHECK(song.size() > 3 * UPLOAD_CHUNK / 2 || !song.empty());
    WebReply reply = Upload("/Jazz", "New Song.mp3", song);
    CHECK(reply.status == 200 && !reply.close);
    CHECK(s_card["/Jazz/New Song.mp3"].data == song);
    CHECK(Upload("/", "Ünïcode 漢字.flac", Sample("lossless.flac")).status == 200);
    CHECK(Upload("/Jazz", "back.PNG", "\x89PNG\r\n\x1a\n rest").status == 200);
    CHECK(Temporaries().empty());
    CHECK(s_watcher.stored == 3 && s_watcher.changed == 3 && s_watcher.given_up == 0);
    CHECK(s_watcher.received == s_watcher.size);
    CHECK(s_syncs >= 3);  // So that a file that was cut off can be deleted
    // Every sample that the library reads is accepted
    for (const char* sample : {"adts.aac", "itunes.m4a", "pcm.wav", "vorbis.ogg", "voice.opus", "flac-in.oga",
                               "untagged.mp3", "vbr.mp3"}) {
        CHECK(Upload("/", sample, Sample(sample)).status == 200);
    }
}

static void Files_of_any_size_arrive_whole() {
    for (const size_t size : {size_t(1), UPLOAD_CHUNK - 1, UPLOAD_CHUNK, UPLOAD_CHUNK + 1, 5 * UPLOAD_CHUNK + 123}) {
        for (const size_t piece : {size_t(1), size_t(7), size_t(1460), size_t(100000)}) {
            if (piece < 100 && size > UPLOAD_CHUNK + 1) {
                continue;
            }
            Fresh();
            std::string contents = JPEG;
            for (size_t i = contents.size(); i < size; i++) {
                contents += static_cast<char>(i * 31 + i / 251);
            }
            contents.resize(size);
            Wire wire = File("/Jazz", "big.jpg", contents);
            wire.piece = piece;
            const WebReply reply = Send("upload", wire);
            if (size < 3) {
                CHECK(reply.status == 415);  // Too short to be a picture
            } else {
                CHECK(reply.status == 200 && s_card["/Jazz/big.jpg"].data == contents);
            }
        }
    }
}

static void Nothing_reaches_outside_the_music() {
    Fresh();
    const auto before = s_card;
    const std::string song = Sample("cbr.mp3");
    const std::vector<std::string> folders = {
        "", "Jazz", "..", "/..", "/../..", "/Jazz/..", "/Jazz/../.mika", "/.", "/./Jazz", "//", "//Jazz", "/Jazz/",
        "/.mika", "/.mika/upload", "/.MIKA", "/MIKA~1", "/mika~1", "/.mika.", "/.mika ", "/Jazz\\..", "\\.mika",
        "/Jazz\\", "/JAZZ", "/jazz", "/Jazz.", "/Jazz ", "/System Volume Information", "/SYSTEM~1",
        "/loose.mp3/x", "/%2e%2e", "/Jazz%2F..", "/\xC0\xAE\xC0\xAE", "/\xC0\xAF.mika", "/Jazz\x01/x",
        std::string("/Jazz\0/..", 9), "/" + std::string(2000, 'a'), "/Jazz/\xEF\xBC\x8E\xEF\xBC\x8E"};
    for (const std::string& folder : folders) {
        const WebReply listed = Post("list", folder + "\n");
        const WebReply added = Upload(folder, "x.mp3", song);
        const WebReply made = Post("mkdir", folder + "\nx\n");
        const WebReply checked = Post("check", folder + "\nx.mp3\n10\n");
        if (listed.status == 200 || added.status == 200 || made.status == 200 || checked.status == 200) {
            printf("  '%s': %d %d %d %d\n", folder.c_str(), listed.status, added.status, made.status, checked.status);
            s_failures++;
        }
        CHECK(Post("delete", folder + "\n").status != 200);
        CHECK(Post("rename", folder + "\nrenamed\n").status != 200);
    }
    // Nothing goes into a file
    CHECK(Post("list", "/loose.mp3\n").status == 404 && Upload("/loose.mp3", "x.mp3", song).status == 404);
    CHECK(Post("mkdir", "/loose.mp3\nx\n").status == 404);
    CHECK(Music() == before);

    const std::vector<std::string> names = {
        "", ".", "..", ".hidden.mp3", "../x.mp3", "..\\x.mp3", "Jazz/x.mp3", "a\\b.mp3", "/x.mp3", "C:x.mp3", "x?.mp3",
        "x*.mp3", "x\".mp3", "<x>.mp3", "x|.mp3", " x.mp3", "x.mp3 ", "x.mp3.", "x\x01.mp3", "x\x7f.mp3",
        "\xC0\xAF.mp3", "\xED\xA0\x80.mp3", "\xF4\x90\x80\x80.mp3", "\x80.mp3", "x\xC3.mp3",
        std::string("x\0.mp3", 6), std::string(252, 'a') + ".mp3"};
    for (const std::string& name : names) {
        const WebReply added = Upload("/Jazz", name, song);
        const WebReply made = Post("mkdir", "/Jazz\n" + name + "\n");
        const WebReply renamed = Post("rename", "/Jazz/So What.mp3\n" + name + "\n");
        if (added.status == 200 || made.status == 200 || renamed.status == 200) {
            printf("  '%s': %d %d %d\n", name.c_str(), added.status, made.status, renamed.status);
            s_failures++;
        }
    }
    CHECK(Music() == before);
    // The longest name is fine, also in 3 bytes a letter
    CHECK(Upload("/Jazz", std::string(251, 'a') + ".mp3", song).status == 200);
    std::string long_name;
    for (int i = 0; i < 251; i++) {
        long_name += "\xE6\xBC\xA2";
    }
    CHECK(Upload("/Jazz", long_name + ".mp3", song).status == 200);
}

static void Only_music_and_covers_are_touched() {
    Fresh();
    const auto before = s_card;
    for (const char* name : {"x.txt", "x.exe", "x.html", "x.json", "library.bin", "x", "x.mp3.exe", "x.mp4"}) {
        CHECK(Upload("/Jazz", name, "data").status == 415);
    }
    CHECK(Post("delete", "/Jazz/notes.txt\n").status == 404);
    CHECK(Post("rename", "/Jazz/notes.txt\nx.txt\n").status == 404);
    CHECK(Post("delete", "/secret.mp3\n").status == 404);
    CHECK(Post("delete", "/.dot.mp3\n").status == 400);
    CHECK(Post("delete", "/AVERYL~1.MP3\n").status == 404);
    CHECK(Post("rename", "/AVERYL~1.MP3\nx.mp3\n").status == 404);
    CHECK(Post("delete", "/LOOSE.MP3\n").status == 404);
    CHECK(Post("delete", "/\n").status == 400);
    CHECK(Post("rename", "/\nx\n").status == 400);
    CHECK(Post("rename", "/Jazz/So What.mp3\nSo What.wav\n").status == 400);
    CHECK(Post("rename", "/Jazz/So What.mp3\nSo What\n").status == 400);
    CHECK(Post("rename", "/Jazz/cover.jpg\ncover.mp3\n").status == 400);
    CHECK(Music() == before);
}

static void Never_writes_over_anything() {
    Fresh();
    const auto before = s_card;
    const std::string song = Sample("cbr.mp3");
    CHECK(Upload("/Jazz", "So What.mp3", song).status == 409);
    CHECK(Upload("/Jazz", "so what.MP3", song).status == 409);
    CHECK(Upload("/", "Jazz", song).status == 415);
    CHECK(Upload("/", "AVERYL~1.MP3", song).status != 200);  // The short name of another file
    CHECK(Post("rename", "/loose.mp3\nsecret.mp3\n").status == 409);
    CHECK(Post("rename", "/loose.mp3\nAVERYL~1.MP3\n").status == 500);
    CHECK(Post("rename", "/loose.mp3\na very long name.mp3\n").status == 409);
    CHECK(Post("rename", "/Jazz\nloose.mp3\n").status == 409);
    CHECK(Post("mkdir", "/\nloose.mp3\n").status == 409);
    CHECK(Post("mkdir", "/\nMIKA~1\n").status == 409);  // Not "/.mika"
    CHECK(Post("mkdir", "/\nSYSTEM~1\n").status == 409);
    CHECK(Post("mkdir", "/\nSystem Volume Information\n").status == 409);
    CHECK(Music() == before);
    CHECK(Temporaries().empty());
    // A folder that is there already is picked, also in other capitals
    WebReply reply = Post("mkdir", "/\njazz\n");
    CHECK(reply.status == 200 && reply.body == "{\"name\":\"Jazz\"}");
    CHECK(Music() == before);
}

static void Makes_renames_and_deletes() {
    Fresh();
    CHECK(Post("mkdir", "/Jazz\nBebop\n").body == "{\"name\":\"Bebop\"}");
    CHECK(s_card["/Jazz/Bebop"].folder);
    CHECK(Post("rename", "/Jazz/So What.mp3\nBlue in Green.mp3\n").status == 200);
    CHECK(s_card["/Jazz/Blue in Green.mp3"].data == "so what" && s_card.count("/Jazz/So What.mp3") == 0);
    CHECK(Post("rename", "/Jazz/Blue in Green.mp3\nblue in green.MP3\n").status == 200);  // Only the capitals
    CHECK(s_card.count("/Jazz/blue in green.MP3") == 1);
    CHECK(Post("rename", "/loose.mp3\nloose.mp3\n").status == 200);
    CHECK(Post("rename", "/Jazz\nCool Jazz\n").status == 200);
    CHECK(s_card.count("/Cool Jazz/blue in green.MP3") == 1 && s_card.count("/Cool Jazz/Bebop") == 1);
    CHECK(Post("delete", "/loose.mp3\n").body == "{\"removed\":1,\"kept\":0}");
    CHECK(s_card.count("/loose.mp3") == 0);
}

static void Deleting_a_folder_keeps_what_is_not_music() {
    Fresh();
    Add_File("/Mix/a.mp3", "a");
    Add_File("/Mix/b/c/d.flac", "d");
    Add_File("/Mix/b/c/cover.png", "p");
    Add_File("/Mix/b/._d.flac", "apple");
    Add_File("/Mix/.DS_Store", "apple");
    Add_File("/Mix/b/Thumbs.db", "windows", true);
    WebReply reply = Post("delete", "/Mix\n");
    CHECK(reply.body == "{\"removed\":3,\"kept\":0}");
    CHECK(s_card.count("/Mix") == 0 && s_card.count("/Mix/b/c") == 0);

    Add_File("/Mix/a.mp3", "a");
    Add_File("/Mix/taxes.pdf", "keep");
    Add_File("/Mix/deep/b.mp3", "b");
    Add_File("/Mix/deep/.private/c.mp3", "keep");
    Add_File("/Mix/old/hidden.mp3", "keep", true);
    Add_File("/Mix/gone/e.mp3", "e");
    reply = Post("delete", "/Mix\n");
    CHECK(reply.body == "{\"removed\":3,\"kept\":3}");
    CHECK(s_card.count("/Mix/taxes.pdf") == 1 && s_card.count("/Mix/deep/.private/c.mp3") == 1);
    CHECK(s_card.count("/Mix/old/hidden.mp3") == 1 && s_card.count("/Mix/gone") == 0);
    CHECK(s_card.count("/Mix/a.mp3") == 0 && s_card.count("/Mix/deep/b.mp3") == 0);
    // Nothing outside was touched
    for (const std::string& entry : s_log) {
        CHECK(entry.rfind("remove /Mix", 0) == 0);
    }
}

static void Lists_only_the_music_area() {
    Fresh();
    WebReply reply = Post("list", "/\n");
    CHECK(reply.status == 200);
    CHECK(Has(reply, "\"folders\":[\"Jazz\"]"));
    CHECK(Has(reply, "{\"name\":\"loose.mp3\",\"size\":5}") && Has(reply, "A very long name.mp3"));
    CHECK(!Has(reply, "secret") && !Has(reply, ".dot") && !Has(reply, "mika") && !Has(reply, "System"));
    CHECK(Has(reply, "\"free\":104857600"));
    reply = Post("list", "/Jazz\n");
    CHECK(Has(reply, "cover.jpg") && !Has(reply, "notes.txt"));
    // Names are escaped for JSON
    Add_File("/q\"uo\\te.mp3", "x");  // FAT cannot hold these, but a damaged card might
    Add_File("/tab\there.mp3", "x");
    reply = Post("list", "/\n");
    CHECK(!Has(reply, "tab\there") && !Has(reply, "q\"uo"));
}

static void An_upload_that_fails_leaves_nothing() {
    const std::string song = Sample("cbr.mp3") + std::string(3 * UPLOAD_CHUNK, '\0');
    struct Case {
        const char* what;
        std::function<void(Wire&)> spoil;
        int status;
        bool close;
    };
    const Case cases[] = {
        {"the connection is lost at once", [](Wire& w) { w.lost_after = 20; }, 400, true},
        {"the connection is lost halfway", [&](Wire& w) { w.lost_after = 2 * UPLOAD_CHUNK; }, 400, true},
        {"uploads are turned off", [&](Wire& w) { w.stopped_after = 2 * UPLOAD_CHUNK; }, 503, true},
        {"the card is full", [](Wire&) { s_free = 2000000; s_writes_left = 2; }, 500, false},
        {"a write fails", [](Wire&) { s_writes_left = 1; }, 500, false},
        {"the last rename fails", [](Wire&) { s_rename_fails = "new.mp3"; }, 500, false},
        {"the first rename fails", [](Wire&) { s_rename_fails = ".RDY"; }, 500, false},
    };
    for (const Case& c : cases) {
        Fresh();
        const auto before = s_card;
        Wire wire = File("/Jazz", "new.mp3", song);
        c.spoil(wire);
        const WebReply reply = Send("upload", wire);
        if (reply.status != c.status || reply.close != c.close || Music() != before || !Temporaries().empty() ||
            s_watcher.given_up != 1 || s_watcher.changed != 0 || !s_open.empty()) {
            printf("  when %s: status %d, close %d, %u left over\n", c.what, reply.status, reply.close,
                   static_cast<unsigned>(Temporaries().size()));
            s_failures++;
        }
    }
    // With the card pulled out, what was written stays until a clean up
    Fresh();
    const auto before = s_card;
    s_writes_left = 2;
    s_write_pulls_card = true;
    CHECK(Upload("/Jazz", "new.mp3", song).status == 503);
    CHECK(s_card.count("/Jazz/new.mp3") == 0 && Temporaries().size() == 1);
    s_there = true;
    s_writes_left = -1;
    CHECK(Upload("/Jazz", "other.mp3", Sample("cbr.mp3")).status == 200);  // Takes another name
    CHECK(Temporaries().size() == 1);
    UploadFiles_CleanUp();
    CHECK(Temporaries().empty());
    s_card.erase("/Jazz/other.mp3");
    CHECK(Music() == before);
}

static void Clean_up_deletes_only_what_was_still_arriving() {
    Fresh();
    Add_File("/.mika/upload/00000001.PRT", "half");
    Add_File("/.mika/upload/00000007.prt", "half");
    // May share its data with a file in a folder, see UploadFiles.cpp
    Add_File("/.mika/upload/00000009.RDY", "complete");
    UploadFiles_CleanUp();
    CHECK((Temporaries() == std::vector<std::string>{"/.mika/upload/00000009.RDY"}));
    CHECK(s_card.count("/.mika/library.bin") == 1);
    // Its name is not used again
    s_log.clear();
    CHECK(Upload("/Jazz", "new.mp3", Sample("cbr.mp3")).status == 200);
    CHECK(!s_log.empty() && s_log.front() == "create /.mika/upload/00000010.PRT");
    CHECK(Temporaries().size() == 1);
}

static void Clean_up_finishes_a_move_that_was_cut_off() {
    Fresh();
    const std::string song = Sample("cbr.mp3");
    // As the power leaves it between the two moves of an upload
    Add_File("/.mika/upload/00000001.RDY", song);
    Add_File("/.mika/upload/00000001.TO", "/Jazz/new.mp3");
    CHECK(UploadFiles_CleanUp());
    CHECK(s_card.count("/Jazz/new.mp3") == 1 && s_card["/Jazz/new.mp3"].data == song);
    CHECK(Temporaries().empty());
    CHECK(!UploadFiles_CleanUp());

    // Nowhere to put it: it may be the only copy, or share its data with one in a folder, so it stays. It is not tried
    // again, as what is there now may be deleted later
    const std::string places[] = {"/Jazz/new.mp3", "/jazz/NEW.mp3", "/Gone/new.mp3", "/.mika/new.mp3", "/../new.mp3",
                                  "/Jazz/../new.mp3", "/secret.mp3", "/Jazz/new.txt", "new.mp3", "", "/"};
    for (const std::string& place : places) {
        Add_File("/.mika/upload/00000002.RDY", "complete");
        Add_File("/.mika/upload/00000002.TO", place);
        const auto before = Music();
        CHECK(!UploadFiles_CleanUp());
        CHECK((Temporaries() == std::vector<std::string>{"/.mika/upload/00000002.RDY"}));
        std::map<std::string, Node> after = Music();
        CHECK(after.size() == before.size() - 1 && s_card["/Jazz/new.mp3"].data == song);
        s_card.erase("/.mika/upload/00000002.RDY");
    }
    // A ".TO" file on its own, from a cut after the second move
    Add_File("/.mika/upload/00000003.TO", "/Jazz/new.mp3");
    CHECK(!UploadFiles_CleanUp() && Temporaries().empty());

    // A move that fails while the device runs is reported, and not made good for later
    Fresh();
    s_rename_fails = "new.mp3";
    CHECK(Upload("/Jazz", "new.mp3", song).status == 500);
    s_rename_fails.clear();
    CHECK(Temporaries().empty() && !UploadFiles_CleanUp() && s_card.count("/Jazz/new.mp3") == 0);
}

// The server asks this before each receive and send
static void A_slow_request_is_given_up() {
    const UploadLimit::Time start = std::chrono::steady_clock::now();
    const auto at = [start](int seconds) { return start + std::chrono::seconds(seconds); };
    const int time = static_cast<int>(UPLOAD_REQUEST_TIME.count());
    UploadLimit limit;
    limit.Start();
    // However often something arrives
    limit.Opened(5);
    for (int second = 0; second < time; second++) {
        CHECK(limit.MayReceive(5, at(second)));
    }
    CHECK(!limit.MayReceive(5, at(time)) && !limit.MaySend(5, at(time)));
    // Another connection has its own time, and so has the next one with the same number
    CHECK(limit.MayReceive(6, at(time)));
    limit.Opened(6);
    CHECK(limit.MayReceive(6, at(5 * time)));
    // So has the next request on a connection
    limit.Done();
    CHECK(limit.MayReceive(6, at(9 * time)));
    // With the PIN, as long as it takes, for this request only
    limit.Trusted();
    CHECK(limit.MayReceive(6, at(100 * time)) && limit.MaySend(6, at(100 * time)));
    limit.Done();
    CHECK(limit.MayReceive(6, at(101 * time)) && !limit.MayReceive(6, at(102 * time)));
    // Turning off ends all of it, also with the PIN. A last answer may still go out
    limit.Done();
    CHECK(limit.MayReceive(7, at(200)));
    limit.Trusted();
    limit.Stop(at(200));
    CHECK(limit.Stopping() && !limit.MayReceive(7, at(200)) && !limit.MayReceive(8, at(200)));
    CHECK(limit.MaySend(7, at(201)) && !limit.MaySend(7, at(200) + UPLOAD_LAST_ANSWERS));
    limit.Start();
    CHECK(!limit.Stopping() && limit.MayReceive(7, at(300)));
}

static void Says_why_a_file_is_refused() {
    Fresh();
    const auto before = s_card;
    CHECK(Upload("/", "fake.mp3", "this is not music at all, only text in a file that says so").status == 415);
    CHECK(Upload("/", "fake.flac", std::string(5000, 'x')).status == 415);
    CHECK(Upload("/", "fake.jpg", "GIF89a").status == 415);
    WebReply reply = Upload("/", "empty.mp3", "");
    CHECK(reply.status == 400 && Has(reply, "empty"));
    CHECK(Music() == before);

    s_free = UPLOAD_RESERVE + 100;
    reply = Post("check", "/\nbig.mp3\n101\n");
    CHECK(reply.status == 507 && Has(reply, "full"));
    CHECK(Post("check", "/\nbig.mp3\n100\n").status == 200);
    CHECK(Upload("/", "big.mp3", std::string(101, 'x')).status == 507);
    s_free = 1ULL << 40;
    CHECK(Post("check", "/\nbig.mp3\n4294967296\n").status == 413);
    CHECK(Post("check", "/\nbig.mp3\n-1\n").status == 400);
    CHECK(Post("check", "/\nbig.mp3\n99999999999999999999\n").status == 400);
    CHECK(Music() == before);

    s_there = false;
    for (const char* request : {"list", "mkdir", "rename", "delete", "check", "upload"}) {
        const std::string name = request;
        const std::string text = name == "check" ? "/\nx.mp3\n5\n" : name == "upload" ? "/\nx.mp3\ndata"
                                 : name == "list" || name == "delete" ? "/Jazz\n" : "/Jazz\nx\n";
        reply = Post(request, text);
        CHECK(reply.status == 503 && Has(reply, "No SD card"));
    }
    CHECK(Music() == before);
}

static void Refused_files_are_read_to_the_end() {
    Fresh();
    Wire wire = File("/Jazz", "So What.mp3", std::string(100000, 'x'));
    WebReply reply = Send("upload", wire);
    CHECK(reply.status == 409 && !reply.close && wire.at == wire.data.size());
    wire = File("/Jazz", "So What.mp3", std::string(2000000, 'x'));
    reply = Send("upload", wire);
    CHECK(reply.status == 409 && reply.close && wire.at < 1000);
    wire = File("/Jazz", "x.txt", "short");
    reply = Send("upload", wire);
    CHECK(reply.status == 415 && !reply.close && wire.at == wire.data.size());
}

static void Survives_requests_that_make_no_sense() {
    Fresh();
    const auto before = s_card;
    for (const char* request : {"list", "mkdir", "rename", "delete", "check", "upload", "", "nothing", "list/x"}) {
        for (const std::string& text : {std::string(), std::string("/"), std::string("\n\n\n\n\n"),
                                        std::string(5000, 'a'), std::string(10000, '\n'), std::string("/\n/\n/\n")}) {
            CHECK(Post(request, text).status != 200);
        }
    }
    // A body that is shorter than it said
    Wire wire;
    wire.data = "/Jazz\n";
    wire.lost_after = 3;
    CHECK(Send("delete", wire).status == 400);
    CHECK(Music() == before);
    // Random names and paths
    uint32_t seed = 1;
    const std::string letters = "/\\.. ~1aAjJzZmMiIkK%\xC3\xBC\xC0\xAF\n:*";
    for (int i = 0; i < 3000; i++) {
        std::string path = "/";
        for (int j = 0; j < 12; j++) {
            seed = seed * 1103515245 + 12345;
            path += letters[(seed >> 16) % letters.size()];
        }
        Post("delete", path + "\n");
        Post("rename", path + "\n" + path.substr(1) + "\n");
    }
    CHECK(Music() == before);
}

static void Needs_the_pin() {
    Fresh();
    const auto before = s_card;
    const std::string song = Sample("cbr.mp3");
    const struct {
        const char* request;
        const char* text;
    } requests[] = {{"list", "/\n"}, {"mkdir", "/\nx\n"}, {"rename", "/loose.mp3\nx.mp3\n"},
                    {"delete", "/loose.mp3\n"}, {"check", "/\nx.mp3\n5\n"}, {"upload", "/\nx.mp3\ndata"}};
    for (const auto& r : requests) {
        for (const char* pin : {static_cast<const char*>(nullptr), ""}) {
            const WebReply reply = Post(r.request, r.text, pin);
            CHECK(reply.status == 401 && reply.close);
        }
    }
    CHECK(Music() == before && s_watcher.used == 0);
    // Nothing of a file is read without it
    Wire wire = File("/", "x.mp3", song);
    CHECK(Send("upload", wire, "000000").status == 401 && wire.at == 0);
    CHECK(Has(Post("parts", ""), "{\"music\":true,\"radio\":true,\"calendar\":true}"));
    CHECK(!wire.trusted);  // So the server gives it little time
    Wire right = File("/", "x.mp3", song);
    CHECK(Send("check", right).status != 401 && right.trusted);
    s_watcher.used = 0;
    // Missing PINs were not counted. 8 wrong ones are left, then one more, and then none, also not the right one
    for (int i = 0; i < UPLOAD_PIN_TRIES - 2; i++) {
        CHECK(Post("list", "/\n", i % 2 == 0 ? "12345" : "1234567").status == 401);
    }
    CHECK(Post("list", "/\n").status == 200);  // Does not give new tries
    CHECK(Post("list", "/\n", "123457").status == 429);
    for (const auto& r : requests) {
        const WebReply reply = Post(r.request, r.text);
        CHECK(reply.status == 429 && Has(reply, "Too many"));
    }
    CHECK(Music() == before);
    UploadApi_Start("654321", &s_watcher);
    CHECK(Post("list", "/\n", "654321").status == 200);
    CHECK(Post("list", "/\n").status == 401);
}

// ---- Radio stations ----

static void Keeps_the_calendar_link_secret() {
    Fresh();
    const std::string link = "https://calendar.example.com/ical/me%40example.com/private-0123/basic.ics";
    for (const char* request : {"calendar", "calendar-save", "calendar-remove"}) {
        CHECK(Post(request, "", "000000").status == 401);
    }
    Fresh();
    // It needs no SD card
    s_there = false;
    CHECK(Has(Post("calendar", ""), "{\"state\":\"none\",\"server\":\"\",\"minutes\":0}"));

    WebReply reply = Post("calendar-save", link + "\n");
    CHECK(reply.status == 200 && reply.body == "{}");
    reply = Post("calendar", "");
    CHECK(Has(reply, "{\"state\":\"reading\",\"server\":\"calendar.example.com\",\"minutes\":0}"));
    Post("calendar", "");
    reply = Post("calendar", "");
    CHECK(Has(reply, "\"read\"") && !Has(reply, "private") && !Has(reply, "ical"));

    // A link that cannot work is refused without repeating it, and the one before stays
    for (const char* bad : {"not a link private\n", "http://calendar.example.com/private.ics\n", "\n"}) {
        reply = Post("calendar-save", bad);
        CHECK(reply.status == 400 && !Has(reply, "private.ics"));
    }
    CHECK(Post("calendar-save", link).status == 400);  // Cut off
    CHECK(Post("calendar-save", link + "\n" + link + "\n").status == 400);
    CHECK(Has(Post("calendar", ""), "\"read\""));

    CHECK(Post("calendar-remove", "x\n").status == 400);
    CHECK(Post("calendar-remove", "").status == 200);
    CHECK(Has(Post("calendar", ""), "\"none\""));
}

static void Manages_radio_stations() {
    Fresh();
    const std::vector<RadioStation> before = Radio_Stations();
    // All of them need the PIN
    for (const char* request : {"stations", "station-test", "station-tested", "stations-save"}) {
        const WebReply reply = Post(request, "", "000000");
        CHECK(reply.status == 401 && !Has(reply, "http"));
    }
    CHECK(Radio_Stations() == before);
    Fresh();

    // They need no SD card
    s_there = false;
    WebReply reply = Post("stations", "");
    CHECK(reply.status == 200 && Has(reply, "{\"name\":\"One\",\"url\":\"http://one/\"}") && Has(reply, "\"most\":32"));

    // A test is started and then asked about
    reply = Post("station-test", "https://new/stream\n");
    CHECK(reply.status == 200 && Has(reply, "{\"test\":1}"));
    CHECK(Has(Post("station-tested", "1\n"), "{\"result\":\"testing\"}"));
    CHECK(Has(Post("station-tested", "1\n"), "{\"result\":\"plays\"}"));
    CHECK(Has(Post("station-test", "http://bad/\n"), "{\"test\":2}"));
    CHECK(Has(Post("station-tested", "2\n"), "testing"));
    CHECK(Has(Post("station-tested", "2\n"), "{\"result\":\"failed\",\"error\":\"The speaker cannot play"));
    CHECK(Has(Post("station-tested", "1\n"), "\"stopped\""));
    CHECK(Post("station-tested", "x\n").status == 400);
    for (const char* address : {"ftp://a\n", "javascript:alert(1)\n", "http://\n", "http:///path\n", "http://a b\n",
                                "\n"}) {
        CHECK(Post("station-test", address).status == 400);
    }

    // The new list is saved, with characters that mean something in JSON and HTML kept as they are
    const std::string name = "<img src=x onerror=alert(1)> \"q\" \\ &";
    reply = Post("stations-save", name + "\thttp://one/\nNew\thttps://new/stream\n");
    CHECK(reply.status == 200);
    CHECK((Radio_Stations() == std::vector<RadioStation>{{name, "http://one/"}, {"New", "https://new/stream"}}));
    CHECK(Has(Post("stations", ""), "<img src=x onerror=alert(1)> \\\"q\\\" \\\\ &"));
    CHECK(Post("stations-save", "Untested\thttp://other/\n").status == 409);

    // What is not a station is refused, and nothing changes
    const std::vector<RadioStation> saved = Radio_Stations();
    for (const std::string& list :
         {std::string("no tab\n"), std::string("No end\thttp://one/"), std::string("\thttp://one/\n"),
          std::string("x\tjavascript:alert(1)\n"), std::string("x\thttp://one/\ty\n"), std::string("x\thttp://one/\r\n"),
          std::string("a\x01\thttp://one/\n"), std::string("\xC0\xAF\thttp://one/\n"),
          std::string(65, 'x') + "\thttp://one/\n", "x\thttp://" + std::string(506, 'a') + "\n"}) {
        reply = Post("stations-save", list);
        CHECK(reply.status == 400);
    }
    CHECK(Has(Post("stations-save", "a\thttp://one/\nb\tftp://x\n"), "Station 2: "));
    std::string many;
    for (size_t i = 0; i <= MOST_RADIO_STATIONS; i++) {
        many += "x\thttp://one/\n";
    }
    CHECK(Post("stations-save", many).status == 400);
    CHECK(Radio_Stations() == saved);

    // The longest list that there can be is accepted, although it is longer than other requests may be
    std::string longest;
    for (size_t i = 0; i < MOST_RADIO_STATIONS; i++) {
        const std::string url = "http://" + std::string(LONGEST_STATION_URL - 7, 'a');
        longest += std::string(LONGEST_STATION_NAME, 'n') + "\t" + url + "\n";
    }
    CHECK(longest.size() > 4096);
    CHECK(Post("station-test", "http://" + std::string(LONGEST_STATION_URL - 7, 'a') + "\n").status == 200);
    Post("station-tested", "3\n");
    Post("station-tested", "3\n");
    CHECK(Post("stations-save", longest).status == 200);
    CHECK(Radio_Stations().size() == MOST_RADIO_STATIONS);
    CHECK(Post("stations-save", "").status == 200);  // All removed
    CHECK(Radio_Stations().empty());
}

// ---- Turning uploads on and off ----

static bool Wait_For(const std::function<bool()>& done, int milliseconds_at_most = 5000) {
    for (int i = 0; i < milliseconds_at_most / 5; i++) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return done();
}

static EventInbox s_inbox("test", {EVENT_UPLOAD});

static std::vector<UploadStatus> Events() {
    std::vector<UploadStatus> all;
    Event event;
    while (s_inbox.Receive(&event, 0)) {
        all.push_back(event.upload);
    }
    return all;
}

static void Turns_on_and_off() {
    Fresh();
    Add_File("/.mika/upload/00000001.PRT", "half");
    CHECK(Upload_Start());
    CHECK(Temporaries().empty());
    CHECK(Upload_Info().status.state == UPLOAD_OFF && Upload_Info().pin.empty());
    std::this_thread::sleep_for(50ms);
    CHECK(!s_serving && s_starts == 0);  // Off until turned on

    Events();
    Add_File("/.mika/upload/00000002.PRT", "half");  // A card that was put in later
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_ON; }));
    const UploadInfo first = Upload_Info();
    CHECK(s_serving && first.address == "http://192.168.1.20" && first.file.empty());
    CHECK(first.pin.size() == 6 && first.pin.find_first_not_of("0123456789") == std::string::npos);
    CHECK(Temporaries().empty());
    const std::vector<UploadStatus> events = Events();
    CHECK(events.size() == 2 && events[0].state == UPLOAD_STARTING && events[1].state == UPLOAD_ON);
    CHECK(Post("list", "/\n", first.pin.c_str()).status == 200);
    Upload_TurnOn();  // Already on, so the same PIN
    std::this_thread::sleep_for(50ms);
    CHECK(Upload_Info().pin == first.pin && s_starts == 1);

    s_address_mutex.lock();
    s_address.clear();  // Wi-Fi was lost
    s_address_mutex.unlock();
    Event wifi = {EVENT_WIFI, {}};
    Events_Publish(wifi);
    CHECK(Wait_For([] { return Upload_Info().address.empty(); }));
    s_address_mutex.lock();
    s_address = "http://10.0.0.5";
    s_address_mutex.unlock();
    CHECK(Wait_For([] { return Upload_Info().address == "http://10.0.0.5"; }));  // Also without an event

    Upload_TurnOff();
    CHECK(Upload_Info().status.state == UPLOAD_OFF && Upload_Info().pin.empty() && Upload_Info().address.empty());
    CHECK(Wait_For([] { return !s_serving; }));
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_ON; }));
    CHECK(Upload_Info().pin != first.pin && s_starts == 2);
    CHECK(Post("list", "/\n", first.pin.c_str()).status == 401);

    // Off and on again before the task saw it: still a new PIN
    const std::string second = Upload_Info().pin;
    Upload_TurnOff();
    Upload_TurnOn();
    CHECK(Wait_For([] { return s_starts == 3 && Upload_Info().status.state == UPLOAD_ON; }));
    CHECK(Upload_Info().pin != second);
    for (int i = 0; i < 30; i++) {
        Upload_TurnOn();
        std::this_thread::sleep_for(std::chrono::microseconds(i * 7 % 300));
        Upload_TurnOff();
    }
    CHECK(Wait_For([] { return !s_serving && Upload_Info().status.state == UPLOAD_OFF; }));

    s_server_works = false;
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_SERVER_FAILED; }));
    CHECK(!s_serving && Upload_Info().pin.empty());
    s_server_works = true;
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_ON; }));
}

static void Tells_progress_and_the_library() {
    Usual_Card();
    Upload_TurnOff();
    CHECK(Wait_For([] { return !s_serving; }));
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_ON; }));
    const std::string pin = Upload_Info().pin;
    std::this_thread::sleep_for(1100ms);
    CHECK(Upload_IdleSeconds() >= 1);
    CHECK(Post("list", "/\n", "no").status == 401);
    CHECK(Upload_IdleSeconds() >= 1);  // A wrong PIN is not activity
    CHECK(Post("list", "/\n", pin.c_str()).status == 200);
    CHECK(Upload_IdleSeconds() == 0);

    s_rescans = 0;
    Events();
    // Looks at the service while the file arrives
    struct Watched : Wire {
        bool looked = false;
        int Read(uint8_t* buffer, size_t length) override {
            if (at > data.size() / 2 && !looked) {
                looked = true;
                CHECK(s_awake_time == UPLOAD_IDLE_SECONDS);  // Or the screensaver could appear while the file arrives
                const UploadInfo info = Upload_Info();
                CHECK(info.status.receiving && info.file == "one.mp3" && Upload_IdleSeconds() == 0);
                CHECK(info.status.received > 0 && info.status.received < info.status.size);
            }
            return Wire::Read(buffer, length);
        }
    } wire;
    wire.data = File("/Jazz", "one.mp3", Sample("cbr.mp3")).data;
    s_awake_time = 0;
    CHECK(Send("upload", wire, pin.c_str()).status == 200 && wire.looked);
    Wire two = File("/Jazz", "two.mp3", Sample("cbr.mp3"));
    CHECK(Send("upload", two, pin.c_str()).status == 200);
    const UploadStatus status = Upload_Info().status;
    CHECK(!status.receiving && status.files == 2 && status.received == status.size);
    CHECK(Upload_Info().file.empty());
    const std::vector<UploadStatus> events = Events();
    CHECK(!events.empty() && events.back().files == 2 && !events.back().receiving);
    CHECK(events.size() < 10);  // Not one for every piece
    std::this_thread::sleep_for(500ms);
    CHECK(s_rescans == 0);  // Waits for more
    CHECK(Wait_For([] { return s_rescans == 1; }));
    std::this_thread::sleep_for(1000ms);
    CHECK(s_rescans == 1);

    // Turning off does not lose a change
    CHECK(Post("delete", "/Jazz/two.mp3\n", pin.c_str()).status == 200);
    Upload_TurnOff();
    CHECK(Wait_For([] { return s_rescans == 2; }, 1500));
}

static void Turn_On() {
    Upload_TurnOff();
    CHECK(Wait_For([] { return !s_serving; }));
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_ON; }));
}

static void Hotspot_Is(bool on) {
    Event wifi = {EVENT_WIFI, {}};
    wifi.wifi.hotspot = on;
    Events_Publish(wifi);
}

static void The_hotspot_ends_with_uploads() {
    Usual_Card();
    Turn_On();
    CHECK(Wait_For([] { return !Hotspot().empty(); }));
    const std::string first = Hotspot();
    CHECK(!Upload_Info().hotspot && Upload_Info().password.empty());  // It is offered, and not needed yet
    Hotspot_Is(true);
    CHECK(Wait_For([] { return Upload_Info().hotspot; }));
    UploadInfo info = Upload_Info();
    CHECK(info.address == "http://192.168.4.1" && info.network + " " + info.password == first);
    CHECK(info.password.size() == 9);
    // The screen's QR code puts them in without a backslash
    CHECK(first.find_first_of("\\;,:\"") == std::string::npos);
    Hotspot_Is(false);  // The user joined a network after all
    CHECK(Wait_For([] { return !Upload_Info().hotspot; }));
    CHECK(Upload_Info().address == "http://10.0.0.5" && Upload_Info().password.empty());
    Hotspot_Is(true);

    Upload_TurnOff();
    info = Upload_Info();
    CHECK(!info.hotspot && info.network.empty() && info.password.empty());
    CHECK(Wait_For([] { return Hotspot().empty(); }));
    Hotspot_Is(false);

    // Another password each time, and none is left behind however fast somebody is
    Turn_On();
    CHECK(Wait_For([&] { return !Hotspot().empty() && Hotspot() != first; }));
    for (int i = 0; i < 100; i++) {
        Upload_TurnOff();
        std::this_thread::sleep_for(std::chrono::microseconds(i * 13 % 700));
        Upload_TurnOn();
        std::this_thread::sleep_for(std::chrono::microseconds(i * 7 % 700));
    }
    Upload_TurnOff();
    std::this_thread::sleep_for(300ms);
    CHECK(!s_serving && Hotspot().empty());

    // Nothing to reach, so no hotspot
    s_server_works = false;
    const int offers = s_offers;
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_SERVER_FAILED; }));
    std::this_thread::sleep_for(100ms);
    CHECK(s_offers == offers && Hotspot().empty() && s_awake_time == 0);
    s_server_works = true;
}

static void Turns_off_after_a_while_without_use() {
    Usual_Card();
    s_awake_time = 0;
    Turn_On();
    const std::string pin = Upload_Info().pin;
    CHECK(s_awake_time == UPLOAD_IDLE_SECONDS);  // Somebody is reading the address and PIN
    std::this_thread::sleep_for(3s);
    CHECK(Post("list", "/\n", pin.c_str()).status == 200);
    std::this_thread::sleep_for(3s);
    CHECK(Post("list", "/\n", "no").status == 401);  // A wrong PIN is not use
    CHECK(Upload_Info().status.state == UPLOAD_ON && !Hotspot().empty());

    // Not while a file arrives, however slowly
    struct Slow : Wire {
        bool waited = false;
        int Read(uint8_t* buffer, size_t length) override {
            if (at > data.size() / 2 && !waited) {
                waited = true;
                std::this_thread::sleep_for(6s);
                CHECK(Upload_Info().status.state == UPLOAD_ON);
            }
            return Wire::Read(buffer, length);
        }
    } wire;
    wire.data = File("/Jazz", "slow.mp3", Sample("cbr.mp3")).data;
    CHECK(Send("upload", wire, pin.c_str()).status == 200 && wire.waited);
    std::this_thread::sleep_for(4s);
    CHECK(Upload_Info().status.state == UPLOAD_ON);
    Events();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_OFF; }));
    CHECK(Wait_For([] { return !s_serving && Hotspot().empty(); }));
    CHECK(s_awake_time == 0);
    const std::vector<UploadStatus> events = Events();
    CHECK(events.size() == 1 && events[0].state == UPLOAD_OFF);  // So the screen closes
}

// Last, because it is for good
static void A_shutdown_ends_an_upload_and_keeps_none_of_it() {
    Usual_Card();
    Upload_TurnOff();
    CHECK(Wait_For([] { return !s_serving; }));
    Upload_TurnOn();
    CHECK(Wait_For([] { return Upload_Info().status.state == UPLOAD_ON; }));
    const std::string pin = Upload_Info().pin;
    CHECK(!Upload_HasLeftCard());

    // An upload that goes on until the server stops, and then takes a while to notice it
    struct Endless : Wire {
        std::atomic<bool> noticed = false;
        std::atomic<bool> may_end = false;
        int Read(uint8_t* buffer, size_t length) override {
            if (at < data.size() / 2) {
                return Wire::Read(buffer, std::min(length, data.size() / 2 - at));
            }
            while (!s_stopping) {
                std::this_thread::sleep_for(1ms);
            }
            noticed = true;
            while (!may_end) {
                std::this_thread::sleep_for(1ms);
            }
            return -1;
        }
    } wire;
    const std::map<std::string, Node> before = Music();
    wire.data = File("/Jazz", "half.mp3", Sample("cbr.mp3")).data;
    s_request_running = true;
    std::thread request([&] {
        CHECK(Send("upload", wire, pin.c_str()).status != 200);
        s_request_running = false;
    });
    CHECK(Wait_For([] { return Upload_Info().status.receiving; }));
    s_rescans = 0;
    Upload_LeaveCard();
    CHECK(Wait_For([&] { return wire.noticed.load(); }));
    CHECK(!Upload_HasLeftCard());  // The part file is still open
    wire.may_end = true;
    CHECK(Wait_For([] { return Upload_HasLeftCard(); }));
    CHECK(!s_serving && !s_request_running && Hotspot().empty());
    request.join();
    CHECK(Temporaries().empty() && Music() == before);

    Upload_TurnOn();
    std::this_thread::sleep_for(2500ms);  // Longer than it waits before it tells the library
    CHECK(!s_serving && Upload_Info().status.state == UPLOAD_OFF && Upload_HasLeftCard());
    CHECK(s_rescans == 0);
}

int main(int argc, char**) {
    g_started = true;  // See refusing_mutex.h
    if (argc > 1) {  // A shutdown at the start of the device, before the upload service
        Upload_LeaveCard();
        CHECK(Upload_HasLeftCard());
        Upload_TurnOn();
        CHECK(Upload_Info().status.state == UPLOAD_OFF && Upload_HasLeftCard() && s_starts == 0);
        printf("%d failures\n", s_failures.load());
        return s_failures == 0 ? 0 : 1;
    }
    s_temporary = fs::temp_directory_path() /
                  ("mika_upload_tests_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(s_temporary);

    const std::pair<const char*, void (*)()> tests[] = {
        {"Adds_music_and_covers", Adds_music_and_covers},
        {"Files_of_any_size_arrive_whole", Files_of_any_size_arrive_whole},
        {"Nothing_reaches_outside_the_music", Nothing_reaches_outside_the_music},
        {"Only_music_and_covers_are_touched", Only_music_and_covers_are_touched},
        {"Never_writes_over_anything", Never_writes_over_anything},
        {"Makes_renames_and_deletes", Makes_renames_and_deletes},
        {"Deleting_a_folder_keeps_what_is_not_music", Deleting_a_folder_keeps_what_is_not_music},
        {"Lists_only_the_music_area", Lists_only_the_music_area},
        {"An_upload_that_fails_leaves_nothing", An_upload_that_fails_leaves_nothing},
        {"Clean_up_deletes_only_what_was_still_arriving", Clean_up_deletes_only_what_was_still_arriving},
        {"Clean_up_finishes_a_move_that_was_cut_off", Clean_up_finishes_a_move_that_was_cut_off},
        {"A_slow_request_is_given_up", A_slow_request_is_given_up},
        {"Says_why_a_file_is_refused", Says_why_a_file_is_refused},
        {"Refused_files_are_read_to_the_end", Refused_files_are_read_to_the_end},
        {"Survives_requests_that_make_no_sense", Survives_requests_that_make_no_sense},
        {"Needs_the_pin", Needs_the_pin},
        {"Manages_radio_stations", Manages_radio_stations},
        {"Keeps_the_calendar_link_secret", Keeps_the_calendar_link_secret},
        {"Turns_on_and_off", Turns_on_and_off},  // Before the next one, which needs the service started
        {"Tells_progress_and_the_library", Tells_progress_and_the_library},
        {"The_hotspot_ends_with_uploads", The_hotspot_ends_with_uploads},
        {"Turns_off_after_a_while_without_use", Turns_off_after_a_while_without_use},
        {"A_shutdown_ends_an_upload_and_keeps_none_of_it", A_shutdown_ends_an_upload_and_keeps_none_of_it},
    };
    for (const auto& [name, test] : tests) {
        const int before = s_failures;
        test();
        printf("%s %s\n", s_failures == before ? "ok    " : "FAILED", name);
        fflush(stdout);
    }

    Upload_TurnOff();
    Wait_For([] { return !s_serving; });
    CHECK(s_unheld == 0);  // Every user of the card holds it while something is open
    fs::remove_all(s_temporary);
    printf("%d failures\n", s_failures.load());
    fflush(stdout);
    _Exit(s_failures == 0 ? 0 : 1);  // The service's task waits for events, and would use what exit() destroys
}
