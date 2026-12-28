#include "WifiService.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>

#include "Services.h"
#include "WifiDriver.h"
#include "WifiLogic.h"
#include "WifiNetworks.h"

using std::chrono::milliseconds;
using std::chrono::steady_clock;

static EventInbox s_inbox("Wi-Fi", {EVENT_SETTING, EVENT_WIFI_WORK});

// Only for the Wi-Fi task
static WifiLogic s_logic;

struct Request {
    bool cancel = false;
    WifiNetwork network;  // To join, unless it is a cancel
};

struct HotspotRequest {
    WifiNetwork network;  // Without a name, to close it
    bool setup = false;
};

// Held while using anything below. Never held while using the radio, so that no other task waits for that
static std::mutex s_mutex;
static bool s_running = false;
static std::optional<Request> s_request;  // The newest one. It replaces one that the Wi-Fi task has not seen yet
static std::optional<WifiNetwork> s_last_joined;  // The network of the last request to join, for Wifi_Retry
static bool s_last_was_saved = false;             // At that request or later
static std::optional<HotspotRequest> s_hotspot_request;  // The newest one
static std::string s_hotspot;                 // The name of the network in the last request, or empty
static bool s_scan_requested = false;
static bool s_task_woken = false;            // For the requests above, or because a network was forgotten
static std::vector<std::string> s_saved;     // The names that were saved when Take_Forgotten was last called
static WifiStatus s_status;  // What was published last
static bool s_scanning = false;
static std::vector<WifiListItem> s_networks;

// ---- Call these with s_mutex held, so that the events are in the right order. Publishing never waits for a receiver ----

static void Publish_Status(const WifiStatus& status) {
    s_status = status;
    Event event = {EVENT_WIFI, {}};
    event.wifi = status;
    Events_Publish(event);
}

static void Publish_List(bool scanning) {
    s_scanning = scanning;
    Event event = {EVENT_WIFI_LIST, {}};
    event.wifi_list = {scanning};
    Events_Publish(event);
}

// Once is enough, and more events could push the driver's out of the task's inbox
static void Wake_Task() {
    if (s_task_woken) {
        return;
    }
    s_task_woken = true;
    Event event = {EVENT_WIFI_WORK, {}};
    event.wifi_work = {WifiWork::REQUEST, 0, 0};
    Events_Publish(event);
}

static void Forget_Last_Joined() {
    s_last_joined.reset();
    if (s_request && !s_request->cancel) {
        s_request = Request{true, {}};  // It was to join this network. What it replaced stays cancelled
    }
}

// The networks that were forgotten since the last call. A factory reset forgets them by erasing the setting
static std::vector<std::string> Take_Forgotten() {
    std::vector<std::string> forgotten = SavedNetworks_TakeForgotten();
    std::vector<std::string> saved;
    for (const WifiNetwork& network : SavedNetworks_Get()) {
        saved.push_back(network.name);
    }
    for (const std::string& name : s_saved) {
        if (std::find(saved.begin(), saved.end(), name) == saved.end()) {
            forgotten.push_back(name);
        }
    }
    s_saved.swap(saved);
    if (s_last_joined) {
        if (SavedNetworks_Find(s_last_joined->name)) {
            s_last_was_saved = true;
        } else if (s_last_was_saved) {  // Otherwise the user asked for it after it was forgotten
            Forget_Last_Joined();
        }
    }
    return forgotten;
}

static void Request_Join(const WifiNetwork& network) {
    s_last_joined = network;
    s_last_was_saved = SavedNetworks_Find(network.name).has_value();
    // Published here already, so that a screen that opens now does not show the result of the previous network
    WifiStatus status = {};
    status.state = s_running ? WIFI_CONNECTING : WIFI_FAILED;
    status.failure = s_running ? WifiFailure() : WIFI_NOT_FOUND;
    status.asked = true;
    status.hotspot = s_status.hotspot;  // It may stay on. The task knows
    memcpy(status.name, network.name.data(), std::min(network.name.size(), sizeof(status.name) - 1));
    Publish_Status(status);
    if (s_running) {
        Wake_Task();
        s_request = Request{false, network};
    }
}

