// Tests for web radio: the station list, when it tries again and gives up, and the service, with a pretend stream and a
// pretend audio service. See CMakeLists.txt for how to run them.
#include "AudioFile.h"
#include "AudioService.h"
#include "Events.h"
#include "Messages.h"
#include "RadioCommands.h"
#include "RadioLogic.h"
#include "RadioService.h"
#include "RadioStations.h"
#include "Services.h"
#include "Storage.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

using std::chrono::seconds;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the service needs ----

static std::mutex s_fake_mutex;  // Held while using the fakes below
static std::map<std::string, std::string> s_files;
static StorageLoadResult s_load_failure = STORAGE_LOADED;  // Or STORAGE_ERROR, to pretend that the storage is broken

static bool s_save_fails = false;

bool Storage_Save(const char* name, const std::string& contents) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    if (s_save_fails) {
        return false;
    }
    s_files[name] = contents;
    return true;
}

StorageLoadResult Storage_Load(const char* name, std::string* contents) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    if (s_load_failure != STORAGE_LOADED) {
        return s_load_failure;
    }
    auto found = s_files.find(name);
    if (found == s_files.end()) {
        return STORAGE_NO_FILE;
    }
    *contents = found->second;
    return STORAGE_LOADED;
}

class FakeSource final : public AudioSource {
    public:
        bool Start() override { return true; }
        void Stop() override {}
        uint32_t SampleRate() override { return 0; }
        size_t Read(int32_t*, size_t) override { return 0; }
        bool Finished() override { return false; }
};

static FakeSource s_stream_source;
static FakeSource s_music;
static const AudioSource* s_wanted = nullptr;
static size_t s_plays = 0;
static std::string s_url;
static StreamStatus s_stream = {};
static uint32_t s_chosen = 0;
static uint32_t s_largest_stack = 0;

AudioSource& AudioFile_Stream() { return s_stream_source; }

uint32_t AudioFile_ChooseStream(const char* url) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_url = url;
    return ++s_chosen;
}

StreamStatus AudioFile_StreamStatus() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return s_stream;
}

void Audio_Play(AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_wanted = &source;
    s_plays++;
}

bool Audio_IsCurrent(const AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return s_wanted == &source;
}

bool Audio_PlayAgain(AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    if (s_wanted != &source) {
        return false;
    }
    s_plays++;
    return true;
}

void Audio_StopIf(const AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    if (s_wanted == &source) {
        s_wanted = nullptr;
    }
}

bool Service_StartTask(const char*, void (*run)(), uint32_t stack_bytes, unsigned) {
    s_largest_stack = std::max(s_largest_stack, stack_bytes);
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ---- Helpers ----

static void Sleep(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

static bool Wait_For(const std::function<bool()>& done, int ms = 3000) {
    for (int waited = 0; waited < ms; waited += 10) {
        if (done()) {
            return true;
        }
        Sleep(10);
    }
    return done();
}

static void Set_Wifi(WifiState state, WifiFailure failure = WIFI_WRONG_PASSWORD) {
    Event event = {EVENT_WIFI, {}};
    event.wifi = {};
    event.wifi.state = state;
    event.wifi.failure = failure;
    Events_Publish(event);
}

// The pretend file task: opens what was chosen last
static void Open_Stream(StreamState state, uint32_t received, const char* station = "", const char* title = "") {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_stream = {s_chosen, state, received, station, title};
}

static std::string Url() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return s_url;
}

static uint32_t Attempts() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return s_chosen;
}

// ---- The station list ----

