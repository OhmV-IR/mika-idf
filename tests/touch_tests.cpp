// Tests what the touch driver tells LVGL when reads of the chip fail, with a pretend chip and clock. See CMakeLists.txt
// for how to run them.
#include "Touch_CST816.h"

#include <cstdio>
#include <cstring>

#undef printf  // The fake Arduino.h catches what the driver prints, but not what the test does

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The pretend chip and clock ----

static uint32_t s_now = 0;
static bool s_finger;                 // On the chip
static uint16_t s_x, s_y;
static int s_reads_to_fail;
static int s_lines;                   // Lines about failed reads
static unsigned s_counted;            // The number in the last of them
static bool s_driver_may_report;      // A touch read asked I2C_Driver to print about failures

uint32_t millis() { return s_now; }

int Fake_Printf(const char* format, ...) {
    if (strncmp(format, "Touch: %u reads failed", 22) == 0) {
        va_list args;
        va_start(args, format);
        s_counted = va_arg(args, unsigned);
        va_end(args);
        s_lines++;
    }
    return 0;
}

bool I2C_Read(uint8_t, uint8_t, uint8_t* data, uint32_t length, bool report) {
    s_driver_may_report = s_driver_may_report || report;
    if (s_reads_to_fail > 0) {
        s_reads_to_fail--;
        return true;
    }
    memset(data, 0, length);
    if (s_finger) {
        data[1] = 1;
        data[2] = (uint8_t)(s_x >> 8);
        data[3] = (uint8_t)s_x;
        data[4] = (uint8_t)(s_y >> 8);
        data[5] = (uint8_t)s_y;
    }
    return false;
}
bool I2C_Write(uint8_t, uint8_t, const uint8_t*, uint32_t) { return false; }

// ---- Reading as LVGL does, every 30 ms ----

static uint16_t s_seen_x, s_seen_y;

static bool Read() {
    s_now += 30;
    return Touch_Read_Finger(&s_seen_x, &s_seen_y);
}

static void Finger(uint16_t x, uint16_t y) {
    s_finger = true;
    s_x = x;
    s_y = y;
}

static void Lift() {
    s_finger = false;
    s_reads_to_fail = 0;
    Read();
}

// ---- Tests ----

static void A_read_says_whether_it_worked() {
    Finger(100, 200);
    CHECK(Touch_Read_Data() && touch_data.points == 1 && touch_data.x == 100 && touch_data.y == 200);
    s_reads_to_fail = 1;
    s_x = 50;
    CHECK(!Touch_Read_Data() && touch_data.points == 1 && touch_data.x == 100);
    touch_data = {};
    Lift();
}

static void A_finger_is_seen_and_lifted_at_once() {
    CHECK(!Read());
    Finger(300, 40);
    CHECK(Read() && s_seen_x == 300 && s_seen_y == 40);
    s_finger = false;
    CHECK(!Read());
    s_reads_to_fail = 1;
    CHECK(!Read());  // A failed read makes no finger either
}

static void One_failed_read_during_a_press() {
    Finger(120, 270);
    CHECK(Read());
    s_reads_to_fail = 1;
    s_seen_x = s_seen_y = 0;
    CHECK(Read() && s_seen_x == 120 && s_seen_y == 270);
    CHECK(Read());
    s_finger = false;
    CHECK(!Read());
}

static void One_failed_read_during_a_drag() {
    Finger(280, 180);
    CHECK(Read() && s_seen_x == 280);
    s_x = 260;
    CHECK(Read() && s_seen_x == 260);
    s_x = 240;
    s_reads_to_fail = 1;
    CHECK(Read() && s_seen_x == 260 && s_seen_y == 180);  // Where it was last seen
    s_x = 220;
    CHECK(Read() && s_seen_x == 220);
    Lift();
    CHECK(!Read());
}

static void A_lift_after_a_failed_read_is_at_once() {
    Finger(120, 270);
    CHECK(Read());
    s_reads_to_fail = 1;
    s_finger = false;
    CHECK(Read());
    CHECK(!Read());
}

static void Reads_that_keep_failing_lift_the_finger() {
    Finger(120, 270);
    CHECK(Read());
    s_reads_to_fail = 1000;
    const uint32_t first_failure = s_now + 30;
    while (Read()) {
        CHECK(s_now - first_failure < 100);
        if (s_now - first_failure >= 1000) break;
    }
    CHECK(s_now - first_failure >= 100 && s_now - first_failure < 130);
    for (int i = 0; i < 100; i++) {
        CHECK(!Read());
    }
    // The chip answers again, with the finger still there
    s_reads_to_fail = 0;
    CHECK(Read() && s_seen_x == 120);
    // And a later failure is kept as long as the first one
    s_reads_to_fail = 3;
    CHECK(Read() && Read() && Read() && Read());
    Lift();
}

static void Failures_that_are_apart_do_not_add_up() {
    Finger(120, 270);
    CHECK(Read());
    for (int i = 0; i < 50; i++) {
        s_reads_to_fail = 3;
        CHECK(Read() && Read() && Read() && Read());
    }
    Lift();
}

static void Failed_reads_are_counted_without_flooding_the_log() {
    s_now += 60000;
    Read();  // Tells about the failures of the tests before this one
    s_now += 60000;
    const int lines = s_lines;
    const unsigned counted = s_counted;

    s_reads_to_fail = 1;
    Read();
    CHECK(s_lines == lines + 1 && s_counted == counted + 1);  // Told at once after a quiet time

    s_reads_to_fail = 1000;  // 30 seconds
    for (int i = 0; i < 1000; i++) {
        Read();
    }
    CHECK(s_lines >= lines + 3 && s_lines <= lines + 4);

    for (int i = 0; i < 400; i++) {  // The last ones are told although reads work again
        Read();
    }
    CHECK(s_counted == counted + 1001);
    const int after = s_lines;
    for (int i = 0; i < 1000; i++) {
        Read();
    }
    CHECK(s_lines == after);  // Nothing new, nothing said
    CHECK(!s_driver_may_report);
}

#define RUN(test)                \
    do {                         \
        printf("%s\n", #test);   \
        test();                  \
    } while (0)

int main() {
    RUN(A_read_says_whether_it_worked);
    RUN(A_finger_is_seen_and_lifted_at_once);
    RUN(One_failed_read_during_a_press);
    RUN(One_failed_read_during_a_drag);
    RUN(A_lift_after_a_failed_read_is_at_once);
    RUN(Reads_that_keep_failing_lift_the_finger);
    RUN(Failures_that_are_apart_do_not_add_up);
    RUN(Failed_reads_are_counted_without_flooding_the_log);
    printf(s_failures ? "%d checks failed\n" : "All tests passed\n", s_failures);
    return s_failures != 0;
}
