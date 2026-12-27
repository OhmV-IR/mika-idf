// Stands in for PSRAM on the PC, and counts what is in use, for library_tests
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdlib>

#define MALLOC_CAP_8BIT 1
#define MALLOC_CAP_SPIRAM 2

inline std::atomic<size_t> g_psram_bytes = 0;
inline std::atomic<size_t> g_psram_limit = SIZE_MAX;  // What does not fit below this fails, as on a full PSRAM

constexpr size_t PSRAM_HEADER = 16;  // Holds the size, and keeps the alignment

inline void* heap_caps_malloc(size_t size, unsigned) {
    if (g_psram_bytes + size > g_psram_limit) {
        return nullptr;
    }
    char* memory = static_cast<char*>(std::malloc(size + PSRAM_HEADER));
    if (memory == nullptr) {
        return nullptr;
    }
    *reinterpret_cast<size_t*>(memory) = size;
    g_psram_bytes += size;
    return memory + PSRAM_HEADER;
}

inline void heap_caps_free(void* pointer) {
    if (pointer != nullptr) {
        char* memory = static_cast<char*>(pointer) - PSRAM_HEADER;
        g_psram_bytes -= *reinterpret_cast<size_t*>(memory);
        std::free(memory);
    }
}