static void Test_Stations() {
    printf("The station list is read back as it was written\n");
    const std::vector<RadioStation> builtin = RadioStations_Builtin();
    CHECK(builtin.size() >= 3);
    CHECK(RadioStations_Parse(RadioStations_Format(builtin)) == builtin);

    const std::vector<RadioStation> read = RadioStations_Parse(
        "One\thttp://a/1\r\n"
        "\n"
        "No address\n"
        "\thttp://a/no-name\n"
        "Wrong\tftp://a/2\n"
        "Two\thttps://a/2");
    CHECK(read.size() == 2);
    CHECK((read.size() == 2 && read[0] == RadioStation{"One", "http://a/1"}));
    CHECK((read.size() == 2 && read[1] == RadioStation{"Two", "https://a/2"}));

    CHECK(RadioStations_Parse(std::string(LONGEST_STATION_NAME + 1, 'x') + "\thttp://a\n").empty());
    CHECK(RadioStations_Parse("x\thttp://" + std::string(LONGEST_STATION_URL, 'a')).empty());
    std::string many;
    for (size_t i = 0; i < MOST_RADIO_STATIONS + 5; i++) {
        many += "x\thttp://a\n";
    }
    CHECK(RadioStations_Parse(many).size() == MOST_RADIO_STATIONS);

    printf("Only what can be read back, and shown, can be saved\n");
    for (const RadioStation& station : builtin) {
        CHECK(RadioStations_Problem(station) == nullptr);
    }
    CHECK(RadioStations_Problem({"Ünïcode 漢字 <b>&\"", "http://a/ü?b=c&d#e"}) == nullptr);
    CHECK(RadioStations_Problem({std::string(LONGEST_STATION_NAME, 'x'), "https://a"}) == nullptr);
    CHECK(RadioStations_Problem({"x", "http://" + std::string(LONGEST_STATION_URL - 7, 'a')}) == nullptr);
    for (const std::string& name : {std::string(), std::string("   "), std::string("a\tb"), std::string("a\nb"),
                                    std::string("a\0b", 3), std::string("a\x7f"), std::string("\xff"),
                                    std::string(LONGEST_STATION_NAME + 1, 'x')}) {
        CHECK(RadioStations_Problem({name, "http://a"}) != nullptr);
    }
    for (const std::string& url :
         {std::string(), std::string("a"), std::string("ftp://a"), std::string("javascript:alert(1)"),
          std::string("http://"), std::string("https://"), std::string("http:///a"), std::string("http://?a"), std::string("HTTP://a"),
          std::string(" http://a"), std::string("http://a b"), std::string("http://a\r\nHost: b"),
          std::string("http://a\tb"), std::string("http://\xc0\xaf"),
          "http://" + std::string(LONGEST_STATION_URL - 6, 'a')}) {
        CHECK(RadioStations_Problem({"x", url}) != nullptr);
    }
}

// ---- When to try again, with a pretend clock ----

struct Clocked {
    RadioLogic logic;
    RadioLogic::Time now = RadioLogic::Time() + seconds(1000);
    RadioLogic::Input input = {true, true, false, 0};

    RadioLogic::Action Pass(seconds time) {
        now += time;
        return logic.Update(input, now);
    }

    // Until it does something other than waiting. Returns the seconds that passed
    int Wait(RadioLogic::Action* action) {
        for (int passed = 1; passed <= 300; passed++) {
            *action = Pass(seconds(1));
            if (*action != RadioLogic::NOTHING) {
                return passed;
            }
        }
        return -1;
    }
};

static void Test_Gives_Up() {
    printf("A station that does not work is tried a few times, with pauses, and then given up\n");
    Clocked c;
    c.logic.Start(true, c.now);
    c.input.ended = true;
    CHECK(c.logic.State() == RADIO_CONNECTING);
    for (const seconds delay : RadioLogic::RETRY_DELAYS) {
        CHECK(c.Pass(seconds(0)) == RadioLogic::NOTHING);  // It failed
        CHECK(c.Pass(delay - seconds(1)) == RadioLogic::NOTHING);
        CHECK(c.Pass(seconds(1)) == RadioLogic::CONNECT);
        CHECK(c.logic.State() == RADIO_CONNECTING);
    }
    CHECK(c.Pass(seconds(0)) == RadioLogic::GIVE_UP);
    CHECK(c.logic.State() == RADIO_FAILED);
    CHECK(c.logic.Failure() == RADIO_UNAVAILABLE);
    CHECK(c.Pass(seconds(100)) == RadioLogic::NOTHING);
}

static void Test_No_Answer() {
    printf("A connection that never gives sound counts as failed, also if it does not even start\n");
    for (const bool opened : {true, false}) {
        Clocked c;
        c.input.opened = opened;
        c.logic.Start(true, c.now);
        CHECK(c.Pass(RadioLogic::ATTEMPT_TIME - seconds(1)) == RadioLogic::NOTHING);
        CHECK(c.Pass(seconds(1)) == RadioLogic::NOTHING);
        CHECK(c.Pass(RadioLogic::RETRY_DELAYS[0]) == RadioLogic::CONNECT);
    }
    // What the one before received does not count
    Clocked c;
    c.input = {true, false, true, 5000};
    c.logic.Start(true, c.now);
    CHECK(c.Pass(seconds(1)) == RadioLogic::NOTHING);
    CHECK(c.logic.State() == RADIO_CONNECTING);
}

