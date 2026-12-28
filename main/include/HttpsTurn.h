// One at a time for requests over HTTPS that are in no hurry. Each takes about 5 KB of the scarce internal memory while it
// is under way, and after connecting to Wi-Fi several services ask at once. Held by their drivers during a request.
#pragma once
#include <mutex>

inline std::mutex g_https_turn;
