// Tests for setting up Wi-Fi from a phone: the requests of its page, the name server and the service, with the real Wi-Fi
// service on a pretend radio. See CMakeLists.txt for how to run them.
#include "DisplayService.h"
#include "DnsAnswer.h"
#include "SetupApi.h"
#include "SetupServer.h"
#include "SetupService.h"
#include "WifiNetworks.h"
#include "WifiService.h"
#include "setup_radio.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

template <typename Condition>
static bool Becomes(Condition condition, int most_ms = 10000) {
    for (int i = 0; i < most_ms / 5; i++) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return false;
}

// ---- What the service needs ----

static std::atomic<int> s_awake_time = 0;  // Seconds, of the newest hold for a setup
void Display_KeepAwake(AwakeReason reason, std::chrono::seconds time) {
    CHECK(reason == AWAKE_SETTING_UP);
    s_awake_time = static_cast<int>(time.count());
}

static std::atomic<bool> s_task_starts = true;
bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return s_task_starts && Service_StartTask(name, run, stack_bytes, priority);
}

static std::atomic<bool> s_server_works = true;
static std::atomic<bool> s_serving = false;
static std::atomic<int> s_starts = 0;
static std::atomic<int> s_phones = 0;
static std::atomic<uint32_t> s_random = 1234567;
bool SetupServer_Start() {
    CHECK(!s_serving);  // Never two at once
    s_serving = s_server_works.load();
    s_starts += s_serving ? 1 : 0;
    return s_serving;
}
void SetupServer_Stop() {
    CHECK(s_serving);
    s_serving = false;
}
std::string SetupServer_Address() { return "http://192.168.4.1"; }
int SetupServer_Phones() { return s_phones; }
uint32_t SetupServer_Random() { return s_random += 7654321; }

// ---- Requests ----

struct Wire : WebSource {
    std::string data;
    size_t at = 0;
    size_t lost_after = SIZE_MAX;
    int Read(uint8_t* buffer, size_t length) override {
        if (at >= lost_after || at >= data.size()) {
            return 0;
        }
        const size_t count = std::min({length, size_t(5), data.size() - at});  // In small pieces
        memcpy(buffer, data.data() + at, count);
        at += count;
        return static_cast<int>(count);
    }
};

static WebReply Post(const std::string& request, const std::string& text = "", const char* key = "1") {
    Wire wire;
    wire.data = text;
    return SetupApi_Handle({"/api/" + request, key, text.size(), &wire});
}

static std::string Ask(const std::string& request) { return Post(request).body.c_str(); }

static SetupState State() { return Setup_Info().status.state; }

static std::string Hotspot() {
    std::lock_guard<std::mutex> lock(g_radio.mutex);
    return g_radio.hotspot;
}

static WifiStatus Wifi_Now() {
    Event event;
    return Events_Latest(EVENT_WIFI, &event) ? event.wifi : WifiStatus();
}

static bool Is_Over() { return !s_serving && Hotspot().empty(); }

static void Open() {
    s_phones = 0;
    Setup_TurnOn();
    CHECK(Becomes([] { return State() == SETUP_WAITING; }));
}

static EventInbox s_events("test", {EVENT_SETUP});
static std::vector<SetupState> States() {
    std::vector<SetupState> all;
    Event event;
    while (s_events.Receive(&event, 0)) {
        all.push_back(event.setup.state);
    }
    return all;
}

// ---- Tests ----

static void Nothing_happens_until_it_is_turned_on() {
    CHECK(State() == SETUP_OFF && !s_serving && Hotspot().empty());
    Setup_TurnOff();
    const SetupInfo info = Setup_Info();
    CHECK(info.network.empty() && info.password.empty() && info.address.empty() && info.chosen.empty());
    CHECK(States().empty());
}

