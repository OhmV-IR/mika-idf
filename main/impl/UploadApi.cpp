#include "UploadApi.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "CardUse.h"
#include "RadioService.h"
#include "UploadCard.h"

// Uses only standard C++, so tests/ can run it on a PC.

static constexpr size_t MAX_TEXT = 4096;           // Of a request without a file, and of the lines before a file
// Of a whole station list: each name and address, with a tab and a line end
static constexpr size_t MAX_STATIONS_TEXT = MOST_RADIO_STATIONS * (LONGEST_STATION_NAME + LONGEST_STATION_URL + 2);
static constexpr uint64_t MAX_DRAIN = 512 * 1024;  // More than this is not worth reading only to say why not

static std::string s_pin;
static int s_wrong = 0;
static UploadWatcher* s_watcher = nullptr;

// ---- Answers ----

static void Append_Json(PsramString* json, std::string_view text) {
    *json += '"';
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            *json += '\\';
            *json += c;
        } else if (static_cast<uint8_t>(c) < 0x20) {
            char escaped[8];
            snprintf(escaped, sizeof(escaped), "\\u%04x", static_cast<unsigned>(c));
            *json += escaped;
        } else {
            *json += c;
        }
    }
    *json += '"';
}

static void Append_Number(PsramString* json, uint64_t number) {
    char text[24];
    snprintf(text, sizeof(text), "%llu", static_cast<unsigned long long>(number));
    *json += text;
}

static UploadReply Error(int status, std::string_view text) {
    UploadReply reply;
    reply.status = status;
    reply.body = "{\"error\":";
    Append_Json(&reply.body, text);
    reply.body += '}';
    return reply;
}

static UploadReply Reply_For(UploadResult result) {
    switch (result) {
        case UPLOAD_OK:
            return {};
        case UPLOAD_NO_CARD:
            return Error(503, "No SD card. Put one in and restart the speaker.");
        case UPLOAD_BAD_NAME:
            return Error(400, "That name cannot be used.");
        case UPLOAD_NOT_FOUND:
            return Error(404, "It is no longer there. Reload the page.");
        case UPLOAD_EXISTS:
            return Error(409, "Something with this name is already there.");
        case UPLOAD_UNSUPPORTED:
            return Error(415, "Not supported. Add MP3, AAC, M4A, FLAC, WAV, Ogg or Opus music, or JPG or PNG covers.");
        case UPLOAD_WRONG_ENDING:
            return Error(400, "The ending, such as .mp3, must stay the same.");
        case UPLOAD_DAMAGED:
            return Error(415, "Not supported: the file is damaged, or not really what its name says.");
        case UPLOAD_EMPTY:
            return Error(400, "This file is empty.");
        case UPLOAD_TOO_BIG:
            return Error(413, "This file is too big for the card. The limit is 4 GB.");
        case UPLOAD_CARD_FULL:
            return Error(507, "The SD card is full.");
        case UPLOAD_LOST:
            return Error(400, "The connection was lost.");
        case UPLOAD_STOPPED:
            return Error(503, "Uploads were turned off on the speaker.");
        case UPLOAD_FAILED:
        default:
            return Error(500, "The SD card could not be read or written. A file may be write-protected.");
    }
}

// ---- The PIN ----

// Takes as long for a PIN that is nearly right as for one that is far off
static bool Pin_Matches(const char* pin) {
    const size_t length = strnlen(pin, s_pin.size() + 1);
    size_t different = length ^ s_pin.size();
    for (size_t i = 0; i < s_pin.size(); i++) {
        different |= static_cast<unsigned char>(s_pin[i] ^ (i < length ? pin[i] : 0));
    }
    return different == 0;
}

// False with an answer for why not
static bool Allow(const char* pin, UploadReply* reply) {
    if (s_wrong >= UPLOAD_PIN_TRIES) {
        *reply = Error(429, "Too many wrong PINs. Turn uploads off and on again on the speaker.");
    } else if (pin == nullptr || pin[0] == '\0') {
        *reply = Error(401, "Enter the PIN that the speaker shows.");
    } else if (s_pin.empty() || !Pin_Matches(pin)) {
        s_wrong++;
        if (s_wrong >= UPLOAD_PIN_TRIES) {
            return Allow(pin, reply);
        }
        *reply = Error(401, "Wrong PIN.");
    } else {
        return true;
    }
    return false;
}

