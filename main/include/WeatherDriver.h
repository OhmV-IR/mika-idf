// The part of the weather service that uses ESP-IDF. For the weather service only, everything else uses WeatherService.h.
// The tests have their own version.
#pragma once
#include "PsramAllocator.h"

// Gets a page over HTTPS. Takes up to half a minute, and needs 8 KB of stack, which can be in PSRAM. False if there is no
// answer, or if the service says that it cannot answer. What is longer than 64 KB is cut off
bool WeatherDriver_Get(const char* url, PsramString* answer);