// ---- For other tasks ----

void Wifi_Join(const std::string& name, const std::string& password) {
    std::lock_guard<std::mutex> lock(s_mutex);
    Request_Join({name, password});
}

bool Wifi_JoinSaved(const std::string& name) {
    std::lock_guard<std::mutex> lock(s_mutex);  // Also while finding it, so that it is not forgotten in between
    const std::optional<WifiNetwork> network = SavedNetworks_Find(name);
    if (!network) {
        return false;
    }
    Request_Join(*network);
    return true;
}

bool Wifi_Retry() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_last_joined) {
        return false;
    }
    Request_Join(WifiNetwork(*s_last_joined));
    return true;
}

void Wifi_Cancel() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_running) {
        Wake_Task();
        s_request = Request{true, {}};
    }
}

void Wifi_Forget(const std::string& name) {
    std::lock_guard<std::mutex> lock(s_mutex);
    SavedNetworks_Forget(name);
    if (s_last_joined && s_last_joined->name == name) {
        Forget_Last_Joined();
    }
    if (s_running) {
        Wake_Task();
    }
}

void Wifi_ForgetAll() {
    std::lock_guard<std::mutex> lock(s_mutex);
    SavedNetworks_ForgetAll();
    s_last_joined.reset();
    if (s_running) {
        Wake_Task();
        s_request = Request{true, {}};
    }
}

// Call with s_mutex held
static void Request_Hotspot(const HotspotRequest& request) {
    if (s_running) {
        Wake_Task();
        s_hotspot_request = request;
        s_hotspot = request.network.name;
    }
}

void Wifi_OfferHotspot(const std::string& name, const std::string& password) {
    std::lock_guard<std::mutex> lock(s_mutex);
    Request_Hotspot({{name, password}, false});
}

void Wifi_OpenSetup(const std::string& name, const std::string& password) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_running && s_status != WifiStatus()) {
        Publish_Status(WifiStatus());  // Already here, so that a hotspot from before is not taken for this one
    }
    Request_Hotspot({{name, password}, true});
}

void Wifi_CloseHotspot(const std::string& name) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (name == s_hotspot) {
        Request_Hotspot({});
    }
}

void Wifi_Scan() {
    std::lock_guard<std::mutex> lock(s_mutex);
    Publish_List(s_running);
    if (s_running) {
        Wake_Task();
        s_scan_requested = true;
    }
}

std::vector<WifiListItem> Wifi_Networks() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_networks;
}

// ---- The Wi-Fi task ----

static void Log(const WifiStatus& status) {
    static const char* const FAILURES[] = {"wrong password", "not found", "no internet"};
    switch (status.state) {
        case WIFI_DISCONNECTED:
            printf(status.hotspot ? "Wi-Fi: the hotspot is on\n" : "Wi-Fi: not connected\n");
            break;
        case WIFI_CONNECTING:
            printf("Wi-Fi: joining %s\n", status.name);
            break;
        case WIFI_CONNECTED:
            printf("Wi-Fi: connected to %s\n", status.name);
            break;
        case WIFI_FAILED:
            printf("Wi-Fi: %s: %s\n", status.name, FAILURES[status.failure]);
            break;
    }
}

static void Forget(const std::vector<std::string>& names, bool all) {
    if (all) {
        s_logic.ForgetAll(steady_clock::now());
    }
    for (const std::string& name : names) {
        s_logic.Forget(name, steady_clock::now());
    }
}

// Called before anything else can lead to saving a network
static void Handle_Forgotten() {
    std::vector<std::string> forgotten;
    bool all = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        forgotten = Take_Forgotten();
        all = SavedNetworks_TakeForgotAll();
    }
    Forget(forgotten, all);
}

