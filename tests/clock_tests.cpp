// Tests for the clock service and the clock chip's driver, with a pretend chip, system time and time server.
// See CMakeLists.txt for how to run them.
#include "ClockDriver.h"
#include "ClockService.h"
#include "Events.h"
#include "RTC_PCF85063.h"
#include "Services.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono;
using namespace std::chrono_literals;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static microseconds Steady() {
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch());
}

static time_t At(int year_number, unsigned month_number, unsigned day_number, int hour = 0, int minute = 0, int second = 0) {
    const sys_days date = year(year_number) / month(month_number) / day(day_number);
    return (time_t)(seconds(date.time_since_epoch()) + hours(hour) + minutes(minute) + seconds(second)).count();
}

// ---- The chip ----

struct Chip {
    std::mutex mutex;
    uint8_t registers[0x12] = {};
    microseconds next_second = 0us;  // In Steady() time. Only while it runs
    bool answers = true;
    int writes_until_silent = -1;    // Then it stops answering, as if the board had lost its power
    int reads = 0;

    bool Stopped() const { return (registers[RTC_CTRL_1_ADDR] & RTC_CTRL_1_STOP) != 0; }

    void Run() {
        while (!Stopped() && next_second <= Steady()) {
            next_second += 1s;
            Count();
        }
    }

    // Counts one second, as the data sheet says: every fourth year is a leap year
    void Count() {
        static constexpr int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        auto up = [this](int reg, int mask, int first, int last) {
            const int value = (registers[reg] & mask) / 16 * 10 + (registers[reg] & mask) % 16;
            const int next = value == last ? first : value + 1;
            registers[reg] = (uint8_t)((registers[reg] & ~mask) | (next / 10 * 16 + next % 10));
            return value == last;
        };
        if (up(RTC_SECOND_ADDR, 0x7F, 0, 59) && up(RTC_MINUTE_ADDR, 0x7F, 0, 59) && up(RTC_HOUR_ADDR, 0x3F, 0, 23)) {
            up(RTC_WDAY_ADDR, 0x07, 0, 6);
            const int year_register = registers[RTC_YEAR_ADDR] / 16 * 10 + registers[RTC_YEAR_ADDR] % 16;
            const int month_register = registers[RTC_MONTH_ADDR] / 16 * 10 + registers[RTC_MONTH_ADDR] % 16;
            const int days_in_month = month_register == 2 && year_register % 4 == 0 ? 29 : DAYS[month_register - 1];
            if (up(RTC_DAY_ADDR, 0x3F, 1, days_in_month) && up(RTC_MONTH_ADDR, 0x1F, 1, 12)) {
                up(RTC_YEAR_ADDR, 0xFF, 0, 99);
            }
        }
    }

    void Lose_Power() {
        for (uint8_t& value : registers) {
            value = 0;
        }
        registers[RTC_SECOND_ADDR] = 0x80;
        registers[RTC_DAY_ADDR] = registers[RTC_MONTH_ADDR] = 1;
        registers[RTC_WDAY_ADDR] = 6;
        next_second = Steady() + 1s;
    }
};
static Chip s_chip;

bool I2C_Read(uint8_t address, uint8_t reg, uint8_t* data, uint32_t length, bool) {
    std::lock_guard<std::mutex> lock(s_chip.mutex);
    CHECK(address == PCF85063_ADDRESS && reg + length <= sizeof(s_chip.registers));
    s_chip.reads++;
    if (!s_chip.answers) {
        return true;
    }
    s_chip.Run();
    for (uint32_t i = 0; i < length; i++) {
        data[i] = s_chip.registers[reg + i];
    }
    return false;
}

