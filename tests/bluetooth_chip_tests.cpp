// Tests for the firmware of the Bluetooth chip: the messages between it and Mika, also damaged ones, the change of sample
// rate with two clocks that drift apart, and what it decides, with a pretend radio. See CMakeLists.txt for how to run them.
#include "BluetoothLink.h"
#include "ChipLogic.h"
#include "Retimer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <variant>
#include <vector>

using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static constexpr BluetoothAddress RED = {0x11, 0, 0, 0, 0, 1};
static constexpr BluetoothAddress BLUE = {0x22, 0, 0, 0, 0, 2};
static constexpr BluetoothAddress STRANGER = {0x33, 0, 0, 0, 0, 3};

// ---- The messages ----

static std::vector<LinkMessage> Examples() {
    LinkStatus status = {};
    status.firmware = 3;
    status.boot = 200;
    status.command = 255;
    status.state = LINK_CONNECTED;
    status.failure = LINK_NOT_PAIRED;
    status.scanning = true;
    status.sound = true;
    status.address = BLUE;
    status.volume = 127;
    status.volume_turns = 9;
    status.battery = LINK_UNKNOWN;
    status.ran_empty = 0x1234;
    status.overflowed = 0xFF00;
    status.longest_gap = 90;
    status.rate = 96000;
    return {LinkCommand{LINK_ALIVE, 0, 0, {}},
            LinkCommand{LINK_CONNECT, 77, 0, RED},
            LinkCommand{LINK_VOLUME, 255, 127, {}},
            LinkStatus{},
            status,
            LinkDevice{RED, true, false, -60, "Kopfhörer 🎧"},
            LinkDevice{BLUE, false, true, -127, ""},
            LinkDevice{BLUE, false, true, 0, std::string(LINK_LONGEST_NAME, 'x')},
            LinkButton{LINK_BUTTON_NEXT}};
}

static std::vector<LinkMessage> Read_All(LinkReader& reader, const std::vector<uint8_t>& bytes) {
    std::vector<LinkMessage> messages;
    for (const uint8_t byte : bytes) {
        std::optional<LinkMessage> message = reader.Add(byte);
        if (message.has_value()) {
            messages.push_back(*message);
        }
    }
    return messages;
}

static void Test_Messages() {
    printf("Messages arrive as they were sent\n");
    std::vector<uint8_t> bytes;
    for (const LinkMessage& message : Examples()) {
        Link_Write(message, bytes);
    }
    CHECK(static_cast<size_t>(std::count(bytes.begin(), bytes.end(), 0)) == Examples().size());
    LinkReader reader;
    CHECK(Read_All(reader, bytes) == Examples());
    CHECK(reader.Damaged() == 0);
}

static void Test_Damaged_Messages() {
    printf("Damaged messages are thrown away, and the next one is read\n");
    const LinkMessage good = LinkButton{LINK_BUTTON_PLAY};
    std::mt19937 random(1);
    int wrong = 0;
    int thrown_away = 0;
    for (const LinkMessage& message : Examples()) {
        std::vector<uint8_t> whole;
        Link_Write(message, whole);
        // Every bit turned round, every byte lost, and garbage before it
        std::vector<std::vector<uint8_t>> damaged;
        for (size_t i = 0; i < whole.size(); i++) {
            for (int bit = 0; bit < 8; bit++) {
                damaged.push_back(whole);
                damaged.back()[i] ^= static_cast<uint8_t>(1 << bit);
            }
            damaged.push_back(whole);
            damaged.back().erase(damaged.back().begin() + static_cast<std::ptrdiff_t>(i));
        }
        for (int i = 0; i < 300; i++) {
            std::vector<uint8_t> garbage(random() % 200);
            for (uint8_t& byte : garbage) {
                byte = static_cast<uint8_t>(random());
            }
            damaged.push_back(garbage);
        }
        for (std::vector<uint8_t>& bytes : damaged) {
            bytes.push_back(0);  // The next one starts after a pause, or its start is lost with this one
            Link_Write(good, bytes);
            LinkReader reader;
            const std::vector<LinkMessage> messages = Read_All(reader, bytes);
            CHECK(!messages.empty() && messages.back() == good);
            for (size_t i = 0; i + 1 < messages.size(); i++) {
                wrong += messages[i] == message ? 0 : 1;
            }
            thrown_away += reader.Damaged() > 0 ? 1 : 0;
        }
    }
    CHECK(wrong == 0);
    CHECK(thrown_away > 1000);
}

