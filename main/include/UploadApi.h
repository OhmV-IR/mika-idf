/**
 * The requests of the upload page. For UploadServer.cpp and UploadService.cpp only.
 *
 * All are POSTs under "/api/", with the PIN in the header "X-Pin". The body is text, one value per line, and the answer
 * is JSON. An answer with an error has a status of 400 or more, and {"error": "a text to show"}. The requests about a
 * feature that this firmware leaves out do not exist, which the page finds out with the first one:
 *
 *   /api/parts   (nothing)                   {"music", "radio", "calendar": true or false}
 *
 * For the music on the card:
 *
 *   /api/list    folder                      {"folders": [names], "files": [{"name", "size"}], "free": bytes}
 *   /api/mkdir   folder, name                {"name": the folder's name}
 *   /api/rename  path, new name              {}
 *   /api/delete  path                        {"removed": files deleted, "kept": files and folders that stayed}
 *   /api/check   folder, name, size          {}, if such a file could be uploaded
 *   /api/upload  folder, name, then the file {}
 *
 * And for the radio stations, see RadioService.h. They need no SD card.
 *
 *   /api/stations       (nothing)     {"stations": [{"name", "url"}], "most": how many there can be}
 *   /api/station-test   address       {"test": its number}, after which the page asks for the result until there is one
 *   /api/station-tested test          {"result": "testing" or "plays"}, or {"result": "failed", the address cannot be
 *                                     played, or "stopped", the test did not finish; with "error": "a text to show"}
 *   /api/stations-save  the new list  {}, one line per station: name, a tab, address. New addresses must have passed
 *                                     the test
 *
 * And for the calendar, see CalendarService.h. Its link is secret: it can be sent, but never comes back.
 *
 *   /api/calendar         (nothing)  {"state": "none", "reading", "read", "no-wifi", "bad-link" or "no-answer",
 *                                    "server": such as "calendar.google.com", "minutes": since it was read}
 *   /api/calendar-save    link       {}, after which the page asks for the state
 *   /api/calendar-remove  (nothing)  {}
 *
 * Call everything from one task at a time. Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "WebRequest.h"

constexpr int UPLOAD_PIN_TRIES = 10;  // Wrong PINs until uploads are turned on again

// Hears what happens.
class UploadWatcher {
    public:
        virtual void Used() = 0;  // A request with the right PIN
        virtual void Receiving(std::string_view name, uint64_t received, uint64_t size) = 0;  // Also at the start
        virtual void Received(bool stored) = 0;  // After Receiving, once the file is in its place or given up
        virtual void Changed() = 0;              // Something on the card may have

    protected:
        ~UploadWatcher() = default;
};

// A new session: with this PIN, and all tries again. The watcher must stay until the next call.
void UploadApi_Start(const char* pin, UploadWatcher* watcher);

// The key of the request is the PIN.
WebReply UploadApi_Handle(const WebRequest& request);
