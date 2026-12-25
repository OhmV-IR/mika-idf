// The part of the time zone service that uses ESP-IDF. For the time zone service only, everything else uses
// TimeZoneService.h. The tests have their own version.
#pragma once
#include <string>

// Asks the lookup service over HTTPS where this internet connection is. Its terms are in docs/feature-design.md. Takes up
// to half a minute, and needs 8 KB of stack. False if there is no answer
bool TimeZoneDriver_Lookup(std::string* answer);

// Sets the TZ variable of the C library. Empty for UTC
void TimeZoneDriver_SetRule(const char* rule);