bool I2C_Write(uint8_t address, uint8_t reg, const uint8_t* data, uint32_t length) {
    std::lock_guard<std::mutex> lock(s_chip.mutex);
    CHECK(address == PCF85063_ADDRESS && reg + length <= sizeof(s_chip.registers));
    if (s_chip.writes_until_silent == 0) {
        s_chip.answers = false;
        s_chip.writes_until_silent = -1;
    }
    if (!s_chip.answers) {
        return true;
    }
    if (s_chip.writes_until_silent > 0) {
        s_chip.writes_until_silent--;
    }
    s_chip.Run();
    const bool was_stopped = s_chip.Stopped();
    for (uint32_t i = 0; i < length; i++) {
        s_chip.registers[reg + i] = data[i];
    }
    if (was_stopped && !s_chip.Stopped()) {
        s_chip.next_second = Steady() + microseconds(RTC_FIRST_SECOND_US);
    }
    return false;
}

static void Chip_Answers(bool answers) {
    std::lock_guard<std::mutex> lock(s_chip.mutex);
    s_chip.answers = answers;
}

// ---- The system time and the time server ----

static std::mutex s_time_mutex;
static microseconds s_system = -Steady();  // Added to Steady(). It starts in 1970, as after losing power
static microseconds s_adjusted = 0us;      // The last adjustment
static int s_sets = 0;
static std::atomic<int> s_zone = 0;        // Seconds ahead of UTC
static std::atomic<int> s_asked = 0;
static std::atomic<void (*)(microseconds utc)> s_answer = nullptr;

microseconds ClockDriver_Get() {
    std::lock_guard<std::mutex> lock(s_time_mutex);
    return Steady() + s_system;
}
void ClockDriver_Set(microseconds utc) {
    std::lock_guard<std::mutex> lock(s_time_mutex);
    s_system = utc - Steady();
    s_sets++;
}
void ClockDriver_Adjust(microseconds by) {
    std::lock_guard<std::mutex> lock(s_time_mutex);
    s_adjusted = by;
}
struct tm ClockDriver_ToLocal(time_t utc) {
    const seconds local = seconds(utc) + seconds(s_zone.load());
    const sys_days date = floor<days>(sys_seconds(local));
    const year_month_day ymd(date);
    struct tm result = {};
    result.tm_year = (int)ymd.year() - 1900;
    result.tm_mon = (int)(unsigned)ymd.month() - 1;
    result.tm_mday = (int)(unsigned)ymd.day();
    result.tm_wday = (int)weekday(date).c_encoding();
    result.tm_yday = (int)(date - sys_days(ymd.year() / January / 1)).count();
    const hh_mm_ss<seconds> clock(sys_seconds(local) - date);
    result.tm_hour = (int)clock.hours().count();
    result.tm_min = (int)clock.minutes().count();
    result.tm_sec = (int)clock.seconds().count();
    return result;
}
void ClockDriver_AskTime(void (*answer)(microseconds utc)) {
    s_answer = answer;
    s_asked++;
}

static std::atomic<int> s_tasks = 0;
bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    s_tasks++;
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ---- Tests of the chip's driver ----

static void Every_time_survives_the_chip() {
    for (const time_t utc : {At(2026, 1, 1), At(2026, 12, 25, 13, 14, 15), At(2028, 2, 29, 23, 59, 59), At(2099, 12, 31, 20)}) {
        s_chip.Lose_Power();
        time_t read = 1;
        CHECK(PCF85063_Read_Time(&read) == RTC_NO_TIME && read == 1);
        CHECK(PCF85063_Write_Time(utc));
        CHECK(PCF85063_Read_Time(&read) == RTC_OK && read == utc);
        const uint8_t weekday_register = s_chip.registers[RTC_WDAY_ADDR];
        CHECK(weekday_register == weekday(floor<days>(sys_seconds(seconds(utc)))).c_encoding());
    }
}

static void The_chip_counts_the_right_days() {
    // Its leap years are only right if it counts the years from 2000
    for (const time_t midnight : {At(2027, 3, 1), At(2028, 2, 29), At(2028, 3, 1), At(2027, 1, 1), At(2030, 3, 1)}) {
        CHECK(PCF85063_Write_Time(midnight - 1));
        s_chip.next_second = Steady();
        time_t read = 0;
        CHECK(PCF85063_Read_Time(&read) == RTC_OK && read == midnight);
    }
}