static void Test_Dropout() {
    printf("After a dropout it connects again, and after playing for a while the tries count anew\n");
    Clocked c;
    c.logic.Start(true, c.now);
    for (int dropout = 0; dropout < 10; dropout++) {
        for (int second = 0; second <= RadioLogic::STEADY_TIME.count(); second++) {
            c.input.received += 100;
            CHECK(c.Pass(seconds(1)) == RadioLogic::NOTHING);
        }
        CHECK(c.logic.State() == RADIO_PLAYING);
        RadioLogic::Action action;
        // Sound stops arriving, but the connection does not end
        CHECK(c.Wait(&action) == RadioLogic::STALL_TIME.count() + RadioLogic::RETRY_DELAYS[0].count());
        CHECK(action == RadioLogic::CONNECT);
        c.input.received = 0;
    }
    c.input.received = 100;
    c.Pass(seconds(1));
    c.input.ended = true;  // The server closes the connection
    CHECK(c.Pass(seconds(1)) == RadioLogic::NOTHING);
    CHECK(c.logic.State() == RADIO_CONNECTING);
    CHECK(c.Pass(seconds(3)) == RadioLogic::CONNECT);
}

static void Test_Gets_Going_By_Itself() {
    printf("A connection that gets going again during the pause is kept\n");
    Clocked c;
    c.logic.Start(true, c.now);
    c.input.received = 100;
    c.Pass(seconds(1));
    CHECK(c.Pass(RadioLogic::STALL_TIME) == RadioLogic::NOTHING);
    CHECK(c.logic.State() == RADIO_CONNECTING);
    c.input.received = 200;
    CHECK(c.Pass(seconds(0)) == RadioLogic::NOTHING);
    CHECK(c.logic.State() == RADIO_PLAYING);
}

static void Test_Short_Drops_Give_Up() {
    printf("A station that keeps dropping soon after it starts is given up\n");
    Clocked c;
    c.logic.Start(true, c.now);
    RadioLogic::Action action = RadioLogic::NOTHING;
    int connects = 0;
    while (action != RadioLogic::GIVE_UP && connects < 20) {
        c.input = {true, true, false, 100};
        c.Pass(seconds(1));
        c.input.ended = true;
        CHECK(c.Wait(&action) > 0);
        connects += action == RadioLogic::CONNECT ? 1 : 0;
    }
    CHECK(connects == static_cast<int>(std::size(RadioLogic::RETRY_DELAYS)));
}

static void Test_Wifi() {
    printf("Without Wi-Fi it waits, and goes on when it is back\n");
    Clocked c;
    c.logic.Start(true, c.now);
    c.input.received = 100;
    c.Pass(seconds(1));
    c.input.wifi = false;
    CHECK(c.Pass(seconds(1)) == RadioLogic::NOTHING);
    CHECK(c.logic.State() == RADIO_CONNECTING);
    CHECK(c.Pass(RadioLogic::WIFI_LOST_TIME - seconds(1)) == RadioLogic::NOTHING);
    c.input.wifi = true;
    CHECK(c.Pass(seconds(0)) == RadioLogic::CONNECT);

    printf("But not for ever, and less long if it never played\n");
    c.input = {false, true, false, 0};
    c.Pass(seconds(0));
    CHECK(c.Pass(RadioLogic::WIFI_LOST_TIME) == RadioLogic::GIVE_UP);
    CHECK(c.logic.Failure() == RADIO_NO_WIFI);

    Clocked never;
    never.input.wifi = false;
    never.logic.Start(false, never.now);
    CHECK(never.logic.State() == RADIO_CONNECTING);
    CHECK(never.Pass(RadioLogic::WIFI_AT_START_TIME - seconds(1)) == RadioLogic::NOTHING);
    CHECK(never.Pass(seconds(1)) == RadioLogic::GIVE_UP);
    CHECK(never.logic.Failure() == RADIO_NO_WIFI);

    Clocked stopped;
    stopped.logic.Start(false, stopped.now);
    stopped.logic.Stop();
    CHECK(stopped.Pass(seconds(100)) == RadioLogic::NOTHING);
    CHECK(stopped.logic.State() == RADIO_STOPPED);
}

