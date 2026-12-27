/**
 * What RadioStationsScreen shows, gathered from the radio. StationList.cpp also plays and removes stations when the
 * screen asks for it, see ui_event_radio_play in main/ui/ui_events.h. For the UI task only.
 */
#pragma once
#include "Events.h"

// Fills in RadioStationsScreen. Call it after EVENT_RADIO and EVENT_WIFI, and when a screen opens. Does nothing while the
// screen is closed.
void StationList_Show();

// Call it for every EVENT_ANSWER. Removes the station if this is a yes to the question about that.
void StationList_Answer(const MessageAnswer& answer);
