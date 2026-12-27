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
bool SettingsStore_EraseFlash() { return true; }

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
    std::string hotspot;  // Name and password
    int hotspot_devices = 0;  // How many it lets in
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
bool WifiDriver_StartHotspot(const WifiNetwork& network, uint8_t most_devices) {
    s_radio.hotspot = network.name + " " + network.password;
    s_radio.hotspot_devices = most_devices;
    return Do("hotspot " + network.password);
}
bool WifiDriver_StopHotspot() {
    s_radio.hotspot = s_radio.works ? "" : s_radio.hotspot;
    return Do("no hotspot");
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
    void Hotspot(const WifiNetwork& network) { logic.Hotspot(network, false, now); Update(); }
    void Setup(const WifiNetwork& network) { logic.Hotspot(network, true, now); Update(); }
    bool Is_Hotspot() const { return logic.Status().hotspot && Is(WIFI_DISCONNECTED, "", false); }
    void Hear_Forgotten() {
        for (const std::string& name : SavedNetworks_TakeForgotten()) {
            logic.Forget(name, now);
        }
        Update();
    }
    void Forget(const std::string& name) { SavedNetworks_Forget(name); Hear_Forgotten(); }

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
    SavedNetworks_Forget("Cafe");
    SavedNetworks_Forget("Cafe");
    SavedNetworks_Used("Cafe");
    CHECK(SavedNetworks_Get().size() == 7 && !SavedNetworks_Find("Cafe"));
    SavedNetworks_Add(CAFE);  // By a task that does not know yet
    CHECK(!SavedNetworks_Find("Cafe"));
    CHECK(SavedNetworks_TakeForgotten() == std::vector<std::string>({"Cafe"}) && SavedNetworks_TakeForgotten().empty());
    SavedNetworks_Add(CAFE);
    CHECK(SavedNetworks_Find("Cafe").has_value());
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

// Brings a device to each moment of joining HOME, forgets it there, and lets everything that can still happen happen
static void Forgetting_at_any_moment_is_final() {
    enum Moment { LEAVING, LINKING, SECOND_TRY, ADDRESSING, LAST_ADDRESSING, CHECKING, ONLINE, OFFLINE, CHECKING_AGAIN,
                  CANCELLED, FAILED, OTHER_JOIN, MOMENTS };
    for (int moment = 0; moment < MOMENTS; moment++) {
        for (const bool saved : {true, false}) {
            for (const bool late : {true, false}) {  // The radio reports first, and only then the task hears of it
                Device device(saved ? std::vector<WifiNetwork>{HOME, WORK} : std::vector<WifiNetwork>{WORK});
                device.Found({WORK_FOUND});
                device.Joined();
                device.Join(HOME);
                if (moment != LEAVING) {
                    device.Unlinked(LEFT);
                }
                if (moment == SECOND_TRY) {
                    device.Unlinked(WRONG);
                } else if (moment == FAILED) {
                    device.Unlinked(WRONG);
                    device.Unlinked(WRONG);
                } else if (moment == LAST_ADDRESSING) {  // Failing here saves the network
                    device.Linked();
                    device.Unlinked(GONE);
                    device.Linked();
                    device.Unlinked(GONE);
                }
                if (moment >= ADDRESSING && moment != FAILED) {
                    device.Linked();
                }
                if (moment >= CHECKING && moment != FAILED) {
                    device.Addressed();
                }
                if (moment == ONLINE || moment == CHECKING_AGAIN) {
                    device.Checked(true);
                } else if (moment == OFFLINE) {
                    device.Checked(false);
                }
                if (moment == CHECKING_AGAIN) {
                    device.Join(HOME);
                } else if (moment == CANCELLED) {
                    device.Cancel();
                } else if (moment == OTHER_JOIN) {
                    device.Join(CAFE);
                }

                SavedNetworks_Forget("Home");
                if (!late) {
                    device.Hear_Forgotten();
                }
                Done();
                if (moment == LAST_ADDRESSING) {
                    device.Wait(15s);
                }
                device.Linked();
                device.Addressed();
                device.Checked(moment != OFFLINE);
                device.Hear_Forgotten();
                CHECK(!SavedNetworks_Find("Home"));
                Done();
                for (int i = 0; i < 20; i++) {  // Other networks may be joined, but never this one
                    device.Unlinked(LEFT);
                    device.Found({HOME_FOUND});
                    device.Wait(1min);
                }
                const bool joined_again = Done().find("join Home") != std::string::npos;
                const bool saved_again = SavedNetworks_Find("Home").has_value();
                CHECK(!joined_again && !saved_again);
                if (joined_again || saved_again) {
                    printf("  moment %d, saved %d, late %d\n", moment, saved, late);
                }
            }
        }
    }

    Device device({HOME});  // While waiting to reconnect
    device.Found({HOME_FOUND});
    device.Joined();
    device.Unlinked(BEACON_TIMEOUT);
    device.Forget("Home");
    Done();
    device.Wait(1h);
    CHECK(Done().empty());

    device.Join(HOME);  // Only the user brings it back
    device.Joined();
    CHECK(device.Is(WIFI_CONNECTED, "Home", true) && Saved() == "Home");
}

static const WifiNetwork OWN = {"Mika", "own-password"};
static const WifiNetwork OWN_AGAIN = {"Mika", "new-password"};
static const WifiNetwork NONE = {};

static void Makes_a_hotspot_when_there_is_nothing_to_join() {
    Device device;  // Nothing saved, so nothing to look for
    device.Hotspot(OWN);
    CHECK(Done() == "hotspot own-password" && device.Is_Hotspot());
    device.Wait(24h);
    CHECK(Done().empty() && device.Is_Hotspot());
    device.Hotspot(NONE);
    CHECK(Done() == "no hotspot" && !device.logic.Status().hotspot);
    device.Wait(1h);
    CHECK(Done().empty());

    Device away({HOME, WORK});
    away.Found({});
    away.Wait(2h);  // The searches are minutes apart by now
    while (away.logic.Scanning()) {
        away.Found({});
    }
    Done();
    away.Hotspot(OWN);
    CHECK(Done() == "scan" && !away.logic.Status().hotspot);  // Looks at once
    away.Found({HOME_FOUND});
    CHECK(Done() == "join Home");
    away.Unlinked(GONE);  // It is there, but cannot be joined
    CHECK(Done() == "hotspot own-password" && away.Is_Hotspot());
    away.Wait(1h);
    CHECK(Done().empty());
    away.Hotspot(NONE);  // Back to normal: looks at once, and joins by itself
    CHECK(Done() == "no hotspot; scan" && !away.logic.Status().hotspot);
    away.Found({HOME_FOUND});
    away.Joined();
    CHECK(away.Is(WIFI_CONNECTED, "Home", false));
}

static void Needs_no_hotspot_on_a_network() {
    Device device({HOME});
    device.Found({HOME_FOUND});
    device.Hotspot(OWN);  // While it is being joined
    device.Joined();
    device.Wait(1h);
    CHECK(Done() == "scan; join Home; check" && device.Is(WIFI_CONNECTED, "Home", false));
    device.Unlinked(BEACON_TIMEOUT);  // Until it is lost
    CHECK(Done().empty());
    device.Wait(1s);
    device.Found({});
    CHECK(Done() == "scan; hotspot own-password" && device.Is_Hotspot());
    device.Hotspot(NONE);
    Done();

    Device offline({HOME});  // Without internet it is still a network
    offline.Found({HOME_FOUND});
    offline.Hotspot(OWN);
    offline.Linked();
    offline.Addressed();
    offline.Checked(false);
    CHECK(Done() == "scan; join Home; check" && offline.Failed(WIFI_NO_INTERNET));
}

static void The_user_can_join_a_network_during_the_hotspot() {
    Device device;
    device.Hotspot(OWN);
    Done();
    device.Join(HOME);
    CHECK(Done() == "no hotspot; join Home" && device.Is(WIFI_CONNECTING, "Home", true) && !device.logic.Status().hotspot);
    device.Unlinked(WRONG);
    device.Unlinked(WRONG);
    CHECK(device.Failed(WIFI_WRONG_PASSWORD));
    Done();
    device.Wait(10s);
    CHECK(Done() == "hotspot own-password" && device.Is_Hotspot());
    device.Join({"", ""});  // Fails at once, and the hotspot must not stay on unseen
    CHECK(Done() == "no hotspot" && device.Failed(WIFI_NOT_FOUND));
    device.Join(HOME);
    device.Joined();
    Done();
    device.Hotspot(NONE);
    CHECK(device.Is(WIFI_CONNECTED, "Home", true) && Done().empty());
}

static void The_hotspot_does_not_mind_other_requests() {
    Device device({HOME});
    device.Found({});
    device.Hotspot(OWN);
    device.Found({});
    CHECK(device.Is_Hotspot());
    Done();
    device.Hotspot(OWN);
    device.Cancel();
    device.Forget("Home");
    device.logic.ForgetAll(device.now);
    device.Update();
    device.Unlinked(LEFT);
    device.Linked();
    device.Addressed();
    device.Checked(true);
    CHECK(Done().empty() && device.Is_Hotspot());
    device.Scan();  // Waits, because it would disturb whoever is on the hotspot
    CHECK(Done().empty() && device.logic.Scanning());
    device.Hotspot(OWN_AGAIN);
    CHECK(Done() == "no hotspot; hotspot new-password" && device.Is_Hotspot());
    device.Hotspot(NONE);
    CHECK(Done() == "no hotspot; scan");

    Device scanning;  // A scan is in the way, and must not leave a wait for its end
    scanning.Scan();
    scanning.Hotspot(OWN);
    CHECK(Done() == "scan; stop scan; hotspot own-password" && !scanning.logic.Scanning());
    scanning.Found({});
    CHECK(scanning.Is_Hotspot() && Done().empty());
}

static void A_hotspot_that_fails_is_tried_again_and_never_stays() {
    Device device({HOME});
    device.Found({});
    device.Hotspot(OWN);
    s_radio.works = false;
    device.Found({});
    CHECK(!device.logic.Status().hotspot);
    device.Wait(10min);
    s_radio.works = true;
    Done();
    for (int i = 0; i < 10 && !device.Is_Hotspot(); i++) {
        device.Wait(5min);
        if (device.logic.Scanning()) {
            device.Found({});
        }
    }
    CHECK(device.Is_Hotspot());
    Done();

    s_radio.works = false;  // It cannot be turned off
    device.logic.Hotspot(NONE, false, device.now);
    CHECK(Done() == "no hotspot" && !device.logic.Status().hotspot);
    s_radio.works = true;
    device.Update();
    CHECK(Done() == "scan");  // Networks do not wait for it
    device.Found({HOME_FOUND});
    device.Joined();
    Done();
    device.Wait(5s);
    CHECK(Done() == "no hotspot" && device.Is(WIFI_CONNECTED, "Home", false));
    device.Wait(1h);
    CHECK(Done().empty() && s_radio.hotspot.empty());
}

// Turns it off at each moment of making it
static void The_hotspot_can_be_turned_off_at_any_moment() {
    for (int moment = 0; moment < 6; moment++) {
        Device device({HOME});
        device.Found({});
        device.Hotspot(OWN);
        if (moment >= 1) device.Found({HOME_FOUND});
        if (moment >= 2) device.Linked();
        if (moment == 3) device.Wait(15s);  // No address, so it is being left
        if (moment >= 4) device.Unlinked(GONE);
        if (moment == 5) device.Join(WORK);
        CHECK(device.logic.Status().hotspot == (moment == 4));
        device.Hotspot(NONE);
        Done();
        for (int i = 0; i < 100 && !device.Is(WIFI_CONNECTED, "Home", false); i++) {
            const std::string done = Done();
            CHECK(done.find("hotspot ") == std::string::npos);
            if (device.logic.Scanning()) {
                device.Found({HOME_FOUND});
            } else if (device.Is(WIFI_CONNECTING, "Home", false)) {
                device.Joined();
                if (!device.Is(WIFI_CONNECTED, "Home", false)) {
                    device.Unlinked(LEFT);
                }
            } else if (device.logic.Status().state == WIFI_CONNECTING) {
                device.Unlinked(GONE);
            } else {
                device.Wait(5s);
            }
        }
        CHECK(device.Is(WIFI_CONNECTED, "Home", false) && s_radio.hotspot.empty());
    }
}

// ---- Setting up from a phone ----

static void Setup_makes_the_hotspot_at_once() {
    Device device({HOME});  // It would find that one
    device.Setup(OWN);
    CHECK(Done() == "scan; stop scan; hotspot own-password" && device.Is_Hotspot() && s_radio.hotspot_devices == 1);
    device.Wait(1h);  // And does not go looking for it
    CHECK(Done().empty() && device.Is_Hotspot());
    device.Hotspot(NONE);  // Cancelled, so back to the saved network
    CHECK(Done() == "no hotspot; scan");
    device.Found({HOME_FOUND});
    device.Joined();
    CHECK(device.Is(WIFI_CONNECTED, "Home", false));
    Done();

    device.Setup(OWN);  // Leaves the network it is on
    CHECK(Done() == "leave" && device.Is(WIFI_DISCONNECTED, "", false));
    device.Unlinked(LEFT);
    CHECK(Done() == "hotspot own-password" && device.Is_Hotspot());
    device.Hotspot(OWN);  // Uploads want one instead, but only without a saved network
    CHECK(Done() == "no hotspot; hotspot own-password" && s_radio.hotspot_devices == 2);
    device.Setup(OWN_AGAIN);
    CHECK(Done() == "no hotspot; hotspot new-password" && s_radio.hotspot_devices == 1);

    Device joining;  // The user gave up on the keyboard
    joining.Join(WORK);
    joining.Setup(OWN);
    joining.Unlinked(LEFT);
    CHECK(Done() == "join Work; leave; hotspot own-password" && joining.Is_Hotspot());
}

// The driver reports a scan that was stopped too, and that must not be taken for the one after it
static void A_stopped_scan_does_not_end_the_next_one() {
    Device device({HOME});
    device.Scan();
    device.Setup(OWN);
    device.Scan();
    CHECK(Done() == "scan; stop scan; hotspot own-password" && device.logic.Scanning());
    device.Scan_Fails();  // The stopped one
    CHECK(Done() == "scan" && device.logic.Scanning());
    device.Found({HOME_FOUND, WORK_FOUND});
    CHECK(!device.logic.Scanning() && device.logic.Found().size() == 2);

    device.Scan();
    device.Join(WORK);
    device.Scan();
    device.Found({HOME_FOUND});  // It was just done when it was stopped
    device.Unlinked(WRONG);
    device.Unlinked(WRONG);
    CHECK(Done() == "scan; stop scan; join Work; join Work; scan" && device.logic.Scanning());
    CHECK(device.logic.Found().size() == 2);
    device.Join(WORK);
    device.Unlinked(WRONG);
    Done();
    device.Scan();
    device.Unlinked(WRONG);
    CHECK(Done().empty() && device.logic.Scanning());
    device.Wait(1s);  // Should the report never come
    CHECK(Done() == "scan" && device.logic.Scanning());
}

static void Setup_joins_with_the_hotspot_on() {
    Device device;
    device.Setup(OWN);
    Done();
    device.Scan();  // The page has a list to choose from, and can look again
    CHECK(Done() == "scan" && device.Is_Hotspot());
    device.Found({HOME_FOUND, WORK_FOUND});
    CHECK(device.logic.Found().size() == 2 && device.Is_Hotspot());

    device.Scan();
    Done();
    device.Join({"Home", "wrong-password"});  // And joining does not wait for the scan
    CHECK(Done() == "stop scan; join Home");
    CHECK(device.Is(WIFI_CONNECTING, "Home", true) && device.logic.Status().hotspot && !device.logic.Status().joined);
    device.Unlinked(WRONG);
    device.Unlinked(WRONG);
    CHECK(Done() == "join Home" && device.Failed(WIFI_WRONG_PASSWORD) && device.logic.Status().hotspot);
    device.Wait(1h);  // The phone can still ask what went wrong, and nothing else happens
    CHECK(Done().empty() && device.Failed(WIFI_WRONG_PASSWORD) && device.logic.Status().hotspot);
    CHECK(Saved().empty());

    device.Join({"Home", "short"});  // Cannot be right
    CHECK(Done().empty() && device.Failed(WIFI_WRONG_PASSWORD) && device.logic.Status().hotspot);
    device.Scan();
    CHECK(Done() == "scan" && device.Failed(WIFI_WRONG_PASSWORD));
    device.Found({HOME_FOUND});

    device.Join(HOME);
    device.Linked();
    CHECK(Done() == "join Home" && !device.logic.Status().joined);
    device.Addressed();  // The phone hears that it worked, before the hotspot ends and the internet is checked
    CHECK(Done().empty() && device.Is(WIFI_CONNECTING, "Home", true));
    CHECK(device.logic.Status().joined && device.logic.Status().hotspot);
    device.Wait(3s);
    CHECK(Done() == "no hotspot; check" && !device.logic.Status().joined && !device.logic.Status().hotspot);
    device.Checked(true);
    CHECK(device.Is(WIFI_CONNECTED, "Home", true) && Saved() == "Home");
    device.Hotspot(NONE);  // The setup service ends too, which changes nothing
    device.Wait(1h);
    CHECK(Done().empty() && device.Is(WIFI_CONNECTED, "Home", true));
}

static void Setup_without_an_address_or_internet() {
    Device device;
    device.Setup(OWN);
    device.Join(HOME);
    for (int i = 0; i < 3; i++) {
        device.Linked();
        device.Wait(15s);
        device.Unlinked(LEFT);
    }
    CHECK(device.Failed(WIFI_NO_INTERNET) && device.logic.Status().hotspot);  // Another one can be chosen
    device.Join(WORK);
    device.Linked();
    device.Addressed();
    device.Wait(3s);
    device.Checked(false);
    CHECK(device.Failed(WIFI_NO_INTERNET) && !device.logic.Status().hotspot && s_radio.hotspot.empty());
    CHECK(Saved() == "Work Home");  // It stays on this one
    Done();
}

// Whatever happens and whenever, the hotspot ends with the setup, and the device finds its way back
static void Setup_can_be_cancelled_at_any_moment() {
    for (int moment = 0; moment < 9; moment++) {
        Device device({HOME});
        device.Found({HOME_FOUND});
        device.Joined();
        device.Setup(OWN);
        if (moment >= 1) device.Unlinked(LEFT);
        CHECK(device.logic.Status().hotspot == (moment >= 1));
        if (moment >= 2) device.Join(WORK);
        if (moment >= 3) device.Linked();
        if (moment == 4) device.Unlinked(GONE);
        if (moment >= 5) device.Addressed();
        if (moment == 6) device.Cancel();
        if (moment == 7) device.Unlinked(GONE);
        if (moment == 8) device.Forget("Work");
        Done();
        device.Hotspot(NONE);
        const bool stays = moment == 5;  // It worked, so there was nothing left to cancel
        for (int i = 0; i < 100 && !device.Is(WIFI_CONNECTED, stays ? "Work" : "Home", stays); i++) {
            CHECK(Done().find("hotspot ") == std::string::npos);
            device.Wait(1s);
            if (device.logic.Scanning()) {
                device.Found({HOME_FOUND});
            } else if (device.Is(WIFI_CONNECTING, "Home", false)) {
                device.Joined();
            } else if (device.Is(WIFI_CONNECTING, "Work", true) && !stays) {
                device.Unlinked(GONE);
            } else {
                device.Wait(5s);
                device.Checked(true);
            }
        }
        CHECK(device.Is(WIFI_CONNECTED, stays ? "Work" : "Home", stays));
        CHECK(s_radio.hotspot.empty() && !device.logic.Status().hotspot && !device.logic.Status().joined);
        if (s_failures > 0) {
            printf("  moment %d\n", moment);
        }
    }
    Done();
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

// Waits until the task has handled everything so far. It answers a scan only when no network is being joined
static void Settle() {
    for (int i = 0; i < 2; i++) {
        Wifi_Scan();
        CHECK(Becomes([] {
            Event event;
            return Events_Latest(EVENT_WIFI_LIST, &event) && !event.wifi_list.scanning;
        }));
    }
}

static bool Is_Gone(const std::string& name) {
    Settle();
    const std::vector<WifiListItem> networks = Wifi_Networks();
    return !SavedNetworks_Find(name) && std::none_of(networks.begin(), networks.end(), [&](const WifiListItem& item) {
        return item.name == name && (item.saved || item.connected);
    });
}

static bool Joins(const std::string& name) {
    return Becomes([&] {
        const std::vector<WifiListItem> networks = Wifi_Networks();
        return !networks.empty() && networks[0].connected && networks[0].name == name && networks[0].saved;
    });
}

static void Forgetting_during_a_join_is_final() {
    int saved_again = 0;
    for (int i = 0; i < 50; i++) {
        Wifi_Join("Home", "home-password");
        CHECK(Joins("Home"));
        CHECK(Wifi_JoinSaved("Home"));
        if (i % 2 == 1) {
            std::this_thread::sleep_for(microseconds(4 * i));  // Another moment each time
        }
        Wifi_Forget("Home");
        saved_again += Is_Gone("Home") ? 0 : 1;

        Wifi_Join("Work", "work-password");  // Leaves nothing connected to Home, and has never been saved
        std::this_thread::sleep_for(microseconds(4 * i));
        Wifi_Forget("Work");
        saved_again += Is_Gone("Work") ? 0 : 1;
    }
    CHECK(saved_again == 0);
    if (saved_again > 0) {
        printf("  saved again %d times\n", saved_again);
    }
}

static void Retry_does_not_bring_back_a_forgotten_network() {
    Wifi_Join("Home", "home-password");
    CHECK(Joins("Home"));
    Wifi_Forget("Home");
    Wifi_Retry();
    CHECK(Is_Gone("Home"));

    Wifi_Join("Home", "home-password");
    Wifi_Cancel();
    Wifi_Forget("Home");
    Wifi_Retry();
    CHECK(Is_Gone("Home"));

    Wifi_Join("Home", "wrong-password");
    CHECK(Statuses_Until(WIFI_FAILED, "Home").find("TIMEOUT") == std::string::npos);
    Wifi_Forget("Home");
    CHECK(!Wifi_Retry());

    // Forgetting another network changes nothing
    Wifi_Join("Work", "work-password");
    CHECK(Joins("Work"));
    Wifi_Forget("Home");
    Settle();
    CHECK(Wifi_Retry() && Joins("Work"));

    // Joining it again right after forgetting it counts
    for (int i = 0; i < 20; i++) {
        Wifi_Forget("Work");
        Wifi_Join("Work", "work-password");
        CHECK(Wifi_Retry());
        Settle();
        CHECK(Joins("Work"));
    }

    Settings_Reset();  // A factory reset
    CHECK(Is_Gone("Work"));
    CHECK(!Wifi_Retry() && Is_Gone("Work"));

    Wifi_Join("Work", "work-password");  // Or one while it is being joined
    CHECK(Joins("Work"));
    CHECK(Wifi_JoinSaved("Work"));
    Settings_Reset();
    CHECK(Is_Gone("Work"));
}

static void The_service_makes_a_hotspot_and_joins_again_after_it() {
    Wifi_Join("Home", "home-password");
    CHECK(Joins("Home"));
    Wifi_OfferHotspot("Mika", "own-password");
    Settle();
    CHECK(s_radio.hotspot.empty() && Joins("Home"));
    const auto hotspot = [] {
        Event event;
        return Events_Latest(EVENT_WIFI, &event) && event.wifi.hotspot;
    };
    {
        std::lock_guard<std::mutex> lock(s_radio.mutex);
        s_radio.found.clear();  // The router goes off
    }
    Report(WifiWork::UNLINKED, BEACON_TIMEOUT);
    CHECK(Becomes(hotspot));
    CHECK(s_radio.hotspot == "Mika own-password");
    {
        std::lock_guard<std::mutex> lock(s_radio.mutex);
        s_radio.found = {HOME_FOUND, WORK_FOUND};
    }
    Wifi_CloseHotspot("Mika");
    CHECK(Joins("Home"));
    CHECK(s_radio.hotspot.empty() && !hotspot());

    for (int i = 0; i < 100; i++) {  // Only the last request counts
        Wifi_OfferHotspot("Mika", "password-" + std::to_string(i));
        if (i % 3 == 0) {
            std::this_thread::sleep_for(microseconds(10 * i));
        }
        Wifi_CloseHotspot("Mika");
    }
    CHECK(Joins("Home"));
    CHECK(s_radio.hotspot.empty());
}

static void The_service_sets_up_from_a_phone() {
    const auto status = [] {
        Event event;
        return Events_Latest(EVENT_WIFI, &event) ? event.wifi : WifiStatus();
    };
    CHECK(Joins("Home"));
    Wifi_OpenSetup("Mika-abcd", "own-password");
    CHECK(Becomes([&] { return status().hotspot; }));
    CHECK(s_radio.hotspot == "Mika-abcd own-password" && !s_radio.linked);
    Wifi_CloseHotspot("Mika");  // Uploads that end late do not end this one
    Settle();
    CHECK(status().hotspot);

    Wifi_Join("Work", "wrong-password");
    CHECK(status().hotspot && !status().joined);  // At once, so nobody takes the hotspot for gone
    CHECK(Becomes([&] { return status().state == WIFI_FAILED; }));
    CHECK(status().failure == WIFI_WRONG_PASSWORD && status().hotspot);
    Wifi_Join("Work", "work-password");
    CHECK(Becomes([&] { return status().joined; }));
    CHECK(status().hotspot);
    CHECK(Becomes([&] { return status().state == WIFI_CONNECTED; }));
    CHECK(!status().hotspot && s_radio.hotspot.empty() && Joins("Work"));
    Wifi_CloseHotspot("Mika-abcd");
    Settle();
    CHECK(Joins("Work"));

    Wifi_OpenSetup("Mika-efgh", "own-password");
    CHECK(Becomes([&] { return status().hotspot; }));
    Wifi_CloseHotspot("Mika-efgh");
    CHECK(Joins("Work"));
    CHECK(s_radio.hotspot.empty());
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
    RUN(Forgetting_at_any_moment_is_final);
    RUN(Makes_a_hotspot_when_there_is_nothing_to_join);
    RUN(Needs_no_hotspot_on_a_network);
    RUN(The_user_can_join_a_network_during_the_hotspot);
    RUN(The_hotspot_does_not_mind_other_requests);
    RUN(A_hotspot_that_fails_is_tried_again_and_never_stays);
    RUN(The_hotspot_can_be_turned_off_at_any_moment);
    RUN(Setup_makes_the_hotspot_at_once);
    RUN(A_stopped_scan_does_not_end_the_next_one);
    RUN(Setup_joins_with_the_hotspot_on);
    RUN(Setup_without_an_address_or_internet);
    RUN(Setup_can_be_cancelled_at_any_moment);
    RUN(Service_that_cannot_start_fails_at_once);
    RUN(Service_does_it_all);
    RUN(Forgetting_during_a_join_is_final);
    RUN(Retry_does_not_bring_back_a_forgotten_network);
    RUN(The_service_makes_a_hotspot_and_joins_again_after_it);
    RUN(The_service_sets_up_from_a_phone);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The service's task is still running
}
