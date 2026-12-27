/**
 * The mood check-in: decides when the device asks "How is your day going", and remembers that it did. "Mood" in
 * docs/feature-design.md has the rules, and MoodLog.h how they are kept.
 *
 * It asks once a day, the first time the screen wakes after 18:00 local time. UiTask.cpp calls Mood_Ask at each wake, and
 * opens MoodAskedScreen if that returns true.
 *
 * What it remembers is in mood.txt, see Storage.h, so it survives restarts and `idf.py flash`. EVENT_MOOD tells that it
 * changed.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once

bool Mood_Start();

// The screen woke. True if the question must open now, and then today counts as asked. `ui_busy`: the user is typing, or a
// message, the low battery screen or a relax session is open. The service itself knows of ringing and uploads, SETTING_ASK_MOOD and the
// time. When it is false, nothing is remembered, so the next wake can ask.
bool Mood_Ask(bool ui_busy);

// The user put off the question that Mood_Ask opened. Skips the day it was asked, also if it is after midnight by now
void Mood_Skip();

// If any day has a mood, so that there is something to see in the chart. None has until ticket 1256 saves them
bool Mood_HasHistory();
