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
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 * They do nothing until the station list is loaded, which is a moment after Radio_Start.
 */
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "Events.h"
#include "RadioStations.h"

bool Radio_Start();

std::vector<RadioStation> Radio_Stations();

// Plays this station of Radio_Stations. Does nothing if there is no such station.
void Radio_Play(size_t station);

// The station after or before the one that was played last, and around from one end of the list to the other
void Radio_Next();
void Radio_Previous();

void Radio_Stop();

struct RadioStatus {
    RadioState state;
    RadioFailure failure;  // Only if the state is RADIO_FAILED
    size_t station;        // The one that was played last
    std::string name;      // As saved in the list
    std::string sent_name;  // What the station calls itself. Empty until it says, and many never do
    std::string title;      // The current song. The same: empty if not sent
};

RadioStatus Radio_Status();