static void Test_Other_Version() {
    printf("Another version of the protocol is noticed\n");
    std::vector<uint8_t> bytes;
    Link_Write(LinkButton{LINK_BUTTON_PLAY}, bytes);
    // Version 7, with the checksum that belongs to it: CRC-16 of 07 04 01
    uint16_t crc = 0xFFFF;
    for (const uint8_t byte : {7, 4, 1}) {
        crc ^= static_cast<uint16_t>(byte << 8);
        for (int bit = 0; bit < 8; bit++) {
            crc = static_cast<uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0x1021 : crc << 1);
        }
    }
    LinkReader reader;
    const std::vector<uint8_t> other = {6, 7, 4, 1, static_cast<uint8_t>(crc), static_cast<uint8_t>(crc >> 8), 0};
    CHECK(Read_All(reader, other).empty());
    CHECK(reader.OtherVersion() == 7);
    CHECK(reader.Damaged() == 0);
    CHECK(Read_All(reader, bytes).size() == 1);
    CHECK(reader.OtherVersion() == 0);
}

static void Test_Names() {
    printf("Names and addresses\n");
    CHECK(Link_CutName("Buds\n\x7F 2") == "Buds 2");
    CHECK(Link_CutName("äöü", 5) == "äö");
    CHECK(Link_CutName("äöü", 6) == "äöü");
    CHECK(Link_CutName("🎧", 3).empty());
    CHECK(Link_AddressText({0xA1, 0xB2, 0x03, 0xD4, 0xE5, 0xF6}) == "A1:B2:03:D4:E5:F6");
}

// ---- The sample rate ----

// A tone that Mika plays at `rate` on a clock that is `ppm` off, arriving in pieces, while the headphones take sound in
// bursts. Keeps what they got
class Player {
    public:
        Player(uint32_t rate, double ppm) : rate(rate), step_us(1e6 / (rate * (1 + ppm / 1e6))) { CHECK(retimer.Init()); }

        void Run(double seconds, bool keep = false) {
            const double end_us = now_us + seconds * 1e6;
            while (now_us < end_us) {
                now_us += 1000;
                while (arrived_us + PIECE * step_us <= now_us) {
                    Arrive();
                }
                if (listening && now_us >= next_burst_us) {
                    // What is due at 44100 Hz, in pieces of 128 frames. Now and then the radio is busy, and it takes two
                    // bursts at once
                    next_burst_us += (++bursts % 50 == 0) ? 60000 : 30000;
                    due += (now_us - took_us) * Retimer::OUT_RATE / 1e6;
                    took_us = now_us;
                    while (due >= 128) {
                        Frame frames[128];
                        retimer.Read(frames, 128);
                        due -= 128;
                        if (keep) {
                            heard.insert(heard.end(), frames, frames + 128);
                        }
                    }
                }
            }
        }

        void Set_Rate(uint32_t new_rate) {
            rate = new_rate;
            step_us = 1e6 / rate;
        }

        void Listen(bool on) {
            listening = on;
            took_us = now_us;
            next_burst_us = now_us;
            due = 0;
            if (!on) {
                retimer.Pause();
            }
        }

        Retimer retimer;
        std::vector<Frame> heard;
        double hz = 1000;
        double loudness = 20000;
        int rate_changes = 0;

    private:
        static constexpr size_t PIECE = 240;

        void Arrive() {
            Frame frames[PIECE];
            for (Frame& frame : frames) {
                frame.left = static_cast<int16_t>(std::lrint(loudness * std::sin(angle)));
                frame.right = static_cast<int16_t>(-frame.left);
                angle = std::fmod(angle + 2 * std::numbers::pi * hz / rate, 2 * std::numbers::pi);
            }
            arrived_us += PIECE * step_us;
            rate_changes += retimer.Write(frames, PIECE, static_cast<int64_t>(arrived_us)) ? 1 : 0;
        }

        uint32_t rate;
        double step_us;
        double now_us = 0;
        double arrived_us = 0;
        double angle = 0;
        bool listening = true;
        double took_us = 0;
        double next_burst_us = 0;
        double due = 0;
        int bursts = 0;
};

