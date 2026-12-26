#include "RadioStations.h"

#include <algorithm>
#include <cstdint>

std::vector<RadioStation> RadioStations_Builtin() {
    // Each tries something else: MP3 and AAC, HTTP and HTTPS, a redirect and a playlist
    return {
        {"Groove Salad", "http://ice1.somafm.com/groovesalad-128-mp3"},
        {"Radio Paradise", "https://stream.radioparadise.com/aac-128"},
        {"Swiss Jazz", "http://stream.srg-ssr.ch/m/rsj/mp3_128"},
        {"FIP", "https://icecast.radiofrance.fr/fip-midfi.mp3"},
        {"Drone Zone", "https://somafm.com/dronezone.pls"},
    };
}

static bool Is_Address(const std::string& url) {
    return url.size() <= LONGEST_STATION_URL && (url.starts_with("http://") || url.starts_with("https://"));
}

static bool Is_Utf8(const std::string& text) {
    for (size_t i = 0; i < text.size();) {
        const uint8_t first = static_cast<uint8_t>(text[i]);
        const size_t length = first < 0x80 ? 1 : (first & 0xE0) == 0xC0 ? 2 : (first & 0xF0) == 0xE0 ? 3
                              : (first & 0xF8) == 0xF0 ? 4 : 0;
        if (length == 0 || length > text.size() - i) {
            return false;
        }
        uint32_t code = length == 1 ? first : first & (0x7F >> length);
        for (size_t j = 1; j < length; j++) {
            const uint8_t next = static_cast<uint8_t>(text[i + j]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            code = code << 6 | (next & 0x3F);
        }
        static constexpr uint32_t LOWEST[] = {0, 0x80, 0x800, 0x10000};  // Less could be written shorter
        if (code < LOWEST[length - 1] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            return false;
        }
        i += length;
    }
    return true;
}

static bool Is_Control(char c) {
    return static_cast<uint8_t>(c) < 0x20 || c == 0x7F;
}

const char* RadioStations_Problem(const RadioStation& station) {
    const std::string& name = station.name;
    const std::string& url = station.url;
    if (name.find_first_not_of(' ') == std::string::npos) {
        return "Give the station a name.";
    }
    if (name.size() > LONGEST_STATION_NAME) {
        return "The name is too long.";
    }
    if (std::any_of(name.begin(), name.end(), Is_Control) || !Is_Utf8(name)) {
        return "The name has characters that cannot be used.";
    }
    if (url.size() > LONGEST_STATION_URL) {
        return "The address is too long.";
    }
    const size_t host = url.starts_with("http://") ? 7 : url.starts_with("https://") ? 8 : 0;
    if (host == 0 || host == url.size() || url[host] == '/' || url[host] == '?' || url[host] == '#') {
        return "The address must start with http:// or https://, and name a server.";
    }
    if (std::any_of(url.begin(), url.end(), [](char c) { return c == ' ' || Is_Control(c); }) || !Is_Utf8(url)) {
        return "The address must not contain spaces or other characters that cannot be used.";
    }
    return nullptr;
}

std::string RadioStations_Format(const std::vector<RadioStation>& stations) {
    std::string contents;
    for (const RadioStation& station : stations) {
        contents += station.name + '\t' + station.url + '\n';
    }
    return contents;
}

std::vector<RadioStation> RadioStations_Parse(const std::string& contents) {
    std::vector<RadioStation> stations;
    size_t start = 0;
    while (start < contents.size() && stations.size() < MOST_RADIO_STATIONS) {
        size_t end = contents.find('\n', start);
        if (end == std::string::npos) {
            end = contents.size();
        }
        std::string line = contents.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t tab = line.find('\t');
        if (tab == std::string::npos || tab == 0 || tab > LONGEST_STATION_NAME) {
            continue;
        }
        RadioStation station = {line.substr(0, tab), line.substr(tab + 1)};
        if (Is_Address(station.url)) {
            stations.push_back(station);
        }
    }
    return stations;
}
