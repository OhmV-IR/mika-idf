// Tests for what the device and tools/bench say to each other, and for the pretended finger. See CMakeLists.txt for how to
// run them. tools/bench/selftest.py has the same example lines, so that both sides agree.
#include "BenchLogic.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static std::vector<std::string> s_commands;  // That ran

static BenchAnswer Run(const std::string& command) {
    s_commands.push_back(command);
    return {command != "wrong", command == "wrong" ? "no such command" : "yes"};
}

static std::string Request(uint32_t number, const std::string& command) {
    char checksum[9];
    const std::string text = std::to_string(number) + " " + command;
    snprintf(checksum, sizeof(checksum), "%08lx", (unsigned long)Bench_Checksum(text));
    return "#" + std::to_string(number) + " " + checksum + " " + command;
}

static void Lines_look_like_those_of_the_PC() {
    BenchRequests requests;
    CHECK(Request(7, "info") == "#7 83b157f9 info");
    CHECK(requests.Handle("#7 83b157f9 info", Run) == "@B 7 ok yes 184304c7");
    CHECK(Bench_EventLine(0, "screen dimmed") == "@E 0 screen dimmed df1b0ada");
    CHECK(requests.Handle(Request(8, "wrong"), Run).starts_with("@B 8 err no such command "));
}

static void A_repeated_request_runs_once() {
    BenchRequests requests;
    const std::string first = requests.Handle(Request(1, "tap 180 90"), Run);
    CHECK(requests.Handle(Request(1, "tap 180 90"), Run) == first);
    CHECK(s_commands.size() == 1);
    requests.Handle(Request(2, "tap 180 90"), Run);
    CHECK((s_commands == std::vector<std::string>{"tap 180 90", "tap 180 90"}));

    BenchRequests zero;  // Zero is a number like any other, also as the first one
    zero.Handle(Request(0, "info"), Run);
    CHECK(s_commands.size() == 3);
}

static void A_damaged_request_does_not_run() {
    BenchRequests requests;
    const std::string good = Request(12, "set volume 50");
    for (size_t i = 0; i < good.size(); i++) {
        std::string changed = good, shorter = good;
        changed[i] ^= 1;
        shorter.erase(i, 1);
        CHECK(requests.Handle(changed, Run) == "@B damaged");
        CHECK(requests.Handle(shorter, Run) == "@B damaged");
        CHECK(requests.Handle(good.substr(0, i), Run) == "@B damaged");
    }
    for (const char* line : {"", "#", "# ", "#  ", "#1", "#1 ", "#1 00000000", "#-1 00000000 info", "#99999999999 00000000 info"}) {
        CHECK(requests.Handle(line, Run) == "@B damaged");
    }
    CHECK(s_commands.empty());
    CHECK(requests.Handle(good, Run) != "@B damaged");
}

static void Words_and_numbers() {
    CHECK((Bench_Words("  tap  180 90 ") == std::vector<std::string>{"tap", "180", "90"}));
    CHECK(Bench_Words("").empty() && Bench_Words("  ").empty());
    int32_t number = 0;
    CHECK(Bench_Number("-12", &number) && number == -12);
    for (const char* word : {"", "x", "12x", "1.5", "99999999999"}) {
        CHECK(!Bench_Number(word, &number));
    }
}

// ---- The pretended finger ----

struct Reading {
    bool worked;
    bool touched;
    int x;
    int y;
};

static Reading Read(FakeTouch& touch, uint32_t now, bool worked = true, bool real = false) {
    uint8_t panel[FakeTouch::PANEL_BYTES] = {};
    if (real) {
        panel[1] = 1;
        panel[3] = 33;
        panel[5] = 44;
    }
    touch.Read(panel, &worked, now);
    return {worked, panel[1] != 0, (panel[2] << 8) + panel[3], (panel[4] << 8) + panel[5]};
}

static void Files() {
    std::string bytes;
    CHECK(Bench_FromHex("4a6F00", &bytes) && bytes == std::string("Jo\0", 3));
    CHECK(Bench_ToHex("\x4a\xff", 3) == "4aff00");
    CHECK(Bench_FromHex("", &bytes) && bytes.empty());
    CHECK(!Bench_FromHex("4a6", &bytes) && !Bench_FromHex("4g", &bytes) && !Bench_FromHex("-1", &bytes));
    CHECK(Bench_FileName("right-2.wav") && !Bench_FileName("") && !Bench_FileName("../A.mp3") && !Bench_FileName("..") &&
          !Bench_FileName("a/b") && !Bench_FileName("a\\b"));
    CHECK(Bench_Format("%d %s", 7, "x") == "7 x");
}

