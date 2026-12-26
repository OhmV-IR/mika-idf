/**
 * What concerns the whole device: how full its storage is, and the factory reset.
 *
 * Both are asked for with events, and answered with events and messages. See EVENT_MEASURE_STORAGE and
 * EVENT_FACTORY_RESET in Events.h.
 */
#pragma once

// Start it after Settings and Storage.
bool System_Start();
