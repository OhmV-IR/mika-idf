#include "ClockService.h"

#include "Events.h"
#include "RTC_PCF85063.h"
#include "Services.h"

static constexpr uint32_t READ_PERIOD_MS = 100;  // How late a new second can be noticed
static constexpr uint32_t RETRY_PERIOD_MS = 5000;

static void Clock_Run() {
    int last_second = -1;
    while (true) {
        datetime_t now;
        if (!PCF85063_Read_Time(&now)) {
            vTaskDelay(pdMS_TO_TICKS(RETRY_PERIOD_MS));
            continue;
        }
        if (now.second != last_second) {
            last_second = now.second;
            Event event = {EVENT_CLOCK, {}};
            event.clock = {};
            event.clock.tm_year = now.year - 1900;
            event.clock.tm_mon = now.month - 1;
            event.clock.tm_mday = now.day;
            event.clock.tm_wday = now.dotw;
            event.clock.tm_hour = now.hour;
            event.clock.tm_min = now.minute;
            event.clock.tm_sec = now.second;
            Events_Publish(event);
        }
        vTaskDelay(pdMS_TO_TICKS(READ_PERIOD_MS));
    }
}

bool Clock_Start() {
    PCF85063_Init();
    return Service_StartTask("Clock", Clock_Run);
}
