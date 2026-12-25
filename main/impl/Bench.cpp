#include "Bench.h"

#include "sdkconfig.h"

#if CONFIG_BENCH
#include <cinttypes>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "BenchLogic.h"
#include "Events.h"
#include "Settings.h"
#include "Touch_CST816.h"
#include "UsbCommands.h"
#include "ui.h"
#include "ui_bench.h"

// Add a setting here to let checks read and change it. Never the Wi-Fi networks, because the answers end up in logs
static struct {
    const char* name;
    IntSetting& setting;
} const SETTINGS[] = {
    {"volume", SETTING_VOLUME},
    {"brightness", SETTING_BRIGHTNESS},
    {"dim_after", SETTING_DIM_AFTER},
    {"off_after", SETTING_OFF_AFTER},
};

static FakeTouch s_touch;

using Words = std::vector<std::string>;

static std::string Format(const char* format, ...) __attribute__((format(printf, 1, 2)));
static std::string Format(const char* format, ...) {
    char text[200];
    va_list values;
    va_start(values, format);
    vsnprintf(text, sizeof(text), format, values);
    va_end(values);
    return text;
}

static uint32_t Now_Ms() {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

// ---- What the device is doing ----

static const char* Reset_Reason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "crash";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_USB: return "usb";
        default: return "other";
    }
}

static BenchAnswer Info(const Words&) {
    std::string hash;
    for (uint8_t byte : esp_app_get_description()->app_elf_sha256) {
        hash += Format("%02x", byte);
    }
    return {true, Format("hash=%s reset=%s uptime=%" PRIu32, hash.c_str(), Reset_Reason(), Now_Ms())};
}

static BenchAnswer Memory(const Words&) {
    lv_mem_monitor_t lvgl = {};
    UsbCommands_OnUi([&] { lv_mem_monitor(&lvgl); });
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    return {true, Format("internal=%u largest=%u lowest=%u psram=%u lvgl=%u lvgl_largest=%u",
                         (unsigned)heap_caps_get_free_size(internal), (unsigned)heap_caps_get_largest_free_block(internal),
                         (unsigned)heap_caps_get_minimum_free_size(internal),
                         (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)lvgl.free_size,
                         (unsigned)lvgl.free_biggest_size)};
}

// How many bytes of its stack each task has never used
static BenchAnswer Stacks(const Words&) {
    std::vector<TaskStatus_t> tasks(uxTaskGetNumberOfTasks() + 4);  // Some may start meanwhile
    tasks.resize(uxTaskGetSystemState(tasks.data(), tasks.size(), nullptr));
    std::string text;
    for (const TaskStatus_t& task : tasks) {
        text += Format("%s%s=%u", text.empty() ? "" : ";", task.pcTaskName, (unsigned)task.usStackHighWaterMark);
    }
    return {!tasks.empty(), text};
}

static BenchAnswer Open(const Words&) {
    const char* names[3] = {};
    UsbCommands_OnUi([&] { ui_bench_open(names); });
    for (const char*& name : names) {
        name = name == nullptr ? "-" : name;
    }
    return {true, Format("screen=%s overlay=%s message=%s", names[0], names[1], names[2])};
}

static BenchAnswer Show_Screen(const Words& words) {
    bool shown = false;
    UsbCommands_OnUi([&] { shown = ui_show_screen(words[1].c_str()); });
    return {shown, shown ? "" : "there is no such screen"};
}

// ---- Touching ----

struct Place {
    bool found = false;
    bool visible = false;
    lv_area_t area = {};
};

static Place Find(const std::string& layer) {
    Place place;
    UsbCommands_OnUi([&] {
        lv_obj_t* const obj = ui_bench_find(layer.c_str());
        if (obj != nullptr) {
            place.found = true;
            place.visible = lv_obj_is_visible(obj);
            lv_obj_get_coords(obj, &place.area);
        }
    });
    return place;
}

static BenchAnswer Where(const Words& words) {
    const Place place = Find(words[1]);
    if (!place.found) {
        return {false, "no open screen has this layer"};
    }
    return {true, Format("x=%d y=%d width=%d height=%d visible=%d", place.area.x1, place.area.y1,
                         lv_area_get_width(&place.area), lv_area_get_height(&place.area), place.visible ? 1 : 0)};
}

