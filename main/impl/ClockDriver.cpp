#include "ClockDriver.h"

#include <sys/time.h>

#include "esp_sntp.h"

using std::chrono::microseconds;
using std::chrono::seconds;

// Finds a time server nearby. sdkconfig has how often it is asked
static constexpr char SERVER[] = "pool.ntp.org";

static microseconds To_Microseconds(const timeval& time) {
    return seconds(time.tv_sec) + microseconds(time.tv_usec);
}

static timeval To_Timeval(microseconds time) {
    timeval result = {};
    result.tv_sec = (time_t)(time.count() / 1000000);
    result.tv_usec = (suseconds_t)(time.count() % 1000000);
    return result;
}

microseconds ClockDriver_Get() {
    timeval now = {};
    gettimeofday(&now, NULL);
    return To_Microseconds(now);
}

void ClockDriver_Set(microseconds utc) {
    const timeval time = To_Timeval(utc);
    settimeofday(&time, NULL);
}

void ClockDriver_Adjust(microseconds by) {
    const timeval delta = To_Timeval(by);
    adjtime(&delta, NULL);
}

struct tm ClockDriver_ToLocal(time_t utc) {
    struct tm local = {};
    localtime_r(&utc, &local);
    return local;
}

static void (*s_answer)(microseconds utc) = nullptr;

// Replaces ESP-IDF's, which would set the system time without asking the clock service
extern "C" void sntp_sync_time(struct timeval* time) {
    s_answer(To_Microseconds(*time));
}

void ClockDriver_AskTime(void (*answer)(microseconds utc)) {
    if (s_answer == nullptr) {
        s_answer = answer;
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, SERVER);
    } else {
        esp_sntp_stop();
    }
    esp_sntp_init();
}
