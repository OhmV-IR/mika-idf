#include "Services.h"

#include <cstdio>

// Uses only standard C++, so tests/ can run it on a PC.

void Services_Start(const Service* services, size_t count) {
    for (size_t i = 0; i < count; i++) {
        bool started = false;
        try {
            started = services[i].start();
        } catch (...) {  // NOLINT(bugprone-empty-catch): reported below
            // Most likely out of memory. The other services may still fit
        }
        printf("%s: %s\n", services[i].name, started ? "started" : "FAILED to start, continuing without it");
    }
}
