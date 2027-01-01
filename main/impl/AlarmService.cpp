#include "AlarmService.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>

#include "AlarmSound.h"
#include "AudioFile.h"
#include "AudioService.h"
#include "ClockService.h"
#include "DisplayService.h"
#include "Messages.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "Services.h"
#include "Settings.h"
#include "Storage.h"

using std::chrono::steady_clock;

static constexpr uint32_t TICK_MS = 200;  // How late it can ring

static EventInbox s_inbox("Alarms", {EVENT_ALARM_WORK, EVENT_LOW_BATTERY});

// Held while using what is below
static std::mutex s_mutex;
static AlarmLogic s_logic(Clock_ToLocal);
#if CONFIG_MIKA_ALARMS
static bool s_loaded = false;
#endif

// ---- Everything from here on is only used by the alarm task ----

static AlarmSound s_sound;

// What to start again after the ringing: what it interrupted last
static bool s_resume_music = false;
static std::optional<size_t> s_resume_radio;
static bool s_from_headphones = false;  // It played on them

// While set, the sleep timer has stopped the music, which is still falling silent. At this time it has
static std::optional<steady_clock::time_point> s_silent_at;
#if CONFIG_MIKA_SLEEP_TIMER
static constexpr std::chrono::seconds SILENT_WITHIN(2);        // Then the user must have started it again
static constexpr std::chrono::milliseconds SILENT_AFTER(100);  // From when the player and the radio say that they stopped
#endif

static std::optional<time_t> Time_Of_Day() {
    time_t utc = 0;
    return Clock_Now(&utc) ? std::optional<time_t>(utc) : std::nullopt;
}

#if CONFIG_MIKA_ALARMS
static constexpr char ALARMS_FILE[] = "alarms.txt";
static std::string s_saved;        // What the storage has
static bool s_cannot_save = false;  // It could not be read, so it is not written over

static void Load() {
    std::string contents;
    const StorageLoadResult result = Storage_Load(ALARMS_FILE, &contents);
    std::lock_guard<std::mutex> lock(s_mutex);
    if (result == STORAGE_LOADED) {
        s_logic.Load(contents);
    }
    s_saved = s_logic.Format();
    s_cannot_save = result == STORAGE_ERROR;
    s_loaded = true;
}

static void Save(const std::string& alarms) {
    if (alarms == s_saved) {
        return;
    }
    s_saved = alarms;  // Also if it fails, so that the message only comes back with the next change
    if (s_cannot_save || !Storage_Save(ALARMS_FILE, alarms)) {
        Message_Show("Alarms not saved", "They may be lost when the device restarts.");
    }
}

static void Report_Missed(const std::vector<Alarm>& missed) {
    if (missed.empty()) {
        return;
    }
    std::string times;
    for (const Alarm& alarm : missed) {
        times += (times.empty() ? "" : ", ") + Alarm_TimeText(alarm.hour, alarm.minute);
    }
    printf("Alarms: missed %s\n", times.c_str());
    if (missed.size() == 1) {
        Message_Show("Missed alarm", ("The " + times + " alarm did not ring.").c_str());
    } else {
        Message_Show("Missed alarms", ("These did not ring: " + times + ".").c_str());
    }
}
#endif

static bool Is_On(const RadioStatus& radio) {
    return radio.state == RADIO_CONNECTING || radio.state == RADIO_PLAYING;
}

// Music and radio make way for the ringing, also if they are started while it rings
static void Pause_Music() {
    const bool stays_off = s_silent_at.has_value();  // The sleep timer has just stopped it
    s_from_headphones = s_from_headphones || Audio_HasHeadphones();
    if (Player_Status().state == PLAYER_PLAYING) {
        Player_Pause();
        s_resume_music = !stays_off;
        s_resume_radio.reset();
    }
    const RadioStatus radio = Radio_Status();
    if (Is_On(radio)) {
        Radio_Stop();
        s_resume_radio = stays_off ? std::nullopt : std::optional<size_t>(radio.station);
        s_resume_music = false;
    }
}