// ---- The body ----

// Reads exactly `length` bytes onto the end of `text`
static bool Read_Text(UploadSource& body, size_t length, PsramString* text) {
    const size_t start = text->size();
    text->resize(start + length);
    for (size_t done = 0; done < length;) {
        const int count = body.Read(reinterpret_cast<uint8_t*>(text->data()) + start + done, length - done);
        if (count <= 0) {
            return false;
        }
        done += count;
    }
    return true;
}

// Takes the first `count` lines off `text`. False if there are fewer
static bool Take_Lines(std::string_view* text, std::string_view* lines, size_t count) {
    for (size_t i = 0; i < count; i++) {
        const size_t end = text->find('\n');
        if (end == std::string_view::npos) {
            return false;
        }
        lines[i] = text->substr(0, end);
        *text = text->substr(end + 1);
    }
    return true;
}

static bool Parse_Size(std::string_view text, uint64_t* size) {
    if (text.empty() || text.size() > 15) {
        return false;
    }
    *size = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        *size = *size * 10 + (c - '0');
    }
    return true;
}

// Reads and throws away what is left of a request, so that the browser gets the answer and not a broken connection
static void Drain(UploadSource& body, uint64_t left, UploadReply* reply) {
    uint8_t ignored[256];
    if (left > MAX_DRAIN) {
        reply->close = true;
        return;
    }
    while (left > 0) {
        const int count = body.Read(ignored, static_cast<size_t>(std::min<uint64_t>(sizeof(ignored), left)));
        if (count <= 0) {
            reply->close = true;
            return;
        }
        left -= count;
    }
}

// The file of an upload: what came along with the lines before it, and then the rest of the body
class FileSource : public UploadSource {
    public:
        FileSource(std::string_view start, UploadSource& rest, std::string_view name, uint64_t size)
            : start(start), rest(rest), name(name), size(size) {}

        int Read(uint8_t* data, size_t length) override {
            int count = 0;
            if (!start.empty()) {
                count = static_cast<int>(start.copy(reinterpret_cast<char*>(data), length));
                start.remove_prefix(count);
            } else {
                count = rest.Read(data, length);
            }
            if (count > 0) {
                received += count;
                s_watcher->Receiving(name, received, size);
            }
            return count;
        }
        uint64_t Unread() const { return size - received - start.size(); }  // Of the rest of the body

    private:
        std::string_view start;
        UploadSource& rest;
        const std::string_view name;
        const uint64_t size;
        uint64_t received = 0;
};

static UploadReply Upload(const UploadRequest& request) {
    // Read on until the two lines are there. What comes after them is the start of the file
    PsramString head;
    std::string_view rest;
    std::string_view lines[2];
    while (true) {
        rest = head;
        if (Take_Lines(&rest, lines, 2)) {
            break;
        }
        uint8_t part[256];
        const size_t more = static_cast<size_t>(
            std::min<uint64_t>({request.length - head.size(), MAX_TEXT - head.size(), sizeof(part)}));
        const int count = more == 0 ? 0 : request.body->Read(part, more);
        if (count <= 0) {
            UploadReply reply = Error(400, "The request is not complete.");
            reply.close = true;
            return reply;
        }
        head.append(reinterpret_cast<const char*>(part), count);
    }
    const uint64_t size = request.length - (head.size() - rest.size());
    FileSource file(rest, *request.body, lines[1], size);
    s_watcher->Receiving(lines[1], 0, size);
    const UploadResult result = UploadFiles_Receive(lines[0], lines[1], size, file);
    s_watcher->Received(result == UPLOAD_OK);
    UploadReply reply = Reply_For(result);
    if (result == UPLOAD_OK) {
        s_watcher->Changed();
    } else if (result == UPLOAD_LOST || result == UPLOAD_STOPPED) {
        reply.close = true;
    } else {
        Drain(*request.body, file.Unread(), &reply);
    }
    return reply;
}

