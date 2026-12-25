// The JPEG part of PictureDecoder.h: baseline and progressive JPEG with Huffman coding, as in ITU-T T.81.
//
// A big picture is made smaller while it is decoded: of each block of 8 x 8 pixels only the n x n lowest frequencies are
// kept and turned into n x n pixels, with n of 1, 2, 4 or 8. So the memory goes by the size that is wanted rather than
// by the size of the picture. A progressive JPEG sends each block in several passes, so its frequencies are all kept
// until the end.

#include <algorithm>
#include <cmath>
#include <cstring>

#include "PictureParts.h"

namespace {

// What a progressive JPEG may take for the frequencies of its blocks. With more, it is made smaller than wanted
constexpr size_t COEFFICIENT_LIMIT = 2 * 1024 * 1024;
// What the decoded picture may take, before it is resized. Only a very long or wide one needs much
constexpr size_t PLANE_LIMIT = 3 * 1024 * 1024;
constexpr int MAX_SCANS = 128;  // Each goes over the whole picture, and 10 are usual
constexpr int MAX_HUFFMAN_TABLES = 1024;  // Each takes time to build, and a few for each scan are usual
constexpr double PI = 3.14159265358979323846;

// Where each coefficient goes in its block, in the order that they are stored in
constexpr uint8_t ZIGZAG[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

constexpr int FAST_BITS = 9;

struct Huffman {
    uint16_t fast[1 << FAST_BITS];  // For codes of up to FAST_BITS: length << 8 | value. 0 for longer ones
    int32_t above[17];              // The first number that is no code of this length
    int32_t offset[17];             // From a code of this length to the index of its value
    uint8_t values[256];
    bool defined;
};

struct Component {
    uint8_t id = 0;
    uint8_t across = 0, down = 0;  // How many blocks of it there are in each unit of the picture
    uint8_t table = 0;             // Of quantization
    uint8_t dc = 0, ac = 0;        // Huffman tables of the scan
    bool started = false;          // Its quantization table was taken, at its first scan
    bool complete = false;         // Its DC coefficients were read
    int32_t previous = 0;          // DC coefficient of the block before
    uint32_t width = 0, height = 0;                // In blocks, as it is stored by itself
    uint32_t stored_width = 0, stored_height = 0;  // In blocks, filled up to whole units
    uint16_t quantization[64] = {};
    PsramVector<int16_t> coefficients;  // Progressive: n * n of each block
    PsramVector<uint64_t> nonzero;      // Progressive: which of the 64 are not zero, in the order of the file
    PsramVector<uint8_t> samples;       // The decoded picture
};

struct Tables {
    Huffman dc[4];
    Huffman ac[4];
    uint16_t quantization[4][64];
    bool has_quantization[4];
};

class Jpeg {
    public:
        Jpeg(PictureBytes& bytes, int size, const std::function<void()>& pause)
            : bytes(bytes), size(size), pause(pause), tables(1) {}

        bool Decode(uint16_t* pixels);

    private:
        // ---- Markers ----

        // The next marker, past anything that comes before it. -1 at the end
        int Marker();
        int Byte() { return bytes.Next(); }
        int Word() {
            const int upper = Byte();
            const int lower = Byte();
            return upper < 0 || lower < 0 ? -1 : upper << 8 | lower;
        }
        bool Quantization_Segment(int length);
        bool Huffman_Segment(int length);
        bool Frame(int marker, int length);
        bool Scan(int length);

        // ---- Bits ----

        void Fill();
        void Drop(int number);
        uint32_t Peek(int number) { return buffer >> (32 - number); }
        int32_t Receive(int number);  // Up to 16 bits
        // Receive and then read as a number with a sign
        int32_t Extended(int number);
        int Symbol(const Huffman& table);  // -1 if there is no such code
        void Start_Bits();

        // ---- Blocks ----

        bool Baseline_Block(Component& component, uint32_t x, uint32_t y);
        bool Dc_Block(Component& component, int16_t* coefficients);
        bool Ac_First(Component& component, int16_t* coefficients, uint64_t& nonzero);
        bool Ac_Refine(Component& component, int16_t* coefficients, uint64_t& nonzero);
        void Refine(int16_t* coefficients, int k);
        void Transform(const int32_t* block, Component& component, uint32_t x, uint32_t y);
        bool Restart();
        bool Skip_Data();
        bool Finish(uint16_t* pixels);

        PictureBytes& bytes;
        const int size;
        const std::function<void()>& pause;
        PsramVector<Tables> tables;  // One. In PSRAM, as it is too big for the stack

        uint32_t width = 0;
        uint32_t height = 0;
        bool progressive = false;
        Component components[4] = {};
        int count = 0;  // Of components. 0 until the frame header was read
        uint32_t units_across = 0;
        uint32_t units_down = 0;
        uint32_t most_across = 1;
        uint32_t most_down = 1;
        int n = 8;  // Pixels each way that a block is decoded to
        int restart_interval = 0;
        int huffman_tables = 0;  // Built so far
        int adobe = -1;  // What Adobe says the colours are, or -1 if it says nothing
        int32_t basis[8][8] = {};

        // Of the scan
        int first = 0, last = 0, high = 0, low = 0;  // Which coefficients, and which bits of them
        uint32_t ends = 0;  // Blocks that are to have no more coefficients

        uint32_t buffer = 0;  // The next bits, from the top
        int bits = 0;         // How many are in it
        int padding = 0;      // How many of those are not from the file, after its end or before a marker
        int marker = 0;       // That ended the bits, or 0
        bool overrun = false;  // Bits were used that the file does not have
};

int Jpeg::Marker() {
    if (marker != 0) {
        const int found = marker;
        marker = 0;
        return found;
    }
    while (true) {
        int byte = Byte();
        while (byte >= 0 && byte != 0xFF) {
            byte = Byte();
        }
        while (byte == 0xFF) {
            byte = Byte();
        }
        if (byte != 0) {  // 0xFF 0x00 is a byte of 0xFF in the data
            return byte;
        }
    }
}

bool Jpeg::Quantization_Segment(int length) {
    while (length > 0) {
        const int kind = Byte();
        if (kind < 0 || (kind >> 4) > 1 || (kind & 15) > 3) {
            return false;
        }
        const bool words = (kind >> 4) == 1;
        length -= 1 + (words ? 128 : 64);
        if (length < 0) {
            return false;
        }
        for (int i = 0; i < 64; i++) {
            const int value = words ? Word() : Byte();
            if (value < 0) {
                return false;
            }
            tables[0].quantization[kind & 15][ZIGZAG[i]] = static_cast<uint16_t>(value);
        }
        tables[0].has_quantization[kind & 15] = true;
    }
    return true;
}

bool Jpeg::Huffman_Segment(int length) {
    while (length > 0) {
        const int kind = Byte();
        if (kind < 0 || (kind >> 4) > 1 || (kind & 15) > 3 || ++huffman_tables > MAX_HUFFMAN_TABLES) {
            return false;
        }
        uint8_t counts[16];
        if (!bytes.Read(counts, sizeof(counts))) {
            return false;
        }
        int total = 0;
        for (const uint8_t codes : counts) {
            total += codes;
        }
        length -= 17 + total;
        Huffman& table = (kind >> 4) == 0 ? tables[0].dc[kind & 15] : tables[0].ac[kind & 15];
        if (length < 0 || total > 256 || !bytes.Read(table.values, total)) {
            return false;
        }
        // Codes are numbers that count up, and get one bit longer from each length to the next
        memset(table.fast, 0, sizeof(table.fast));
        int32_t code = 0;
        int index = 0;
        for (int bits_of_code = 1; bits_of_code <= 16; bits_of_code++) {
            table.offset[bits_of_code] = index - code;
            for (int i = 0; i < counts[bits_of_code - 1]; i++, code++, index++) {
                if (code >= (1 << bits_of_code)) {
                    return false;  // More codes than there can be
                }
                if (bits_of_code <= FAST_BITS) {
                    const int spare = FAST_BITS - bits_of_code;
                    std::fill_n(table.fast + (code << spare), 1 << spare,
                                static_cast<uint16_t>(bits_of_code << 8 | table.values[index]));
                }
            }
            table.above[bits_of_code] = code;
            code <<= 1;
        }
        table.defined = true;
    }
    return true;
}

bool Jpeg::Frame(int type, int length) {
    if (count != 0 || length < 6 || Byte() != 8) {  // Only 8 bits per sample
        return false;
    }
    progressive = type == 0xC2;
    const int lines = Word();
    const int columns = Word();
    const int number = Byte();
    if (lines < 1 || columns < 1 || (number != 1 && number != 3 && number != 4) || length != 6 + number * 3) {
        return false;
    }
    width = columns;
    height = lines;
    if (width > PICTURE_MAX_SIDE || height > PICTURE_MAX_SIDE || width * height > PICTURE_MAX_PIXELS) {
        return false;
    }
    for (int i = 0; i < number; i++) {
        Component& component = components[i];
        const int id = Byte();
        const int sampling = Byte();
        const int table = Byte();
        if (id < 0 || sampling < 0 || table < 0 || table > 3) {
            return false;
        }
        component.id = static_cast<uint8_t>(id);
        component.across = static_cast<uint8_t>(sampling >> 4);
        component.down = static_cast<uint8_t>(sampling & 15);
        component.table = static_cast<uint8_t>(table);
        if (component.across < 1 || component.across > 4 || component.down < 1 || component.down > 4) {
            return false;
        }
        // A picture of one component is stored block by block, whatever it says
        if (number == 1) {
            component.across = component.down = 1;
        }
        most_across = std::max<uint32_t>(most_across, component.across);
        most_down = std::max<uint32_t>(most_down, component.down);
    }
    count = number;
    units_across = (width + most_across * 8 - 1) / (most_across * 8);
    units_down = (height + most_down * 8 - 1) / (most_down * 8);
    for (int i = 0; i < count; i++) {
        Component& component = components[i];
        component.width = ((width * component.across + most_across - 1) / most_across + 7) / 8;
        component.height = ((height * component.down + most_down - 1) / most_down + 7) / 8;
        component.stored_width = units_across * component.across;
        component.stored_height = units_down * component.down;
    }

    // As small as it can be and still have at least the pixels that are wanted
    const uint32_t shorter = std::min(width, height);
    n = 1;
    while (n < 8 && (shorter * n + 7) / 8 < static_cast<uint32_t>(size)) {
        n *= 2;
    }
    size_t blocks = 0;
    for (int i = 0; i < count; i++) {
        blocks += static_cast<size_t>(components[i].stored_width) * components[i].stored_height;
    }
    const auto too_much = [&] {
        return blocks * n * n > PLANE_LIMIT ||
               (progressive && blocks * (n * n * sizeof(int16_t) + (n > 1 ? sizeof(uint64_t) : 0)) > COEFFICIENT_LIMIT);
    };
    while (n > 1 && too_much()) {
        n /= 2;
    }
    if (too_much()) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        Component& component = components[i];
        const size_t its_blocks = static_cast<size_t>(component.stored_width) * component.stored_height;
        component.samples.resize(its_blocks * n * n);
        if (progressive) {
            component.coefficients.resize(its_blocks * n * n);
            if (n > 1) {
                component.nonzero.resize(its_blocks);
            }
        }
    }
    // The inverse cosine transform, for n pixels from the n lowest frequencies
    for (int x = 0; x < n; x++) {
        for (int u = 0; u < n; u++) {
            const double scale = (u == 0 ? std::sqrt(0.5) : 1.0) / 2;
            basis[x][u] = static_cast<int32_t>(std::lround(4096 * scale * std::cos((2 * x + 1) * u * PI / (2 * n))));
        }
    }
    return true;
}

// At least 25 bits. After the end of the data, zeros that are counted in `padding`
void Jpeg::Fill() {
    while (bits <= 24) {
        int byte = marker != 0 ? -1 : Byte();
        if (byte == 0xFF) {
            int next = Byte();
            while (next == 0xFF) {
                next = Byte();
            }
            if (next != 0) {  // A marker, which ends the data
                marker = next < 0 ? 0 : next;
                byte = -1;
            }
        }
        if (byte < 0) {
            byte = 0;
            padding += 8;
        }
        buffer |= static_cast<uint32_t>(byte) << (24 - bits);
        bits += 8;
    }
}

void Jpeg::Drop(int number) {
    buffer <<= number;
    bits -= number;
    if (bits < padding) {
        overrun = true;
        padding = bits;
    }
}

int32_t Jpeg::Receive(int number) {
    if (number == 0) {
        return 0;
    }
    Fill();
    const int32_t value = static_cast<int32_t>(Peek(number));
    Drop(number);
    return value;
}

int32_t Jpeg::Extended(int number) {
    const int32_t value = Receive(number);
    return number > 0 && value < (1 << (number - 1)) ? value - (1 << number) + 1 : value;
}

int Jpeg::Symbol(const Huffman& table) {
    Fill();
    const uint16_t found = table.fast[Peek(FAST_BITS)];
    if (found != 0) {
        Drop(found >> 8);
        return found & 0xFF;
    }
    for (int length = FAST_BITS + 1; length <= 16; length++) {
        const int32_t code = static_cast<int32_t>(Peek(length));
        if (code < table.above[length]) {
            const int32_t index = code + table.offset[length];
            if (index < 0 || index > 255) {
                return -1;
            }
            Drop(length);
            return table.values[index];
        }
    }
    return -1;
}

void Jpeg::Start_Bits() {
    buffer = 0;
    bits = 0;
    padding = 0;
    ends = 0;
    for (Component& component : components) {
        component.previous = 0;
    }
}

bool Jpeg::Restart() {
    const int found = Marker();
    Start_Bits();
    return found >= 0xD0 && found <= 0xD7;
}

// Past the data of a scan, to the marker that follows it
bool Jpeg::Skip_Data() {
    do {
        marker = 0;
        marker = Marker();
    } while (marker >= 0xD0 && marker <= 0xD7);
    return marker > 0;
}

static int32_t Limit(int64_t value, int32_t limit) {
    return static_cast<int32_t>(std::clamp<int64_t>(value, -limit, limit - 1));
}

// Turns n * n frequencies into the pixels of the block at x, y. The limits, which no real picture reaches, keep a
// damaged one from overflowing
void Jpeg::Transform(const int32_t* block, Component& component, uint32_t x, uint32_t y) {
    int32_t half[64];
    for (int u = 0; u < n; u++) {  // Down each column
        for (int row = 0; row < n; row++) {
            int32_t sum = 0;
            for (int v = 0; v < n; v++) {
                sum += basis[row][v] * block[v * n + u];
            }
            half[row * n + u] = Limit((sum + 256) >> 9, 1 << 16);
        }
    }
    const size_t stride = static_cast<size_t>(component.stored_width) * n;
    uint8_t* out = &component.samples[y * n * stride + static_cast<size_t>(x) * n];
    for (int row = 0; row < n; row++, out += stride) {  // Then along each row
        for (int column = 0; column < n; column++) {
            int32_t sum = 1 << 14;
            for (int u = 0; u < n; u++) {
                sum += basis[column][u] * half[row * n + u];
            }
            out[column] = static_cast<uint8_t>(std::clamp<int32_t>((sum >> 15) + 128, 0, 255));
        }
    }
}

bool Jpeg::Baseline_Block(Component& component, uint32_t x, uint32_t y) {
    int32_t block[64] = {};  // n * n
    const int length = Symbol(tables[0].dc[component.dc]);
    if (length < 0 || length > 15) {
        return false;
    }
    component.previous = Limit(component.previous + Extended(length), 1 << 15);
    block[0] = Limit(static_cast<int64_t>(component.previous) * component.quantization[0], 1 << 15);
    const Huffman& table = tables[0].ac[component.ac];
    for (int k = 1; k < 64; k++) {
        const int symbol = Symbol(table);
        if (symbol < 0) {
            return false;
        }
        const int zeros = symbol >> 4;
        const int bits_of_value = symbol & 15;
        if (bits_of_value == 0) {
            if (zeros != 15) {
                break;  // The rest is zero
            }
            k += 15;
            continue;
        }
        k += zeros;
        if (k > 63) {
            return false;
        }
        const int32_t value = Extended(bits_of_value);
        const int row = ZIGZAG[k] / 8;
        const int column = ZIGZAG[k] % 8;
        if (row < n && column < n) {
            block[row * n + column] =
                Limit(static_cast<int64_t>(value) * component.quantization[ZIGZAG[k]], 1 << 15);
        }
    }
    Transform(block, component, x, y);
    return !overrun;
}

bool Jpeg::Dc_Block(Component& component, int16_t* coefficients) {
    if (high != 0) {  // One more bit
        if (Receive(1) != 0) {
            coefficients[0] = static_cast<int16_t>(coefficients[0] | 1 << low);
        }
        return !overrun;
    }
    const int length = Symbol(tables[0].dc[component.dc]);
    if (length < 0 || length > 15) {
        return false;
    }
    component.previous = Limit(component.previous + Extended(length), 1 << 15);
    coefficients[0] = static_cast<int16_t>(Limit(static_cast<int64_t>(component.previous) * (int64_t{1} << low), 1 << 15));
    return !overrun;
}

// Where coefficient k is kept, or -1 if it is one that is not wanted
static int Kept(int k, int n) {
    const int row = ZIGZAG[k] / 8;
    const int column = ZIGZAG[k] % 8;
    return row < n && column < n ? row * n + column : -1;
}

bool Jpeg::Ac_First(Component& component, int16_t* coefficients, uint64_t& nonzero) {
    if (ends > 0) {
        ends--;
        return true;
    }
    for (int k = first; k <= last; k++) {
        const int symbol = Symbol(tables[0].ac[component.ac]);
        if (symbol < 0) {
            return false;
        }
        const int zeros = symbol >> 4;
        const int bits_of_value = symbol & 15;
        if (bits_of_value == 0) {
            if (zeros != 15) {  // This block and some after it have no more
                ends = (1u << zeros) + Receive(zeros) - 1;
                break;
            }
            k += 15;
            continue;
        }
        k += zeros;
        if (k > last) {
            return false;
        }
        const int32_t value = Limit(static_cast<int64_t>(Extended(bits_of_value)) * (int64_t{1} << low), 1 << 15);
        nonzero |= 1ull << k;
        const int at = Kept(k, n);
        if (at >= 0) {
            coefficients[at] = static_cast<int16_t>(value);
        }
    }
    return !overrun;
}

// One more bit for a coefficient that was not zero before
void Jpeg::Refine(int16_t* coefficients, int k) {
    if (Receive(1) == 0) {
        return;
    }
    const int at = Kept(k, n);
    const int32_t bit = 1 << low;
    if (at >= 0 && (coefficients[at] & bit) == 0) {
        coefficients[at] = static_cast<int16_t>(Limit(coefficients[at] + (coefficients[at] >= 0 ? bit : -bit), 1 << 15));
    }
}

bool Jpeg::Ac_Refine(Component& component, int16_t* coefficients, uint64_t& nonzero) {
    int k = first;
    if (ends == 0) {
        for (; k <= last; k++) {
            const int symbol = Symbol(tables[0].ac[component.ac]);
            if (symbol < 0) {
                return false;
            }
            int zeros = symbol >> 4;
            int32_t value = 0;  // Of a coefficient that now stops being zero
            if ((symbol & 15) != 0) {
                if ((symbol & 15) != 1) {
                    return false;
                }
                value = Receive(1) != 0 ? 1 << low : -(1 << low);
            } else if (zeros != 15) {
                ends = (1u << zeros) + Receive(zeros);
                break;
            }
            // Pass `zeros` coefficients that are zero, refining the others on the way
            for (; k <= last; k++) {
                if ((nonzero >> k & 1) != 0) {
                    Refine(coefficients, k);
                } else if (zeros-- == 0) {
                    break;
                }
            }
            if (value != 0) {
                if (k > last) {
                    return false;
                }
                nonzero |= 1ull << k;
                const int at = Kept(k, n);
                if (at >= 0) {
                    coefficients[at] = static_cast<int16_t>(value);
                }
            }
        }
    }
    if (ends > 0) {
        for (; k <= last; k++) {
            if ((nonzero >> k & 1) != 0) {
                Refine(coefficients, k);
            }
        }
        ends--;
    }
    return !overrun;
}

bool Jpeg::Scan(int length) {
    const int number = Byte();
    if (count == 0 || number < 1 || number > count || length != 4 + number * 2) {
        return false;
    }
    Component* scanned[4] = {};
    for (int i = 0; i < number; i++) {
        const int id = Byte();
        const int which = Byte();
        for (int c = 0; c < count; c++) {
            if (components[c].id == id) {
                scanned[i] = &components[c];
            }
        }
        if (scanned[i] == nullptr || which < 0 || (which >> 4) > 3 || (which & 15) > 3) {
            return false;
        }
        scanned[i]->dc = static_cast<uint8_t>(which >> 4);
        scanned[i]->ac = static_cast<uint8_t>(which & 15);
    }
    first = Byte();
    last = Byte();
    const int approximation = Byte();
    if (first < 0 || last < 0 || approximation < 0) {
        return false;
    }
    high = approximation >> 4;
    low = approximation & 15;
    if (!progressive) {
        first = 0;
        last = 63;
        high = low = 0;
    } else if (low > 13 || (first == 0 ? last != 0 : (number != 1 || last < first || last > 63))) {
        return false;
    }
    for (int i = 0; i < number; i++) {
        Component& component = *scanned[i];
        const bool needs_dc = first == 0 && high == 0;
        const bool needs_ac = last > 0;
        if ((needs_dc && !tables[0].dc[component.dc].defined) || (needs_ac && !tables[0].ac[component.ac].defined)) {
            return false;
        }
        if (!component.started) {
            if (!tables[0].has_quantization[component.table]) {
                return false;
            }
            memcpy(component.quantization, tables[0].quantization[component.table], sizeof(component.quantization));
            component.started = true;
        }
    }
    if (progressive && n == 1 && first > 0) {
        return Skip_Data();  // Only the DC coefficients are wanted
    }

    marker = 0;
    Start_Bits();
    overrun = false;
    // A scan of one component goes over its blocks, one of several over units that have blocks of each
    const bool single = number == 1;
    const uint32_t across = single ? scanned[0]->width : units_across;
    const uint32_t down = single ? scanned[0]->height : units_down;
    uint32_t done = 0;
    for (uint32_t row = 0; row < down; row++) {
        for (uint32_t column = 0; column < across; column++, done++) {
            if (restart_interval > 0 && done > 0 && done % restart_interval == 0 && !Restart()) {
                return false;
            }
            for (int i = 0; i < number; i++) {
                Component& component = *scanned[i];
                const int wide = single ? 1 : component.across;
                const int tall = single ? 1 : component.down;
                for (int b = 0; b < wide * tall; b++) {
                    const uint32_t x = column * wide + b % wide;
                    const uint32_t y = row * tall + b / wide;
                    bool good = false;
                    if (!progressive) {
                        good = Baseline_Block(component, x, y);
                    } else {
                        const size_t block = static_cast<size_t>(y) * component.stored_width + x;
                        int16_t* coefficients = &component.coefficients[block * n * n];
                        uint64_t unused = 0;
                        uint64_t& nonzero = n > 1 ? component.nonzero[block] : unused;
                        if (first == 0) {
                            good = Dc_Block(component, coefficients);
                        } else if (high == 0) {
                            good = Ac_First(component, coefficients, nonzero);
                        } else {
                            good = Ac_Refine(component, coefficients, nonzero);
                        }
                    }
                    if (!good) {
                        return false;
                    }
                }
            }
        }
        pause();
    }
    for (int i = 0; i < number; i++) {
        scanned[i]->complete = scanned[i]->complete || first == 0;
    }
    return true;
}

bool Jpeg::Finish(uint16_t* pixels) {
    for (int i = 0; i < count; i++) {
        Component& component = components[i];
        if (!component.complete) {
            return false;
        }
        if (!progressive) {
            continue;
        }
        for (uint32_t y = 0; y < component.stored_height; y++) {
            for (uint32_t x = 0; x < component.stored_width; x++) {
                const int16_t* coefficients =
                    &component.coefficients[(static_cast<size_t>(y) * component.stored_width + x) * n * n];
                int32_t block[64] = {};
                for (int row = 0; row < n; row++) {
                    for (int column = 0; column < n; column++) {
                        block[row * n + column] = Limit(static_cast<int64_t>(coefficients[row * n + column]) *
                                                            component.quantization[row * 8 + column],
                                                        1 << 15);
                    }
                }
                Transform(block, component, x, y);
            }
            pause();
        }
        PsramVector<int16_t>().swap(component.coefficients);
    }

    // To colours, and into the square
    const uint32_t wide = (width * n + 7) / 8;
    const uint32_t tall = (height * n + 7) / 8;
    SquareCanvas canvas(wide, tall, size);
    const bool rgb = count == 3 && (adobe == 0 || (adobe < 0 && components[0].id == 'R' && components[1].id == 'G' &&
                                                   components[2].id == 'B'));
    for (uint32_t y = canvas.Top(); y < canvas.Top() + canvas.Side(); y++) {
        const uint8_t* lines[4] = {};
        for (int i = 0; i < count; i++) {
            const Component& component = components[i];
            lines[i] = &component.samples[static_cast<size_t>(y * component.down / most_down) *
                                          component.stored_width * n];
        }
        for (uint32_t x = canvas.Left(); x < canvas.Left() + canvas.Side(); x++) {
            int32_t value[4] = {};
            for (int i = 0; i < count; i++) {
                value[i] = lines[i][x * components[i].across / most_across];
            }
            int32_t red = value[0];
            int32_t green = count == 1 ? value[0] : value[1];
            int32_t blue = count == 1 ? value[0] : value[2];
            if (count > 1 && !rgb && !(count == 4 && adobe != 2)) {  // From YCbCr
                const int32_t light = (value[0] << 16) + 32768;
                const int32_t cb = value[1] - 128;
                const int32_t cr = value[2] - 128;
                red = std::clamp<int32_t>((light + 91881 * cr) >> 16, 0, 255);
                green = std::clamp<int32_t>((light - 22554 * cb - 46802 * cr) >> 16, 0, 255);
                blue = std::clamp<int32_t>((light + 116130 * cb) >> 16, 0, 255);
            }
            if (count == 4) {  // Cyan, magenta, yellow and black, which Adobe's programs store the other way round
                if (adobe == 2 || adobe < 0) {
                    red = 255 - red;
                    green = 255 - green;
                    blue = 255 - blue;
                }
                const int32_t black = adobe >= 0 ? value[3] : 255 - value[3];
                red = (red * black + 127) / 255;
                green = (green * black + 127) / 255;
                blue = (blue * black + 127) / 255;
            }
            canvas.Add(x, y, static_cast<uint8_t>(red), static_cast<uint8_t>(green), static_cast<uint8_t>(blue));
        }
        pause();
    }
    canvas.Finish(pixels);
    return true;
}

bool Jpeg::Decode(uint16_t* pixels) {
    int scans = 0;
    while (true) {
        const int type = Marker();
        if (type < 0) {
            return false;  // The file ends too soon
        }
        if (type == 0xD9) {  // The end
            return count > 0 && Finish(pixels);
        }
        if (type == 0x01 || (type >= 0xD0 && type <= 0xD8)) {  // Without a length
            continue;
        }
        const int length = Word() - 2;
        if (length < 0) {
            return false;
        }
        if (type == 0xC0 || type == 0xC1 || type == 0xC2) {
            if (!Frame(type, length)) {
                return false;
            }
        } else if (type == 0xC4) {
            if (!Huffman_Segment(length)) {
                return false;
            }
        } else if (type == 0xDB) {
            if (!Quantization_Segment(length)) {
                return false;
            }
        } else if (type == 0xDD) {
            if (length != 2) {
                return false;
            }
            restart_interval = Word();
        } else if (type == 0xDA) {
            if (++scans > MAX_SCANS || !Scan(length)) {
                return false;
            }
            // A baseline picture is done once every component was read, with or without the marker for the end
            if (!progressive &&
                std::all_of(components, components + count, [](const Component& c) { return c.complete; })) {
                return Finish(pixels);
            }
        } else if (type == 0xEE && length >= 12) {
            uint8_t segment[12];
            if (!bytes.Read(segment, sizeof(segment)) || !bytes.Skip(length - sizeof(segment))) {
                return false;
            }
            if (memcmp(segment, "Adobe", 5) == 0) {
                adobe = segment[11];
            }
        } else if ((type >= 0xC0 && type <= 0xCF && type != 0xC8) || !bytes.Skip(length)) {
            return false;  // Also the kinds of JPEG that are hardly ever used, such as arithmetic coding
        }
    }
}

}  // namespace

bool Jpeg_Decode(PictureBytes& bytes, int size, uint16_t* pixels, const std::function<void()>& pause) {
    return Jpeg(bytes, size, pause).Decode(pixels);  // Its big parts are in PSRAM, so it is small
}