// How much of the sound is something else than the tone, in decibels. Takes the best sine wave of any phase away
static double Noise_Db(const std::vector<Frame>& heard, double hz, double* loudness) {
    double worst = -200;
    *loudness = 1e9;
    // In short parts, because the speed changes a tiny bit all the time
    static constexpr size_t PART = 4410;
    for (size_t start = 0; start + PART <= heard.size(); start += 3 * PART) {
        double best = 1e30;
        double best_size = 0;
        for (double ppm = -1600; ppm <= 1600; ppm += 5) {
            const double turn = 2 * std::numbers::pi * hz * (1 + ppm / 1e6) / Retimer::OUT_RATE;
            // The sine and the cosine that fit best (least squares)
            double sines = 0;
            double cosines = 0;
            double all = 0;
            double ss = 0;
            double cc = 0;
            double sc = 0;
            for (size_t i = 0; i < PART; i++) {
                const double sample = heard[start + i].left;
                const double s = std::sin(turn * static_cast<double>(i));
                const double c = std::cos(turn * static_cast<double>(i));
                sines += sample * s;
                cosines += sample * c;
                all += sample * sample;
                ss += s * s;
                cc += c * c;
                sc += s * c;
            }
            const double a = (sines * cc - cosines * sc) / (ss * cc - sc * sc);
            const double b = (cosines * ss - sines * sc) / (ss * cc - sc * sc);
            const double size = std::sqrt(a * a + b * b);
            const double rest = std::max(all - a * sines - b * cosines, 1.0);
            if (rest / all < best) {
                best = rest / all;
                best_size = size;
            }
        }
        worst = std::max(worst, 10 * std::log10(best));
        *loudness = std::min(*loudness, best_size);
    }
    return worst;
}

static void Test_Rates() {
    printf("Each sample rate is recognised, and a tone stays a clean tone\n");
    for (const uint32_t rate : {8000U, 11025U, 16000U, 22050U, 32000U, 44100U, 48000U, 88200U, 96000U}) {
        Player player(rate, 60);
        player.Run(8);
        player.Run(1, true);
        const RetimerStatus status = player.retimer.Status();
        CHECK(status.rate == rate);
        CHECK(player.rate_changes == 1);
        CHECK(status.ran_empty == 0);
        CHECK(status.overflowed == 0);
        double loudness = 0;
        const double noise = Noise_Db(player.heard, player.hz, &loudness);
        printf("  %u Hz: noise %.0f dB, loudness %.0f, buffered %u of %u\n", rate, noise, loudness, status.buffered,
               status.aim);
        CHECK(noise < -60);
        CHECK(std::fabs(loudness - 20000) < 200);
        CHECK(std::all_of(player.heard.begin(), player.heard.end(),
                          [](const Frame& frame) { return std::abs(frame.left + frame.right) <= 1; }));
    }
}

static void Test_Too_High() {
    printf("What the headphones cannot play is left out instead of becoming another tone\n");
    Player player(96000, 0);
    player.hz = 30000;
    player.Run(8);
    player.Run(1, true);
    int loudest = 0;
    for (const Frame& frame : player.heard) {
        loudest = std::max(loudest, std::abs(frame.left));
    }
    printf("  30000 Hz becomes %d of 20000\n", loudest);
    CHECK(loudest < 100);
}

static void Test_Drift() {
    printf("Two clocks that drift apart\n");
    for (const double ppm : {-200.0, 200.0}) {
        Player player(48000, ppm);
        for (int minute = 0; minute < 10; minute++) {
            player.Run(60);
            const RetimerStatus status = player.retimer.Status();
            CHECK(status.buffered > status.aim / 4 && status.buffered < status.aim * 2);
        }
        double correction = 0;  // It follows the bursts a little, so take the average
        for (int i = 0; i < 1000; i++) {
            player.Run(0.05);
            correction += player.retimer.Status().correction_ppm / 1000.0;
        }
        const RetimerStatus status = player.retimer.Status();
        printf("  %.0f ppm: corrected by %.0f ppm, ran empty %u times, overflowed %u times\n", ppm, correction,
               status.ran_empty, status.overflowed);
        CHECK(status.ran_empty == 0);
        CHECK(status.overflowed == 0);
        CHECK(std::fabs(correction - ppm) < 30);
    }
}

static void Test_Changing() {
    printf("Another song at another rate, and pauses\n");
    Player player(44100, 0);
    player.Run(3);
    player.Set_Rate(48000);
    player.Run(3);
    CHECK(player.retimer.Status().rate == 48000);
    CHECK(player.rate_changes == 2);
    const uint32_t ran_empty = player.retimer.Status().ran_empty;

    player.Listen(false);
    player.Run(5);  // The buffer is full all the time, which is no fault
    player.Listen(true);
    player.Run(5);
    const RetimerStatus status = player.retimer.Status();
    CHECK(status.overflowed == 0);
    CHECK(status.ran_empty == ran_empty);
    CHECK(status.buffered < status.aim * 3 / 2);

    player.Listen(false);
    player.Run(2);
    player.loudness = 0;
    player.Run(2);
    player.Listen(true);
    player.Run(1, true);  // Nothing from before the pause
    CHECK(std::all_of(player.heard.begin(), player.heard.end(), [](const Frame& frame) { return frame.left == 0; }));
}

