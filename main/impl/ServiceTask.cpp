#include "Services.h"

#include <cstdio>
#include <exception>
#include <mutex>
#include <utility>

#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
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

static void Task_Main_In_Psram(void* run) {
    reinterpret_cast<void (*)()>(run)();
    // vTaskDelete would not free the stack. vTaskDeleteWithCaps starts a task with a small internal stack (1536 bytes) that
    // does. Without memory for that, this task would stay suspended and keep its stack for good, so wait for it
    while (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < 4096) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    vTaskDeleteWithCaps(NULL);
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return xTaskCreatePinnedToCoreWithCaps(Task_Main_In_Psram, name, stack_bytes, reinterpret_cast<void*>(run), priority,
                                           NULL, SERVICE_CORE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

// ---- Using flash from a stack in PSRAM ----

static std::mutex s_flash_mutex;  // Held by the task whose work this is
static SemaphoreHandle_t s_flash_work = NULL;  // Given when there is work. NULL if the flash task does not run
static SemaphoreHandle_t s_flash_done = NULL;
static const std::function<void()>* s_work = nullptr;
static std::exception_ptr s_failure;

static void Flash_Run() {
    while (true) {
        xSemaphoreTake(s_flash_work, portMAX_DELAY);
        try {
            (*s_work)();
        } catch (...) {  // Such as too little memory. For the task that waits
            s_failure = std::current_exception();
        }
        xSemaphoreGive(s_flash_done);
    }
}

bool Service_StartFlashTask() {
    s_flash_done = xSemaphoreCreateBinary();
    s_flash_work = xSemaphoreCreateBinary();
    // 8192 bytes, to save. See Storage.h
    if (s_flash_done != NULL && s_flash_work != NULL && Service_StartTask("Flash", Flash_Run, 8192)) {
        return true;
    }
    s_flash_work = NULL;
    return false;
}

bool Service_UseFlash(const std::function<void()>& work) {
    if (!esp_ptr_external_ram(esp_cpu_get_sp())) {
        work();
        return true;
    }
    std::lock_guard<std::mutex> lock(s_flash_mutex);
    if (s_flash_work == NULL) {
        return false;
    }
    s_work = &work;
    xSemaphoreGive(s_flash_work);
    xSemaphoreTake(s_flash_done, portMAX_DELAY);
    const std::exception_ptr failure = std::exchange(s_failure, nullptr);
    if (failure) {
        std::rethrow_exception(failure);
    }
    return true;
}

void Service_LogMemory(const char* when) {
    static constexpr uint32_t INTERNAL = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    printf("Free memory %s: %u KB internal (largest block %u KB, lowest so far %u KB), %u KB PSRAM\n", when,
           (unsigned)(heap_caps_get_free_size(INTERNAL) / 1024),
           (unsigned)(heap_caps_get_largest_free_block(INTERNAL) / 1024),
           (unsigned)(heap_caps_get_minimum_free_size(INTERNAL) / 1024),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}
