// Tests for the Wi-Fi service, with a pretend radio, and a pretend clock where only the logic is tested.
// See CMakeLists.txt for how to run them.
#include "Events.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "WifiDriver.h"
#include "WifiLogic.h"
#include "WifiNetworks.h"
#include "WifiService.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono;
using namespace std::chrono_literals;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the service needs ----

static std::mutex s_store_mutex;
static std::string s_stored;

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string* value) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    *value = s_stored;
    return !s_stored.empty();
}
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string& value) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    s_stored = value;
    return true;
}
bool SettingsStore_Erase() { return true; }

static std::atomic<bool> s_tasks_start = true;

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    if (s_tasks_start) {
        std::thread(run).detach();
    }
    return s_tasks_start;
}

// ---- The radio ----

static constexpr uint8_t LEFT = 8, WRONG = 15, GONE = 201, BEACON_TIMEOUT = 200;

struct Radio {
    std::mutex mutex;
    std::vector<std::string> log;
    std::vector<WifiFound> found;
    uint32_t check = 0;
    bool works = true;
    bool automatic = false;  // Answers at once, for the tests of the whole service
    std::vector<WifiNetwork> routers;
    bool internet = true;
    bool linked = false;
};
static Radio s_radio;

static void Report(decltype(WifiWork::type) type, uint8_t detail = 0, uint32_t check = 0) {
    Event event = {EVENT_WIFI_WORK, {}};
    event.wifi_work = {type, detail, check};
    Events_Publish(event);
}

static bool Do(const std::string& action) {
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    s_radio.log.push_back(action);
    return s_radio.works;
}

// What the service told the radio to do since the last time, such as "scan; join Home"
static std::string Done() {
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    std::string all;
    for (const std::string& action : s_radio.log) {
        all += (all.empty() ? "" : "; ") + action;
    }
    s_radio.log.clear();
    return all;
}

bool WifiDriver_Start() { return s_radio.works; }
bool WifiDriver_Scan() {
    if (s_radio.automatic) {
        Report(WifiWork::SCANNED, 1);
    }
    return Do("scan");
}
void WifiDriver_StopScan() { Do("stop scan"); }
std::vector<WifiFound> WifiDriver_TakeFound() {
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    return s_radio.found;
}
bool WifiDriver_Connect(const WifiNetwork& network) {
    const bool works = Do("join " + network.name);
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    if (s_radio.automatic) {
        for (const WifiNetwork& router : s_radio.routers) {
            if (router.name == network.name) {
                s_radio.linked = router.password == network.password;
                Report(s_radio.linked ? WifiWork::LINKED : WifiWork::UNLINKED, WRONG);
                if (s_radio.linked) {
                    Report(WifiWork::ADDRESSED);
                }
                return works;
            }
        }
        Report(WifiWork::UNLINKED, GONE);
    }
    return works;
}
void WifiDriver_Disconnect() {
    Do("leave");
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    if (s_radio.automatic) {
        s_radio.linked = false;
        Report(WifiWork::UNLINKED, LEFT);
    }
}
void WifiDriver_CheckInternet(uint32_t check) {
    Do("check");
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    s_radio.check = check;
    if (s_radio.automatic) {
        Report(WifiWork::CHECKED, s_radio.internet ? 1 : 0, check);
    }
}

// ---- The logic, with a pretend clock ----

static const WifiNetwork HOME = {"Home", "home-password"};
static const WifiNetwork WORK = {"Work", "work-password"};
static const WifiNetwork CAFE = {"Cafe", ""};

struct Device {
    WifiLogic logic;
    WifiLogic::Time now = steady_clock::now();

    explicit Device(const std::vector<WifiNetwork>& saved = {}) {
        SETTING_WIFI_NETWORKS.Set("");
        for (auto network = saved.rbegin(); network != saved.rend(); ++network) {
            SavedNetworks_Add(*network);
        }
        s_radio.works = true;
        Done();
        logic.Update(now);
    }

