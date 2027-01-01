/**
 * Web radio: plays saved stations over Wi-Fi, reconnects after a dropout, and gives up with a message after a few tries.
 *
 *   Radio_Play(0);  // The first of Radio_Stations. Or Radio_Next, Radio_Previous and Radio_Stop
 *   ...
 *   case EVENT_RADIO: {  // event.radio has the state and the station
 *       const RadioStatus radio = Radio_Status();  // And this also the names and the song
 *
 * The radio is a sound like any other, see AudioService.h: starting it stops what else plays, and playing something else,
 * or Audio_Stop, stops the radio. It then stays stopped.
 *
 * The upload page changes the list, with Radio_Test and Radio_SaveStations. After a change, EVENT_RADIO comes and
 * Radio_Stations has the new list. The list can be empty.
 *
 * All functions are safe from any task, but not from an interrupt or the constructor of a global variable. All are quick
 * except Radio_SaveStations. They do nothing until the station list is loaded, which is a moment after Radio_Start.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Events.h"
#include "RadioStations.h"

struct RadioStatus {
    RadioState state;
    RadioFailure failure;  // Only if the state is RADIO_FAILED
    size_t station;        // The one that was played last
    std::string name;      // As saved in the list
    std::string sent_name;  // What the station calls itself. Empty until it says, and many never do
    std::string title;      // The current song. The same: empty if not sent
};

#if CONFIG_MIKA_RADIO
bool Radio_Start();

RadioStatus Radio_Status();

std::vector<RadioStation> Radio_Stations();

// Calls this for each of them, in their order, without a copy of the list, which takes up to about 10 KB of internal
// memory. It must be quick and call nothing of the radio.
void Radio_EachStation(const std::function<void(const RadioStation&)>& read);

// Plays this station of Radio_Stations. Does nothing if there is no such station.
void Radio_Play(size_t station);

// The station after or before the one that was played last, and around from one end of the list to the other
void Radio_Next();
void Radio_Previous();

void Radio_Stop();

// There is a network that a station can be played over
bool Radio_HasWifi();

// ---- Changing the list ----

enum RadioTest : uint8_t {
    RADIO_TEST_RUNNING,
    RADIO_TEST_PLAYS,        // Sound came from the address, which can now be saved
    RADIO_TEST_NO_SOUND,     // It cannot be played, or not now
    RADIO_TEST_NO_WIFI,
    RADIO_TEST_INTERRUPTED,  // Something else was played or tested meanwhile
    RADIO_TEST_NOT_READY,    // The list is not loaded
};

// Finds out whether the radio can play this address, by playing it without letting it be heard. Takes up to 20 seconds.
// It stops what the speaker plays, and a station that played goes on a few seconds afterwards. Returns the number of the
// test, for Radio_TestResult.
uint32_t Radio_Test(const std::string& url);

// RADIO_TEST_INTERRUPTED if another test was started since
RadioTest Radio_TestResult(uint32_t test);

enum RadioSave : uint8_t {
    RADIO_SAVED,
    RADIO_SAVE_INVALID,   // See RadioStations_Problem, or more than MOST_RADIO_STATIONS
    RADIO_SAVE_UNTESTED,  // An address that is not in the list has not passed Radio_Test since the start
    RADIO_SAVE_FAILED,    // The list is not loaded, or could not be written. The old one stays
};

// Replaces the list: to add, change, reorder and remove stations. A station that plays goes on if it is still in the
// list, under its name or a new one, or if it is the only one that changed, and otherwise stops. With a new address it
// connects again. Returns once the list is stored, which takes a moment, so do not call it from the UI task.
RadioSave Radio_SaveStations(const std::vector<RadioStation>& stations);

// Removes this station, if it is still in the list. The same as saving the list without it, but it returns at once: the
// list changes a moment later. If that fails, the user is told, and the station stays.
void Radio_RemoveStation(const RadioStation& station);

#else  // Without the radio, it is never on

inline RadioStatus Radio_Status() {
    return {};
}

inline void Radio_Play(size_t) {}
inline void Radio_Next() {}
inline void Radio_Previous() {}
inline void Radio_Stop() {}
#endif
