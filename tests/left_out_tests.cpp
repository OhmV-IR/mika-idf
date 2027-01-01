// Tests for firmware that leaves features out, see docs/configuration.md. This one has no music and no to-do list: what the
// upload page offers, which messages the device leaves, and the home screen, which then is the radio. See CMakeLists.txt for
// how to run them. What happens with everything off is tested by building it, and by tools/ui_check/sim/features.c.
#include "CoverService.h"
#include "Events.h"
#include "Mailbox.h"
#include "NowPlaying.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "UploadApi.h"
#include "ui.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if CONFIG_MIKA_MUSIC || CONFIG_MIKA_TODO || CONFIG_MIKA_COVERS || CONFIG_MIKA_COLOURS_EARNED || !CONFIG_MIKA_RADIO
#error "Left-out features stay on, see mika_config_header in main/features.cmake"
#endif

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The upload page. fakes/ has the stations and the calendar ----

namespace {
struct Body final : WebSource {
    std::string text;
    size_t taken = 0;

    int Read(uint8_t* data, size_t length) override {
        const size_t count = std::min(length, text.size() - taken);
        memcpy(data, text.data() + taken, count);
        taken += count;
        return static_cast<int>(count);
    }
};

struct Watcher final : UploadWatcher {
    void Used() override {}
    void Receiving(std::string_view, uint64_t, uint64_t) override {}
    void Received(bool) override {}
    void Changed() override { CHECK(!"there is no card"); }
};
}  // namespace

static WebReply Post(const char* path, const std::string& text = "", const char* pin = "123456") {
    Body body;
    body.text = text;
    return UploadApi_Handle({path, pin, text.size(), &body});
}

static void The_upload_page_offers_what_there_is() {
    printf("The upload page has the stations and the calendar, and no files\n");
    static Watcher watcher;
    UploadApi_Start("123456", &watcher);
    CHECK(Post("/api/parts", "", "000000").status == 401);
    const WebReply parts = Post("/api/parts");
    CHECK(parts.status == 200 && parts.body == "{\"music\":false,\"radio\":true,\"calendar\":true}");
    CHECK(Post("/api/stations").body.find("http://one/") != PsramString::npos);
    CHECK(Post("/api/calendar").status == 200);
    for (const char* path : {"/api/list", "/api/mkdir", "/api/rename", "/api/delete", "/api/check", "/api/upload"}) {
        CHECK(Post(path, "/\n").status >= 400);
    }
    CHECK(Post("/api/list", "/\n").status == 404);
}

// ---- The messages that the device leaves ----

static void Messages_say_nothing_of_what_is_gone() {
    printf("Bedtime still comes, and seven days no longer unlock the colours\n");
    using namespace std::chrono;
    Mailbox mailbox;
    const Mailbox::LocalTime evening = sys_days(2027y / 1 / 1) + 20h + 29min;
    CHECK(!mailbox.Update(evening, {}, true, 20 * 60 + 30));
    CHECK(mailbox.Update(evening + 1min, {}, true, 20 * 60 + 30));
    CHECK(mailbox.Mails().size() == 1 && mailbox.Mails()[0].kind == MailKind::BEDTIME);
    // From older firmware, which had all features
    CHECK(mailbox.Parse("mailbox 1\nunlocked\nmail read seven\n"));
    CHECK(Mailbox_Text(mailbox.Mails()[0], false).find("colour") == std::string::npos);
    CHECK(mailbox.Format() == "mailbox 1\nunlocked\nmail read seven\n");  // Kept for a build that has them again
}

// ---- The home screen ----

static RadioStatus s_radio = {RADIO_STOPPED, RadioFailure(), 2, "Two", "", ""};
static std::vector<std::string> s_asked;

RadioStatus Radio_Status() { return s_radio; }
void Radio_Play(size_t station) { s_asked.push_back("play " + std::to_string(station)); }
void Radio_Next() { s_asked.push_back("next"); }
void Radio_Previous() { s_asked.push_back("previous"); }
void Radio_Stop() { s_asked.push_back("stop"); }

const ui_screen_t ui_NowPlayingScreen = {"NowPlayingScreen"};
static ui_radio_state_t s_shown;
static std::string s_station;
static int s_sets = 0;
bool ui_is_open(const ui_screen_t*) { return true; }
void ui_NowPlayingScreen_set_radio(const ui_radio_t* radio) {
    s_shown = radio->state;
    s_station = radio->station;
    s_sets++;
}

static std::string Asked() {
    std::string all;
    for (const std::string& one : s_asked) {
        all += one + ";";
    }
    s_asked.clear();
    return all;
}

static void Home_is_the_radio() {
    printf("The home screen shows the radio, also before it has played\n");
    NowPlaying_Show();
    CHECK(s_sets == 1 && s_shown == UI_RADIO_STOPPED && s_station == "Two");
    ui_event_play_pause();
    ui_event_next();
    ui_event_previous();
    CHECK(Asked() == "play 2;next;previous;");
    s_radio.state = RADIO_PLAYING;
    NowPlaying_Show();
    CHECK(s_shown == UI_RADIO_LIVE);
    ui_event_play_pause();
    Player_ToggleAll();
    Player_PauseAll();
    CHECK(Asked() == "stop;stop;stop;");
    s_radio.state = RADIO_FAILED;
    Player_ToggleAll();
    CHECK(Asked() == "play 2;");
    CHECK(Player_Status().state == PLAYER_STOPPED && !Player_StopsAfterSong());

    CoverPtr cover = std::make_shared<Cover>();
    CHECK(Cover_OfSong(1, COVER_SMALL, &cover) == COVER_NONE && !cover);
}

int main() {
    g_started = true;
    The_upload_page_offers_what_there_is();
    Messages_say_nothing_of_what_is_gone();
    Home_is_the_radio();
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
