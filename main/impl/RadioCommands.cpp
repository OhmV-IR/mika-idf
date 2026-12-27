#include "RadioCommands.h"

#include <cstdio>
#include <cstdlib>

#include "RadioService.h"

static void Print_List() {
    const std::vector<RadioStation> stations = Radio_Stations();
    for (size_t i = 0; i < stations.size(); i++) {
        printf("  %u  %-20s  %s\n", (unsigned)(i + 1), stations[i].name.c_str(), stations[i].url.c_str());
    }
}

static void Print_Status() {
    static const char* const STATES[] = {"stopped", "connecting", "playing", "failed"};
    const RadioStatus status = Radio_Status();
    printf("Radio: %s, station %u, %s\n", STATES[status.state], (unsigned)(status.station + 1), status.name.c_str());
    if (!status.sent_name.empty()) {
        printf("  It calls itself: %s\n", status.sent_name.c_str());
    }
    if (!status.title.empty()) {
        printf("  Song: %s\n", status.title.c_str());
    }
}

bool RadioCommands_Handle(const std::string& line) {
    if (line != "radio" && line.rfind("radio ", 0) != 0) {
        return false;
    }
    if (line == "radio list") {
        Print_List();
    } else if (line.rfind("radio play ", 0) == 0) {
        const long number = std::strtol(line.c_str() + 11, nullptr, 10);
        if (number < 1 || static_cast<size_t>(number) > Radio_Stations().size()) {
            printf("There is no such station, see radio list\n");
        } else {
            Radio_Play(static_cast<size_t>(number - 1));
        }
    } else if (line == "radio next") {
        Radio_Next();
    } else if (line == "radio previous") {
        Radio_Previous();
    } else if (line == "radio stop") {
        Radio_Stop();
    } else if (line == "radio status") {
        Print_Status();
    } else {
        printf("radio list           List the stations\n"
               "radio play <number>  Play a station\n"
               "radio next           Play the next one\n"
               "radio previous       Play the one before\n"
               "radio stop           Stop\n"
               "radio status         What plays now\n");
    }
    return true;
}