// ---- The service, in real time ----

static void Test_Service_Start() {
    printf("A new device saves the built-in stations\n");
    Radio_Play(0);  // Before it is ready
    Radio_Next();
    Radio_Stop();
    CHECK(s_plays == 0);

    CHECK(Radio_Start());
    CHECK(Wait_For([] { return !Radio_Stations().empty(); }));
    CHECK(Radio_Stations() == RadioStations_Builtin());
    std::vector<RadioStation> each;
    Radio_EachStation([&each](const RadioStation& station) { each.push_back(station); });
    CHECK(each == RadioStations_Builtin());
    CHECK(s_largest_stack >= 8192);  // Saving needs it, see Storage.h
    CHECK(s_files["radio.txt"] == RadioStations_Format(RadioStations_Builtin()));
    CHECK(Radio_Status().state == RADIO_STOPPED);
}

static void Test_Service_Stations() {
    printf("Playing, and the next and previous station\n");
    const std::vector<RadioStation> stations = Radio_Stations();
    const size_t count = stations.size();
    Set_Wifi(WIFI_CONNECTED);

    Radio_Play(count);  // There is no such station
    CHECK(s_plays == 0);
    Radio_Play(0);
    CHECK(Audio_IsCurrent(s_stream_source));
    CHECK(Url() == stations[0].url);
    CHECK(Radio_Status().state == RADIO_CONNECTING);
    CHECK(Radio_Status().name == stations[0].name);

    Radio_Previous();
    CHECK(Radio_Status().station == count - 1);
    CHECK(Url() == stations[count - 1].url);
    Radio_Next();
    CHECK(Radio_Status().station == 0);
    Radio_Next();
    CHECK(Radio_Status().station == 1);
    CHECK(Url() == stations[1].url);
}

static void Test_Service_Reports() {
    printf("It reports the station's own name and the song, when they are sent\n");
    static EventInbox inbox("test", {EVENT_RADIO});
    Radio_Play(2);
    Event event;
    CHECK(inbox.Receive(&event, 0));
    CHECK(event.radio.state == RADIO_CONNECTING && event.radio.station == 2);

    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_PLAYING; }));
    CHECK(Radio_Status().sent_name.empty() && Radio_Status().title.empty());
    CHECK(inbox.Receive(&event, 1000));
    CHECK(event.radio.state == RADIO_PLAYING);

    Open_Stream(STREAM_OPEN, 200, "The Station", "Artist - Song");
    CHECK(inbox.Receive(&event, 1000));
    CHECK(Radio_Status().sent_name == "The Station");
    CHECK(Radio_Status().title == "Artist - Song");
    Open_Stream(STREAM_OPEN, 300, "The Station", "Artist - Next song");
    CHECK(inbox.Receive(&event, 1000));
    CHECK(Radio_Status().title == "Artist - Next song");

    Radio_Next();  // What the last station sent is not shown for this one, also before the new one is open
    Sleep(500);
    CHECK(Radio_Status().sent_name.empty() && Radio_Status().title.empty());
}

static void Test_Service_Reconnect() {
    printf("A stream that ends is connected again, to the same station\n");
    Radio_Play(1);
    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_PLAYING; }));
    const uint32_t before = Attempts();
    const size_t plays = s_plays;
    Open_Stream(STREAM_ENDED, 100);
    CHECK(Wait_For([before] { return Attempts() == before + 1; }));
    CHECK(Wait_For([plays] { return s_plays == plays + 1; }));
    CHECK(Url() == Radio_Stations()[1].url);
    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_PLAYING; }));
}

