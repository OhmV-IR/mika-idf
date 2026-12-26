#include "TodoService.h"

#include <chrono>
#include <cstdio>
#include <mutex>

#include "ClockService.h"
#include "Events.h"
#include "Messages.h"
#include "Services.h"
#include "Storage.h"
#include "TodoList.h"

using std::chrono::seconds;
using std::chrono::steady_clock;

static constexpr const char* FILE_NAME = "todo.txt";
static constexpr seconds RETRY_DELAY(60);  // After a save failed

// Held while using anything below. Never held while reading or writing flash, so the UI task never waits for that
static std::mutex s_mutex;
static TodoList s_list;
static bool s_unsaved = false;
static bool s_can_save = false;  // Not until the file was read, so that nothing is written over a list that is there

static seconds Up() {
    return std::chrono::duration_cast<seconds>(steady_clock::now().time_since_epoch());
}

static void Publish() {
    Events_Publish({EVENT_TODO, {}});
}

// Clears the ticks if a new day has started. Called with s_mutex held. True if there is something new to save
static bool Check_Date() {
    time_t utc = 0;
    if (!Clock_Now(&utc)) {
        return false;
    }
    const struct tm local = Clock_ToLocal(utc);
    const std::chrono::year_month_day date(std::chrono::year(local.tm_year + 1900),
                                           std::chrono::month((unsigned)local.tm_mon + 1),
                                           std::chrono::day((unsigned)local.tm_mday));
    const seconds since_midnight(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
    bool cleared = false;
    const bool changed = s_list.SetToday(TodoList::Day(date), since_midnight, Up(), &cleared);
    s_unsaved = s_unsaved || changed;
    if (cleared) {
        printf("To-do: a new day, so the ticks are cleared\n");
    }
    return changed;
}

// A change that the user asked for. The date is checked first, so that a tick at midnight goes to the new day
template <typename Change>
static bool Apply(Change change) {
    bool new_day = false;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        new_day = Check_Date();
        changed = change(s_list);
        s_unsaved = s_unsaved || changed;
    }
    if (new_day || changed) {
        Publish();  // Wakes the to-do task, which saves
    }
    return changed;
}

std::vector<Todo> Todo_Get() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_list.Items();
}

bool Todo_Add(const std::string& text) {
    return Apply([&text](TodoList& list) { return list.Add(text); });
}

void Todo_Edit(uint32_t id, const std::string& text) {
    Apply([id, &text](TodoList& list) { return list.Edit(id, text); });
}

void Todo_SetTicked(uint32_t id, bool ticked) {
    Apply([id, ticked](TodoList& list) { return list.SetTicked(id, ticked, Up()); });
}

std::vector<std::chrono::sys_days> Todo_FinishedDays() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_list.FinishedDays();
}

// ---- The to-do task ----

static void Load() {
    std::string contents;
    const StorageLoadResult result = Storage_Load(FILE_NAME, &contents);
    bool usable = result == STORAGE_NO_FILE;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        // What was saved replaces the list, also an item that was added in the fraction of a second since the start
        if (result == STORAGE_LOADED) {
            usable = s_list.Parse(contents);
        }
        s_can_save = usable;
    }
    if (!usable) {
        printf("To-do: the saved list cannot be read, so it is left as it is and changes are not saved\n");
        Message_Show("To-do list not loaded", "It is kept as it was. Changes made now will be gone after a restart.");
    }
}

// Saves what changed since the last save. False if that failed, and then it can be tried again
static bool Save() {
    static bool told = false;  // That saving fails, until it works again. A message wakes the screen
    std::string contents;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_unsaved || !s_can_save) {
            return true;
        }
        contents = s_list.Format();
        s_unsaved = false;  // A change from now on is saved next time
    }
    if (Storage_Save(FILE_NAME, contents)) {
        told = false;
        return true;
    }
    if (!told) {
        Message_Show("To-do list not saved", "Your last change may be gone after a restart.");
        told = true;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    s_unsaved = true;
    return false;
}

static EventInbox s_inbox("To-do", {EVENT_CLOCK, EVENT_TODO});

static void Todo_Run() {
    Load();
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        Check_Date();
    }
    Publish();
    steady_clock::time_point retry_at = {};
    while (true) {
        // The clock sends an event every second once the time is known, which is when a new day can start
        Event event = {};
        const bool changed = s_inbox.Receive(&event, 1000) && event.type == EVENT_TODO;
        bool new_day = false;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            new_day = Check_Date();
        }
        if (new_day) {
            Publish();
        }
        // A change is saved at once, also while a failed save waits to be tried again
        if ((changed || steady_clock::now() >= retry_at) && !Save()) {
            retry_at = steady_clock::now() + RETRY_DELAY;
        }
    }
}

bool Todo_Start() {
    // Saving needs more stack than usual, see Storage.h
    return Service_StartTask("To-do", Todo_Run, 8192);
}
