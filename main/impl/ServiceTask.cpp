#include "Services.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Arduino's loop(), which is the UI task, runs on core 1
static constexpr BaseType_t SERVICE_CORE = 0;

static void Task_Main(void* run) {
    reinterpret_cast<void (*)()>(run)();
    vTaskDelete(NULL);  // FreeRTOS does not allow a task to return
}

bool Service_StartTask(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return xTaskCreatePinnedToCore(Task_Main, name, stack_bytes, reinterpret_cast<void*>(run), priority, NULL,
                                   SERVICE_CORE) == pdPASS;
}