static void Test_Service_Wifi() {
    printf("After Wi-Fi was lost it connects again, and without Wi-Fi it uses no network\n");
    Radio_Play(0);
    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_PLAYING; }));
    Set_Wifi(WIFI_DISCONNECTED);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_CONNECTING; }));
    CHECK(Audio_IsCurrent(s_stream_source));  // What is buffered goes on playing
    const uint32_t before = Attempts();
    Set_Wifi(WIFI_CONNECTED);
    CHECK(Wait_For([before] { return Attempts() == before + 1; }));
    CHECK(Url() == Radio_Stations()[0].url);

    Set_Wifi(WIFI_DISCONNECTED);
    Radio_Play(1);
    CHECK(Url().empty());
    CHECK(Audio_IsCurrent(s_stream_source));  // Music stops all the same
    Set_Wifi(WIFI_FAILED, WIFI_NO_INTERNET);  // Joined, so it may work
    CHECK(Wait_For([] { return Url() == Radio_Stations()[1].url; }));
    Set_Wifi(WIFI_CONNECTED);
}

static void Test_Service_Stops() {
    printf("Playing something else stops the radio, which then leaves it alone\n");
    Radio_Play(0);
    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_PLAYING; }));
    Audio_Play(s_music);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_STOPPED; }));
    const uint32_t before = Attempts();
    Open_Stream(STREAM_ENDED, 100);
    Sleep(1500);  // Longer than the first pause before trying again
    CHECK(Attempts() == before);
    CHECK(Audio_IsCurrent(s_music));
    Radio_Stop();
    CHECK(Audio_IsCurrent(s_music));  // It only stops itself

    Radio_Play(0);
    CHECK(Audio_IsCurrent(s_stream_source));
    Radio_Stop();
    CHECK(!Audio_IsCurrent(s_stream_source));
    CHECK(Radio_Status().state == RADIO_STOPPED);
}

static void Test_Service_Gives_Up() {
    printf("It gives up with a message\n");
    Message message;
    while (Messages_Next(&message)) {
        Messages_Closed(message.number, false);
    }
    Set_Wifi(WIFI_CONNECTED);
    Radio_Play(0);
    CHECK(Wait_For(
        [] {
            Open_Stream(STREAM_ENDED, 0);
            return Radio_Status().state == RADIO_FAILED;
        },
        30000));
    CHECK(Radio_Status().failure == RADIO_UNAVAILABLE);
    CHECK(!Audio_IsCurrent(s_stream_source));
    CHECK(Messages_Next(&message));
    CHECK(std::string(message.title) == "Radio stopped");
    CHECK(std::string(message.text).find(Radio_Stations()[0].name) != std::string::npos);
}

// The number of the test, which plays or fails
static uint32_t Tested(const std::string& url, bool plays) {
    const uint32_t test = Radio_Test(url);
    Open_Stream(plays ? STREAM_OPEN : STREAM_ENDED, plays ? 100 : 0);
    CHECK(Wait_For([test] { return Radio_TestResult(test) != RADIO_TEST_RUNNING; }));
    return test;
}

static const AudioSource* Wanted() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return s_wanted;
}

static void Test_Service_Tests_An_Address() {
    printf("An address is tested by playing it, without letting it be heard\n");
    Set_Wifi(WIFI_CONNECTED);
    Radio_Stop();
    uint32_t test = Radio_Test("http://new/1");
    CHECK(Url() == "http://new/1");
    CHECK(Wanted() != nullptr && Wanted() != &s_stream_source);
    AudioSource* const silent = const_cast<AudioSource*>(Wanted());
    int32_t samples[2] = {};
    CHECK(silent->SampleRate() == 0 && silent->Read(samples, 1) == 0);
    Sleep(500);
    CHECK(Radio_TestResult(test) == RADIO_TEST_RUNNING);  // Connecting. What the last stream received does not count
    Open_Stream(STREAM_OPEN, 0);
    Sleep(500);
    CHECK(Radio_TestResult(test) == RADIO_TEST_RUNNING);  // Connected, but no sound yet
    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([test] { return Radio_TestResult(test) == RADIO_TEST_PLAYS; }));
    CHECK(Wanted() == nullptr);
    CHECK(Radio_Status().state == RADIO_STOPPED);  // Nothing played before, so nothing does after

    test = Tested("http://new/bad", false);
    CHECK(Radio_TestResult(test) == RADIO_TEST_NO_SOUND);
    CHECK(Wanted() == nullptr);
    CHECK(Radio_TestResult(test - 1) == RADIO_TEST_INTERRUPTED);  // Only the last test is known

    test = Radio_Test("http://new/2");
    Audio_Play(s_music);
    CHECK(Wait_For([test] { return Radio_TestResult(test) == RADIO_TEST_INTERRUPTED; }));
    CHECK(Wanted() == &s_music);
    Set_Wifi(WIFI_DISCONNECTED);
    test = Radio_Test("http://new/3");
    CHECK(Radio_TestResult(test) == RADIO_TEST_NO_WIFI);
    CHECK(Wanted() == &s_music);  // Nothing is stopped for a test that cannot be done
    Set_Wifi(WIFI_CONNECTED);

    printf("An address that never gives sound is given up\n");
    test = Radio_Test("http://silent/");
    CHECK(Wait_For([test] { return Radio_TestResult(test) == RADIO_TEST_NO_SOUND; }, 25000));
}

