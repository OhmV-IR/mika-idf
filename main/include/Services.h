/**
 * Starting services. "Adding a service" in docs/feature-design.md shows how to write one.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>

struct Service {
    const char* name;
    // Gets the service going and returns within a few seconds. False if it cannot work.
    bool (*start)();
};

// Starts the services one after another. One that fails is logged and the next is still started.
void Services_Start(const Service* services, size_t count);

// For use in a start function: runs `run` in a task of its own. False if there is too little
// memory. The stack is in internal memory, so the task may write to flash.
bool Service_StartTask(const char* name, void (*run)(), uint32_t stack_bytes = 4096, unsigned priority = 3);

// The same with the stack in PSRAM, because internal memory is scarce. Use it unless the task makes sound, or reads or
// writes the internal flash itself, such as with NVS, Settings_Save or Storage_Erase: that crashes, and the device
// restarts. Fine are files on the SD card, the Get and Set of a setting, and saving and loading with Storage.h and
// PlayerStore.h, which use the function below.
bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes = 4096, unsigned priority = 3);

// Runs `work`, which uses the internal flash, and returns once it is done. If the stack of the calling task is in PSRAM,
// another task runs it, one work at a time. False if it was not run, because that task did not start.
bool Service_UseFlash(const std::function<void()>& work);

// Starts that task. The first service, because others need it.
bool Service_StartFlashTask();

// Logs how much memory is free, and the least internal memory that was free since startup. `when` ends the first words of
// the line, such as "after startup".
void Service_LogMemory(const char* when);
