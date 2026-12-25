#include "PictureDecoder.h"

#include <algorithm>
#include <cstring>

#include "PictureParts.h"

// Uses only standard C++, so tests/ can run it on a PC.

bool PictureBytes::More() {
    if (total > PICTURE_MAX_BYTES) {
        return false;
    }
    length = std::min(stream.Read(part.data(), part.size()), part.size());
    at = 0;
    total += length;
    return length > 0 && total <= PICTURE_MAX_BYTES;
}

bool PictureBytes::Read(uint8_t* buffer, size_t count) {
    while (count > 0) {
        if (at == length && !More()) {
            return false;
        }
        const size_t some = std::min(count, length - at);
        memcpy(buffer, part.data() + at, some);
        buffer += some;
        at += some;
        count -= some;
    }
    return true;
}

bool PictureBytes::Skip(size_t count) {
    while (count > 0) {
        if (at == length && !More()) {
            return false;
        }
        const size_t some = std::min(count, length - at);
        at += some;
        count -= some;
    }
    return true;
}

// Distances are counted in 1 / side of a pixel of the result, in which each pixel of the picture is `size` wide and each
// pixel of the result `side`. So all sums are exact: at most 255 * side * side, which fits 32 bits up to a side of 4096
static_assert(PICTURE_MAX_SIDE <= 4096, "The sums of SquareCanvas would overflow");

SquareCanvas::SquareCanvas(uint32_t width, uint32_t height, int size)
    : size(static_cast<uint32_t>(size)), side(std::min(width, height)), left((width - side) / 2),
      top((height - side) / 2), sums(static_cast<size_t>(size) * static_cast<size_t>(size) * 3) {}

void SquareCanvas::Add(uint32_t x, uint32_t y, uint8_t red, uint8_t green, uint8_t blue) {
    x -= left;  // What is left of the square becomes huge
    y -= top;
    if (x >= side || y >= side) {
        return;
    }
    const uint32_t from_x = x * size;
    const uint32_t to_x = from_x + size;
    const uint32_t from_y = y * size;
    const uint32_t to_y = from_y + size;
    const uint32_t first_column = from_x / side;
    for (uint32_t row = from_y / side; row * side < to_y; row++) {
        const uint32_t height = std::min(to_y, (row + 1) * side) - std::max(from_y, row * side);
        for (uint32_t column = first_column; column * side < to_x; column++) {
            const uint32_t area = height * (std::min(to_x, (column + 1) * side) - std::max(from_x, column * side));
            uint32_t* sum = &sums[(static_cast<size_t>(row) * size + column) * 3];
            sum[0] += red * area;
            sum[1] += green * area;
            sum[2] += blue * area;
        }
    }
}

void SquareCanvas::Finish(uint16_t* pixels) const {
    const uint32_t whole = side * side;
    for (size_t i = 0; i < static_cast<size_t>(size) * size; i++) {
        const uint32_t red = (sums[i * 3] + whole / 2) / whole;
        const uint32_t green = (sums[i * 3 + 1] + whole / 2) / whole;
        const uint32_t blue = (sums[i * 3 + 2] + whole / 2) / whole;
        pixels[i] = static_cast<uint16_t>((red * 31 + 127) / 255 << 11 | (green * 63 + 127) / 255 << 5 |
                                          (blue * 31 + 127) / 255);
    }
}

bool Picture_Decode(PictureStream& stream, int size, uint16_t* pixels, const std::function<void()>& pause) {
    if (size < 1 || size > PICTURE_MAX_SIZE) {
        return false;
    }
    PictureBytes bytes(stream);
    uint8_t start[8] = {};
    if (!bytes.Read(start, 2)) {
        return false;
    }
    if (start[0] == 0xFF && start[1] == 0xD8) {
        return Jpeg_Decode(bytes, size, pixels, pause);
    }
    static const uint8_t PNG[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (bytes.Read(start + 2, 6) && memcmp(start, PNG, sizeof(PNG)) == 0) {
        return Png_Decode(bytes, size, pixels, pause);
    }
    return false;
}