static BenchAnswer Drag(int32_t from_x, int32_t from_y, int32_t to_x, int32_t to_y, int32_t ms) {
    for (const int32_t value : {from_x, from_y, to_x, to_y}) {
        if (value < 0 || value >= LV_HOR_RES) {  // The screen is square
            return {false, "outside the screen"};
        }
    }
    if (ms < 0 || ms > 60000) {
        return {false, "0 to 60000 ms"};
    }
    s_touch.Drag(from_x, from_y, to_x, to_y, (uint32_t)ms);
    while (s_touch.Busy()) {
        vTaskDelay(pdMS_TO_TICKS(10));
        Bench_SendEvents();
    }
    return {true, Format("%d %d", (int)to_x, (int)to_y)};
}

// "<ms> <x> <y>" or "<ms> <layer>"
static BenchAnswer Hold(const Words& words) {
    int32_t ms = 0, x = 0, y = 0;
    if (!Bench_Number(words[1], &ms)) {
        return {false, "how many ms?"};
    }
    if (words.size() == 4 && Bench_Number(words[2], &x) && Bench_Number(words[3], &y)) {
        return Drag(x, y, x, y, ms);
    }
    if (words.size() != 3) {
        return {false, "needs a layer, or x and y"};
    }
    const Place place = Find(words[2]);
    if (!place.found || !place.visible) {
        return {false, place.found ? "this layer is not visible" : "no open screen has this layer"};
    }
    x = (place.area.x1 + place.area.x2) / 2;
    y = (place.area.y1 + place.area.y2) / 2;
    return Drag(x, y, x, y, ms);
}

static BenchAnswer Tap(const Words& words) {
    Words hold = {"hold", "80"};
    hold.insert(hold.end(), words.begin() + 1, words.end());
    return Hold(hold);
}

static BenchAnswer Drag_Command(const Words& words) {
    int32_t numbers[5] = {};
    for (size_t i = 0; i < 5; i++) {
        if (!Bench_Number(words[i + 1], &numbers[i])) {
            return {false, "needs five numbers"};
        }
    }
    return Drag(numbers[0], numbers[1], numbers[2], numbers[3], numbers[4]);
}

static BenchAnswer Touch(const Words& words) {
    int32_t reads = 0;
    if (words.size() == 3 && words[1] == "fail" && Bench_Number(words[2], &reads) && reads >= 0) {
        s_touch.Fail((uint32_t)reads);
    } else if (words.size() != 1) {
        return {false, "touch, or touch fail <reads>"};
    }
    const FakeTouch::Counts counts = s_touch.Get();
    return {true, Format("reads=%" PRIu32 " failed=%" PRIu32 " real=%" PRIu32, counts.reads, counts.failed, counts.real)};
}

// ---- Settings ----

static IntSetting* Find_Setting(const std::string& name) {
    for (const auto& known : SETTINGS) {
        if (name == known.name) {
            return &known.setting;
        }
    }
    return nullptr;
}

static BenchAnswer Get(const Words& words) {
    const IntSetting* const setting = Find_Setting(words[1]);
    if (setting == nullptr) {
        return {false, "no such setting in Bench.cpp"};
    }
    return {true, std::to_string(setting->Get())};
}

static BenchAnswer Set(const Words& words) {
    IntSetting* const setting = Find_Setting(words[1]);
    int32_t value = 0;
    if (setting == nullptr || !Bench_Number(words[2], &value)) {
        return {false, setting == nullptr ? "no such setting in Bench.cpp" : "needs a whole number"};
    }
    setting->Set(value);
    return {true, std::to_string(setting->Get())};
}

// ---- Events ----

static bool s_events_on = false;
static uint32_t s_event_number = 0;

// Never the name of a network: the log of a check may be shared
static std::string Describe(const Event& event) {
    static const char* const SCREEN[] = {"active", "dimmed", "off"};
    static const char* const WIFI[] = {"disconnected", "connecting", "connected", "failed"};
    static const char* const FAILURE[] = {"wrong_password", "not_found", "no_internet"};
    switch (event.type) {
        case EVENT_BATTERY:
            return Format("battery %.2f %d", event.battery.volts, event.battery.percent);
        case EVENT_CLOCK:
            return Format("clock %02d:%02d:%02d", event.clock.tm_hour, event.clock.tm_min, event.clock.tm_sec);
        case EVENT_SETTING:
            for (const auto& known : SETTINGS) {
                if (event.setting == &known.setting) {
                    return Format("setting %s %d", known.name, (int)known.setting.Get());
                }
            }
            return "setting other";
        case EVENT_SCREEN:
            return Format("screen %s", SCREEN[event.screen]);
        case EVENT_MESSAGE:
            return "message";
        case EVENT_ANSWER:
            return Format("answer %d", event.answer.confirmed ? 1 : 0);
        case EVENT_WIFI:
            return Format("wifi %s%s%s", WIFI[event.wifi.state], event.wifi.state == WIFI_FAILED ? " " : "",
                          event.wifi.state == WIFI_FAILED ? FAILURE[event.wifi.failure] : "");
        case EVENT_WIFI_LIST:
            return Format("wifi_list %d", event.wifi_list.scanning ? 1 : 0);
        default:
            return "";
    }
}