static void Test_Silence_First() {
    printf("Before there is sound, the headphones get silence\n");
    Retimer retimer;
    CHECK(retimer.Init());
    Frame frames[128];
    std::fill(std::begin(frames), std::end(frames), Frame{99, 99});
    retimer.Read(frames, 128);
    CHECK(std::all_of(std::begin(frames), std::end(frames), [](Frame frame) { return frame.left == 0 && frame.right == 0; }));
    CHECK(retimer.Status().ran_empty == 0);
}

// ---- What the chip decides ----

// Writes down what was asked. The test says what comes of it. As with the real one, nothing may be connected before the
// headphones that were to be disconnected are
class PretendRadio : public HeadphoneRadio {
    public:
        void Scan(bool on) override { calls.push_back(on ? "scan" : "stop scan"); }
        void Connect(const BluetoothAddress& address) override {
            CHECK(!closing.has_value());
            calls.push_back("connect " + Name(address));
        }
        void Disconnect(const BluetoothAddress& address) override {
            calls.push_back("disconnect " + Name(address));
            closing = address;
        }
        void Forget(const BluetoothAddress& address) override { calls.push_back("forget " + Name(address)); }
        void SetVolume(uint8_t volume) override { calls.push_back("volume " + std::to_string(volume)); }
        void SetSound(bool on) override { calls.push_back(on ? "sound" : "no sound"); }
        void Restart() override {
            calls.push_back("restart");
            closing.reset();
        }

        // Whether this was asked since the last Asked, and nothing else
        bool Asked(const std::vector<std::string>& expected) {
            const bool same = calls == expected;
            if (!same) {
                for (const std::string& call : calls) {
                    printf("    asked: %s\n", call.c_str());
                }
            }
            calls.clear();
            return same;
        }

        std::vector<std::string> calls;
        std::optional<BluetoothAddress> closing;

    private:
        static std::string Name(const BluetoothAddress& address) {
            return address == RED ? "red" : address == BLUE ? "blue" : address == STRANGER ? "stranger" : "other";
        }
};

class Chip {
    public:
        using Clock = ChipLogic::Clock;

        explicit Chip(const std::vector<PairedDevice>& paired = {})
            : logic(radio, paired, 1, [this](const std::vector<PairedDevice>& devices) { saved = devices; }, now) {
            saved = paired;
        }

        void Send(LinkCommandType type, const BluetoothAddress& address = {}, uint8_t value = 0) {
            logic.Received(LinkCommand{type, type == LINK_ALIVE ? uint8_t{0} : ++number, value, address}, now);
            Look();
        }
        void Happen(HeadphoneEvent::Type type, const BluetoothAddress& address = {}, int value = 0, const std::string& name = "") {
            if (type == HeadphoneEvent::DISCONNECTED && radio.closing == address) {
                radio.closing.reset();
            }
            logic.Happened({type, address, value, name}, now);
            Look();
        }
        void Wait(Clock::duration time, bool mika_plays = false) {
            for (const Clock::time_point end = now + time; now < end; now += 100ms) {
                if ((now.time_since_epoch() / 100ms) % 10 == 0) {
                    logic.Received(LinkCommand{LINK_ALIVE, 0, mika_plays ? uint8_t{1} : uint8_t{0}, {}}, now);
                }
                Look();
            }
        }
        void Look() {
            for (const LinkMessage& message : logic.Update(now)) {
                if (const auto* told = std::get_if<LinkStatus>(&message); told != nullptr) {
                    status = *told;
                    statuses++;
                } else if (const auto* device = std::get_if<LinkDevice>(&message); device != nullptr) {
                    devices.push_back(*device);
                } else if (const auto* button = std::get_if<LinkButton>(&message); button != nullptr) {
                    buttons.push_back(button->type);
                }
            }
        }
        // What Mika was told last about these headphones
        LinkDevice Told(const BluetoothAddress& address) const {
            const auto found = std::find_if(devices.rbegin(), devices.rend(),
                                            [&](const LinkDevice& device) { return device.address == address; });
            return found == devices.rend() ? LinkDevice{} : *found;
        }

        Clock::time_point now = Clock::time_point(1000s);
        PretendRadio radio;
        std::vector<PairedDevice> saved;
        LinkStatus status = {};
        int statuses = 0;
        std::vector<LinkDevice> devices;
        std::vector<LinkButtonType> buttons;
        ChipLogic logic;

    private:
        uint8_t number = 0;
};

