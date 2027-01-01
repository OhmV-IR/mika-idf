#include "SetupService.h"

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string_view>
#include <thread>

#include "DisplayService.h"
#include "Services.h"
#include "SetupApi.h"
#include "SetupServer.h"
#include "WifiService.h"

// Uses only standard C++, so tests/ can run it on a PC.

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;

static constexpr milliseconds LOOK_EVERY(200);
static constexpr seconds START_LIMIT(15);   // Until the device's own network is there. Leaving another takes up to 3
static constexpr seconds SHOW_FAILURE(5);   // At least, also if the phone is gone. Then the code shows again

// Without those that look alike
static constexpr std::string_view LETTERS = "abcdefghjkmnpqrstuvwxyz23456789";
static constexpr size_t PASSWORD_LENGTH = 12;  // Too many to try, also for somebody who recorded a phone joining
static constexpr size_t NAME_ENDING = 4;       // Another name each time, because phones keep the password of a known name
static constexpr char NAME_START[] = CONFIG_MIKA_SETUP_NETWORK;
static_assert(sizeof(NAME_START) <= 1 + 32 - NAME_ENDING, "MIKA_SETUP_NETWORK can have 28 letters");

// Held while using anything below. Never held while using the network, so that no other task waits for that
static std::mutex s_mutex;
static bool s_task = false;      // It runs, and will look at s_wanted again before it ends
static uint32_t s_wanted = 0;    // The number of the session that should run, 0 for off
static uint32_t s_sessions = 0;  // Numbers given out
static SetupStatus s_status = {};
static std::string s_network;
static std::string s_password;
static std::string s_address;
static std::string s_chosen;
static steady_clock::time_point s_used_at;

// Call with s_mutex held, so that the events are in the right order. Publishing never waits for a receiver
static void Publish(SetupStatus status) {
    s_status = status;
    Event event = {EVENT_SETUP, {}};
    event.setup = status;
    Events_Publish(event);
}

// Call with s_mutex held
static void Set_Used() {
    s_used_at = steady_clock::now();
    Display_KeepAwake(AWAKE_SETTING_UP, SETUP_IDLE_LIMIT);
}

// Call with s_mutex held
static void End(SetupState state) {
    s_wanted = 0;
    s_network.clear();
    s_password.clear();
    s_address.clear();
    Display_KeepAwake(AWAKE_SETTING_UP, seconds(0));
    Publish({state, {}});
}

// ---- The setup task, which only runs while it is needed ----

static std::string Random_Text(size_t length) {
    std::string text;
    while (text.size() < length) {
        text += LETTERS[SetupServer_Random() % LETTERS.size()];
    }
    return text;
}

static bool Wanted(uint32_t session) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_wanted == session;
}

static void On_Used() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_wanted != 0) {
        Set_Used();
    }
}

static WifiStatus Wifi_Now() {
    Event event;
    return Events_Latest(EVENT_WIFI, &event) ? event.wifi : WifiStatus();
}

// What to show, while the device's own network is on
static SetupStatus Look(const WifiStatus& wifi, bool phone, bool failed_just_now) {
    if (wifi.asked && wifi.state == WIFI_CONNECTING) {
        return {SETUP_JOINING, {}};
    }
    if (wifi.asked && wifi.state == WIFI_FAILED && (phone || failed_just_now)) {
        return {SETUP_FAILED, wifi.failure};
    }
    return {phone ? SETUP_PHONE : SETUP_WAITING, {}};
}

// Until the network is joined, or somebody or something ends it
static void Watch(uint32_t session) {
    bool made = false;    // The device's own network was there
    bool joined = false;
    const steady_clock::time_point started = steady_clock::now();
    bool failed = false;
    steady_clock::time_point failed_at = {};
    while (true) {
        const WifiStatus wifi = Wifi_Now();
        const bool phone = SetupServer_Phones() > 0;
        const std::string address = SetupServer_Address();
        const steady_clock::time_point now = steady_clock::now();
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            if (s_wanted != session) {
                return;
            }
            made = made || wifi.hotspot;
            joined = joined || (wifi.hotspot && wifi.joined);
            if (made && !wifi.hotspot) {
                printf(joined ? "Setup: done\n" : "Setup: the device's own network is gone\n");
                End(joined ? SETUP_JOINED : SETUP_BROKEN);
                return;
            }
            if (!made && now - started >= START_LIMIT) {
                printf("Setup: could not make a network\n");
                End(SETUP_BROKEN);
                return;
            }
            if (made) {
                s_address = address;
                s_chosen = wifi.name;
                if (wifi.state == WIFI_CONNECTING) {
                    Set_Used();
                }
                if (!failed && wifi.state == WIFI_FAILED) {
                    failed_at = now;
                }
                failed = wifi.state == WIFI_FAILED;
                const SetupStatus status = Look(wifi, phone, now - failed_at < SHOW_FAILURE);
                if (now - s_used_at >= SETUP_IDLE_LIMIT) {
                    printf("Setup: not used for a while\n");
                    End(SETUP_OFF);
                    return;
                }
                if (status != s_status) {
                    Publish(status);
                }
            }
        }
        std::this_thread::sleep_for(LOOK_EVERY);
    }
}

static void Run_Session(uint32_t session) {
    const std::string network = NAME_START + Random_Text(NAME_ENDING);
    const std::string password = Random_Text(PASSWORD_LENGTH);
    SetupApi_Start(On_Used);
    if (!SetupServer_Start()) {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_wanted == session) {
            printf("Setup: the web server could not start\n");
            End(SETUP_BROKEN);
        }
        return;
    }
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_wanted == session) {
            s_network = network;
            s_password = password;
        }
    }
    if (Wanted(session)) {
        printf("Setup: on\n");
        Wifi_OpenSetup(network, password);
        Wifi_Scan();  // While the phone scans the code, so that the page has a list at once
        Watch(session);
    }
    Wifi_CloseHotspot(network);  // Also stops joining. If it worked, there is nothing left to close
    SetupServer_Stop();
    printf("Setup: off\n");
}

static void Setup_Run() {
    while (true) {
        uint32_t session;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            session = s_wanted;
            s_task = session != 0;
        }
        if (session == 0) {
            Service_LogMemory("after the Wi-Fi setup");
            return;
        }
        Run_Session(session);
    }
}

// ---- For other tasks ----

void Setup_TurnOn() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_wanted != 0) {
        return;
    }
    s_chosen.clear();
    s_wanted = ++s_sessions;
    if (!s_task && !Service_StartTaskInPsram("Setup", Setup_Run)) {
        printf("Setup: too little memory\n");
        End(SETUP_BROKEN);
        return;
    }
    s_task = true;
    Set_Used();
    Publish({SETUP_STARTING, {}});
}

void Setup_TurnOff() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_wanted != 0) {
        End(SETUP_OFF);
    }
}

SetupInfo Setup_Info() {
    std::lock_guard<std::mutex> lock(s_mutex);
    const bool on = s_status.state >= SETUP_WAITING && s_status.state <= SETUP_FAILED;
    const bool chosen = s_status.state >= SETUP_JOINING && s_status.state <= SETUP_JOINED;
    return {s_status, on ? s_network : "", on ? s_password : "", on ? s_address : "", chosen ? s_chosen : ""};
}
