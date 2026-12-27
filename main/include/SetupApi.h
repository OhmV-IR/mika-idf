/**
 * The requests of the Wi-Fi setup page, which a phone sends. For SetupServer.cpp and SetupService.cpp only.
 *
 * All are POSTs under "/api/", with the header "X-Setup: 1". There is no PIN: whoever is on the device's own network got
 * its password from the screen. The body is text and the answer is JSON. An answer with an error has a status of 400 or
 * more, and {"error": "a text to show"}. Nothing here tells which networks are saved, or any password.
 *
 *   /api/networks  (nothing)                         {"networks": [{"name", "level": 0 to 3, "locked"}], "scanning"}
 *   /api/scan      (nothing)                         {}, and "scanning" until the list is new
 *   /api/join      name, a line end, the password    {}, and then ask for the state until there is a result
 *   /api/state     (nothing)                         {"state": "choosing", "joining", "joined" or "failed", "name", "why"}
 *
 * "why" is "password", "not found" or "no address". After "joined", the device's own network ends within seconds.
 *
 * Call everything from one task at a time. Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include "WebRequest.h"

// Calls `used` for each request with which somebody does something, but not for those that the page repeats by itself
void SetupApi_Start(void (*used)());

WebReply SetupApi_Handle(const WebRequest& request);
