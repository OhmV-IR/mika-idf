/*
 * The calculations behind jumping in a file, for Audio.cpp. Written for mika-idf on 26 December 2026, as part of its
 * changes to ESP32-audioI2S and under the same licence, GPL-3.0.
 *
 * In a header of their own that uses only standard C++, so that tests/ can run them on a PC.
 */
#pragma once
#include <algorithm>
#include <cstdint>

namespace mika {

// How much sound there is, from `start` on. The header can say more than the file has: a WAV file that was written while
// it was recorded says 0xFFFFFFFF, and a file can be cut off. A file_size of 0 means unknown.
inline uint32_t soundBytes(uint32_t said, uint32_t start, uint32_t file_size) {
    if (file_size == 0) return said;
    return std::min<uint32_t>(said, file_size > start ? file_size - start : 0);
}

// Where in the sound a jump to this part of it, 0 to 1, goes. `margin` bytes are left to find the next frame in. -1 if
// the sound is too short for that
inline int64_t jumpOffset(float part, uint32_t sound, uint32_t margin) {
    if (sound <= margin) return -1;
    const double offset = static_cast<double>(std::max(part, 0.0f)) * sound;
    return static_cast<int64_t>(std::min<double>(offset, sound - margin));
}

// An M4A file has no marks to find a frame by, only a table with the size of each, 4 bytes, highest first. Returns where
// the frame after `target` begins, when the first one begins at `first`. `next` gives the next byte of the table, or a
// negative number if it cannot be read, which ends the search at once: the card may be gone, and every other byte would
// fail as slowly. -1 if the table ends or cannot be read before `target`.
template <typename Next>
int64_t m4aPositionAfter(Next next, uint32_t entries, uint32_t first, uint32_t target) {
    uint64_t position = first;
    for (uint32_t entry = 0; entry < entries; entry++) {
        uint32_t size = 0;
        for (int i = 0; i < 4; i++) {
            const int byte = next();
            if (byte < 0) return -1;
            size = (size << 8) | static_cast<uint8_t>(byte);
        }
        position += size;
        if (position >= target) return position <= UINT32_MAX ? static_cast<int64_t>(position) : -1;
    }
    return -1;
}

}  // namespace mika
