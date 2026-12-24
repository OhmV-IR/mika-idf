#include "PowerService.h"

#include "BAT_Driver.h"
#include "BatteryGauge.h"
#include "Events.h"
#include "Services.h"

static BatteryGauge s_gauge;

static void Power_Run() {
    while (true) {
        Event event = {EVENT_BATTERY, {}};
        if (s_gauge.AddSample(BAT_Get_Volts(), &event.battery)) {
            Events_Publish(event);
        }
        vTaskDelay(pdMS_TO_TICKS(BatteryGauge::SAMPLE_PERIOD_MS));
    }
}

bool Power_Start() {
    BAT_Init();
    return Service_StartTask("Power", Power_Run);
}
