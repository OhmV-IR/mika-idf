/**
 * Alarms and the countdown timer: decides when to ring, and rings, whatever screen is open.
 *
 *   if (Alarm_Add(7, 30, 0) == ALARM_NO_TIME) { ... }  // Once, at 7:30. See Alarm in AlarmLogic.h for repeat days
 *   Timer_Start(5 * 60);
 *   ...
 *   case EVENT_ALARM:  // event.alarm says what rings. Also sent when Alarm_List changes
 *   case EVENT_TIMER:  // event.timer has the state and the seconds left
 *   ...
 *   Ringing_Stop();  // Or Ringing_Snooze, when the user says so
 *
 * A screen that opens gets the current values with Alarm_List and Timer_Status, or Events_Latest.
 *
 * While something rings, the service plays its sound (AlarmSound.h), wakes the screen and keeps it on, and pauses the
 * music or the radio, which it starts again afterwards. It stops by itself after ALARM_RINGS_FOR, and snoozed alarms ring
 * again after ALARM_SNOOZE_FOR, see AlarmLogic.h. RingingScreen shows it (see Update_Ringing in UiTask.cpp), and any press of the device button calls
 * Ringing_Snooze, which snoozes an alarm and stops the timer.
 *
 * Alarms are kept over restarts and need the time of day, see ClockService.h. One whose time passed while the device was
 * off is reported with a message, not rung. The timer needs no time of day, is not affected by clock changes and is lost
 * at a restart, as is a snooze.
 *
 * Firmware with only one of the two, alarms and the timer, never has the other: without alarms, those that older firmware
 * saved neither ring nor change.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "AlarmLogic.h"
#include "Events.h"

bool Alarm_Start();

// In the order that they were added
std::vector<Alarm> Alarm_List();

// The hour is 0 to 23. A new or changed alarm is on
AlarmResult Alarm_Add(int hour, int minute, uint8_t days);
AlarmResult Alarm_Change(uint32_t id, int hour, int minute, uint8_t days);
// Turning one off also ends its ringing and snooze
AlarmResult Alarm_Turn(uint32_t id, bool on);
AlarmResult Alarm_Delete(uint32_t id);

// How long until the next alarm rings, also a snoozed one. False if none is on or the time is unknown
bool Alarm_Next(uint32_t* seconds);

// Such as "7:05 AM", or "7:05" with the 24 hour display
std::string Alarm_TimeText(int hour, int minute);

// From 1 second to 24 hours, and false outside that. Replaces the timer there was
bool Timer_Start(uint32_t seconds);

// Sleep timers, which are the same timer with another end: see TimerEnd. They fade the music or the radio out over their
// last seconds (SLEEP_FADE_FOR), stop it, and leave the volume as it was. They do not ring, but alarms do, as loud as ever.
// The first is for a time, as Timer_Start. The second is for the end of the song that plays, whichever that is by then:
// false if no song plays. That one follows the song, so it cannot be paused, and it ends if the radio is played instead
bool SleepTimer_Start(uint32_t seconds);
bool SleepTimer_StartForSong();

void Timer_Pause();
void Timer_Resume();
void Timer_Cancel();  // Also ends the offer to start one that rang again, which is TIMER_FINISHED
// `left`, if given, gets what is left more precisely than whole seconds
TimerEvent Timer_Status(std::chrono::milliseconds* left = nullptr);

void Ringing_Stop();    // All that rings
void Ringing_Snooze();  // Ringing alarms come back later. A ringing timer just stops
