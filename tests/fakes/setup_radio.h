// A pretend radio with routers around it, for setup_tests and setup_host, which run the real Wi-Fi service with it. It
// stands in for WifiDriver.cpp and for saving settings.
#pragma once
#include "Events.h"
#include "Services.h"
#include "SettingsStore.h"
#include "WifiDriver.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct PretendRouter {
    WifiFound seen;
    std::string password;
    bool gives_addresses = true;
};

struct PretendRadio {
    std::mutex mutex;
    std::vector<PretendRouter> routers;
    std::chrono::milliseconds slow{0};  // Before each result
    bool hotspot_works = true;
    std::string hotspot;  // Name and password, or empty
    int hotspot_devices = 0;
    std::string linked;   // The router's name, or empty
};
inline PretendRadio g_radio;

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}
void Service_LogMemory(const char*) {}

static void Report_Later(decltype(WifiWork::type) type, uint8_t detail = 0, uint32_t check = 0) {
    std::thread([=] {
        std::this_thread::sleep_for(g_radio.slow);
        Event event = {EVENT_WIFI_WORK, {}};
        event.wifi_work = {type, detail, check};
        Events_Publish(event);
    }).detach();
}

bool WifiDriver_Start() { return true; }
bool WifiDriver_Scan() {
    Report_Later(WifiWork::SCANNED, 1);
    return true;
}
void WifiDriver_StopScan() {}
std::vector<WifiFound> WifiDriver_TakeFound() {
    std::lock_guard<std::mutex> lock(g_radio.mutex);
    std::vector<WifiFound> found;
    for (const PretendRouter& router : g_radio.routers) {
        found.push_back(router.seen);
    }
    return found;
}
bool WifiDriver_Connect(const WifiNetwork& network) {
    std::lock_guard<std::mutex> lock(g_radio.mutex);
    for (const PretendRouter& router : g_radio.routers) {
        if (router.seen.name != network.name) {
            continue;
        }
        if (router.password != network.password) {
            Report_Later(WifiWork::UNLINKED, 15);
            return true;
        }
        g_radio.linked = network.name;
        Report_Later(router.gives_addresses ? WifiWork::ADDRESSED : WifiWork::LINKED);
        return true;
    }
    Report_Later(WifiWork::UNLINKED, 201);
    return true;
}
void WifiDriver_Disconnect() {
    std::lock_guard<std::mutex> lock(g_radio.mutex);
    g_radio.linked.clear();
    Report_Later(WifiWork::UNLINKED, 8);
}
bool WifiDriver_StartHotspot(const WifiNetwork& network, uint8_t most_devices) {
    std::lock_guard<std::mutex> lock(g_radio.mutex);
    if (g_radio.hotspot_works) {
        g_radio.hotspot = network.name + " " + network.password;
        g_radio.hotspot_devices = most_devices;
    }
    return g_radio.hotspot_works;
}
bool WifiDriver_StopHotspot() {
    std::lock_guard<std::mutex> lock(g_radio.mutex);
    g_radio.hotspot.clear();
    return true;
}
void WifiDriver_CheckInternet(uint32_t check) { Report_Later(WifiWork::CHECKED, 1, check); }
