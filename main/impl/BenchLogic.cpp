#include "BenchLogic.h"

#include <algorithm>
#include <charconv>
#include <cstdarg>
#include <cstdio>
#include <cstring>

static constexpr uint32_t LIFTED_FOR_MS = 150;  // ScreenLogic.cpp takes a shorter gap for the same touch
static constexpr uint32_t LEAST_READS = 2;      // A busy UI task reads the panel late, and could miss a short tap

uint32_t Bench_Checksum(std::string_view text) {
    uint32_t crc = 0xFFFFFFFFu;
    for (char letter : text) {
        crc ^= (uint8_t)letter;
        for (int i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static std::string Hex(uint32_t value) {
    char text[9];
    snprintf(text, sizeof(text), "%08lx", (unsigned long)value);
    return text;
}

static std::string Line(const char* start, const std::string& text) {
    return start + text + " " + Hex(Bench_Checksum(text));
}

std::string Bench_EventLine(uint32_t number, const std::string& text) {
    return Line("@E ", std::to_string(number) + " " + text);
}

// Splits "#<number> <checksum> <command>". False if it is damaged
static bool Parse(const std::string& line, uint32_t* number, std::string* command) {
    const size_t first = line.find(' ');
    const size_t second = first == std::string::npos ? first : line.find(' ', first + 1);
    if (second == std::string::npos || line[0] != '#') {
        return false;
    }
    const std::string digits = line.substr(1, first - 1);
    const char* const end = digits.data() + digits.size();
    const auto result = std::from_chars(digits.data(), end, *number);
    if (result.ec != std::errc() || result.ptr != end) {
        return false;
    }
    *command = line.substr(second + 1);
    return line.substr(first + 1, second - first - 1) == Hex(Bench_Checksum(digits + " " + *command));
}

std::string BenchRequests::Handle(const std::string& line, BenchAnswer (*run)(const std::string& command)) {
    uint32_t number = 0;
    std::string command;
    if (!Parse(line, &number, &command)) {
        return "@B damaged";
    }
    if (!any || number != last_number) {
        const BenchAnswer answer = run(command);
        any = true;
        last_number = number;
        last_answer = Line("@B ", std::to_string(number) + (answer.ok ? " ok " : " err ") + answer.text);
    }
    return last_answer;
}

BenchWords Bench_Words(const std::string& text) {
    BenchWords words;
    size_t start = 0;
    while ((start = text.find_first_not_of(' ', start)) != std::string::npos) {
        const size_t end = std::min(text.find(' ', start), text.size());
        words.push_back(text.substr(start, end - start));
        start = end;
    }
    return words;
}

std::string Bench_Format(const char* format, ...) {
    char text[251];
    va_list values;
    va_start(values, format);
    vsnprintf(text, sizeof(text), format, values);
    va_end(values);
    return text;
}

bool Bench_FromHex(const std::string& digits, std::string* bytes) {
    bytes->clear();
    for (size_t i = 0; i < digits.size(); i += 2) {
        unsigned value = 0;
        const char* const start = digits.data() + i;
        const auto result = std::from_chars(start, start + std::min<size_t>(2, digits.size() - i), value, 16);
        if (result.ec != std::errc() || result.ptr != start + 2) {
            return false;
        }
        bytes->push_back((char)value);
    }
    return true;
}

std::string Bench_ToHex(const void* bytes, size_t count) {
    static constexpr char DIGITS[] = "0123456789abcdef";
    std::string text;
    text.reserve(count * 2);
    for (size_t i = 0; i < count; i++) {
        const uint8_t byte = static_cast<const uint8_t*>(bytes)[i];
        text += DIGITS[byte >> 4];
        text += DIGITS[byte & 15];
    }
    return text;
}

bool Bench_FileName(const std::string& name) {
    static constexpr std::string_view ALLOWED = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.";
    return !name.empty() && name.size() <= 40 && name[0] != '.' && name.find_first_not_of(ALLOWED) == std::string::npos;
}

bool Bench_Number(const std::string& word, int32_t* number) {
    const char* const end = word.data() + word.size();
    const auto result = std::from_chars(word.data(), end, *number);
    return result.ec == std::errc() && result.ptr == end;
}

void FakeTouch::Drag(int32_t new_from_x, int32_t new_from_y, int32_t new_to_x, int32_t new_to_y, uint32_t ms) {
    const std::lock_guard<std::mutex> lock(mutex);
    from_x = new_from_x;
    from_y = new_from_y;
    to_x = new_to_x;
    to_y = new_to_y;
    duration = ms;
    finger = Finger::WAITING;
}

bool FakeTouch::Busy() {
    const std::lock_guard<std::mutex> lock(mutex);
    return finger != Finger::NONE;
}

void FakeTouch::Fail(uint32_t reads) {
    const std::lock_guard<std::mutex> lock(mutex);
    fail = reads;
}

FakeTouch::Counts FakeTouch::Get() {
    const std::lock_guard<std::mutex> lock(mutex);
    return counts;
}

void FakeTouch::Read(uint8_t (&panel)[PANEL_BYTES], bool* worked, uint32_t now_ms) {
    const std::lock_guard<std::mutex> lock(mutex);
    counts.reads++;
    if (!*worked) {
        counts.failed++;
    } else if (panel[1] != 0) {
        counts.real++;
    }

    if (finger == Finger::WAITING) {
        finger = Finger::DOWN;
        since = now_ms;
        seen = 0;
        arrived = false;
    }
    const uint32_t passed = now_ms - since;
    bool touching = false;
    if (finger == Finger::DOWN) {
        if (!arrived || seen < LEAST_READS) {
            touching = true;
        } else {
            finger = Finger::LIFTED;
            since = now_ms;
        }
    } else if (finger == Finger::LIFTED && passed >= LIFTED_FOR_MS) {
        finger = Finger::NONE;
    }

    if (fail > 0) {  // Also hides the pretended finger, as a real read that fails does
        fail--;
        *worked = false;
        memset(panel, 0, PANEL_BYTES);
    } else if (touching) {
        seen++;
        arrived = passed >= duration;
        const int32_t part = (int32_t)std::min(passed, duration), whole = std::max<int32_t>((int32_t)duration, 1);
        const int32_t x = from_x + (to_x - from_x) * part / whole, y = from_y + (to_y - from_y) * part / whole;
        *worked = true;
        panel[0] = 0;
        panel[1] = 1;
        panel[2] = (uint8_t)(x >> 8);
        panel[3] = (uint8_t)x;
        panel[4] = (uint8_t)(y >> 8);
        panel[5] = (uint8_t)y;
    } else if (finger != Finger::NONE) {
        *worked = true;  // A lift. The driver would keep the finger down for a while after a read that failed
        memset(panel, 0, PANEL_BYTES);
    }
}