static void Nonsense_in_the_chip_is_no_time() {
    const time_t utc = At(2026, 12, 25, 13, 14, 15);
    struct {
        uint8_t reg;
        uint8_t value;
    } const NONSENSE[] = {
        {RTC_CTRL_1_ADDR, RTC_CTRL_1_CAP_SEL | RTC_CTRL_1_STOP},
        {RTC_CTRL_1_ADDR, RTC_CTRL_1_CAP_SEL | RTC_CTRL_1_12_24},
        {RTC_RAM_by_ADDR, 0},  // Set by other firmware, perhaps to local time
        {RTC_SECOND_ADDR, 0x80 | 0x15},
        {RTC_SECOND_ADDR, 0x60}, {RTC_MINUTE_ADDR, 0x1A}, {RTC_HOUR_ADDR, 0x24}, {RTC_DAY_ADDR, 0x32}, {RTC_DAY_ADDR, 0},
        {RTC_MONTH_ADDR, 0x13}, {RTC_MONTH_ADDR, 0}, {RTC_YEAR_ADDR, 0xA0},
    };
    for (const auto& nonsense : NONSENSE) {
        time_t read = 0;
        CHECK(PCF85063_Write_Time(utc) && PCF85063_Read_Time(&read) == RTC_OK && read == utc);
        s_chip.registers[nonsense.reg] = nonsense.value;
        CHECK(PCF85063_Read_Time(&read) == RTC_NO_TIME && read == utc);
    }
}

static void A_power_cut_while_writing_leaves_no_wrong_time() {
    const time_t before = At(2026, 5, 1), after = At(2027, 6, 2);
    for (int writes = 0; writes <= 3; writes++) {
        CHECK(PCF85063_Write_Time(before));
        s_chip.writes_until_silent = writes;
        CHECK(PCF85063_Write_Time(after) == (writes == 3));
        s_chip.answers = true;
        s_chip.writes_until_silent = -1;
        time_t read = 0;
        const RtcResult result = PCF85063_Read_Time(&read);
        CHECK(writes == 0   ? result == RTC_OK && read == before
              : writes == 3 ? result == RTC_OK && read == after
                            : result == RTC_NO_TIME);
    }
}

// ---- Tests of the service. In this order: it cannot be started again, as the device can ----

static EventInbox s_inbox("test", {EVENT_CLOCK, EVENT_CLOCK_CHANGE});

struct SeenChange : ClockChange {
    time_t told = 0;  // The local time in the EVENT_CLOCK that came with it, as At() gives it
    steady_clock::time_point arrived = {};
};

struct Seen {
    std::vector<time_t> clock;  // Local times, as At() gives them
    std::vector<SeenChange> changes;

    void Add(const Event& event) {
        if (event.type == EVENT_CLOCK) {
            const struct tm& t = event.clock;
            clock.push_back(At(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec));
        } else {
            changes.push_back({event.clock_change, clock.empty() ? 0 : clock.back(), steady_clock::now()});
        }
    }
};

// The events that arrive in this time. Do not use it to wait for one: the clock task may be writing the chip, and then
// tells of a change up to a second later
static Seen Watch(milliseconds time) {
    Seen seen;
    Event event;
    const auto end = steady_clock::now() + time;
    while (steady_clock::now() < end) {
        if (s_inbox.Receive(&event, 5)) {
            seen.Add(event);
        }
    }
    return seen;
}

