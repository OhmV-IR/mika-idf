#include "Bench.h"

#include "sdkconfig.h"

#if CONFIG_BENCH
#include <algorithm>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "AlarmService.h"
#include "BenchDevices.h"
#include "BenchLogic.h"
#include "CalendarService.h"
#include "Events.h"
#include "RadioService.h"
#include "Settings.h"
#include "TimeZoneService.h"
#include "Touch_CST816.h"
#include "SetupService.h"
#include "UploadService.h"
#include "UsbCommands.h"
#include "WeatherService.h"
#include "ui.h"
#include "ui_bench.h"

struct KnownSetting {
    const char* name;
    const Setting& setting;
    int32_t (*get)();
    void (*set)(int32_t value);
};

template <auto& SETTING>
static constexpr KnownSetting Known(const char* name) {
    return {name, SETTING, [] { return (int32_t)SETTING.Get(); }, [](int32_t value) { SETTING.Set(value); }};
}

// Add a setting here to let checks read and change it. Never the Wi-Fi networks, because the answers end up in logs
static const KnownSetting SETTINGS[] = {
#if FEATURE_SOUND
    Known<SETTING_VOLUME>("volume"),
    Known<SETTING_MUTED>("muted"),
#endif
#if CONFIG_MIKA_BLUETOOTH
    Known<SETTING_BLUETOOTH>("bluetooth"),
    Known<SETTING_HEADPHONES_VOLUME>("phones_volume"),
#endif
    Known<SETTING_BRIGHTNESS>("brightness"),
    Known<SETTING_DIM_AFTER>("dim_after"),
    Known<SETTING_OFF_AFTER>("off_after"),
    Known<SETTING_HOUR_24>("hour_24"),
#if CONFIG_MIKA_TIMER
    Known<SETTING_TIMER_CUSTOM>("timer_custom"),
#endif
#if CONFIG_MIKA_COLOURS
    Known<SETTING_THEME>("theme"),
#endif
#if CONFIG_MIKA_WEATHER
    Known<SETTING_FAHRENHEIT>("fahrenheit"),
#endif
};

static FakeTouch s_touch;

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

static BenchAnswer Info(const BenchWords&) {
    std::string hash;
    for (uint8_t byte : esp_app_get_description()->app_elf_sha256) {
        hash += Bench_Format("%02x", byte);
    }
    return {true, Bench_Format("hash=%s reset=%s uptime=%" PRIu32, hash.c_str(), Reset_Reason(), Now_Ms())};
}

static BenchAnswer Memory(const BenchWords&) {
    lv_mem_monitor_t lvgl = {};
    UsbCommands_OnUi([&] { lv_mem_monitor(&lvgl); });
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    return {true, Bench_Format("internal=%u largest=%u lowest=%u psram=%u lvgl=%u lvgl_largest=%u",
                         (unsigned)heap_caps_get_free_size(internal), (unsigned)heap_caps_get_largest_free_block(internal),
                         (unsigned)heap_caps_get_minimum_free_size(internal),
                         (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)lvgl.free_size,
                         (unsigned)lvgl.free_biggest_size)};
}

// How many bytes of its stack each task has never used
static BenchAnswer Stacks(const BenchWords&) {
    std::vector<TaskStatus_t> tasks(uxTaskGetNumberOfTasks() + 4);  // Some may start meanwhile
    tasks.resize(uxTaskGetSystemState(tasks.data(), tasks.size(), nullptr));
    std::string text;
    for (const TaskStatus_t& task : tasks) {
        text += Bench_Format("%s%s=%u", text.empty() ? "" : ";", task.pcTaskName, (unsigned)task.usStackHighWaterMark);
    }
    return {!tasks.empty(), text};
}

static BenchAnswer Open(const BenchWords&) {
    const char* names[4] = {};
    UsbCommands_OnUi([&] { ui_bench_open(names); });
    for (const char*& name : names) {
        name = name == nullptr ? "-" : name;
    }
    return {true, Bench_Format("screen=%s overlay=%s message=%s ringing=%s", names[0], names[1], names[2], names[3])};
}

static BenchAnswer Show_Screen(const BenchWords& words) {
    bool shown = false;
    UsbCommands_OnUi([&] { shown = ui_show_screen(words[1].c_str()); });
    return {shown, shown ? "" : "there is no such screen"};
}

