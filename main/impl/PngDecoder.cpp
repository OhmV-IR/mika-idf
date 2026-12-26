// The PNG part of PictureDecoder.h, as in the PNG specification (ISO/IEC 15948), with its own inflate (RFC 1950 and
// 1951). The picture goes by one line at a time, so only two lines and the last 32 KB of them are in memory.

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "PictureParts.h"

namespace {

constexpr uint32_t Chunk_Name(char a, char b, char c, char d) {
    return static_cast<uint32_t>(a) << 24 | static_cast<uint32_t>(b) << 16 | static_cast<uint32_t>(c) << 8 |
           static_cast<uint32_t>(d);
}
constexpr uint32_t IHDR = Chunk_Name('I', 'H', 'D', 'R');
constexpr uint32_t PLTE = Chunk_Name('P', 'L', 'T', 'E');
constexpr uint32_t TRNS = Chunk_Name('t', 'R', 'N', 'S');
constexpr uint32_t IDAT = Chunk_Name('I', 'D', 'A', 'T');

// Not a lambda, which cppcheck cannot read
constexpr std::array<uint32_t, 256> Crc_Table() {
    std::array<uint32_t, 256> table = {};
    for (uint32_t i = 0; i < table.size(); i++) {
        uint32_t value = i;
        for (int bit = 0; bit < 8; bit++) {
            value = value >> 1 ^ ((value & 1) != 0 ? 0xEDB88320u : 0);
        }
        table[i] = value;
    }
    return table;
}
constexpr std::array<uint32_t, 256> CRC = Crc_Table();

// The chunks that a PNG is made of. Each ends with a checksum of its name and data
class Chunks {
    public:
        explicit Chunks(PictureBytes& bytes) : bytes(bytes) {}

        // Reads the start of the next chunk
        bool Next() {
            uint8_t header[8];
            if (!bytes.Read(header, sizeof(header))) {
                return false;
            }
            left = Number(header);
            name = Number(header + 4);
            crc = 0xFFFFFFFF;
            for (int i = 4; i < 8; i++) {
                Check(header[i]);
            }
            return left <= PICTURE_MAX_BYTES;
        }

        // The next byte of the chunk, or -1
        int Byte() {
            if (left == 0) {
                return -1;
            }
            const int byte = bytes.Next();
            if (byte >= 0) {
                left--;
                Check(static_cast<uint8_t>(byte));
            }
            return byte;
        }

        bool Read(uint8_t* buffer, uint32_t count) {
            for (uint32_t i = 0; i < count; i++) {
                const int byte = Byte();
                if (byte < 0) {
                    return false;
                }
                buffer[i] = static_cast<uint8_t>(byte);
            }
            return true;
        }

        // Reads the rest of the chunk. True if it was not damaged
        bool End() {
            while (left > 0) {
                if (Byte() < 0) {
                    return false;
                }
            }
            uint8_t sum[4];
            return bytes.Read(sum, sizeof(sum)) && Number(sum) == ~crc;
        }

        // Goes past a chunk that is not needed
        bool Skip() { return bytes.Skip(static_cast<size_t>(left) + 4); }

        static uint32_t Number(const uint8_t* data) {
            return static_cast<uint32_t>(data[0]) << 24 | static_cast<uint32_t>(data[1]) << 16 |
                   static_cast<uint32_t>(data[2]) << 8 | data[3];
        }

        uint32_t name = 0;
        uint32_t left = 0;  // Of the data

    private:
        void Check(uint8_t byte) { crc = crc >> 8 ^ CRC[(crc ^ byte) & 0xFF]; }

        PictureBytes& bytes;
        uint32_t crc = 0;
};

constexpr int FAST_BITS = 9;
constexpr int LONGEST = 15;  // Bits of a code

// A code of deflate, in which shorter codes stand for what comes more often
struct Code {
    uint16_t fast[1 << FAST_BITS];  // For codes of up to FAST_BITS: length << 9 | symbol. 0 for longer ones
    uint16_t counts[LONGEST + 1];   // How many codes have each length
    uint16_t symbols[288];          // In the order of their codes