static void A_tap_comes_and_goes() {
    FakeTouch touch;
    CHECK(!touch.Busy() && !Read(touch, 0).touched);
    touch.Drag(300, 20, 300, 20, 80);
    uint32_t down = 0;
    uint32_t now = 1000;
    for (; touch.Busy() && now < 3000; now += 30) {
        const Reading reading = Read(touch, now);
        CHECK(reading.worked);
        if (reading.touched) {
            CHECK(reading.x == 300 && reading.y == 20);
            CHECK(now == 1000 + down * 30);  // Without gaps
            down++;
        }
    }
    CHECK(down == 4);  // At 0, 30, 60 and 90 ms
    CHECK(now >= 1000 + 90 + 150 && now < 1400);
}

static void A_busy_screen_does_not_miss_a_tap() {
    FakeTouch touch;
    touch.Drag(5, 6, 5, 6, 80);
    CHECK(Read(touch, 1000).touched && Read(touch, 1500).touched);
    CHECK(!Read(touch, 2000).touched && touch.Busy());
    CHECK(!Read(touch, 2500).touched && !touch.Busy());
    touch.Drag(5, 6, 5, 6, 0);
    CHECK(Read(touch, 3000).touched && Read(touch, 3001).touched && !Read(touch, 3002).touched);
}

static void A_drag_reaches_its_end() {
    for (const uint32_t period : {7u, 30u, 95u}) {
        FakeTouch touch;
        touch.Drag(300, 10, 40, 350, 200);
        Reading last = Read(touch, 0xFFFFFFF0u);  // The clock may wrap around
        CHECK(last.x == 300 && last.y == 10);
        for (uint32_t passed = period; touch.Busy() && passed < 2000; passed += period) {
            const Reading reading = Read(touch, 0xFFFFFFF0u + passed);
            if (reading.touched) {
                CHECK(reading.x <= last.x && reading.y >= last.y);
                last = reading;
            }
        }
        CHECK(!touch.Busy() && last.x == 40 && last.y == 350);
    }
}

static void Failed_reads() {
    FakeTouch touch;
    touch.Drag(9, 9, 9, 9, 1000);
    CHECK(Read(touch, 0, false).touched);  // The panel sleeps, and does not answer, while nobody touches it
    touch.Fail(2);
    CHECK(!Read(touch, 30).worked && !Read(touch, 60).touched);
    CHECK(Read(touch, 90).touched);
    const FakeTouch::Counts counts = touch.Get();
    CHECK(counts.reads == 4 && counts.failed == 1 && counts.real == 0);
}

static void A_lift_is_answered_while_the_panel_sleeps() {
    FakeTouch touch;
    touch.Drag(9, 9, 9, 9, 0);
    CHECK(Read(touch, 0, false).touched && Read(touch, 30, false).touched);
    for (const uint32_t now : {60u, 90u}) {
        const Reading reading = Read(touch, now, false);
        CHECK(reading.worked && !reading.touched);
    }
}

static void A_real_finger_is_counted() {
    FakeTouch touch;
    const Reading reading = Read(touch, 0, true, true);
    CHECK(reading.touched && reading.x == 33 && reading.y == 44);
    touch.Drag(9, 9, 9, 9, 0);
    CHECK(Read(touch, 30, true, true).x == 9);
    Read(touch, 60, true, true);
    CHECK(!Read(touch, 90, true, true).touched);  // Not until the pretended touch is over
    CHECK(touch.Get().real == 4);
}

#define RUN(test)                  \
    do {                           \
        printf("%s\n", #test);     \
        s_commands.clear();        \
        test();                    \
    } while (0)

int main() {
    g_started = true;  // See refusing_mutex.h
    RUN(Lines_look_like_those_of_the_PC);
    RUN(A_repeated_request_runs_once);
    RUN(A_damaged_request_does_not_run);
    RUN(Words_and_numbers);
    RUN(Files);
    RUN(A_tap_comes_and_goes);
    RUN(A_busy_screen_does_not_miss_a_tap);
    RUN(A_drag_reaches_its_end);
    RUN(Failed_reads);
    RUN(A_lift_is_answered_while_the_panel_sleeps);
    RUN(A_real_finger_is_counted);
    printf("%d failures\n", s_failures);
    return s_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
