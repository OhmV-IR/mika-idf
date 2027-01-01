#include "UploadService.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <string_view>

#include "DisplayService.h"
#include "LibraryService.h"
#include "Services.h"
#include "UploadApi.h"
#include "UploadFiles.h"
#include "UploadServer.h"
#include "WifiService.h"

// Uses only standard C++, so tests/ can run it on a PC.

using std::chrono::milliseconds;
using std::chrono::steady_clock;

static constexpr uint32_t TICK_MS = 500;                // While on, or a change has yet to reach the library
static constexpr milliseconds RESCAN_AFTER(2000);       // Without changes, so that several files are scanned once
static constexpr milliseconds PROGRESS_EVERY(250);

static constexpr char HOTSPOT_NAME[] = CONFIG_MIKA_UPLOAD_NETWORK;
static_assert(sizeof(HOTSPOT_NAME) > 1 && sizeof(HOTSPOT_NAME) <= 1 + 32, "MIKA_UPLOAD_NETWORK needs 1 to 32 letters");
static constexpr size_t HOTSPOT_PASSWORD_LENGTH = 9;
// Without those that look alike
static constexpr std::string_view HOTSPOT_LETTERS = "abcdefghjkmnpqrstuvwxyz23456789";

static EventInbox s_inbox("Upload", {EVENT_UPLOAD_WORK, EVENT_WIFI});

// Held while using anything below. Never held while using the card or the network, so that no other task waits for those
static std::mutex s_mutex;
static bool s_task = false;
static uint32_t s_wanted = 0;    // The number of the session that should run, 0 for off
static uint32_t s_sessions = 0;  // Numbers given out
static bool s_leaving = false;   // Upload_LeaveCard was called
static bool s_busy = false;      // The task may be using the card
static UploadStatus s_status = {};
static std::string s_pin;
static std::string s_address;
static std::string s_file;
static std::string s_password;  // Of the hotspot
static bool s_hotspot = false;
static bool s_changed = false;  // The library has yet to hear of a change
static steady_clock::time_point s_changed_at;
static steady_clock::time_point s_used_at;
static steady_clock::time_point s_published_at;
static steady_clock::time_point s_receiving_since;

// Call with s_mutex held, so that the events are in the right order. Publishing never waits for a receiver
static void Publish() {
    Event event = {EVENT_UPLOAD, {}};
    event.upload = s_status;
    Events_Publish(event);
    s_published_at = steady_clock::now();
}

// Something used the page, or uploads were turned on. The display stays on for as long as uploads do. Call with s_mutex held
static void Set_Used() {
    s_used_at = steady_clock::now();
    Display_KeepAwake(AWAKE_UPLOADING, UPLOAD_IDLE_LIMIT);
}

static void Wake_Task() {
    Events_Publish({EVENT_UPLOAD_WORK, {}});
}

// ---- What the requests do. Called by the web server's task ----

namespace {

class Watcher : public UploadWatcher {
    public:
        void Used() override {
            std::lock_guard<std::mutex> lock(s_mutex);
            if (s_wanted != 0) {
                Set_Used();
            }
        }
        void Receiving(std::string_view name, uint64_t received, uint64_t size) override {
            std::lock_guard<std::mutex> lock(s_mutex);
            const bool first = !s_status.receiving;
            s_used_at = steady_clock::now();
            if (first) {
                s_receiving_since = s_used_at;
            }
            s_file = name;
            s_status.receiving = true;
            s_status.received = static_cast<uint32_t>(received);
            s_status.size = static_cast<uint32_t>(size);
            if (first || s_used_at - s_published_at >= PROGRESS_EVERY) {
                Publish();
                if (s_wanted != 0) {
                    Set_Used();
                }
            }
        }
        void Received(bool stored) override {
            std::lock_guard<std::mutex> lock(s_mutex);
            if (stored) {
                const auto taken = std::chrono::duration_cast<milliseconds>(steady_clock::now() - s_receiving_since);
                printf("Upload: stored %u KB in %u ms\n", static_cast<unsigned>(s_status.size / 1024),
                       static_cast<unsigned>(taken.count()));
            }
            s_file.clear();
            s_status.receiving = false;
            s_status.files += stored ? 1 : 0;
            Publish();
        }
        void Changed() override {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_changed = true;
            s_changed_at = steady_clock::now();
        }
};

}  // namespace

static Watcher s_watcher;

// ---- The upload task ----

static std::string New_Password() {
    std::string password;
    for (size_t i = 0; i < HOTSPOT_PASSWORD_LENGTH; i++) {
        password += HOTSPOT_LETTERS[UploadServer_Random() % HOTSPOT_LETTERS.size()];
    }
    return password;
}