    // False if there are more codes of some length than there can be
    bool Make(const uint8_t* lengths, int number) {
        memset(counts, 0, sizeof(counts));
        memset(fast, 0, sizeof(fast));
        for (int i = 0; i < number; i++) {
            counts[lengths[i]]++;
        }
        counts[0] = 0;
        int spare = 1;
        uint16_t offsets[LONGEST + 1] = {};
        uint32_t next[LONGEST + 1] = {};
        uint32_t code = 0;
        for (int length = 1; length <= LONGEST; length++) {
            spare = spare * 2 - counts[length];
            if (spare < 0) {
                return false;
            }
            code = (code + counts[length - 1]) << 1;
            next[length] = code;
            if (length > 1) {
                offsets[length] = static_cast<uint16_t>(offsets[length - 1] + counts[length - 1]);
            }
        }
        for (int symbol = 0; symbol < number; symbol++) {
            const int length = lengths[symbol];
            if (length == 0) {
                continue;
            }
            symbols[offsets[length]++] = static_cast<uint16_t>(symbol);
            const uint32_t its_code = next[length]++;
            if (length <= FAST_BITS) {
                // The bits of a code come first bit first, but are read into the low end
                uint32_t reversed = 0;
                for (int bit = 0; bit < length; bit++) {
                    reversed |= (its_code >> bit & 1) << (length - 1 - bit);
                }
                for (uint32_t i = reversed; i < (1u << FAST_BITS); i += 1u << length) {
                    fast[i] = static_cast<uint16_t>(length << FAST_BITS | symbol);
                }
            }
        }
        return true;
    }
};

struct Codes {
    Code literal;  // Bytes, the end of a block and lengths
    Code distance;
    uint8_t lengths[288 + 32];
};

constexpr uint32_t WINDOW = 32 * 1024;  // How far back deflate can copy from

// A block can take far longer than what it adds to the picture is worth, so a file of very many is refused. Real ones
// have a block for thousands of bytes, and even those that flush after each line stay well below these
constexpr uint32_t MAX_EMPTY_BLOCKS = 16 * 1024;
constexpr uint32_t MAX_OWN_CODES = 32 * 1024;  // Blocks that bring their own codes, for which tables are built

class Png {
    public:
        Png(PictureBytes& bytes, int size, const std::function<void()>& pause)
            : chunks(bytes), size(size), pause(pause) {}

        bool Decode(uint16_t* pixels);

    private:
        bool Header();
        bool Palette();
        bool Transparency();

        // ---- Inflate ----

        // The next byte of the compressed data, which goes over several IDAT chunks. -1 at the end
        int Compressed();
        void Fill(int count);
        bool Bits(int count, uint32_t* value);
        int Symbol(const Code& code);  // -1 if there is no such code
        bool Inflate();
        bool Stored_Block();
        const Codes& Fixed_Codes();
        bool Own_Codes();
        bool Compressed_Block(const Codes& with);
        // Takes one byte of the picture. False if it cannot be used
        bool Put(uint8_t byte);

        // ---- Lines ----

        void Start_Pass();
        bool Line();

        Chunks chunks;
        const int size;
        const std::function<void()>& pause;

        uint32_t width = 0;
        uint32_t height = 0;
        int depth = 0;  // Bits of each sample
        int kind = 0;   // 0 grey, 2 colour, 3 palette, 4 grey with alpha, 6 colour with alpha
        int samples = 0;  // Of each pixel
        bool interlaced = false;
        uint8_t palette[256][4] = {};  // Red, green, blue and alpha
        int colours = 0;
        bool has_clear = false;  // One colour is see-through
        uint16_t clear[3] = {};

        uint32_t buffer = 0;  // The next bits, from the bottom
        int bits = 0;
        bool ended = false;    // There is no more compressed data
        bool damaged = false;  // A chunk of it did not match its checksum

        PsramVector<uint8_t> window;
        uint32_t written = 0;
        PsramVector<Codes> codes;  // Those of the block, and the fixed ones
        bool fixed_made = false;
        PsramVector<uint8_t> line;      // Its filter and then its bytes
        PsramVector<uint8_t> previous;  // The line before, without its filter
        size_t filled = 0;