static void Test_Pairing() {
    printf("Scan, pair, play, disconnect and forget\n");
    Chip chip;
    chip.Look();
    CHECK(chip.radio.Asked({}));
    CHECK(chip.status.state == LINK_IDLE && chip.status.volume == LINK_UNKNOWN);

    chip.Send(LINK_SCAN, {}, 1);
    CHECK(chip.radio.Asked({"scan"}));
    CHECK(chip.status.scanning && chip.status.command == 1);
    chip.Happen(HeadphoneEvent::FOUND, RED, -50);
    CHECK(chip.Told(RED) == (LinkDevice{RED, false, true, -50, ""}));
    chip.Happen(HeadphoneEvent::FOUND, RED, -52, "Red buds");
    CHECK(chip.Told(RED).name == "Red buds");
    chip.Happen(HeadphoneEvent::FOUND, BLUE, -70, "Blue cans");
    const size_t told = chip.devices.size();
    chip.Happen(HeadphoneEvent::FOUND, BLUE, -71, "Blue cans");
    CHECK(chip.devices.size() == told);  // Nothing that matters is new

    chip.Send(LINK_CONNECT, RED);
    CHECK(chip.radio.Asked({"stop scan", "connect red"}));
    CHECK(chip.status.state == LINK_CONNECTING && chip.status.address == RED && !chip.status.scanning);
    CHECK(chip.saved.empty());
    chip.Happen(HeadphoneEvent::SCAN_ENDED);
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    CHECK(chip.status.state == LINK_CONNECTED);
    CHECK(chip.saved == (std::vector<PairedDevice>{{RED, "Red buds"}}));
    CHECK(chip.Told(RED).paired);
    CHECK(chip.radio.Asked({}));

    chip.Send(LINK_ALIVE, {}, 1);
    CHECK(chip.radio.Asked({"sound"}));
    CHECK(!chip.status.sound);
    chip.Happen(HeadphoneEvent::SOUND_ON);
    CHECK(chip.status.sound);
    chip.Wait(20s, true);
    CHECK(chip.radio.Asked({}));
    chip.Wait(25s);  // Paused for a moment
    CHECK(chip.radio.Asked({}));
    chip.Wait(10s);
    CHECK(chip.radio.Asked({"no sound"}));
    CHECK(!chip.status.sound);

    chip.Send(LINK_DISCONNECT);
    CHECK(chip.radio.Asked({"disconnect red"}));
    CHECK(chip.status.state == LINK_IDLE);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    chip.Wait(300s);
    CHECK(chip.radio.Asked({}));  // The user did not want them any more
    CHECK(chip.status.failure == LINK_NO_FAILURE);

    chip.Send(LINK_FORGET, RED);
    CHECK(chip.radio.Asked({"forget red"}));
    CHECK(chip.saved.empty());
    CHECK(!chip.Told(RED).paired);
}

static void Test_Forgetting_All() {
    printf("The factory reset forgets them all\n");
    Chip chip({{RED, "Red"}, {BLUE, "Blue"}});
    chip.Look();
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    chip.radio.calls.clear();
    chip.Send(LINK_FORGET_ALL);
    CHECK(chip.radio.Asked({"disconnect red", "forget blue", "forget red"}));
    CHECK(chip.saved.empty());
    CHECK(!chip.Told(RED).paired && !chip.Told(BLUE).paired);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    chip.Wait(60s);
    CHECK(chip.radio.Asked({}));
}

static void Test_Coming_Back() {
    printf("Headphones that were turned off and on connect again, ten times\n");
    Chip chip({{RED, "Red"}, {BLUE, "Blue"}});
    chip.Look();
    CHECK(chip.radio.Asked({"connect red"}));  // As soon as the chip starts
    CHECK(chip.status.state == LINK_IDLE);     // Nobody asked for it, so no screen shows it
    CHECK(chip.Told(BLUE).paired);
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    CHECK(chip.status.state == LINK_CONNECTED);

    for (int i = 0; i < 10; i++) {
        chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
        CHECK(chip.status.state == LINK_IDLE && chip.status.failure == LINK_NO_FAILURE);
        CHECK(chip.radio.Asked({}));
        chip.Wait(5s);
        CHECK(chip.radio.Asked({"connect red"}));
        chip.Happen(HeadphoneEvent::DISCONNECTED, RED, 1);  // Still off
        CHECK(chip.status.failure == LINK_NO_FAILURE);
        chip.Wait(1s);
        if (i % 2 == 0) {
            chip.Wait(4s);
            CHECK(chip.radio.Asked({"connect red"}));
        }  // Otherwise the headphones do it first
        chip.Happen(HeadphoneEvent::CONNECTED, RED);
        CHECK(chip.status.state == LINK_CONNECTED);
    }

    printf("They are tried less often after a while, but for ever\n");
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    size_t in_hour = 0;
    for (int second = 0; second < 3600; second++) {
        chip.Wait(1s);
        if (!chip.radio.calls.empty()) {
            in_hour += chip.radio.calls.size();
            chip.radio.calls.clear();
            chip.Happen(HeadphoneEvent::DISCONNECTED, RED, 1);
        }
    }
    CHECK(in_hour > 100 && in_hour < 250);
    chip.Happen(HeadphoneEvent::CONNECTED, BLUE);  // Others that are paired may come instead
    CHECK(chip.status.state == LINK_CONNECTED && chip.status.address == BLUE);
    CHECK(chip.saved.front().address == BLUE);
}