// The events until this many changes have arrived, and a moment longer to notice one too many. Gives up after 10 s
static Seen Watch_Changes(size_t count) {
    Seen seen;
    Event event;
    const auto end = steady_clock::now() + 10s;
    while (seen.changes.size() < count && steady_clock::now() < end) {
        if (s_inbox.Receive(&event, 5)) {
            seen.Add(event);
        }
    }
    const Seen more = Watch(200ms);
    seen.clock.insert(seen.clock.end(), more.clock.begin(), more.clock.end());
    seen.changes.insert(seen.changes.end(), more.changes.begin(), more.changes.end());
    return seen;
}

static bool Is(const ClockChange& change, bool jumped, bool minute, bool day) {
    return change.jumped == jumped && change.minute == minute && change.day == day;
}

// Whether this is a jump that told this time, or the time that it was by then
static bool Is_Jump_To(const SeenChange& change, time_t utc) {
    time_t now = 0;
    return change.jumped && change.told >= utc && Clock_Now(&now) && change.told <= now;
}

// How far the chip is ahead of this time, found by waiting for its next second. Leaves out whole seconds if it is not set
static microseconds Chip_Ahead(microseconds utc_minus_steady) {
    time_t first = 0, now = 0;
    CHECK(PCF85063_Read_Time(&first) == RTC_OK);
    const auto end = steady_clock::now() + 2s;
    do {
        std::this_thread::sleep_for(1ms);
        CHECK(PCF85063_Read_Time(&now) == RTC_OK);
    } while (now == first && steady_clock::now() < end);
    CHECK(now == first + 1);
    return seconds(now) - (Steady() + utc_minus_steady);
}

static void Set_Wifi(WifiState state) {
    Event event = {EVENT_WIFI, {}};
    event.wifi.state = state;
    Events_Publish(event);
}

static void Without_a_time_nobody_gets_one() {
    s_chip.Lose_Power();
    Chip_Answers(false);
    CHECK(Clock_Start());
    const Seen seen = Watch(1500ms);
    CHECK(seen.clock.empty() && seen.changes.empty());
    time_t utc = 42;
    CHECK(!Clock_Now(&utc) && utc == 42);
    Event event;
    CHECK(!Events_Latest(EVENT_CLOCK, &event) && s_sets == 0);
    CHECK(s_asked == 0);
}

static void It_asks_the_internet_after_connecting() {
    for (const WifiState state : {WIFI_CONNECTING, WIFI_FAILED}) {
        Set_Wifi(state);
        Watch(1100ms);
        CHECK(s_asked == 0);
    }
    Set_Wifi(WIFI_CONNECTED);
    Watch(2200ms);
    CHECK(s_asked == 1);  // Once. After that the driver asks regularly
    Set_Wifi(WIFI_CONNECTING);
    Watch(2200ms);
    Set_Wifi(WIFI_CONNECTED);
    Watch(2200ms);
    CHECK(s_asked == 2);
}

static void An_answer_counts_at_once() {
    s_answer.load()(seconds(At(2025, 12, 30, 23, 59, 59)));  // Nonsense
    time_t utc = 42;
    CHECK(!Clock_Now(&utc) && utc == 42 && s_sets == 0);

    s_answer.load()(seconds(At(2027, 3, 4, 5, 6, 10)) + 300ms);
    CHECK(Clock_Now(&utc) && utc == At(2027, 3, 4, 5, 6, 10));
    Seen seen = Watch_Changes(1);
    CHECK(seen.changes.size() == 1 && Is(seen.changes[0], true, true, true) &&
          Is_Jump_To(seen.changes[0], At(2027, 3, 4, 5, 6, 10)));
    // From then on, every second once
    const Seen later = Watch(2500ms);
    CHECK(later.clock.size() >= 2 && later.changes.empty());
    seen.clock.insert(seen.clock.end(), later.clock.begin(), later.clock.end());
    for (size_t i = 1; i < seen.clock.size(); i++) {
        CHECK(seen.clock[i] == seen.clock[i - 1] + 1);
    }
}

