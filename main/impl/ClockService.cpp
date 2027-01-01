#include "ClockService.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "ClockDriver.h"
#include "Events.h"
#include "RTC_PCF85063.h"
#include "Services.h"

using namespace std::chrono_literals;
using std::chrono::microseconds;
using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using std::chrono::sys_days;

// A day before 2026 begins in UTC, because it begins earlier east of Greenwich
static constexpr seconds EARLIEST = sys_days(std::chrono::December / 31 / 2025).time_since_epoch();
static constexpr seconds LATEST = sys_days(std::chrono::January / 1 / 2100).time_since_epoch();  // The chip has two digits
static constexpr microseconds JUMP = 500ms;  // A correction of at least this much is one
static constexpr seconds LONGEST_RETRY = 64s;

enum class Source { CHIP, USER, INTERNET };

// Held while using anything below
static std::mutex s_mutex;
static std::condition_variable s_jump;
static bool s_trusted = false;
static bool s_jumped = false;  // Since the last EVENT_CLOCK
static bool s_no_zone = false;  // Set by hand with no time zone: the time is what the user's clock showed, not yet UTC
static std::optional<microseconds> s_for_chip;  // What to add to steady_clock to get the time that the chip must be set to
static std::optional<microseconds> s_synced;    // How far off the time was, until that is logged

static microseconds Steady() {
    return std::chrono::duration_cast<microseconds>(steady_clock::now().time_since_epoch());
}

static bool Can_Be(microseconds utc) {
    return utc >= EARLIEST && utc < LATEST;
}

// Call it with s_mutex held. Returns how far off the time was
static microseconds Move_To(microseconds utc) {
    const microseconds off = ClockDriver_Get() - utc;
    if (s_trusted && std::chrono::abs(off) < JUMP) {
        ClockDriver_Adjust(-off);
    } else {
        ClockDriver_Set(utc);
        s_trusted = s_jumped = true;
        s_jump.notify_one();
    }
    return off;
}

static bool Set_Time(microseconds utc, Source source, bool no_zone = false) {
    if (!Can_Be(utc)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    if (source == Source::CHIP && s_trusted) {
        return true;  // The user or the internet was faster, and knows better
    }
    const microseconds off = Move_To(utc);
    s_no_zone = no_zone;
    if (source != Source::CHIP) {
        s_for_chip = utc - Steady();
    }
    if (source == Source::INTERNET) {
        s_synced = off;
    }
    return true;
}

bool Clock_Now(time_t* utc) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_trusted) {
        *utc = (time_t)std::chrono::floor<seconds>(ClockDriver_Get()).count();
    }
    return s_trusted;
}

struct tm Clock_ToLocal(time_t utc) {
    return ClockDriver_ToLocal(utc);
}

bool Clock_Set(time_t utc, bool no_zone) {
    return Set_Time(seconds(utc), Source::USER, no_zone);
}

void Clock_GiveZone(const std::function<time_t(time_t wall)>& utc_of) {
    std::lock_guard<std::mutex> lock(s_mutex);  // Held throughout, so that the time server cannot answer in between
    if (!s_no_zone) {
        return;
    }
    const microseconds shown = ClockDriver_Get();
    const time_t wall = (time_t)std::chrono::floor<seconds>(shown).count();
    const microseconds utc = shown + seconds(utc_of(wall) - wall);
    if (Can_Be(utc)) {
        Move_To(utc);
        s_no_zone = false;
        s_for_chip = utc - Steady();
    }
}

// ---- The clock chip. Only for the clock task, as is everything below ----

static bool s_read_chip = true;  // Until it said what time it is, or that it does not know
static steady_clock::time_point s_chip_retry = {};
static seconds s_chip_delay = 1s;

static void Chip_Failed() {
    printf("Clock: the clock chip does not answer, trying again in %d s\n", (int)s_chip_delay.count());
    s_chip_retry = steady_clock::now() + s_chip_delay;
    s_chip_delay = std::min(s_chip_delay * 2, LONGEST_RETRY);
}