// What a label shows, on one line
static BenchAnswer Text(const BenchWords& words) {
    BenchAnswer answer = {false, "no open screen has a label with this name"};
    UsbCommands_OnUi([&] {
        lv_obj_t* const obj = ui_bench_find(words[1].c_str());
        if (obj != nullptr && lv_obj_check_type(obj, &lv_label_class)) {
            answer = {true, lv_label_get_text(obj)};
        }
    });
    std::replace(answer.text.begin(), answer.text.end(), '\n', ' ');
    return answer;
}

#if CONFIG_MIKA_UPLOAD
// The PIN and password are new each time and gone once uploads are off, so they may be in a log
static BenchAnswer Upload_Page(const BenchWords&) {
    static const char* const STATE[] = {"off", "starting", "on", "failed"};
    const UploadInfo info = Upload_Info();
    return {true, Bench_Format("state=%s hotspot=%d address=%s pin=%s network=%s password=%s receiving=%d received=%" PRIu32
                               " size=%" PRIu32 " files=%" PRIu32 " idle=%" PRIu32,
                               STATE[info.status.state], info.hotspot ? 1 : 0, info.address.c_str(), info.pin.c_str(),
                               info.network.c_str(), info.password.c_str(), info.status.receiving ? 1 : 0,
                               info.status.received, info.status.size, info.status.files, Upload_IdleSeconds())};
}
#endif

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

