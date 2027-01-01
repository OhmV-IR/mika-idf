#include "UploadApi.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "CalendarService.h"
#include "CardUse.h"
#include "RadioService.h"
#include "UploadCard.h"
#include "UploadFiles.h"

// Uses only standard C++, so tests/ can run it on a PC.

static constexpr size_t MAX_TEXT = 4096;  // Of a request without a file, and of the lines before a file
#if CONFIG_MIKA_RADIO
// Of a whole station list: each name and address, with a tab and a line end
static constexpr size_t MAX_STATIONS_TEXT = MOST_RADIO_STATIONS * (LONGEST_STATION_NAME + LONGEST_STATION_URL + 2);
#endif
#if CONFIG_MIKA_MUSIC
static constexpr uint64_t MAX_DRAIN = 512 * 1024;  // More than this is not worth reading only to say why not
#endif

static std::string s_pin;
static int s_wrong = 0;
static UploadWatcher* s_watcher = nullptr;

// ---- Answers ----

#if CONFIG_MIKA_MUSIC
static WebReply Reply_For(UploadResult result) {
    switch (result) {
        case UPLOAD_OK:
            return {};
        case UPLOAD_NO_CARD:
            return Web_Error(503, "No SD card. Put one in and restart the speaker.");
        case UPLOAD_BAD_NAME:
            return Web_Error(400, "That name cannot be used.");
        case UPLOAD_NOT_FOUND:
            return Web_Error(404, "It is no longer there. Reload the page.");
        case UPLOAD_EXISTS:
            return Web_Error(409, "Something with this name is already there.");
        case UPLOAD_UNSUPPORTED:
            return Web_Error(415, "Not supported. Add MP3, AAC, M4A, FLAC, WAV, Ogg or Opus music, or JPG or PNG covers.");
        case UPLOAD_WRONG_ENDING:
            return Web_Error(400, "The ending, such as .mp3, must stay the same.");
        case UPLOAD_DAMAGED:
            return Web_Error(415, "Not supported: the file is damaged, or not really what its name says.");
        case UPLOAD_EMPTY:
            return Web_Error(400, "This file is empty.");
        case UPLOAD_TOO_BIG:
            return Web_Error(413, "This file is too big for the card. The limit is 4 GB.");
        case UPLOAD_CARD_FULL:
            return Web_Error(507, "The SD card is full.");
        case UPLOAD_LOST:
            return Web_Error(400, "The connection was lost.");
        case UPLOAD_STOPPED:
            return Web_Error(503, "Uploads were turned off on the speaker.");
        case UPLOAD_FAILED:
        default:
            return Web_Error(500, "The SD card could not be read or written. A file may be write-protected.");
    }
}
#endif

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
static bool Allow(const char* pin, WebReply* reply) {
    if (s_wrong >= UPLOAD_PIN_TRIES) {
        *reply = Web_Error(429, "Too many wrong PINs. Turn uploads off and on again on the speaker.");
    } else if (pin == nullptr || pin[0] == '\0') {
        *reply = Web_Error(401, "Enter the PIN that the speaker shows.");
    } else if (s_pin.empty() || !Pin_Matches(pin)) {
        s_wrong++;
        if (s_wrong >= UPLOAD_PIN_TRIES) {
            return Allow(pin, reply);
        }
        *reply = Web_Error(401, "Wrong PIN.");
    } else {
        return true;
    }
    return false;
}

// ---- The body ----