// ---- The sleep timer ----
#if CONFIG_MIKA_SLEEP_TIMER

static constexpr std::chrono::milliseconds FADE_ALLOWANCE(1500);  // How much too late it may be silent

static uint32_t Song_Left(const PlayerEvent& player) {
    return player.seconds > player.position ? player.seconds - player.position : 0;
}

// The music has been stopped, or is about to be. It stays off, also after something rings
static void Fall_Silent() {
    s_silent_at = steady_clock::now() + SILENT_WITHIN;
    s_resume_music = false;
    s_resume_radio.reset();
}

// Has the player stop after the song while the timer is one that does so, and ends the timer once it has
static void Follow_Song(const TimerEvent& timer, const PlayerEvent& player, bool radio_on) {
    static bool following = false;
    const bool wanted = timer.state == TIMER_RUNNING && timer.end == TIMER_STOPS_AFTER_SONG;
    if (wanted && !following) {
        Player_StopAfterSong(true);
    } else if (!wanted && following) {
        Player_StopAfterSong(false);
    }
    const bool ended = wanted && following && !Player_StopsAfterSong();
    if (ended) {
        Fall_Silent();
    }
    const bool given_up = wanted && (player.state == PLAYER_STOPPED || radio_on);
    following = wanted && !ended && !given_up;
    if (ended || given_up) {
        Player_StopAfterSong(false);
        std::lock_guard<std::mutex> lock(s_mutex);
        s_logic.EndSong();
    }
}

// Fades the music out over the last part of a sleep timer. It is as loud as before once it is silent, or once the user
// has given the timer another end
static void Fade_Music(const TimerEvent& timer, std::chrono::milliseconds left, const PlayerEvent& player,
                       bool radio_on) {
    static bool fading = false;
    static std::chrono::milliseconds last_left = {};
    static steady_clock::time_point silent = {};  // When the fade will be
    const steady_clock::time_point now = steady_clock::now();
    if (s_silent_at && player.state != PLAYER_PLAYING && !radio_on) {
        s_silent_at = std::min(*s_silent_at, now + SILENT_AFTER);
    }
    if (s_silent_at && now >= *s_silent_at) {
        s_silent_at.reset();
    }

    const bool last_part = timer.state == TIMER_RUNNING && left <= SLEEP_FADE_FOR &&
                           (timer.end == TIMER_STOPS_MUSIC ||
                            (timer.end == TIMER_STOPS_AFTER_SONG && timer.seconds > 0 && player.state == PLAYER_PLAYING));
    // Again from the start after a jump in the song. The position is in whole seconds. One that only stands still for a
    // moment, as the card is slow, is no reason: the music would be loud again
    const bool jumped = left > last_left + std::chrono::seconds(1) || now + left < silent - FADE_ALLOWANCE;
    if (last_part && (!fading || jumped)) {
        AudioFile_FadeOut(left);
        silent = now + left;
        fading = true;
    } else if (fading && !last_part && !s_silent_at) {
        AudioFile_EndFade();
        fading = false;
    }
    last_left = left;
}
#endif

// Call it often, with what rings now
static void Ring(bool ringing, uint32_t starts) {
    static bool was_ringing = false;
    static uint32_t last_starts = 0;
    if (ringing) {
        if (!was_ringing) {
            s_resume_music = false;
            s_resume_radio.reset();
            s_from_headphones = false;
            s_sound.Begin();
        }
        Pause_Music();
        // Also if something else took the speaker meanwhile
        if (!was_ringing || !Audio_IsCurrent(s_sound)) {
            Audio_Play(s_sound);
        }
        if (starts != last_starts) {
            Display_Wake();
            Display_KeepAwake(AWAKE_RINGING, ALARM_RINGS_FOR);
        }
    } else if (was_ringing) {
        Audio_StopIf(s_sound);
        Display_KeepAwake(AWAKE_RINGING, std::chrono::seconds(0));
        if (s_from_headphones && !Audio_HasHeadphones()) {
            // They disconnected meanwhile, and it must not blare from the speaker instead
        } else if (s_resume_music) {
            Player_Resume();
        } else if (s_resume_radio) {
            Radio_Play(*s_resume_radio);
        }
    }
    was_ringing = ringing;
    last_starts = starts;
}