static void Test_Service_Resumes() {
    printf("A station that played goes on after the tests\n");
    Radio_Play(1);
    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_PLAYING; }));
    Tested("http://new/bad", false);
    Tested("http://new/bad", false);  // Right after another one
    CHECK(Radio_Status().state == RADIO_STOPPED && Wanted() != &s_stream_source);
    CHECK(Wait_For([] { return Wanted() == &s_stream_source; }, 6000));
    CHECK(Url() == Radio_Stations()[1].url && Radio_Status().station == 1);

    printf("Unless something else was played, or the radio was used meanwhile\n");
    Tested("http://new/bad", false);
    Audio_Play(s_music);
    Sleep(3500);
    CHECK(Wanted() == &s_music);
    Radio_Play(0);
    Tested("http://new/bad", false);
    Radio_Stop();
    Sleep(3500);
    CHECK(Wanted() == nullptr && Radio_Status().state == RADIO_STOPPED);
    Radio_Play(0);
    const uint32_t test = Radio_Test("http://new/4");
    Radio_Play(2);
    CHECK(Radio_TestResult(test) == RADIO_TEST_INTERRUPTED);
    CHECK(Wanted() == &s_stream_source && Url() == Radio_Stations()[2].url);
    Radio_Stop();
}

static void Test_Service_Changes_The_List() {
    printf("A changed list is saved, and on the device at once\n");
    static EventInbox inbox("list", {EVENT_RADIO});
    Set_Wifi(WIFI_CONNECTED);
    const std::vector<RadioStation> builtin = RadioStations_Builtin();
    const RadioStation a = builtin[0], b = builtin[1], c = builtin[2];
    const RadioStation added = {"Added", "http://added/"};
    Event event;

    CHECK(Radio_SaveStations({a, added}) == RADIO_SAVE_UNTESTED);
    Tested(added.url, false);
    CHECK(Radio_SaveStations({a, added}) == RADIO_SAVE_UNTESTED);  // It did not play
    Tested(added.url, true);
    CHECK(Radio_SaveStations({a, {"", added.url}}) == RADIO_SAVE_INVALID);
    CHECK(Radio_SaveStations({a, {"x", "ftp://x"}}) == RADIO_SAVE_INVALID);
    CHECK(Radio_SaveStations(std::vector<RadioStation>(MOST_RADIO_STATIONS + 1, a)) == RADIO_SAVE_INVALID);
    s_save_fails = true;
    CHECK(Radio_SaveStations({a, added}) == RADIO_SAVE_FAILED);
    s_save_fails = false;
    CHECK(Radio_Stations() == builtin);
    while (inbox.Receive(&event, 0)) {
    }
    CHECK(Radio_SaveStations({a, b, c, added}) == RADIO_SAVED);
    CHECK((Radio_Stations() == std::vector<RadioStation>{a, b, c, added}));
    CHECK(s_files["radio.txt"] == RadioStations_Format({a, b, c, added}));
    CHECK(inbox.Receive(&event, 0));

    printf("The station that plays stays chosen wherever it moves, and by its new name\n");
    Radio_Play(1);
    Open_Stream(STREAM_OPEN, 100);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_PLAYING; }));
    uint32_t attempts = Attempts();
    CHECK(Radio_SaveStations({c, a, {"Renamed", b.url}}) == RADIO_SAVED);
    CHECK(Radio_Status().station == 2 && Radio_Status().name == "Renamed");
    CHECK(Radio_Status().state == RADIO_PLAYING && Attempts() == attempts);  // It goes on
    Radio_Next();
    CHECK(Radio_Status().station == 0 && Url() == c.url);

    printf("With a new address it connects again, and when removed it stops\n");
    Tested("http://new/5", true);
    CHECK(Wait_For([] { return Wanted() == &s_stream_source; }, 6000));
    CHECK(Radio_SaveStations({{c.name, "http://new/5"}, a, {"Renamed", b.url}}) == RADIO_SAVED);
    CHECK(Radio_Status().station == 0 && Url() == "http://new/5");
    CHECK(Wanted() == &s_stream_source);
    CHECK(Radio_SaveStations({a, {"Renamed", b.url}}) == RADIO_SAVED);
    CHECK(Radio_Status().state == RADIO_STOPPED && Radio_Status().station == 0 && Radio_Status().name == a.name);
    CHECK(Wanted() == nullptr);

    printf("A station whose address is changed while it waits to go on does so with the new one\n");
    Radio_Play(0);
    Tested("http://new/6", true);
    CHECK(Radio_SaveStations({{a.name, "http://new/6"}, {"Renamed", b.url}}) == RADIO_SAVED);
    CHECK(Wait_For([] { return Wanted() == &s_stream_source; }, 6000));
    CHECK(Url() == "http://new/6");

    printf("Changing both the name and the address of the station that plays is not removing it\n");
    Tested("http://new/7", true);
    CHECK(Wait_For([] { return Wanted() == &s_stream_source; }, 6000));  // The radio plays the old one again
    CHECK(Radio_SaveStations({{"Other", "http://new/7"}, {"Renamed", b.url}}) == RADIO_SAVED);
    CHECK(Radio_Status().station == 0 && Radio_Status().name == "Other" && Url() == "http://new/7");
    CHECK(Radio_Status().state == RADIO_CONNECTING && Wanted() == &s_stream_source);
    // The same as the upload page does it: the test stops the radio, and it goes on after the list was saved
    Tested("http://new/8", true);
    CHECK(Radio_SaveStations({{"Another", "http://new/8"}, {"Renamed", b.url}}) == RADIO_SAVED);
    CHECK(Wait_For([] { return Wanted() == &s_stream_source; }, 6000));
    CHECK(Radio_Status().name == "Another" && Url() == "http://new/8");

    printf("Removing the station that plays stops it, also if another has the same name\n");
    Tested(a.url, true);
    CHECK(Radio_SaveStations({{"Same", a.url}, {"Same", b.url}}) == RADIO_SAVED);
    Radio_Play(0);
    CHECK(Url() == a.url);
    attempts = Attempts();
    CHECK(Radio_SaveStations({{"Same", b.url}}) == RADIO_SAVED);
    CHECK(Radio_Status().state == RADIO_STOPPED && Wanted() == nullptr && Attempts() == attempts);

    printf("One station can be removed without waiting\n");
    static EventInbox messages("messages", {EVENT_MESSAGE});
    CHECK(Radio_SaveStations({a, {"Same", b.url}}) == RADIO_SAVED);
    Radio_Play(1);
    while (inbox.Receive(&event, 0)) {
    }
    Radio_RemoveStation({"Same", a.url});  // There is no such station
    Radio_RemoveStation(a);
    CHECK(Wait_For([] { return Radio_Stations().size() == 1; }));
    CHECK((Radio_Stations() == std::vector<RadioStation>{{"Same", b.url}}) && inbox.Receive(&event, 1000));
    CHECK(s_files["radio.txt"] == RadioStations_Format({{"Same", b.url}}));
    CHECK(Radio_Status().state == RADIO_CONNECTING && Radio_Status().station == 0);  // Another one plays on
    CHECK(!messages.Receive(&event, 0));

    s_save_fails = true;
    Radio_RemoveStation({"Same", b.url});
    CHECK(messages.Receive(&event, 3000));  // The user is told
    Message message;
    CHECK(Messages_Next(&message) && std::string(message.title) == "Not removed" && !message.question);
    Messages_Closed(message.number, false);
    CHECK(Radio_Stations().size() == 1 && Radio_Status().state == RADIO_CONNECTING);
    s_save_fails = false;
    Radio_RemoveStation({"Same", b.url});
    CHECK(Wait_For([] { return Radio_Stations().empty(); }));
    CHECK(Radio_Status().state == RADIO_STOPPED && Wanted() == nullptr);
    CHECK(Radio_SaveStations({a}) == RADIO_SAVED);

    printf("All can be removed\n");
    CHECK(Radio_SaveStations({}) == RADIO_SAVED);
    CHECK(Radio_Stations().empty() && s_files["radio.txt"].empty() && Wanted() == nullptr);
    Radio_Next();
    Radio_Previous();
    Radio_Play(0);
    Radio_Stop();
    CHECK(Wanted() == nullptr && Radio_Status().name.empty());
}

