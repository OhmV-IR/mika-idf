#include "MailboxService.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>

#include "ClockService.h"
#include "Events.h"
#include "Mailbox.h"
#include "Services.h"
#include "Settings.h"
#include "Storage.h"
#include "TodoService.h"
#include "TodoStreak.h"

using std::chrono::seconds;
using std::chrono::steady_clock;

static constexpr const char* FILE_NAME = "mailbox.txt";
static constexpr seconds RETRY_DELAY(60);  // After a save failed

// Held while using anything below. Never held while reading or writing flash, so the UI task never waits for that
static std::mutex s_mutex;
static Mailbox s_mailbox;
static bool s_unsaved = false;
static bool s_can_save = false;  // Not until the file was read, so that nothing is written over messages that are there

static void Publish() {
    Events_Publish({EVENT_MAILBOX, {}});
}

// Without a to-do list, none was ever finished, so no message is about it
static std::vector<std::chrono::sys_days> Finished_Days() {
#if CONFIG_MIKA_TODO
    return Todo_FinishedDays();
#else
    return {};
#endif
}

// Empty while the time is unknown
static std::optional<Mailbox::LocalTime> Local_Now() {
    time_t utc = 0;
    if (!Clock_Now(&utc)) {
        return std::nullopt;
    }
    const struct tm local = Clock_ToLocal(utc);
    const std::chrono::year_month_day date(std::chrono::year(local.tm_year + 1900),
                                           std::chrono::month((unsigned)local.tm_mon + 1),
                                           std::chrono::day((unsigned)local.tm_mday));
    return Mailbox::Day(date) + seconds(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
}

std::vector<MailboxItem> Mailbox_Get() {
    const bool hour_24 = SETTING_HOUR_24.Get();
    std::vector<MailboxItem> items;
    std::lock_guard<std::mutex> lock(s_mutex);
    const std::vector<Mail>& mails = s_mailbox.Mails();
    items.reserve(mails.size());
    for (auto mail = mails.rbegin(); mail != mails.rend(); mail++) {
        const bool colours = COLOURS_EARNED && mail->kind == MailKind::COLOURS;
        items.push_back({mail->id, Mailbox_Text(*mail, hour_24), mail->unread, colours});
    }
    return items;
}

int Mailbox_Unread() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_mailbox.Unread();
}

void Mailbox_MarkRead() {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_mailbox.MarkRead()) {
            return;
        }
        s_unsaved = true;
    }
    Publish();  // Wakes the mailbox task, which saves
}

int Mailbox_TodoStreak() {
#if CONFIG_MIKA_TODO
    const std::vector<std::chrono::sys_days> finished = Todo_FinishedDays();
    if (finished.empty()) {
        return 0;
    }
    const std::optional<Mailbox::LocalTime> now = Local_Now();
    return TodoStreak_Until(finished, now ? std::chrono::floor<std::chrono::days>(*now) : finished.back());
#else
    return 0;
#endif
}

bool Mailbox_ColoursUnlocked() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_mailbox.ColoursUnlocked();
}

// ---- The mailbox task ----

static void Load() {
    std::string contents;
    const StorageLoadResult result = Storage_Load(FILE_NAME, &contents);
    bool usable = result == STORAGE_NO_FILE;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (result == STORAGE_LOADED) {
            usable = s_mailbox.Parse(contents);
        }
        s_can_save = usable;
    }
    if (!usable) {
        // Nothing to bother the user with: new messages still come, and are gone after a restart
        printf("Mailbox: the saved messages cannot be read, so they are left as they are and new ones are not saved\n");
    }
}

// Leaves the messages whose moment has come
static void Look() {
    const std::vector<std::chrono::sys_days> finished = Finished_Days();
    const std::optional<Mailbox::LocalTime> now = Local_Now();
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_mailbox.Update(now, finished, SETTING_MESSAGES.Get(), SETTING_BEDTIME.Get())) {
            return;
        }
        s_unsaved = true;
    }
    Publish();
}

// Saves what changed since the last save. False if that failed, and then it can be tried again
static bool Save() {
    std::string contents;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_unsaved || !s_can_save) {
            return true;
        }
        contents = s_mailbox.Format();
        s_unsaved = false;  // A change from now on is saved next time
    }
    if (Storage_Save(FILE_NAME, contents)) {
        return true;
    }
    printf("Mailbox: saving failed, trying again in %d s\n", (int)RETRY_DELAY.count());
    std::lock_guard<std::mutex> lock(s_mutex);
    s_unsaved = true;
    return false;
}

// The clock tells of every minute, which is when a message can be due
static EventInbox s_inbox("Mailbox", {EVENT_CLOCK_CHANGE, EVENT_MAILBOX, EVENT_TODO});

static void Mailbox_Run() {
    Load();
    Publish();
    steady_clock::time_point retry_at = {};
    while (true) {
        Look();
        if (steady_clock::now() >= retry_at && !Save()) {
            retry_at = steady_clock::now() + RETRY_DELAY;
        }
        Event event = {};
        s_inbox.Receive(&event, 10000);
    }
}

bool Mailbox_Start() {
    return Service_StartTaskInPsram("Mailbox", Mailbox_Run, 8192);
}