        int pass = 0;
        uint32_t pass_width = 0;
        uint32_t pass_height = 0;
        uint32_t pass_line = 0;
        uint32_t lines = 0;  // Read so far
        bool done = false;
        std::shared_ptr<SquareCanvas> canvas;  // Made once the size is known
};

bool Png::Header() {
    uint8_t data[13];
    if (!chunks.Next() || chunks.name != IHDR || chunks.left != sizeof(data) || !chunks.Read(data, sizeof(data)) ||
        !chunks.End()) {
        return false;
    }
    width = Chunks::Number(data);
    height = Chunks::Number(data + 4);
    depth = data[8];
    kind = data[9];
    interlaced = data[12] == 1;
    if (width < 1 || height < 1 || width > PICTURE_MAX_SIDE || height > PICTURE_MAX_SIDE ||
        width * height > PICTURE_MAX_PIXELS || data[10] != 0 || data[11] != 0 || data[12] > 1) {
        return false;
    }
    const bool low_depth = depth == 1 || depth == 2 || depth == 4;
    switch (kind) {
        case 0:
            samples = 1;
            return low_depth || depth == 8 || depth == 16;
        case 3:
            samples = 1;
            return low_depth || depth == 8;
        case 2:
            samples = 3;
            break;
        case 4:
            samples = 2;
            break;
        case 6:
            samples = 4;
            break;
        default:
            return false;
    }
    return depth == 8 || depth == 16;
}

bool Png::Palette() {
    if (chunks.left == 0 || chunks.left > 768 || chunks.left % 3 != 0) {
        return false;
    }
    colours = static_cast<int>(chunks.left / 3);
    for (int i = 0; i < colours; i++) {
        if (!chunks.Read(palette[i], 3)) {
            return false;
        }
        palette[i][3] = 255;
    }
    return chunks.End();
}

bool Png::Transparency() {
    uint8_t data[256];
    const uint32_t length = chunks.left;
    if (length > sizeof(data) || !chunks.Read(data, length) || !chunks.End()) {
        return false;
    }
    if (kind == 3) {
        for (uint32_t i = 0; i < length; i++) {
            palette[i][3] = data[i];
        }
    } else if (kind == 0 && length == 2) {
        has_clear = true;
        clear[0] = static_cast<uint16_t>(data[0] << 8 | data[1]);
    } else if (kind == 2 && length == 6) {
        has_clear = true;
        for (int i = 0; i < 3; i++) {
            clear[i] = static_cast<uint16_t>(data[i * 2] << 8 | data[i * 2 + 1]);
        }
    }
    return true;
}

int Png::Compressed() {
    while (!ended && chunks.left == 0) {
        damaged = !chunks.End();
        ended = damaged || !chunks.Next() || chunks.name != IDAT;
    }
    return ended ? -1 : chunks.Byte();
}

// As many bytes as there are, up to `count` bits
void Png::Fill(int count) {
    while (bits < count) {
        const int byte = Compressed();
        if (byte < 0) {
            return;
        }
        buffer |= static_cast<uint32_t>(byte) << bits;
        bits += 8;
    }
}

bool Png::Bits(int count, uint32_t* value) {
    Fill(count);
    if (bits < count) {
        return false;
    }
    *value = buffer & ((1u << count) - 1);
    buffer >>= count;
    bits -= count;
    return true;
}

int Png::Symbol(const Code& code) {
    Fill(LONGEST);
    const uint16_t found = code.fast[buffer & ((1u << FAST_BITS) - 1)];
    if (found != 0 && (found >> FAST_BITS) <= bits) {
        buffer >>= found >> FAST_BITS;
        bits -= found >> FAST_BITS;
        return found & ((1 << FAST_BITS) - 1);
    }
    int value = 0;  // The code so far
    int start = 0;  // The first code of this length
    int index = 0;  // Of its symbol
    for (int length = 1; length <= LONGEST; length++) {
        uint32_t bit = 0;
        if (!Bits(1, &bit)) {
            return -1;
        }
        value |= static_cast<int>(bit);
        const int count = code.counts[length];
        if (value - start < count) {
            return code.symbols[index + value - start];
        }
        index += count;
        start = (start + count) << 1;
        value <<= 1;
    }
    return -1;
}

void Png::Start_Pass() {
    // Interlaced pictures come as seven smaller ones, each with every nth pixel of every nth line
    static constexpr uint8_t COLUMN[7] = {0, 4, 0, 2, 0, 1, 0};
    static constexpr uint8_t ROW[7] = {0, 0, 4, 0, 2, 0, 1};
    static constexpr uint8_t ACROSS[7] = {8, 8, 4, 4, 2, 2, 1};
    static constexpr uint8_t DOWN[7] = {8, 8, 8, 4, 4, 2, 2};
    while (true) {
        if (interlaced) {
            pass_width = (width + ACROSS[pass] - 1 - COLUMN[pass]) / ACROSS[pass];
            pass_height = (height + DOWN[pass] - 1 - ROW[pass]) / DOWN[pass];
        } else {
            pass_width = width;
            pass_height = height;
        }
        if (pass_width > 0 && pass_height > 0) {
            break;
        }
        if (++pass == 7) {
            done = true;
            return;
        }
    }
    line.assign(1 + (static_cast<size_t>(pass_width) * samples * depth + 7) / 8, 0);
    previous.assign(line.size() - 1, 0);
    pass_line = 0;
    filled = 0;
}

bool Png::Line() {
    const size_t length = line.size() - 1;
    const size_t step = static_cast<size_t>(samples * depth + 7) / 8;  // Bytes of a pixel, at least one
    uint8_t* data = line.data() + 1;
    const int filter = line[0];
    if (filter > 4) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        const int before = i >= step ? data[i - step] : 0;
        const int above = previous[i];
        const int corner = i >= step ? previous[i - step] : 0;
        int guess = 0;
        if (filter == 1) {
            guess = before;
        } else if (filter == 2) {
            guess = above;
        } else if (filter == 3) {
            guess = (before + above) / 2;
        } else if (filter == 4) {  // Paeth: whichever of the three is closest to before + above - corner
            const int to_before = std::abs(above - corner);
            const int to_above = std::abs(before - corner);
            const int to_corner = std::abs(before + above - 2 * corner);
            guess = to_before <= to_above && to_before <= to_corner ? before : to_above <= to_corner ? above : corner;
        }
        data[i] = static_cast<uint8_t>(data[i] + guess);
    }
    std::copy_n(data, length, previous.data());

