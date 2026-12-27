/**
 * The web server of the pages that the device serves: the upload page and the Wi-Fi setup page. One at a time, because
 * both use port 80. For UploadServer.cpp and SetupServer.cpp only.
 */
#pragma once
#include <string>

#include "WebRequest.h"

struct WebSite {
    const char* page;  // The page at "/", ending with a zero byte
    // Every POST under "/api/" goes to `handle`, with what this header holds as its key. Since browsers only let a page
    // send such a header to its own site, a request that must have it cannot come from another one
    const char* key_header;
    WebReply (*handle)(const WebRequest& request);
    // For the device's own network: whatever else a phone asks for, whoever it asks, leads to the page
    bool answer_for_all;
};

// False if it cannot. Waits for the other site to stop, for up to 15 seconds.
bool WebServer_Start(const WebSite& site);

// Also ends a request that is going on, and returns once none is being handled. Nothing more is received from any client,
// so it does not depend on them: it takes up to about 10 seconds, and longer while a large folder is deleted.
void WebServer_Stop();

// Where to open the page, such as "http://192.168.1.20". Empty without a network.
std::string WebServer_Address(bool hotspot);  // On the device's own network, or on the one that it joined
