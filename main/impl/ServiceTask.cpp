#include "Services.h"

#include <cstdio>

#include "esp_heap_caps.h"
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

void Service_LogMemory(const char* when) {
    static constexpr uint32_t INTERNAL = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    printf("Free memory %s: %u KB internal (largest block %u KB, lowest so far %u KB), %u KB PSRAM\n", when,
           (unsigned)(heap_caps_get_free_size(INTERNAL) / 1024),
           (unsigned)(heap_caps_get_largest_free_block(INTERNAL) / 1024),
           (unsigned)(heap_caps_get_minimum_free_size(INTERNAL) / 1024),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}
