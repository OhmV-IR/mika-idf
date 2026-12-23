#include "PowerService.h"

#include "BAT_Driver.h"
#include "Events.h"
#include "Services.h"

static constexpr uint32_t READ_PERIOD_MS = 5000;

static void Power_Run() {
    while (true) {
        Event event = {EVENT_BATTERY, {}};
        event.battery.volts = BAT_Get_Volts();
        Events_Publish(event);
        vTaskDelay(pdMS_TO_TICKS(READ_PERIOD_MS));
    }
}

bool Power_Start() {
    BAT_Init();
    return Service_StartTask("Power", Power_Run);
}
