/**
 * Starting services. "Adding a service" in docs/feature-design.md shows how to write one.
 */
#pragma once
#include <cstddef>
#include <cstdint>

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

// Logs how much memory is free, and the least internal memory that was free since startup. `when` ends the first words of
// the line, such as "after startup".
void Service_LogMemory(const char* when);