// ---- The other requests ----

static UploadReply List(std::string_view folder) {
    PsramVector<LibraryEntry> entries;
    const UploadResult result = UploadFiles_List(folder, &entries);
    if (result != UPLOAD_OK) {
        return Reply_For(result);
    }
    UploadReply reply;
    PsramString& json = reply.body;
    json = "{\"folders\":[";
    const char* comma = "";
    for (const LibraryEntry& entry : entries) {
        if (entry.folder) {
            json += comma;
            Append_Json(&json, entry.name);
            comma = ",";
        }
    }
    json += "],\"files\":[";
    comma = "";
    for (const LibraryEntry& entry : entries) {
        if (!entry.folder) {
            json += comma;
            json += "{\"name\":";
            Append_Json(&json, entry.name);
            json += ",\"size\":";
            Append_Number(&json, entry.size);
            json += '}';
            comma = ",";
        }
    }
    json += ']';
    uint64_t free = 0;
    if (UploadCard_Free(&free)) {
        json += ",\"free\":";
        Append_Number(&json, free);
    }
    json += '}';
    return reply;
}

static UploadReply Make_Folder(std::string_view folder, std::string_view name) {
    PsramString made;
    const UploadResult result = UploadFiles_MakeFolder(folder, name, &made);
    if (result != UPLOAD_OK) {
        return Reply_For(result);
    }
    s_watcher->Changed();
    UploadReply reply;
    reply.body = "{\"name\":";
    Append_Json(&reply.body, made);
    reply.body += '}';
    return reply;
}

static UploadReply Delete(std::string_view path) {
    uint32_t removed = 0;
    uint32_t kept = 0;
    const UploadResult result = UploadFiles_Remove(path, &removed, &kept);
    s_watcher->Changed();  // Also after a failure, which may have come halfway
    if (result != UPLOAD_OK) {
        return Reply_For(result);
    }
    UploadReply reply;
    reply.body = "{\"removed\":";
    Append_Number(&reply.body, removed);
    reply.body += ",\"kept\":";
    Append_Number(&reply.body, kept);
    reply.body += '}';
    return reply;
}

// ---- Radio stations ----

static UploadReply Stations() {
    UploadReply reply;
    PsramString& json = reply.body;
    json = "{\"stations\":[";
    const char* comma = "";
    for (const RadioStation& station : Radio_Stations()) {
        json += comma;
        json += "{\"name\":";
        Append_Json(&json, station.name);
        json += ",\"url\":";
        Append_Json(&json, station.url);
        json += '}';
        comma = ",";
    }
    json += "],\"most\":";
    Append_Number(&json, MOST_RADIO_STATIONS);
    json += '}';
    return reply;
}

static UploadReply Test_Station(std::string_view url) {
    const RadioStation station = {"test", std::string(url)};  // Only the address is in question
    if (const char* problem = RadioStations_Problem(station)) {
        return Error(400, problem);
    }
    UploadReply reply;
    reply.body = "{\"test\":";
    Append_Number(&reply.body, Radio_Test(station.url));
    reply.body += '}';
    return reply;
}

static UploadReply Tested(std::string_view text) {
    uint64_t test = 0;
    if (!Parse_Size(text, &test) || test > UINT32_MAX) {
        return Error(400, "The request is not complete.");
    }
    const char* result = "stopped";
    const char* error = nullptr;
    switch (Radio_TestResult(static_cast<uint32_t>(test))) {
        case RADIO_TEST_RUNNING:
            result = "testing";
            break;
        case RADIO_TEST_PLAYS:
            result = "plays";
            break;
        case RADIO_TEST_NO_SOUND:
            result = "failed";
            error = "The speaker cannot play this address. Check it, or try again later.";
            break;
        case RADIO_TEST_NO_WIFI:
            error = "The speaker has no Wi-Fi, so it cannot test the address.";
            break;
        case RADIO_TEST_INTERRUPTED:
            error = "The test was cut short by something else on the speaker. Try again.";
            break;
        case RADIO_TEST_NOT_READY:
        default:
            error = "The radio is not ready. Try again in a moment.";
            break;
    }
    UploadReply reply;
    reply.body = "{\"result\":";
    Append_Json(&reply.body, result);
    if (error != nullptr) {
        reply.body += ",\"error\":";
        Append_Json(&reply.body, error);
    }
    reply.body += '}';
    return reply;
}

