// The upload page on a PC, to try it in a browser: the page and the requests are those of the device, the SD card is a
// folder, and this small web server stands in for the device's. Not a test, so ctest does not run it.
//
//   cmake --build build --config Debug --target upload_host
//   build/Debug/upload_host <folder> [port] [--free BYTES] [--slow MS] [--drop TEXT]
//
// Then open http://localhost:8080. The PIN is 123456. The radio stations and the calendar are those of
// fakes/radio_list.cpp and fakes/calendar.cpp: a station or calendar with "bad" in its address does not work. --free makes the card seem to have this much room, --slow waits
// between pieces of an upload so that the progress can be seen, and --drop loses the connection halfway through files
// whose name holds this text. It answers one request at a time, as the device does, and only to this PC.
#include "LibraryFiles.h"
#include "RadioService.h"
#include "UploadApi.h"
#include "UploadCard.h"
#include "UploadFiles.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
using Socket = SOCKET;
#define CLOSE_SOCKET closesocket
#pragma warning(disable : 4996)  // fopen is fine here
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
#define CLOSE_SOCKET close
#endif

namespace fs = std::filesystem;

static fs::path s_root;
static uint64_t s_free = UINT64_MAX;
static int s_slow = 0;
static std::string s_drop;

// ---- The card ----

static fs::path On_Disk(const char* path) {
    return s_root / fs::path(std::u8string(reinterpret_cast<const char8_t*>(path + 1)));
}

static std::string Utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

bool LibraryFiles_CardThere() {
    return fs::is_directory(s_root);
}

bool LibraryFiles_List(const char* folder, PsramVector<LibraryEntry>* entries) {
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(On_Disk(folder), error)) {
        const bool is_folder = entry.is_directory(error);
        entries->push_back({PsramString(Utf8(entry.path().filename()).c_str()), is_folder, false,
                            is_folder ? 0 : static_cast<uint32_t>(entry.file_size(error)), 1});
    }
    return !error;
}

FILE* LibraryFiles_Open(const char* path, const char* mode) {
    return fopen(On_Disk(path).string().c_str(), mode);
}

bool LibraryFiles_MakeFolder(const char* path) {
    std::error_code error;
    fs::create_directory(On_Disk(path), error);
    return !error || fs::exists(On_Disk(path));
}

bool LibraryFiles_Remove(const char* path) {
    std::error_code error;
    return fs::remove(On_Disk(path), error);
}

bool LibraryFiles_Rename(const char* from, const char* to) {
    std::error_code error;
    const fs::path target = On_Disk(to);
    if (fs::exists(target) && !fs::equivalent(On_Disk(from), target, error)) {
        return false;  // As on the card, never over anything
    }
    fs::rename(On_Disk(from), target, error);
    return !error;
}

bool UploadCard_Free(uint64_t* bytes) {
    std::error_code error;
    *bytes = std::min<uint64_t>(s_free, fs::space(s_root, error).available);
    return !error;
}

static std::map<int, std::ofstream> s_files;

int UploadCard_Create(const char* path) {
    static int number = 0;
    if (fs::exists(On_Disk(path))) {
        return -1;
    }
    s_files[++number].open(On_Disk(path), std::ios::binary);
    return s_files[number] ? number : -1;
}

bool UploadCard_Write(int file, const void* data, size_t length) {
    return s_files[file].write(static_cast<const char*>(data), static_cast<std::streamsize>(length)).good();
}

bool UploadCard_Sync(int file) {
    return s_files[file].flush().good();
}

bool UploadCard_Close(int file) {
    s_files[file].close();
    const bool good = !s_files[file].fail();
    s_files.erase(file);
    return good;
}

TagsResult UploadCard_CheckSong(const char* path, uint32_t size, AudioFormat format) {
    FILE* file = fopen(On_Disk(path).string().c_str(), "rb");
    if (file == NULL) {
        return TAGS_UNREADABLE;
    }
    SongTags tags;
    const TagsResult result = SongTags_Read(file, size, format, &tags);
    fclose(file);
    return result;
}

// ---- The web server ----

namespace {

struct Body : WebSource {
    Socket socket = 0;
    std::string start;  // What came along with the headers
    uint64_t left = 0;
    uint64_t drop_at = 0;  // Bytes left when the connection is lost
    bool upload = false;
    bool first = true;

    int Read(uint8_t* data, size_t length) override {
        if (left == 0 || left <= drop_at) {
            return 0;
        }
        if (upload && s_slow > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(s_slow));
        }
        length = static_cast<size_t>(std::min<uint64_t>(length, left - drop_at));
        int count = 0;
        if (!start.empty()) {
            count = static_cast<int>(start.copy(reinterpret_cast<char*>(data), length));
            start.erase(0, count);
        } else {
            count = static_cast<int>(recv(socket, reinterpret_cast<char*>(data), static_cast<int>(length), 0));
        }
        if (count <= 0) {
            return 0;
        }
        // The name is in the first piece. Lose the connection when half of what is left has come
        if (upload && first && !s_drop.empty() &&
            std::string(reinterpret_cast<const char*>(data), count).find(s_drop) != std::string::npos) {
            drop_at = left / 2;
        }
        first = false;
        left -= count;
        return count;
    }
};

