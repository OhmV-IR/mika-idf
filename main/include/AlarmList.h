/**
 * What AlarmListScreen shows. AlarmList.cpp also carries out what the screen asks for with the ui_event_alarm functions of
 * main/ui/ui_events.h. For the UI task only.
 */
#pragma once
#include "Events.h"

// Shows the alarms and how long until the next one. Call it when either may have changed. Does nothing while the screen
// is closed.
void AlarmList_Show();

// Deletes the alarm after a yes. Leaves the answers to other questions alone.
void AlarmList_Answer(const MessageAnswer& answer);
