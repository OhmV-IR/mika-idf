/**
 * The battery: publishes EVENT_BATTERY, warns at 20% and 10% with EVENT_LOW_BATTERY, and before the battery runs out
 * saves the settings, stops the sound and everything else that uses the SD card, closes the card and puts the device
 * into deep sleep. BatteryGuard.h says when. The button wakes it.
 *
 * Deep sleep still uses a little power. The slide switch is the only true off.
 */
#pragma once

// Call it on the UI task, after Settings, Ui and Display, and before the services that use much power: if the battery
// is too low to run, it says so on the screen, goes back to sleep and does not return.
bool Power_Start();
