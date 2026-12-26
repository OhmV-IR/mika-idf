#include "SongTags.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <vector>

// Every size and offset in a file is checked before it is used, because the file may be damaged

namespace {

constexpr uint32_t SCAN_BYTES = 64 * 1024;  // How far to look for the first frame of sound
constexpr size_t FIELD_BYTES = 2048;        // More than that of a tag field is not read
constexpr int MAX_PARTS = 10000;            // Of chunks, atoms, blocks and comments

class Reader {
    public:
        Reader(FILE* file, uint32_t size) : size(size), file(file) {}

        // False unless all of it could be read.
        bool Read(uint32_t offset, void* buffer, size_t length) {
            if (offset > size || length > size - offset || offset > static_cast<uint32_t>(LONG_MAX)) {
                return false;
            }
            // Only when needed, because it can throw away what was read ahead
            if (offset != position && fseek(file, static_cast<long>(offset), SEEK_SET) != 0) {
                position = UINT32_MAX;
                failed = true;
                return false;
            }
            const size_t done = fread(buffer, 1, length, file);
            position = done == length ? offset + static_cast<uint32_t>(length) : UINT32_MAX;
            failed = failed || done != length;
            return done == length;
        }

        const uint32_t size;
        bool failed = false;  // Something within the file could not be read, so the file or the card is in trouble

    private:
        FILE* const file;
        uint32_t position = UINT32_MAX;
};

// Something that is read from front to back
class Source {
    public:
        virtual bool Read(void* buffer, size_t length) = 0;
        virtual bool Skip(size_t length) = 0;

    protected:
        ~Source() = default;
};

uint32_t Be16(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) << 8 | data[1];
}
uint32_t Be24(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) << 16 | Be16(data + 1);
}
uint32_t Be32(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) << 24 | Be24(data + 1);
}
uint32_t Le16(const uint8_t* data) {
    return static_cast<uint32_t>(data[1]) << 8 | data[0];
}
uint32_t Le32(const uint8_t* data) {
    return Le16(data + 2) << 16 | Le16(data);
}
bool Is(const uint8_t* data, const char* text) {
    return memcmp(data, text, strlen(text)) == 0;
}

uint32_t Seconds(uint64_t units, uint64_t per_second) {
    if (per_second == 0) {
        return 0;
    }
    const uint64_t seconds = units / per_second + (units % per_second >= (per_second + 1) / 2 ? 1 : 0);
    return seconds > UINT32_MAX ? 0 : static_cast<uint32_t>(seconds);
}

// ---- Text ----