    void Update() {
        // As the service does. It must settle, instead of keeping the task busy
        int updates = 0;
        do {
            logic.Update(now);
            updates++;
        } while (logic.NextUpdate() <= now && updates < 20);
        CHECK(updates < 20);
    }
    void Wait(steady_clock::duration time) {
        const auto end = now + time;
        while (logic.NextUpdate() <= end) {
            now = std::max(now, logic.NextUpdate());
            Update();
        }
        now = end;
    }
    void Join(const WifiNetwork& network) { logic.Join(network, now); Update(); }
    void Cancel() { logic.Cancel(now); Update(); }
    void Scan() { logic.Scan(); Update(); }
    void Found(const std::vector<WifiFound>& found) { logic.Scanned(&found, now); Update(); }
    void Scan_Fails() { logic.Scanned(nullptr, now); Update(); }
    void Unlinked(uint8_t reason) { logic.Unlinked(reason, now); Update(); }
    void Linked() { logic.Linked(now); Update(); }
    void Addressed() { logic.Addressed(now); Update(); }
    void Checked(bool online) { logic.Checked(s_radio.check, online, now); Update(); }
    void Joined() { Linked(); Addressed(); Checked(true); }
    void Forget(const std::string& name) { SavedNetworks_Remove(name); logic.SavedChanged(now); Update(); }

    bool Is(WifiState state, const std::string& name, bool asked) const {
        const WifiStatus& status = logic.Status();
        return status.state == state && name == status.name && status.asked == asked;
    }
    bool Failed(WifiFailure failure) const { return logic.Status().state == WIFI_FAILED && logic.Status().failure == failure; }
};

static std::string Saved() {
    std::string names;
    for (const WifiNetwork& network : SavedNetworks_Get()) {
        names += (names.empty() ? "" : " ") + network.name;
    }
    return names;
}

static const WifiFound HOME_FOUND = {"Home", -70, WIFI_PASSWORD};
static const WifiFound WORK_FOUND = {"Work", -50, WIFI_PASSWORD};
static const WifiFound CAFE_FOUND = {"Cafe", -60, WIFI_OPEN};

static void Duplicates_are_merged() {
    const std::vector<WifiFound> found = Wifi_MergeFound({{"Home", -80, WIFI_PASSWORD}, {"Cafe", -60, WIFI_OPEN},
        {"", -20, WIFI_PASSWORD}, {"Home", -40, WIFI_PASSWORD}, {"Home", -70, WIFI_PASSWORD}, {"Cafe", -65, WIFI_OPEN}});
    CHECK(found.size() == 2);
    CHECK(found[0].name == "Home" && found[0].signal == -40 && found[0].security == WIFI_PASSWORD);
    CHECK(found[1].name == "Cafe" && found[1].signal == -60 && found[1].security == WIFI_OPEN);
    // Somebody else's open network with the same name
    const std::vector<WifiFound> fake = Wifi_MergeFound({{"Home", -20, WIFI_OPEN}, {"Home", -70, WIFI_PASSWORD}});
    CHECK(fake.size() == 1 && fake[0].security == WIFI_PASSWORD && fake[0].signal == -70);
}

static void List_has_everything_a_screen_shows() {
    const std::vector<WifiFound> found = Wifi_MergeFound({{"A", -50, WIFI_PASSWORD}, {"B", -60, WIFI_OPEN},
        {"C", -75, WIFI_PASSWORD}, {"D", -90, WIFI_UNSUPPORTED}});
    const std::vector<WifiListItem> list = Wifi_MakeList(found, {{"Far", "password"}, {"C", "password"}, {"Far open", ""}}, "C");
    const std::vector<WifiListItem> expected = {
        {"C", 1, WIFI_PASSWORD, true, true, true},
        {"A", 3, WIFI_PASSWORD, false, false, true},
        {"B", 2, WIFI_OPEN, false, false, true},
        {"D", 0, WIFI_UNSUPPORTED, false, false, true},
        {"Far", 0, WIFI_PASSWORD, true, false, false},
        {"Far open", 0, WIFI_OPEN, true, false, false},
    };
    CHECK(list == expected);
}