static void Publish(const std::vector<Alarm>& list, AlarmEvent alarm, const TimerEvent& timer) {
    static std::vector<Alarm> last_list;
    static std::optional<AlarmEvent> last_alarm;
    static std::optional<TimerEvent> last_timer;
    alarm.list = last_alarm ? last_alarm->list : 0;
    if (list != last_list) {
        last_list = list;
        alarm.list++;
    }
    if (last_alarm != alarm) {
        last_alarm = alarm;
        Event event = {EVENT_ALARM, {}};
        event.alarm = alarm;
        Events_Publish(event);
    }
    if (last_timer != timer) {
        last_timer = timer;
        Event event = {EVENT_TIMER, {}};
        event.timer = timer;
        Events_Publish(event);
    }
}

static void Step() {
    const std::optional<time_t> utc = Time_Of_Day();
    std::vector<Alarm> missed;
    std::vector<Alarm> list;
    std::string alarms;
    AlarmEvent alarm = {};
    TimerEvent timer = {};
    uint32_t starts = 0;
#if CONFIG_MIKA_SLEEP_TIMER
    const PlayerEvent player = Player_Status();
    const bool radio_on = Is_On(Radio_Status());
    bool music_stop = false;
    std::chrono::milliseconds left = {};
#endif
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        const steady_clock::time_point now = steady_clock::now();
#if CONFIG_MIKA_SLEEP_TIMER
        s_logic.SetSong(player.seconds, Song_Left(player));
#endif
        missed = s_logic.Update(utc, now);
#if CONFIG_MIKA_SLEEP_TIMER
        music_stop = s_logic.TakeMusicStop();
        left = std::chrono::ceil<std::chrono::milliseconds>(s_logic.TimerLeft(now));
#endif
        list = s_logic.List();
        alarms = s_logic.Format();
        alarm = {s_logic.AlarmRinging(), s_logic.TimerRinging(), s_logic.RingingHour(), s_logic.RingingMinute(), 0};
        timer = s_logic.Timer(now);
        starts = s_logic.Starts();
    }
#if CONFIG_MIKA_ALARMS
    Report_Missed(missed);
#endif
#if CONFIG_MIKA_SLEEP_TIMER
    if (music_stop) {
        Player_PauseAll();
        Fall_Silent();
    }
    Follow_Song(timer, player, radio_on);
    Fade_Music(timer, left, player, radio_on);
#endif
    Publish(list, alarm, timer);  // Before the screen wakes, so that what reacts to that knows that something rings
    Ring(alarm.alarm || alarm.timer, starts);
#if CONFIG_MIKA_ALARMS
    Save(alarms);  // Last, because it takes a moment
#endif
}

static void Alarm_Run() {
#if CONFIG_MIKA_ALARMS
    Load();
#endif
    while (true) {
        Event event;
        if (s_inbox.Receive(&event, TICK_MS) && event.type == EVENT_LOW_BATTERY && event.low_battery.shutting_down) {
            // The shutdown stops the sound and closes down, so the ringing ends here for good. Say so, or the screen
            // that shows it would stay over the good night
            Audio_StopIf(s_sound);
            Publish(Alarm_List(), {}, Timer_Status());
            return;
        }
        Step();
    }
}

bool Alarm_Start() {
    return Service_StartTaskInPsram("Alarms", Alarm_Run, 8192);
}

// ---- For other tasks ----

// Does something with the logic, and has the task look at the result at once
template <typename Work>
static auto With_Logic(Work work) {
    std::unique_lock<std::mutex> lock(s_mutex);
    const auto result = work(s_logic);
    lock.unlock();
    Events_Publish({EVENT_ALARM_WORK, {}});
    return result;
}