// Reads exactly `length` bytes onto the end of `text`
static bool Read_Text(WebSource& body, size_t length, PsramString* text) {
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

#if CONFIG_MIKA_MUSIC || CONFIG_MIKA_RADIO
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
#endif

#if CONFIG_MIKA_MUSIC
// Reads and throws away what is left of a request, so that the browser gets the answer and not a broken connection
static void Drain(WebSource& body, uint64_t left, WebReply* reply) {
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
class FileSource : public WebSource {
    public:
        FileSource(std::string_view start, WebSource& rest, std::string_view name, uint64_t size)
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
        WebSource& rest;
        const std::string_view name;
        const uint64_t size;
        uint64_t received = 0;
};

static WebReply Upload(const WebRequest& request) {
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
            WebReply reply = Web_Error(400, "The request is not complete.");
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
    WebReply reply = Reply_For(result);
    if (result == UPLOAD_OK) {
        s_watcher->Changed();
    } else if (result == UPLOAD_LOST || result == UPLOAD_STOPPED) {
        reply.close = true;
    } else {
        Drain(*request.body, file.Unread(), &reply);
    }
    return reply;
}
#endif

// ---- The other requests about files ----

#if CONFIG_MIKA_MUSIC
static WebReply List(std::string_view folder) {
    PsramVector<LibraryEntry> entries;
    const UploadResult result = UploadFiles_List(folder, &entries);
    if (result != UPLOAD_OK) {
        return Reply_For(result);
    }
    WebReply reply;
    PsramString& json = reply.body;
    json = "{\"folders\":[";
    const char* comma = "";
    for (const LibraryEntry& entry : entries) {
        if (entry.folder) {
            json += comma;
            Json_AppendText(&json, entry.name);
            comma = ",";
        }
    }
    json += "],\"files\":[";
    comma = "";
    for (const LibraryEntry& entry : entries) {
        if (!entry.folder) {
            json += comma;
            json += "{\"name\":";
            Json_AppendText(&json, entry.name);
            json += ",\"size\":";
            Json_AppendNumber(&json, entry.size);
            json += '}';
            comma = ",";
        }
    }
    json += ']';
    uint64_t free = 0;
    if (UploadCard_Free(&free)) {
        json += ",\"free\":";
        Json_AppendNumber(&json, free);
    }
    json += '}';
    return reply;
}

static WebReply Make_Folder(std::string_view folder, std::string_view name) {
    PsramString made;
    const UploadResult result = UploadFiles_MakeFolder(folder, name, &made);
    if (result != UPLOAD_OK) {
        return Reply_For(result);
    }
    s_watcher->Changed();
    WebReply reply;
    reply.body = "{\"name\":";
    Json_AppendText(&reply.body, made);
    reply.body += '}';
    return reply;
}

static WebReply Delete(std::string_view path) {
    uint32_t removed = 0;
    uint32_t kept = 0;
    const UploadResult result = UploadFiles_Remove(path, &removed, &kept);
    s_watcher->Changed();  // Also after a failure, which may have come halfway
    if (result != UPLOAD_OK) {
        return Reply_For(result);
    }
    WebReply reply;
    reply.body = "{\"removed\":";
    Json_AppendNumber(&reply.body, removed);
    reply.body += ",\"kept\":";
    Json_AppendNumber(&reply.body, kept);
    reply.body += '}';
    return reply;
}
#endif

// ---- Radio stations ----

#if CONFIG_MIKA_RADIO
static WebReply Stations() {
    WebReply reply;
    PsramString& json = reply.body;
    json = "{\"stations\":[";
    const char* comma = "";
    for (const RadioStation& station : Radio_Stations()) {
        json += comma;
        json += "{\"name\":";
        Json_AppendText(&json, station.name);
        json += ",\"url\":";
        Json_AppendText(&json, station.url);
        json += '}';
        comma = ",";
    }
    json += "],\"most\":";
    Json_AppendNumber(&json, MOST_RADIO_STATIONS);
    json += '}';
    return reply;
}

static WebReply Test_Station(std::string_view url) {
    const RadioStation station = {"test", std::string(url)};  // Only the address is in question
    if (const char* problem = RadioStations_Problem(station)) {
        return Web_Error(400, problem);
    }
    WebReply reply;
    reply.body = "{\"test\":";
    Json_AppendNumber(&reply.body, Radio_Test(station.url));
    reply.body += '}';
    return reply;
}

static WebReply Tested(std::string_view text) {
    uint64_t test = 0;
    if (!Parse_Size(text, &test) || test > UINT32_MAX) {
        return Web_Error(400, "The request is not complete.");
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
    WebReply reply;
    reply.body = "{\"result\":";
    Json_AppendText(&reply.body, result);
    if (error != nullptr) {
        reply.body += ",\"error\":";
        Json_AppendText(&reply.body, error);
    }
    reply.body += '}';
    return reply;
}

static WebReply Save_Stations(std::string_view text) {
    std::vector<RadioStation> stations;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const size_t tab = text.substr(0, end).find('\t');
        if (end == std::string_view::npos || tab == std::string_view::npos) {
            return Web_Error(400, "The request is not complete.");
        }
        if (stations.size() == MOST_RADIO_STATIONS) {
            return Web_Error(400, "There are too many stations.");
        }
        stations.push_back({std::string(text.substr(0, tab)), std::string(text.substr(tab + 1, end - tab - 1))});
        if (const char* problem = RadioStations_Problem(stations.back())) {
            char which[24];
            snprintf(which, sizeof(which), "Station %u: ", static_cast<unsigned>(stations.size()));
            return Web_Error(400, std::string(which) + problem);
        }
        text.remove_prefix(end + 1);
    }
    switch (Radio_SaveStations(stations)) {
        case RADIO_SAVED:
            return {};
        case RADIO_SAVE_INVALID:
            return Web_Error(400, "The list cannot be saved.");
        case RADIO_SAVE_UNTESTED:
            return Web_Error(409, "A new address has not been tested yet. Save it again.");
        case RADIO_SAVE_FAILED:
        default:
            return Web_Error(500, "The speaker could not save the list. The old one is kept.");
    }
}
#endif

// ---- The calendar ----

#if CONFIG_MIKA_CALENDAR
// Its link is secret, so only the server in it is told
static WebReply Calendar() {
    static constexpr const char* STATES[] = {"none", "reading", "read", "no-wifi", "bad-link", "no-answer"};
    const CalendarInfo info = Calendar_Get();
    WebReply reply;
    reply.body = "{\"state\":";
    Json_AppendText(&reply.body, STATES[info.state]);
    reply.body += ",\"server\":";
    Json_AppendText(&reply.body, Calendar_Host());
    reply.body += ",\"minutes\":";
    Json_AppendNumber(&reply.body, info.age_minutes);
    reply.body += '}';
    return reply;
}

static WebReply Save_Calendar(std::string_view link) {
    const char* const problem = Calendar_SetLink(link);
    return problem == nullptr ? WebReply{} : Web_Error(400, problem);
}
#endif

// ----

// What this firmware has, so that the page only offers that
static WebReply Parts() {
#if CONFIG_MIKA_MUSIC
    static constexpr bool MUSIC = true;
#else
    static constexpr bool MUSIC = false;
#endif
#if CONFIG_MIKA_RADIO
    static constexpr bool RADIO = true;
#else
    static constexpr bool RADIO = false;
#endif
#if CONFIG_MIKA_CALENDAR
    static constexpr bool CALENDAR = true;
#else
    static constexpr bool CALENDAR = false;
#endif
    WebReply reply;
    reply.body = MUSIC ? "{\"music\":true" : "{\"music\":false";
    reply.body += RADIO ? ",\"radio\":true" : ",\"radio\":false";
    reply.body += CALENDAR ? ",\"calendar\":true}" : ",\"calendar\":false}";
    return reply;
}

static WebReply Command(std::string_view path, std::string_view text) {
    if (path == "/api/parts") {
        return text.empty() ? Parts() : Web_Error(400, "The request is not complete.");
    }
#if CONFIG_MIKA_RADIO
    if (path == "/api/stations") {
        return text.empty() ? Stations() : Web_Error(400, "The request is not complete.");
    }
    if (path == "/api/stations-save") {
        return Save_Stations(text);
    }
#endif
#if CONFIG_MIKA_CALENDAR
    if (path == "/api/calendar") {
        return text.empty() ? Calendar() : Web_Error(400, "The request is not complete.");
    }
    if (path == "/api/calendar-remove") {
        if (!text.empty()) {
            return Web_Error(400, "The request is not complete.");
        }
        Calendar_RemoveLink();
        return {};
    }
#endif
    std::string_view lines[3];
    const size_t count = path == "/api/check" ? 3 : path == "/api/mkdir" || path == "/api/rename" ? 2 : 1;
    if (!Take_Lines(&text, lines, count) || !text.empty()) {
        return Web_Error(400, "The request is not complete.");
    }
#if CONFIG_MIKA_RADIO
    if (path == "/api/station-test") {
        return Test_Station(lines[0]);
    }
    if (path == "/api/station-tested") {
        return Tested(lines[0]);
    }
#endif
#if CONFIG_MIKA_CALENDAR
    if (path == "/api/calendar-save") {
        return Save_Calendar(lines[0]);
    }
#endif
#if CONFIG_MIKA_MUSIC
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
                                           : Web_Error(400, "The request is not complete.");
    }
#endif
    return Web_Error(404, "There is no such request.");
}

void UploadApi_Start(const char* pin, UploadWatcher* watcher) {
    s_pin = pin;
    s_wrong = 0;
    s_watcher = watcher;
}

WebReply UploadApi_Handle(const WebRequest& request) {
    WebReply reply;
    if (!Allow(request.key, &reply)) {
        // Nothing of it is read before the PIN is right
        reply.close = request.length > 0;
        return reply;
    }
    request.body->Trusted();
    s_watcher->Used();
    const CardUse use;  // Also while it waits for the rest of a file, with the file open
    try {
#if CONFIG_MIKA_MUSIC
        if (request.path == "/api/upload") {
            return Upload(request);
        }
#endif
        PsramString text;
#if CONFIG_MIKA_RADIO
        const size_t most = request.path == "/api/stations-save" ? MAX_STATIONS_TEXT : MAX_TEXT;
#else
        const size_t most = MAX_TEXT;
#endif
        if (request.length > most || !Read_Text(*request.body, static_cast<size_t>(request.length), &text)) {
            reply = Web_Error(400, "The request is too long or not complete.");
            reply.close = true;
            return reply;
        }
        return Command(request.path, text);
    } catch (const std::bad_alloc&) {
        reply = Web_Error(500, "The speaker has too little memory for this.");
        reply.close = true;
        return reply;
    }
}
