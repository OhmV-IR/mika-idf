#include "MoodService.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>

#include "ClockService.h"
#include "Events.h"
#include "LocalDay.h"
#include "Messages.h"
#include "MoodLog.h"
#include "Services.h"
#include "Settings.h"
#include "Storage.h"

static constexpr const char* FILE_NAME = "mood.txt";
static constexpr uint32_t RETRY_DELAY_MS = 60 * 1000;  // After a save failed

// Held while using anything below. Never held while reading or writing flash, so the UI task never waits for that
static std::mutex s_mutex;
static MoodLog s_log;
static bool s_loaded = false;    // Until then nobody knows if today was asked, so it does not ask
static bool s_can_save = false;  // Not if the file could not be read, so that nothing is written over what is there
static bool s_unsaved = false;
static bool s_unsaved_mood = false;  // Among that is something that the user chose

static void Publish() {
    Events_Publish({EVENT_MOOD, {}});
}

static std::optional<MoodLog::Now> Now() {
    time_t utc = 0;
    if (!Clock_Now(&utc)) {
        return std::nullopt;
    }
    const struct tm local = Clock_ToLocal(utc);
    return MoodLog::Now{LocalDay_Of(local), local.tm_hour};
}

// Something rings, or uploads are on. Between two files too: the user needs the PIN on the screen
static bool Is_Busy() {
    Event event;
    if (Events_Latest(EVENT_ALARM, &event) && (event.alarm.alarm || event.alarm.timer)) {
        return true;
    }
    return Events_Latest(EVENT_UPLOAD, &event) &&
           (event.upload.state == UPLOAD_STARTING || event.upload.state == UPLOAD_ON);
}

// Changes the log, and has the mood task save it. `change` returns if there is something new to save
template <typename Change>
static bool Apply(Change change) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_loaded || !change(s_log)) {
            return false;
        }
        s_unsaved = true;
    }
    Publish();  // Wakes the mood task, which saves
    return true;
}

bool Mood_Ask(bool ui_busy) {
    if (!SETTING_ASK_MOOD.Get()) {
        return false;
    }
    const bool busy = ui_busy || Is_Busy();
    const std::optional<MoodLog::Now> now = Now();
    return Apply([&](MoodLog& log) { return log.Ask(now, busy); });
}

void Mood_Skip() {
    const std::optional<MoodLog::Now> now = Now();
    Apply([&](MoodLog& log) { return log.Skip(now); });
}

bool Mood_Choose(Mood mood) {
    const std::optional<MoodLog::Now> now = Now();
    if (!now) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_loaded) {
            return false;
        }
        if (!s_log.Choose(now->day, mood)) {
            return true;  // It has this mood already
        }
        s_unsaved = true;
        s_unsaved_mood = true;
    }
    Publish();
    return true;
}

std::optional<Mood> Mood_Today() {
    const std::optional<MoodLog::Now> now = Now();
    std::lock_guard<std::mutex> lock(s_mutex);
    return now ? s_log.Of(now->day) : std::nullopt;
}

std::vector<MoodDay> Mood_Days() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_log.Days();
}

bool Mood_HasHistory() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return !s_log.Days().empty();
}

std::optional<MoodWeek> Mood_Week(int weeks_ago) {
    const std::optional<MoodLog::Now> now = Now();
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_log.Week(now ? std::optional<MoodLog::Day>(now->day) : std::nullopt, weeks_ago);
}

void Mood_Clear() {
    Apply([](MoodLog& log) {
        // A file that could not be read is one that the user wants to be rid of too
        const bool any = log.Clear() || !s_can_save;
        s_can_save = true;
        s_unsaved_mood = s_unsaved_mood || any;
        return any;
    });
}

// ---- The mood task ----

static void Load() {
    std::string contents;
    const StorageLoadResult result = Storage_Load(FILE_NAME, &contents);
    bool usable = result == STORAGE_NO_FILE;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        usable = usable || (result == STORAGE_LOADED && s_log.Parse(contents));
        s_can_save = usable;
        s_loaded = true;
    }
    if (!usable) {
        printf("Mood: the saved file cannot be read, so it is left as it is and nothing is saved\n");
        Message_Show("Moods not loaded", "They are kept as they were. A mood chosen now will be gone after a restart.");
    }
}

// Saves what changed since the last save. False if that failed, and then it can be tried again
static bool Save() {
    static bool told = false;  // That saving fails, until it works again. A message wakes the screen
    std::string contents;
    bool chosen = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_unsaved || !s_can_save) {
            return true;
        }
        contents = s_log.Format();
        chosen = s_unsaved_mood;
        s_unsaved = false;  // A change from now on is saved next time
        s_unsaved_mood = false;
    }
    if (Storage_Save(FILE_NAME, contents)) {
        told = false;
        return true;
    }
    printf("Mood: not saved, so it is tried again\n");
    if (chosen && !told) {  // Not for which day was asked, which nobody misses
        Message_Show("Mood not saved", "Your last change may be gone after a restart.");
        told = true;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    s_unsaved = true;
    s_unsaved_mood = s_unsaved_mood || chosen;
    return false;
}

static EventInbox s_inbox("Mood", {EVENT_MOOD});

static void Mood_Run() {
    Load();
    Publish();
    while (true) {
        const bool saved = Save();
        Event event;
        s_inbox.Receive(&event, saved ? EVENT_WAIT_FOREVER : RETRY_DELAY_MS);
    }
}

bool Mood_Start() {
    // Saving needs more stack than usual, see Storage.h
    return Service_StartTask("Mood", Mood_Run, 8192);
}