void Bench_SendEvents() {
    static EventInbox inbox("Bench", {EVENT_BATTERY, EVENT_CLOCK, EVENT_SETTING, EVENT_SCREEN, EVENT_MESSAGE, EVENT_ANSWER,
                                      EVENT_WIFI, EVENT_WIFI_LIST});
    Event event;
    while (inbox.Receive(&event, 0)) {
        if (s_events_on) {
            printf("%s\n", Bench_EventLine(s_event_number++, Describe(event)).c_str());
        }
    }
}

static BenchAnswer Events(const Words& words) {
    Bench_SendEvents();  // Those from before this command
    s_events_on = words[1] == "on";
    s_event_number = 0;
    return {s_events_on || words[1] == "off", ""};
}

// ---- Failing on purpose, to test that a check notices ----

static BenchAnswer Crash(const Words&) {
    xTaskCreate([](void*) {
        vTaskDelay(pdMS_TO_TICKS(200));  // Until the answer is sent
        abort();
    }, "Crash", 2048, nullptr, 5, nullptr);
    return {true, ""};
}

// Holds up the UI task and everything else on its core
static BenchAnswer Spin(const Words& words) {
    static int32_t ms;
    if (!Bench_Number(words[1], &ms)) {
        return {false, "how many ms?"};
    }
    const BaseType_t started = xTaskCreatePinnedToCore([](void*) {
        const int64_t end = esp_timer_get_time() + ms * (int64_t)1000;
        while (esp_timer_get_time() < end) {
        }
        vTaskDelete(nullptr);
    }, "Spin", 2048, nullptr, 5, nullptr, 1);
    return {started == pdPASS, ""};
}

// Takes some of LVGL's memory twice a second
static BenchAnswer Leak(const Words&) {
    UsbCommands_OnUi([] {
        lv_timer_create([](lv_timer_t*) { lv_mem_alloc(16); }, 500, nullptr);
    });
    return {true, ""};
}

static struct {
    const char* name;
    size_t fewest;  // Words after the name
    size_t most;
    BenchAnswer (*run)(const Words& words);
} const COMMANDS[] = {
    {"info", 0, 0, Info},              // Which firmware this is, why it restarted and for how long it runs
    {"mem", 0, 0, Memory},             // Free memory, in bytes
    {"stacks", 0, 0, Stacks},          // The bytes of its stack that each task never used
    {"open", 0, 0, Open},              // Which screen, overlay and message are open
    {"screen", 1, 1, Show_Screen},     // screen <name>: opens it, without sliding
    {"where", 1, 1, Where},            // where <layer>
    {"tap", 1, 2, Tap},                // tap <layer>, or tap <x> <y>
    {"hold", 2, 3, Hold},              // hold <ms> <layer>, or hold <ms> <x> <y>
    {"drag", 5, 5, Drag_Command},      // drag <from x> <from y> <to x> <to y> <ms>
    {"touch", 0, 2, Touch},            // How the reads of the touch panel went. touch fail <reads>: the next ones fail
    {"get", 1, 1, Get},                // get <setting>
    {"set", 2, 2, Set},                // set <setting> <value>
    {"events", 1, 1, Events},          // events on, or events off
    {"crash", 0, 0, Crash},
    {"leak", 0, 0, Leak},
    {"spin", 1, 1, Spin},              // spin <ms>: the watchdog complains after 5 seconds
};

static BenchAnswer Run(const std::string& line) {
    const Words words = Bench_Words(line);
    for (const auto& command : COMMANDS) {
        if (words.empty() || words[0] != command.name) {
            continue;
        }
        if (words.size() - 1 < command.fewest || words.size() - 1 > command.most) {
            return {false, "wrong number of words, see COMMANDS in Bench.cpp"};
        }
        return command.run(words);
    }
    return {false, "no such command"};
}

void Bench_Run(const std::string& line) {
    static BenchRequests requests;
    Touch_Bench = [](uint8_t (&panel)[FakeTouch::PANEL_BYTES], bool* worked) { s_touch.Read(panel, worked, Now_Ms()); };
    // Starts on a new line, in case another task is in the middle of one
    printf("\n%s\n", requests.Handle(line, Run).c_str());
    fflush(stdout);
}
#endif
