#include "LibraryIndex.h"

#include <algorithm>
#include <cstring>
#include <vector>

// "MLIB", version, number of songs, then each song, then a checksum of all of it. Numbers are little endian

static constexpr uint32_t MAGIC = 0x42494C4D;
static constexpr uint32_t VERSION = 1;
static constexpr size_t PART = 4096;  // Written and read this much at a time, from internal memory

static uint32_t Checksum(uint32_t checksum, const uint8_t* data, size_t length) {  // CRC-32, 4 bits at a time
    static const uint32_t TABLE[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
                                       0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
                                       0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    for (size_t i = 0; i < length; i++) {
        checksum ^= data[i];
        checksum = checksum >> 4 ^ TABLE[checksum & 0x0F];
        checksum = checksum >> 4 ^ TABLE[checksum & 0x0F];
    }
    return checksum;
}

namespace {

class Writer {
    public:
        explicit Writer(FILE* file) : file(file) { part.reserve(PART); }

        void Bytes(const void* data, size_t length) {
            const uint8_t* bytes = static_cast<const uint8_t*>(data);
            checksum = Checksum(checksum, bytes, length);
            for (size_t done = 0; done < length;) {
                const size_t count = std::min(PART - part.size(), length - done);
                part.insert(part.end(), bytes + done, bytes + done + count);
                done += count;
                if (part.size() == PART) {
                    Flush();
                }
            }
        }
        void Number(uint32_t number, int bytes) {
            uint8_t data[4] = {};
            for (int i = 0; i < bytes; i++) {
                data[i] = static_cast<uint8_t>(number >> (8 * i));
            }
            Bytes(data, bytes);
        }
        void Text(const PsramString& text) {
            const size_t length = std::min<size_t>(text.size(), UINT16_MAX);
            Number(static_cast<uint32_t>(length), 2);
            Bytes(text.data(), length);
        }
        bool Finish() {
            Number(~checksum, 4);
            Flush();
            return !failed;
        }

    private:
        void Flush() {
            failed = failed || fwrite(part.data(), 1, part.size(), file) != part.size();
            part.clear();
        }

        FILE* const file;
        std::vector<uint8_t> part;
        uint32_t checksum = UINT32_MAX;
        bool failed = false;
};

class Reader {
    public:
        explicit Reader(FILE* file) : file(file), part(PART) {}

        bool Bytes(void* data, size_t length) {
            uint8_t* bytes = static_cast<uint8_t*>(data);
            for (size_t done = 0; done < length;) {
                if (at == end) {
                    at = 0;
                    end = fread(part.data(), 1, part.size(), file);
                    if (end == 0) {
                        return false;
                    }
                }
                const size_t count = std::min(end - at, length - done);
                memcpy(bytes + done, &part[at], count);
                at += count;
                done += count;
            }
            checksum = Checksum(checksum, bytes, length);
            return true;
        }
        template <typename T>
        bool Number(T* number, int bytes) {
            uint8_t data[4];
            if (!Bytes(data, bytes)) {
                return false;
            }
            uint32_t value = 0;
            for (int i = 0; i < bytes; i++) {
                value |= static_cast<uint32_t>(data[i]) << (8 * i);
            }
            *number = static_cast<T>(value);
            return true;
        }
        bool Text(PsramString* text, size_t longest) {
            size_t length = 0;
            if (!Number(&length, 2) || length > longest) {
                return false;
            }
            text->resize(length);
            return Bytes(text->data(), length);
        }
        bool Finish() {
            const uint32_t expected = ~checksum;
            uint32_t stored = 0;
            return Number(&stored, 4) && stored == expected && at == end && fread(part.data(), 1, 1, file) == 0;
        }

    private:
        FILE* const file;
        std::vector<uint8_t> part;
        size_t at = 0;
        size_t end = 0;
        uint32_t checksum = UINT32_MAX;
};

}  // namespace

bool LibraryIndex_Write(FILE* file, const SongRecords& songs) {
    Writer writer(file);
    writer.Number(MAGIC, 4);
    writer.Number(VERSION, 4);
    writer.Number(static_cast<uint32_t>(songs.size()), 4);
    for (const SongRecord& song : songs) {
        writer.Text(song.path);
        writer.Text(song.title);
        writer.Text(song.artist);
        writer.Text(song.album);
        writer.Number(song.size, 4);
        writer.Number(song.modified, 4);
        writer.Number(song.seconds, 4);
        writer.Number(song.track, 2);
        writer.Number(song.damaged ? 1 : 0, 1);
    }
    return writer.Finish();
}

bool LibraryIndex_Read(FILE* file, SongRecords* songs) {
    Reader reader(file);
    uint32_t magic = 0;
    uint32_t version = 0;
    uint32_t count = 0;
    if (!reader.Number(&magic, 4) || magic != MAGIC || !reader.Number(&version, 4) || version != VERSION ||
        !reader.Number(&count, 4) || count > LIBRARY_MAX_SONGS) {
        return false;
    }
    songs->clear();
    for (uint32_t i = 0; i < count; i++) {
        SongRecord song;
        uint8_t damaged = 0;
        if (!reader.Text(&song.path, LIBRARY_MAX_PATH) || song.path.empty() || song.path[0] != '/' ||
            !reader.Text(&song.title, LIBRARY_MAX_PATH) || !reader.Text(&song.artist, LIBRARY_MAX_PATH) ||
            !reader.Text(&song.album, LIBRARY_MAX_PATH) || !reader.Number(&song.size, 4) ||
            !reader.Number(&song.modified, 4) || !reader.Number(&song.seconds, 4) || !reader.Number(&song.track, 2) ||
            !reader.Number(&damaged, 1)) {
            return false;
        }
        song.damaged = damaged != 0;
        songs->push_back(std::move(song));
    }
    return reader.Finish();
}