#if CONFIG_MIKA_ALARMS
// The same for the alarms, which must be loaded first
template <typename Work>
static AlarmResult With_Alarms(Work work) {
    return With_Logic([&work](AlarmLogic& logic) { return s_loaded ? work(logic) : ALARM_UNAVAILABLE; });
}

AlarmResult Alarm_Add(int hour, int minute, uint8_t days) {
    const std::optional<time_t> utc = Time_Of_Day();
    return With_Alarms([=](AlarmLogic& logic) { return logic.Add(hour, minute, days, utc); });
}

AlarmResult Alarm_Change(uint32_t id, int hour, int minute, uint8_t days) {
    const std::optional<time_t> utc = Time_Of_Day();
    return With_Alarms([=](AlarmLogic& logic) { return logic.Change(id, hour, minute, days, utc); });
}

AlarmResult Alarm_Turn(uint32_t id, bool on) {
    const std::optional<time_t> utc = Time_Of_Day();
    return With_Alarms([=](AlarmLogic& logic) { return logic.Turn(id, on, utc); });
}

AlarmResult Alarm_Delete(uint32_t id) {
    return With_Alarms([id](AlarmLogic& logic) { return logic.Remove(id); });
}
#endif

std::vector<Alarm> Alarm_List() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_logic.List();
}

bool Alarm_Next(uint32_t* seconds) {
    const std::optional<time_t> utc = Time_Of_Day();
    std::lock_guard<std::mutex> lock(s_mutex);
    const std::optional<std::chrono::seconds> left = s_logic.UntilNext(utc, steady_clock::now());
    if (!utc || !left) {
        return false;
    }
    *seconds = static_cast<uint32_t>(left->count());
    return true;
}

std::string Alarm_TimeText(int hour, int minute) {
    char text[32];
    if (SETTING_HOUR_24.Get()) {
        snprintf(text, sizeof(text), "%d:%02d", hour, minute);
    } else {
        snprintf(text, sizeof(text), "%d:%02d %s", hour % 12 == 0 ? 12 : hour % 12, minute, hour < 12 ? "AM" : "PM");
    }
    return text;
}

bool Timer_Start(uint32_t seconds) {
    return With_Logic([seconds](AlarmLogic& logic) { return logic.StartTimer(seconds, steady_clock::now()); });
}

#if CONFIG_MIKA_SLEEP_TIMER
bool SleepTimer_Start(uint32_t seconds) {
    return With_Logic([seconds](AlarmLogic& logic) {
        return logic.StartTimer(seconds, steady_clock::now(), TIMER_STOPS_MUSIC);
    });
}

bool SleepTimer_StartForSong() {
    const PlayerEvent player = Player_Status();
    if (player.state != PLAYER_PLAYING) {
        return false;
    }
    return With_Logic([&player](AlarmLogic& logic) {
        logic.StartSongTimer(player.seconds, Song_Left(player));
        return true;
    });
}
#endif

void Timer_Pause() {
    With_Logic([](AlarmLogic& logic) {
        logic.PauseTimer(steady_clock::now());
        return true;
    });
}

void Timer_Resume() {
    With_Logic([](AlarmLogic& logic) {
        logic.ResumeTimer(steady_clock::now());
        return true;
    });
}

void Timer_Cancel() {
    With_Logic([](AlarmLogic& logic) {
        logic.CancelTimer();
        return true;
    });
}

TimerEvent Timer_Status(std::chrono::milliseconds* left) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const steady_clock::time_point now = steady_clock::now();
    if (left) {
        *left = std::chrono::ceil<std::chrono::milliseconds>(s_logic.TimerLeft(now));
    }
    return s_logic.Timer(now);
}

void Ringing_Stop() {
    With_Logic([](AlarmLogic& logic) {
        logic.Stop();
        return true;
    });
}

void Ringing_Snooze() {
    With_Logic([](AlarmLogic& logic) {
        logic.Snooze(steady_clock::now());
        return true;
    });
}