struct Watcher : UploadWatcher {
    void Used() override {}
    void Receiving(std::string_view, uint64_t, uint64_t) override {}
    void Received(bool stored) override { printf("upload %s\n", stored ? "stored" : "given up"); }
    void Changed() override {}
};

}  // namespace

static std::string Header(const std::string& headers, std::string name) {
    std::string lower = headers;
    for (char& c : lower) {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }
    for (char& c : name) {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }
    const size_t at = lower.find("\r\n" + name + ":");
    if (at == std::string::npos) {
        return "";
    }
    size_t from = at + name.size() + 3;
    while (headers[from] == ' ') {
        from++;
    }
    return headers.substr(from, headers.find("\r\n", from) - from);
}

static void Send(Socket socket, int status, const char* type, std::string_view body) {
    std::string reply = "HTTP/1.1 " + std::to_string(status) + " x\r\nContent-Type: " + type +
                        "\r\nContent-Length: " + std::to_string(body.size()) +
                        "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    reply += body;
    for (size_t sent = 0; sent < reply.size();) {
        const int count = static_cast<int>(send(socket, reply.data() + sent, static_cast<int>(reply.size() - sent), 0));
        if (count <= 0) {
            return;
        }
        sent += count;
    }
}

static void Serve(Socket socket) {
    std::string request;
    size_t end = 0;
    while ((end = request.find("\r\n\r\n")) == std::string::npos && request.size() < 8192) {
        char part[1024];
        const int count = static_cast<int>(recv(socket, part, sizeof(part), 0));
        if (count <= 0) {
            return;
        }
        request.append(part, count);
    }
    if (end == std::string::npos) {
        return;
    }
    const std::string headers = request.substr(0, end + 2);
    const size_t space = headers.find(' ');
    const std::string method = headers.substr(0, space);
    const std::string path = headers.substr(space + 1, headers.find(' ', space + 1) - space - 1);
    if (method == "GET" && path == "/") {
        std::ifstream page(UPLOAD_PAGE, std::ios::binary);  // Read each time, so that changes show on a reload
        Send(socket, 200, "text/html; charset=utf-8",
             std::string(std::istreambuf_iterator<char>(page), std::istreambuf_iterator<char>()));
        return;
    }
    if (method != "POST") {
        Send(socket, 404, "text/plain", "");
        return;
    }
    Body body;
    body.socket = socket;
    body.start = request.substr(end + 4);
    body.left = std::strtoull(Header(headers, "Content-Length").c_str(), nullptr, 10);
    body.upload = path == "/api/upload";
    const std::string pin = Header(headers, "X-Pin");
    const WebReply reply = UploadApi_Handle({path, pin.empty() ? nullptr : pin.c_str(), body.left, &body});
    printf("%s -> %d%s\n", path.c_str(), reply.status, reply.close ? ", closed" : "");
    if (body.drop_at == 0) {
        Send(socket, reply.status, "application/json", std::string_view(reply.body.data(), reply.body.size()));
    }
}

int main(int argc, char** argv) {
    int port = 8080;
    for (int i = 1; i < argc; i++) {
        const std::string argument = argv[i];
        if (argument == "--free" && i + 1 < argc) {
            s_free = std::strtoull(argv[++i], nullptr, 10);
        } else if (argument == "--slow" && i + 1 < argc) {
            s_slow = std::atoi(argv[++i]);
        } else if (argument == "--drop" && i + 1 < argc) {
            s_drop = argv[++i];
        } else if (s_root.empty()) {
            s_root = fs::path(argument);
        } else {
            port = std::atoi(argument.c_str());
        }
    }
    if (s_root.empty()) {
        printf("Usage: upload_host <folder> [port] [--free BYTES] [--slow MS] [--drop TEXT]\n");
        return 1;
    }
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    const Socket listener = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(static_cast<uint16_t>(port));
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || listen(listener, 8) != 0) {
        printf("Could not use port %d\n", port);
        return 1;
    }
    Watcher watcher;
    UploadApi_Start("123456", &watcher);
    UploadFiles_CleanUp();
    printf("Open http://localhost:%d, the PIN is 123456\n", port);
    fflush(stdout);
    while (true) {
        // Browsers open connections that they may not use, which must not hold up the others
        fd_set ready;
        static Socket waiting[16];
        static int count = 0;
        FD_ZERO(&ready);
        FD_SET(listener, &ready);
        Socket highest = listener;
        for (int i = 0; i < count; i++) {
            FD_SET(waiting[i], &ready);
            highest = std::max(highest, waiting[i]);
        }
        if (select(static_cast<int>(highest + 1), &ready, nullptr, nullptr, nullptr) <= 0) {
            continue;
        }
        for (int i = count - 1; i >= 0; i--) {
            if (FD_ISSET(waiting[i], &ready)) {
                Serve(waiting[i]);
                CLOSE_SOCKET(waiting[i]);
                waiting[i] = waiting[--count];
                fflush(stdout);
            }
        }
        if (FD_ISSET(listener, &ready)) {
            const Socket client = accept(listener, nullptr, nullptr);
            if (count == 16) {
                CLOSE_SOCKET(waiting[0]);
                waiting[0] = waiting[--count];
            }
            waiting[count++] = client;
        }
    }
}