static void Handle_Requests() {
    std::vector<std::string> forgotten;
    std::optional<Request> request;
    std::optional<HotspotRequest> hotspot;
    bool all = false;
    bool scan = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        forgotten = Take_Forgotten();  // Together with the request, which may be to join one of them again
        all = SavedNetworks_TakeForgotAll();
        request.swap(s_request);
        hotspot.swap(s_hotspot_request);
        std::swap(scan, s_scan_requested);
        s_task_woken = false;
    }
    Forget(forgotten, all);
    if (hotspot) {
        s_logic.Hotspot(hotspot->network, hotspot->setup, steady_clock::now());
    }
    if (request) {
        if (request->cancel) {
            s_logic.Cancel(steady_clock::now());
        } else {
            printf("Wi-Fi: joining %s\n", request->network.name.c_str());
            s_logic.Join(request->network, steady_clock::now());
        }
    }
    if (scan) {
        s_logic.Scan();
    }
}

static void Handle_Work(const WifiWork& work) {
    const auto now = steady_clock::now();
    switch (work.type) {
        case WifiWork::REQUEST:
            break;  // Handle_Requests does it
        case WifiWork::SCANNED: {
            const std::vector<WifiFound> found = WifiDriver_TakeFound();
            s_logic.Scanned(work.detail != 0 ? &found : nullptr, now);
            break;
        }
        case WifiWork::LINKED:
            s_logic.Linked(now);
            break;
        case WifiWork::ADDRESSED:
            s_logic.Addressed(now);
            break;
        case WifiWork::UNLINKED:
            printf("Wi-Fi: no link (reason %u)\n", (unsigned)work.detail);
            s_logic.Unlinked(work.detail, now);
            break;
        case WifiWork::CHECKED:
            s_logic.Checked(work.check, work.detail != 0, now);
            break;
    }
}

static void Publish_Changes() {
    std::vector<WifiListItem> networks =
        Wifi_MakeList(s_logic.Found(), SavedNetworks_Get(), s_logic.Connected());
    bool log = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        // What the logic says is out of date if there is a new request
        if (!s_request && !s_hotspot_request && s_status != s_logic.Status()) {
            Publish_Status(s_logic.Status());
            log = true;
        }
        const bool scanning = s_logic.Scanning() || s_scan_requested;
        if (scanning != s_scanning || networks != s_networks) {
            s_networks.swap(networks);
            Publish_List(scanning);
        }
    }
    if (log) {
        Log(s_logic.Status());
    }
}

static uint32_t Milliseconds_Until(steady_clock::time_point time) {
    if (time == steady_clock::time_point::max()) {
        return EVENT_WAIT_FOREVER;
    }
    const auto left = std::chrono::ceil<milliseconds>(time - steady_clock::now());
    return static_cast<uint32_t>(std::max<milliseconds::rep>(left.count(), 0));
}

static void Wifi_Run() {
    while (true) {
        Handle_Requests();
        s_logic.Update(steady_clock::now());
        Publish_Changes();
        // Handles everything that is waiting before the next request, because each request leads to several events
        Event event;
        uint32_t wait_ms = Milliseconds_Until(s_logic.NextUpdate());
        while (s_inbox.Receive(&event, wait_ms)) {
            Handle_Forgotten();
            if (event.type == EVENT_WIFI_WORK) {
                Handle_Work(event.wifi_work);
            }
            s_logic.Update(steady_clock::now());
            wait_ms = 0;
        }
    }
}

bool Wifi_Start() {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        Publish_Status(WifiStatus());
        s_networks = Wifi_MakeList({}, SavedNetworks_Get(), "");
        Publish_List(false);
    }
    if (!WifiDriver_Start() || !Service_StartTask("Wi-Fi", Wifi_Run, 6144)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    s_running = true;
    return true;
}