static void Saves_up_to_8() {
    SETTING_WIFI_NETWORKS.Set("");
    const std::string longest_name = std::string(29, '\xFF') + "\n\t\x01";
    SavedNetworks_Add({longest_name, std::string(64, 'a')});
    for (int i = 1; i < 8; i++) {
        SavedNetworks_Add({std::string(31, 'n') + std::to_string(i), std::string(64, 'b')});
    }
    CHECK(SavedNetworks_Get().size() == 8);
    CHECK(SavedNetworks_Find(longest_name)->password == std::string(64, 'a'));
    SavedNetworks_Used(longest_name);
    SavedNetworks_Add(CAFE);  // Number 1 has been unused for longest
    CHECK(SavedNetworks_Get().size() == 8);
    CHECK(SavedNetworks_Get()[0].name == "Cafe" && SavedNetworks_Get()[1].name == longest_name);
    CHECK(SavedNetworks_Find("Cafe")->password.empty());
    CHECK(!SavedNetworks_Find(std::string(31, 'n') + "1"));
    SavedNetworks_Add({"Cafe", "new password"});
    CHECK(SavedNetworks_Get().size() == 8 && SavedNetworks_Find("Cafe")->password == "new password");
    SavedNetworks_Remove("Cafe");
    SavedNetworks_Remove("Cafe");
    SavedNetworks_Used("Cafe");
    CHECK(SavedNetworks_Get().size() == 7 && !SavedNetworks_Find("Cafe"));
    for (const char* damaged : {"\x05Ho", "\x05Home", "\x05Home\x20short", "\xFF"}) {
        SETTING_WIFI_NETWORKS.Set(damaged);
        CHECK(SavedNetworks_Get().empty());
    }
}

static void Joins_and_saves() {
    Device device;
    CHECK(Done().empty());  // Nothing to look for
    device.Join(HOME);
    CHECK(device.Is(WIFI_CONNECTING, "Home", true));
    CHECK(Done() == "join Home");
    device.Linked();
    device.Addressed();
    CHECK(device.Is(WIFI_CONNECTING, "Home", true));
    CHECK(Done() == "check");
    device.Checked(true);
    CHECK(device.Is(WIFI_CONNECTED, "Home", true));
    CHECK(Done() == "scan");  // It was not in the list yet
    CHECK(Saved() == "Home" && SavedNetworks_Find("Home")->password == HOME.password);
    CHECK(device.logic.Connected() == "Home");
}

static void Wrong_password() {
    Device device;
    device.Join(HOME);
    device.Unlinked(WRONG);
    CHECK(device.Is(WIFI_CONNECTING, "Home", true));  // Once can be bad reception
    device.Unlinked(WRONG);
    CHECK(device.Failed(WIFI_WRONG_PASSWORD) && device.Is(WIFI_FAILED, "Home", true));
    CHECK(Done() == "join Home; join Home");
    CHECK(Saved().empty());
    device.Wait(1h);
    CHECK(device.Failed(WIFI_WRONG_PASSWORD) && Done().empty());

    for (const char* impossible : {"1234567", "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"}) {
        device.Join({"Home", impossible});
        CHECK(device.Failed(WIFI_WRONG_PASSWORD) && Done().empty());
    }
    device.Join({"Home", std::string(64, 'f')});
    CHECK(Done() == "join Home");
}

static void Not_found() {
    Device device;
    device.Join(HOME);
    device.Unlinked(GONE);
    device.Unlinked(GONE);
    CHECK(device.Is(WIFI_CONNECTING, "Home", true));
    device.Unlinked(GONE);
    CHECK(device.Failed(WIFI_NOT_FOUND));
    CHECK(Done() == "join Home; join Home; join Home" && Saved().empty());

    device.Join(HOME);  // A radio that never answers
    device.Wait(2min);
    CHECK(device.Failed(WIFI_NOT_FOUND));
    s_radio.works = false;
    device.Join(HOME);
    CHECK(device.Failed(WIFI_NOT_FOUND));
    device.Join({"", ""});
    CHECK(device.Failed(WIFI_NOT_FOUND));
    device.Join({std::string(33, 'n'), ""});
    CHECK(device.Failed(WIFI_NOT_FOUND));
}

static void No_internet() {
    Device device;
    device.Join(HOME);
    device.Linked();
    device.Addressed();
    device.Checked(false);
    CHECK(device.Failed(WIFI_NO_INTERNET) && device.Is(WIFI_FAILED, "Home", true));
    CHECK(Saved() == "Home" && device.logic.Connected() == "Home");  // Stays on it
    Done();
    device.Found({HOME_FOUND});
    device.Wait(6s);
    CHECK(Done() == "check");
    CHECK(device.Failed(WIFI_NO_INTERNET));
    device.Checked(false);
    device.Wait(6s);
    CHECK(Done().empty());  // Waits longer each time
    device.Wait(5s);
    CHECK(Done() == "check");
    device.Checked(true);
    CHECK(device.Is(WIFI_CONNECTED, "Home", true));

    Device other;  // The router gives no address
    other.Join(HOME);
    other.Linked();
    for (int i = 0; i < 3; i++) {
        other.Wait(16s);
        other.Unlinked(LEFT);
        other.Linked();
    }
    CHECK(other.Failed(WIFI_NO_INTERNET) && Saved() == "Home");

    Device slow;  // The check never answers
    slow.Join(HOME);
    slow.Linked();
    slow.Addressed();
    slow.Wait(61s);
    CHECK(slow.Failed(WIFI_NO_INTERNET));
}