// A list from which every station was removed stays empty after a restart
static void Test_Empty_List() {
    printf("An empty list stays empty\n");
    s_files["radio.txt"] = "";
    CHECK(Radio_Start());
    Sleep(300);
    CHECK(Radio_Stations().empty());
    CHECK(Radio_SaveStations({}) == RADIO_SAVED);
}

static void Test_Broken_Storage() {
    printf("A list that could not be read is not written over\n");
    s_load_failure = STORAGE_ERROR;
    CHECK(Radio_Start());
    CHECK(Wait_For([] { return !Radio_Stations().empty(); }));
    CHECK(Radio_SaveStations({}) == RADIO_SAVE_FAILED);
    CHECK(s_files.empty());
}

#if !CONFIG_MIKA_MUSIC
// With a player, the player does this, see player_tests.cpp
static void Test_Button() {
    printf("Without music, two presses of the button stop and start the radio\n");
    Radio_Play(1);
    Event event = {EVENT_BUTTON, {}};
    event.button = {BUTTON_BOOT, PRESS_SINGLE};
    Events_Publish(event);
    event.button = {BUTTON_BOOT, PRESS_DOUBLE, true};  // Only ends what rings
    Events_Publish(event);
    Sleep(500);
    CHECK(Radio_Status().state == RADIO_CONNECTING);
    event.button = {BUTTON_BOOT, PRESS_DOUBLE};
    Events_Publish(event);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_STOPPED; }));
    Events_Publish(event);
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_CONNECTING; }));
    CHECK(Radio_Status().station == 1);
    Radio_Stop();
}
#endif

