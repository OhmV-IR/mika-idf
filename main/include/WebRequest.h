/**
 * A request to one of the pages that the device serves, and its answer, without the web server around them. For the upload
 * page and the Wi-Fi setup page. Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "PsramAllocator.h"

// Where the bytes of a request come from.
class WebSource {
    public:
        // Waits for up to `length` bytes and returns how many came. 0 if the connection was lost, -1 to stop.
        virtual int Read(uint8_t* data, size_t length) = 0;
        virtual void Trusted() {}  // The request has the right key, so it may take its time

    protected:
        ~WebSource() = default;
};

struct WebRequest {
    std::string_view path;      // Such as "/api/list"
    const char* key = nullptr;  // What the header WebSite::key_header holds. NULL if it was not sent
    uint64_t length = 0;        // Of the body
    WebSource* body = nullptr;
};

struct WebReply {
    int status = 200;
    PsramString body = "{}";  // JSON
    bool close = false;       // Close the connection, because the rest of the request was not read
};

// ---- Building the JSON ----

void Json_AppendText(PsramString* json, std::string_view text);  // In quotes
void Json_AppendNumber(PsramString* json, uint64_t number);
WebReply Web_Error(int status, std::string_view text);  // {"error": text}