static void Retry_checks_the_internet_again() {
    Device device;
    device.Join(HOME);
    device.Linked();
    device.Addressed();
    device.Checked(false);
    device.Found({HOME_FOUND});
    Done();
    const uint32_t old_check = s_radio.check;
    device.Join(HOME);
    CHECK(device.Is(WIFI_CONNECTING, "Home", true) && Done() == "check");
    device.logic.Checked(old_check, true, device.now);  // Too late
    CHECK(device.Is(WIFI_CONNECTING, "Home", true));
    device.Cancel();  // It was joined already, so it stays
    CHECK(device.Is(WIFI_CONNECTING, "Home", false) && Done().empty());
    device.Checked(true);
    CHECK(device.Is(WIFI_CONNECTED, "Home", false));
}

static void Joins_the_strongest_known_network() {
    Device device({HOME, CAFE, WORK});
    CHECK(Done() == "scan" && device.Is(WIFI_DISCONNECTED, "", false));
    device.Found({HOME_FOUND, {"Stranger", -20, WIFI_OPEN}, WORK_FOUND, CAFE_FOUND});
    CHECK(Done() == "join Work" && device.Is(WIFI_CONNECTING, "Work", false));
    device.Unlinked(WRONG);  // Its password was changed
    CHECK(Done() == "join Cafe" && device.Is(WIFI_CONNECTING, "Cafe", false));
    device.Joined();
    CHECK(device.Is(WIFI_CONNECTED, "Cafe", false));
    CHECK(Saved() == "Cafe Home Work");
    device.Wait(24h);
    CHECK(Done() == "check");  // Nothing else while it is connected
}

static void Does_not_join_a_fake() {
    Device device({HOME});
    device.Found({{"Home", -20, WIFI_OPEN}});
    CHECK(Done() == "scan" && device.Is(WIFI_DISCONNECTED, "", false));
}

static void Searches_less_and_less_often() {
    Device device({HOME});
    const auto start = device.now;
    std::vector<int64_t> pauses;
    auto found_at = start;
    for (int i = 0; i < 12; i++) {
        CHECK(Done() == "scan");
        device.Found({});
        pauses.push_back(duration_cast<seconds>(device.logic.NextUpdate() - found_at).count());
        device.Wait(device.logic.NextUpdate() - device.now);
        found_at = device.now;
    }
    CHECK(pauses == std::vector<int64_t>({1, 5, 10, 20, 40, 80, 160, 300, 300, 300, 300, 300}));
}

static void Recovers_after_the_router_restarts() {
    Device device({HOME});
    device.Found({HOME_FOUND});
    device.Joined();
    device.Wait(1h);
    Done();
    device.Unlinked(BEACON_TIMEOUT);
    CHECK(device.Is(WIFI_DISCONNECTED, "", false) && device.logic.Connected().empty());
    device.Wait(1s);
    CHECK(Done() == "scan");
    device.Found({});
    device.Wait(5s);
    CHECK(Done() == "scan");
    device.Found({HOME_FOUND});
    CHECK(Done() == "join Home");
    device.Linked();
    device.Addressed();
    device.Checked(false);  // The router is on before its internet
    CHECK(device.Failed(WIFI_NO_INTERNET) && !device.logic.Status().asked);
    device.Wait(5s);
    device.Checked(true);
    CHECK(device.Is(WIFI_CONNECTED, "Home", false));
}

static void Router_that_keeps_throwing_the_device_out() {
    Device device({HOME});
    int joins = 0;
    const auto end = device.now + 10min;
    while (device.now < end) {
        const std::string done = Done();
        if (done == "scan") {
            device.Found({HOME_FOUND});
        } else if (done == "join Home") {
            joins++;
            device.Joined();
            device.Wait(2s);
            device.Unlinked(BEACON_TIMEOUT);
            Done();
        }
        device.Wait(100ms);
    }
    CHECK(joins > 20 && joins < 80);
}