    static constexpr uint8_t COLUMN[7] = {0, 4, 0, 2, 0, 1, 0};
    static constexpr uint8_t ROW[7] = {0, 0, 4, 0, 2, 0, 1};
    static constexpr uint8_t ACROSS[7] = {8, 8, 4, 4, 2, 2, 1};
    static constexpr uint8_t DOWN[7] = {8, 8, 8, 4, 4, 2, 2};
    const uint32_t y = interlaced ? ROW[pass] + pass_line * DOWN[pass] : pass_line;
    if (y >= canvas->Top() && y < canvas->Top() + canvas->Side()) {
        const uint32_t most = (1u << depth) - 1;
        for (uint32_t i = 0; i < pass_width; i++) {
            const uint32_t x = interlaced ? COLUMN[pass] + i * ACROSS[pass] : i;
            uint16_t value[4] = {};
            for (int sample = 0; sample < samples; sample++) {
                const size_t index = static_cast<size_t>(i) * samples + sample;
                if (depth == 8) {
                    value[sample] = data[index];
                } else if (depth == 16) {
                    value[sample] = static_cast<uint16_t>(data[index * 2] << 8 | data[index * 2 + 1]);
                } else {  // Several in a byte, the first in the high end
                    const size_t bit = index * depth;
                    value[sample] = data[bit / 8] >> (8 - depth - bit % 8) & most;
                }
            }
            const auto byte = [&](uint16_t sample) {
                return depth == 16 ? static_cast<uint32_t>(sample >> 8) : sample * 255u / most;
            };
            uint32_t red = 0;
            uint32_t green = 0;
            uint32_t blue = 0;
            uint32_t alpha = 255;
            if (kind == 3) {
                if (value[0] >= colours) {
                    return false;
                }
                red = palette[value[0]][0];
                green = palette[value[0]][1];
                blue = palette[value[0]][2];
                alpha = palette[value[0]][3];
            } else if (kind == 0 || kind == 4) {
                red = green = blue = byte(value[0]);
                alpha = kind == 4 ? byte(value[1]) : has_clear && value[0] == clear[0] ? 0 : 255;
            } else {
                red = byte(value[0]);
                green = byte(value[1]);
                blue = byte(value[2]);
                if (kind == 6) {
                    alpha = byte(value[3]);
                } else if (has_clear && value[0] == clear[0] && value[1] == clear[1] && value[2] == clear[2]) {
                    alpha = 0;
                }
            }
            if (alpha != 255) {  // On white
                red = (red * alpha + 255 * (255 - alpha) + 127) / 255;
                green = (green * alpha + 255 * (255 - alpha) + 127) / 255;
                blue = (blue * alpha + 255 * (255 - alpha) + 127) / 255;
            }
            canvas->Add(x, y, static_cast<uint8_t>(red), static_cast<uint8_t>(green), static_cast<uint8_t>(blue));
        }
    }
    if (++lines % 16 == 0) {
        pause();
    }
    filled = 0;
    if (++pass_line == pass_height) {
        if (!interlaced || ++pass == 7) {
            done = true;
        } else {
            Start_Pass();
        }
    }
    return true;
}

