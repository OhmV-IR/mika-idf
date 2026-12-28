/**
 * The next event of an online calendar, for CalendarScreen and the clock. "Calendar" in docs/feature-design.md has the
 * rules.
 *
 * The calendar is read by its private link, such as the "secret address in iCal format" of Google Calendar or a published
 * ICS link of Outlook, so there is no account on the device. Whoever has that link can read the calendar. So it leaves this
 * service only for the calendar's own server, over HTTPS, and nothing here gives it back.
 *
 * While there is internet, the calendar is read every half hour, by a task that gives way to all others. Without internet
 * nothing happens: the events stay, for a day. They are not kept over a restart, only the link is.
 *
 * Nothing is published. What shows this asks now and then, because the time goes on.
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>

#include "CalendarReader.h"

bool Calendar_Start();

enum CalendarState : uint8_t {
    CALENDAR_NOT_SET_UP,  // There is no link
    CALENDAR_LOADING,     // It is being read for the first time
    CALENDAR_READY,       // The events are known, and can be old
    CALENDAR_NO_WIFI,     // They are not, and there is no internet
    CALENDAR_BAD_LINK,    // The server does not know the link, or what it gives is no calendar. It is asked again
    CALENDAR_NO_ANSWER,   // The server did not answer. It is asked again
};

// What to show now
enum CalendarShow : uint8_t {
    CALENDAR_NEXT,           // The next one that starts today
    CALENDAR_NOW,            // One that has begun and has a time to end
    CALENDAR_WHOLE_DAY,      // One for the whole day, once no other is left today
    CALENDAR_NOTHING_TODAY,  // Nothing is left today
};

struct CalendarInfo {
    CalendarState state;
    bool connected;  // To the internet
    // The rest only if it is CALENDAR_READY
    uint32_t age_minutes;
    bool late;  // It should have been read again by now
    CalendarShow show;
    time_t now;
    CalendarEvent event;  // Not with CALENDAR_NOTHING_TODAY
    bool has_then;
    CalendarEvent then;   // After CALENDAR_NOW the next one today, and with CALENDAR_NOTHING_TODAY the next one at all
    int whole_days;       // How many events for the whole day today has
};
CalendarInfo Calendar_Get();

// The user looks at the calendar, until this is called with false. It is read at once if the last try failed, and tried
// again more often.
void Calendar_Watch(bool watching);

// Takes the place of the link there was. It can be as the user copied it. Returns nullptr, or what is wrong with it as a
// text to show, and then nothing changes.
const char* Calendar_SetLink(std::string_view link);
void Calendar_RemoveLink();  // And forgets the events

// The server of the link, such as calendar.google.com, which says nothing about whose calendar it is. Empty without a link
std::string Calendar_Host();
