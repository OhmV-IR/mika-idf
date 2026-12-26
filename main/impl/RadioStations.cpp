#include "RadioStations.h"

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