static void Sets_up_from_start_to_end() {
    Setup_TurnOn();
    CHECK(State() == SETUP_STARTING && Setup_Info().password.empty() && s_awake_time == SETUP_IDLE_SECONDS);
    CHECK(Becomes([] { return State() == SETUP_WAITING; }));
    const SetupInfo info = Setup_Info();
    CHECK(info.network.size() == 9 && info.network.starts_with("Mika-") && info.password.size() == 12);
    CHECK((info.network + info.password).find_first_of("\\;,:\"") == std::string::npos);  // The QR code has them as they are
    CHECK(Hotspot() == info.network + " " + info.password && g_radio.hotspot_devices == 1);
    CHECK(info.address == "http://192.168.4.1" && info.chosen.empty());
    s_phones = 1;
    CHECK(Becomes([] { return State() == SETUP_PHONE; }));
    CHECK(Ask("state") == "{\"state\":\"choosing\",\"name\":\"\"}");
    // It looked for networks by itself. One without a password, one that cannot be used, and one with an odd name
    CHECK(Becomes([] { return Ask("networks").ends_with("\"scanning\":false}"); }));
    CHECK(Ask("networks") == "{\"networks\":[{\"name\":\"Home\",\"level\":3,\"locked\":true},"
                             "{\"name\":\"Cafe\",\"level\":2,\"locked\":false},"
                             "{\"name\":\"Say \\\"hi\\\" \\\\ <b>\",\"level\":1,\"locked\":true},"
                             "{\"name\":\"Silent\",\"level\":0,\"locked\":false}],\"scanning\":false}");

    CHECK(Post("join", "Home\nwrong-password").status == 200);
    CHECK(Ask("state") == "{\"state\":\"joining\",\"name\":\"Home\"}");
    CHECK(Becomes([] { return State() == SETUP_FAILED; }));
    CHECK(Setup_Info().status.failure == WIFI_WRONG_PASSWORD && Setup_Info().chosen == "Home");
    CHECK(Setup_Info().password == info.password);  // The same network, so that the phone can try again
    CHECK(Ask("state") == "{\"state\":\"failed\",\"name\":\"Home\",\"why\":\"password\"}");
    CHECK(Ask("networks").find("wrong-password") == std::string::npos);

    CHECK(Post("join", "Home\nhome password: with, odd; letters").status == 200);
    CHECK(Becomes([] { return Ask("state") == "{\"state\":\"joined\",\"name\":\"Home\"}"; }));
    CHECK(!Hotspot().empty() && s_serving);  // The phone heard that
    CHECK(Becomes([] { return State() == SETUP_JOINED; }));
    CHECK(Setup_Info().chosen == "Home" && Setup_Info().password.empty() && s_awake_time == 0);
    CHECK(Becomes(Is_Over));
    CHECK(Becomes([] { return Wifi_Now().state == WIFI_CONNECTED; }) && Wifi_Now().asked);
    CHECK(SavedNetworks_Find("Home").has_value());
    std::vector<SetupState> states = States();
    states.erase(std::remove(states.begin(), states.end(), SETUP_JOINING), states.end());
    CHECK((states == std::vector<SetupState>{SETUP_STARTING, SETUP_WAITING, SETUP_PHONE, SETUP_FAILED, SETUP_JOINED}));

    // The network and password are new each time
    Open();
    CHECK(Setup_Info().network != info.network && Setup_Info().password != info.password && Setup_Info().chosen.empty());
    CHECK(Ask("state") == "{\"state\":\"choosing\",\"name\":\"\"}");
    Setup_TurnOff();
    CHECK(State() == SETUP_OFF && Setup_Info().password.empty() && s_awake_time == 0);
    CHECK(Becomes(Is_Over));
    CHECK(Becomes([] { return Wifi_Now().state == WIFI_CONNECTED; }) && !Wifi_Now().asked);  // Back to the saved one
    States();
}

static void Refuses_what_the_page_does_not_send() {
    Open();
    CHECK(Post("join", "Home\nx", nullptr).status == 403 && Post("networks", "", "0").status == 403);
    CHECK(Post("state", "", "").status == 403);
    CHECK(Post("nothing").status == 404 && SetupApi_Handle({"/api", "1", 0, nullptr}).status == 404);
    CHECK(Post("join").status == 400 && Post("join", "Home").status == 400 && Post("join", "\npassword").status == 400);
    CHECK(Post("join", std::string(33, 'n') + "\npassword").status == 400);
    CHECK(Post("join", "Home\n" + std::string(65, 'p')).status == 400);
    CHECK(Post("join", std::string(1000000, 'n')).status == 400);
    Wire lost;
    lost.data = "Home\npassword";
    lost.lost_after = 5;
    CHECK(SetupApi_Handle({"/api/join", "1", lost.data.size(), &lost}).status == 400);
    CHECK(Ask("state") == "{\"state\":\"choosing\",\"name\":\"\"}");  // None of it joined anything

    CHECK(Post("join", std::string(32, 'n') + "\n" + std::string(63, 'p')).status == 200);
    CHECK(Becomes([] { return Ask("state").ends_with("\"why\":\"not found\"}"); }));
    CHECK(Post("join", "Silent\n").status == 200);  // An open one, that gives no address
    CHECK(Becomes([] { return State() == SETUP_JOINING; }));
    Setup_TurnOff();  // Also stops joining
    CHECK(Becomes(Is_Over));
    CHECK(Becomes([] { return !Wifi_Now().asked; }) && !SavedNetworks_Find("Silent"));
}