bool Png::Put(uint8_t byte) {
    window[written++ % WINDOW] = byte;
    if (done) {
        return true;  // More than the picture needs
    }
    line[filled++] = byte;
    return filled < line.size() || Line();
}

bool Png::Stored_Block() {
    buffer >>= bits % 8;  // It starts at a byte
    bits -= bits % 8;
    uint32_t length = 0;
    uint32_t inverse = 0;
    if (!Bits(16, &length) || !Bits(16, &inverse) || (length ^ 0xFFFF) != inverse) {
        return false;
    }
    for (uint32_t i = 0; i < length && !done; i++) {
        uint32_t byte = 0;
        if (!Bits(8, &byte) || !Put(static_cast<uint8_t>(byte))) {
            return false;
        }
    }
    return true;
}

// The same for every block that uses them, so they are made once
const Codes& Png::Fixed_Codes() {
    Codes& fixed = codes[1];
    if (!fixed_made) {
        uint8_t* lengths = fixed.lengths;
        for (int i = 0; i < 288; i++) {
            lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        }
        fixed.literal.Make(lengths, 288);
        std::fill_n(lengths, 30, uint8_t{5});
        fixed.distance.Make(lengths, 30);
        fixed_made = true;
    }
    return fixed;
}

// The codes of this block are described at its start, with a code of their own
bool Png::Own_Codes() {
    static constexpr uint8_t ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint32_t literals = 0;
    uint32_t distances = 0;
    uint32_t described = 0;
    if (!Bits(5, &literals) || !Bits(5, &distances) || !Bits(4, &described)) {
        return false;
    }
    literals += 257;
    distances += 1;
    described += 4;
    if (literals > 286 || distances > 30) {
        return false;
    }
    uint8_t* lengths = codes[0].lengths;
    std::fill_n(lengths, 19, uint8_t{0});
    for (uint32_t i = 0; i < described; i++) {
        uint32_t length = 0;
        if (!Bits(3, &length)) {
            return false;
        }
        lengths[ORDER[i]] = static_cast<uint8_t>(length);
    }
    if (!codes[0].literal.Make(lengths, 19)) {
        return false;
    }
    for (uint32_t i = 0; i < literals + distances;) {
        const int symbol = Symbol(codes[0].literal);
        if (symbol < 0 || symbol > 18) {
            return false;
        }
        if (symbol < 16) {
            lengths[i++] = static_cast<uint8_t>(symbol);
            continue;
        }
        uint32_t times = 0;  // The same length again
        if (!Bits(symbol == 16 ? 2 : symbol == 17 ? 3 : 7, &times) || (symbol == 16 && i == 0)) {
            return false;
        }
        times += symbol == 18 ? 11 : 3;
        const uint8_t length = symbol == 16 ? lengths[i - 1] : 0;
        if (times > literals + distances - i) {
            return false;
        }
        std::fill_n(lengths + i, times, length);
        i += times;
    }
    return codes[0].distance.Make(lengths + literals, static_cast<int>(distances)) &&
           codes[0].literal.Make(lengths, static_cast<int>(literals));
}