static BenchAnswer Where(const BenchWords& words) {
    const Place place = Find(words[1]);
    if (!place.found) {
        return {false, "no open screen has this layer"};
    }
    return {true, Bench_Format("x=%d y=%d width=%d height=%d visible=%d", place.area.x1, place.area.y1,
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
    return {true, Bench_Format("%d %d", (int)to_x, (int)to_y)};
}

// "<ms> <x> <y>" or "<ms> <layer>"
static BenchAnswer Hold(const BenchWords& words) {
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

static BenchAnswer Tap(const BenchWords& words) {
    BenchWords hold = {"hold", "80"};
    hold.insert(hold.end(), words.begin() + 1, words.end());
    return Hold(hold);
}

static BenchAnswer Drag_Command(const BenchWords& words) {
    int32_t numbers[5] = {};
    for (size_t i = 0; i < 5; i++) {
        if (!Bench_Number(words[i + 1], &numbers[i])) {
            return {false, "needs five numbers"};
        }
    }
    return Drag(numbers[0], numbers[1], numbers[2], numbers[3], numbers[4]);
}

static BenchAnswer Touch(const BenchWords& words) {
    int32_t reads = 0;
    if (words.size() == 3 && words[1] == "fail" && Bench_Number(words[2], &reads) && reads >= 0) {
        s_touch.Fail((uint32_t)reads);
    } else if (words.size() != 1) {
        return {false, "touch, or touch fail <reads>"};
    }
    const FakeTouch::Counts counts = s_touch.Get();
    return {true, Bench_Format("reads=%" PRIu32 " failed=%" PRIu32 " real=%" PRIu32, counts.reads, counts.failed, counts.real)};
}

// ---- Frames ----

// Of the display, since "frames start". Only used on the UI task
static struct {
    uint32_t started, last;  // ms
    uint32_t frames, longest, busy;
} s_frames;

static void Count_Frame(lv_disp_drv_t*, uint32_t busy, uint32_t) {
    const uint32_t now = Now_Ms();
    s_frames.longest = LV_MAX(s_frames.longest, now - s_frames.last);
    s_frames.last = now;
    s_frames.frames++;
    s_frames.busy += busy;
}

static BenchAnswer Frames(const BenchWords& words) {
    if (words.size() == 2 && words[1] != "start") {
        return {false, "frames start, or frames"};
    }
    uint32_t ms = 0;
    auto counted = s_frames;
    UsbCommands_OnUi([&] {
        const uint32_t now = Now_Ms();
        if (words.size() == 2) {
            s_frames = {};
            s_frames.started = s_frames.last = now;
            lv_disp_get_default()->driver->monitor_cb = Count_Frame;
        }
        counted = s_frames;
        ms = now - s_frames.started;
        counted.longest = LV_MAX(counted.longest, now - s_frames.last);
    });
    return {true, Bench_Format("ms=%" PRIu32 " frames=%" PRIu32 " longest=%" PRIu32 " busy=%" PRIu32, ms, counted.frames,
                               counted.longest, counted.busy)};
}

// ---- Settings ----

static const KnownSetting* Find_Setting(const std::string& name) {
    for (const KnownSetting& known : SETTINGS) {
        if (name == known.name) {
            return &known;
        }
    }
    return nullptr;
}

static BenchAnswer Get(const BenchWords& words) {
    const KnownSetting* const known = Find_Setting(words[1]);
    if (known == nullptr) {
        return {false, "no such setting in Bench.cpp"};
    }
    return {true, std::to_string(known->get())};
}

static BenchAnswer Set(const BenchWords& words) {
    const KnownSetting* const known = Find_Setting(words[1]);
    int32_t value = 0;
    if (known == nullptr || !Bench_Number(words[2], &value)) {
        return {false, known == nullptr ? "no such setting in Bench.cpp" : "needs a whole number"};
    }
    known->set(value);
    return {true, std::to_string(known->get())};
}

static BenchAnswer Zone(const BenchWords& words) {
    if (words.size() == 2 && words[1] == "auto") {
        TimeZone_SetAutomatic();
    } else if (words.size() == 2 && !TimeZone_Set(words[1])) {
        return {false, "no such zone"};
    }
    const TimeZoneChoice choice = TimeZone_Get();
    return {true, Bench_Format("automatic=%d zone=%s", choice.automatic ? 1 : 0, choice.zone.c_str())};
}

#if CONFIG_MIKA_WEATHER
static const char* const WEATHER[] = {"loading", "ready", "no_wifi", "no_place", "no_answer"};  // By WeatherState
static const char* const CITIES[] = {"searching", "found", "none", "not_asked"};              // By WeatherSearch

// Without the name of the place, because the answers end up in logs
static BenchAnswer Weather(const BenchWords& words) {
    int32_t number = 0;
    if (words.size() == 2 && words[1] == "auto") {
        Weather_SetAutomatic();
    } else if (words.size() == 3 && words[1] == "city") {
        Weather_Search(words[2]);
    } else if (words.size() == 3 && words[1] == "choose") {
        if (!Bench_Number(words[2], &number) || !Weather_ChooseCity(number)) {
            return {false, "no such city"};
        }
    } else if (words.size() > 1) {
        return {false, "weather, weather auto, weather city <name> or weather choose <number>"};
    }
    const WeatherInfo info = Weather_Get();
    return {true, Bench_Format("state=%s automatic=%d place=%d tenths=%d code=%d minutes=%u late=%d search=%s cities=%d",
                               WEATHER[info.state], Weather_GetPlaces().automatic ? 1 : 0, info.place.empty() ? 0 : 1,
                               info.report.tenths, info.report.code, (unsigned)info.age_minutes, info.late ? 1 : 0,
                               CITIES[Weather_SearchState()], Weather_CityCount())};
}
#endif

#if CONFIG_MIKA_CALENDAR
static const char* const CALENDAR[] = {"none", "loading", "ready", "no_wifi", "bad_link", "no_answer"};  // By CalendarState
static const char* const SHOWN[] = {"next", "now", "whole_day", "nothing_today"};                       // By CalendarShow

// Without the link and the names, because the answers end up in logs. So do the commands: only give it a public link
static BenchAnswer Calendar(const BenchWords& words) {
    if (words.size() == 2 && words[1] == "remove") {
        Calendar_RemoveLink();
    } else if (words.size() == 3 && words[1] == "link") {
        const char* const problem = Calendar_SetLink(words[2]);
        if (problem != nullptr) {
            return {false, problem};
        }
    } else if (words.size() > 1) {
        return {false, "calendar, calendar link <public link> or calendar remove"};
    }
    const CalendarInfo info = Calendar_Get();
    return {true, Bench_Format("state=%s minutes=%u late=%d shows=%s then=%d", CALENDAR[info.state], (unsigned)info.age_minutes,
                               info.late ? 1 : 0, info.state == CALENDAR_READY ? SHOWN[info.show] : "nothing",
                               info.has_then ? 1 : 0)};
}
#endif

// ---- What rings, and uploads ----

#if CONFIG_MIKA_TIMER
// timer <seconds> starts it, and timer 0 cancels it
static BenchAnswer Timer(const BenchWords& words) {
    int32_t seconds = 0;
    if (!Bench_Number(words[1], &seconds) || seconds < 0) {
        return {false, "how many seconds?"};
    }
    if (seconds == 0) {
        Timer_Cancel();
        return {true, ""};
    }
    return {Timer_Start((uint32_t)seconds), ""};
}
#endif

#if CONFIG_MIKA_SLEEP_TIMER
// sleep <seconds>, or sleep song. timer 0 cancels it too
static BenchAnswer Sleep(const BenchWords& words) {
    if (words[1] == "song") {
        return {SleepTimer_StartForSong(), "no song plays"};
    }
    int32_t seconds = 0;
    if (!Bench_Number(words[1], &seconds) || seconds < 0) {
        return {false, "sleep <seconds>, or sleep song"};
    }
    return {SleepTimer_Start((uint32_t)seconds), ""};
}
#endif

#if CONFIG_MIKA_ALARMS
// alarm <hour> <minute> adds one that rings once. It stays, so a check that uses it starts fresh
static BenchAnswer Alarm_Command(const BenchWords& words) {
    int32_t hour = 0, minute = 0;
    if (!Bench_Number(words[1], &hour) || !Bench_Number(words[2], &minute)) {
        return {false, "alarm <hour> <minute>"};
    }
    const AlarmResult result = Alarm_Add(hour, minute, 0);
    return {result == ALARM_OK, Bench_Format("result=%d", (int)result)};
}
#endif

#if CONFIG_MIKA_UPLOAD
// upload on, upload off, or upload: how it is. The PIN is only good until uploads are turned off
static BenchAnswer Upload(const BenchWords& words) {
    if (words.size() == 2 && words[1] == "on") {
        Upload_TurnOn();
    } else if (words.size() == 2 && words[1] == "off") {
        Upload_TurnOff();
    } else if (words.size() != 1) {
        return {false, "upload, upload on, or upload off"};
    }
    const UploadInfo info = Upload_Info();
    return {true, Bench_Format("state=%d receiving=%d received=%" PRIu32 " files=%" PRIu32 " pin=%s address=%s",
                               (int)info.status.state, info.status.receiving ? 1 : 0, info.status.received, info.status.files,
                               info.pin.empty() ? "-" : info.pin.c_str(), info.address.empty() ? "-" : info.address.c_str())};
}
#endif

#if CONFIG_MIKA_PHONE_SETUP
// setup on, setup off, or setup: how it is. The password is only good until the setup is turned off
static BenchAnswer Setup(const BenchWords& words) {
    static const char* const STATE[] = {"off", "starting", "waiting", "phone", "joining", "failed", "joined", "broken"};
    if (words.size() == 2 && words[1] == "on") {
        Setup_TurnOn();
    } else if (words.size() == 2 && words[1] == "off") {
        Setup_TurnOff();
    } else if (words.size() != 1) {
        return {false, "setup, setup on, or setup off"};
    }
    const SetupInfo info = Setup_Info();
    return {true, Bench_Format("state=%s network=%s password=%s address=%s", STATE[info.status.state], info.network.c_str(),
                               info.password.c_str(), info.address.c_str())};
}
#endif

// ---- The radio ----

static const char* const RADIO[] = {"stopped", "connecting", "playing", "failed"};  // By RadioState

#if CONFIG_MIKA_RADIO
// Without names, because the user chose the stations. The first is station 0
static BenchAnswer Radio(const BenchWords&) {
    const RadioStatus radio = Radio_Status();
    return {true, Bench_Format("state=%s station=%u stations=%u song=%d", RADIO[radio.state], (unsigned)radio.station,
                               (unsigned)Radio_Stations().size(), radio.title.empty() ? 0 : 1)};
}
#endif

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
            return Bench_Format("battery %.2f %d", event.battery.volts, event.battery.percent);
        case EVENT_CLOCK:
            return Bench_Format("clock %02d:%02d:%02d", event.clock.tm_hour, event.clock.tm_min, event.clock.tm_sec);
        case EVENT_CLOCK_CHANGE:
            return Bench_Format("clock_change jumped=%d minute=%d day=%d", event.clock_change.jumped ? 1 : 0,
                                event.clock_change.minute ? 1 : 0, event.clock_change.day ? 1 : 0);
        case EVENT_SETTING:
            for (const auto& known : SETTINGS) {
                if (event.setting == &known.setting) {
                    return Bench_Format("setting %s %d", known.name, (int)known.get());
                }
            }
            return "setting other";
        case EVENT_SCREEN:
            return Bench_Format("screen %s", SCREEN[event.screen]);
        case EVENT_MESSAGE:
            return "message";
        case EVENT_ANSWER:
            return Bench_Format("answer %d", event.answer.confirmed ? 1 : 0);
        case EVENT_WIFI:
            return Bench_Format("wifi %s%s%s%s", WIFI[event.wifi.state], event.wifi.state == WIFI_FAILED ? " " : "",
                          event.wifi.state == WIFI_FAILED ? FAILURE[event.wifi.failure] : "",
                          event.wifi.hotspot ? " hotspot" : "");
        case EVENT_WIFI_LIST:
            return Bench_Format("wifi_list %d", event.wifi_list.scanning ? 1 : 0);
        case EVENT_RADIO:
            return Bench_Format("radio %s", RADIO[event.radio.state]);
#if __has_include("InputService.h")
        case EVENT_BUTTON: {
            static const char* const PRESS[] = {"single", "double", "long"};
            return Bench_Format("button %s", PRESS[event.button.kind]);
        }
#endif
#if __has_include("SystemService.h")
        case EVENT_STORAGE:
            return Bench_Format("storage card=%d internal=%d", event.storage.card, event.storage.internal_ready);
#endif
        case EVENT_TIMER: {
            static const char* const TIMER[] = {"idle", "running", "paused", "ringing", "finished"};
            return Bench_Format("timer %s %" PRIu32 " %" PRIu32, TIMER[event.timer.state], event.timer.seconds, event.timer.left);
        }
        default:
            return "";
    }
}

void Bench_SendEvents() {
    static EventInbox inbox("Bench", {EVENT_BATTERY, EVENT_CLOCK, EVENT_SETTING, EVENT_SCREEN, EVENT_MESSAGE, EVENT_ANSWER,
                                      EVENT_WIFI, EVENT_WIFI_LIST, EVENT_CLOCK_CHANGE, EVENT_TIMER, EVENT_RADIO,
#if __has_include("InputService.h")
                                      EVENT_BUTTON,
#endif
#if __has_include("SystemService.h")
                                      EVENT_STORAGE,
#endif
                                     });
    Event event;
    while (inbox.Receive(&event, 0)) {
        if (s_events_on) {
            printf("%s\n", Bench_EventLine(s_event_number++, Describe(event)).c_str());
        }
    }
}

static BenchAnswer Events(const BenchWords& words) {
    Bench_SendEvents();  // Those from before this command
    s_events_on = words[1] == "on";
    s_event_number = 0;
    return {s_events_on || words[1] == "off", ""};
}

// ---- Failing on purpose, to test that a check notices ----

static BenchAnswer Crash(const BenchWords&) {
    xTaskCreate([](void*) {
        vTaskDelay(pdMS_TO_TICKS(200));  // Until the answer is sent
        abort();
    }, "Crash", 2048, nullptr, 5, nullptr);
    return {true, ""};
}

// Holds up the UI task and everything else on its core
static BenchAnswer Spin(const BenchWords& words) {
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

// Takes some of LVGL's memory twice a second, or with "internal", of the internal memory that everything shares
static BenchAnswer Leak(const BenchWords& words) {
    const bool internal = words.size() == 2;
    if (internal && words[1] != "internal") {
        return {false, "leak, or leak internal"};
    }
    UsbCommands_OnUi([&] {
        if (internal) {
            lv_timer_create([](lv_timer_t*) { heap_caps_malloc(64, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }, 500, nullptr);
        } else {
            lv_timer_create([](lv_timer_t*) { lv_mem_alloc(16); }, 500, nullptr);
        }
    });
    return {true, ""};
}

static struct {
    const char* name;
    size_t fewest;  // BenchWords after the name
    size_t most;
    BenchAnswer (*run)(const BenchWords& words);
} const COMMANDS[] = {
    {"info", 0, 0, Info},              // Which firmware this is, why it restarted and for how long it runs
    {"mem", 0, 0, Memory},             // Free memory, in bytes
    {"stacks", 0, 0, Stacks},          // The bytes of its stack that each task never used
    {"open", 0, 0, Open},              // Which screen, overlay and message are open
    {"screen", 1, 1, Show_Screen},     // screen <name>: opens it, without sliding
    {"where", 1, 1, Where},            // where <layer>
    {"text", 1, 1, Text},              // text <layer>: what a label shows
#if CONFIG_MIKA_UPLOAD
    {"upload_page", 0, 0, Upload_Page},  // If the upload page is on, how to reach it, and the file that arrives
#endif
    {"tap", 1, 2, Tap},                // tap <layer>, or tap <x> <y>
    {"hold", 2, 3, Hold},              // hold <ms> <layer>, or hold <ms> <x> <y>
    {"drag", 5, 5, Drag_Command},      // drag <from x> <from y> <to x> <to y> <ms>
    {"touch", 0, 2, Touch},            // How the reads of the touch panel went. touch fail <reads>: the next ones fail
    {"frames", 0, 1, Frames},          // frames start, and then frames: how many the display showed since, the longest time
                                       // from one to the next, and how long LVGL was busy with them, all in ms
    {"get", 1, 1, Get},                // get <setting>
    {"set", 2, 2, Set},                // set <setting> <value>
    {"events", 1, 1, Events},          // events on, or events off
    {"press", 1, 9, Bench_Press},      // press <ms down> [<ms up> <ms down> ...]: the BOOT button
#if FEATURE_SOUND
    {"play", 1, 2, Bench_Play},        // play test, broken (with clicks), nothing, or file <path on the SD card>
#endif
    {"listen", 2, 2, Bench_Listen},    // listen <ms> microphone, or listen <ms> wire: records the board's own microphone,
                                       // or what goes to the DAC of the speaker
    {"heard", 0, 1, Bench_Heard},      // How much it recorded. heard <first sample>: some of it, in hexadecimal digits
#if CONFIG_MIKA_WIFI
    {"wifi", 1, 3, Bench_Wifi},        // wifi scan, saved, join <name> <password>, rejoin, forget or find <name>
#endif
    {"file", 2, 4, Bench_File},        // file put <name> <offset> <hexadecimal bytes>, or file remove <name>. In /bench
    {"card", 0, 0, Bench_Card},        // How many files are on the SD card, and a checksum of them all
    {"secret", 0, 1, Bench_Secret},    // secret <text>: stores it as a setting and as user data. secret: is it there?
#if CONFIG_MIKA_COLOURS_EARNED
    {"unlock", 0, 0, Bench_Unlock},    // Unlocks the colours after the next restart. Deletes the messages
#endif
    {"clock", 0, 2, Bench_Clock},      // The time. clock set <seconds since 1970>: as by hand. clock forget: the clock chip
                                       // loses the time, as without power, but the device still has it until it restarts
    {"zone", 0, 1, Zone},              // The time zone. zone <name>: as chosen by hand. zone auto
#if CONFIG_MIKA_WEATHER
    {"weather", 0, 2, Weather},        // The weather. weather auto, weather city <name> to look for it, weather choose <number>
#endif
#if CONFIG_MIKA_CALENDAR
    {"calendar", 0, 2, Calendar},      // The calendar. calendar link <public link>, calendar remove
#endif
#if CONFIG_MIKA_TIMER
    {"timer", 1, 1, Timer},            // timer <seconds>: starts the timer. timer 0: cancels it
#endif
#if CONFIG_MIKA_SLEEP_TIMER
    {"sleep", 1, 1, Sleep},            // sleep <seconds>: starts a timer that stops the music. sleep song: after the song
#endif
#if CONFIG_MIKA_ALARMS
    {"alarm", 2, 2, Alarm_Command},    // alarm <hour> <minute>: rings once
#endif
#if CONFIG_MIKA_PHONE_SETUP
    {"setup", 0, 1, Setup},            // setup on, setup off, or setup: how it is, with the password
#endif
#if CONFIG_MIKA_UPLOAD
    {"upload", 0, 1, Upload},          // upload on, upload off, or upload: how it is, with the PIN and the address
#endif
#if CONFIG_MIKA_RADIO
    {"radio", 0, 0, Radio},            // What the radio does, and how many stations there are
#endif
    {"crash", 0, 0, Crash},
    {"leak", 0, 1, Leak},              // leak, or leak internal
    {"spin", 1, 1, Spin},              // spin <ms>: the watchdog complains after 5 seconds
};

static BenchAnswer Run(const std::string& line) {
    const BenchWords words = Bench_Words(line);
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
    const std::string answer = "\n" + requests.Handle(line, Run) + "\n";
    fflush(stdout);
    // As in Screenshot.cpp: printf takes 0.2 seconds for a long line
    for (size_t sent = 0; sent < answer.size();) {
        const int count = usb_serial_jtag_write_bytes(answer.data() + sent, answer.size() - sent > 1024 ? 1024 : answer.size() - sent,
                                                      pdMS_TO_TICKS(100));
        if (count <= 0) {
            return;  // Nobody reads it. The PC asks again
        }
        sent += (size_t)count;
    }
    usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(100));  // Before the next printf, which does not wait for it
}
#endif
