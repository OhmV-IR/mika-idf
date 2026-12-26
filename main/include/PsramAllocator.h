/**
 * Containers that keep their contents in PSRAM. Without this, malloc puts everything up to 16 KB into the much smaller
 * internal memory, so many small strings would use it up.
 *
 *   PsramString name = "...";
 *   PsramVector<uint32_t> numbers;
 *
 * Running out of memory throws std::bad_alloc. PSRAM cannot be read while flash is being written, which only matters in
 * an interrupt.
 */
#pragma once
#include <cstddef>
#include <new>
#include <string>
#include <vector>

#include "esp_heap_caps.h"

template <typename T>
struct PsramAllocator {
    using value_type = T;

    PsramAllocator() = default;
    template <typename U>
    PsramAllocator(const PsramAllocator<U>&) noexcept {}

    T* allocate(size_t count) {
        void* memory = heap_caps_malloc(count * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);  // NOLINT(bugprone-sizeof-expression): T can be a pointer
        if (memory == nullptr) {
            throw std::bad_alloc();
        }
        return static_cast<T*>(memory);
    }
    void deallocate(T* memory, size_t) noexcept { heap_caps_free(memory); }
    bool operator==(const PsramAllocator&) const { return true; }
};

using PsramString = std::basic_string<char, std::char_traits<char>, PsramAllocator<char>>;

template <typename T>
using PsramVector = std::vector<T, PsramAllocator<T>>;