bool Png::Compressed_Block(const Codes& with) {
    static constexpr uint16_t LENGTH[29] = {3,  4,  5,  6,  7,  8,  9,  10,  11,  13,  15,  17,  19,  23, 27,
                                            31, 35, 43, 51, 59, 67, 83, 99,  115, 131, 163, 195, 227, 258};
    static constexpr uint8_t LENGTH_BITS[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr uint16_t DISTANCE[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,   25,
                                              33,   49,   65,   97,   129,  193,   257,   385,   513,  769,
                                              1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
    static constexpr uint8_t DISTANCE_BITS[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                  6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    while (!done) {
        const int symbol = Symbol(with.literal);
        if (symbol < 0 || symbol > 285) {
            return false;
        }
        if (symbol < 256) {
            if (!Put(static_cast<uint8_t>(symbol))) {
                return false;
            }
            continue;
        }
        if (symbol == 256) {  // The end of the block
            return true;
        }
        uint32_t length = 0;
        uint32_t distance = 0;
        if (!Bits(LENGTH_BITS[symbol - 257], &length)) {
            return false;
        }
        length += LENGTH[symbol - 257];
        const int which = Symbol(with.distance);
        if (which < 0 || which > 29 || !Bits(DISTANCE_BITS[which], &distance)) {
            return false;
        }
        distance += DISTANCE[which];
        if (distance > written || distance > WINDOW) {
            return false;
        }
        for (uint32_t i = 0; i < length && !done; i++) {
            if (!Put(window[(written - distance) % WINDOW])) {
                return false;
            }
        }
    }
    return true;
}

bool Png::Inflate() {
    uint32_t method = 0;
    uint32_t flags = 0;
    if (!Bits(8, &method) || !Bits(8, &flags) || (method & 15) != 8 || (method * 256 + flags) % 31 != 0 ||
        (flags & 0x20) != 0) {
        return false;
    }
    uint32_t last = 0;
    uint32_t type = 0;
    uint32_t empty = 0;
    uint32_t own_codes = 0;
    for (uint32_t blocks = 0; !done; blocks++) {
        if (last != 0 || !Bits(1, &last) || !Bits(2, &type) || type == 3) {
            return false;
        }
        if (type == 2 && ++own_codes > MAX_OWN_CODES) {
            return false;
        }
        const uint32_t before = written;
        if (type == 0   ? !Stored_Block()
            : type == 1 ? !Compressed_Block(Fixed_Codes())
                        : !(Own_Codes() && Compressed_Block(codes[0]))) {
            return false;
        }
        if (written == before && ++empty > MAX_EMPTY_BLOCKS) {
            return false;
        }
        if (blocks % 64 == 63) {  // Blocks can be empty, so lines are not the only measure of the work
            pause();
        }
    }
    return true;
}

bool Png::Decode(uint16_t* pixels) {
    if (!Header()) {
        return false;
    }
    while (true) {
        if (!chunks.Next()) {
            return false;
        }
        if (chunks.name == IDAT) {
            break;
        }
        if (chunks.name == PLTE) {
            if (!Palette()) {
                return false;
            }
        } else if (chunks.name == TRNS) {
            if (!Transparency()) {
                return false;
            }
        } else if ((chunks.name >> 24 & 0x20) == 0 || !chunks.Skip()) {  // A capital: needed to show the picture
            return false;
        }
    }
    if (kind == 3 && colours == 0) {
        return false;
    }
    canvas = std::allocate_shared<SquareCanvas>(PsramAllocator<SquareCanvas>(), width, height, size);
    window.resize(WINDOW);
    codes.resize(2);
    Start_Pass();
    // The last chunk that was read from is checked too, as it may have the end of the picture
    if (!Inflate() || damaged || (!ended && !chunks.End())) {
        return false;
    }
    canvas->Finish(pixels);
    return true;
}

}  // namespace

bool Png_Decode(PictureBytes& bytes, int size, uint16_t* pixels, const std::function<void()>& pause) {
    const auto png = std::allocate_shared<Png>(PsramAllocator<Png>(), bytes, size, pause);  // Too big for the stack
    return png->Decode(pixels);
}
