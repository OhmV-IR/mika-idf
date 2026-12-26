// The parts of FreeRTOS that AudioFile.cpp uses
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(ms) (ms)
inline void vTaskDelay(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct StaticStreamBuffer_t {
    std::mutex mutex;
    std::deque<uint8_t> bytes;
    size_t capacity = 0;
};
using StreamBufferHandle_t = StaticStreamBuffer_t*;

inline StreamBufferHandle_t xStreamBufferCreateStatic(size_t size, size_t, uint8_t*, StaticStreamBuffer_t* control) {
    control->capacity = size - 1;
    return control;
}
inline size_t xStreamBufferSend(StreamBufferHandle_t buffer, const void* data, size_t size, int) {
    std::lock_guard<std::mutex> lock(buffer->mutex);
    size = std::min(size, buffer->capacity - buffer->bytes.size());
    const uint8_t* from = static_cast<const uint8_t*>(data);
    buffer->bytes.insert(buffer->bytes.end(), from, from + size);
    return size;
}
inline size_t xStreamBufferReceive(StreamBufferHandle_t buffer, void* data, size_t size, int) {
    std::lock_guard<std::mutex> lock(buffer->mutex);
    size = std::min(size, buffer->bytes.size());
    std::copy_n(buffer->bytes.begin(), size, static_cast<uint8_t*>(data));
    buffer->bytes.erase(buffer->bytes.begin(), buffer->bytes.begin() + static_cast<std::ptrdiff_t>(size));
    return size;
}
inline size_t xStreamBufferBytesAvailable(StreamBufferHandle_t buffer) {
    std::lock_guard<std::mutex> lock(buffer->mutex);
    return buffer->bytes.size();
}
inline int xStreamBufferIsEmpty(StreamBufferHandle_t buffer) { return xStreamBufferBytesAvailable(buffer) == 0; }
inline int xStreamBufferReset(StreamBufferHandle_t buffer) {
    std::lock_guard<std::mutex> lock(buffer->mutex);
    buffer->bytes.clear();
    return pdTRUE;
}
