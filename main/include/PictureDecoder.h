/**
 * Decodes a JPEG or PNG picture and resizes it to a square, as for an album cover.
 *
 *   JPEG   Baseline and progressive, in grey, colour or CMYK
 *   PNG    Every colour type and depth, interlaced or not. See-through parts become white
 *
 * Anything else is refused, and so is a damaged picture or one that is too big. No file makes it crash, read or write
 * outside its memory, or run for ever. The picture is read once, from front to back, and everything bigger than a few
 * bytes is in PSRAM: up to about 6 MB while a big picture is decoded.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>

// A picture as it is read, for example from within a music file.
class PictureStream {
    public:
        // Reads up to `length` bytes and returns how many. 0 only at the end, or if reading failed.
        virtual size_t Read(uint8_t* buffer, size_t length) = 0;

    protected:
        ~PictureStream() = default;
};

// Anything bigger is refused
constexpr uint32_t PICTURE_MAX_SIDE = 4096;
constexpr uint32_t PICTURE_MAX_PIXELS = 3072 * 3072;
constexpr size_t PICTURE_MAX_BYTES = 10 * 1024 * 1024;

constexpr int PICTURE_MAX_SIZE = 360;  // Of the square that comes out, which is the whole screen

// `pixels` gets size * size values in RGB565, as LVGL draws them. The longer sides of a picture that is not square are
// cut off evenly. False if it is not a picture that can be used, and then `pixels` may hold anything.
// `pause` is called again and again, so that a long decode can let other tasks run.
// Throws std::bad_alloc if there is too little memory.
bool Picture_Decode(PictureStream& stream, int size, uint16_t* pixels, const std::function<void()>& pause);