void Append_Utf8(std::string& text, uint32_t code) {
    if (code < 0x80) {
        text += static_cast<char>(code);
    } else if (code < 0x800) {
        text += static_cast<char>(0xC0 | code >> 6);
        text += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        text += static_cast<char>(0xE0 | code >> 12);
        text += static_cast<char>(0x80 | (code >> 6 & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        text += static_cast<char>(0xF0 | code >> 18);
        text += static_cast<char>(0x80 | (code >> 12 & 0x3F));
        text += static_cast<char>(0x80 | (code >> 6 & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    }
}

// The character that starts at `at`, which moves past it. U+FFFD if the bytes are not UTF-8.
uint32_t Next_Utf8(std::string_view text, size_t& at) {
    const uint8_t first = static_cast<uint8_t>(text[at++]);
    if (first < 0x80) {
        return first;
    }
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : 1;
    if (first < 0xC2 || first > 0xF4 || text.size() - at < static_cast<size_t>(more)) {
        return 0xFFFD;
    }
    uint32_t code = first & (0x3F >> more);
    for (int i = 0; i < more; i++) {
        const uint8_t next = static_cast<uint8_t>(text[at + i]);
        if ((next & 0xC0) != 0x80) {
            return 0xFFFD;
        }
        code = code << 6 | (next & 0x3F);
    }
    const uint32_t smallest = more == 1 ? 0x80 : more == 2 ? 0x800 : 0x10000;
    if (code < smallest || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) {
        return 0xFFFD;
    }
    at += more;
    return code;
}

bool Is_Utf8(std::string_view text) {
    for (size_t at = 0; at < text.size();) {
        if (Next_Utf8(text, at) == 0xFFFD) {
            return false;
        }
    }
    return true;
}

// Text that says it is Latin-1. Much of it really is UTF-8, or has the quotes and dashes that Windows adds to Latin-1
std::string From_Latin1(const uint8_t* data, size_t length) {
    const size_t end = std::find(data, data + length, 0) - data;
    const std::string_view bytes(reinterpret_cast<const char*>(data), end);
    if (Is_Utf8(bytes)) {
        return std::string(bytes);
    }
    static const uint16_t WINDOWS[32] = {
        0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,
        0x017D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A,
        0x0153, 0x9D, 0x017E, 0x0178};
    std::string text;
    for (size_t i = 0; i < end; i++) {
        Append_Utf8(text, data[i] >= 0x80 && data[i] < 0xA0 ? WINDOWS[data[i] - 0x80] : data[i]);
    }
    return text;
}

std::string From_Utf16(const uint8_t* data, size_t length, bool big_endian) {
    std::string text;
    for (size_t at = 0; at + 1 < length; at += 2) {
        uint32_t code = big_endian ? Be16(data + at) : Le16(data + at);
        if (code == 0) {
            break;
        }
        if (code >= 0xD800 && code < 0xDC00 && at + 3 < length) {
            const uint32_t low = big_endian ? Be16(data + at + 2) : Le16(data + at + 2);
            if (low >= 0xDC00 && low < 0xE000) {
                code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                at += 2;
            }
        }
        Append_Utf8(text, code >= 0xD800 && code < 0xE000 ? 0xFFFD : code);
    }
    return text;
}

// Valid UTF-8 up to the first zero, on one line, without spaces around it, and not longer than SONG_TAG_MAX
std::string Clean(std::string_view raw) {
    std::string text;
    for (size_t at = 0; at < raw.size();) {
        uint32_t code = Next_Utf8(raw, at);
        if (code == 0) {
            break;
        }
        if (code < 0x20 || (code >= 0x7F && code < 0xA0)) {
            code = ' ';
        }
        if (code == 0xFEFF || (code == ' ' && text.empty())) {
            continue;
        }
        const size_t before = text.size();
        Append_Utf8(text, code);
        if (text.size() > SONG_TAG_MAX) {
            text.resize(before);
            break;
        }
    }
    text.erase(text.find_last_not_of(' ') + 1);
    return text;
}

// The first tag that says something wins
void Set(std::string& field, std::string_view value) {
    if (field.empty()) {
        field = Clean(value);
    }
}

// Such as "3" or "3/12"
uint16_t Number(std::string_view text) {
    uint32_t number = 0;
    for (size_t at = text.find_first_not_of(' '); at < text.size() && text[at] >= '0' && text[at] <= '9'; at++) {
        number = number * 10 + (text[at] - '0');
        if (number > UINT16_MAX) {
            return 0;
        }
    }
    return static_cast<uint16_t>(number);
}

// ---- Pictures ----

constexpr int MAX_PICTURES = 4;  // That are tried
constexpr uint8_t FRONT_COVER = 3;  // The kind of picture that ID3 and FLAC give a front cover

// Hands the pictures of a file to whoever wants one. The file is gone through twice: first for front covers
struct Pictures {
    explicit Pictures(const std::function<bool(PictureStream&)>& use) : use(use) {}

    const std::function<bool(PictureStream&)>& use;
    bool front = true;  // Looking for front covers, or for the others
    int tried = 0;
    bool used = false;

    bool Wants(uint8_t kind) const { return !Done() && (kind == FRONT_COVER) == front; }
    bool Done() const { return used || tried >= MAX_PICTURES; }
    void Offer(PictureStream& picture) {
        tried++;
        used = use(picture);
    }
};

class FileRange final : public Source {
    public:
        FileRange(Reader& file, uint32_t from, uint32_t to) : file(file), at(from), end(to) {}

        bool Read(void* buffer, size_t length) override {
            if (length > end - at || !file.Read(at, buffer, length)) {
                return false;
            }
            at += static_cast<uint32_t>(length);
            return true;
        }
        bool Skip(size_t length) override {
            if (length > end - at) {
                return false;
            }
            at += static_cast<uint32_t>(length);
            return true;
        }

    private:
        Reader& file;
        uint32_t at;
        const uint32_t end;
};

// A picture that is the next `length` bytes of a source
class SourcePicture final : public PictureStream {
    public:
        SourcePicture(Source& source, uint32_t length) : source(source), left(length) {}

        size_t Read(uint8_t* buffer, size_t length) override {
            const size_t count = std::min<size_t>(length, left);
            if (count == 0 || !source.Read(buffer, count)) {
                return 0;
            }
            left -= static_cast<uint32_t>(count);
            return count;
        }

    private:
        Source& source;
        uint32_t left;
};

// The picture block of FLAC, which Ogg files have too
void Offer_Flac_Picture(Source& block, Pictures& pictures) {
    uint8_t number[4];
    if (!block.Read(number, 4) || !pictures.Wants(Be32(number) == FRONT_COVER ? FRONT_COVER : 0)) {
        return;
    }
    for (int text = 0; text < 2; text++) {  // The type of the picture and its description
        if (!block.Read(number, 4) || !block.Skip(Be32(number))) {
            return;
        }
    }
    if (!block.Skip(16) || !block.Read(number, 4)) {  // Width, height, depth and colours
        return;
    }
    SourcePicture picture(block, Be32(number));
    pictures.Offer(picture);
}

// ---- ID3 ----

uint32_t Syncsafe(const uint8_t* data) {
    return static_cast<uint32_t>(data[0] & 0x7F) << 21 | static_cast<uint32_t>(data[1] & 0x7F) << 14 |
           static_cast<uint32_t>(data[2] & 0x7F) << 7 | (data[3] & 0x7F);
}

// The frames of one tag. "Unsynchronisation" adds a zero after every 0xFF, which this takes out again
class Id3Stream {
    public:
        Id3Stream(Reader& file, uint32_t from, uint32_t to, bool unsynchronised)
            : file(file), at(from), end(to), unsynchronised(unsynchronised) {}

        uint32_t Left() const { return end - at; }

        bool Read(uint8_t* buffer, size_t length) {
            if (!unsynchronised) {
                if (length > Left() || !file.Read(at, buffer, length)) {
                    return false;
                }
                at += static_cast<uint32_t>(length);
                return true;
            }
            for (size_t i = 0; i < length; i++) {
                if (!Byte(&buffer[i])) {
                    return false;
                }
            }
            return true;
        }

        bool Skip(uint32_t length) {
            if (!unsynchronised) {
                if (length > Left()) {
                    return false;
                }
                at += length;
                return true;
            }
            uint8_t ignored = 0;
            for (uint32_t i = 0; i < length; i++) {
                if (!Byte(&ignored)) {
                    return false;
                }
            }
            return true;
        }

    private:
        bool Byte(uint8_t* byte) {
            while (at < end && file.Read(at, byte, 1)) {
                at++;
                const bool added = *byte == 0 && previous == 0xFF;
                previous = *byte;
                if (!added) {
                    return true;
                }
            }
            return false;
        }

        Reader& file;
        uint32_t at;
        const uint32_t end;
        const bool unsynchronised;
        uint8_t previous = 0;
};

void Remove_Unsynchronisation(std::vector<uint8_t>& data) {
    size_t kept = 0;
    for (size_t i = 0; i < data.size(); i++) {
        data[kept++] = data[i];
        if (data[i] == 0xFF && i + 1 < data.size() && data[i + 1] == 0) {
            i++;
        }
    }
    data.resize(kept);
}

std::string Id3_Text(const std::vector<uint8_t>& frame) {
    if (frame.empty()) {
        return {};
    }
    const uint8_t* data = frame.data() + 1;
    size_t length = frame.size() - 1;
    switch (frame[0]) {
        case 0:
            return From_Latin1(data, length);
        case 1: {  // UTF-16, which starts with a mark that says its byte order
            const bool big_endian = length >= 2 && data[0] == 0xFE && data[1] == 0xFF;
            if (length >= 2 && (big_endian || (data[0] == 0xFF && data[1] == 0xFE))) {
                data += 2;
                length -= 2;
            }
            return From_Utf16(data, length, big_endian);
        }
        case 2:
            return From_Utf16(data, length, true);
        case 3:
            return std::string(reinterpret_cast<const char*>(data), length);
        default:
            return {};
    }
}

// The size of the ID3v2 tag that starts here, header included. 0 if there is none
uint32_t Id3v2_Size(Reader& file, uint32_t at) {
    uint8_t header[10];
    if (!file.Read(at, header, sizeof(header)) || !Is(header, "ID3") || header[3] == 0xFF || header[4] == 0xFF ||
        ((header[6] | header[7] | header[8] | header[9]) & 0x80) != 0) {
        return 0;
    }
    const bool footer = header[3] == 4 && (header[5] & 0x10) != 0;
    return 10 + Syncsafe(header + 6) + (footer ? 10 : 0);
}

// The contents of one frame. In 2.4, each frame can have its own "unsynchronisation"
class Id3Frame final : public PictureStream {
    public:
        Id3Frame(Id3Stream& stream, uint32_t size, bool unsynchronised)
            : stream(stream), left(size), unsynchronised(unsynchronised) {}

        uint32_t Left() const { return left; }  // Of the frame as it is stored

        int Byte() {
            while (left > 0) {
                uint8_t byte = 0;
                if (!stream.Read(&byte, 1)) {
                    return -1;
                }
                left--;
                const bool added = unsynchronised && byte == 0 && previous == 0xFF;
                previous = byte;
                if (!added) {
                    return byte;
                }
            }
            return -1;
        }

        size_t Read(uint8_t* buffer, size_t length) override {
            if (!unsynchronised) {
                const size_t count = std::min<size_t>(length, left);
                if (count == 0 || !stream.Read(buffer, count)) {
                    return 0;
                }
                left -= static_cast<uint32_t>(count);
                return count;
            }
            size_t count = 0;
            for (int byte = 0; count < length && (byte = Byte()) >= 0;) {
                buffer[count++] = static_cast<uint8_t>(byte);
            }
            return count;
        }

    private:
        Id3Stream& stream;
        uint32_t left;
        const bool unsynchronised;
        uint8_t previous = 0;
};

// An APIC frame, or PIC in version 2.2: how its text is coded, the type, the kind, a description and the picture
void Offer_Id3_Picture(Id3Frame& frame, int version, int extra, Pictures& pictures) {
    for (int i = 0; i < extra; i++) {  // What the flags of the frame add before its contents
        if (frame.Byte() < 0) {
            return;
        }
    }
    const int coding = frame.Byte();
    if (coding < 0 || coding > 3) {
        return;
    }
    if (version == 2) {  // The type is 3 letters
        for (int i = 0; i < 3; i++) {
            if (frame.Byte() < 0) {
                return;
            }
        }
    } else {
        int letter = 0;
        do {
            letter = frame.Byte();
        } while (letter > 0);
        if (letter < 0) {
            return;
        }
    }
    const int kind = frame.Byte();
    if (kind < 0 || !pictures.Wants(static_cast<uint8_t>(kind))) {
        return;
    }
    const bool wide = coding == 1 || coding == 2;  // UTF-16, where the description ends with two zeros
    int first = 0;
    int second = 0;
    do {
        first = frame.Byte();
        second = wide ? frame.Byte() : 0;
    } while (first >= 0 && second >= 0 && (first != 0 || second != 0));
    if (first >= 0 && second >= 0) {
        pictures.Offer(frame);
    }
}

// Reads the texts of a tag into `tags`, or with `pictures`, offers its pictures instead
void Read_Id3v2(Reader& file, uint32_t start, SongTags* tags, Pictures* pictures = nullptr) {
    uint8_t header[10];
    if (!file.Read(start, header, sizeof(header))) {
        return;
    }
    const int version = header[3];
    const uint8_t flags = header[5];
    if (version < 2 || version > 4 || (version == 2 && (flags & 0x40) != 0)) {  // 0x40 in 2.2: compressed
        return;
    }
    const bool all_unsynchronised = (flags & 0x80) != 0;
    const uint32_t from = start + 10;
    const uint32_t to = from + std::min(Syncsafe(header + 6), file.size - from);
    // Up to 2.3, the whole tag is changed, and sizes are of what it was before. In 2.4 each frame is, on its own
    Id3Stream stream(file, from, to, version < 4 && all_unsynchronised);
    uint8_t data[10];
    if (version >= 3 && (flags & 0x40) != 0) {  // A second header
        if (!stream.Read(data, 4)) {
            return;
        }
        const uint32_t size = version == 3 ? Be32(data) : Syncsafe(data) - std::min<uint32_t>(Syncsafe(data), 4);
        if (!stream.Skip(size)) {
            return;
        }
    }
    const uint32_t header_size = version == 2 ? 6 : 10;
    for (int frame = 0; frame < MAX_PARTS && stream.Left() >= header_size; frame++) {
        if (!stream.Read(data, header_size) || data[0] == 0) {  // Zeros are padding
            return;
        }
        uint32_t size = 0;
        if (version == 2) {
            size = Be24(data + 3);
        } else if (version == 3 || ((data[4] | data[5] | data[6] | data[7]) & 0x80) != 0) {  // Some 2.4 writers err
            size = Be32(data + 4);
        } else {
            size = Syncsafe(data + 4);
        }
        if (size > stream.Left()) {
            return;
        }
        const std::string_view id(reinterpret_cast<const char*>(data), version == 2 ? 3 : 4);
        const bool title = id == "TIT2" || id == "TT2";
        const bool artist = id == "TPE1" || id == "TP1";
        const bool album = id == "TALB" || id == "TAL";
        const bool track = id == "TRCK" || id == "TRK";
        const bool length = id == "TLEN" || id == "TLE";  // In milliseconds
        const uint8_t format = version == 2 ? 0 : data[9];
        const bool packed = (version == 3 && (format & 0xC0) != 0) || (version == 4 && (format & 0x0C) != 0);
        if (pictures != nullptr) {
            if ((id == "APIC" || id == "PIC") && !packed) {
                Id3Frame content(stream, size, version == 4 && (all_unsynchronised || (format & 0x02) != 0));
                const int extra = version == 3   ? ((format & 0x20) != 0 ? 1 : 0)
                                  : version == 4 ? ((format & 0x40) != 0 ? 1 : 0) + ((format & 0x01) != 0 ? 4 : 0)
                                                 : 0;
                Offer_Id3_Picture(content, version, extra, *pictures);
                if (pictures->Done() || !stream.Skip(content.Left())) {
                    return;
                }
            } else if (!stream.Skip(size)) {
                return;
            }
            continue;
        }
        if (!(title || artist || album || track || length) || packed) {  // Compressed or encrypted
            if (!stream.Skip(size)) {
                return;
            }
            continue;
        }
        std::vector<uint8_t> content(std::min<size_t>(size, FIELD_BYTES));
        if (!stream.Read(content.data(), content.size()) || !stream.Skip(size - static_cast<uint32_t>(content.size()))) {
            return;
        }
        size_t extra = 0;  // Before the text
        if (version == 3 && (format & 0x20) != 0) {
            extra = 1;
        } else if (version == 4) {
            if (all_unsynchronised || (format & 0x02) != 0) {
                Remove_Unsynchronisation(content);
            }
            extra = ((format & 0x40) != 0 ? 1 : 0) + ((format & 0x01) != 0 ? 4 : 0);
        }
        content.erase(content.begin(), content.begin() + std::min(extra, content.size()));
        const std::string text = Id3_Text(content);
        if (title) {
            Set(tags->title, text);
        } else if (artist) {
            Set(tags->artist, text);
        } else if (album) {
            Set(tags->album, text);
        } else if (track && tags->track == 0) {
            tags->track = Number(text);
        } else if (length && tags->seconds == 0) {
            uint64_t milliseconds = 0;
            for (size_t i = 0; i < text.size() && i < 12 && text[i] >= '0' && text[i] <= '9'; i++) {
                milliseconds = milliseconds * 10 + (text[i] - '0');
            }
            tags->seconds = Seconds(milliseconds, 1000);
        }
    }
}

// Reads the tags at the start, and returns where the sound begins
uint32_t Read_Leading_Tags(Reader& file, SongTags* tags, Pictures* pictures = nullptr) {
    uint32_t at = 0;
    for (int i = 0; i < 8; i++) {  // Some files have two
        const uint32_t size = Id3v2_Size(file, at);
        if (size == 0) {
            break;
        }
        Read_Id3v2(file, at, tags, pictures);
        at += std::min(size, file.size - at);
    }
    return at;
}

// The 128 bytes at the end. Returns where the sound ends
uint32_t Read_Id3v1(Reader& file, SongTags* tags) {
    uint8_t tag[128];
    if (file.size < sizeof(tag) || !file.Read(file.size - sizeof(tag), tag, sizeof(tag)) || !Is(tag, "TAG")) {
        return file.size;
    }
    Set(tags->title, From_Latin1(tag + 3, 30));
    Set(tags->artist, From_Latin1(tag + 33, 30));
    Set(tags->album, From_Latin1(tag + 63, 30));
    if (tags->track == 0 && tag[125] == 0) {
        tags->track = tag[126];
    }
    return file.size - sizeof(tag);
}

// ---- MP3 and AAC, which are a chain of frames that each start with a header ----

struct Frame {
    uint32_t length;  // In bytes, header included
    uint32_t samples;
    uint32_t rate;
    uint32_t kind;  // The same in every frame of a file
    uint32_t bitrate;  // Only MP3
    uint32_t side_info;  // Only MP3: what comes between the header and the sound
};

bool Mp3_Frame(const uint8_t* header, Frame* frame) {
    const int version = header[1] >> 3 & 3;  // 3 is MPEG 1, 2 is MPEG 2, 0 is MPEG 2.5
    const int layer = 4 - (header[1] >> 1 & 3);
    const int bitrate_index = header[2] >> 4;
    const int rate_index = header[2] >> 2 & 3;
    if (header[0] != 0xFF || (header[1] & 0xE0) != 0xE0 || version == 1 || layer == 4 || bitrate_index == 0 ||
        bitrate_index == 15 || rate_index == 3) {
        return false;
    }
    static const uint16_t BITRATES[5][15] = {  // In kbit/s
        {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448},  // MPEG 1, layer 1
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},     // MPEG 1, layer 2
        {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},      // MPEG 1, layer 3
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256},     // MPEG 2, layer 1
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};         // MPEG 2, layers 2 and 3
    static const uint32_t RATES[3] = {44100, 48000, 32000};
    const bool first = version == 3;
    const uint32_t bitrate = BITRATES[first ? layer - 1 : layer == 1 ? 3 : 4][bitrate_index] * 1000u;
    const uint32_t rate = RATES[rate_index] >> (first ? 0 : version == 2 ? 1 : 2);
    const uint32_t padding = header[2] >> 1 & 1;
    const bool mono = header[3] >> 6 == 3;
    frame->samples = layer == 1 ? 384 : layer == 2 || first ? 1152 : 576;
    frame->length = layer == 1 ? (12 * bitrate / rate + padding) * 4 : frame->samples / 8 * bitrate / rate + padding;
    frame->rate = rate;
    frame->bitrate = bitrate;
    frame->kind = static_cast<uint32_t>(version) << 16 | static_cast<uint32_t>(layer) << 8 | rate_index;
    frame->side_info = first ? (mono ? 17 : 32) : (mono ? 9 : 17);
    return true;
}

bool Aac_Frame(const uint8_t* header, Frame* frame) {
    static const uint32_t RATES[13] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                       22050, 16000, 12000, 11025, 8000, 7350};
    const int rate_index = header[2] >> 2 & 0x0F;
    if (header[0] != 0xFF || (header[1] & 0xF6) != 0xF0 || rate_index >= 13) {
        return false;
    }
    frame->length = static_cast<uint32_t>(header[3] & 3) << 11 | static_cast<uint32_t>(header[4]) << 3 | header[5] >> 5;
    frame->samples = 1024u * ((header[6] & 3) + 1);
    frame->rate = RATES[rate_index];
    frame->kind = static_cast<uint32_t>(header[1]) << 8 | header[2];
    frame->bitrate = 0;
    frame->side_info = 0;
    return frame->length >= 7;
}

// Looks for the first frame that is followed by another one of its kind, or by the end
bool Find_Frame(Reader& file, uint32_t from, uint32_t to, bool (*parse)(const uint8_t*, Frame*), uint32_t* at,
                Frame* frame) {
    constexpr uint32_t HEADER = 7;  // The longer of the two
    std::vector<uint8_t> window(4096);
    for (uint32_t start = from; start < to && start - from < SCAN_BYTES;) {
        const uint32_t length = std::min<uint32_t>(static_cast<uint32_t>(window.size()), to - start);
        if (length < HEADER || !file.Read(start, window.data(), length)) {
            return false;
        }
        for (uint32_t i = 0; i + HEADER <= length; i++) {
            if (window[i] != 0xFF || !parse(&window[i], frame) || frame->length > to - start - i) {
                continue;
            }
            const uint32_t next = start + i + frame->length;
            uint8_t header[HEADER];
            Frame second = {};
            if (to - next < HEADER ||
                (file.Read(next, header, HEADER) && parse(header, &second) && second.kind == frame->kind)) {
                *at = start + i;
                return true;
            }
        }
        start += length - HEADER + 1;
    }
    return false;
}

// Encoders that vary the bitrate write the number of frames into the first one
uint32_t Mp3_Frame_Count(Reader& file, uint32_t at, const Frame& frame) {
    uint8_t data[18];
    for (uint32_t checksum = 0; checksum <= 2; checksum += 2) {
        if (file.Read(at + 4 + checksum + frame.side_info, data, 12) && (Is(data, "Xing") || Is(data, "Info"))) {
            return (Be32(data + 4) & 1) != 0 ? Be32(data + 8) : 0;
        }
    }
    if (file.Read(at + 36, data, sizeof(data)) && Is(data, "VBRI")) {
        return Be32(data + 14);
    }
    return 0;
}

bool Read_Mp3(Reader& file, SongTags* tags) {
    const uint32_t start = Read_Leading_Tags(file, tags);
    const uint32_t end = Read_Id3v1(file, tags);
    uint32_t at = 0;
    Frame frame = {};
    if (!Find_Frame(file, start, end, Mp3_Frame, &at, &frame)) {
        return false;
    }
    const uint32_t frames = Mp3_Frame_Count(file, at, frame);
    const uint32_t seconds = frames > 0 ? Seconds(static_cast<uint64_t>(frames) * frame.samples, frame.rate)
                                        : Seconds(static_cast<uint64_t>(end - at) * 8, frame.bitrate);
    if (seconds > 0) {
        tags->seconds = seconds;
    }
    return true;
}

bool Read_Aac(Reader& file, SongTags* tags) {
    const uint32_t start = Read_Leading_Tags(file, tags);
    const uint32_t end = Read_Id3v1(file, tags);
    uint8_t header[7];
    if (file.Read(start, header, 4) && Is(header, "ADIF")) {
        return true;  // The other kind of AAC file, which does not say how long it is
    }
    uint32_t at = 0;
    Frame frame = {};
    if (!Find_Frame(file, start, end, Aac_Frame, &at, &frame)) {
        return false;
    }
    // Reading every frame would take long, so the first ones say how long an average one is
    const uint32_t first = at;
    const uint32_t rate = frame.rate;
    uint64_t samples = 0;
    int frames = 0;
    while (frames < 200 && end - at >= sizeof(header) && file.Read(at, header, sizeof(header)) &&
           Aac_Frame(header, &frame) && frame.length <= end - at) {
        samples += frame.samples;
        at += frame.length;
        frames++;
    }
    if (at > first) {
        const uint64_t estimate = frames < 200 ? samples : samples * (end - first) / (at - first);
        tags->seconds = Seconds(estimate, rate);
    }
    return true;
}

// ---- M4A, which is made of atoms that can hold other atoms ----

struct Atom {
    uint8_t type[4];
    uint32_t data;
    uint32_t end;
};

// The atom at `at`, which moves to the one after it
bool Next_Atom(Reader& file, uint32_t& at, uint32_t end, Atom* atom) {
    uint8_t header[16];
    if (end - at < 8 || !file.Read(at, header, 8)) {
        return false;
    }
    uint64_t size = Be32(header);
    uint32_t header_size = 8;
    if (size == 1) {  // The size is too big for 32 bits
        if (end - at < 16 || !file.Read(at + 8, header + 8, 8)) {
            return false;
        }
        size = static_cast<uint64_t>(Be32(header + 8)) << 32 | Be32(header + 12);
        header_size = 16;
    } else if (size == 0) {  // Up to the end
        size = end - at;
    }
    if (size < header_size) {
        return false;
    }
    memcpy(atom->type, header + 4, 4);
    atom->data = at + header_size;
    atom->end = size > end - at ? end : at + static_cast<uint32_t>(size);
    at = atom->end;
    return true;
}

bool Find_Atom(Reader& file, uint32_t at, uint32_t end, const char* type, Atom* atom) {
    for (int i = 0; i < MAX_PARTS && Next_Atom(file, at, end, atom); i++) {
        if (memcmp(atom->type, type, 4) == 0) {
            return true;
        }
    }
    return false;
}

void Read_M4a_Item(Reader& file, const Atom& item, SongTags* tags, std::string* album_artist) {
    Atom data = {};
    if (!Find_Atom(file, item.data, item.end, "data", &data) || data.end - data.data < 8) {
        return;
    }
    uint8_t type[4];
    std::vector<uint8_t> value(std::min<size_t>(data.end - data.data - 8, FIELD_BYTES));
    if (value.empty() || !file.Read(data.data, type, sizeof(type)) ||
        !file.Read(data.data + 8, value.data(), value.size())) {
        return;
    }
    if (memcmp(item.type, "trkn", 4) == 0) {
        if (value.size() >= 4 && tags->track == 0) {
            tags->track = static_cast<uint16_t>(Be16(value.data() + 2));
        }
        return;
    }
    const std::string text = Be32(type) == 2 ? From_Utf16(value.data(), value.size(), true)
                                             : std::string(value.begin(), value.end());
    if (memcmp(item.type, "\251nam", 4) == 0) {
        Set(tags->title, text);
    } else if (memcmp(item.type, "\251ART", 4) == 0) {
        Set(tags->artist, text);
    } else if (memcmp(item.type, "\251alb", 4) == 0) {
        Set(tags->album, text);
    } else if (memcmp(item.type, "aART", 4) == 0) {
        Set(*album_artist, text);
    }
}

// Finds the list of tags, which is in moov, mostly inside udta
bool Find_M4a_List(Reader& file, const Atom& moov, Atom* list) {
    Atom parent = {};
    Atom meta = {};
    uint8_t data[8];
    const bool has_udta = Find_Atom(file, moov.data, moov.end, "udta", &parent);
    if (!Find_Atom(file, has_udta ? parent.data : moov.data, has_udta ? parent.end : moov.end, "meta", &meta) ||
        meta.end - meta.data < 8 || !file.Read(meta.data, data, 8)) {
        return false;
    }
    // Usually 4 bytes of version and flags come before the atoms inside, but not in every file
    const uint32_t inside = Is(data + 4, "hdlr") ? meta.data : meta.data + 4;
    return Find_Atom(file, inside, meta.end, "ilst", list);
}

// The covr item holds one or more pictures, which all count as front covers
void Read_M4a_Pictures(Reader& file, Pictures& pictures) {
    Atom moov = {};
    Atom list = {};
    Atom cover = {};
    if (!pictures.Wants(FRONT_COVER) || !Find_Atom(file, 0, file.size, "moov", &moov) ||
        !Find_M4a_List(file, moov, &list) || !Find_Atom(file, list.data, list.end, "covr", &cover)) {
        return;
    }
    Atom data = {};
    uint32_t at = cover.data;
    for (int i = 0; i < MAX_PARTS && !pictures.Done() && Next_Atom(file, at, cover.end, &data); i++) {
        if (memcmp(data.type, "data", 4) == 0 && data.end - data.data > 8) {  // Its type and language come first
            FileRange source(file, data.data + 8, data.end);
            SourcePicture picture(source, data.end - data.data - 8);
            pictures.Offer(picture);
        }
    }
}

bool Read_M4a(Reader& file, SongTags* tags) {
    Atom moov = {};
    Atom header = {};
    if (!Find_Atom(file, 0, file.size, "moov", &moov) || !Find_Atom(file, moov.data, moov.end, "mvhd", &header)) {
        return false;  // Without them, such as after half a download, nothing can play it
    }
    uint8_t data[32];
    if (file.Read(header.data, data, 20)) {
        if (data[0] == 0 && Be32(data + 16) != UINT32_MAX) {
            tags->seconds = Seconds(Be32(data + 16), Be32(data + 12));
        } else if (data[0] == 1 && file.Read(header.data, data, 32)) {
            tags->seconds = Seconds(static_cast<uint64_t>(Be32(data + 24)) << 32 | Be32(data + 28), Be32(data + 20));
        }
    }
    Atom list = {};
    if (!Find_M4a_List(file, moov, &list)) {
        return true;
    }
    std::string album_artist;
    Atom item = {};
    uint32_t at = list.data;
    for (int i = 0; i < MAX_PARTS && Next_Atom(file, at, list.end, &item); i++) {
        Read_M4a_Item(file, item, tags, &album_artist);
    }
    Set(tags->artist, album_artist);
    return true;
}

// ---- Vorbis comments, used by FLAC and Ogg ----

void Read_Comments(Source& source, SongTags* tags) {
    uint8_t number[4];
    if (!source.Read(number, 4) || !source.Skip(Le32(number)) || !source.Read(number, 4)) {  // The writer's name
        return;
    }
    const uint32_t count = std::min<uint32_t>(Le32(number), MAX_PARTS);
    for (uint32_t i = 0; i < count; i++) {
        if (!source.Read(number, 4)) {
            return;
        }
        const uint32_t length = Le32(number);
        std::string comment(std::min<size_t>(length, FIELD_BYTES), '\0');
        if (!source.Read(comment.data(), comment.size())) {
            return;
        }
        const size_t equals = comment.find('=');
        if (equals != std::string::npos) {
            std::string key = comment.substr(0, equals);
            for (char& c : key) {
                c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
            }
            const std::string_view value = std::string_view(comment).substr(equals + 1);
            if (key == "TITLE") {
                Set(tags->title, value);
            } else if (key == "ARTIST") {
                Set(tags->artist, value);
            } else if (key == "ALBUM") {
                Set(tags->album, value);
            } else if (key == "TRACKNUMBER" && tags->track == 0) {
                tags->track = Number(value);
            }
        }
        if (!source.Skip(length - comment.size())) {  // Such as the rest of a picture
            return;
        }
    }
}

// ---- FLAC ----

bool Read_Flac(Reader& file, SongTags* tags) {
    uint32_t at = Read_Leading_Tags(file, tags);
    uint8_t data[18];
    if (!file.Read(at, data, 4) || !Is(data, "fLaC")) {
        return false;
    }
    at += 4;
    // Comments count for more than an ID3 tag that was put in front
    SongTags comments;
    bool has_information = false;
    for (int block = 0; block < MAX_PARTS && file.Read(at, data, 4); block++) {
        const bool last = (data[0] & 0x80) != 0;
        const int type = data[0] & 0x7F;
        const uint32_t length = Be24(data + 1);
        const uint32_t from = at + 4;
        const uint32_t to = from + std::min(length, file.size - from);
        if (block == 0) {  // Must be the information about the sound
            if (type != 0 || length < sizeof(data) || !file.Read(from, data, sizeof(data))) {
                return false;
            }
            const uint32_t rate = Be24(data + 10) >> 4;
            const uint64_t samples = static_cast<uint64_t>(data[13] & 0x0F) << 32 | Be32(data + 14);
            if (rate == 0) {
                return false;
            }
            tags->seconds = Seconds(samples, rate);
            has_information = true;
        } else if (type == 4) {
            FileRange source(file, from, to);
            Read_Comments(source, &comments);
        }
        if (last || to - from < length) {
            break;
        }
        at = to;
    }
    tags->title = comments.title.empty() ? tags->title : comments.title;
    tags->artist = comments.artist.empty() ? tags->artist : comments.artist;
    tags->album = comments.album.empty() ? tags->album : comments.album;
    tags->track = comments.track == 0 ? tags->track : comments.track;
    return has_information;
}

// Comments hold pictures as a picture block of FLAC, written in base64
class Base64Source final : public Source {
    public:
        Base64Source(Source& source, uint32_t length) : source(source), left(length) {}

        bool Read(void* buffer, size_t length) override {
            uint8_t* out = static_cast<uint8_t*>(buffer);
            while (length > 0) {
                if (ready >= 8) {
                    ready -= 8;
                    if (out != nullptr) {
                        *out++ = static_cast<uint8_t>(bits >> ready);
                    }
                    length--;
                    continue;
                }
                if (at == filled) {
                    filled = std::min<size_t>(sizeof(part), left);
                    at = 0;
                    if (filled == 0 || !source.Read(part, filled)) {
                        return false;
                    }
                    left -= static_cast<uint32_t>(filled);
                }
                const char c = part[at++];
                const int value = c >= 'A' && c <= 'Z'   ? c - 'A'
                                  : c >= 'a' && c <= 'z' ? c - 'a' + 26
                                  : c >= '0' && c <= '9' ? c - '0' + 52
                                  : c == '+'             ? 62
                                  : c == '/'             ? 63
                                                         : -1;
                if (value < 0) {
                    return false;  // Such as '=', which only comes at the end
                }
                bits = bits << 6 | static_cast<uint32_t>(value);
                ready += 6;
            }
            return true;
        }
        bool Skip(size_t length) override { return Read(nullptr, length); }

        // Past what is left of the text
        bool Finish() { return source.Skip(left); }

    private:
        Source& source;
        uint32_t left;  // Characters that are still in the source
        char part[256] = {};
        size_t at = 0;
        size_t filled = 0;
        uint32_t bits = 0;
        int ready = 0;  // Bits not yet given out
};

void Read_Comment_Pictures(Source& source, Pictures& pictures) {
    static const char KEY[] = "METADATA_BLOCK_PICTURE=";
    constexpr uint32_t KEY_LENGTH = sizeof(KEY) - 1;
    uint8_t number[4];
    if (!source.Read(number, 4) || !source.Skip(Le32(number)) || !source.Read(number, 4)) {  // The writer's name
        return;
    }
    const uint32_t count = std::min<uint32_t>(Le32(number), MAX_PARTS);
    for (uint32_t i = 0; i < count && !pictures.Done(); i++) {
        if (!source.Read(number, 4)) {
            return;
        }
        uint32_t length = Le32(number);
        char key[KEY_LENGTH] = {};
        bool picture = length > KEY_LENGTH;
        if (picture) {
            if (!source.Read(key, KEY_LENGTH)) {
                return;
            }
            length -= KEY_LENGTH;
            for (uint32_t c = 0; c < KEY_LENGTH; c++) {
                const char letter = key[c] >= 'a' && key[c] <= 'z' ? static_cast<char>(key[c] - 'a' + 'A') : key[c];
                picture = picture && letter == KEY[c];
            }
        }
        if (picture) {
            Base64Source block(source, length);
            Offer_Flac_Picture(block, pictures);
            if (!pictures.Done() && !block.Finish()) {
                return;
            }
        } else if (!source.Skip(length)) {
            return;
        }
    }
}

void Read_Flac_Pictures(Reader& file, Pictures& pictures) {
    SongTags unused;
    uint32_t at = Read_Leading_Tags(file, &unused);
    uint8_t data[4];
    if (!file.Read(at, data, 4) || !Is(data, "fLaC")) {
        return;
    }
    at += 4;
    for (int block = 0; block < MAX_PARTS && !pictures.Done() && file.Read(at, data, 4); block++) {
        const bool last = (data[0] & 0x80) != 0;
        const int type = data[0] & 0x7F;
        const uint32_t length = Be24(data + 1);
        const uint32_t from = at + 4;
        const uint32_t to = from + std::min(length, file.size - from);
        FileRange source(file, from, to);
        if (type == 4) {
            Read_Comment_Pictures(source, pictures);
        } else if (type == 6) {
            Offer_Flac_Picture(source, pictures);
        }
        if (last || to - from < length) {
            break;
        }
        at = to;
    }
    if (!pictures.Done()) {
        Read_Leading_Tags(file, &unused, &pictures);  // Some put an ID3 tag in front
    }
}

// ---- Ogg, which is made of pages that each hold parts of the packets of one stream ----

struct OggPage {
    uint8_t flags;
    uint64_t granule;  // Which sample the page ends at. All ones if no packet ends on it
    uint32_t serial;   // Of the stream
    uint8_t segments;
    uint8_t lengths[255];
    uint32_t data;
    uint32_t end;   // Of the data that the file really has
    uint32_t next;  // Where the next page starts
};

bool Read_Page(Reader& file, uint32_t at, OggPage* page) {
    uint8_t header[27];
    if (!file.Read(at, header, sizeof(header)) || !Is(header, "OggS") || header[4] != 0) {
        return false;
    }
    page->flags = header[5];
    page->granule = static_cast<uint64_t>(Le32(header + 10)) << 32 | Le32(header + 6);
    page->serial = Le32(header + 14);
    page->segments = header[26];
    if (!file.Read(at + 27, page->lengths, page->segments)) {
        return false;
    }
    page->data = at + 27 + page->segments;
    uint32_t size = 0;
    for (int i = 0; i < page->segments; i++) {
        size += page->lengths[i];
    }
    page->next = page->data + size;
    page->end = page->data + std::min(size, file.size - page->data);
    return true;
}

// The packets of one stream, one at a time. A packet ends with a segment shorter than 255 bytes
class OggPackets final : public Source {
    public:
        OggPackets(Reader& file, uint32_t first_page, uint32_t serial) : file(file), next(first_page), serial(serial) {
            page.segments = 0;
        }

        bool Read(void* buffer, size_t length) override { return Take(static_cast<uint8_t*>(buffer), length); }
        bool Skip(size_t length) override { return Take(nullptr, length); }

        // Goes to the start of the packet after this one
        bool NextPacket() {
            while (!ends) {
                if (!NextSegment()) {
                    return false;
                }
            }
            at += left;
            left = 0;
            return NextSegment();
        }

        bool NextSegment() {
            at += left;
            left = 0;
            while (segment >= page.segments) {
                do {
                    if (!Read_Page(file, next, &page)) {
                        return false;
                    }
                    next = page.next;
                } while (page.serial != serial);
                segment = 0;
                at = page.data;
            }
            left = page.lengths[segment++];
            ends = left < 255;
            return true;
        }

    private:
        bool Take(uint8_t* buffer, size_t length) {
            while (length > 0) {
                if (left == 0 && (ends || !NextSegment())) {
                    return false;
                }
                const uint32_t part = static_cast<uint32_t>(std::min<size_t>(left, length));
                if (buffer != nullptr) {
                    if (!file.Read(at, buffer, part)) {
                        return false;
                    }
                    buffer += part;
                }
                at += part;
                left -= part;
                length -= part;
            }
            return true;
        }

        Reader& file;
        uint32_t next;  // Page
        const uint32_t serial;
        OggPage page = {};
        int segment = 0;
        uint32_t at = 0;
        uint32_t left = 0;  // Of the current segment
        bool ends = false;  // The current segment is the packet's last
};

// The sample that the last page of the stream ends at, which is its length
uint64_t Ogg_Last_Sample(Reader& file, uint32_t serial) {
    constexpr uint32_t PART = 4096;
    constexpr uint32_t LIMIT = 256 * 1024;  // A page is at most 64 KB
    std::vector<uint8_t> part(PART + 3);
    OggPage page = {};
    for (uint32_t end = file.size; end > 0 && file.size - end < LIMIT;) {
        const uint32_t start = end > PART ? end - PART : 0;
        const uint32_t length = std::min(file.size - start, PART + 3);  // 3 more, for a mark across two parts
        if (!file.Read(start, part.data(), length)) {
            break;
        }
        for (uint32_t i = end - start; i-- > 0;) {
            if (i + 4 <= length && Is(&part[i], "OggS") && Read_Page(file, start + i, &page) && page.serial == serial &&
                page.granule != UINT64_MAX) {
                return page.granule;
            }
        }
        end = start;
    }
    return 0;
}

enum OggCodec : uint8_t { VORBIS, OPUS, FLAC };

struct OggStream {
    OggCodec codec = VORBIS;
    uint32_t at = 0;  // Its first page
    uint32_t serial = 0;
    uint32_t rate = 0;
    uint32_t skipped = 0;  // Opus: samples at the start that are not played
};

// The first stream of sound
bool Find_Ogg_Stream(Reader& file, OggStream* stream) {
    static const char FLAC_IN_OGG[] = {0x7F, 'F', 'L', 'A', 'C', 0};
    // Every stream starts with a page that only says what it is, and all of those come first
    OggPage page = {};
    uint32_t at = 0;
    bool found = false;
    for (int i = 0; i < 16 && !found && Read_Page(file, at, &page) && (page.flags & 0x02) != 0; i++) {
        uint8_t data[30] = {};
        const uint32_t length = std::min<uint32_t>(sizeof(data), page.end - page.data);
        if (file.Read(page.data, data, length)) {
            if (length >= 16 && Is(data, "\x01vorbis")) {
                stream->codec = VORBIS;
                stream->rate = Le32(data + 12);
                found = true;
            } else if (length >= 12 && Is(data, "OpusHead")) {
                stream->codec = OPUS;
                stream->rate = 48000;  // Whatever the rate of the recording was
                stream->skipped = Le16(data + 10);
                found = true;
            } else if (length >= 30 && Is(data, FLAC_IN_OGG) && Is(data + 9, "fLaC")) {
                stream->codec = FLAC;
                stream->rate = Be24(data + 27) >> 4;
                found = true;
            }
        }
        if (!found) {
            at = page.next;
        }
    }
    stream->at = at;
    stream->serial = page.serial;
    return found && stream->rate != 0;
}

bool Read_Ogg(Reader& file, SongTags* tags) {
    OggStream stream;
    if (!Find_Ogg_Stream(file, &stream)) {
        return false;
    }
    OggPackets packets(file, stream.at, stream.serial);
    if (packets.NextSegment() && packets.NextPacket()) {
        uint8_t data[8] = {};
        if ((stream.codec == VORBIS && packets.Read(data, 7) && Is(data, "\x03vorbis")) ||
            (stream.codec == OPUS && packets.Read(data, 8) && Is(data, "OpusTags"))) {
            Read_Comments(packets, tags);
        } else if (stream.codec == FLAC) {  // A packet for each block of the metadata
            for (int block = 0; block < 100 && packets.Read(data, 4); block++) {
                if ((data[0] & 0x7F) == 4) {
                    Read_Comments(packets, tags);
                    break;
                }
                if ((data[0] & 0x80) != 0 || !packets.NextPacket()) {
                    break;
                }
            }
        }
    }
    const uint64_t last = Ogg_Last_Sample(file, stream.serial);
    tags->seconds = Seconds(last > stream.skipped ? last - stream.skipped : 0, stream.rate);
    return true;
}

void Read_Ogg_Pictures(Reader& file, Pictures& pictures) {
    OggStream stream;
    if (!Find_Ogg_Stream(file, &stream)) {
        return;
    }
    OggPackets packets(file, stream.at, stream.serial);
    if (!packets.NextSegment() || !packets.NextPacket()) {
        return;
    }
    uint8_t data[8] = {};
    if ((stream.codec == VORBIS && packets.Read(data, 7) && Is(data, "\x03vorbis")) ||
        (stream.codec == OPUS && packets.Read(data, 8) && Is(data, "OpusTags"))) {
        Read_Comment_Pictures(packets, pictures);
    } else if (stream.codec == FLAC) {
        for (int block = 0; block < 100 && !pictures.Done() && packets.Read(data, 4); block++) {
            if ((data[0] & 0x7F) == 4) {
                Read_Comment_Pictures(packets, pictures);
            } else if ((data[0] & 0x7F) == 6) {
                Offer_Flac_Picture(packets, pictures);
            }
            if ((data[0] & 0x80) != 0 || !packets.NextPacket()) {
                break;
            }
        }
    }
}

// ---- WAV ----

void Read_Wav_Info(Reader& file, uint32_t at, uint32_t end, SongTags* tags) {
    uint8_t header[8];
    for (int i = 0; i < MAX_PARTS && end - at >= sizeof(header) && file.Read(at, header, sizeof(header)); i++) {
        at += sizeof(header);
        const uint32_t length = std::min(Le32(header + 4), end - at);
        std::vector<uint8_t> value(std::min<size_t>(length, FIELD_BYTES));
        if (!file.Read(at, value.data(), value.size())) {
            return;
        }
        const std::string text = From_Latin1(value.data(), value.size());
        if (Is(header, "INAM")) {
            Set(tags->title, text);
        } else if (Is(header, "IART")) {
            Set(tags->artist, text);
        } else if (Is(header, "IPRD")) {
            Set(tags->album, text);
        } else if ((Is(header, "ITRK") || Is(header, "IPRT")) && tags->track == 0) {
            tags->track = Number(text);
        }
        at += length;
        at += std::min<uint32_t>(length & 1, end - at);  // Chunks start at even offsets
    }
}

bool Read_Wav(Reader& file, SongTags* tags) {
    uint8_t data[16];
    if (!file.Read(0, data, 12) || !Is(data, "RIFF") || !Is(data + 8, "WAVE")) {
        return false;
    }
    uint32_t bytes_per_second = 0;
    uint32_t sound = 0;
    bool has_sound = false;
    SongTags info;
    uint32_t at = 12;
    for (int chunk = 0; chunk < MAX_PARTS && file.Read(at, data, 8); chunk++) {
        const uint32_t from = at + 8;
        const uint32_t declared = Le32(data + 4);
        const uint32_t length = std::min(declared, file.size - from);
        if (Is(data, "fmt ")) {
            if (length >= 16 && file.Read(from, data, 16)) {
                bytes_per_second = Le32(data + 8);
            }
        } else if (Is(data, "data")) {
            sound = length;
            has_sound = true;
        } else if (Is(data, "LIST")) {
            if (length >= 4 && file.Read(from, data, 4) && Is(data, "INFO")) {
                Read_Wav_Info(file, from + 4, from + length, &info);
            }
        } else if (Is(data, "id3 ") || Is(data, "ID3 ")) {
            if (Id3v2_Size(file, from) > 0) {
                Read_Id3v2(file, from, tags);
            }
        }
        if (length < declared || file.size - from - length < (declared & 1)) {
            break;
        }
        at = from + length + (declared & 1);
    }
    Set(tags->title, info.title);
    Set(tags->artist, info.artist);
    Set(tags->album, info.album);
    tags->track = tags->track != 0 ? tags->track : info.track;
    tags->seconds = Seconds(sound, bytes_per_second);
    return has_sound && bytes_per_second > 0;
}

void Read_Wav_Pictures(Reader& file, Pictures& pictures) {
    uint8_t data[12];
    if (!file.Read(0, data, 12) || !Is(data, "RIFF") || !Is(data + 8, "WAVE")) {
        return;
    }
    SongTags unused;
    uint32_t at = 12;
    for (int chunk = 0; chunk < MAX_PARTS && !pictures.Done() && file.Read(at, data, 8); chunk++) {
        const uint32_t from = at + 8;
        const uint32_t declared = Le32(data + 4);
        const uint32_t length = std::min(declared, file.size - from);
        if ((Is(data, "id3 ") || Is(data, "ID3 ")) && Id3v2_Size(file, from) > 0) {
            Read_Id3v2(file, from, &unused, &pictures);
        }
        if (length < declared || file.size - from - length < (declared & 1)) {
            break;
        }
        at = from + length + (declared & 1);
    }
}

}  // namespace