static void Failing_goes_back_to_the_old_network() {
    Device device({HOME});
    device.Found({HOME_FOUND});
    device.Joined();
    Done();
    device.Join(WORK);
    CHECK(Done() == "leave" && device.Is(WIFI_CONNECTING, "Work", true));
    device.Unlinked(LEFT);  // Of the old network, so not a failure
    CHECK(Done() == "join Work");
    device.Unlinked(WRONG);
    device.Unlinked(WRONG);
    CHECK(Done() == "join Work" && device.Failed(WIFI_WRONG_PASSWORD));
    device.Wait(9s);
    CHECK(Done().empty() && device.Failed(WIFI_WRONG_PASSWORD));  // The user reads it
    device.Wait(1s);
    CHECK(Done() == "scan" && device.Failed(WIFI_WRONG_PASSWORD));
    device.Found({HOME_FOUND, WORK_FOUND});
    CHECK(Done() == "join Home" && device.Is(WIFI_CONNECTING, "Home", false));
}

static void Cancel_goes_back_at_once() {
    Device device({HOME});
    device.Found({HOME_FOUND});
    device.Joined();
    Done();
    device.Cancel();
    CHECK(device.Is(WIFI_CONNECTED, "Home", false) && Done().empty());  // Nothing to cancel
    device.Join(WORK);
    device.Unlinked(LEFT);
    device.Linked();
    device.Addressed();
    Done();
    device.Cancel();  // At the last moment
    CHECK(device.Is(WIFI_DISCONNECTED, "", false) && Done() == "leave");
    device.Checked(true);
    device.Unlinked(LEFT);
    CHECK(Done() == "scan" && Saved() == "Home");
    device.Cancel();
    CHECK(Done().empty());
}

static void Leaving_that_is_not_reported() {
    Device device({HOME});
    device.Found({HOME_FOUND});
    device.Joined();
    Done();
    device.Join(WORK);
    device.Wait(3s);
    CHECK(Done() == "leave; join Work");
}

static void Joining_stops_a_scan() {
    Device device;
    device.Scan();
    CHECK(device.logic.Scanning() && Done() == "scan");
    device.Join(HOME);
    CHECK(!device.logic.Scanning() && Done() == "stop scan; join Home");
    device.Found({WORK_FOUND});  // The part of the scan that was done
    CHECK(device.logic.Found().empty());
    device.Scan();
    CHECK(device.logic.Scanning() && Done().empty());  // Waits
    device.Joined();
    CHECK(Done() == "check; scan");
    device.Found({HOME_FOUND, WORK_FOUND});
    CHECK(!device.logic.Scanning() && device.logic.Found().size() == 2);
}

static void Failed_scan_keeps_the_list() {
    Device device({HOME});
    device.Found({WORK_FOUND});
    device.Scan();
    device.Scan_Fails();
    CHECK(!device.logic.Scanning() && device.logic.Found().size() == 1);
    Done();
    device.Wait(1s);
    CHECK(Done() == "scan");
    device.Wait(15s);  // Never answers
    CHECK(Done() == "stop scan" && !device.logic.Scanning());
    s_radio.works = false;
    device.Wait(1h);
    CHECK(!device.logic.Scanning());
    s_radio.works = true;
    Done();
    device.Wait(5min);
    CHECK(Done().substr(0, 4) == "scan");
}

static void Forgetting_leaves_the_network() {
    Device device({HOME, CAFE});
    device.Found({HOME_FOUND});
    device.Joined();
    Done();
    device.Forget("Cafe");
    CHECK(Done().empty() && device.Is(WIFI_CONNECTED, "Home", false));
    device.Forget("Home");
    CHECK(Done() == "leave" && device.Is(WIFI_DISCONNECTED, "", false));
    device.Unlinked(LEFT);
    device.Wait(1h);
    CHECK(Done().empty() && Saved().empty());

    Device joining({HOME});
    joining.Found({HOME_FOUND});
    joining.Forget("Home");
    joining.Unlinked(LEFT);
    joining.Wait(1h);
    CHECK(Done() == "scan; join Home; leave" && joining.Is(WIFI_DISCONNECTED, "", false));
}

// ---- The whole service ----

static EventInbox s_events("test", {EVENT_WIFI});

// Every status until this one, such as "joining Home; connected Home"
static std::string Statuses_Until(WifiState state, const std::string& name) {
    static const char* const STATES[] = {"disconnected", "joining", "connected", "failed"};
    std::string all;
    Event event;
    while (s_events.Receive(&event, 5000)) {
        all += (all.empty() ? "" : "; ") + std::string(STATES[event.wifi.state]) + " " + event.wifi.name;
        if (event.wifi.state == state && name == event.wifi.name) {
            return all;
        }
    }
    return all + "; TIMEOUT";
}