static void Test_Strangers() {
    printf("Only headphones that the user chose get in\n");
    Chip chip({{RED, "Red"}});
    chip.Send(LINK_DISCONNECT);
    chip.radio.calls.clear();
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    chip.Happen(HeadphoneEvent::CONNECTED, STRANGER);
    CHECK(chip.radio.Asked({"disconnect stranger", "forget stranger"}));
    CHECK(chip.status.state == LINK_IDLE);
    CHECK(chip.saved.size() == 1);
    chip.Send(LINK_CONNECT, BLUE);
    CHECK(chip.status.state == LINK_CONNECTING);
    chip.Wait(12s);
    CHECK(chip.radio.Asked({}));
    chip.Happen(HeadphoneEvent::DISCONNECTED, STRANGER);
    CHECK(chip.radio.Asked({"connect blue"}));

    chip.Happen(HeadphoneEvent::CONNECTED, RED);  // While the user is waiting for others, which the radio then refuses
    chip.Happen(HeadphoneEvent::DISCONNECTED, BLUE);
    CHECK(chip.radio.Asked({"disconnect red"}));
    CHECK(chip.status.state == LINK_CONNECTING && chip.status.address == BLUE);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.radio.Asked({"connect blue"}));
    chip.Happen(HeadphoneEvent::CONNECTED, BLUE);
    CHECK(chip.status.state == LINK_CONNECTED && chip.status.address == BLUE);
}

static void Test_Failures() {
    printf("Why connecting failed\n");
    Chip chip;
    chip.Send(LINK_CONNECT, RED);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED, 1);
    CHECK(chip.status.state == LINK_IDLE && chip.status.failure == LINK_NOT_FOUND);
    chip.Send(LINK_CONNECT, RED);
    CHECK(chip.status.failure == LINK_NO_FAILURE);
    chip.Happen(HeadphoneEvent::PAIR_FAILED, RED);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.status.failure == LINK_NOT_PAIRED);
    chip.Send(LINK_CONNECT, RED);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.status.failure == LINK_NO_MUSIC);
    chip.radio.calls.clear();
    chip.Send(LINK_CONNECT, RED);
    chip.Wait(30s);  // Nothing at all happens
    CHECK(chip.radio.Asked({"connect red", "disconnect red"}));
    CHECK(chip.status.state == LINK_IDLE && chip.status.failure == LINK_NO_MUSIC);
    CHECK(chip.saved.empty());
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.status.failure == LINK_NO_MUSIC);
    chip.Send(LINK_CONNECT, RED);
    chip.Wait(30s);  // Again, so the radio hangs
    CHECK(chip.radio.Asked({"connect red", "restart", "disconnect red"}));

    printf("Headphones that were reset are paired again, once\n");
    Chip second({{RED, "Red"}});
    second.Send(LINK_DISCONNECT);
    second.Happen(HeadphoneEvent::DISCONNECTED, RED);
    second.radio.calls.clear();
    second.Send(LINK_CONNECT, RED);
    second.Happen(HeadphoneEvent::PAIR_FAILED, RED);
    second.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(second.radio.Asked({"connect red", "forget red", "connect red"}));
    CHECK(second.status.state == LINK_CONNECTING);
    second.Happen(HeadphoneEvent::CONNECTED, RED);
    CHECK(second.status.state == LINK_CONNECTED && second.saved.size() == 1);

    Chip third({{RED, "Red"}});
    third.Send(LINK_DISCONNECT);
    third.Happen(HeadphoneEvent::DISCONNECTED, RED);
    third.Send(LINK_CONNECT, RED);
    for (int i = 0; i < 2; i++) {
        third.Happen(HeadphoneEvent::PAIR_FAILED, RED);
        third.Happen(HeadphoneEvent::DISCONNECTED, RED);
    }
    CHECK(third.status.state == LINK_IDLE && third.status.failure == LINK_NOT_PAIRED);
    CHECK(third.saved.empty());

    printf("When they come back by themselves, no pairing is thrown away\n");
    Chip fourth({{RED, "Red"}});
    fourth.Look();
    fourth.Happen(HeadphoneEvent::PAIR_FAILED, RED);
    fourth.Happen(HeadphoneEvent::DISCONNECTED, RED);
    fourth.Wait(120s);
    CHECK(fourth.radio.Asked({"connect red"}));
    CHECK(fourth.saved.size() == 1);
}

