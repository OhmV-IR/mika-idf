// Tests for album covers: the picture decoders, reading pictures from music files, and the cover service. See
// CMakeLists.txt for how to run them. The card is a list of paths, each with a file on the PC behind it, and the files
// come from cover_samples/, which make_samples.py there made, and from library_samples/.
#include "CardUse.h"
#include "CoverService.h"
#include "Events.h"
#include "LibraryFiles.h"
#include "LibraryService.h"
#include "PictureDecoder.h"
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
#include <string>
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
static std::atomic<size_t> s_internal_peak = 0;

void* operator new(size_t size) {
    char* memory = static_cast<char*>(std::malloc(size + PSRAM_HEADER));
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    *reinterpret_cast<size_t*>(memory) = size;
    s_internal_bytes += size;
    s_internal_peak = std::max(s_internal_peak.load(), s_internal_bytes.load());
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
};

static const fs::path SAMPLES = COVER_SAMPLES;
static const fs::path SONGS = LIBRARY_SAMPLES;

static fs::path s_temporary;
static std::map<std::string, Node> s_card;
static std::vector<std::string> s_opened;  // Files that were opened for reading
static int s_written_by_covers = 0;
static bool s_covers_working = false;
static int s_files = 0;

static std::string Parent(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == 0 ? "/" : path.substr(0, slash);
}

static void Add_Folder(const std::string& path) {
    if (path == "/") {
        return;
    }
    Add_Folder(Parent(path));
    s_card[path].folder = true;
}

static void Put_File(const std::string& path, const fs::path& file, bool hidden = false) {
    Add_Folder(Parent(path));
    s_card[path] = {false, hidden, file};
}

// A picture from cover_samples/
static void Put(const std::string& path, const char* sample, bool hidden = false) {
    Put_File(path, SAMPLES / sample, hidden);
}

// A song from library_samples/, without a picture
static void Put_Song(const std::string& path, const char* sample = "cbr.mp3") {
    Put_File(path, SONGS / sample);
}