template <typename Condition>
static bool Becomes(Condition condition) {
    for (int i = 0; i < 500; i++) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

static void Service_that_cannot_start_fails_at_once() {
    s_radio.works = false;
    CHECK(!Wifi_Start());
    Statuses_Until(WIFI_DISCONNECTED, "");
    Wifi_Join("Home", "home-password");
    CHECK(Statuses_Until(WIFI_FAILED, "Home") == "failed Home");
    Wifi_Scan();
    Event event;
    CHECK(Events_Latest(EVENT_WIFI_LIST, &event) && !event.wifi_list.scanning);
    s_radio.works = true;
}

static void Service_does_it_all() {
    SETTING_WIFI_NETWORKS.Set("");
    s_radio.automatic = true;
    s_radio.routers = {HOME, WORK};
    s_radio.found = {HOME_FOUND, WORK_FOUND, WORK_FOUND};
    CHECK(Wifi_Start());
    CHECK(Statuses_Until(WIFI_DISCONNECTED, "") == "disconnected ");

    Wifi_Scan();
    CHECK(Becomes([] { return Wifi_Networks().size() == 2; }));
    CHECK(!Wifi_JoinSaved("Home"));
    Wifi_Join("Home", "home-password");
    CHECK(Statuses_Until(WIFI_CONNECTED, "Home") == "joining Home; connected Home");
    CHECK(Becomes([] { return Wifi_Networks()[0] == WifiListItem{"Home", 1, WIFI_PASSWORD, true, true, true}; }));

    Wifi_Join("Work", "wrong-password");
    CHECK(Statuses_Until(WIFI_FAILED, "Work") == "joining Work; failed Work");
    Wifi_Retry();
    CHECK(Statuses_Until(WIFI_FAILED, "Work") == "joining Work; failed Work");
    CHECK(Wifi_JoinSaved("Home"));
    CHECK(Statuses_Until(WIFI_CONNECTED, "Home") == "joining Home; connected Home");

    // Never shows the old network's status after the new one was asked for, however fast somebody is
    for (int i = 0; i < 200; i++) {
        const bool home = i % 2 == 0;
        Wifi_Join(home ? "Home" : "Work", home ? "home-password" : "work-password");
        Event event;
        CHECK(Events_Latest(EVENT_WIFI, &event) && std::string(event.wifi.name) == (home ? "Home" : "Work"));
    }
    CHECK(Becomes([] { return Wifi_Networks()[0].connected && Wifi_Networks()[0].name == "Work"; }));

    Wifi_Join("Nowhere", "");
    Wifi_Cancel();
    CHECK(Becomes([] {
        Event event;
        return Events_Latest(EVENT_WIFI, &event) && event.wifi.state == WIFI_CONNECTED && event.wifi.name != std::string("Nowhere");
    }));

    Wifi_Forget("Home");
    Wifi_Forget("Work");
    CHECK(Becomes([] { return !Wifi_Networks()[0].connected && !Wifi_Networks()[0].saved; }));
    CHECK(!s_radio.linked && Saved().empty());

    // A factory reset forgets everything too
    Wifi_Join("Work", "work-password");
    CHECK(Becomes([] { return Wifi_Networks()[0].connected; }));
    Settings_Reset();
    CHECK(Becomes([] { return !Wifi_Networks()[0].connected; }));
    CHECK(!s_radio.linked);
}

int main() {
    g_started = true;  // See refusing_mutex.h
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Duplicates_are_merged);
    RUN(List_has_everything_a_screen_shows);
    RUN(Saves_up_to_8);
    RUN(Joins_and_saves);
    RUN(Wrong_password);
    RUN(Not_found);
    RUN(No_internet);
    RUN(Retry_checks_the_internet_again);
    RUN(Joins_the_strongest_known_network);
    RUN(Does_not_join_a_fake);
    RUN(Searches_less_and_less_often);
    RUN(Recovers_after_the_router_restarts);
    RUN(Router_that_keeps_throwing_the_device_out);
    RUN(Failing_goes_back_to_the_old_network);
    RUN(Cancel_goes_back_at_once);
    RUN(Leaving_that_is_not_reported);
    RUN(Joining_stops_a_scan);
    RUN(Failed_scan_keeps_the_list);
    RUN(Forgetting_leaves_the_network);
    RUN(Service_that_cannot_start_fails_at_once);
    RUN(Service_does_it_all);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The service's task is still running
}