static void Test_Switching() {
    printf("From one to another\n");
    Chip chip({{RED, "Red"}, {BLUE, "Blue"}});
    chip.Look();
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    chip.radio.calls.clear();
    chip.Wait(2s, true);
    chip.Happen(HeadphoneEvent::SOUND_ON);
    CHECK(chip.radio.Asked({"sound"}));
    chip.Send(LINK_CONNECT, BLUE);
    CHECK(chip.radio.Asked({"no sound", "disconnect red"}));
    CHECK(chip.status.state == LINK_CONNECTING && chip.status.address == BLUE);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.radio.Asked({"connect blue"}));
    chip.Happen(HeadphoneEvent::CONNECTED, BLUE);
    chip.Wait(1s, true);
    CHECK(chip.radio.Asked({"sound"}));
    CHECK(chip.saved.front().address == BLUE);

    chip.Send(LINK_CONNECT, RED);
    CHECK(chip.radio.Asked({"no sound", "disconnect blue"}));
    chip.Wait(14s);  // Blue is out of range
    CHECK(chip.radio.Asked({}));
    CHECK(chip.status.state == LINK_CONNECTING && chip.status.address == RED);
    chip.Happen(HeadphoneEvent::DISCONNECTED, BLUE);
    CHECK(chip.radio.Asked({"connect red"}));

    chip.Send(LINK_FORGET, RED);  // While connecting to them
    CHECK(chip.radio.Asked({"disconnect red", "forget red"}));
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.status.state == LINK_IDLE);
    CHECK(chip.saved.size() == 1);

    printf("Another choice while the first are still connecting\n");
    chip.Send(LINK_CONNECT, RED);
    chip.Send(LINK_CONNECT, BLUE);
    CHECK(chip.radio.Asked({"connect red", "disconnect red"}));  // Which the radio ignores
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    CHECK(chip.radio.Asked({"disconnect red"}));
    CHECK(chip.status.state == LINK_CONNECTING && chip.status.address == BLUE);
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.radio.Asked({"connect blue"}));
    chip.Happen(HeadphoneEvent::CONNECTED, BLUE);

    printf("The radio never disconnects\n");
    chip.Send(LINK_CONNECT, RED);
    chip.Wait(29s);
    CHECK(chip.radio.Asked({"disconnect blue"}));
    chip.Wait(2s);
    CHECK(chip.radio.Asked({"restart", "connect red"}));
}

static void Test_Volume() {
    printf("The volume of the headphones\n");
    Chip chip({{RED, "Red"}});
    chip.Send(LINK_VOLUME, {}, 70);
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    CHECK(chip.status.volume == LINK_UNKNOWN);
    chip.radio.calls.clear();
    chip.Happen(HeadphoneEvent::HAS_VOLUME, RED);
    CHECK(chip.radio.Asked({"volume 70"}));
    CHECK(chip.status.volume == 70);
    chip.Happen(HeadphoneEvent::VOLUME, RED, 68);  // They have fewer steps, and say so
    CHECK(chip.status.volume == 70 && chip.status.volume_turns == 0);
    chip.Wait(1s);
    chip.Happen(HeadphoneEvent::VOLUME, RED, 76);
    CHECK(chip.status.volume == 76 && chip.status.volume_turns == 1);
    chip.Send(LINK_VOLUME, {}, 76);
    CHECK(chip.radio.Asked({}));
    chip.Send(LINK_VOLUME, {}, 20);
    CHECK(chip.radio.Asked({"volume 20"}));
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED);
    CHECK(chip.status.volume == LINK_UNKNOWN);
}

static void Test_Sound_Trouble() {
    printf("Sound that does not start, or stops\n");
    Chip chip({{RED, "Red"}});
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    chip.radio.calls.clear();
    chip.Send(LINK_ALIVE, {}, 1);
    chip.Happen(HeadphoneEvent::SOUND_OFF);
    CHECK(chip.radio.Asked({"sound"}));
    chip.Wait(1s, true);
    CHECK(chip.radio.Asked({"sound"}));
    chip.Wait(4s, true);  // No answer at all
    CHECK(chip.radio.Asked({"sound"}));
    chip.Happen(HeadphoneEvent::SOUND_ON);
    chip.Wait(60s, true);
    CHECK(chip.radio.Asked({}));

    printf("Mika is gone\n");
    chip.now += 6s;
    chip.Look();
    chip.now += 31s;
    chip.Look();
    CHECK(chip.radio.Asked({"no sound"}));
    CHECK(chip.status.state == LINK_CONNECTED);
}