static std::string Contents(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static std::string Sample(const char* name) {
    return Contents(SAMPLES / name);
}

static void Put_Bytes(const std::string& path, const std::string& contents) {
    const fs::path file = s_temporary / ("file" + std::to_string(s_files++));
    std::ofstream(file, std::ios::binary).write(contents.data(), static_cast<std::streamsize>(contents.size()));
    Put_File(path, file);
}

static std::function<void()> s_on_open;

bool LibraryFiles_CardThere() {
    return true;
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
    for (const auto& [path, node] : s_card) {
        if (Parent(path) == folder) {
            const uint32_t size = node.folder ? 0 : static_cast<uint32_t>(fs::file_size(node.file));
            entries->push_back({PsramString(path.substr(path.rfind('/') + 1).c_str()), node.folder, node.hidden, size, 1});
        }
    }
    return true;
}

FILE* LibraryFiles_Open(const char* path, const char* mode) {
    Check_Held();
    if (s_covers_working && strcmp(mode, "rb") != 0) {
        s_written_by_covers++;
    }
    if (mode[0] == 'w') {  // Only the library's index, which goes nowhere
        return fopen((s_temporary / "index").string().c_str(), mode);
    }
    const auto found = s_card.find(path);
    if (found == s_card.end() || found->second.folder) {
        return nullptr;
    }
    s_opened.push_back(path);
    if (s_on_open) {
        s_on_open();
    }
    return fopen(found->second.file.string().c_str(), mode);
}

bool LibraryFiles_MakeFolder(const char*) {
    s_written_by_covers += s_covers_working ? 1 : 0;
    return true;
}
bool LibraryFiles_Remove(const char*) {
    s_written_by_covers += s_covers_working ? 1 : 0;
    return true;
}
bool LibraryFiles_Rename(const char*, const char*) {
    s_written_by_covers += s_covers_working ? 1 : 0;
    return true;
}

// The library scans at once, on the calling thread. The tests do the work of the cover task themselves
bool Service_StartTask(const char* name, void (*run)(), uint32_t, unsigned) {
    if (strcmp(name, "Library") == 0) {
        run();
    }
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ---- Helpers ----

static EventInbox s_inbox("test", {EVENT_COVER});

static int Cover_Events() {
    int count = 0;
    Event event;
    while (s_inbox.Receive(&event, 0)) {
        count++;
    }
    return count;
}

static void Work() {
    s_covers_working = true;
    Cover_Work(0);
    s_covers_working = false;
}

// As after a restart of the device
static void Start() {
    CHECK(Library_Start());
    CHECK(Cover_Start());
    Work();  // Takes what the library said
    Cover_Events();
    s_opened.clear();
}

static uint32_t Song_Number(const std::string& path) {
    const uint32_t number = Library_Find(path);
    CHECK(number != LIBRARY_NO_SONG);
    return number;
}

static uint32_t Playlist_Number(const std::string& path) {
    for (const Playlist& playlist : Library_Playlists()) {
        if (playlist.id != LIBRARY_ALL_SONGS && playlist.path == path) {
            return playlist.id;
        }
    }
    printf("  no playlist %s\n", path.c_str());
    s_failures++;
    return LIBRARY_ALL_SONGS;
}

// Asks, lets the task work if need be, and asks again
static CoverPtr Song_Cover(const std::string& path, int size = COVER_SMALL) {
    const uint32_t number = Song_Number(path);
    CoverPtr cover;
    CoverState state = Cover_OfSong(number, size, &cover);
    if (state == COVER_LOADING) {
        Work();
        state = Cover_OfSong(number, size, &cover);
    }
    CHECK(state == (cover ? COVER_READY : COVER_NONE));
    return cover;
}

static CoverPtr Playlist_Cover(const std::string& path, int size = COVER_SMALL) {
    const uint32_t number = Playlist_Number(path);
    CoverPtr cover;
    CoverState state = Cover_OfPlaylist(number, size, &cover);
    if (state == COVER_LOADING) {
        Work();
        state = Cover_OfPlaylist(number, size, &cover);
    }
    CHECK(state == (cover ? COVER_READY : COVER_NONE));
    return cover;
}

struct Colour {
    int red, green, blue;
};

constexpr Colour RED = {220, 30, 30}, GREEN = {30, 200, 30}, BLUE = {30, 30, 220}, YELLOW = {230, 220, 30};
constexpr Colour CYAN = {30, 200, 210}, MAGENTA = {210, 30, 200}, WHITE = {255, 255, 255};

static Colour Pixel(const uint16_t* pixels, int size, int x, int y) {
    const uint16_t pixel = pixels[y * size + x];
    return {(pixel >> 11) * 255 / 31, (pixel >> 5 & 63) * 255 / 63, (pixel & 31) * 255 / 31};
}

static bool Near(Colour a, Colour b, int tolerance = 24) {
    return std::abs(a.red - b.red) <= tolerance && std::abs(a.green - b.green) <= tolerance &&
           std::abs(a.blue - b.blue) <= tolerance;
}

static bool All_Of(const CoverPtr& cover, Colour colour) {
    if (!cover) {
        return false;
    }
    for (int y = 0; y < cover->size; y++) {
        for (int x = 0; x < cover->size; x++) {
            if (!Near(Pixel(cover->pixels.data(), cover->size, x, y), colour)) {
                return false;
            }
        }
    }
    return true;
}

// The middle of each quarter
static bool In_Quarters(const uint16_t* pixels, int size, Colour top_left, Colour top_right, Colour bottom_left,
                        Colour bottom_right) {
    const int low = size / 4;
    const int high = size - 1 - size / 4;
    return Near(Pixel(pixels, size, low, low), top_left) && Near(Pixel(pixels, size, high, low), top_right) &&
           Near(Pixel(pixels, size, low, high), bottom_left) && Near(Pixel(pixels, size, high, high), bottom_right);
}

class Memory final : public PictureStream {
    public:
        explicit Memory(const std::string& data, size_t at_most = SIZE_MAX) : data(data), at_most(at_most) {}

        size_t Read(uint8_t* buffer, size_t length) override {
            const size_t count = std::min({length, at_most, data.size() - at});
            memcpy(buffer, data.data() + at, count);
            at += count;
            return count;
        }

    private:
        const std::string& data;
        const size_t at_most;  // At each read
        size_t at = 0;
};

static std::vector<uint16_t> s_pixels;

static bool Decode(const std::string& data, int size = COVER_LARGE, size_t at_most = SIZE_MAX) {
    s_pixels.assign(static_cast<size_t>(size) * size, 0x1234);
    Memory stream(data, at_most);
    return Picture_Decode(stream, size, s_pixels.data(), [] {});
}

// ---- Building files ----

static std::string Be32(uint32_t value) {
    return {static_cast<char>(value >> 24), static_cast<char>(value >> 16), static_cast<char>(value >> 8),
            static_cast<char>(value)};
}

static std::string Le32(uint32_t value) {
    const std::string big = Be32(value);
    return {big.rbegin(), big.rend()};
}

static uint32_t Crc(const std::string& data) {
    uint32_t crc = 0xFFFFFFFF;
    for (const char c : data) {
        crc ^= static_cast<uint8_t>(c);
        for (int bit = 0; bit < 8; bit++) {
            crc = crc >> 1 ^ ((crc & 1) != 0 ? 0xEDB88320u : 0);
        }
    }
    return ~crc;
}

static std::string Chunk(const std::string& name, const std::string& data) {
    return Be32(static_cast<uint32_t>(data.size())) + name + data + Be32(Crc(name + data));
}

static std::string Png_Of(int width, int height, const std::string& compressed) {
    const std::string header = Be32(width) + Be32(height) + std::string("\x08\x02\x00\x00\x00", 5);
    return "\x89PNG\r\n\x1a\n" + Chunk("IHDR", header) + Chunk("IDAT", compressed) + Chunk("IEND", "");
}

// The bits of deflate, which fill each byte from its low end
struct Deflate {
    std::string data = "\x78\x01";  // What zlib puts before them
    int used = 8;                   // Bits of the last byte

    void Bit(uint32_t bit) {
        if (used == 8) {
            data += '\0';
            used = 0;
        }
        data.back() = static_cast<char>(data.back() | (bit & 1) << used++);
    }
    void Number(uint32_t value, int bits) {  // Its low bit first
        for (int i = 0; i < bits; i++) {
            Bit(value >> i);
        }
    }
    void Code(uint32_t code, int bits) {  // A Huffman code goes the other way round
        for (int i = bits - 1; i >= 0; i--) {
            Bit(code >> i);
        }
    }
    void Stored(const std::string& bytes, bool last) {
        Number(last ? 1 : 0, 1);
        Number(0, 2);
        const uint32_t length = static_cast<uint32_t>(bytes.size());
        used = 8;
        data += static_cast<char>(length);
        data += static_cast<char>(length >> 8);
        data += static_cast<char>(~length);
        data += static_cast<char>(~length >> 8);
        data += bytes;
    }
    // A block with the fixed codes, of no byte or one byte of 0
    void Fixed(bool zero, bool last) {
        Number(last ? 1 : 0, 1);
        Number(1, 2);
        if (zero) {
            Code(0x30, 8);
        }
        Code(0, 7);  // The end of the block
    }
    // A block with codes of its own, of no byte or one byte of 0. The codes that are described with a code of their
    // own: 1 bit for the byte 0 if it is there, and 1 bit for the end of the block
    void Own(bool zero, bool last) {
        Number(last ? 1 : 0, 1);
        Number(2, 2);
        Number(0, 5);   // 257 literals
        Number(0, 5);   // 1 distance
        Number(14, 4);  // 18 lengths of the code that describes them
        static const int ORDER[18] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1};
        for (const int symbol : ORDER) {
            Number(symbol == 18 ? 1 : symbol == 0 || symbol == 1 ? 2 : 0, 3);
        }
        const auto zeros = [this](int count) {  // 11 to 138
            Code(0, 1);
            Number(count - 11, 7);
        };
        if (zero) {
            Code(3, 2);  // A length of 1
            zeros(138);
            zeros(117);
        } else {
            zeros(138);
            zeros(118);
        }
        Code(3, 2);  // The end of the block has a length of 1
        Code(2, 2);  // And there is no distance
        if (zero) {
            Code(0, 1);
            Code(1, 1);
        } else {
            Code(0, 1);
        }
    }
};

// A PNG of one colour that is not compressed, so that it is as big as wanted
static std::string Big_Png(int side, Colour colour) {
    std::string lines;
    for (int y = 0; y < side; y++) {
        lines += '\0';
        for (int x = 0; x < side; x++) {
            lines += static_cast<char>(colour.red);
            lines += static_cast<char>(colour.green);
            lines += static_cast<char>(colour.blue);
        }
    }
    std::string data = "\x78\x01";
    for (size_t at = 0; at < lines.size(); at += 0xFFFF) {
        const size_t length = std::min<size_t>(0xFFFF, lines.size() - at);
        data += static_cast<char>(at + length == lines.size() ? 1 : 0);
        data += static_cast<char>(length);
        data += static_cast<char>(length >> 8);
        data += static_cast<char>(~length);
        data += static_cast<char>(~length >> 8);
        data += lines.substr(at, length);
    }
    uint32_t low = 1, high = 0;
    for (const char c : lines) {
        low = (low + static_cast<uint8_t>(c)) % 65521;
        high = (high + low) % 65521;
    }
    data += Be32(high << 16 | low);
    const std::string header = Be32(side) + Be32(side) + std::string("\x08\x02\x00\x00\x00", 5);
    return "\x89PNG\r\n\x1a\n" + Chunk("IHDR", header) + Chunk("IDAT", data) + Chunk("IEND", "");
}

static std::string Without_Id3(const std::string& data) {
    if (data.compare(0, 3, "ID3") != 0) {
        return data;
    }
    const auto byte = [&](int i) { return static_cast<uint32_t>(static_cast<uint8_t>(data[i])); };
    return data.substr(10 + (byte(6) << 21 | byte(7) << 14 | byte(8) << 7 | byte(9)));
}

static std::string Syncsafe(uint32_t value) {
    return {static_cast<char>(value >> 21 & 127), static_cast<char>(value >> 14 & 127),
            static_cast<char>(value >> 7 & 127), static_cast<char>(value & 127)};
}

static std::string Id3(int version, int flags, const std::string& frames) {
    const char header[] = {'I', 'D', '3', static_cast<char>(version), 0, static_cast<char>(flags)};
    return std::string(header, 6) + Syncsafe(static_cast<uint32_t>(frames.size())) + frames +
           Without_Id3(Contents(SONGS / "cbr.mp3"));
}

static std::string Unsynchronised(const std::string& data) {
    std::string changed;
    for (const char c : data) {
        changed += c;
        if (static_cast<uint8_t>(c) == 0xFF) {
            changed += '\0';
        }
    }
    return changed;
}

static std::string Base64(const std::string& data) {
    static const char* const LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    for (size_t at = 0; at < data.size(); at += 3) {
        uint32_t three = 0;
        for (int i = 0; i < 3; i++) {
            three = three << 8 | (at + i < data.size() ? static_cast<uint8_t>(data[at + i]) : 0);
        }
        const size_t left = data.size() - at;
        for (int i = 0; i < 4; i++) {
            text += i == 3 && left < 3 ? '=' : i == 2 && left < 2 ? '=' : LETTERS[three >> (18 - 6 * i) & 63];
        }
    }
    return text;
}

static std::string Flac_Picture(const std::string& data) {
    return Be32(3) + Be32(9) + "image/png" + Be32(0) + Be32(0) + Be32(0) + Be32(24) + Be32(0) +
           Be32(static_cast<uint32_t>(data.size())) + data;
}

// Pages of one stream. `segments` of at most 255 bytes go on each, so that a packet can cross many
static std::string Ogg(const std::vector<std::string>& packets, size_t segments) {
    std::string file;
    std::string table;
    std::string data;
    int pages = 0;
    const auto page = [&] {
        file += std::string("OggS\0", 5) + static_cast<char>(pages == 0 ? 2 : 0) + std::string(8, '\0') + Le32(7) +
                Le32(pages) + Le32(0) + static_cast<char>(table.size()) + table + data;
        pages++;
        table.clear();
        data.clear();
    };
    for (const std::string& packet : packets) {
        for (size_t at = 0;; at += 255) {
            const size_t length = std::min<size_t>(255, packet.size() - at);
            table += static_cast<char>(length);
            data += packet.substr(at, length);
            if (table.size() == segments) {
                page();
            }
            if (length < 255) {
                break;
            }
        }
        if (pages == 0) {
            page();  // The first packet has a page of its own
        }
    }
    if (!table.empty()) {
        page();
    }
    return file;
}

// ---- Tests of the decoders ----

static void Decodes_each_kind_of_picture() {
    for (const char* name : {"quarters.jpg", "progressive.jpg", "restarts.jpg", "cmyk.jpg", "quarters.png",
                             "palette.png", "interlaced.png", "big.jpg", "big-progressive.jpg"}) {
        const std::string data = Sample(name);
        for (const int size : {7, COVER_SMALL, COVER_MEDIUM, COVER_LARGE, 240, COVER_MAX}) {
            if (!Decode(data, size) || !In_Quarters(s_pixels.data(), size, RED, GREEN, BLUE, YELLOW)) {
                printf("  %s at %d\n", name, size);
                s_failures++;
            }
        }
    }
    // The same however the bytes arrive
    CHECK(Decode(Sample("progressive.jpg"), COVER_SMALL, 1));
    CHECK(In_Quarters(s_pixels.data(), COVER_SMALL, RED, GREEN, BLUE, YELLOW));
    CHECK(Decode(Sample("interlaced.png"), COVER_SMALL, 7));
    CHECK(In_Quarters(s_pixels.data(), COVER_SMALL, RED, GREEN, BLUE, YELLOW));
}

static void Decodes_grey_and_see_through_pictures() {
    // How light red, green, blue and yellow are
    const Colour red = {87, 87, 87}, green = {130, 130, 130}, blue = {52, 52, 52}, yellow = {201, 201, 201};
    for (const char* name : {"grey.jpg", "grey16.png"}) {
        CHECK(Decode(Sample(name)));
        CHECK(In_Quarters(s_pixels.data(), COVER_LARGE, red, green, blue, yellow));
    }
    CHECK(Decode(Sample("clear.png")));
    CHECK(In_Quarters(s_pixels.data(), COVER_LARGE, WHITE, GREEN, BLUE, YELLOW));
}

static void Cuts_off_the_longer_sides() {
    CHECK(Decode(Sample("wide.png")));
    CHECK(In_Quarters(s_pixels.data(), COVER_LARGE, RED, GREEN, BLUE, YELLOW));
    CHECK(Near(Pixel(s_pixels.data(), COVER_LARGE, 0, 0), RED));  // None of the black at the sides
    CHECK(Near(Pixel(s_pixels.data(), COVER_LARGE, COVER_LARGE - 1, 0), GREEN));
    CHECK(Decode(Sample("restarts.jpg"), COVER_LARGE));  // Higher than wide
    CHECK(Near(Pixel(s_pixels.data(), COVER_LARGE, 0, 0), RED));
    CHECK(Near(Pixel(s_pixels.data(), COVER_LARGE, COVER_LARGE - 1, COVER_LARGE - 1), YELLOW));
}

// Sets the width and height that a JPEG or PNG says it has
static std::string With_Size(std::string data, uint32_t width, uint32_t height) {
    if (data.compare(1, 3, "PNG") == 0) {
        const std::string header = "IHDR" + Be32(width) + Be32(height) + data.substr(24, 5);
        data.replace(12, header.size() + 4, header + Be32(Crc(header)));
    } else {
        const size_t frame = data.find("\xFF\xC0");
        const std::string size = Be32(height << 16 | width);
        data.replace(frame + 5, 4, size);
    }
    return data;
}

static void Refuses_pictures_that_are_too_big() {
    for (const char* name : {"quarters.jpg", "quarters.png"}) {
        const std::string data = Sample(name);
        CHECK(Decode(With_Size(data, 300, 300)));
        CHECK(!Decode(With_Size(data, 4097, 16)));
        CHECK(!Decode(With_Size(data, 16, 65535)));
        CHECK(!Decode(With_Size(data, 4000, 4000)));  // Each side is fine, but not so many pixels
        CHECK(!Decode(With_Size(data, 0, 300)));
    }
    // More bytes than any picture needs, here in application data before the picture
    std::string huge = Sample("quarters.jpg").substr(0, 2);
    const std::string segment = std::string("\xFF\xE1\xFF\xFF", 4) + std::string(0xFFFD, 'x');
    for (int i = 0; i < 100; i++) {
        huge += segment;
    }
    CHECK(Decode(huge + Sample("quarters.jpg").substr(2)));  // 6 MB
    for (int i = 0; i < 100; i++) {
        huge += segment;
    }
    CHECK(!Decode(huge + Sample("quarters.jpg").substr(2)));  // 13 MB
}

// A black PNG after `empty` blocks that add nothing, all of one kind: 0 stored, 1 fixed codes, 2 codes of their own
static std::string Png_After_Empty_Blocks(int empty, int kind) {
    Deflate deflate;
    for (int i = 0; i < empty; i++) {
        if (kind == 0) {
            deflate.Stored("", false);
        } else if (kind == 1) {
            deflate.Fixed(false, false);
        } else {
            deflate.Own(false, false);
        }
    }
    deflate.Stored(std::string(8 * (1 + 8 * 3), '\0'), true);  // Each line: its filter and 8 pixels
    return Png_Of(8, 8, deflate.data);
}

// A black PNG with a block for each byte
static std::string Png_Of_Tiny_Blocks(int side, bool own_codes) {
    const int bytes = side * (1 + side * 3);
    Deflate deflate;
    for (int i = 0; i < bytes; i++) {
        if (own_codes) {
            deflate.Own(true, i == bytes - 1);
        } else {
            deflate.Fixed(true, i == bytes - 1);
        }
    }
    return Png_Of(side, side, deflate.data);
}

static bool Black() {
    return std::all_of(s_pixels.begin(), s_pixels.end(), [](uint16_t pixel) { return pixel == 0; });
}

// Files that are made to take for ever
static void Refuses_pictures_of_very_many_blocks_or_tables() {
    for (const int kind : {0, 1, 2}) {
        // More than a PNG of 4096 lines that is flushed after each of them
        CHECK(Decode(Png_After_Empty_Blocks(16000, kind)) && Black());
        CHECK(!Decode(Png_After_Empty_Blocks(17000, kind)));
    }
    CHECK(Decode(Png_Of_Tiny_Blocks(100, true)) && Black());  // 30,100 blocks
    CHECK(!Decode(Png_Of_Tiny_Blocks(128, true)));            // 49,280
    CHECK(Decode(Png_Of_Tiny_Blocks(128, false)) && Black());  // With the fixed codes, which cost nothing to set up

    // Huffman tables without codes, 1,000 in each segment of a JPEG
    std::string segment = std::string("\xFF\xC4", 2) + static_cast<char>(17002 >> 8) + static_cast<char>(17002 & 255);
    for (int i = 0; i < 1000; i++) {
        segment += '\x03';  // A table that the picture does not use
        segment += std::string(16, '\0');
    }
    const std::string jpeg = Sample("quarters.jpg");
    CHECK(Decode(jpeg.substr(0, 2) + segment + jpeg.substr(2)));
    CHECK(!Decode(jpeg.substr(0, 2) + segment + segment + jpeg.substr(2)));
}

static void Refuses_damaged_and_other_pictures() {
    for (const char* name : {"quarters.jpg", "progressive.jpg", "cmyk.jpg", "restarts.jpg", "quarters.png",
                             "interlaced.png", "palette.png"}) {
        const std::string data = Sample(name);
        CHECK(Decode(data));
        for (const size_t length : {data.size() - 20, data.size() * 3 / 4, data.size() / 2, data.size() / 10,
                                    size_t{9}, size_t{2}, size_t{1}, size_t{0}}) {
            if (Decode(data.substr(0, length))) {
                printf("  %s cut off at %u was accepted\n", name, static_cast<unsigned>(length));
                s_failures++;
            }
        }
    }
    std::string changed = Sample("quarters.png");
    changed[changed.size() / 2] ^= 1;  // In the data, so that its checksum is wrong
    CHECK(!Decode(changed));
    std::string arithmetic = Sample("quarters.jpg");
    arithmetic[arithmetic.find("\xFF\xC0") + 1] = '\xC9';
    CHECK(!Decode(arithmetic));
    CHECK(!Decode("GIF89a and then some more bytes"));
    CHECK(!Decode("BM and then some more bytes"));
    CHECK(!Decode("not a picture"));
    CHECK(!Decode(Sample("quarters.jpg"), 0));
}

// Every sample, damaged in many ways, must end without a crash. Run with a memory checker to be sure
static void Survives_damage_anywhere() {
    std::mt19937 random(1220);
    int survived = 0;
    const size_t before = g_psram_bytes;
    for (const char* name : {"quarters.jpg", "progressive.jpg", "restarts.jpg", "cmyk.jpg", "grey.jpg",
                             "quarters.png", "palette.png", "interlaced.png", "clear.png", "grey16.png"}) {
        const std::string original = Sample(name);
        for (int round = 0; round < 300; round++) {
            std::string data = original;
            if (round % 3 == 0) {
                data.resize(random() % data.size());
            }
            // Often in the headers
            const size_t reach = round % 2 == 0 ? std::min<size_t>(data.size(), 700) : data.size();
            for (int i = 1 + random() % 4; i > 0 && reach > 0; i--) {
                data[random() % reach] = static_cast<char>(random());
            }
            Decode(data, 1 + random() % 100);
            survived++;
        }
    }
    CHECK(survived == 3000);
    CHECK(g_psram_bytes == before);  // Nothing is left behind
}

// ---- Tests of the service ----

static void Takes_the_picture_in_the_song_from_every_format() {
    s_card.clear();
    const std::pair<const char*, Colour> songs[] = {
        {"apic.mp3", RED},     {"apic.aac", GREEN},     {"apic.wav", RED},     {"covr.m4a", RED},
        {"picture.flac", GREEN}, {"picture.ogg", GREEN}, {"picture.opus", GREEN}, {"picture.oga", GREEN},
        {"front-last.mp3", RED},  // Not the back cover that comes before it
        {"back-only.mp3", CYAN},  // Better than none
    };
    for (const auto& [name, colour] : songs) {
        Put(std::string("/m/") + name, name);
    }
    Put_Bytes("/m/cover.png", Big_Png(32, BLUE));  // The song's own picture comes first
    Start();
    for (const auto& [name, colour] : songs) {
        if (!All_Of(Song_Cover(std::string("/m/") + name), colour)) {
            printf("  %s\n", name);
            s_failures++;
        }
    }
}

static void Reads_the_rarer_ways_of_storing_a_picture() {
    s_card.clear();
    const std::string png = Big_Png(40, MAGENTA);
    // ID3v2.2, with a description in UTF-16
    const std::string old = std::string("\x01PNG\x03", 5) + std::string("\xFF\xFE" "a\0\0\0", 6) + png;
    Put_Bytes("/v22.mp3", Id3(2, 0, std::string("PIC") + Be32(static_cast<uint32_t>(old.size())).substr(1) + old));
    // 2.3 with the whole tag unsynchronised, and a byte that names a group
    const std::string jpeg = Sample("quarters.jpg");
    const std::string apic = std::string("\0image/jpeg\0\x03\0", 14) + jpeg;
    const std::string frame = "APIC" + Be32(static_cast<uint32_t>(apic.size() + 1)) + std::string("\0\x20G", 3) + apic;
    // The size of a frame is that without the added zeros, and the size of the tag is that with them
    Put_Bytes("/v23.mp3", Id3(3, 0x80, Unsynchronised(frame)));
    // 2.4 with the frame unsynchronised, and its length before it
    const std::string content = Unsynchronised(std::string("\0image/jpeg\0\x03\0", 14) + jpeg);
    const std::string indicator = Syncsafe(static_cast<uint32_t>(14 + jpeg.size()));
    Put_Bytes("/v24.mp3", Id3(4, 0, "APIC" + Syncsafe(static_cast<uint32_t>(content.size() + 4)) +
                                        std::string("\0\x03", 2) + indicator + content));
    // FLAC that has the picture in its comments
    const std::string flac = Contents(SONGS / "lossless.flac");
    const std::string comment = "metadata_block_picture=" + Base64(Flac_Picture(png));
    const std::string comments = Le32(0) + Le32(1) + Le32(static_cast<uint32_t>(comment.size())) + comment;
    std::string with = flac.substr(0, 8 + 34);
    with[4] = 0;  // Not the last block any more
    with += static_cast<char>(0x84);
    with += Be32(static_cast<uint32_t>(comments.size())).substr(1) + comments;
    with += flac.substr(8 + 34);
    Put_Bytes("/comments.flac", with);
    // A picture that goes over many pages of Ogg
    const std::string big = "METADATA_BLOCK_PICTURE=" + Base64(Flac_Picture(Big_Png(200, MAGENTA)));
    const std::string head = std::string("\x01vorbis", 7) + Le32(0) + '\x01' + Le32(22050) + std::string(14, '\0');
    const std::string tags = std::string("\x03vorbis", 7) + Le32(0) + Le32(2) + Le32(8) + "TITLE=Ok" +
                             Le32(static_cast<uint32_t>(big.size())) + big;
    CHECK(tags.size() > 150000);
    Put_Bytes("/pages.ogg", Ogg({head, tags}, 16));
    Start();
    CHECK(All_Of(Song_Cover("/v22.mp3"), MAGENTA));
    CHECK(All_Of(Song_Cover("/comments.flac"), MAGENTA));
    CHECK(All_Of(Song_Cover("/pages.ogg"), MAGENTA));
    for (const char* path : {"/v23.mp3", "/v24.mp3"}) {
        const CoverPtr cover = Song_Cover(path);
        CHECK(cover && In_Quarters(cover->pixels.data(), cover->size, RED, GREEN, BLUE, YELLOW));
    }
}

static void Falls_back_to_the_folder_and_then_the_placeholder() {
    s_card.clear();
    Put_Song("/folder/song.mp3");
    Put("/folder/cover.png", "quarters.png");
    Put_Song("/none/song.mp3");
    Put("/none/photo.jpg", "quarters.jpg");  // Not named as a cover
    Put("/none/cover.txt", "quarters.jpg");
    Put("/none/covers/cover.jpg", "quarters.jpg");  // Of another folder
    Put("/broken/song.mp3", "broken-picture.mp3");
    Put("/broken/folder.jpg", "quarters.jpg");
    Put("/alone/song.mp3", "broken-picture.mp3");
    Put_Song("/bad/song.mp3");
    Put_Bytes("/bad/cover.jpg", Sample("quarters.jpg").substr(0, 500));
    Put_Bytes("/bad/folder.png", With_Size(Sample("quarters.png"), 4000, 4000));
    Put("/bad/front.jpg", "grey.jpg");
    Put_Song("/worse/song.mp3");
    Put_Bytes("/worse/cover.jpg", "not a picture");
    Start();
    for (const char* path : {"/folder/song.mp3", "/broken/song.mp3"}) {
        const CoverPtr cover = Song_Cover(path);
        CHECK(cover && In_Quarters(cover->pixels.data(), cover->size, RED, GREEN, BLUE, YELLOW));
    }
    CHECK(!Song_Cover("/none/song.mp3"));
    CHECK(!Song_Cover("/alone/song.mp3"));
    CHECK(Song_Cover("/bad/song.mp3") != nullptr);  // The next name
    CHECK(!Song_Cover("/worse/song.mp3"));
    CoverPtr cover;
    CHECK(Cover_OfSong(LIBRARY_NO_SONG, 64, &cover) == COVER_NONE);
    CHECK(Cover_OfSong(Song_Number("/none/song.mp3"), 0, &cover) == COVER_NONE);
    CHECK(Cover_OfSong(Song_Number("/none/song.mp3"), COVER_MAX + 1, &cover) == COVER_NONE);
    CHECK(Cover_OfSong(999999, 64, &cover) == COVER_LOADING);
    Work();
    CHECK(Cover_OfSong(999999, 64, &cover) == COVER_NONE && !cover);  // Not asked for again and again
}

static void Picks_the_folder_image_by_its_name() {
    s_card.clear();
    const std::pair<const char*, Colour> images[] = {
        {"COVER.PNG", RED}, {"Folder.jpeg", GREEN}, {"front.png", BLUE}, {"AlbumArt.PNG", CYAN}, {"album.png", MAGENTA}};
    const int count = static_cast<int>(std::size(images));
    for (int first = 0; first < count; first++) {  // Each folder has one name less than the one before
        const std::string folder = "/" + std::to_string(first);
        Put_Song(folder + "/song.mp3");
        for (int i = first; i < count; i++) {
            Put_Bytes(folder + "/" + images[i].first, Big_Png(16, images[i].second));
        }
    }
    Put_Song("/hidden/song.mp3");
    Put("/hidden/Folder.jpg", "quarters.jpg", true);  // Windows hides the ones that it makes
    Start();
    for (int first = 0; first < count; first++) {
        CHECK(All_Of(Song_Cover("/" + std::to_string(first) + "/song.mp3"), images[first].second));
    }
    CHECK(Song_Cover("/hidden/song.mp3") != nullptr);
}

static void Gives_playlists_their_covers() {
    s_card.clear();
    Put("/folder/a.mp3", "apic.mp3");
    Put_Bytes("/folder/cover.png", Big_Png(16, BLUE));
    Put("/song/b.mp3", "apic.mp3");  // Track 1, as all of these
    Put_Song("/song/c.mp3");
    Put_Song("/none/d.mp3");
    Put_Song("/root.mp3");
    Put("/cover.jpg", "quarters.jpg");
    Start();
    CHECK(All_Of(Playlist_Cover("/folder"), BLUE));  // The folder's own image comes first
    CHECK(All_Of(Playlist_Cover("/song"), RED));     // Else that of its first song
    CHECK(!Playlist_Cover("/none"));
    CHECK(Playlist_Cover("/") != nullptr);  // The card's root
    CoverPtr cover;
    CHECK(Cover_OfPlaylist(LIBRARY_ALL_SONGS, 64, &cover) == COVER_NONE && !cover);
    CHECK(Cover_OfPlaylist(999, 64, &cover) == COVER_LOADING);
    Work();
    CHECK(Cover_OfPlaylist(999, 64, &cover) == COVER_NONE);
}

static void Loads_in_the_task_and_says_when() {
    s_card.clear();
    Put("/a.mp3", "apic.mp3");
    Put("/b.mp3", "apic.mp3");
    Start();
    const uint32_t a = Song_Number("/a.mp3");
    const uint32_t b = Song_Number("/b.mp3");
    s_opened.clear();
    CoverPtr cover;
    CHECK(Cover_OfSong(a, 64, &cover) == COVER_LOADING);
    CHECK(Cover_OfSong(b, 64, &cover) == COVER_LOADING);
    CHECK(Cover_OfSong(a, 64, &cover) == COVER_LOADING);  // Asked for last, so it is wanted most
    CHECK(s_opened.empty() && !cover && Cover_Events() == 0);  // Asking does not touch the card
    Work();
    CHECK((s_opened == std::vector<std::string>{"/a.mp3", "/b.mp3"}));
    CHECK(Cover_Events() == 2);
    CHECK(Cover_OfSong(a, 64, &cover) == COVER_READY && cover->size == 64 && cover->pixels.size() == 64 * 64);
    s_opened.clear();
    CHECK(Cover_OfSong(b, 64, &cover) == COVER_READY);
    CHECK(s_opened.empty());
    CHECK(Cover_OfSong(b, 65, &cover) == COVER_LOADING);  // Another size is another picture
    Work();
}

static void Forgets_what_waited_longest() {
    s_card.clear();
    for (int i = 0; i < 40; i++) {
        Put_Song("/" + std::to_string(i) + ".mp3");
    }
    Start();
    CoverPtr cover;
    for (int i = 0; i < 40; i++) {
        CHECK(Cover_OfSong(Song_Number("/" + std::to_string(i) + ".mp3"), 64, &cover) == COVER_LOADING);
    }
    s_opened.clear();
    Work();
    CHECK(s_opened.size() == 32);
    CHECK(!s_opened.empty() && s_opened.front() == "/39.mp3" && s_opened.back() == "/8.mp3");
}

static void Keeps_the_cache_within_its_limit() {
    s_card.clear();
    const int songs = 20;
    for (int i = 0; i < songs; i++) {
        Put("/" + std::to_string(i) + ".mp3", "apic.mp3");
    }
    const size_t before = g_psram_bytes;
    Start();
    const size_t library = g_psram_bytes - before;
    const size_t one = static_cast<size_t>(COVER_MAX) * COVER_MAX * 2;
    const int fit = static_cast<int>(COVER_CACHE_BYTES / one);
    CHECK(fit >= 2 && fit < songs);
    for (int i = 0; i < songs; i++) {
        CHECK(Song_Cover("/" + std::to_string(i) + ".mp3", COVER_MAX) != nullptr);
        Song_Cover("/0.mp3", COVER_MAX);  // In use, so it stays
    }
    CHECK(g_psram_bytes - before - library <= COVER_CACHE_BYTES + 16 * 1024);  // And the list of the cache
    CoverPtr cover;
    CHECK(Cover_OfSong(Song_Number("/0.mp3"), COVER_MAX, &cover) == COVER_READY);
    CHECK(Cover_OfSong(Song_Number("/19.mp3"), COVER_MAX, &cover) == COVER_READY);
    CHECK(Cover_OfSong(Song_Number("/1.mp3"), COVER_MAX, &cover) == COVER_LOADING);  // Long dropped
    Work();

    // What is held stays, also when the cache has dropped it
    const CoverPtr held = Song_Cover("/2.mp3", COVER_MAX);
    for (int i = 3; i < songs; i++) {
        Song_Cover("/" + std::to_string(i) + ".mp3", COVER_MAX);
    }
    CHECK(Cover_OfSong(Song_Number("/2.mp3"), COVER_MAX, &cover) == COVER_LOADING);
    CHECK(All_Of(held, RED));
    Work();
}

static void Keeps_only_so_many_without_a_picture() {
    s_card.clear();
    for (int i = 0; i < 80; i++) {
        Put_Song("/" + std::to_string(i) + ".mp3");
    }
    Start();
    for (int i = 0; i < 80; i++) {
        CHECK(!Song_Cover("/" + std::to_string(i) + ".mp3"));
    }
    CoverPtr cover;
    CHECK(Cover_OfSong(Song_Number("/79.mp3"), 64, &cover) == COVER_NONE);
    CHECK(Cover_OfSong(Song_Number("/0.mp3"), 64, &cover) == COVER_LOADING);
    Work();
}

static void Songs_share_the_folder_image() {
    s_card.clear();
    Put_Song("/a/1.mp3");
    Put_Song("/a/2.mp3");
    Put("/a/cover.jpg", "quarters.jpg");
    Start();
    const CoverPtr first = Song_Cover("/a/1.mp3");
    s_opened.clear();
    const CoverPtr second = Song_Cover("/a/2.mp3");
    CHECK(first && first == second);
    CHECK((s_opened == std::vector<std::string>{"/a/2.mp3"}));  // The image was not read again
}

static void Reads_again_after_a_scan() {
    s_card.clear();
    Put_Song("/a/1.mp3");
    Put_Song("/b/2.mp3");
    Put_Bytes("/a/cover.png", Big_Png(16, RED));
    Start();
    CHECK(All_Of(Song_Cover("/a/1.mp3"), RED));
    CHECK(!Song_Cover("/b/2.mp3"));

    // As after an upload: one image was replaced, and one is new
    Put_Bytes("/a/cover.png", Big_Png(16, GREEN));
    Put_Bytes("/b/cover.png", Big_Png(16, BLUE));
    Events_Publish(Event{EVENT_LIBRARY, {}});  // Not scanning any more
    Cover_Events();
    Work();
    CHECK(Cover_Events() == 1);
    CoverPtr cover;
    CHECK(Cover_OfSong(Song_Number("/a/1.mp3"), 64, &cover) == COVER_READY);
    CHECK(All_Of(cover, RED));  // The old one until the new one is there
    CHECK(Cover_OfSong(Song_Number("/b/2.mp3"), 64, &cover) == COVER_NONE);
    Work();
    CHECK(All_Of(Song_Cover("/a/1.mp3"), GREEN));
    CHECK(All_Of(Song_Cover("/b/2.mp3"), BLUE));

    Event scanning = {EVENT_LIBRARY, {}};
    scanning.library = {true, 2};
    Events_Publish(scanning);
    s_opened.clear();
    Work();
    CHECK(All_Of(Song_Cover("/a/1.mp3"), GREEN));
    CHECK(s_opened.empty());  // A scan that goes on changes nothing
}

static void Keeps_big_things_in_PSRAM() {
    s_card.clear();
    Put("/a/1.mp3", "apic.mp3");
    Put_Song("/a/2.mp3");
    Put("/a/cover.jpg", "big-progressive.jpg");
    Start();
    Song_Cover("/a/1.mp3");
    CoverPtr cover;
    CHECK(Cover_OfSong(Song_Number("/a/2.mp3"), COVER_MAX, &cover) == COVER_LOADING);
    s_internal_peak = s_internal_bytes.load();
    const size_t internal = s_internal_bytes;
    Work();
    CHECK(Cover_OfSong(Song_Number("/a/2.mp3"), COVER_MAX, &cover) == COVER_READY);
    // What is left are the paths and tags of the files, and this test's own lists
    CHECK(s_internal_peak - internal < 24 * 1024);
}

static void Loads_again_after_memory_ran_out() {
    s_card.clear();
    Put("/a/1.mp3", "apic.mp3");
    Put_Song("/a/2.mp3");
    Put("/a/cover.jpg", "big.jpg");
    Start();
    const uint32_t one = Song_Number("/a/1.mp3");
    const uint32_t two = Song_Number("/a/2.mp3");
    for (const size_t spare : {0, 1000, 20000, 60000, 200000}) {
        CHECK(Cover_Start());
        CoverPtr cover;
        CHECK(Cover_OfSong(one, COVER_MAX, &cover) == COVER_LOADING);
        CHECK(Cover_OfSong(two, COVER_MAX, &cover) == COVER_LOADING);
        g_psram_limit = g_psram_bytes + spare;
        Work();
        g_psram_limit = SIZE_MAX;
        // Not kept as a song without a picture, so it is loaded when it is asked for again
        CHECK(Cover_OfSong(one, COVER_MAX, &cover) == COVER_LOADING && !cover);
        Work();
        CHECK(Cover_OfSong(one, COVER_MAX, &cover) == COVER_READY);
    }

    // A screen that stays open hears when to ask again, but not at once
    CHECK(Cover_Start());
    CoverPtr cover;
    CHECK(Cover_OfSong(one, COVER_MAX, &cover) == COVER_LOADING);
    Cover_Events();
    g_psram_limit = g_psram_bytes.load();
    Work();
    g_psram_limit = SIZE_MAX;
    CHECK(Cover_Events() == 0);
    const auto start = std::chrono::steady_clock::now();
    Cover_Work(60000);
    const auto waited = std::chrono::steady_clock::now() - start;
    CHECK(waited > std::chrono::seconds(1) && waited < std::chrono::seconds(10));
    CHECK(Cover_Events() == 1);
    Cover_Work(0);
    CHECK(Cover_Events() == 0);  // Once

    // A picture that there was is kept if there is too little memory to read it again
    CHECK(Song_Cover("/a/1.mp3", COVER_MAX) != nullptr);
    Events_Publish(Event{EVENT_LIBRARY, {}});
    Work();
    CHECK(Cover_OfSong(one, COVER_MAX, &cover) == COVER_READY);  // Which asks for it to be read again
    g_psram_limit = g_psram_bytes.load();
    Work();
    g_psram_limit = SIZE_MAX;
    CHECK(Cover_OfSong(one, COVER_MAX, &cover) == COVER_READY && All_Of(cover, RED));
    Work();
}

// Songs whose pictures are damaged in many ways must end without a crash. Run with a memory checker to be sure
static void Survives_damaged_songs() {
    s_card.clear();
    std::mt19937 random(1220);
    const char* const songs[] = {"apic.mp3",    "apic.aac",    "apic.wav",     "covr.m4a",   "picture.flac",
                                 "picture.ogg", "picture.opus", "picture.oga", "front-last.mp3"};
    int read = 0;
    for (const char* name : songs) {
        const std::string original = Sample(name);
        const AudioFormat format = AudioFormat_FromName(name);
        for (int round = 0; round < 300; round++) {
            std::string data = original;
            if (round % 3 == 0) {
                data.resize(random() % data.size());
            }
            const size_t reach = round % 2 == 0 ? std::min<size_t>(data.size(), 600) : data.size();
            for (int i = 1 + random() % 4; i > 0 && reach > 0; i--) {
                data[random() % reach] = static_cast<char>(random());
            }
            const fs::path file = s_temporary / "damaged";
            std::ofstream(file, std::ios::binary).write(data.data(), static_cast<std::streamsize>(data.size()));
            FILE* in = fopen(file.string().c_str(), "rb");
            SongTags_ReadPicture(in, static_cast<uint32_t>(data.size()), format, [&](PictureStream& picture) {
                s_pixels.assign(64 * 64, 0);
                return Picture_Decode(picture, 64, s_pixels.data(), [] {});
            });
            fclose(in);
            read++;
        }
    }
    CHECK(read == 2700);
}

// Last, because it is for good
static void A_shutdown_loads_no_more_covers() {
    s_card.clear();
    Put("/a.mp3", "apic.mp3");
    Put("/b.mp3", "apic.mp3");
    Start();
    const uint32_t a = Song_Number("/a.mp3");
    const uint32_t b = Song_Number("/b.mp3");
    s_opened.clear();
    CoverPtr cover;
    CHECK(Cover_OfSong(a, 64, &cover) == COVER_LOADING);
    CHECK(Cover_OfSong(b, 64, &cover) == COVER_LOADING);
    // Asked to while the first is loading
    static bool left_while_loading;
    s_on_open = [] {
        Cover_LeaveCard();
        left_while_loading = Cover_HasLeftCard();
    };
    Work();
    s_on_open = nullptr;
    CHECK(!left_while_loading);
    CHECK(Cover_HasLeftCard());
    CHECK(s_opened.size() == 1);
    s_opened.clear();
    Cover_OfSong(a, 64, &cover);
    Cover_OfSong(b, 64, &cover);
    Work();
    CHECK(s_opened.empty());
}

int main(int argc, char**) {
    g_started = true;  // See refusing_mutex.h
    if (argc > 1) {  // A shutdown at the start of the device, before the covers
        Cover_LeaveCard();
        CHECK(Cover_HasLeftCard());
        printf("%d failures\n", s_failures);
        return s_failures == 0 ? 0 : 1;
    }
#ifdef _MSC_VER
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);  // End at once, without a window that waits
#endif
    s_temporary = fs::temp_directory_path() /
                  ("mika_cover_tests_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(s_temporary);

    const std::pair<const char*, void (*)()> tests[] = {
        {"Decodes_each_kind_of_picture", Decodes_each_kind_of_picture},
        {"Decodes_grey_and_see_through_pictures", Decodes_grey_and_see_through_pictures},
        {"Cuts_off_the_longer_sides", Cuts_off_the_longer_sides},
        {"Refuses_pictures_that_are_too_big", Refuses_pictures_that_are_too_big},
        {"Refuses_damaged_and_other_pictures", Refuses_damaged_and_other_pictures},
        {"Refuses_pictures_of_very_many_blocks_or_tables", Refuses_pictures_of_very_many_blocks_or_tables},
        {"Survives_damage_anywhere", Survives_damage_anywhere},
        {"Takes_the_picture_in_the_song_from_every_format", Takes_the_picture_in_the_song_from_every_format},
        {"Reads_the_rarer_ways_of_storing_a_picture", Reads_the_rarer_ways_of_storing_a_picture},
        {"Falls_back_to_the_folder_and_then_the_placeholder", Falls_back_to_the_folder_and_then_the_placeholder},
        {"Picks_the_folder_image_by_its_name", Picks_the_folder_image_by_its_name},
        {"Gives_playlists_their_covers", Gives_playlists_their_covers},
        {"Loads_in_the_task_and_says_when", Loads_in_the_task_and_says_when},
        {"Forgets_what_waited_longest", Forgets_what_waited_longest},
        {"Keeps_the_cache_within_its_limit", Keeps_the_cache_within_its_limit},
        {"Keeps_only_so_many_without_a_picture", Keeps_only_so_many_without_a_picture},
        {"Songs_share_the_folder_image", Songs_share_the_folder_image},
        {"Reads_again_after_a_scan", Reads_again_after_a_scan},
        {"Keeps_big_things_in_PSRAM", Keeps_big_things_in_PSRAM},
        {"Loads_again_after_memory_ran_out", Loads_again_after_memory_ran_out},
        {"Survives_damaged_songs", Survives_damaged_songs},
        {"A_shutdown_loads_no_more_covers", A_shutdown_loads_no_more_covers},
    };
    for (const auto& [name, test] : tests) {
        const int before = s_failures;
        test();
        printf("%s %s\n", s_failures == before ? "ok    " : "FAILED", name);
        fflush(stdout);
    }

    CHECK(s_written_by_covers == 0);  // Covers only ever read the card
    CHECK(s_unheld == 0);  // Every user of the card holds it while something is open
    fs::remove_all(s_temporary);
    printf("%d failures\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
