/**
 * What concerns the whole device: how full its storage is, and the factory reset.
 *
 * Both are asked for with events, and answered with events and messages. See EVENT_MEASURE_STORAGE and
 * EVENT_FACTORY_RESET in Events.h.
 */
#pragma once

// Start it after Settings and Storage.
bool System_Start();

// For a shutdown, before the SD card is closed: the card is not measured any more until the restart. Returns at once.
void System_LeaveCard();
bool System_HasLeftCard();  // True once no measurement of it is going on. Also if System_Start was not called