// True if the server runs, also if uploads were turned off meanwhile
static bool Start_Session(uint32_t session) {
    char pin[8];
    snprintf(pin, sizeof(pin), "%06u", static_cast<unsigned>(UploadServer_Random() % 1000000));
#if CONFIG_MIKA_MUSIC
    const bool added = UploadFiles_CleanUp();  // The card may have been put in after the start
#endif
    UploadApi_Start(pin, &s_watcher);
    const bool started = UploadServer_Start();
    const std::string address = started ? UploadServer_Address(false) : std::string();
    const std::string password = New_Password();
    if (started) {
        Wifi_OfferHotspot(HOTSPOT_NAME, password);  // Does nothing while it is on a network. Stop_Session takes it back
    }
    std::lock_guard<std::mutex> lock(s_mutex);
#if CONFIG_MIKA_MUSIC
    if (added) {
        s_changed = true;
        s_changed_at = steady_clock::now();
    }
#endif
    if (s_wanted != session) {
        return started;  // Turned off meanwhile
    }
    if (started) {
        s_pin = pin;
        s_address = address;
        s_password = password;
        s_hotspot = false;
        s_status.state = UPLOAD_ON;
        printf("Upload: on\n");
    } else {
        s_wanted = 0;
        s_status.state = UPLOAD_SERVER_FAILED;
        Display_KeepAwake(AWAKE_UPLOADING, std::chrono::seconds(0));
        printf("Upload: the web server could not start\n");
    }
    Publish();
    return started;
}

static void Stop_Session() {
    UploadServer_Stop();
    Wifi_CloseHotspot(HOTSPOT_NAME);  // After the server, whose last answers may still be on their way
    printf("Upload: off\n");
}

// The network may have come or gone
static void Update_Address() {
    Event wifi;
    const bool hotspot = Events_Latest(EVENT_WIFI, &wifi) && wifi.wifi.hotspot;
    const std::string address = UploadServer_Address(hotspot);
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_status.state == UPLOAD_ON && (address != s_address || hotspot != s_hotspot)) {
        s_address = address;
        s_hotspot = hotspot;
        Publish();
    }
}

// Call with s_mutex held
static void Turn_Off() {
    if (s_wanted == 0 && s_status.state == UPLOAD_OFF) {
        return;
    }
    s_wanted = 0;
    s_status.state = UPLOAD_OFF;
    s_pin.clear();
    s_address.clear();
    s_password.clear();
    s_hotspot = false;
    Display_KeepAwake(AWAKE_UPLOADING, std::chrono::seconds(0));
    Wake_Task();
    Publish();
}

static void Turn_Off_If_Idle() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_status.state == UPLOAD_ON && !s_status.receiving && steady_clock::now() - s_used_at >= UPLOAD_IDLE_LIMIT) {
        printf("Upload: not used for a while\n");
        Turn_Off();
    }
}

static void Upload_Run() {
    uint32_t running = 0;  // The session that the server runs
    while (true) {
        uint32_t wanted;
        bool changed;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            wanted = s_wanted;
            changed = s_changed;
        }
        Event event;
        if (wanted == running) {
            const bool received = s_inbox.Receive(&event, running != 0 || changed ? TICK_MS : EVENT_WAIT_FOREVER);
            if (running != 0 && (!received || event.type == EVENT_WIFI)) {
                Update_Address();
                Turn_Off_If_Idle();
            }
        }
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            wanted = s_wanted;
            s_busy = s_busy || wanted != 0;
        }
        if (wanted != running) {
            if (running != 0) {
                Stop_Session();
                running = 0;
            }
            if (wanted != 0 && Start_Session(wanted)) {
                running = wanted;
            }
        }
        bool rescan;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            // Not while a file arrives, so that the scan does not slow it down
            rescan = s_changed && !s_leaving && !s_status.receiving &&
                     (running == 0 || steady_clock::now() - s_changed_at >= RESCAN_AFTER);
            s_changed = s_changed && !rescan;
            s_busy = s_busy || rescan;  // It asks the card whether it is there
        }
#if CONFIG_MIKA_MUSIC  // Nothing else changes the card
        if (rescan) {
            Library_Rescan();
        }
#endif
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_busy = running != 0;
        }
    }
}

// ---- For other tasks ----

bool Upload_Start() {
#if CONFIG_MIKA_MUSIC
    UploadFiles_CleanUp();
#endif
    const bool task = Service_StartTaskInPsram("Upload", Upload_Run);
    std::lock_guard<std::mutex> lock(s_mutex);
    s_task = task;
    s_wanted = 0;
    s_status = {};
    s_pin.clear();
    s_address.clear();
    s_file.clear();
    Publish();
    return task;
}

void Upload_TurnOn() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_wanted != 0 || s_leaving) {
        return;
    }
    s_status = {};
    s_status.state = s_task ? UPLOAD_STARTING : UPLOAD_SERVER_FAILED;
    s_pin.clear();
    s_address.clear();
    s_password.clear();
    s_hotspot = false;
    if (s_task) {
        Set_Used();
        s_wanted = ++s_sessions;
        Wake_Task();
    }
    Publish();
}

void Upload_TurnOff() {
    std::lock_guard<std::mutex> lock(s_mutex);
    Turn_Off();
}

void Upload_LeaveCard() {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_leaving = true;
    }
    Upload_TurnOff();
}

bool Upload_HasLeftCard() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_leaving && !s_busy;
}

UploadInfo Upload_Info() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return {s_status, s_pin, s_address, s_file, s_hotspot, s_hotspot ? HOTSPOT_NAME : "", s_hotspot ? s_password : ""};
}

uint32_t Upload_IdleSeconds() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_status.receiving) {
        return 0;
    }
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(steady_clock::now() - s_used_at).count());
}
