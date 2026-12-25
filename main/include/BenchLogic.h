// What tools/bench/bench.py and the device say to each other, and the finger it pretends to be. For Bench.cpp only.
// Uses only standard C++, so tests/ can run it on a PC.
//
// The USB port can lose characters, and log lines can end up between the answers. So each line has a checksum, and each
// request a number: if the answer does not arrive, the PC sends the same request again.
//     #<number> <checksum> <command>
//     @B <number> ok|err <answer> <checksum>
//     @E <number> <event> <checksum>
// The checksum is the CRC-32 of the rest, in 8 hexadecimal digits: for a request of "<number> <command>".
#pragma once
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

uint32_t Bench_Checksum(std::string_view text);

struct BenchAnswer {
    bool ok;
    std::string text;  // One line
};

// Runs each request once, also if it arrives several times
class BenchRequests {
    public:
        // The line to send back. run gets the command. A damaged request does not run.
        std::string Handle(const std::string& line, BenchAnswer (*run)(const std::string& command));

    private:
        bool any = false;
        uint32_t last_number = 0;
        std::string last_answer;
};

std::string Bench_EventLine(uint32_t number, const std::string& text);

using BenchWords = std::vector<std::string>;
BenchWords Bench_Words(const std::string& text);

// As printf, for up to 250 characters
std::string Bench_Format(const char* format, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 1, 2)))
#endif
    ;

// False if the word is not a whole number
bool Bench_Number(const std::string& word, int32_t* number);

// "4a6F" is the bytes 0x4a and 0x6f. False if it is something else
bool Bench_FromHex(const std::string& digits, std::string* bytes);
std::string Bench_ToHex(const void* bytes, size_t count);

// False if the name could lead out of the folder it is meant for
bool Bench_FileName(const std::string& name);

// Takes the place of the touch panel's answers. Safe from any task.
class FakeTouch {
    public:
        static constexpr size_t PANEL_BYTES = 6;

        struct Counts {
            uint32_t reads;
            uint32_t failed;  // By themselves
            uint32_t real;    // Saw a real finger
        };

        // A finger that moves in a straight line. The same start and end is a tap, or a long press
        void Drag(int32_t from_x, int32_t from_y, int32_t to_x, int32_t to_y, uint32_t ms);

        // True until the finger has been gone for so long that the next one is a new touch
        bool Busy();

        // Makes this many reads fail
        void Fail(uint32_t reads);

        Counts Get();

        // Call after each read of the panel, with what it answered and whether the read worked. Changes both
        void Read(uint8_t (&panel)[PANEL_BYTES], bool* worked, uint32_t now_ms);

    private:
        enum class Finger : uint8_t { NONE, WAITING, DOWN, LIFTED };

        std::mutex mutex;
        Finger finger = Finger::NONE;
        int32_t from_x = 0, from_y = 0, to_x = 0, to_y = 0;
        uint32_t duration = 0;
        uint32_t since = 0;  // When it came down or was lifted
        uint32_t seen = 0;   // How many reads saw it
        bool arrived = false;  // One of them at the end of its line
        uint32_t fail = 0;
        Counts counts = {};
};
