// Tests for the calculations behind jumping in a file, mika_seek.h of the audio library. See CMakeLists.txt for how to
// run them.
#include "mika_seek.h"

#include <cstdio>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// A size table, of which the first `readable` bytes can be read
struct Table {
    std::vector<uint8_t> bytes;
    size_t readable = SIZE_MAX;
    size_t at = 0;
    int failed_reads = 0;

    explicit Table(const std::vector<uint32_t>& sizes) {
        for (const uint32_t size : sizes) {
            for (int shift = 24; shift >= 0; shift -= 8) {
                bytes.push_back(static_cast<uint8_t>(size >> shift));
            }
        }
    }
    auto Next() {
        return [this] {
            if (at >= bytes.size() || at >= readable) {
                failed_reads++;
                return -1;
            }
            return static_cast<int>(bytes[at++]);
        };
    }
};

static void Test_M4a_Table() {
    printf("The position after a time is found in the size table of an M4A file\n");
    const std::vector<uint32_t> sizes(3000, 300);
    Table table(sizes);
    CHECK(mika::m4aPositionAfter(table.Next(), 3000, 1000, 1000 + 1500 * 300 - 1) == 1000 + 1500 * 300);
    CHECK(table.failed_reads == 0);
    Table large({0x01020304});
    CHECK(mika::m4aPositionAfter(large.Next(), 1, 8, 9) == 8 + 0x01020304);

    printf("A card that is pulled ends the search at the first byte that fails\n");
    for (const size_t readable : {size_t{0}, size_t{1}, size_t{4001}}) {
        Table pulled(sizes);
        pulled.readable = readable;
        CHECK(mika::m4aPositionAfter(pulled.Next(), 3000, 1000, 800000) == -1);
        CHECK(pulled.failed_reads == 1);
    }

    printf("So does a table that is cut short, and one that ends before the position\n");
    Table cut(std::vector<uint32_t>(10, 300));
    CHECK(mika::m4aPositionAfter(cut.Next(), 3000, 1000, 800000) == -1);
    CHECK(cut.failed_reads == 1);
    Table ended(std::vector<uint32_t>(10, 300));
    CHECK(mika::m4aPositionAfter(ended.Next(), 10, 1000, 800000) == -1);
    CHECK(ended.failed_reads == 0);
}

static void Test_Jump_Position() {
    printf("A jump stays within the file, whatever the header says\n");
    const uint32_t file = 1'000'044;
    CHECK(mika::soundBytes(1'000'000, 44, file) == 1'000'000);
    CHECK(mika::soundBytes(500, 44, file) == 500);                        // There is something after the sound
    CHECK(mika::soundBytes(0xFFFFFFFF, 44, file) == 1'000'000);           // A WAV file that was written while recorded
    CHECK(mika::soundBytes(0xFFFFFFFF - 44, 44, file) == 1'000'000);      // What is left of that in Audio.cpp
    CHECK(mika::soundBytes(2'000'000, 44, file) == 1'000'000);            // Cut off
    CHECK(mika::soundBytes(1000, 44, 20) == 0);
    CHECK(mika::soundBytes(1000, 44, 0) == 1000);                         // The size of a web file is not always known

    const uint32_t sound = mika::soundBytes(0xFFFFFFFF, 44, file);
    CHECK(mika::jumpOffset(0.0f, sound, 1000) == 0);
    CHECK(mika::jumpOffset(0.25f, sound, 1000) == 250'000);
    CHECK(mika::jumpOffset(0.75f, sound, 1000) == 750'000);
    CHECK(mika::jumpOffset(1.0f, sound, 1000) == 999'000);
    CHECK(mika::jumpOffset(2.0f, sound, 1000) == 999'000);
    CHECK(mika::jumpOffset(-1.0f, sound, 1000) == 0);
    CHECK(mika::jumpOffset(0.5f, 1000, 1000) == -1);
    CHECK(mika::jumpOffset(1.0f, 0xFFFFFFFF, 1) == 0xFFFFFFFEu);
}

int main() {
    Test_M4a_Table();
    Test_Jump_Position();
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
