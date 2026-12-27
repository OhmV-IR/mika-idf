// What the picture decoders share. For PictureDecoder.cpp, JpegDecoder.cpp and PngDecoder.cpp only, everything else
// uses PictureDecoder.h.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>

#include "PictureDecoder.h"
#include "PsramAllocator.h"

// The bytes of a picture, one at a time
class PictureBytes {
    public:
        explicit PictureBytes(PictureStream& stream) : stream(stream), part(PART) {}

        // -1 at the end, or if the picture has more than PICTURE_MAX_BYTES
        int Next() {
            if (at == length && !More()) {
                return -1;
            }
            return part[at++];
        }

        // False unless all of it was there
        bool Read(uint8_t* buffer, size_t count);
        bool Skip(size_t count);

    private:
        static constexpr size_t PART = 4096;

        bool More();

        PictureStream& stream;
        PsramVector<uint8_t> part;
        size_t at = 0;
        size_t length = 0;
        size_t total = 0;
};

// Shrinks or grows the square in the middle of a picture to size * size pixels. Each of them is the average of what it
// covers, and the pixels of the picture can be added in any order.
class SquareCanvas {
    public:
        SquareCanvas(uint32_t width, uint32_t height, int size);

        // The part of the picture that shows: from left and top, this many pixels each way
        uint32_t Left() const { return left; }
        uint32_t Top() const { return top; }
        uint32_t Side() const { return side; }

        // One pixel of the picture. Each may be added once. Those outside the square are ignored
        void Add(uint32_t x, uint32_t y, uint8_t red, uint8_t green, uint8_t blue);

        // Writes size * size pixels in RGB565
        void Finish(uint16_t* pixels) const;

    private:
        const uint32_t size;
        const uint32_t side;
        const uint32_t left;
        const uint32_t top;
        PsramVector<uint32_t> sums;  // Red, green and blue of each pixel, by the area that each covers
};

// The stream is past the two bytes that every JPEG starts with
bool Jpeg_Decode(PictureBytes& bytes, int size, uint16_t* pixels, const std::function<void()>& pause);

// The stream is past the eight bytes that every PNG starts with
bool Png_Decode(PictureBytes& bytes, int size, uint16_t* pixels, const std::function<void()>& pause);