static void The_chip_gets_the_time_once_it_answers() {
    time_t utc = 0;
    CHECK(PCF85063_Read_Time(&utc) == RTC_NO_ANSWER);
    Chip_Answers(true);
    CHECK(PCF85063_Read_Time(&utc) == RTC_NO_TIME);
    // It tried after 0, 1, 2, 4 and 8 seconds
    const auto end = steady_clock::now() + 20s;
    while (PCF85063_Read_Time(&utc) != RTC_OK && steady_clock::now() < end) {
        Watch(100ms);
    }
    microseconds system = 0us;
    {
        std::lock_guard<std::mutex> lock(s_time_mutex);
        system = s_system;
    }
    const microseconds ahead = Chip_Ahead(system);
    printf("  the chip is %.1f ms ahead\n", (double)ahead.count() / 1000);
    CHECK(ahead > -50ms && ahead < 50ms);
}

static void Small_errors_are_corrected_gradually() {
    Watch(100ms);
    const int sets = s_sets;
    s_answer.load()(ClockDriver_Get() + 400ms);
    CHECK(s_sets == sets && s_adjusted > 390ms && s_adjusted < 410ms);
    s_answer.load()(ClockDriver_Get() - 400ms);
    CHECK(s_sets == sets && s_adjusted < -390ms && s_adjusted > -410ms);
    for (const ClockChange& change : Watch(1500ms).changes) {
        CHECK(!change.jumped);
    }
    // The chip is set to the server's time at once
    microseconds system = 0us;
    {
        std::lock_guard<std::mutex> lock(s_time_mutex);
        system = s_system;
    }
    Watch(1500ms);
    const microseconds ahead = Chip_Ahead(system);
    CHECK(ahead > -450ms && ahead < -350ms);
}

static void Setting_it_by_hand_is_a_jump() {
    CHECK(!Clock_Set(At(2025, 6, 1)) && !Clock_Set(At(2100, 1, 1)) && !Clock_Set(-1));
    Watch(100ms);
    CHECK(Clock_Set(At(2027, 7, 8, 9, 10, 57)));
    time_t utc = 0;
    CHECK(Clock_Now(&utc) && utc == At(2027, 7, 8, 9, 10, 57));
    const Seen seen = Watch_Changes(1);
    CHECK(seen.changes.size() == 1 && Is(seen.changes[0], true, true, true) &&
          Is_Jump_To(seen.changes[0], At(2027, 7, 8, 9, 10, 57)));
    Watch(2000ms);  // It is in the chip a second later
    CHECK(PCF85063_Read_Time(&utc) == RTC_OK && utc >= At(2027, 7, 8, 9, 10, 58) && utc <= At(2027, 7, 8, 9, 11, 1));

    // Back within the same minute: a jump, but not another minute
    Watch(1000ms);
    CHECK(Clock_Set(At(2027, 7, 8, 9, 11, 30)));
    CHECK(Watch_Changes(1).changes.size() == 1);
    CHECK(Clock_Set(At(2027, 7, 8, 9, 11, 10)));
    const Seen back = Watch_Changes(1);
    CHECK(back.changes.size() == 1 && Is(back.changes[0], true, false, false) &&
          Is_Jump_To(back.changes[0], At(2027, 7, 8, 9, 11, 10)));

    // Until the internet answers
    s_answer.load()(seconds(At(2027, 7, 8, 9, 20, 5)));
    CHECK(Clock_Now(&utc) && utc == At(2027, 7, 8, 9, 20, 5));
    const Seen synced = Watch_Changes(1);
    CHECK(synced.changes.size() == 1 && Is(synced.changes[0], true, true, false));
}