// Takes up to a second, because the chip only tells whole seconds, and this waits for the start of one
static void Read_Chip() {
    time_t first = 0;
    time_t utc = 0;
    bool no_zone = false;
    RtcResult result = PCF85063_Read_Time(&first);
    const auto deadline = steady_clock::now() + 1500ms;
    while (result == RTC_OK) {
        std::this_thread::sleep_for(10ms);
        result = PCF85063_Read_Time(&utc, &no_zone);
        if (utc != first || steady_clock::now() > deadline) {
            break;
        }
    }
    if (result == RTC_NO_ANSWER) {
        Chip_Failed();
        return;
    }
    s_read_chip = false;
    s_chip_delay = 1s;
    if (result == RTC_OK && utc != first && Set_Time(seconds(utc), Source::CHIP, no_zone)) {
        printf("Clock: the clock chip has the time\n");
    } else {
        printf("Clock: the clock chip does not have the time\n");
    }
}

// Call it at the start of a second, because it waits until the right moment, which is within a second
static void Write_Chip() {
    std::optional<microseconds> offset;
    bool no_zone = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        offset.swap(s_for_chip);
        no_zone = s_no_zone;
    }
    if (!offset) {
        return;
    }
    static constexpr microseconds MOMENT = 1s - microseconds(RTC_FIRST_SECOND_US);  // In a second
    const microseconds since = (Steady() + *offset) % 1s;
    std::this_thread::sleep_for((MOMENT - since + 1s) % 1s);
    if (PCF85063_Write_Time((time_t)std::chrono::floor<seconds>(Steady() + *offset).count(), no_zone)) {
        s_chip_delay = 1s;
        return;
    }
    Chip_Failed();
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_for_chip) {  // Otherwise that one is newer
        s_for_chip = offset;
    }
}

// ---- The clock task ----

#if CONFIG_MIKA_TIME_SERVER
static void Ask_After_Connecting() {
    static bool was_connected = false;
    Event event;
    const bool connected = Events_Latest(EVENT_WIFI, &event) && event.wifi.state == WIFI_CONNECTED;
    if (connected && !was_connected) {
        ClockDriver_AskTime([](microseconds utc) { Set_Time(utc, Source::INTERNET); });
    }
    was_connected = connected;
}

static void Log_Sync() {
    std::optional<microseconds> off;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        off.swap(s_synced);
    }
    if (off) {
        printf("Clock: synced, was %lld ms off\n", (long long)std::chrono::duration_cast<milliseconds>(*off).count());
    }
}
#endif

// True at the start of a second
static bool Publish() {
    static time_t last = 0;
    static struct tm last_local = {};
    time_t now = 0;
    bool jumped = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_trusted) {
            return false;
        }
        now = (time_t)std::chrono::floor<seconds>(ClockDriver_Get()).count();
        std::swap(jumped, s_jumped);
    }
    if (now == last && !jumped) {
        return false;
    }
    Event event = {EVENT_CLOCK, {}};
    event.clock = ClockDriver_ToLocal(now);
    const struct tm local = event.clock;
    Events_Publish(event);

    ClockChange change = {};
    change.jumped = jumped;
    change.day = last == 0 || local.tm_yday != last_local.tm_yday || local.tm_year != last_local.tm_year;
    change.minute = change.day || local.tm_min != last_local.tm_min || local.tm_hour != last_local.tm_hour;
    last = now;
    last_local = local;
    if (change.jumped || change.minute) {
        event = {EVENT_CLOCK_CHANGE, {}};
        event.clock_change = change;
        Events_Publish(event);
    }
    return !jumped;
}

static void Clock_Run() {
    while (true) {
#if CONFIG_MIKA_TIME_SERVER
        Ask_After_Connecting();
#endif
        if (s_read_chip && steady_clock::now() >= s_chip_retry) {
            Read_Chip();
        }
        const bool second_starts = Publish();
#if CONFIG_MIKA_TIME_SERVER
        Log_Sync();
#endif
        if (second_starts && steady_clock::now() >= s_chip_retry) {
            Write_Chip();
        }
        std::unique_lock<std::mutex> lock(s_mutex);
        s_jump.wait_for(lock, 1s - ClockDriver_Get() % 1s, [] { return s_jumped; });
    }
}

bool Clock_Start() {
    return Service_StartTaskInPsram("Clock", Clock_Run);
}