static void Follows_the_phone() {
    Open();
    s_phones = 1;
    CHECK(Becomes([] { return State() == SETUP_PHONE; }));
    s_phones = 0;  // It left, so another one needs the code
    CHECK(Becomes([] { return State() == SETUP_WAITING; }));
    Post("join", "Home\nwrong-password");
    CHECK(Becomes([] { return State() == SETUP_FAILED; }));
    std::this_thread::sleep_for(1s);
    CHECK(State() == SETUP_FAILED);  // Shown for a while, also without the phone
    CHECK(Becomes([] { return State() == SETUP_WAITING; }));
    s_phones = 1;
    CHECK(Becomes([] { return State() == SETUP_FAILED; }));
    Setup_TurnOff();
    CHECK(Becomes(Is_Over));
}

static void Ends_when_nobody_uses_it() {
    Open();
    const auto start = std::chrono::steady_clock::now();
    const auto waited = [&] { return std::chrono::steady_clock::now() - start; };
    while (waited() < 2s) {
        Ask("state");  // The page asks by itself, so that is not use
        Ask("networks");
        std::this_thread::sleep_for(50ms);
    }
    Post("scan");  // This is
    CHECK(Becomes([] { return State() == SETUP_OFF; }));
    CHECK(waited() >= std::chrono::seconds(SETUP_IDLE_SECONDS + 2) && waited() < std::chrono::seconds(SETUP_IDLE_SECONDS + 4));
    CHECK(Becomes(Is_Over));
}

static void Tells_when_it_cannot_start() {
    s_server_works = false;
    Setup_TurnOn();
    CHECK(Becomes([] { return State() == SETUP_BROKEN; }));
    CHECK(!s_serving && Hotspot().empty() && s_awake_time == 0);
    s_server_works = true;
    std::this_thread::sleep_for(50ms);  // Until its task has ended
    s_task_starts = false;
    Setup_TurnOn();
    CHECK(State() == SETUP_BROKEN);
    s_task_starts = true;
    Open();
    Wifi_CloseHotspot(Setup_Info().network);  // Something else ended it
    CHECK(Becomes([] { return State() == SETUP_BROKEN; }));
    CHECK(Becomes(Is_Over));
}

static void Any_number_of_times_and_however_fast() {
    for (int i = 0; i < 60; i++) {
        Setup_TurnOn();
        Setup_TurnOn();
        std::this_thread::sleep_for(std::chrono::microseconds(i * 997 % 7000));
        Setup_TurnOff();
    }
    CHECK(Becomes(Is_Over));
    const int starts = s_starts;
    Open();
    Setup_TurnOn();  // Already on, so the same password
    CHECK(State() == SETUP_WAITING && s_starts == starts + 1);
    CHECK(Hotspot() == Setup_Info().network + " " + Setup_Info().password);
    Setup_TurnOff();
    CHECK(Becomes(Is_Over));
}

static void Does_not_take_an_earlier_network_for_its_own() {
    Wifi_ForgetAll();
    CHECK(Becomes([] { return Wifi_Now().state == WIFI_DISCONNECTED; }));
    g_radio.slow = 300ms;
    Open();
    Post("join", "Home\nhome password: with, odd; letters");
    CHECK(Becomes([] { return Wifi_Now().joined; }));
    Setup_TurnOff();  // Its network stays on for seconds, so that the phone hears that it worked
    CHECK(Becomes([] { return !s_serving; }));
    States();
    Open();
    std::this_thread::sleep_for(1s);
    CHECK((States() == std::vector<SetupState>{SETUP_STARTING, SETUP_WAITING}));
    CHECK(Hotspot() == Setup_Info().network + " " + Setup_Info().password);
    Setup_TurnOff();
    CHECK(Becomes(Is_Over));
    Wifi_ForgetAll();

    Wifi_OfferHotspot("Mika-upload", "upload-password");
    CHECK(Becomes([] { return Wifi_Now().hotspot; }));
    States();
    Wifi_CloseHotspot("Mika-upload");
    Open();
    std::this_thread::sleep_for(1s);
    CHECK((States() == std::vector<SetupState>{SETUP_STARTING, SETUP_WAITING}));
    Setup_TurnOff();
    CHECK(Becomes(Is_Over));
    g_radio.slow = 20ms;
}

// ---- The name server ----