// When the clock task is not writing the chip. The PC may be busy, so once out of five times is enough
static void A_jump_does_not_wait_for_the_next_second() {
    auto fastest = steady_clock::duration::max();
    for (int i = 0; i < 5 && fastest > 500ms; i++) {
        Watch(2500ms);  // The time of before is in the chip then
        const auto end = steady_clock::now() + 5s;
        while (Watch(5ms).clock.empty() && steady_clock::now() < end) {
        }
        const auto start = steady_clock::now();  // Just after a second began, so the next one is far away
        CHECK(Clock_Set(At(2027, 7, 8, 12, i)));
        const Seen seen = Watch_Changes(1);
        CHECK(seen.changes.size() == 1 && seen.changes[0].jumped);
        if (!seen.changes.empty()) {
            fastest = std::min(fastest, seen.changes[0].arrived - start);
        }
    }
    CHECK(fastest <= 500ms);
}

static void The_minute_and_the_day_change() {
    CHECK(Clock_Set(At(2027, 7, 8, 9, 59, 58)));
    Seen seen = Watch_Changes(2);
    CHECK(seen.changes.size() == 2 && seen.changes[0].jumped && Is(seen.changes[1], false, true, false) &&
          seen.changes[1].told == At(2027, 7, 8, 10));

    CHECK(Clock_Set(At(2027, 12, 31, 23, 59, 58)));
    seen = Watch_Changes(2);
    CHECK(seen.changes.size() == 2 && seen.changes[0].jumped && Is(seen.changes[1], false, true, true) &&
          seen.changes[1].told == At(2028, 1, 1));
}

static void The_day_is_that_of_the_zone() {
    // 22:59:58 in UTC is 23:59:58 an hour to the east
    CHECK(Clock_Set(At(2027, 7, 8, 22, 59, 58)));
    Watch_Changes(1);
    s_zone = 3600;
    Seen seen = Watch(3300ms);
    CHECK(!seen.changes.empty());
    if (!seen.changes.empty()) {
        CHECK(!seen.changes.back().jumped && seen.changes.back().day);
    }
    time_t utc = 0;
    CHECK(Clock_Now(&utc) && utc >= At(2027, 7, 8, 23) && utc < At(2027, 7, 8, 23, 0, 5));
    const struct tm local = Clock_ToLocal(utc);
    CHECK(local.tm_mday == 9 && local.tm_hour == 0);

    // The user chooses another zone: another day, but not a jump
    s_zone = -3600;
    seen = Watch_Changes(1);
    CHECK(seen.changes.size() == 1 && Is(seen.changes[0], false, true, true));
    CHECK(!seen.clock.empty() && seen.clock.back() >= At(2027, 7, 8, 22) && seen.clock.back() < At(2027, 7, 8, 23));
    s_zone = 0;
    Watch_Changes(1);
}

// Whether the chip says that its time was set with no zone
static bool Chip_Has_No_Zone() {
    time_t utc = 0;
    bool no_zone = false;
    CHECK(PCF85063_Read_Time(&utc, &no_zone) == RTC_OK);
    return no_zone;
}

static void A_time_set_with_no_zone_waits_for_one() {
    int calls = 0;
    const auto five_hours_behind = [&calls](time_t wall) {
        calls++;
        return wall + 5 * 3600;
    };
    CHECK(Clock_Set(At(2027, 10, 1, 14, 41), true));
    Watch(2000ms);
    CHECK(Chip_Has_No_Zone());
    Clock_GiveZone(five_hours_behind);
    time_t utc = 0;
    CHECK(calls == 1 && Clock_Now(&utc) && utc >= At(2027, 10, 1, 19, 41, 2) && utc <= At(2027, 10, 1, 19, 41, 3));
    const Seen seen = Watch_Changes(1);
    CHECK(seen.changes.size() == 1 && seen.changes[0].jumped);
    Watch(2000ms);
    CHECK(!Chip_Has_No_Zone());
    CHECK(PCF85063_Read_Time(&utc) == RTC_OK && utc >= At(2027, 10, 1, 19, 41, 3) && utc <= At(2027, 10, 1, 19, 41, 6));
    Clock_GiveZone(five_hours_behind);
    CHECK(calls == 1);  // Only once

    // A time that was set with a zone, or that the server has told since, is UTC already
    CHECK(Clock_Set(At(2027, 10, 2, 14, 41)));
    Clock_GiveZone(five_hours_behind);
    CHECK(Clock_Set(At(2027, 10, 2, 14, 41), true));
    s_answer.load()(seconds(At(2027, 10, 2, 18)));
    Clock_GiveZone(five_hours_behind);
    CHECK(calls == 1 && Clock_Now(&utc) && utc == At(2027, 10, 2, 18));
    Watch(2000ms);
    CHECK(!Chip_Has_No_Zone());

    // Noon on 1 January 2026, as the pickers start, is still 2025 in UTC in a zone 14 hours ahead
    CHECK(Clock_Set(At(2026, 1, 1, 12) - 14 * 3600));
    CHECK(Clock_Set(At(2026, 1, 1, 12), true));
    Clock_GiveZone([](time_t wall) { return wall - 14 * 3600; });
    CHECK(Clock_Now(&utc) && utc == At(2025, 12, 31, 22));
}

