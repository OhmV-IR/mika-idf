// The radio's station list for the tests of the upload page, without the radio. A new address can be saved once a test of
// it says that it plays: the second time that the result is asked for, unless "bad" is in the address.
#include "RadioService.h"

#include <algorithm>

static std::vector<RadioStation> s_stations = {{"One", "http://one/"}};
static std::vector<std::string> s_tested;
static std::string s_url;
static uint32_t s_test = 0;
static int s_asked = 0;

std::vector<RadioStation> Radio_Stations() {
    return s_stations;
}

uint32_t Radio_Test(const std::string& url) {
    s_url = url;
    s_asked = 0;
    return ++s_test;
}

RadioTest Radio_TestResult(uint32_t test) {
    if (test != s_test) {
        return RADIO_TEST_INTERRUPTED;
    }
    if (++s_asked < 2) {
        return RADIO_TEST_RUNNING;
    }
    if (s_url.find("bad") != std::string::npos) {
        return RADIO_TEST_NO_SOUND;
    }
    s_tested.push_back(s_url);
    return RADIO_TEST_PLAYS;
}

RadioSave Radio_SaveStations(const std::vector<RadioStation>& stations) {
    for (const RadioStation& station : stations) {
        const bool saved = std::any_of(s_stations.begin(), s_stations.end(),
                                       [&](const RadioStation& old) { return old.url == station.url; });
        if (!saved && std::find(s_tested.begin(), s_tested.end(), station.url) == s_tested.end()) {
            return RADIO_SAVE_UNTESTED;
        }
    }
    s_stations = stations;
    return RADIO_SAVED;
}