static std::string Question(const std::string& name, uint8_t type, uint8_t flags = 1) {
    std::string packet = {0x12, 0x34, static_cast<char>(flags), 0x20, 0, 1, 0, 0, 0, 0, 0, 0};
    for (size_t at = 0; at < name.size();) {
        const size_t dot = std::min(name.find('.', at), name.size());
        packet += static_cast<char>(dot - at);
        packet += name.substr(at, dot - at);
        at = dot + 1;
    }
    return packet + std::string({0, 0, static_cast<char>(type), 0, 1});
}

static std::string Answer(const std::string& question) {
    static const uint8_t ADDRESS[4] = {192, 168, 4, 1};
    std::vector<uint8_t> packet(DNS_MOST_BYTES);  // On the heap, so that a tool sees a step past its end
    std::copy(question.begin(), question.begin() + std::min(question.size(), packet.size()), packet.begin());
    const size_t length = Dns_Answer(packet.data(), question.size(), ADDRESS);
    CHECK(length <= packet.size());
    return {packet.begin(), packet.begin() + length};
}

static void Every_name_leads_here() {
    const std::string question = Question("captive.apple.com", 1);
    const std::string answer = Answer(question);
    CHECK(answer.size() == question.size() + 16);
    CHECK(answer.substr(0, 12) == std::string({0x12, 0x34, char(0x85), 0, 0, 1, 0, 1, 0, 0, 0, 0}));
    CHECK(answer.substr(12, question.size() - 12) == question.substr(12));
    CHECK(answer.substr(question.size()) ==
          std::string({char(0xC0), 12, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4, char(192), char(168), 4, 1}));

    const std::string newer = Answer(Question("captive.apple.com", 28));  // There is no IPv6 address, which is no error
    CHECK(newer.size() == question.size() && newer.substr(2, 6) == std::string({char(0x85), 0, 0, 1, 0, 0}));
    // What modern phones add after the question is left out
    std::string extra = question + std::string({0, 0, 41, 4, char(0xD0), 0, 0, 0, 0, 0, 0});
    extra[11] = 1;
    CHECK(Answer(extra) == answer);
    CHECK(Answer(Question("", 1)).size() == 12 + 5 + 16);

    CHECK(Answer("").empty() && Answer(question.substr(0, 11)).empty());
    CHECK(Answer(Question("a.b", 1, 0x80)).empty());  // An answer
    CHECK(Answer(Question("a.b", 1, 0x28)).empty());  // Another operation
    std::string two = question;
    two[5] = 2;
    CHECK(Answer(two).empty());
    std::string pointer = question;
    pointer[12] = char(0xC0);
    CHECK(Answer(pointer).empty());
    for (size_t length = 12; length < question.size(); length++) {  // Cut off anywhere
        CHECK(Answer(question.substr(0, length)).empty());
    }
    std::string longest;
    while (longest.size() < 440) {
        longest += std::string(63, 'x') + ".";
    }
    CHECK(Answer(Question(longest + std::string(30, 'y'), 1)).size() <= DNS_MOST_BYTES);
    CHECK(Answer(Question(longest + std::string(45, 'y'), 1)).empty());  // No room for the answer
    CHECK(Answer(std::string(600, 'x')).empty());
    uint32_t number = 1;  // Whatever comes, it stays within the packet
    for (int i = 0; i < 20000; i++) {
        std::string noise = i % 2 == 0 ? question : std::string(i % 500, '\0');
        for (int j = 0; j < 4 && !noise.empty(); j++) {
            number = number * 1103515245 + 12345;
            noise[(number >> 8) % noise.size()] = static_cast<char>(number >> 20);
        }
        Answer(noise);
    }
}

int main() {
    g_started = true;  // See refusing_mutex.h
    g_radio.routers = {{{"Home", -40, WIFI_PASSWORD}, "home password: with, odd; letters"},
                       {{"Cafe", -65, WIFI_OPEN}, ""},
                       {{"Work", -50, WIFI_UNSUPPORTED}, ""},
                       {{"Say \"hi\" \\ <b>", -75, WIFI_PASSWORD}, "12345678"},
                       {{"Silent", -90, WIFI_OPEN}, "", false}};
    g_radio.slow = 20ms;
    CHECK(Wifi_Start());
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Every_name_leads_here);
    RUN(Nothing_happens_until_it_is_turned_on);
    RUN(Sets_up_from_start_to_end);
    RUN(Refuses_what_the_page_does_not_send);
    RUN(Follows_the_phone);
    RUN(Ends_when_nobody_uses_it);
    RUN(Tells_when_it_cannot_start);
    RUN(Any_number_of_times_and_however_fast);
    RUN(Does_not_take_an_earlier_network_for_its_own);
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // Without waiting for the tasks, which never end
}