static void Test_Commands() {
    printf("The developer commands\n");
    CHECK(!RadioCommands_Handle("wifi scan"));
    CHECK(!RadioCommands_Handle("radios"));
    CHECK(RadioCommands_Handle("radio"));
    CHECK(RadioCommands_Handle("radio list"));
    CHECK(RadioCommands_Handle("radio play 3"));
    CHECK(Radio_Status().station == 2);
    CHECK(RadioCommands_Handle("radio play 0"));
    CHECK(RadioCommands_Handle("radio play 99"));
    CHECK(RadioCommands_Handle("radio play x"));
    CHECK(Radio_Status().station == 2);
    CHECK(RadioCommands_Handle("radio next"));
    CHECK(Radio_Status().station == 3);
    CHECK(RadioCommands_Handle("radio previous"));
    CHECK(Radio_Status().station == 2);
    CHECK(RadioCommands_Handle("radio status"));
    CHECK(RadioCommands_Handle("radio stop"));
    CHECK(Radio_Status().state == RADIO_STOPPED);
}

int main(int argc, char** argv) {
    g_started = true;
    if (argc > 1) {  // Each needs a start of its own
        std::string(argv[1]) == "empty_list" ? Test_Empty_List() : Test_Broken_Storage();
        printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
        fflush(stdout);
        std::_Exit(s_failures == 0 ? 0 : 1);
    }
    Test_Stations();
    Test_Gives_Up();
    Test_No_Answer();
    Test_Dropout();
    Test_Gets_Going_By_Itself();
    Test_Short_Drops_Give_Up();
    Test_Wifi();
    Test_Service_Start();
    Test_Service_Stations();
    Test_Service_Reports();
    Test_Service_Reconnect();
    Test_Service_Wifi();
    Test_Service_Stops();
    Test_Service_Gives_Up();
    Test_Commands();
#if !CONFIG_MIKA_MUSIC
    Test_Button();
#endif
    Test_Service_Tests_An_Address();
    Test_Service_Resumes();
    Test_Service_Changes_The_List();  // Last, because it changes the list
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's task never ends
}
