// The part of PowerService that uses the board. For PowerService.cpp only. tests/power_tests.cpp has its own version,
// which plays back voltages.
#pragma once
#include <cstdint>

void PowerBoard_Init();
float PowerBoard_BatteryVolts();  // One sample

// The button ended a deep sleep. Only a shutdown for a low battery puts the device into one
bool PowerBoard_WokeByButton();

void PowerBoard_CloseSdCard();

// Turns everything off that it can, and sleeps until the button (BOOT) is pressed, which restarts the device. Never
// returns. It waits for the button to be let go first, or that press would wake it at once. If the button still reads
// low after some seconds, it sleeps all the same, and then the button does not wake it.
[[noreturn]] void PowerBoard_DeepSleep();

void PowerBoard_Wait(uint32_t ms);