static UploadReply Save_Stations(std::string_view text) {
    std::vector<RadioStation> stations;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const size_t tab = text.substr(0, end).find('\t');
        if (end == std::string_view::npos || tab == std::string_view::npos) {
            return Error(400, "The request is not complete.");
        }
        if (stations.size() == MOST_RADIO_STATIONS) {
            return Error(400, "There are too many stations.");
        }
        stations.push_back({std::string(text.substr(0, tab)), std::string(text.substr(tab + 1, end - tab - 1))});
        if (const char* problem = RadioStations_Problem(stations.back())) {
            char which[24];
            snprintf(which, sizeof(which), "Station %u: ", static_cast<unsigned>(stations.size()));
            return Error(400, std::string(which) + problem);
        }
        text.remove_prefix(end + 1);
    }
    switch (Radio_SaveStations(stations)) {
        case RADIO_SAVED:
            return {};
        case RADIO_SAVE_INVALID:
            return Error(400, "The list cannot be saved.");
        case RADIO_SAVE_UNTESTED:
            return Error(409, "A new address has not been tested yet. Save it again.");
        case RADIO_SAVE_FAILED:
        default:
            return Error(500, "The speaker could not save the list. The old one is kept.");
    }
}

// ----

static UploadReply Command(std::string_view path, std::string_view text) {
    if (path == "/api/stations") {
        return text.empty() ? Stations() : Error(400, "The request is not complete.");
    }
    if (path == "/api/stations-save") {
        return Save_Stations(text);
    }
    std::string_view lines[3];
    const size_t count = path == "/api/check" ? 3 : path == "/api/mkdir" || path == "/api/rename" ? 2 : 1;
    if (!Take_Lines(&text, lines, count) || !text.empty()) {
        return Error(400, "The request is not complete.");
    }
    if (path == "/api/station-test") {
        return Test_Station(lines[0]);
    }
    if (path == "/api/station-tested") {
        return Tested(lines[0]);
    }
    if (path == "/api/list") {
        return List(lines[0]);
    }
    if (path == "/api/mkdir") {
        return Make_Folder(lines[0], lines[1]);
    }
    if (path == "/api/rename") {
        const UploadResult result = UploadFiles_Rename(lines[0], lines[1]);
        s_watcher->Changed();
        return Reply_For(result);
    }
    if (path == "/api/delete") {
        return Delete(lines[0]);
    }
    if (path == "/api/check") {
        uint64_t size = 0;
        return Parse_Size(lines[2], &size) ? Reply_For(UploadFiles_Check(lines[0], lines[1], size))
                                           : Error(400, "The request is not complete.");
    }
    return Error(404, "There is no such request.");
}

void UploadApi_Start(const char* pin, UploadWatcher* watcher) {
    s_pin = pin;
    s_wrong = 0;
    s_watcher = watcher;
}

UploadReply UploadApi_Handle(const UploadRequest& request) {
    UploadReply reply;
    if (!Allow(request.pin, &reply)) {
        // Nothing of it is read before the PIN is right
        reply.close = request.length > 0;
        return reply;
    }
    request.body->Trusted();
    s_watcher->Used();
    const CardUse use;  // Also while it waits for the rest of a file, with the file open
    try {
        if (request.path == "/api/upload") {
            return Upload(request);
        }
        PsramString text;
        const size_t most = request.path == "/api/stations-save" ? MAX_STATIONS_TEXT : MAX_TEXT;
        if (request.length > most || !Read_Text(*request.body, static_cast<size_t>(request.length), &text)) {
            reply = Error(400, "The request is too long or not complete.");
            reply.close = true;
            return reply;
        }
        return Command(request.path, text);
    } catch (const std::bad_alloc&) {
        reply = Error(500, "The speaker has too little memory for this.");
        reply.close = true;
        return reply;
    }
}