static void Test_Repeating() {
    printf("Everything is told again and again, and a repeated command is carried out once\n");
    Chip chip({{RED, "Red"}, {BLUE, "Blue"}});
    chip.Look();
    chip.Happen(HeadphoneEvent::CONNECTED, RED);
    chip.statuses = 0;
    chip.devices.clear();
    chip.Wait(10s);
    CHECK(chip.statuses >= 9 && chip.statuses <= 11);
    CHECK(chip.Told(RED).paired && chip.Told(BLUE).paired);
    CHECK(chip.devices.size() <= 11);

    chip.radio.calls.clear();
    const LinkCommand command = {LINK_SCAN, 50, 1, {}};
    chip.logic.Received(command, chip.now);
    chip.Look();
    chip.Happen(HeadphoneEvent::SCAN_ENDED);
    const int before = chip.statuses;
    chip.logic.Received(command, chip.now);
    chip.Look();
    CHECK(chip.radio.Asked({"scan"}));
    CHECK(chip.statuses == before + 1);  // The answer again

    chip.Happen(HeadphoneEvent::BUTTON, RED, LINK_BUTTON_NEXT);
    chip.Look();
    CHECK(chip.buttons == std::vector<LinkButtonType>{LINK_BUTTON_NEXT});
}

static void Test_Scanning() {
    printf("A scan waits for a try to come back, and forgets what the one before found\n");
    Chip chip({{RED, "Red"}});
    chip.Look();
    CHECK(chip.radio.Asked({"connect red"}));
    chip.Send(LINK_SCAN, {}, 1);
    CHECK(chip.status.scanning);
    CHECK(chip.radio.Asked({}));
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED, 1);
    CHECK(chip.radio.Asked({"scan"}));
    chip.Happen(HeadphoneEvent::FOUND, BLUE, -40, "Blue");
    chip.Happen(HeadphoneEvent::FOUND, RED, -40, "Red");
    CHECK(chip.Told(RED).paired && chip.Told(RED).found);
    chip.Wait(20s);
    CHECK(chip.radio.Asked({}));  // No tries during the scan
    chip.Happen(HeadphoneEvent::SCAN_ENDED);
    CHECK(!chip.status.scanning);
    chip.Look();
    CHECK(chip.radio.Asked({"connect red"}));
    chip.Happen(HeadphoneEvent::DISCONNECTED, RED, 1);
    chip.Send(LINK_SCAN, {}, 1);
    CHECK(!chip.Told(BLUE).found && !chip.Told(BLUE).paired);
    chip.Wait(45s);  // The radio never says that it ended
    CHECK(!chip.status.scanning);
}

static void Test_Many() {
    printf("Too many headphones\n");
    Chip chip;
    for (uint8_t i = 0; i < 12; i++) {
        const BluetoothAddress address = {1, 2, 3, 4, 5, i};
        chip.Send(LINK_CONNECT, address);
        chip.Happen(HeadphoneEvent::CONNECTED, address);
        chip.Send(LINK_DISCONNECT);
        chip.Happen(HeadphoneEvent::DISCONNECTED, address);
    }
    CHECK(chip.saved.size() == ChipLogic::MOST_PAIRED);
    CHECK(chip.saved.front().address[5] == 11 && chip.saved.back().address[5] == 4);
    chip.Send(LINK_SCAN, {}, 1);
    for (int i = 0; i < 200; i++) {
        chip.Happen(HeadphoneEvent::FOUND, {9, 9, 9, 9, 9, static_cast<uint8_t>(i)}, -50, "x");
    }
    chip.devices.clear();
    chip.Wait(30s);
    std::vector<BluetoothAddress> all;
    for (const LinkDevice& device : chip.devices) {
        if (std::find(all.begin(), all.end(), device.address) == all.end()) {
            all.push_back(device.address);
        }
    }
    CHECK(all.size() == 24);
}

int main() {
    Test_Messages();
    Test_Damaged_Messages();
    Test_Other_Version();
    Test_Names();
    Test_Silence_First();
    Test_Rates();
    Test_Too_High();
    Test_Drift();
    Test_Changing();
    Test_Pairing();
    Test_Forgetting_All();
    Test_Coming_Back();
    Test_Strangers();
    Test_Failures();
    Test_Switching();
    Test_Volume();
    Test_Sound_Trouble();
    Test_Repeating();
    Test_Scanning();
    Test_Many();
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
