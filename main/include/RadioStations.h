// The list of radio stations, as it is kept in user data. For RadioService.cpp, everything else uses RadioService.h.
// Uses only standard C++, so tests/ can run it on a PC.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

struct RadioStation {
    std::string name;
    std::string url;  // Of the stream, or of a playlist that leads to it. Starts with http:// or https://
    bool operator==(const RadioStation&) const = default;
};

static constexpr size_t MOST_RADIO_STATIONS = 32;
static constexpr size_t LONGEST_STATION_NAME = 64;  // In bytes
static constexpr size_t LONGEST_STATION_URL = 512;

// Why this station cannot be saved, as a text to show, or nullptr if it can
const char* RadioStations_Problem(const RadioStation& station);

// The list that a device starts with
std::vector<RadioStation> RadioStations_Builtin();

// The contents of the file: one station on each line, as its name, a tab and its address
std::string RadioStations_Format(const std::vector<RadioStation>& stations);

// Lines that are not a station are left out, and so is everything after MOST_RADIO_STATIONS
std::vector<RadioStation> RadioStations_Parse(const std::string& contents);