// ---- After a restart. A separate run of this program, because the service only starts once ----

static void After_A_Restart_With_No_Zone() {
    CHECK(PCF85063_Write_Time(At(2027, 8, 9, 10, 11, 12), true));
    CHECK(Clock_Start());
    Watch_Changes(1);
    Clock_GiveZone([](time_t wall) { return wall + 3600; });
    time_t utc = 0;
    CHECK(Clock_Now(&utc) && utc >= At(2027, 8, 9, 11, 11, 13) && utc <= At(2027, 8, 9, 11, 11, 16));
    Watch_Changes(1);
    Watch(2000ms);
    CHECK(!Chip_Has_No_Zone());
}

static int After_A_Restart() {
    const time_t utc = At(2027, 8, 9, 10, 11, 12);
    CHECK(PCF85063_Write_Time(utc));
    const microseconds system = seconds(utc) + 1s - microseconds(RTC_FIRST_SECOND_US) - Steady();
    CHECK(Clock_Start());
    const Seen seen = Watch_Changes(1);
    CHECK(seen.changes.size() >= 1 && Is(seen.changes[0], true, true, true));
    const microseconds off = ClockDriver_Get() - Steady() - system;
    printf("  the time is %.1f ms ahead of the chip\n", (double)off.count() / 1000);
    CHECK(off > -50ms && off < 50ms && s_sets == 1);
    Clock_GiveZone([](time_t wall) {
        CHECK(false);  // The chip's time was set with a zone
        return wall;
    });
    const int reads = s_chip.reads;
    Watch(2000ms);
    CHECK(s_chip.reads == reads);  // It is only needed at startup
    return s_failures;
}

int main(int argc, char** argv) {
    g_started = true;  // See refusing_mutex.h
#define RUN(test) (printf("%s\n", #test), test())
    if (argc == 2 && std::string(argv[1]) == "restart") {
        RUN(After_A_Restart);
    } else if (argc == 2 && std::string(argv[1]) == "restart_no_zone") {
        RUN(After_A_Restart_With_No_Zone);
    } else {
        RUN(Every_time_survives_the_chip);
        RUN(The_chip_counts_the_right_days);
        RUN(Nonsense_in_the_chip_is_no_time);
        RUN(A_power_cut_while_writing_leaves_no_wrong_time);
        RUN(Without_a_time_nobody_gets_one);
        RUN(It_asks_the_internet_after_connecting);
        RUN(An_answer_counts_at_once);
        RUN(The_chip_gets_the_time_once_it_answers);
        RUN(Small_errors_are_corrected_gradually);
        RUN(Setting_it_by_hand_is_a_jump);
        RUN(A_jump_does_not_wait_for_the_next_second);
        RUN(The_minute_and_the_day_change);
        RUN(The_day_is_that_of_the_zone);
        RUN(A_time_set_with_no_zone_waits_for_one);
        CHECK(s_tasks == 1);
    }
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The clock's task is still running
}
