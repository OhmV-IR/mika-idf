#include "SetupApi.h"

#include <cstring>
#include <string>

#include "Events.h"
#include "WifiService.h"

// Uses only standard C++, so tests/ can run it on a PC.

static constexpr size_t LONGEST_NAME = 32;
static constexpr size_t LONGEST_PASSWORD = 64;

static void (*s_used)() = nullptr;

void SetupApi_Start(void (*used)()) {
    s_used = used;
}

static WebReply Networks() {
    WebReply reply;
    Event event;
    const bool scanning = Events_Latest(EVENT_WIFI_LIST, &event) && event.wifi_list.scanning;
    reply.body = "{\"networks\":[";
    bool first = true;
    for (const WifiListItem& item : Wifi_Networks()) {
        if (!item.in_range || item.security == WIFI_UNSUPPORTED) {
            continue;
        }
        reply.body += first ? "{\"name\":" : ",{\"name\":";
        first = false;
        Json_AppendText(&reply.body, item.name);
        reply.body += ",\"level\":";
        Json_AppendNumber(&reply.body, item.level);
        reply.body += item.security == WIFI_OPEN ? ",\"locked\":false}" : ",\"locked\":true}";
    }
    reply.body += scanning ? "],\"scanning\":true}" : "],\"scanning\":false}";
    return reply;
}

static WebReply Join(const WebRequest& request) {
    if (request.length > LONGEST_NAME + 1 + LONGEST_PASSWORD) {
        return Web_Error(400, "That name or password is too long for Wi-Fi.");
    }
    std::string text(static_cast<size_t>(request.length), '\0');
    for (size_t done = 0; done < text.size();) {
        const int count = request.body->Read(reinterpret_cast<uint8_t*>(text.data()) + done, text.size() - done);
        if (count <= 0) {
            return Web_Error(400, "The connection was lost.");
        }
        done += static_cast<size_t>(count);
    }
    const size_t end = text.find('\n');
    const std::string name = text.substr(0, end);
    if (end == std::string::npos || name.empty()) {
        return Web_Error(400, "Enter the name of the network.");
    }
    if (name.size() > LONGEST_NAME || text.size() - end - 1 > LONGEST_PASSWORD) {
        return Web_Error(400, "That name or password is too long for Wi-Fi.");
    }
    Wifi_Join(name, text.substr(end + 1));
    return {};
}

static WebReply State() {
    static const char* const WHY[] = {"password", "not found", "no address"};  // By WifiFailure
    Event event;
    const WifiStatus wifi = Events_Latest(EVENT_WIFI, &event) ? event.wifi : WifiStatus();
    const char* state = "choosing";
    if (wifi.asked && wifi.state == WIFI_CONNECTING) {
        state = wifi.joined ? "joined" : "joining";
    } else if (wifi.asked && wifi.state == WIFI_FAILED && wifi.hotspot) {
        state = "failed";
    } else if (wifi.asked && !wifi.hotspot) {  // The phone just hears it before the network ends
        state = "joined";
    }
    WebReply reply;
    reply.body = "{\"state\":";
    Json_AppendText(&reply.body, state);
    reply.body += ",\"name\":";
    Json_AppendText(&reply.body, wifi.name);
    if (strcmp(state, "failed") == 0) {
        reply.body += ",\"why\":";
        Json_AppendText(&reply.body, WHY[wifi.failure]);
    }
    reply.body += '}';
    return reply;
}

WebReply SetupApi_Handle(const WebRequest& request) {
    // Only this page can send the header, see WebServer.h
    if (request.key == nullptr || strcmp(request.key, "1") != 0) {
        return Web_Error(403, "Open the setup page to do this.");
    }
    if (request.path == "/api/networks") {
        return Networks();
    }
    if (request.path == "/api/state") {
        return State();
    }
    if (request.path == "/api/scan") {
        s_used();
        Wifi_Scan();
        return {};
    }
    if (request.path == "/api/join") {
        s_used();
        return Join(request);
    }
    return Web_Error(404, "There is no such request.");
}
