// The Wi-Fi setup page on a PC, to try it in a browser: the page, the requests and the Wi-Fi service are those of the
// device, the routers around it are pretended, and this small web server stands in for the device's. Not a test, so ctest
// does not run it.
//
//   cmake --build build --config Debug --target setup_host
//   build/Debug/setup_host [port] [--slow MS]
//
// Then open http://localhost:8081. "Home Wi-Fi" has the password "sunflower", "Cafe Central" has none, and "Silent" lets
// everybody in but gives no address. --slow is how long each step of joining takes. Once a network was joined, this ends
// after a few seconds, as the device's own network does.
#include "SetupApi.h"
#include "WifiService.h"
#include "setup_radio.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
using Socket = SOCKET;
#define CLOSE_SOCKET closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
#define CLOSE_SOCKET close
#endif

namespace {

struct Text : WebSource {
    std::string text;
    size_t at = 0;
    int Read(uint8_t* data, size_t length) override {
        const size_t count = text.copy(reinterpret_cast<char*>(data), length, at);
        at += count;
        return static_cast<int>(count);
    }
};

}  // namespace

static void Send(Socket socket, int status, const char* type, const std::string& body) {
    const std::string reply = "HTTP/1.1 " + std::to_string(status) + " x\r\nContent-Type: " + type +
                              "\r\nContent-Length: " + std::to_string(body.size()) +
                              "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + body;
    for (size_t sent = 0; sent < reply.size();) {
        const int count = static_cast<int>(send(socket, reply.data() + sent, static_cast<int>(reply.size() - sent), 0));
        if (count <= 0) {
            return;
        }
        sent += static_cast<size_t>(count);
    }
}

// Good enough for a browser: the whole request, up to the length that it tells
static bool Receive(Socket socket, std::string* headers, std::string* body) {
    std::string request;
    size_t end = std::string::npos;
    size_t length = 0;
    while (end == std::string::npos || request.size() < end + 4 + length) {
        char part[1024];
        const int count = static_cast<int>(recv(socket, part, sizeof(part), 0));
        if (count <= 0 || request.size() > 16384) {
            return false;
        }
        request.append(part, static_cast<size_t>(count));
        if (end == std::string::npos && (end = request.find("\r\n\r\n")) != std::string::npos) {
            *headers = request.substr(0, end + 2);
            const size_t at = headers->find("ontent-Length: ");  // Browsers write it with either C
            const size_t lower = headers->find("ontent-length: ");
            const size_t found = std::min(at, lower);
            length = found == std::string::npos ? 0 : std::strtoul(headers->c_str() + found + 15, nullptr, 10);
        }
    }
    *body = request.substr(end + 4);
    return true;
}

static void Serve(Socket socket) {
    std::string headers;
    Text body;
    if (!Receive(socket, &headers, &body.text)) {
        return;
    }
    const size_t space = headers.find(' ');
    const std::string path = headers.substr(space + 1, headers.find(' ', space + 1) - space - 1);
    if (headers.starts_with("GET / ")) {
        std::ifstream page(SETUP_PAGE, std::ios::binary);  // Read each time, so that changes show on a reload
        Send(socket, 200, "text/html; charset=utf-8",
             std::string(std::istreambuf_iterator<char>(page), std::istreambuf_iterator<char>()));
        return;
    }
    if (!headers.starts_with("POST ")) {
        Send(socket, 404, "text/plain", "");
        return;
    }
    const bool key = headers.find("X-Setup: 1\r\n") != std::string::npos || headers.find("x-setup: 1\r\n") != std::string::npos;
    const WebReply reply = SetupApi_Handle({path, key ? "1" : nullptr, body.text.size(), &body});
    printf("%s -> %d\n", path.c_str(), reply.status);
    fflush(stdout);
    Send(socket, reply.status, "application/json", reply.body.c_str());
}

int main(int argc, char** argv) {
    int port = 8081;
    g_radio.slow = std::chrono::milliseconds(1500);
    for (int i = 1; i < argc; i++) {
        const std::string argument = argv[i];
        if (argument == "--slow" && i + 1 < argc) {
            g_radio.slow = std::chrono::milliseconds(std::atoi(argv[++i]));
        } else {
            port = std::atoi(argument.c_str());
        }
    }
    g_radio.routers = {{{"Home Wi-Fi", -40, WIFI_PASSWORD}, "sunflower"},
                       {{"TP-Link_5C3E_Extender", -60, WIFI_PASSWORD}, "12345678"},
                       {{"Cafe Central", -70, WIFI_OPEN}, ""},
                       {{"<b>Bold</b> & \"quoted\"", -75, WIFI_PASSWORD}, "12345678"},
                       {{"Silent", -80, WIFI_OPEN}, "", false}};
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    const Socket listener = socket(AF_INET, SOCK_STREAM, 0);
    const int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(static_cast<uint16_t>(port));
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || listen(listener, 8) != 0) {
        printf("Could not use port %d\n", port);
        return 1;
    }
    SetupApi_Start([] {});
    Wifi_Start();
    Wifi_OpenSetup("Mika-host", "own-password");
    Wifi_Scan();
    std::thread([] {  // Ends with the device's own network
        bool was_on = false;
        while (true) {
            Event event;
            const bool on = Events_Latest(EVENT_WIFI, &event) && event.wifi.hotspot;
            if (was_on && !on) {
                printf("Joined %s\n", event.wifi.name);
                fflush(stdout);
                std::_Exit(0);
            }
            was_on = on;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }).detach();
    printf("Open http://localhost:%d\n", port);
    fflush(stdout);
    std::mutex one;  // The device answers one request at a time
    while (true) {
        const Socket socket = accept(listener, nullptr, nullptr);
        std::thread([socket, &one] {  // Browsers open connections that they may not use
            char first;
            if (recv(socket, &first, 1, MSG_PEEK) > 0) {
                std::lock_guard<std::mutex> lock(one);
                Serve(socket);
            }
            CLOSE_SOCKET(socket);
        }).detach();
    }
}
