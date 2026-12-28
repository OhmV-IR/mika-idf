// Shows on the screens what the Bluetooth service says about headphones, and carries out what those screens ask, see
// ui_events.h. Runs on the UI task.
#pragma once

#include "Events.h"

// For every EVENT_BLUETOOTH, and when a screen opens
void HeadphonesList_Show(const BluetoothStatus& bluetooth);

// For every EVENT_ANSWER
void HeadphonesList_Answer(const MessageAnswer& answer);
