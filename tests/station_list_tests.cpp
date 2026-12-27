// Tests what the radio stations screen is filled with, and playing and removing stations from it, with a pretend radio,
// message and screen. The real screen is tested by tools/ui_check/sim/tests.c. See CMakeLists.txt for how to run them.
#include "Events.h"
#include "Messages.h"
#include "RadioService.h"
#include "StationList.h"
#include "ui.h"

#include <cstdio>
#include <string>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The radio ----

static const RadioStation SALAD = {"Groove Salad", "http://salad"};
static const RadioStation PARADISE = {"Radio Paradise", "http://paradise"};
static const RadioStation JAZZ = {"Swiss Jazz", "http://jazz"};

static std::vector<RadioStation> s_stations;
static RadioStatus s_status;
static bool s_wifi = true;
static std::vector<size_t> s_plays;
static std::vector<RadioStation> s_removed;

// Radio_Stations is not here, because it copies the list to internal memory
void Radio_EachStation(const std::function<void(const RadioStation&)>& read) {
    for (const RadioStation& station : s_stations) {
        read(station);
    }
}
RadioStatus Radio_Status() { return s_status; }
bool Radio_HasWifi() { return s_wifi; }
void Radio_Play(size_t station) { s_plays.push_back(station); }
void Radio_RemoveStation(const RadioStation& station) { s_removed.push_back(station); }

// ---- Messages ----

static uint32_t s_questions = 40;
static std::string s_title, s_text, s_confirm;

uint32_t Message_Ask(const char* title, const char* text, const char* confirm, const char*) {
    s_title = title;
    s_text = text;
    s_confirm = confirm;
    return ++s_questions;
}

// ---- The screen ----

const ui_screen_t ui_RadioStationsScreen = {"RadioStationsScreen"};
static bool s_open = true;
static int s_sets;
static std::vector<std::string> s_shown;
static bool s_shown_wifi, s_connecting;
static int s_playing;

bool ui_is_open(const ui_screen_t* screen) { return screen == &ui_RadioStationsScreen && s_open; }

void ui_RadioStationsScreen_set(const char* const* names, int count, bool wifi) {
    s_sets++;
    s_shown.assign(names, names + count);
    s_shown_wifi = wifi;
}

void ui_RadioStationsScreen_set_playing(int station, bool connecting) {
    s_playing = station;
    s_connecting = connecting;
}

// ---- Tests ----

static void Nothing_shows_until_the_list_is_loaded() {
    StationList_Show();
    CHECK(s_sets == 0);  // Or it would say for a moment that there are no stations
    CHECK(!ui_event_radio_play(0));
    ui_event_radio_remove(0);
    CHECK(s_plays.empty() && s_title.empty());
}

static void The_list_follows_the_radio() {
    Events_Publish({EVENT_RADIO, {}});
    s_stations = {SALAD, PARADISE, JAZZ};
    StationList_Show();
    CHECK((s_shown == std::vector<std::string>{"Groove Salad", "Radio Paradise", "Swiss Jazz"}) && s_shown_wifi);
    CHECK(s_playing == -1);

    s_status.station = 1;
    s_status.state = RADIO_CONNECTING;
    StationList_Show();
    CHECK(s_playing == 1 && s_connecting);
    s_status.state = RADIO_PLAYING;
    StationList_Show();
    CHECK(s_playing == 1 && !s_connecting);
    s_status.state = RADIO_FAILED;
    StationList_Show();
    CHECK(s_playing == -1);

    s_wifi = false;
    StationList_Show();
    CHECK(!s_shown_wifi);
    s_wifi = true;

    s_open = false;
    const int sets = s_sets;
    StationList_Show();
    CHECK(s_sets == sets && !ui_event_radio_play(0));
    s_open = true;
    s_stations.clear();
    StationList_Show();
    CHECK(s_shown.empty() && s_sets == sets + 1);
}

static void What_was_tapped_plays_also_after_the_list_changed() {
    s_stations = {SALAD, PARADISE, JAZZ};
    StationList_Show();
    CHECK(ui_event_radio_play(2) && s_plays == std::vector<size_t>{2});
    CHECK(!ui_event_radio_play(3) && !ui_event_radio_play(-1));

    // The upload page changed the list, and the screen has not heard of it
    s_stations = {JAZZ, SALAD};
    CHECK(ui_event_radio_play(2) && s_plays == (std::vector<size_t>{2, 0}));
    CHECK(!ui_event_radio_play(1) && s_plays.size() == 2);

    // Two with one name, and one that is in the list twice
    const RadioStation other = {SALAD.name, "http://other"};
    s_stations = {SALAD, other, other};
    StationList_Show();
    CHECK(ui_event_radio_play(1) && ui_event_radio_play(2) && s_plays == (std::vector<size_t>{2, 0, 1, 1}));
}

static void A_station_is_removed_only_after_a_yes() {
    s_stations = {SALAD, PARADISE, JAZZ};
    StationList_Show();
    for (const bool yes : {false, true}) {
        ui_event_radio_remove(1);
        CHECK(s_title == "Remove station?" && s_text == "I will remove Radio Paradise from your stations.");
        CHECK(s_confirm == "Remove" && s_removed.empty());
        StationList_Answer({s_questions - 1, true});  // Somebody else's
        CHECK(s_removed.empty());
        s_stations = {PARADISE, SALAD};  // Meanwhile it moved
        StationList_Show();
        StationList_Answer({s_questions, yes});
        CHECK(s_removed == (yes ? std::vector<RadioStation>{PARADISE} : std::vector<RadioStation>{}));
        s_stations = {SALAD, PARADISE, JAZZ};
        StationList_Show();
    }
    StationList_Answer({s_questions, true});  // One answer is all there is
    CHECK(s_removed.size() == 1);

    // The longest name there can be is in the question
    const std::string longest(LONGEST_STATION_NAME, 'x');
    s_stations = {{longest, "http://x"}};
    StationList_Show();
    ui_event_radio_remove(0);
    CHECK(s_text == "I will remove " + longest + " from your stations.");
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Nothing_shows_until_the_list_is_loaded);
    RUN(The_list_follows_the_radio);
    RUN(What_was_tapped_plays_also_after_the_list_changed);
    RUN(A_station_is_removed_only_after_a_yes);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