AudioFormat AudioFormat_FromName(std::string_view name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string_view::npos || name.size() - dot > 5) {
        return AUDIO_UNKNOWN;
    }
    std::string extension(name.substr(dot + 1));
    for (char& c : extension) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    if (extension == "mp3") {
        return AUDIO_MP3;
    }
    if (extension == "aac") {
        return AUDIO_AAC;
    }
    if (extension == "m4a") {
        return AUDIO_M4A;
    }
    if (extension == "flac") {
        return AUDIO_FLAC;
    }
    if (extension == "wav") {
        return AUDIO_WAV;
    }
    if (extension == "ogg" || extension == "oga" || extension == "opus") {
        return AUDIO_OGG;
    }
    return AUDIO_UNKNOWN;
}

TagsResult SongTags_Read(FILE* file, uint32_t size, AudioFormat format, SongTags* tags) {
    *tags = SongTags();
    Reader reader(file, size);
    bool music = false;
    switch (format) {
        case AUDIO_MP3:
            music = Read_Mp3(reader, tags);
            break;
        case AUDIO_AAC:
            music = Read_Aac(reader, tags);
            break;
        case AUDIO_M4A:
            music = Read_M4a(reader, tags);
            break;
        case AUDIO_FLAC:
            music = Read_Flac(reader, tags);
            break;
        case AUDIO_WAV:
            music = Read_Wav(reader, tags);
            break;
        case AUDIO_OGG:
            music = Read_Ogg(reader, tags);
            break;
        case AUDIO_UNKNOWN:
            break;
    }
    if (reader.failed || ferror(file) != 0) {
        return TAGS_UNREADABLE;
    }
    return music ? TAGS_READ : TAGS_DAMAGED;
}

bool SongTags_ReadPicture(FILE* file, uint32_t size, AudioFormat format,
                          const std::function<bool(PictureStream&)>& use) {
    Reader reader(file, size);
    Pictures pictures(use);
    for (const bool front : {true, false}) {
        pictures.front = front;
        SongTags unused;
        switch (format) {
            case AUDIO_MP3:
            case AUDIO_AAC:
                Read_Leading_Tags(reader, &unused, &pictures);
                break;
            case AUDIO_M4A:
                Read_M4a_Pictures(reader, pictures);
                break;
            case AUDIO_FLAC:
                Read_Flac_Pictures(reader, pictures);
                break;
            case AUDIO_WAV:
                Read_Wav_Pictures(reader, pictures);
                break;
            case AUDIO_OGG:
                Read_Ogg_Pictures(reader, pictures);
                break;
            case AUDIO_UNKNOWN:
                break;
        }
        if (pictures.Done()) {
            break;
        }
    }
    return pictures.used;
}
