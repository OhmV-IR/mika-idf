/**
 * Tests for the screen manager, theme and fonts, with a pretend finger. Run by check.py --test.
 * Every screen in SCREENS in main/ui/ui.c is opened and closed 200 times, so new screens are tested too.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "src/core/lv_indev_scroll.h"
#include "ui_sim.h"
#include "ui.h"
#include "licences/ui_licences.h"
#include "ui_message_texts.h"
#include "screens/ui_CurvedTitleTestScreens.h"

#define W 360
#define H 360
#define TICK_MS 10

static int s_failures;

#define CHECK(condition) do { \
        if(!(condition)) { \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition); \
            s_failures++; \
        } \
    } while(0)

void ui_sim_assert(const char * file, int line)
{
    printf("  LVGL assert at %s:%d (often: the LVGL heap is full)\n", file, line);
    exit(3);
}

void ui_sim_name(lv_obj_t * obj, const char * name)
{
    (void)obj;
    (void)name;
}

static bool s_expect_error;
static char s_error[256];

void ui_sim_error(const char * format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(s_error, sizeof(s_error), format, args);
    va_end(args);
    if(s_expect_error) return;
    printf("  error: %s\n", s_error);
    s_failures++;
}

/* ---- the device ---- */
static lv_color_t s_buf1[W * H / 10], s_buf2[W * H / 10];
static lv_indev_data_t s_finger;
static int s_reads_to_miss;  /* So many reads see no finger, as after reads of the real touch panel that fail for long */
static bool s_last_read_missed;
static bool s_was_busy;      /* Since the last read, the UI task had no time for LVGL */

/* Where a finger was seen during a touch */
typedef struct {
    uint32_t went_down;
    bool seen;           /* False if every read during the touch failed */
    bool left_erase;     /* It was seen outside the main button of a question */
} touch_t;
static touch_t s_touch, s_touch_before;
static uint32_t s_most_screens, s_most_overlays;
static lv_color_t s_shown[H][W];  /* What is on the display */
static int s_sent;                /* How many pixels went there */

static void flush(lv_disp_drv_t * drv, const lv_area_t * area, lv_color_t * pixels)
{
    const int width = lv_area_get_width(area);
    s_sent += width * lv_area_get_height(area);
    for(int y = area->y1; y <= area->y2; y++, pixels += width) {
        memcpy(&s_shown[y][area->x1], pixels, width * sizeof(lv_color_t));
    }
    lv_disp_flush_ready(drv);
}

/* The display's light, and which touches it keeps from LVGL. The same as IdleTimer in main/impl/ScreenLogic.cpp and
 * Read_Touch in main/impl/UiTask.cpp, which tests/ui_task_tests.cpp tests. */
static ui_light_t s_light = UI_LIGHT_ON;
static enum { NO_FINGER, FINGER_USED, FINGER_IGNORED } s_finger_is;
static int s_missed_reads;
static uint32_t s_missed_since;

static void set_light(ui_light_t light)
{
    s_light = light;
    if(light != UI_LIGHT_ON && s_finger_is != NO_FINGER) s_finger_is = FINGER_IGNORED;
}

static void keep_touches_that_wake(lv_indev_data_t * data)
{
    if(data->state == LV_INDEV_STATE_PRESSED) {
        s_missed_reads = 0;
        if(s_finger_is == NO_FINGER) {
            s_finger_is = s_light == UI_LIGHT_ON ? FINGER_USED : FINGER_IGNORED;
            s_light = UI_LIGHT_ON;
        }
    }
    else if(s_finger_is != NO_FINGER) {
        if(s_missed_reads++ == 0) s_missed_since = lv_tick_get();
        if(s_missed_reads >= 4 && lv_tick_elaps(s_missed_since) >= 100) s_finger_is = NO_FINGER;
    }

    if(s_finger_is != FINGER_IGNORED) return;
    data->state = LV_INDEV_STATE_RELEASED;
    ui_drop_touch();
    ui_MessageDialog_ignore_finger();
}

static void read_finger(lv_indev_drv_t * drv, lv_indev_data_t * data)
{
    (void)drv;
    *data = s_finger;
    s_was_busy = false;
    s_last_read_missed = s_reads_to_miss > 0;
    if(s_last_read_missed) {
        s_reads_to_miss--;
        data->state = LV_INDEV_STATE_RELEASED;
    }
    keep_touches_that_wake(data);
    if(data->state == LV_INDEV_STATE_PRESSED) {
        const lv_area_t erase = { 186, 252, 307, 299 };
        s_touch.seen = true;
        if(!_lv_area_is_point_on(&erase, &data->point, 0)) s_touch.left_erase = true;
    }
}

static void wait(uint32_t ms)
{
    for(uint32_t t = 0; t < ms; t += TICK_MS) {
        lv_tick_inc(TICK_MS);
        ui_MessageDialog_set_light(s_light);
        ui_Relax_set_dark(s_light == UI_LIGHT_OFF);
        ui_MessagesScreen_set_awake(s_light == UI_LIGHT_ON);
        lv_timer_handler();
        /* LVGL also counts the stage, which only holds pictures, and its two layers */
        const uint32_t screens = lv_disp_get_default()->screen_cnt - 3;
        const uint32_t overlays = lv_obj_get_child_cnt(lv_layer_top()) -
                                  (ui_is_open(&ui_MessageDialog) || ui_is_open(&ui_LowBatteryScreen)) -  /* Messages */
                                  ui_is_open(&ui_Screensaver) - ui_is_open(&ui_RingingScreen);
        s_most_screens = LV_MAX(s_most_screens, screens);
        s_most_overlays = LV_MAX(s_most_overlays, overlays);
    }
}

static void swipe_without_waiting(int x0, int y0, int x1, int y1)
{
    /* What a test just added has no place until the next frame is drawn, and nobody can touch it before that */
    lv_obj_update_layout(lv_scr_act());
    lv_obj_update_layout(lv_layer_top());
    s_finger.state = LV_INDEV_STATE_PRESSED;
    for(int i = 0; i <= 10; i++) {
        s_finger.point.x = (lv_coord_t)(x0 + (x1 - x0) * i / 10);
        s_finger.point.y = (lv_coord_t)(y0 + (y1 - y0) * i / 10);
        wait(30);
    }
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(30);
}

static void swipe(int x0, int y0, int x1, int y1)
{
    swipe_without_waiting(x0, y0, x1, y1);
    wait(500);
}

#define SWIPE_LEFT()  swipe(280, 180, 80, 180)
#define SWIPE_RIGHT() swipe(80, 180, 280, 180)
#define SWIPE_DOWN()  swipe(180, 100, 180, 300)
#define SWIPE_UP()    swipe(180, 300, 180, 100)

/* ---- screens only the tests use ---- */
static int s_clicks, s_destroyed;
static lv_obj_t * s_list;

static void on_click(lv_event_t * e)
{
    (void)e;
    s_clicks++;
}

static void create_list(lv_obj_t * screen)
{
    s_list = lv_obj_create(screen);
    lv_obj_set_size(s_list, W, H);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    for(int i = 0; i < 20; i++) {
        lv_obj_t * row = lv_btn_create(s_list);
        lv_obj_set_size(row, 300, 50);
        lv_obj_add_event_cb(row, on_click, LV_EVENT_CLICKED, NULL);
    }
}

static void destroy_list(void) { s_destroyed++; }

static const ui_screen_t LIST = { .name = "List", .create = create_list, .destroy = destroy_list };

static void create_button(lv_obj_t * screen)
{
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_set_size(button, W, H);
    lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, NULL);
}

static const ui_screen_t BUTTON = { .name = "Button", .create = create_button };

static void open_clock(lv_event_t * e)
{
    (void)e;
    ui_open(&ui_ClockScreen);
}

static void create_dialog(lv_obj_t * screen)
{
    lv_obj_set_style_bg_opa(screen, LV_OPA_50, 0);
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_center(button);
    lv_obj_add_event_cb(button, open_clock, LV_EVENT_CLICKED, NULL);
}

static const ui_screen_t DIALOG = { .name = "Dialog", .create = create_dialog, .overlay = true };

/* ---- tests ---- */
/* Right after ui_init(), with the display still holding what it did at power on */
static void The_welcome_screen_is_drawn_at_once_and_left_for_home(void)
{
    memset(s_shown, 0x5A, sizeof(s_shown));
    lv_refr_now(NULL);  /* As Ui_Start in main/impl/UiTask.cpp does */
    CHECK(ui_is_open(&ui_WelcomeScreen));
    int left = 0;
    for(int y = 0; y < H; y++) {
        for(int x = 0; x < W; x++) left += s_shown[y][x].full == 0x5A5A;
    }
    CHECK(left == 0);

    ui_startup_done();
    CHECK(ui_is_open(&ui_NowPlayingScreen) && !ui_is_open(&ui_WelcomeScreen));
    wait(100);
    SWIPE_RIGHT();
    ui_back();
    wait(600);
    CHECK(ui_is_open(&ui_NowPlayingScreen));  /* Nothing to go back to */
}

static void Swiping_between_screens(void)
{
    CHECK(ui_is_open(&ui_WelcomeScreen));
    SWIPE_RIGHT();  /* Nothing to go back to */
    CHECK(ui_is_open(&ui_WelcomeScreen));
    SWIPE_LEFT();
    CHECK(ui_is_open(&ui_ClockScreen) && !ui_is_open(&ui_WelcomeScreen));
    SWIPE_LEFT();   /* The clock doesn't use it */
    CHECK(ui_is_open(&ui_ClockScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WelcomeScreen) && !ui_is_open(&ui_ClockScreen));
}

/* ---- NowPlayingScreen ---- */
static void press(int x, int y);
static void lift(void);
static void drag_to(int x, int y);
static void tap_at(int x, int y);

static const ui_now_playing_t SONG = {
    .music = UI_MUSIC_READY, .chosen = true, .title = "Yellow", .artist = "Cold play",
    .playing = true, .position = 10, .seconds = 200,
};

/* Whether a label with this text can be seen on obj */
static bool reads(lv_obj_t * obj, const char * text)
{
    if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
    if(lv_obj_check_type(obj, &lv_label_class) && strcmp(lv_label_get_text(obj), text) == 0) return true;
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(obj); i++) {
        if(reads(lv_obj_get_child(obj, i), text)) return true;
    }
    return false;
}

#define READS(text) reads(lv_scr_act(), text)

static void Now_playing_is_the_home_screen(void)
{
    CHECK(ui_is_open(&ui_NowPlayingScreen));
    SWIPE_RIGHT();  /* Nothing to go back to */
    CHECK(ui_is_open(&ui_NowPlayingScreen));
    SWIPE_DOWN();
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_NowPlayingScreen));
    SWIPE_UP();
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
}

static void open_now_playing(const ui_now_playing_t * now)
{
    ui_open_now(&ui_WelcomeScreen);  /* So that it is made anew */
    ui_open_now(&ui_NowPlayingScreen);
    ui_NowPlayingScreen_set(now);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    wait(100);
}

/* The middles of the buttons */
#define TAP_SHUFFLE()  tap_at(61, 166)
#define TAP_PREVIOUS() tap_at(118, 166)
#define TAP_PLAY()     tap_at(175, 166)
#define TAP_NEXT()     tap_at(232, 166)
#define TAP_REPEAT()   tap_at(289, 166)

static void The_controls_of_the_home_screen_ask_the_player(void)
{
    ui_now_playing_t now = SONG;
    open_now_playing(&now);
    CHECK(READS("Yellow") && READS("Cold play") && READS("0:10") && READS("3:20"));
    TAP_PLAY();
    TAP_PREVIOUS();
    TAP_NEXT();
    CHECK(ui_sim_asked.plays == 1 && ui_sim_asked.previous == 1 && ui_sim_asked.nexts == 1);
    TAP_SHUFFLE();
    CHECK(ui_sim_asked.shuffles == 1 && ui_sim_asked.shuffle == 1);
    TAP_REPEAT();
    CHECK(ui_sim_asked.repeats == 1 && ui_sim_asked.repeat == UI_REPEAT_ALL);

    /* What is asked for next follows what the player says, not what was tapped */
    now.shuffle = true;
    now.repeat = UI_REPEAT_ALL;
    ui_NowPlayingScreen_set(&now);
    TAP_SHUFFLE();
    TAP_REPEAT();
    CHECK(ui_sim_asked.shuffle == 0 && ui_sim_asked.repeat == UI_REPEAT_ONE);
    now.repeat = UI_REPEAT_ONE;
    ui_NowPlayingScreen_set(&now);
    CHECK(READS("1"));
    TAP_REPEAT();
    CHECK(ui_sim_asked.repeat == UI_REPEAT_OFF);
    CHECK(ui_sim_asked.plays == 1 && ui_sim_asked.seeks == 0 && ui_is_open(&ui_NowPlayingScreen));
}

static void Dragging_the_progress_bar_seeks(void)
{
    ui_now_playing_t now = SONG;
    open_now_playing(&now);
    press(100, 230);
    drag_to(150, 232);
    drag_to(245, 236);
    wait(100);
    CHECK(READS("2:30") && ui_sim_asked.seeks == 0);
    now.position = 11;  /* The song goes on meanwhile */
    ui_NowPlayingScreen_set(&now);
    CHECK(READS("2:30"));
    lift();
    CHECK(ui_sim_asked.seeks == 1 && ui_sim_asked.seek == 150);
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.plays == 0);  /* It was no swipe to the right */
    now.position = 151;
    ui_NowPlayingScreen_set(&now);
    CHECK(READS("2:31"));

    /* To both ends and beyond */
    press(200, 230);
    drag_to(2, 180);
    lift();
    CHECK(ui_sim_asked.seeks == 2 && ui_sim_asked.seek == 0);
    press(100, 230);
    drag_to(355, 230);
    lift();
    CHECK(ui_sim_asked.seeks == 3 && ui_sim_asked.seek == 200);

    /* The song ends under the finger */
    press(100, 230);
    drag_to(245, 230);
    now.title = "Trouble";
    now.position = 0;
    now.seconds = 240;
    ui_NowPlayingScreen_set(&now);
    drag_to(250, 230);
    drag_to(260, 230);
    wait(100);
    CHECK(READS("0:00") && READS("4:00"));
    lift();
    CHECK(ui_sim_asked.seeks == 3 && READS("0:00"));

    /* A message opens under the finger */
    press(100, 230);
    drag_to(245, 230);
    ui_MessageDialog_open(&(ui_message_t){ .title = "Song skipped", .button = "OK" });
    wait(100);
    lift();
    CHECK(ui_sim_asked.seeks == 3 && READS("0:00"));
    ui_MessageDialog_close();

    now.seconds = 0;  /* A length that is not known */
    now.position = 5;
    ui_NowPlayingScreen_set(&now);
    CHECK(READS("--:--") && READS("0:05"));
    press(100, 230);
    drag_to(200, 230);
    lift();
    CHECK(ui_sim_asked.seeks == 3 && READS("0:05"));
}

static void The_home_screen_says_why_there_is_no_music(void)
{
    ui_now_playing_t now = SONG;
    open_now_playing(&now);
    static const struct {
        ui_music_t music;
        const char * title;
    } WITHOUT[] = {
        { UI_MUSIC_NO_CARD, "No SD card" }, { UI_MUSIC_UNREADABLE, "Cannot read card" },
        { UI_MUSIC_SEARCHING, "Music" }, { UI_MUSIC_NO_SONGS, "No songs" },
    };
    for(size_t i = 0; i < sizeof(WITHOUT) / sizeof(WITHOUT[0]); i++) {
        now.music = WITHOUT[i].music;
        ui_NowPlayingScreen_set(&now);
        CHECK(READS(WITHOUT[i].title) && !READS("Yellow") && !READS("0:10") && !READS("Nothing playing"));
        TAP_PLAY();
        TAP_SHUFFLE();
        press(100, 230);
        drag_to(245, 230);
        lift();
    }
    CHECK(ui_sim_asked.plays == 0 && ui_sim_asked.shuffles == 0 && ui_sim_asked.seeks == 0);

    now.music = UI_MUSIC_READY;
    now.chosen = false;
    ui_NowPlayingScreen_set(&now);
    CHECK(READS("Nothing playing") && !READS("No songs") && !READS("Cold play") && !READS("0:10"));
    TAP_PREVIOUS();
    TAP_NEXT();
    TAP_PLAY();
    CHECK(ui_sim_asked.previous == 0 && ui_sim_asked.nexts == 0 && ui_sim_asked.plays == 1);
}

/* The pixels that the title is drawn on */
static void copy_title(lv_color_t pixels[20][100])
{
    for(int y = 0; y < 20; y++) memcpy(pixels[y], &s_shown[13 + y][146], sizeof(pixels[y]));
}

static void A_long_title_scrolls(void)
{
    static lv_color_t before[20][100], after[20][100];
    ui_now_playing_t now = SONG;
    open_now_playing(&now);
    copy_title(before);
    wait(2000);
    copy_title(after);
    CHECK(memcmp(before, after, sizeof(before)) == 0);  /* A short one stands still */

    now.title = "The Great Gig in the Sky (2011 Remastered Version)";
    ui_NowPlayingScreen_set(&now);
    wait(100);
    copy_title(before);
    wait(2000);
    copy_title(after);
    CHECK(memcmp(before, after, sizeof(before)) != 0);

    /* The player says the same every second, which must not start the title again */
    ui_NowPlayingScreen_set(&now);
    wait(50);
    copy_title(before);
    CHECK(memcmp(before, after, sizeof(before)) != 0);  /* It went on */

    /* Far too long: cut off between two letters, on one line */
    static char endless[2000] = "a\n", shown[121] = "a ";
    for(int i = 2; i + 2 < (int)sizeof(endless); i += 2) memcpy(endless + i, "\xC3\x89", 2);
    endless[2] = 'b';  /* So that byte 120 is the second half of a letter */
    endless[3] = 'c';
    endless[4] = 'd';
    memmove(endless + 5, endless + 6, sizeof(endless) - 6);
    memcpy(shown, "a bcd", 5);
    for(int i = 5; i + 2 <= 120; i += 2) memcpy(shown + i, "\xC3\x89", 2);
    now.title = endless;
    now.artist = endless;
    ui_NowPlayingScreen_set(&now);
    wait(500);
    CHECK(strlen(shown) == 119 && READS(shown) && !READS(endless));
}

static bool is_blue(int x, int y)
{
    return s_shown[y][x].full == ui_colors.text_blue.full;
}

static void The_radio_takes_the_place_of_the_music(void)
{
    ui_now_playing_t now = SONG;
    open_now_playing(&now);
    ui_radio_t radio = { .state = UI_RADIO_CONNECTING, .station = "Radio Paradise", .song = "Not yet" };
    ui_NowPlayingScreen_set_radio(&radio);
    wait(50);
    CHECK(READS("Radio Paradise") && READS("Connecting\xE2\x80\xA6") && !READS("Live") && !READS("Not yet"));
    CHECK(!READS("Yellow") && !READS("Cold play") && !READS("0:10") && !READS("3:20"));

    /* The dots light up in turn */
    CHECK(is_blue(158, 209) && !is_blue(180, 209) && !is_blue(202, 209));
    wait(400);
    CHECK(!is_blue(158, 209) && is_blue(180, 209) && !is_blue(202, 209));
    wait(400);
    CHECK(!is_blue(158, 209) && !is_blue(180, 209) && is_blue(202, 209));

    radio.state = UI_RADIO_LIVE;
    radio.song = "Miles Davis - So What";
    ui_NowPlayingScreen_set_radio(&radio);
    CHECK(READS("Radio Paradise") && READS("Miles Davis - So What") && READS("Live") && !READS("Connecting\xE2\x80\xA6"));
    radio.song = "";
    ui_NowPlayingScreen_set_radio(&radio);
    CHECK(!READS("Miles Davis - So What") && READS("Live"));

    /* No shuffle, repeat or seeking, and the other three ask for the same as with music */
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    TAP_SHUFFLE();
    TAP_REPEAT();
    press(100, 230);
    drag_to(245, 230);
    lift();
    CHECK(ui_sim_asked.shuffles == 0 && ui_sim_asked.repeats == 0 && ui_sim_asked.seeks == 0);
    TAP_PLAY();
    TAP_PREVIOUS();
    TAP_NEXT();
    CHECK(ui_sim_asked.plays == 1 && ui_sim_asked.previous == 1 && ui_sim_asked.nexts == 1);

    radio.state = UI_RADIO_STOPPED;
    radio.station = "A station\nwith two lines";
    radio.song = "Miles Davis - So What";
    ui_NowPlayingScreen_set_radio(&radio);
    CHECK(READS("A station with two lines") && !READS("Live") && !READS("Miles Davis - So What"));
    TAP_PLAY();
    CHECK(ui_sim_asked.plays == 2);

    /* Back to the music, with everything it had */
    now.shuffle = true;
    now.repeat = UI_REPEAT_ONE;
    ui_NowPlayingScreen_set(&now);
    CHECK(READS("Yellow") && READS("Cold play") && READS("0:10") && READS("3:20") && READS("1"));
    CHECK(!READS("A station with two lines"));
    TAP_SHUFFLE();
    CHECK(ui_sim_asked.shuffles == 1 && ui_sim_asked.shuffle == 0);

    /* The radio starts while the finger is on the progress bar, and the music while it is on the radio's button */
    press(100, 230);
    drag_to(200, 230);
    ui_NowPlayingScreen_set_radio(&radio);
    drag_to(240, 230);
    lift();
    press(175, 166);
    ui_NowPlayingScreen_set(&now);
    wait(100);
    lift();
    CHECK(ui_sim_asked.seeks == 0 && ui_sim_asked.plays == 2 && READS("0:10"));

    /* Closing it while the dots move, and hundreds of changes, leave nothing behind */
    radio.state = UI_RADIO_CONNECTING;
    ui_NowPlayingScreen_set_radio(&radio);
    ui_open_now(&ui_WelcomeScreen);
    wait(1000);
    ui_open_now(&ui_NowPlayingScreen);
    lv_mem_monitor_t before, after;
    for(int i = 0; i < 300; i++) {
        if(i == 20) lv_mem_monitor(&before);
        radio.state = (ui_radio_state_t)(i % 3);
        ui_NowPlayingScreen_set_radio(&radio);
        if(i % 2) ui_NowPlayingScreen_set(&now);
        wait(10);
    }
    for(int i = 20; i > 0; i--) {  /* The same as when it was measured first */
        radio.state = (ui_radio_state_t)((20 - i) % 3);
        ui_NowPlayingScreen_set_radio(&radio);
        if((20 - i) % 2) ui_NowPlayingScreen_set(&now);
        wait(10);
    }
    lv_mem_monitor(&after);
    CHECK(after.used_cnt == before.used_cnt);
}

static void Swiping_down_opens_the_overlay_from_any_screen(void)
{
    const ui_screen_t * screens[] = { &ui_WelcomeScreen, &ui_ClockScreen, &BUTTON };
    for(int i = 0; i < 3; i++) {
        ui_open(screens[i]);
        wait(500);
        SWIPE_DOWN();
        CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(screens[i]));
        SWIPE_DOWN();  /* Already open */
        CHECK(ui_is_open(&ui_QuickSettingsScreen));
        SWIPE_UP();
        CHECK(!ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(screens[i]));
    }
    CHECK(s_clicks == 0);
}

static void Quick_settings_sliders_mute_and_closing(void)
{
    ui_open_now(&ui_WelcomeScreen);
    SWIPE_DOWN();
    ui_sim_asked = (ui_sim_asked_t){ -1, -1, -1 };

    swipe(120, 180, 120, 95);  /* Up on the volume slider: the value follows, and nothing closes */
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_sim_asked.volume > 90);
    swipe(240, 95, 240, 300);  /* Down on the brightness slider, past its lowest */
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_sim_asked.brightness == 5 && ui_sim_asked.muted == -1);

    swipe(120, 285, 120, 285);  /* Mute, and again */
    CHECK(ui_sim_asked.muted == 1);
    swipe(120, 285, 120, 285);
    CHECK(ui_sim_asked.muted == 0);
    swipe(120, 285, 120, 285);
    swipe(120, 180, 120, 220);  /* Changing the volume ends it */
    CHECK(ui_sim_asked.muted == 0 && ui_sim_asked.volume < 40);

    swipe(180, 180, 180, 180);  /* Between the controls */
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    swipe(30, 180, 30, 180);  /* Beside them */
    CHECK(!ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_WelcomeScreen));

    SWIPE_DOWN();
    swipe(180, 300, 180, 100);  /* Starts on the Wi-Fi shortcut */
    CHECK(!ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_WelcomeScreen));  /* A swipe is not a tap */
}

static void A_scrolling_list_still_scrolls(void)
{
    ui_open(&LIST);
    wait(500);
    SWIPE_UP();
    CHECK(lv_obj_get_scroll_y(s_list) > 100);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list);
    swipe(180, 100, 180, 200);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen) && lv_obj_get_scroll_y(s_list) < scrolled);
    swipe(180, 10, 180, 200);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    ui_back();
    wait(500);
    CHECK(ui_is_open(&LIST) && !ui_is_open(&ui_QuickSettingsScreen));
    swipe(180, 180, 180, 240);  /* The pull from the top must not be remembered */
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    CHECK(s_clicks == 0);
    const int destroyed = s_destroyed;
    ui_open(&ui_WelcomeScreen);
    CHECK(s_destroyed == destroyed + 1);
    wait(500);
}

/* The list still glides when something opens over it, and LVGL must forget it: the next touch is not for the list, and the
 * list can be deleted at any moment */
static void A_list_stops_scrolling_when_something_opens_over_it(void)
{
    const lv_indev_t * finger = lv_indev_get_next(NULL);

    /* A swipe right after the pull closes quick settings, and does not scroll the list below */
    ui_open_now(&LIST);
    wait(100);
    SWIPE_UP();
    swipe_without_waiting(180, 10, 180, 200);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && !lv_indev_get_scroll_obj(finger));
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list);
    CHECK(scrolled > 0);
    swipe(180, 300, 180, 100);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&LIST) && lv_obj_get_scroll_y(s_list) == scrolled);

    /* A list that rests at whole rows still goes to one */
    lv_obj_set_scroll_snap_y(s_list, LV_SCROLL_SNAP_START);
    SWIPE_UP();
    swipe(180, 10, 180, 133);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && lv_obj_get_scroll_y(s_list) > 0);
    lv_point_t to_a_row;
    lv_indev_scroll_get_snap_dist(s_list, &to_a_row);
    CHECK(to_a_row.y == 0);
    ui_back();
    wait(500);
    lv_obj_set_scroll_snap_y(s_list, LV_SCROLL_SNAP_NONE);

    /* The list goes away while a finger is on quick settings */
    swipe_without_waiting(180, 10, 180, 200);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    press(180, 300);
    drag_to(180, 280);
    ui_open_now(&ui_WelcomeScreen);
    CHECK(!lv_indev_get_scroll_obj(finger));
    lift();

    /* A message comes while the list glides after the finger was lifted. Its button takes the first tap */
    ui_open_now(&LIST);
    wait(100);
    swipe_without_waiting(180, 300, 180, 100);
    CHECK(lv_indev_get_scroll_obj(finger) == s_list);
    ui_MessageDialog_open(&(ui_message_t){ .title = "Song skipped", .button = "OK" });
    wait(50);
    CHECK(!lv_indev_get_scroll_obj(finger));
    ui_open_now(&ui_WelcomeScreen);
    ui_MessageDialog_close();
    wait(100);

    /* The display turns off during the scroll */
    ui_open_now(&LIST);
    wait(100);
    press(180, 300);
    drag_to(180, 200);
    drag_to(180, 100);
    set_light(UI_LIGHT_OFF);
    wait(50);
    CHECK(!lv_indev_get_scroll_obj(finger));
    ui_open_now(&ui_WelcomeScreen);
    lift();
    set_light(UI_LIGHT_ON);
    s_clicks = 0;
    wait(500);
}

static void Swiping_presses_nothing_but_tapping_does(void)
{
    ui_open(&BUTTON);
    wait(500);
    s_clicks = 0;
    SWIPE_LEFT();
    CHECK(s_clicks == 0);
    swipe(180, 180, 180, 180);
    CHECK(s_clicks == 1);
    ui_back();
    wait(500);
}

static void Back_returns_the_way_you_came(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_ClockScreen);
    ui_open_now(&LIST);
    ui_open_now(&BUTTON);
    ui_open_now(&ui_ClockScreen);  /* Goes back, so List and Button are forgotten */
    ui_back();
    CHECK(ui_is_open(&ui_WelcomeScreen));
    ui_back();
    CHECK(ui_is_open(&ui_WelcomeScreen));
    for(int i = 0; i < 100; i++) {
        ui_open_now(&ui_ClockScreen);
        ui_open_now(&ui_WelcomeScreen);
    }
    ui_open(&ui_WelcomeScreen);
    wait(500);
}

static void Opening_during_a_slide(void)
{
    ui_open(&ui_ClockScreen);
    wait(50);
    ui_open(&ui_QuickSettingsScreen);
    wait(50);
    ui_open(&LIST);
    wait(50);
    ui_back();
    wait(50);
    ui_open(&ui_QuickSettingsScreen);
    wait(50);
    ui_back();
    ui_back();
    CHECK(ui_is_open(&ui_WelcomeScreen) && !ui_is_open(&ui_QuickSettingsScreen));
    swipe_without_waiting(280, 180, 80, 180);
    swipe_without_waiting(80, 180, 280, 180);
    swipe_without_waiting(180, 100, 180, 300);
    wait(500);
    ui_open_now(&ui_WelcomeScreen);
    CHECK(lv_obj_get_child_cnt(lv_layer_top()) == 0);
}

/* True if the display shows left, moved to the side by this many pixels, and right next to it */
static bool shows(lv_color_t left[H][W], lv_color_t right[H][W], int moved)
{
    for(int y = 0; y < H; y++) {
        if(memcmp(&s_shown[y][0], &left[y][moved], (W - moved) * sizeof(lv_color_t)) != 0) return false;
        if(memcmp(&s_shown[y][W - moved], &right[y][0], moved * sizeof(lv_color_t)) != 0) return false;
    }
    return true;
}

static void A_slide_shows_both_screens_as_they_are(void)
{
    static lv_color_t welcome[H][W], clock[H][W];
    ui_open_now(&ui_ClockScreen);
    wait(100);
    memcpy(clock, s_shown, sizeof(clock));
    ui_back();
    wait(500);
    memcpy(welcome, s_shown, sizeof(welcome));

    for(int back = 0; back < 2; back++) {
        if(back) ui_back();
        else ui_open(&ui_ClockScreen);
        int last = 0, positions = 0;
        for(int t = 0; t < 300; t += TICK_MS) {
            wait(TICK_MS);
            int moved = 0;
            while(moved <= W && !shows(welcome, clock, moved)) moved++;
            CHECK(moved <= W);  /* Nothing else may be visible, such as a gap between the pictures */
            if(moved != last) positions++;
            last = moved;
        }
        CHECK(last == (back ? 0 : W) && positions > 10);
    }
}

/* Runs first, because the very first slide starts from different positions than later ones */
static void The_overlay_slides_over_the_screen(void)
{
    static lv_color_t welcome[H][W], sliding[H][W];
    wait(100);
    memcpy(welcome, s_shown, sizeof(welcome));
    ui_open(&ui_QuickSettingsScreen);
    wait(100);
    memcpy(sliding, s_shown, sizeof(sliding));
    wait(400);
    int rows = 1;  /* How much of the overlay had come in from the top. s_shown is now the whole overlay */
    while(rows < H && (memcmp(sliding, s_shown[H - rows], (size_t)rows * sizeof(sliding[0])) != 0
                       || memcmp(sliding[rows], welcome[rows], (size_t)(H - rows) * sizeof(sliding[0])) != 0)) rows++;
    CHECK(rows < H);
    ui_back();
    wait(500);
    CHECK(memcmp(welcome, s_shown, sizeof(welcome)) == 0);
}

static void A_see_through_overlay_can_open_a_screen(void)
{
    ui_open(&DIALOG);
    CHECK(!lv_obj_has_flag(lv_obj_get_child(lv_layer_top(), 0), LV_OBJ_FLAG_HIDDEN));  /* Shown at once */
    wait(50);
    swipe(180, 180, 180, 180);
    CHECK(ui_is_open(&ui_ClockScreen) && !ui_is_open(&DIALOG));
    ui_back();
    wait(500);
}

static void Setters_and_names(void)
{
    ui_ClockScreen_set_time(1, 2);  /* Closed, so nothing happens */
    CHECK(ui_show_screen("ClockScreen") && ui_is_open(&ui_ClockScreen));
    CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_scr_act(), 0)), "--:--") == 0);
    ui_ClockScreen_set_time(0, 5);
    CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_scr_act(), 0)), "12:05") == 0);
    CHECK(ui_show_screen("QuickSettingsScreen") && ui_is_open(&ui_QuickSettingsScreen));
    CHECK(!ui_show_screen("NoSuchScreen"));
    CHECK(ui_show_screen("WelcomeScreen") && !ui_is_open(&ui_QuickSettingsScreen));
}

static void Fonts_have_accented_letters(void)
{
    const lv_font_t * fonts[] = { &ui_font_mogra_12, &ui_font_mogra_14, &ui_font_mogra_15, &ui_font_mogra_17,
                                  &ui_font_mogra_19, &ui_font_mogra_20, &ui_font_mogra_23, &ui_font_mogra_28,
                                  &ui_font_mogra_30, &ui_font_mogra_34, &ui_font_mogra_38, &ui_font_mogra_39,
                                  &ui_font_festive_79 };
    const char * text = "Az09!? \xC2\xA0"                          /* and a no-break space */
                        "ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÑÒÓÔÕÖØÙÚÛÜÝßàáâãäåæçèéêëìíîïñòóôõöøùúûüýÿ"
                        "ĀāĄąĆćČčĎďĐđĒēĘęĚěĪīŁłŃńŇňŌōŐőŒœŘřŚśŞşŠšŤťŪūŮůŰűŸŹźŻżŽž" "–—‘’“”•…€";
    for(size_t f = 0; f < sizeof(fonts) / sizeof(fonts[0]); f++) {
        uint32_t i = 0, letter;
        while((letter = _lv_txt_encoded_next(text, &i)) != 0) {
            lv_font_glyph_dsc_t glyph;
            if(!lv_font_get_glyph_dsc(fonts[f], &glyph, letter, 0) || glyph.is_placeholder) {
                printf("  font %d has no U+%04X\n", (int)f, (unsigned)letter);
                s_failures++;
            }
        }
    }
}

/* LVGL draws from the pointer the decoder returns. If it is the image's own data, nothing was copied. */
static void Images_are_not_copied(void)
{
    static const uint8_t pixels[4 * 4 * 3];
    const lv_img_cf_t formats[] = { LV_IMG_CF_ALPHA_8BIT, LV_IMG_CF_TRUE_COLOR, LV_IMG_CF_TRUE_COLOR_ALPHA };  /* All that png2lvgl.py makes */
    for(int i = 0; i < 3; i++) {
        const lv_img_dsc_t image = { .header.cf = formats[i], .header.w = 4, .header.h = 4,
                                     .data_size = sizeof(pixels), .data = pixels };
        lv_img_decoder_dsc_t decoded;
        CHECK(lv_img_decoder_open(&decoded, &image, lv_color_black(), 0) == LV_RES_OK && decoded.img_data == pixels);
        lv_img_decoder_close(&decoded);
    }
}

/* Draws the open screen into memory, as a slide does, and counts the pixels of this colour */
static int count_pixels(lv_color_t color)
{
    static lv_color_t pixels[W * H];
    lv_img_dsc_t picture;
    CHECK(lv_snapshot_take_to_buf(lv_scr_act(), LV_IMG_CF_TRUE_COLOR, &picture, pixels, sizeof(pixels)) == LV_RES_OK);
    int count = 0;
    for(int i = 0; i < W * H; i++) count += pixels[i].full == color.full;
    return count;
}

static void Curved_title_is_in_the_picture_and_follows_the_theme(void)
{
    const lv_color_t blue = ui_colors.text_blue, red = lv_color_hex(0xFF0000);
    ui_open_now(&ui_CurvedTitleTestScreens[3]);
    CHECK(ui_CurvedTitle_drawings == 1);
    CHECK(count_pixels(blue) > 500 && count_pixels(red) == 0);
    ui_colors.text_blue = red;
    ui_theme_apply();
    CHECK(count_pixels(red) > 500 && count_pixels(blue) == 0);
    ui_colors.text_blue = blue;
    ui_theme_apply();
    ui_open_now(&ui_WelcomeScreen);
    CHECK(ui_CurvedTitle_drawings == 0);
}

static int s_draws;

static void count_draw(lv_event_t * e)
{
    (void)e;
    s_draws++;
}

static void Curved_title_is_not_drawn_again_while_nothing_changes(void)
{
    ui_open_now(&ui_CurvedTitleTestScreens[3]);
    lv_obj_t * title = lv_obj_get_child(lv_scr_act(), 0);
    lv_obj_add_event_cb(title, count_draw, LV_EVENT_DRAW_MAIN, NULL);
    wait(100);
    CHECK(s_draws > 0);
    s_draws = 0;
    wait(5000);
    CHECK(s_draws == 0);
    ui_open_now(&ui_WelcomeScreen);
}

static void Curved_title_without_memory_is_straight(void)
{
    ui_CurvedTitle_no_memory = true;
    for(int i = 0; i < UI_CURVED_TITLE_TEST_COUNT; i++) {
        ui_open(&ui_CurvedTitleTestScreens[i]);
        wait(500);
        CHECK(ui_is_open(&ui_CurvedTitleTestScreens[i]) && ui_CurvedTitle_drawings == 0);
        CHECK(count_pixels(ui_colors.text_blue) > 200);
    }
    ui_CurvedTitle_no_memory = false;
    ui_open_now(&ui_WelcomeScreen);
}

static void create_wrong_title(lv_obj_t * screen)
{
    ui_CurvedTitle_create(screen, &(ui_curved_title_t){ .text = "Messagés", .style = &ui_style_text_title, .size = 28.125f,
                                                        .x = 98, .y = 16, .width = 164, .height = 100 });
}

static void Curved_title_reports_a_missing_letter(void)
{
    static const ui_screen_t wrong = { .name = "Wrong title", .create = create_wrong_title };
    s_expect_error = true;
    ui_open_now(&wrong);
    s_expect_error = false;
    CHECK(strstr(s_error, "Messagés") && strstr(s_error, "U+00E9") && strstr(s_error, "make_fonts.py 56"));
    CHECK(ui_CurvedTitle_drawings == 0 && count_pixels(ui_colors.text_blue) > 200);  /* The device shows it straight */
    ui_open_now(&ui_WelcomeScreen);
}

/* A touch that ends without LVGL sending RELEASED must not be remembered */
static void wait_release_on_press(lv_event_t * e)
{
    (void)e;
    lv_indev_wait_release(lv_indev_get_act());
}

static void create_top_button(lv_obj_t * screen)
{
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_set_size(button, W, 40);
    lv_obj_add_event_cb(button, wait_release_on_press, LV_EVENT_PRESSED, NULL);
}

static const ui_screen_t TOP_BUTTON = { .name = "TopButton", .create = create_top_button };

static void Touches_at_the_top_are_forgotten_when_they_end(void)
{
    ui_open(&TOP_BUTTON);
    wait(500);
    swipe(180, 20, 180, 20);
    swipe(180, 150, 180, 150);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));

    ui_open_now(&ui_ClockScreen);
    s_finger.point.x = 180;
    s_finger.point.y = 20;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(100);
    ui_open_now(&ui_WelcomeScreen);  /* Such as when an alarm rings, while the finger is lifted */
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(100);
    swipe(180, 150, 180, 150);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* The finger starts on the bare screen and moves over a list */
static void create_low_list(lv_obj_t * screen)
{
    create_list(screen);
    lv_obj_set_pos(s_list, 0, 40);
}

static const ui_screen_t LOW_LIST = { .name = "LowList", .create = create_low_list };

static void Pulling_down_from_above_a_list(void)
{
    ui_open(&LOW_LIST);
    wait(500);
    swipe(180, 10, 180, 200);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* Such as an error message. The finger is still on the screen below it */
static void An_overlay_that_opens_during_a_touch_stays(void)
{
    const int start_y[] = { 10, 100 };  /* At the top edge, and lower down */
    for(int i = 0; i < 2; i++) {
        ui_open_now(&ui_WelcomeScreen);
        s_finger.point.x = 180;
        s_finger.point.y = (lv_coord_t)start_y[i];
        s_finger.state = LV_INDEV_STATE_PRESSED;
        wait(100);
        ui_open(&DIALOG);
        swipe(180, start_y[i], 180, start_y[i] + 190);
        CHECK(ui_is_open(&DIALOG) && !ui_is_open(&ui_QuickSettingsScreen));
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- messages ---- */
static int s_yes, s_no;

static void on_closed(bool confirmed)
{
    if(confirmed) s_yes++;
    else s_no++;
}

static const ui_message_t ERROR_MESSAGE = { .title = "No SD card", .text = "Put in a card to play music.", .closed = on_closed };
static const ui_message_t QUESTION = { .title = "Factory reset?", .text = "This erases your settings.",
                                       .button = "Erase", .cancel = "Cancel", .closed = on_closed };
#define TAP(x, y)    swipe(x, y, x, y)
#define TAP_OK()     TAP(180, 276)
#define TAP_ERASE()  TAP(247, 276)
#define TAP_NO()     TAP(113, 276)

/* Opens it, and waits until it takes touches */
static void open_message(const ui_message_t * message)
{
    s_yes = s_no = 0;
    ui_MessageDialog_open(message);
    wait(600);
}

static void press(int x, int y)
{
    s_finger.point.x = (lv_coord_t)x;
    s_finger.point.y = (lv_coord_t)y;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(100);
}

static void lift(void)
{
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(200);
}

static void slide_slowly(int x, int y)
{
    while(s_finger.point.x != x || s_finger.point.y != y) {
        s_finger.point.x = (lv_coord_t)(s_finger.point.x + (s_finger.point.x < x) - (s_finger.point.x > x));
        s_finger.point.y = (lv_coord_t)(s_finger.point.y + (s_finger.point.y < y) - (s_finger.point.y > y));
        wait(20);
    }
}

static void Lifting_a_finger_does_not_touch_what_just_opened(void)
{
    /* The button covers the screen, and so does the finger's place on both overlays */
    ui_open_now(&BUTTON);
    wait(100);  /* LVGL places the widgets when it draws them */
    s_clicks = 0;
    press(180, 180);
    CHECK(lv_obj_has_state(lv_obj_get_child(lv_scr_act(), 0), LV_STATE_PRESSED));
    ui_open(&DIALOG);  /* Its button is under the finger */
    lift();
    CHECK(ui_is_open(&DIALOG) && ui_is_open(&BUTTON) && s_clicks == 0);
    TAP(180, 180);
    CHECK(!ui_is_open(&DIALOG));

    ui_open_now(&BUTTON);
    wait(100);
    press(247, 276);
    ui_MessageDialog_open(&QUESTION);
    wait(1000);
    lift();
    CHECK(ui_is_open(&ui_MessageDialog) && s_clicks == 0);
    CHECK(!lv_obj_has_state(lv_obj_get_child(lv_scr_act(), 0), LV_STATE_PRESSED));
    TAP_NO();
    CHECK(!ui_is_open(&ui_MessageDialog));

    TAP(180, 180);
    CHECK(s_clicks == 1);  /* The button still works */
    ui_open_now(&ui_WelcomeScreen);
}

static void A_message_answers_only_to_its_own_taps(void)
{
    open_message(&QUESTION);
    TAP(180, 40);
    TAP(180, 220);
    SWIPE_DOWN();
    SWIPE_LEFT();
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_MessageDialog) && !ui_is_open(&ui_QuickSettingsScreen) && s_yes + s_no == 0);
    TAP_ERASE();
    CHECK(!ui_is_open(&ui_MessageDialog) && s_yes == 1 && s_no == 0);

    open_message(&QUESTION);
    TAP_NO();
    CHECK(!ui_is_open(&ui_MessageDialog) && s_yes == 0 && s_no == 1);
    open_message(&QUESTION);
    SWIPE_UP();
    CHECK(!ui_is_open(&ui_MessageDialog) && s_yes == 0 && s_no == 1);
    open_message(&ERROR_MESSAGE);
    TAP_OK();
    CHECK(!ui_is_open(&ui_MessageDialog) && s_yes + s_no == 1);

    /* A tap meant for what was there before, such as a key of the keyboard */
    s_yes = s_no = 0;
    ui_MessageDialog_open(&QUESTION);
    wait(200);
    press(247, 276);
    wait(1000);
    lift();
    CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
    TAP_ERASE();
    CHECK(s_yes == 1);
}

static void Only_errors_close_by_themselves(void)
{
    open_message(&ERROR_MESSAGE);  /* 38 letters, so 4 + 38 * 0.07 = 6.7 seconds */
    wait(5500);
    CHECK(ui_is_open(&ui_MessageDialog));
    wait(1500);
    CHECK(!ui_is_open(&ui_MessageDialog) && s_no == 1);

    ui_message_t longer = ERROR_MESSAGE;
    longer.text = "The file is damaged or has a format that this speaker does not know. The next song plays now.";
    open_message(&longer);
    wait(9500);
    CHECK(ui_is_open(&ui_MessageDialog));
    wait(2000);
    CHECK(!ui_is_open(&ui_MessageDialog));

    open_message(&QUESTION);
    wait(3600 * 1000);
    CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
    TAP_NO();
    CHECK(s_no == 1);
}

static void An_error_that_closes_under_a_finger_presses_nothing(void)
{
    ui_open_now(&BUTTON);
    s_clicks = 0;
    open_message(&ERROR_MESSAGE);
    press(180, 100);
    wait(8000);
    CHECK(!ui_is_open(&ui_MessageDialog));
    lift();
    CHECK(s_clicks == 0);
    ui_open_now(&ui_WelcomeScreen);
}

/* Such as the keyboard, whose text is lost if it closes */
static lv_obj_t * s_typing;
static int s_typing_lost;

static void create_typing(lv_obj_t * screen)
{
    s_typing = lv_label_create(screen);
    lv_label_set_text(s_typing, "typed");
}

static void destroy_typing(void) { s_typing_lost++; }

static const ui_screen_t TYPING = { .name = "Typing", .create = create_typing, .destroy = destroy_typing, .overlay = true };

static void A_message_leaves_what_is_below_as_it_was(void)
{
    ui_open_now(&ui_ClockScreen);
    ui_open_now(&TYPING);
    lv_label_set_text(s_typing, "Blue7");
    const uint32_t round_layer = lv_obj_get_child_cnt(lv_layer_top());
    for(int i = 0; i < 3; i++) {
        open_message(i == 1 ? &ERROR_MESSAGE : &QUESTION);
        CHECK(ui_is_open(&TYPING) && ui_is_open(&ui_ClockScreen) && ui_is_open(&ui_MessageDialog));
        if(i == 0) TAP_ERASE();
        else if(i == 1) wait(10000);
        else SWIPE_UP();
        CHECK(ui_is_open(&TYPING) && !ui_is_open(&ui_MessageDialog) && s_typing_lost == 0);
        CHECK(strcmp(lv_label_get_text(s_typing), "Blue7") == 0 && lv_obj_get_child_cnt(lv_layer_top()) == round_layer);
    }
    SWIPE_UP();  /* Swipes go to the overlay again */
    CHECK(s_typing_lost == 1 && ui_is_open(&ui_ClockScreen));
    ui_open_now(&ui_WelcomeScreen);
}

static int s_warnings_closed;
static void on_warning_closed(void) { s_warnings_closed++; }

static void open_warning(int percent)
{
    CHECK(ui_LowBatteryScreen_open(percent, false, on_warning_closed));
    wait(600);
}

static void A_low_battery_warning_closes_on_a_tap_or_a_swipe(void)
{
    ui_open_now(&BUTTON);
    ui_open_now(&TYPING);
    s_typing_lost = s_clicks = s_warnings_closed = 0;

    open_warning(20);
    TAP(180, 130);  /* On the battery picture */
    CHECK(!ui_is_open(&ui_LowBatteryScreen) && s_warnings_closed == 1);
    open_warning(10);
    SWIPE_DOWN();  /* Neither closes it nor opens quick settings */
    SWIPE_LEFT();
    CHECK(ui_is_open(&ui_LowBatteryScreen) && !ui_is_open(&ui_QuickSettingsScreen));
    SWIPE_UP();
    CHECK(!ui_is_open(&ui_LowBatteryScreen) && s_warnings_closed == 2);
    open_warning(10);
    SWIPE_RIGHT();
    CHECK(!ui_is_open(&ui_LowBatteryScreen) && s_warnings_closed == 3);
    CHECK(ui_is_open(&TYPING) && ui_is_open(&BUTTON) && s_typing_lost == 0 && s_clicks == 0);

    /* A tap meant for what was there before */
    ui_LowBatteryScreen_open(10, false, NULL);
    wait(100);
    TAP(180, 180);
    CHECK(ui_is_open(&ui_LowBatteryScreen));
    wait(600);
    TAP(180, 180);
    CHECK(!ui_is_open(&ui_LowBatteryScreen));

    /* It waits for a message, which may be a question */
    open_message(&QUESTION);
    CHECK(!ui_LowBatteryScreen_open(10, false, NULL));
    CHECK(ui_is_open(&ui_MessageDialog) && !ui_is_open(&ui_LowBatteryScreen));
    TAP_NO();
    SWIPE_UP();
    ui_open_now(&ui_WelcomeScreen);
}

static void The_good_night_screen_cannot_be_closed(void)
{
    open_message(&QUESTION);
    CHECK(ui_LowBatteryScreen_open(3, true, on_warning_closed));
    CHECK(ui_is_open(&ui_LowBatteryScreen) && !ui_is_open(&ui_MessageDialog));
    s_warnings_closed = 0;
    wait(600);
    TAP(180, 180);
    TAP_ERASE();
    SWIPE_UP();
    SWIPE_RIGHT();
    SWIPE_DOWN();
    wait(10000);
    CHECK(ui_is_open(&ui_LowBatteryScreen) && s_yes + s_no == 0 && s_warnings_closed == 0);
    ui_close_message();  /* The device would be asleep by now */
}

static void A_message_during_a_slide(void)
{
    ui_open(&ui_ClockScreen);
    wait(50);
    open_message(&QUESTION);
    CHECK(ui_is_open(&ui_MessageDialog) && ui_is_open(&ui_ClockScreen));
    TAP_NO();
    CHECK(!ui_is_open(&ui_MessageDialog) && lv_obj_get_child_cnt(lv_scr_act()) == 6);  /* The clock, not the stage */

    /* While an overlay slides in, and then while it slides out */
    ui_open(&ui_QuickSettingsScreen);
    wait(50);
    open_message(&QUESTION);
    CHECK(lv_obj_get_child_cnt(lv_layer_top()) == 2);
    TAP_NO();
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && !lv_obj_has_flag(lv_obj_get_child(lv_layer_top(), 0), LV_OBJ_FLAG_HIDDEN));
    ui_back();
    wait(50);
    open_message(&QUESTION);
    TAP_NO();
    CHECK(!ui_is_open(&ui_QuickSettingsScreen) && lv_obj_get_child_cnt(lv_layer_top()) == 0);

    /* The other way round: something slides while a message is open */
    open_message(&QUESTION);
    ui_back();
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen) && ui_is_open(&ui_MessageDialog));
    TAP_NO();
    CHECK(!ui_is_open(&ui_MessageDialog));
}

static void An_alarm_opens_above_a_message(void)
{
    open_message(&ERROR_MESSAGE);
    ui_open(&TYPING);
    wait(60 * 1000);
    lv_obj_t * top = lv_obj_get_child(lv_layer_top(), -1);
    CHECK(ui_is_open(&TYPING) && lv_obj_get_child(top, 0) == s_typing && !lv_obj_has_flag(top, LV_OBJ_FLAG_HIDDEN));
    CHECK(ui_is_open(&ui_MessageDialog));  /* Nobody could read it yet */
    SWIPE_UP();
    CHECK(!ui_is_open(&TYPING) && ui_is_open(&ui_MessageDialog));
    wait(8000);
    CHECK(!ui_is_open(&ui_MessageDialog));
}

static void Sliding_off_a_button_answers_nothing(void)
{
    const int to[][2] = { {113, 276}, {247, 200}, {330, 276}, {180, 276} };
    for(int i = 0; i < 4; i++) {
        for(int back = 0; back < 2; back++) {
            open_message(&QUESTION);
            press(247, 276);
            slide_slowly(to[i][0], to[i][1]);
            if(back) slide_slowly(247, 276);
            lift();
            CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
            TAP_NO();
            CHECK(s_no == 1);
        }
    }
    /* A finger may move on the button */
    open_message(&QUESTION);
    press(200, 265);
    slide_slowly(230, 285);
    lift();
    CHECK(s_yes == 1);
}

/* Its stop button is above Erase */
static void stop_alarm(lv_event_t * e)
{
    (void)e;
    ui_back();
}

static void create_alarm(lv_obj_t * screen)
{
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_set_pos(button, 100, 240);
    lv_obj_set_size(button, 220, 70);
    lv_obj_add_event_cb(button, stop_alarm, LV_EVENT_CLICKED, NULL);
}

static const ui_screen_t ALARM = { .name = "Alarm", .create = create_alarm, .overlay = true };

static void An_alarm_that_closes_above_a_question_answers_nothing(void)
{
    /* By itself, under a finger that rests on its button */
    open_message(&QUESTION);
    ui_open(&ALARM);
    wait(1000);
    press(247, 276);
    ui_back();
    wait(1000);
    lift();
    CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);

    /* By a double tap, at several speeds */
    for(int pause = 40; pause <= 440; pause += 40) {
        ui_open(&ALARM);
        wait(1000);
        press(247, 276);
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait((uint32_t)pause);
        CHECK(!ui_is_open(&ALARM));
        press(247, 276);
        lift();
        CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
    }

    /* While a finger is on Erase, or was just lifted from it */
    for(int lifted = 0; lifted < 2; lifted++) {
        wait(600);
        press(247, 276);
        if(lifted) {
            s_finger.state = LV_INDEV_STATE_RELEASED;
            wait(50);
        }
        ui_open(&ALARM);
        wait(50);
        ui_back();
        lift();
        CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
    }
    wait(600);
    TAP_ERASE();
    CHECK(s_yes == 1);
}

static void A_missed_read_is_not_a_lifted_finger(void)
{
    /* The finger was there before the question */
    s_yes = s_no = 0;
    press(247, 276);
    ui_MessageDialog_open(&QUESTION);
    for(int misses = 1; misses <= 3; misses++) {
        wait(1000);
        s_reads_to_miss = misses;
    }
    wait(1000);
    lift();
    CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);

    /* A swipe that seems to start later is no answer either */
    press(247, 340);
    ui_MessageDialog_close();
    s_no = 0;
    ui_MessageDialog_open(&QUESTION);
    wait(1000);
    s_reads_to_miss = 1;
    wait(100);
    swipe(247, 340, 247, 100);
    CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);

    /* Missed reads do not spoil a tap, and do not end it */
    for(int misses = 1; misses <= 3; misses++) {
        open_message(&QUESTION);
        press(247, 276);
        s_reads_to_miss = misses;
        wait(300);
        CHECK(ui_is_open(&ui_MessageDialog));
        lift();
        CHECK(s_yes == 1);
    }

    /* The finger that woke the display rests on Erase, and is missed just before and after the UI task was busy */
    open_message(&QUESTION);
    set_light(UI_LIGHT_OFF);
    wait(1000);
    press(247, 276);
    CHECK(s_light == UI_LIGHT_ON);
    wait(1000);
    s_reads_to_miss = 2;
    while(s_reads_to_miss == 2) wait(TICK_MS);
    lv_tick_inc(150);
    wait(1000);
    CHECK(s_reads_to_miss == 0);
    lift();
    CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
    TAP_ERASE();
    CHECK(s_yes == 1);
}

static void A_display_that_dims_or_turns_off_answers_nothing(void)
{
    static const ui_light_t LIGHTS[] = { UI_LIGHT_DIMMED, UI_LIGHT_OFF };
    for(int i = 0; i < 2; i++) {
        /* The finger rests on Erase, or was just lifted from it */
        for(int lifted = 0; lifted < 2; lifted++) {
            open_message(&QUESTION);
            press(247, 276);
            if(lifted) {
                s_finger.state = LV_INDEV_STATE_RELEASED;
                wait(50);
            }
            set_light(LIGHTS[i]);
            wait(1000);
            CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
            lift();
            CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0 && s_light == LIGHTS[i]);

            /* A tap wakes it, and a second one that follows at once is too early */
            press(247, 276);
            s_finger.state = LV_INDEV_STATE_RELEASED;
            wait(150);
            CHECK(s_light == UI_LIGHT_ON);
            press(247, 276);
            lift();
            CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
            wait(500);
            TAP_ERASE();
            CHECK(!ui_is_open(&ui_MessageDialog) && s_yes == 1 && s_no == 0);
        }

        /* It turns on again at once, while the finger stays */
        open_message(&QUESTION);
        press(247, 276);
        set_light(LIGHTS[i]);
        if(i) wait(TICK_MS);
        set_light(UI_LIGHT_ON);
        wait(1000);
        lift();
        CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);

        /* It is turned on by something else, just before a tap */
        set_light(LIGHTS[i]);
        wait(1000);
        set_light(UI_LIGHT_ON);
        wait(200);
        TAP_ERASE();
        CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0);
        TAP_NO();
        CHECK(s_no == 1);

        /* A question waits for as long as it takes */
        open_message(&QUESTION);
        set_light(LIGHTS[i]);
        wait(3600 * 1000);
        CHECK(ui_is_open(&ui_MessageDialog) && s_yes + s_no == 0 && s_light == LIGHTS[i]);
        set_light(UI_LIGHT_ON);
        wait(600);
        TAP_NO();
        CHECK(s_no == 1);
    }
}

static void An_error_waits_while_the_display_is_off(void)
{
    open_message(&ERROR_MESSAGE);  /* 6.7 seconds */
    wait(5500);
    set_light(UI_LIGHT_OFF);
    wait(3600 * 1000);
    CHECK(ui_is_open(&ui_MessageDialog));
    set_light(UI_LIGHT_ON);
    wait(6000);  /* All of its time again */
    CHECK(ui_is_open(&ui_MessageDialog));
    wait(1500);
    CHECK(!ui_is_open(&ui_MessageDialog));

    open_message(&ERROR_MESSAGE);
    set_light(UI_LIGHT_DIMMED);  /* That can be read */
    wait(7000);
    CHECK(!ui_is_open(&ui_MessageDialog));
    set_light(UI_LIGHT_ON);

    /* A message that opens while it is off, before the display has woken */
    set_light(UI_LIGHT_OFF);
    wait(100);
    open_message(&ERROR_MESSAGE);
    wait(10000);
    CHECK(ui_is_open(&ui_MessageDialog));
    set_light(UI_LIGHT_ON);
    wait(600);
    TAP_OK();
    CHECK(!ui_is_open(&ui_MessageDialog));
}

/* A user, a touch panel, alarms, messages and a display that do anything at any time. What is true is remembered here, apart from
 * what the dialog believes, and every yes must agree with it. */
static uint32_t s_random = 1;
static uint32_t s_uncovered;
static bool s_is_covered;
static ui_light_t s_light_before;
static int s_random_yes, s_random_no, s_wrong;
static bool s_asking;

static int choose(int choices)
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    return (int)(s_random % (uint32_t)choices);
}

static void open_any(void);

static void on_any_closed(bool confirmed)
{
    if(s_asking && confirmed) {
        s_random_yes++;
        /* A touch that no read has seen yet does not count. Up to 3 reads fail, so that can take
         * 120 ms, and s_uncovered can be a tick late */
        const touch_t * touch = s_touch.seen ? &s_touch : &s_touch_before;
        const bool lifted = s_finger.state == LV_INDEV_STATE_RELEASED || !s_touch.seen;
        const bool in_time = (int32_t)(touch->went_down - s_uncovered) >= 500 - 120 - TICK_MS;
        if(!lifted || touch->left_erase || s_is_covered || !in_time || s_light != UI_LIGHT_ON) {
            s_wrong++;
            printf("  wrong: lifted %d, left the button %d, covered %d, %d ms after it was visible\n", lifted, touch->left_erase,
                   s_is_covered, (int)(touch->went_down - s_uncovered));
        }
    }
    else if(s_asking) s_random_no++;
    if(choose(2)) open_any();  /* The next in the queue */
}

static void open_any(void)
{
    if(ui_is_open(&ui_MessageDialog)) return;
    s_asking = choose(4) != 0;
    ui_message_t message = s_asking ? QUESTION : ERROR_MESSAGE;
    message.closed = on_any_closed;
    ui_MessageDialog_open(&message);
    s_is_covered = false;
    s_uncovered = lv_tick_get();
}

static void step(void)
{
    wait(TICK_MS);
    if(s_is_covered && !ui_is_open(&ALARM)) {
        s_is_covered = false;
        s_uncovered = lv_tick_get();
    }
    if(s_light == UI_LIGHT_ON && s_light_before != UI_LIGHT_ON) s_uncovered = lv_tick_get();
    s_light_before = s_light;
}

static void open_alarm(void)
{
    if(ui_is_open(&ALARM)) return;
    ui_open(&ALARM);
    s_is_covered = ui_is_open(&ui_MessageDialog);
}

static void Only_a_clean_tap_says_yes_whatever_happens(void)
{
    static const ui_screen_t * const BELOW[] = { &ui_WelcomeScreen, &ui_ClockScreen, &BUTTON };
    int taps = 0, x_speed = 0, y_speed = 0, stays = 0;
    s_random_yes = s_random_no = s_wrong = 0;
    ui_open_now(&ui_WelcomeScreen);
    for(int i = 0; i < 400000; i++) {
        /* The finger goes down mostly near Erase, stays 40 ms to 2 s, and moves slowly, fast or not at all */
        if(stays-- <= 0) {
            const bool down = s_finger.state == LV_INDEV_STATE_RELEASED;
            stays = 4 + choose(choose(2) ? 20 : 200);
            if(down) {
                s_finger.point.x = (lv_coord_t)(choose(4) ? 170 + choose(160) : choose(W));
                s_finger.point.y = (lv_coord_t)(choose(4) ? 240 + choose(70) : choose(H));
                const int speed = choose(3);
                x_speed = speed ? choose(2 * speed * speed + 1) - speed * speed : 0;
                y_speed = speed ? choose(2 * speed * speed + 1) - speed * speed : 0;
                if(s_touch.seen) s_touch_before = s_touch;
                s_touch = (touch_t){ .went_down = lv_tick_get() };
            }
            s_finger.state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        }
        else if(s_finger.state == LV_INDEV_STATE_PRESSED && i % 3 == 0) {
            s_finger.point.x = (lv_coord_t)LV_CLAMP(0, s_finger.point.x + x_speed, W - 1);
            s_finger.point.y = (lv_coord_t)LV_CLAMP(0, s_finger.point.y + y_speed, H - 1);
        }
        /* Never more than 3 reads fail in a row. The UI task is sometimes busy, but not at the same time */
        if(choose(60) == 0 && !s_last_read_missed && !s_was_busy) s_reads_to_miss = 1 + choose(3);
        if(choose(150) == 0 && !s_last_read_missed && s_reads_to_miss == 0) {
            lv_tick_inc((uint32_t)choose(600));
            s_was_busy = true;
        }
        if(choose(80) == 0) open_any();
        /* One of these at a time, because an alarm that closes before it was drawn covers nothing */
        if(choose(200) == 0) open_alarm();
        else if(choose(100) == 0 && ui_is_open(&ALARM)) ui_back();
        else if(choose(500) == 0) ui_open(BELOW[choose(3)]);
        /* A display that is on again before anybody saw it off was never off */
        if(choose(600) == 0) set_light(choose(3) ? UI_LIGHT_OFF : UI_LIGHT_DIMMED);
        else if(s_light != UI_LIGHT_ON && choose(300) == 0) set_light(UI_LIGHT_ON);
        step();

        /* Now and then things calm down, and then a clean tap must work, also when some reads fail */
        if(i % 400 == 0) {
            s_finger.state = LV_INDEV_STATE_RELEASED;
            s_reads_to_miss = 0;
            set_light(UI_LIGHT_ON);
            wait(500);
            if(ui_is_open(&ALARM)) ui_back();
            while(ui_is_open(&ui_MessageDialog)) ui_MessageDialog_close();
            const int yes = s_yes;
            ui_MessageDialog_open(&QUESTION);
            wait(700);
            press(190 + choose(114), 256 + choose(40));
            CHECK(s_yes == yes);
            s_reads_to_miss = choose(4);
            wait((uint32_t)choose(1000));
            CHECK(s_yes == yes && ui_is_open(&ui_MessageDialog));
            s_finger.state = LV_INDEV_STATE_RELEASED;
            wait(250);
            CHECK(s_yes == yes + 1 && !ui_is_open(&ui_MessageDialog));
            taps++;
            stays = 0;
        }
    }
    s_finger.state = LV_INDEV_STATE_RELEASED;
    s_reads_to_miss = 0;
    set_light(UI_LIGHT_ON);
    wait(500);
    while(ui_is_open(&ui_MessageDialog)) ui_MessageDialog_close();
    ui_open_now(&ui_WelcomeScreen);
    wait(500);
    printf("  %d clean taps, and %d yes and %d no at random\n", taps, s_random_yes, s_random_no);
    CHECK(s_wrong == 0);
    CHECK(s_random_yes > 50 && s_random_no > 50);  /* The test means something */
}

/* Names of files can be anything */
static void Strange_texts_do_no_harm(void)
{
    static const char * const texts[] = { "", " ", "\n", "\n\n\n\n\n\n", "ends in a space ", "\xC3", "cut \xE2\x82", "\xFF\xFE \x80",
                                          "OneWordThatIsSoLongThatItDoesNotFitOnOneLineAndHasNoPlaceToBreakItAnywhere" };
    for(size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
        open_message(&(ui_message_t){ .title = texts[i], .text = texts[i], .button = texts[i], .cancel = texts[i], .closed = on_closed });
        TAP_ERASE();
        CHECK(s_yes == 1);
    }
    open_message(&(ui_message_t){0});
    TAP_OK();
    CHECK(!ui_is_open(&ui_MessageDialog));
}

/* As UiTask.cpp does with messages that wait */
static int s_waiting;

static void open_next(bool confirmed)
{
    on_closed(confirmed);
    if(s_waiting-- <= 0) return;
    ui_message_t next = s_waiting % 2 ? ERROR_MESSAGE : QUESTION;
    next.closed = open_next;
    if(s_waiting % 7 == 0) next.text = "A text that is much longer than the four lines that fit on the screen, so that LVGL "
                                           "has to cut it off and put dots at the end, for which it needs some memory too";
    ui_MessageDialog_open(&next);
}

static void Hundreds_of_messages_lose_no_memory(void)
{
    lv_mem_monitor_t before, after;
    for(int round = 0; round < 2; round++) {  /* The first may allocate things that are kept */
        lv_mem_monitor(&before);
        s_yes = s_no = 0;
        s_waiting = 500;
        open_next(false);
        for(int i = 0; i < 500; i++) {
            CHECK(ui_is_open(&ui_MessageDialog));
            wait(600);
            if(i % 3 == 0) SWIPE_UP();
            else TAP(200, 276);  /* On both main buttons */
        }
        CHECK(!ui_is_open(&ui_MessageDialog) && s_yes == 333 && s_no == 168);
        lv_mem_monitor(&after);
    }
    printf("  %d blocks and %d bytes more in use\n", (int)(after.used_cnt - before.used_cnt), (int)(before.free_size - after.free_size));
    CHECK(after.used_cnt == before.used_cnt && after.free_size == before.free_size);
}

/* A drawing area over the whole screen, and one over the left half */
static int s_drawn;

static void on_draw(lv_event_t * e)
{
    (void)e;
    s_drawn++;
}

static lv_obj_t * add_drawing_area(lv_obj_t * screen, int width)
{
    lv_obj_t * area = lv_obj_create(screen);
    lv_obj_set_size(area, (lv_coord_t)width, H);
    lv_obj_clear_flag(area, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(area, on_draw, LV_EVENT_PRESSING, NULL);
    return area;
}

static void create_drawing(lv_obj_t * screen)
{
    lv_obj_t * inside = lv_obj_create(add_drawing_area(screen, W));
    lv_obj_set_size(inside, 100, 100);  /* Part of the drawing area, so protected too */
    lv_obj_add_flag(inside, LV_OBJ_FLAG_EVENT_BUBBLE);
}

static void create_half_drawing(lv_obj_t * screen) { add_drawing_area(screen, W / 2); }

static const ui_screen_t DRAWING = { .name = "Drawing", .create = create_drawing };
static const ui_screen_t HALF_DRAWING = { .name = "HalfDrawing", .create = create_half_drawing };

static void Dragging_a_widget_that_opted_out_is_not_a_swipe(void)
{
    ui_open(&DRAWING);
    wait(500);
    s_drawn = 0;
    swipe(180, 10, 180, 300);
    CHECK(ui_is_open(&DRAWING) && !ui_is_open(&ui_QuickSettingsScreen) && s_drawn >= 10);
    swipe(60, 30, 60, 300);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    SWIPE_DOWN();
    SWIPE_RIGHT();
    CHECK(ui_is_open(&DRAWING) && !ui_is_open(&ui_QuickSettingsScreen));

    ui_open_now(&HALF_DRAWING);
    wait(100);  /* LVGL places the widgets when it draws them */
    swipe(90, 10, 90, 300);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    swipe(270, 10, 270, 300);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- the keyboard ---- */
static char s_typed[UI_KEYBOARD_MAX_LENGTH + 1];
static int s_confirmed;

static void on_confirmed(const char * text)
{
    s_confirmed++;
    lv_snprintf(s_typed, sizeof(s_typed), "%s", text);
    CHECK(!ui_is_open(&ui_KeyboardScreen));
}

static void open_keyboard(const char * text, int max_length, bool password)
{
    s_confirmed = 0;
    s_typed[0] = '\0';
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "Prompt", .text = text, .max_length = (uint16_t)max_length,
                                             .password = password, .confirmed = on_confirmed });
    wait(500);
    CHECK(ui_is_open(&ui_KeyboardScreen));
}

static void tap(int x, int y)
{
    s_finger.point.x = (lv_coord_t)x;
    s_finger.point.y = (lv_coord_t)y;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(50);
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(50);
}

#define TAP_SHIFT()  tap(48, 248)
#define TAP_DELETE() tap(300, 248)
#define TAP_PAGE()   tap(120, 308)
#define TAP_SPACE()  tap(183, 308)
#define TAP_SHOW()   tap(272, 43)
#define TAP_CANCEL() tap(87, 43)
#define TAP_RETURN() do { tap(246, 308); wait(500); } while(0)

static lv_obj_t * find_key(char character)
{
    lv_obj_t * screen = lv_obj_get_child(lv_layer_top(), 0);
    for(uint32_t i = 0; screen && i < lv_obj_get_child_cnt(screen); i++) {
        lv_obj_t * obj = lv_obj_get_child(screen, (int32_t)i);
        if(!lv_obj_check_type(obj, &lv_label_class) || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) continue;
        const char * text = lv_label_get_text(obj);
        if(text[0] == character && text[1] == '\0') return obj;
    }
    return NULL;
}

/* What the user reads above the keys */
static const char * shown_text(void)
{
    lv_obj_t * screen = lv_obj_get_child(lv_layer_top(), 0);
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(screen); i++) {
        lv_obj_t * obj = lv_obj_get_child(screen, (int32_t)i);
        if(lv_obj_get_child_cnt(obj) == 2) return lv_label_get_text(lv_obj_get_child(obj, 0));
    }
    return "";
}

static void type(const char * text)
{
    for(; *text; text++) {
        if(*text == ' ') {
            TAP_SPACE();
            continue;
        }
        lv_obj_t * key = find_key(*text);
        for(int i = 0; !key && i < 4; i++) {  /* Look on the other pages */
            if(i % 2 == 0) TAP_SHIFT();
            else TAP_PAGE();
            key = find_key(*text);
        }
        if(!key) {
            printf("  no key types '%c'\n", *text);
            s_failures++;
            continue;
        }
        tap((key->coords.x1 + key->coords.x2) / 2, (key->coords.y1 + key->coords.y2) / 2);
    }
}

static void Keyboard_types_every_password_character(void)
{
    char all[96] = "";
    for(int i = 0; i < 95; i++) all[i] = (char)(' ' + i);
    open_keyboard(NULL, 127, true);
    type(all);
    TAP_RETURN();
    CHECK(s_confirmed == 1 && strcmp(s_typed, all) == 0);
    CHECK(!ui_is_open(&ui_KeyboardScreen) && ui_is_open(&ui_WelcomeScreen));
}

static void Keyboard_stops_at_the_maximum_length(void)
{
    open_keyboard(NULL, 5, false);
    type("abcdefg");
    TAP_RETURN();
    CHECK(strcmp(s_typed, "abcde") == 0);
    open_keyboard("abcdefg", 5, false);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "abcde") == 0);
    open_keyboard(NULL, 0, false);  /* As long as possible */
    for(int i = 0; i < UI_KEYBOARD_MAX_LENGTH + 3; i++) TAP_SPACE();
    TAP_RETURN();
    CHECK(strlen(s_typed) == UI_KEYBOARD_MAX_LENGTH);
}

static void Keyboard_hides_and_shows_a_password(void)
{
    open_keyboard(NULL, 63, true);
    type("aB1");
    CHECK(strcmp(shown_text(), "•••") == 0);
    TAP_SHOW();
    CHECK(strcmp(shown_text(), "aB1") == 0);
    TAP_SHOW();
    CHECK(strcmp(shown_text(), "•••") == 0);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "aB1") == 0);
}

/* The end of the text and the cursor stay inside the field */
static void Keyboard_shows_the_end_of_long_text(void)
{
    open_keyboard(NULL, 63, false);
    for(int i = 0; i < 62; i++) {
        TAP_SPACE();
        lv_obj_t * screen = lv_obj_get_child(lv_layer_top(), 0), * field = NULL;
        for(uint32_t c = 0; c < lv_obj_get_child_cnt(screen); c++) {
            if(lv_obj_get_child_cnt(lv_obj_get_child(screen, (int32_t)c)) == 2) field = lv_obj_get_child(screen, (int32_t)c);
        }
        const lv_area_t * label = &lv_obj_get_child(field, 0)->coords, * cursor = &lv_obj_get_child(field, 1)->coords;
        CHECK(cursor->x1 == label->x2 + 1 && cursor->x2 <= field->coords.x2);
        CHECK(label->x1 >= field->coords.x1 || cursor->x2 >= field->coords.x2 - 2);
    }
    TAP_CANCEL();
    wait(500);
}

/* Without anything black, unlike the real screens */
static void create_nothing(lv_obj_t * screen) { (void)screen; }

static const ui_screen_t EMPTY = { .name = "Empty", .create = create_nothing };

/* The pictures of the last slide. They stay in memory after it */
static const lv_color_t * s_pictures[2];

static void find_pictures(void)
{
    for(int i = 0; i < 2; i++) s_pictures[i] = ui_screen_picture(i);
}

static int count_pixels_in(const lv_color_t * pixels, const lv_area_t * area, lv_color_t color)
{
    int count = 0;
    for(int y = area->y1; y <= area->y2; y++) {
        for(int x = area->x1; x <= area->x2; x++) count += pixels[y * W + x].full == color.full;
    }
    return count;
}

/* Text and the key preview are black. Nothing else in these places is */
static void check_no_picture_has_the_password(void)
{
    const lv_area_t field = { 48, 54, 311, 79 }, preview = { 52, 53, 95, 102 };
    for(int i = 0; i < 2; i++) {
        CHECK(count_pixels_in(s_pictures[i], &field, ui_colors.text) == 0);
        CHECK(count_pixels_in(s_pictures[i], &preview, ui_colors.text) == 0);
    }
}

static void A_password_is_never_in_the_pictures(void)
{
    const lv_area_t key = { 20, 107, 44, 154 }, field = { 48, 54, 311, 79 };  /* Q */
    find_pictures();

    /* Text that is no secret does slide, which proves that this test looks in the right place */
    open_keyboard("secret", 63, false);
    ui_open(&EMPTY);
    CHECK(count_pixels_in(s_pictures[0], &key, ui_colors.key) > 100);
    CHECK(count_pixels_in(s_pictures[0], &field, ui_colors.text) > 100);
    wait(500);
    ui_open_now(&ui_WelcomeScreen);

    for(int i = 0; i < 9; i++) {
        /* The last three have a message: it closed again, it is open, or it is open while something else is below */
        const int way = i < 6 ? i : 4;
        ui_KeyboardScreen_open(&(ui_keyboard_t){ .text = "secret", .password = true });
        check_no_picture_has_the_password();  /* Sliding in */
        wait(500);
        TAP_SHOW();
        CHECK(strcmp(shown_text(), "secret") == 0);
        if(i >= 6) {
            open_message(&QUESTION);
            check_no_picture_has_the_password();
            if(i == 6) TAP_NO();
            if(i == 8) ui_open(&ui_QuickSettingsScreen);
            check_no_picture_has_the_password();
        }
        if(way == 0) TAP_CANCEL();
        if(way == 1) swipe(180, 70, 180, 5);
        if(way == 2) TAP_RETURN();
        if(way == 3) ui_open(&ui_QuickSettingsScreen);  /* Another overlay, such as a message */
        if(way == 4) ui_open(&EMPTY);          /* Such as when an alarm rings */
        if(way == 5) {
            s_finger.point.x = 32;  /* The same, while Q is pressed */
            s_finger.point.y = 130;
            s_finger.state = LV_INDEV_STATE_PRESSED;
            wait(100);
            ui_open(&EMPTY);
            CHECK(count_pixels_in(s_pictures[0], &key, ui_colors.key) < 100);
        }
        CHECK(!ui_is_open(&ui_KeyboardScreen));
        check_no_picture_has_the_password();
        wait(500);
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait(50);
        ui_MessageDialog_close();
        check_no_picture_has_the_password();
        ui_open_now(&ui_WelcomeScreen);
    }
}

static void Closing_the_keyboard_cancels_and_wipes(void)
{
    for(int way = 0; way < 4; way++) {
        open_keyboard(NULL, 63, true);
        TAP_SHOW();
        type("secret");
        const char * text = shown_text();  /* The keyboard's own memory, not a copy */
        CHECK(strcmp(text, "secret") == 0);
        if(way == 0) TAP_CANCEL();
        if(way == 1) swipe(180, 70, 180, 5);
        if(way == 2) ui_open(&ui_ClockScreen);  /* Such as when an alarm rings */
        if(way == 3) TAP_RETURN();
        wait(500);
        CHECK(!ui_is_open(&ui_KeyboardScreen) && s_confirmed == (way == 3));
        for(int i = 0; i < 6; i++) CHECK(text[i] == '\0');
        ui_open_now(&ui_WelcomeScreen);
    }
    open_keyboard(NULL, 63, false);
    CHECK(shown_text()[0] == '\0');
    TAP_CANCEL();
    wait(500);
}

static void Keyboard_deletes(void)
{
    open_keyboard("abcdefghijkl", 63, false);
    TAP_DELETE();
    CHECK(strcmp(shown_text(), "abcdefghijk") == 0);
    s_finger.state = LV_INDEV_STATE_PRESSED;  /* Hold it */
    wait(700);
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(50);
    CHECK(strlen(shown_text()) < 10 && strlen(shown_text()) > 3);
    for(int i = 0; i < 15; i++) TAP_DELETE();
    CHECK(shown_text()[0] == '\0');
    TAP_RETURN();
    CHECK(s_confirmed == 1 && s_typed[0] == '\0');
}

static void Keyboard_shift(void)
{
    open_keyboard(NULL, 63, false);  /* Starts with a capital, unlike a password */
    tap(32, 130);
    tap(32, 130);
    TAP_SHIFT();
    tap(32, 130);
    tap(32, 130);
    TAP_SHIFT();
    TAP_SHIFT();  /* Locks */
    tap(32, 130);
    tap(32, 130);
    TAP_SHIFT();
    tap(32, 130);
    TAP_SHIFT();
    wait(500);
    TAP_SHIFT();  /* Too late to lock */
    tap(32, 130);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "QqQqQQqq") == 0);
}

static void Keys_reach_the_round_edge(void)
{
    open_keyboard(NULL, 63, true);
    tap(22, 105);
    tap(338, 105);
    tap(3, 185);
    tap(356, 185);
    tap(85, 330);   /* 123 */
    tap(22, 130);
    tap(20, 260);   /* #+= */
    tap(338, 130);
    tap(340, 260);  /* Delete */
    tap(338, 130);
    tap(105, 340);  /* ABC */
    tap(183, 355);  /* Space */
    CHECK(ui_is_open(&ui_KeyboardScreen));
    tap(275, 330);  /* Return */
    wait(500);
    CHECK(s_confirmed == 1 && strcmp(s_typed, "qpal1= ") == 0);
}

static void Sliding_over_keys_changes_the_key(void)
{
    open_keyboard(NULL, 63, true);
    swipe(32, 130, 63, 130);     /* Q to W */
    swipe(32, 130, 40, 132);     /* The finger only rolled */
    swipe(316, 130, 316, 20);    /* Off the keyboard, so nothing is typed */
    swipe(40, 190, 300, 190);    /* Would be a swipe elsewhere. A to L */
    swipe(48, 190, 48, 330);     /* A to 123 */
    CHECK(ui_is_open(&ui_KeyboardScreen) && !ui_is_open(&ui_QuickSettingsScreen));
    CHECK(find_key('5') != NULL);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "wql") == 0);
}

static void on_too_short(const char * text)
{
    s_confirmed++;
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "Too short", .text = text, .confirmed = on_confirmed });
}

static void Keyboard_can_open_again_when_it_closes(void)
{
    s_confirmed = 0;
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "Password", .password = true, .confirmed = on_too_short });
    wait(500);
    type("abc");
    TAP_RETURN();
    CHECK(ui_is_open(&ui_KeyboardScreen) && strcmp(shown_text(), "abc") == 0);
    type("d");
    TAP_RETURN();
    CHECK(s_confirmed == 2 && strcmp(s_typed, "abcd") == 0 && !ui_is_open(&ui_KeyboardScreen));
}

static void Typing_test_screen(void)
{
    ui_open_now(&ui_KeyboardTestScreen);
    for(int i = 0; i < 4; i++) {
        tap(180, 250);
        wait(500);
        type(i == 1 ? "Blue" : "Blue7!kite_42#mQ");
        TAP_RETURN();
        const char * results = lv_label_get_text(lv_obj_get_child(lv_scr_act(), 4));
        if(i == 2) CHECK(strstr(results, "1: right") && strstr(results, "\n2: wrong") && strstr(results, "\n3: right"));
        if(i == 3) CHECK(strstr(results, "1: right") == results && !strstr(results, "2:"));
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- the keyboard with messages, and with a display that turns off ---- */
static bool a_key_looks_pressed(void)
{
    lv_obj_t * screen = lv_obj_get_child(lv_layer_top(), 0);
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(screen); i++) {
        if(lv_obj_has_state(lv_obj_get_child(screen, (int32_t)i), LV_STATE_PRESSED)) return true;
    }
    return false;
}

static void A_message_over_the_keyboard_keeps_the_text(void)
{
    open_keyboard(NULL, 63, true);
    TAP_SHOW();
    type("aB");
    TAP_PAGE();
    const char * text = shown_text();  /* The keyboard's own memory */
    for(int way = 0; way < 4; way++) {
        open_message(way == 1 ? &ERROR_MESSAGE : &QUESTION);
        CHECK(ui_is_open(&ui_KeyboardScreen) && strcmp(text, "aB") == 0);
        if(way == 0) TAP_ERASE();  /* Also the place of a key */
        if(way == 1) wait(10000);
        if(way == 2) TAP_NO();
        if(way == 3) SWIPE_UP();
        CHECK(!ui_is_open(&ui_MessageDialog) && ui_is_open(&ui_KeyboardScreen) && s_confirmed == 0);
        CHECK(shown_text() == text && strcmp(text, "aB") == 0 && find_key('5') != NULL && !a_key_looks_pressed());
    }

    /* A finger that is on a key when the message opens, or on its place when the message closes, types nothing */
    press(32, 130);
    CHECK(a_key_looks_pressed());
    ui_MessageDialog_open(&QUESTION);
    wait(1000);
    lift();
    CHECK(ui_is_open(&ui_MessageDialog) && !a_key_looks_pressed());
    press(32, 130);
    ui_MessageDialog_close();
    wait(1000);
    lift();
    CHECK(strcmp(text, "aB") == 0 && !a_key_looks_pressed());

    /* Delete stops too */
    press(300, 248);
    ui_MessageDialog_open(&QUESTION);
    wait(2000);
    ui_MessageDialog_close();
    wait(2000);
    lift();
    CHECK(strcmp(text, "aB") == 0);

    type("1c");
    TAP_RETURN();
    CHECK(s_confirmed == 1 && strcmp(s_typed, "aB1c") == 0);
    for(int i = 0; i < 4; i++) CHECK(text[i] == '\0');

    /* Something that closes the keyboard below a message wipes the text too */
    open_keyboard(NULL, 63, true);
    TAP_SHOW();
    type("aB");
    text = shown_text();
    open_message(&QUESTION);
    ui_open(&ui_ClockScreen);
    CHECK(!ui_is_open(&ui_KeyboardScreen) && ui_is_open(&ui_MessageDialog) && text[0] == '\0' && text[1] == '\0');
    wait(500);
    TAP_NO();
    CHECK(s_confirmed == 0);
    ui_open_now(&ui_WelcomeScreen);
}

/* tap() holds a key for 50 ms and lifts the finger for 50 ms */
static void Fast_typing_loses_no_letters_after_a_message(void)
{
    static const char TEXT[] = "thequickbrownfoxjumpsoverthelazydog";
    for(int way = 0; way < 3; way++) {
        for(int pause = TICK_MS; pause <= 100; pause += TICK_MS) {  /* At every moment between two reads */
            open_keyboard(NULL, 63, true);
            type("ab");
            open_message(&QUESTION);
            if(way == 0) {
                TAP_ERASE();
                wait((uint32_t)pause);
            }
            if(way == 1) {
                ui_MessageDialog_close();
                wait((uint32_t)pause + 30);  /* LVGL must read once that there is no finger */
            }
            if(way == 2) {  /* Under a finger, which types nothing. The next one does */
                press(32, 130);
                ui_MessageDialog_close();
                wait((uint32_t)pause);
                s_finger.state = LV_INDEV_STATE_RELEASED;
                wait(50);
            }
            CHECK(!ui_is_open(&ui_MessageDialog));
            type(TEXT);
            TAP_RETURN();
            CHECK(strncmp(s_typed, "ab", 2) == 0 && strcmp(s_typed + 2, TEXT) == 0);
        }
    }
}

static void A_display_that_dims_or_turns_off_keeps_the_text(void)
{
    static const ui_light_t LIGHTS[] = { UI_LIGHT_DIMMED, UI_LIGHT_OFF };
    static const int KEYS[][2] = { {32, 130}, {300, 248}, {183, 308}, {246, 308} };  /* Q, delete, space, return */
    for(int i = 0; i < 2; i++) {
        open_keyboard(NULL, 63, true);
        TAP_SHOW();
        type("abc");
        for(int key = 0; key < 4; key++) {
            /* The finger was there before */
            press(KEYS[key][0], KEYS[key][1]);
            CHECK(a_key_looks_pressed());
            set_light(LIGHTS[i]);
            wait(2000);
            CHECK(!a_key_looks_pressed() && strcmp(shown_text(), "abc") == 0);
            lift();
            CHECK(s_light == LIGHTS[i]);

            /* It wakes the display */
            press(KEYS[key][0], KEYS[key][1]);
            CHECK(s_light == UI_LIGHT_ON && !a_key_looks_pressed());
            wait(2000);
            lift();
            CHECK(ui_is_open(&ui_KeyboardScreen) && s_confirmed == 0 && strcmp(shown_text(), "abc") == 0);

            /* It turns on again by itself, while the finger stays */
            press(KEYS[key][0], KEYS[key][1]);
            set_light(LIGHTS[i]);
            set_light(UI_LIGHT_ON);
            wait(2000);
            lift();
            CHECK(ui_is_open(&ui_KeyboardScreen) && s_confirmed == 0 && strcmp(shown_text(), "abc") == 0);
        }
        type("d");
        TAP_RETURN();
        CHECK(s_confirmed == 1 && strcmp(s_typed, "abcd") == 0);
    }
}

/* ---- settings ---- */
#define ROW_Y(slot) (84 + 64 * (slot))  /* The middle of the row in this place, 0 to 3 */

static void tap_at(int x, int y)
{
    wait(50);  /* Or a screen that just opened has no layout yet */
    press(x, y);
    lift();
    wait(400);
}

/* The list of a settings page, which is its only child */
static lv_obj_t * settings_list(void)
{
    return lv_obj_get_child(lv_scr_act(), 0);
}

static void Every_settings_row_opens_its_page_wherever_it_is_tapped(void)
{
    static const int X[] = { 60, 180, 300 };
    ui_SettingsScreen_set_bluetooth(true);  /* Or one of them is not there */
    ui_open_now(&ui_WelcomeScreen);
    ui_open(&ui_SettingsScreen);
    wait(500);
    int pages = 0;
    for(int i = 0; ui_SettingsScreen_page(i); i++) {
        /* Four rows fit, so the later ones are scrolled into the last place */
        ui_SettingsList_scroll_to(settings_list(), (lv_coord_t)(64 * LV_MAX(0, i - 3)));
        for(int x = 0; x < 3; x++) {
            for(int y = -24; y <= 24; y += 24) {
                tap_at(X[x], ROW_Y(LV_MIN(i, 3)) + y);
                CHECK(ui_is_open(ui_SettingsScreen_page(i)));
                SWIPE_RIGHT();
                CHECK(ui_is_open(&ui_SettingsScreen));
            }
        }
        pages++;
    }
    CHECK(pages >= 3);
    ui_SettingsList_scroll_to(settings_list(), LV_COORD_MAX);
    wait(500);
    tap_at(180, 330);  /* The mascot */
    CHECK(ui_is_open(&ui_SettingsScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WelcomeScreen));
    ui_SettingsScreen_set_bluetooth(false);
}

/* Leaving a page while it still slides in, by a swipe, or because something else opens */
static void Settings_pages_can_be_left_at_any_moment(void)
{
    for(int ms = 0; ms <= 300; ms += 20) {
        ui_open_now(&ui_SettingsScreen);
        for(int i = 0; ui_SettingsScreen_page(i); i++) {
            ui_open(ui_SettingsScreen_page(i));
            wait((uint32_t)ms);
            if(i % 2) ui_back();
            else ui_open(&ui_SettingsScreen);
            wait((uint32_t)ms);
            CHECK(ui_is_open(&ui_SettingsScreen));
        }
        /* While the list still scrolls */
        ui_open_now(&ui_LicencesScreen);
        swipe_without_waiting(180, 300, 180, 100);
        wait((uint32_t)ms);
        ui_open(&ui_ClockScreen);
        wait(500);
    }
}

static void Settings_lists_stop_at_whole_rows(void)
{
    int stops = 0;
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_LicencesScreen);
    lv_obj_t * list = settings_list();
    const int rows = ui_licence_count;
    int most = 0;
    for(int i = 0; i < 200; i++) {
        const int from = 60 + choose(200), to = i % 40 < 20 ? choose(from - 30) : from + 30 + choose(70);
        swipe_without_waiting(180, from, 180, to);
        wait((uint32_t)choose(3) * 100);  /* Sometimes the next one comes while it still scrolls */
        if(choose(2)) continue;
        wait(1000);
        if(ui_is_open(&ui_QuickSettingsScreen)) {
            ui_back();
            wait(500);
        }
        const int scrolled = lv_obj_get_scroll_y(list);
        CHECK(scrolled % 64 == 0 && scrolled >= 0 && scrolled <= (rows - 4) * 64);
        most = LV_MAX(most, scrolled);
        for(int row = 0; row < rows; row++) {
            const lv_obj_t * obj = lv_obj_get_child(list, 2 + row);
            const int top = 56 + 64 * row - scrolled;
            const int x = top < 56 || top > 248 ? 108 : 44;
            CHECK(obj->coords.x1 == x && obj->coords.y1 == top);
        }
        stops++;
    }
    CHECK(stops > 50 && most == (rows - 4) * 64);
    CHECK(ui_is_open(&ui_LicencesScreen));
}

static void Lists_come_back_to_the_same_place(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_AboutScreen);
    tap_at(180, ROW_Y(2));
    CHECK(ui_is_open(&ui_LicencesScreen));
    ui_SettingsList_scroll_to(settings_list(), 5 * 64);
    wait(100);
    tap_at(180, ROW_Y(1));
    CHECK(ui_is_open(&ui_LicenceScreen));
    CHECK(strncmp(ui_licences[6].text, ui_LicenceScreen_block(0), 40) == 0);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_LicencesScreen) && lv_obj_get_scroll_y(settings_list()) == 5 * 64);
    SWIPE_RIGHT();
    tap_at(180, ROW_Y(2));
    CHECK(ui_is_open(&ui_LicencesScreen) && lv_obj_get_scroll_y(settings_list()) == 0);
}

static void The_brightness_follows_the_finger(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_DisplaySettingsScreen);
    ui_DisplaySettingsScreen_set_brightness(70);
    const lv_obj_t * row = lv_obj_get_child(settings_list(), 2);
    const lv_obj_t * value = lv_obj_get_child(row, 1);
    CHECK(strcmp(lv_label_get_text(value), "70%") == 0);

    /* Every step on the way is there, and passing on what was set changes nothing */
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    int steps = 0, before = 0;
    wait(50);
    press(64 + 232 * 30 / 100, 136);
    CHECK(ui_sim_asked.brightness == 30);
    before = 30;
    for(int x = 64 + 232 * 30 / 100; x <= 320; x += 3) {
        s_finger.point.x = (lv_coord_t)x;
        wait(30);
        CHECK(ui_sim_asked.brightness >= before && ui_sim_asked.brightness <= 100);
        steps += ui_sim_asked.brightness != before;
        before = ui_sim_asked.brightness;
        ui_DisplaySettingsScreen_set_brightness(before);
    }
    CHECK(steps > 40 && before == 100 && strcmp(lv_label_get_text(value), "100%") == 0);

    /* Off the slider, and past its lowest value. It is neither a swipe back nor opens the quick settings */
    slide_slowly(10, 300);
    CHECK(ui_sim_asked.brightness == 5 && strcmp(lv_label_get_text(value), "5%") == 0);
    lift();
    swipe(100, 130, 290, 140);
    swipe(180, 110, 180, 350);
    CHECK(ui_is_open(&ui_DisplaySettingsScreen) && !ui_is_open(&ui_QuickSettingsScreen));

    /* A reading that fails, and a display that dims or turns off while the finger stays */
    press(180, 136);
    CHECK(ui_sim_asked.brightness == 50);
    s_reads_to_miss = 2;
    wait(200);
    CHECK(ui_sim_asked.brightness == 50);
    set_light(UI_LIGHT_DIMMED);
    slide_slowly(250, 136);
    CHECK(ui_sim_asked.brightness == 50);
    lift();
    press(250, 136);  /* Only wakes it */
    CHECK(s_light == UI_LIGHT_ON && ui_sim_asked.brightness == 50);
    lift();

    /* Changed by something else */
    ui_DisplaySettingsScreen_set_brightness(20);
    CHECK(strcmp(lv_label_get_text(value), "20%") == 0 && ui_sim_asked.brightness == 50);

    /* Beside the slider, a swipe goes back */
    swipe(80, 210, 280, 210);
    CHECK(ui_is_open(&ui_WelcomeScreen));
}

/* The text of a row, and where the handle of its slider is */
static const char * row_value(int row)
{
    return lv_label_get_text(lv_obj_get_child(lv_obj_get_child(settings_list(), 2 + row), 1));
}

static lv_coord_t handle_x(int row)
{
    return lv_obj_get_x(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(settings_list(), 2 + row), -1), 2));
}

static void The_sound_page_asks_for_what_is_dragged(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_SoundSettingsScreen);
    ui_SoundSettingsScreen_set_tone(0, 0, 0);
    ui_SoundSettingsScreen_set_volume_limit(100);
    wait(100);
    ui_sim_asked.bass = ui_sim_asked.mid = ui_sim_asked.treble = ui_sim_asked.volume_limit = 100;
    ui_sim_asked.tone_resets = 0;

    /* While the finger is down, so that it is heard. The page stays, although this goes sideways */
    press(180, 136);
    slide_slowly(330, 136);
    CHECK(ui_sim_asked.bass == 6 && strcmp(row_value(0), "+6 dB") == 0);
    slide_slowly(211, 136);
    wait(100);  /* Until the last place of the finger is read */
    CHECK(ui_sim_asked.bass == 2);
    /* The setting that this changed does not move the handle from under the finger */
    const lv_coord_t held = handle_x(0);
    ui_SoundSettingsScreen_set_tone(2, 0, 0);
    wait(100);
    CHECK(handle_x(0) == held && ui_sim_asked.bass == 2);
    lift();
    CHECK(ui_is_open(&ui_SoundSettingsScreen));
    swipe(180, 264, 30, 264);
    CHECK(ui_sim_asked.mid == -6 && ui_sim_asked.treble == 100 && strcmp(row_value(1), "-6 dB") == 0);

    /* Every step can be asked for, and shows what was asked for */
    ui_sim_asked.bass = 100;
    for(int decibels = -6; decibels <= 6; decibels++) {
        char text[8];
        ui_SoundSettingsScreen_set_tone(decibels, 0, 0);
        lv_snprintf(text, sizeof(text), decibels > 0 ? "+%d dB" : "%d dB", decibels);
        CHECK(strcmp(row_value(0), text) == 0);
    }
    CHECK(ui_sim_asked.bass == 100);  /* Showing asks for nothing */

    ui_SettingsList_scroll_to(settings_list(), LV_COORD_MAX);
    wait(100);
    swipe(180, 146, 180, 146);
    CHECK(ui_sim_asked.tone_resets == 1);
    swipe(180, 264, 30, 264);
    CHECK(ui_sim_asked.volume_limit == 20 && strcmp(row_value(4), "20%") == 0);
    CHECK(ui_is_open(&ui_SoundSettingsScreen));
    /* After the reset, the sliders follow the settings */
    ui_SoundSettingsScreen_set_tone(0, 0, 0);
    CHECK(strcmp(row_value(0), "0 dB") == 0 && strcmp(row_value(1), "0 dB") == 0 && strcmp(row_value(2), "0 dB") == 0);
}

static void The_quick_volume_stops_at_the_limit(void)
{
    ui_open_now(&ui_WelcomeScreen);
    SWIPE_DOWN();
    ui_QuickSettingsScreen_set_volume_limit(40);
    ui_QuickSettingsScreen_set_volume(80, false);  /* Kept from before the limit was lowered */
    lv_obj_t * volume = lv_obj_get_child(lv_obj_get_child(lv_layer_top(), 0), 0);
    CHECK(lv_slider_get_value(volume) == 40);
    ui_sim_asked = (ui_sim_asked_t){ -1, -1, -1 };
    swipe(120, 180, 120, 95);
    CHECK(ui_sim_asked.volume == 40 && lv_slider_get_value(volume) == 40);
    swipe(120, 180, 120, 240);  /* Below it, as before */
    CHECK(ui_sim_asked.volume < 30);
    ui_QuickSettingsScreen_set_volume(80, false);
    ui_QuickSettingsScreen_set_volume_limit(25);
    CHECK(lv_slider_get_value(volume) == 25);
    SWIPE_UP();

    /* Opening it again starts without a limit, until the settings are filled in */
    SWIPE_DOWN();
    ui_QuickSettingsScreen_set_volume(80, false);
    volume = lv_obj_get_child(lv_obj_get_child(lv_layer_top(), 0), 0);
    CHECK(lv_slider_get_value(volume) == 80);
    SWIPE_UP();
}

static const char * time_shown(int row)
{
    return lv_label_get_text(lv_obj_get_child(lv_obj_get_child(settings_list(), row), 1));
}

/* As UiTask.cpp does when a screen opens or a setting changes */
static int s_dim, s_off;

static void show_times(void)
{
    if(ui_sim_asked.dim_after) s_dim = ui_sim_asked.dim_after;
    if(ui_sim_asked.off_after) s_off = ui_sim_asked.off_after;
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_DisplaySettingsScreen_set_times(s_dim, s_off);
}

static int marked_row(void)
{
    int marked = -1, count = 0;
    lv_obj_t * list = settings_list();
    for(int i = 2; i < (int)lv_obj_get_child_cnt(list); i++) {
        const lv_obj_t * row = lv_obj_get_child(list, i);
        if(lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN) || !lv_obj_has_state(row, LV_STATE_CHECKED)) continue;
        marked = i - 2;
        count++;
        CHECK(row->coords.y1 >= 56 && row->coords.y2 <= 304);  /* Visible */
    }
    CHECK(count <= 1);
    return marked;
}

static void Choosing_the_times_to_dim_and_turn_off(void)
{
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    s_dim = 20;
    s_off = 300;
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_DisplaySettingsScreen);
    show_times();
    CHECK(strcmp(time_shown(3), "20 sec") == 0 && strcmp(time_shown(4), "5 min") == 0);

    tap_at(180, ROW_Y(2));
    CHECK(ui_is_open(&ui_DimAfterScreen));
    show_times();
    wait(50);
    CHECK(marked_row() == 1);
    tap_at(180, ROW_Y(3));  /* 1 min */
    CHECK(ui_sim_asked.dim_after == 60 && ui_sim_asked.off_after == 0 && ui_is_open(&ui_DisplaySettingsScreen));
    show_times();
    CHECK(strcmp(time_shown(3), "1 min") == 0 && strcmp(time_shown(4), "5 min") == 0);

    /* Only longer times to turn off: 2, 5, 10, 30 minutes and 1 hour */
    tap_at(180, ROW_Y(3));
    CHECK(ui_is_open(&ui_TurnOffAfterScreen));
    show_times();
    wait(50);
    CHECK(lv_obj_has_flag(lv_obj_get_child(settings_list(), 2), LV_OBJ_FLAG_HIDDEN) && marked_row() == 2);
    tap_at(180, ROW_Y(0));
    CHECK(ui_sim_asked.off_after == 120 && ui_sim_asked.dim_after == 0 && ui_is_open(&ui_DisplaySettingsScreen));
    show_times();
    CHECK(strcmp(time_shown(4), "2 min") == 0);

    /* A time to dim that is longer than that moves the time to turn off */
    tap_at(180, ROW_Y(2));
    show_times();
    ui_SettingsList_scroll_to(settings_list(), LV_COORD_MAX);
    wait(50);
    tap_at(180, ROW_Y(3));  /* 5 min */
    CHECK(ui_sim_asked.dim_after == 300 && ui_sim_asked.off_after == 600);
    show_times();

    /* The marked one is always on the screen, also when there are fewer */
    static const int DIM[] = { 10, 20, 30, 60, 120, 300 }, OFF[] = { 60, 120, 300, 600, 1800, 3600 };
    for(int d = 0; d < 6; d++) {
        ui_open_now(&ui_DimAfterScreen);
        ui_DisplaySettingsScreen_set_times(DIM[d], 3600);
        wait(50);
        CHECK(marked_row() == d);
        for(int o = 0; o < 6; o++) {
            ui_open_now(&ui_TurnOffAfterScreen);
            ui_DisplaySettingsScreen_set_times(DIM[d], OFF[o]);
            wait(50);
            CHECK(marked_row() == (OFF[o] > DIM[d] ? o : -1));
            ui_open_now(&ui_DisplaySettingsScreen);
        }
    }
    /* Times that other code set are shown too, and none is marked */
    ui_DisplaySettingsScreen_set_times(45, 90);
    CHECK(strcmp(time_shown(3), "45 sec") == 0 && strcmp(time_shown(4), "90 sec") == 0);
    ui_open_now(&ui_DimAfterScreen);
    ui_DisplaySettingsScreen_set_times(45, 90);
    CHECK(marked_row() == -1);
}

/* ---- Time zone. The fake zones are in scenarios.c; its Asia has 12 cities, with Kolkata the eighth ---- */
static lv_coord_t list_scroll(void) { return lv_obj_get_scroll_y(settings_list()); }

static void scroll_list(lv_coord_t y)
{
    ui_SettingsList_scroll_to(settings_list(), y);
    wait(100);
}

static void Choosing_a_time_zone(void)
{
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_sim_zone_choose(-1, -1);
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_TimezoneScreen);
    CHECK(list_scroll() == 0);

    /* Into a region and back without choosing: the regions are where they were */
    scroll_list(3 * 64);
    tap_at(180, ROW_Y(2));  /* Asia */
    CHECK(ui_is_open(&ui_TimezoneCitiesScreen) && list_scroll() == 0);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_TimezoneScreen) && list_scroll() == 3 * 64 && ui_sim_asked.zones == 0);

    /* A city is chosen at once, and the regions show it */
    tap_at(180, ROW_Y(2));
    scroll_list(6 * 64);
    tap_at(180, ROW_Y(1));  /* Kolkata */
    CHECK(ui_sim_asked.zones == 1 && ui_sim_asked.zone_region == 4 && ui_sim_asked.zone_city == 7);
    CHECK(ui_is_open(&ui_TimezoneScreen) && list_scroll() == 4 * 64);  /* Asia second from the top */

    /* Both open with the choice in view */
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_TimezoneScreen);
    wait(100);
    CHECK(list_scroll() == 4 * 64);
    tap_at(180, ROW_Y(1));  /* Asia */
    CHECK(ui_is_open(&ui_TimezoneCitiesScreen) && list_scroll() == 6 * 64);  /* Kolkata second from the top */
    SWIPE_RIGHT();
    tap_at(180, ROW_Y(0));  /* Another region starts at its top */
    CHECK(ui_is_open(&ui_TimezoneCitiesScreen) && list_scroll() == 0);
    SWIPE_RIGHT();

    /* Automatic is chosen at once too, and the screen stays */
    scroll_list(0);
    tap_at(180, ROW_Y(0));
    CHECK(ui_sim_asked.zones == 2 && ui_sim_asked.zone_region == -1);
    CHECK(ui_is_open(&ui_TimezoneScreen) && list_scroll() == 0);
}

static void Time_zone_times_change_when_told(void)
{
    static lv_color_t before[H][W];
    const ui_screen_t * const screens[] = { &ui_TimezoneScreen, &ui_TimezoneCitiesScreen };
    ui_sim_zone_choose(-1, -1);
    for(int i = 0; i < 2; i++) {
        ui_open_now(screens[i]);
        wait(100);
        memcpy(before, s_shown, sizeof(before));
        ui_sim_zone_time = "3:00 AM";
        ui_TimezoneScreen_refresh();
        wait(100);
        CHECK(memcmp(before, s_shown, sizeof(before)) != 0);
        ui_sim_zone_time = NULL;
        ui_TimezoneScreen_refresh();
        wait(100);
        CHECK(memcmp(before, s_shown, sizeof(before)) == 0);
    }
    ui_open_now(&ui_WelcomeScreen);
    ui_TimezoneScreen_refresh();  /* Closed: nothing to do */
}

static bool open_and_close(int times, const ui_screen_t * extra);

/* North America has 104 cities, some with long names */
static void Hundreds_of_time_zones_fit(void)
{
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_sim_zone_cities = 120;
    ui_sim_zone_choose(0, 119);
    ui_open_now(&ui_WelcomeScreen);
    ui_TimezoneCitiesScreen_open(0);
    wait(500);
    lv_mem_monitor_t heap;
    lv_mem_monitor(&heap);
    printf("  120 cities: %.1f KB of LVGL heap free\n", heap.free_size / 1024.0);
    CHECK(heap.free_size > 6 * 1024);  /* Room for an overlay or a message above it */
    lv_obj_t * last = lv_obj_get_child(settings_list(), (int32_t)lv_obj_get_child_cnt(settings_list()) - 1);
    lv_area_t place;
    lv_obj_get_coords(last, &place);
    CHECK(place.y1 == 248 && place.y2 == 303);  /* It opened at the chosen one, which is the last: whole, at the bottom */
    tap_at(180, ROW_Y(3));
    CHECK(ui_sim_asked.zones == 1 && ui_sim_asked.zone_city == 119);
    CHECK(open_and_close(5, NULL));
    ui_sim_zone_cities = 0;
    ui_sim_zone_choose(-1, -1);
}

static bool storage_shows(const char * label1, const char * value1, const char * label2, const char * value2)
{
    const char * expected[2][2] = { { label1, value1 }, { label2, value2 } };
    lv_obj_t * list = settings_list();
    for(int i = 0; i < 2; i++) {
        const lv_obj_t * row = lv_obj_get_child(list, 2 + i);
        if(lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN) != (expected[i][0] == NULL)) return false;
        for(int text = 0; text < 2 && expected[i][0]; text++) {
            if(strcmp(lv_label_get_text(lv_obj_get_child(row, text)), expected[i][text]) != 0) return false;
        }
    }
    return true;
}

static void Storage_is_measured_again_while_the_page_is_open(void)
{
    ui_open_now(&ui_WelcomeScreen);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_open_now(&ui_StorageScreen);
    CHECK(ui_sim_asked.measured == 1);
    wait(60 * 1000);  /* A slow card. Asking again would only make it slower */
    CHECK(ui_sim_asked.measured == 1);

    ui_storage_t storage = { .card = UI_CARD_READY, .card_used_kb = 0, .card_free_kb = 1023,
                             .internal_ready = true, .internal_used_kb = 1, .internal_free_kb = 511 };
    ui_StorageScreen_set(&storage);
    CHECK(storage_shows("SD card used", "0 KB", "SD card free", "1023 KB"));
    wait(2100);
    CHECK(ui_sim_asked.measured == 2);
    storage.card_used_kb = 1024 + 512;
    storage.card_free_kb = UINT32_MAX;
    ui_StorageScreen_set(&storage);
    CHECK(storage_shows("SD card used", "1.5 MB", "SD card free", "4095.9 GB"));

    storage.card = UI_CARD_NONE;  /* Taken out */
    ui_StorageScreen_set(&storage);
    CHECK(storage_shows("SD card", "no card", NULL, NULL));
    wait(100);
    CHECK(lv_obj_get_child(settings_list(), 4)->coords.y1 == 120);
    storage.card = UI_CARD_UNREADABLE;
    ui_StorageScreen_set(&storage);
    CHECK(storage_shows("SD card", "not readable", NULL, NULL));
    storage.card = UI_CARD_READY;
    storage.card_free_kb = 1024 * 1024;
    ui_StorageScreen_set(&storage);
    CHECK(storage_shows("SD card used", "1.5 MB", "SD card free", "1.0 GB"));

    ui_back();
    wait(500);
    ui_StorageScreen_set(&storage);  /* Too late */
    const int measured = ui_sim_asked.measured;
    wait(10000);
    CHECK(ui_sim_asked.measured == measured);
}

static void About_asks_for_a_factory_reset(void)
{
    ui_open_now(&ui_WelcomeScreen);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_open_now(&ui_AboutScreen);
    CHECK(strcmp(time_shown(3), "unknown") == 0);
    ui_AboutScreen_set_battery(0);
    CHECK(strcmp(time_shown(3), "0%") == 0);
    ui_AboutScreen_set_battery(100);
    CHECK(strcmp(time_shown(3), "100%") == 0);
    ui_AboutScreen_set_battery(-1);
    CHECK(strcmp(time_shown(3), "unknown") == 0);
    tap_at(180, ROW_Y(0));
    tap_at(180, ROW_Y(1));
    CHECK(ui_sim_asked.resets == 0 && ui_is_open(&ui_AboutScreen));
    tap_at(180, ROW_Y(3));
    CHECK(ui_sim_asked.resets == 1);
}

/* Reads the text on the screen like a person, from the first line to the last, and checks that nothing is missing. Then
 * the same back to the start */
static void Licences_can_be_read_completely(void)
{
    static char read[70000];
    int most_blocks = 0;
    for(int i = 0; i < ui_licence_count; i++) {
        const char * text = ui_licences[i].text;
        for(uint32_t at = 0; text[at];) {
            const uint32_t letter = _lv_txt_encoded_next(text, &at);
            lv_font_glyph_dsc_t glyph;
            if(letter == '\n' || (lv_font_get_glyph_dsc(&ui_font_mogra_15, &glyph, letter, 0) && !glyph.is_placeholder)) continue;
            printf("  %s has a letter that the font lacks: U+%04X\n", ui_licences[i].name, (unsigned)letter);
            s_failures++;
        }

        ui_open_now(&ui_WelcomeScreen);
        ui_open_now(&ui_LicencesScreen);
        ui_SettingsList_scroll_to(settings_list(), (lv_coord_t)(LV_MIN(i, ui_licence_count - 4) * 64));
        wait(50);
        tap_at(180, ROW_Y(i - LV_MIN(i, ui_licence_count - 4)));
        CHECK(ui_is_open(&ui_LicenceScreen));
        lv_obj_t * page = settings_list();

        size_t length = 0;
        int next = 0;
        lv_coord_t before = -1;
        while(true) {
            for(int b = LV_MAX(0, next - ui_LicenceScreen_first_block()); ui_LicenceScreen_block(b); b++) {
                const size_t size = strlen(ui_LicenceScreen_block(b));
                if(length + size >= sizeof(read)) break;
                memcpy(&read[length], ui_LicenceScreen_block(b), size + 1);
                length += size;
                next++;
            }
            const lv_coord_t place = (lv_coord_t)(ui_LicenceScreen_first_block() * 16 + lv_obj_get_scroll_y(page));
            if(place == before) break;
            before = place;
            /* Never empty space where text should be */
            CHECK(ui_LicenceScreen_first_block() == 0 || lv_obj_get_scroll_y(page) > 60);
            swipe_without_waiting(180, 330, 180, 20);
            wait(300);
        }
        CHECK(length == strlen(text) && strcmp(read, text) == 0);
        most_blocks = LV_MAX(most_blocks, next);

        for(int s = 0; s < 1000 && (ui_LicenceScreen_first_block() > 0 || lv_obj_get_scroll_y(page) > 0); s++) {
            swipe_without_waiting(180, 60, 180, 350);
        }
        wait(1000);
        CHECK(ui_LicenceScreen_first_block() == 0 && lv_obj_get_scroll_y(page) == 0);
        CHECK(strncmp(ui_LicenceScreen_block(0), text, strlen(ui_LicenceScreen_block(0))) == 0);
        SWIPE_RIGHT();
        CHECK(ui_is_open(&ui_LicencesScreen));
    }
    printf("  the longest has %d blocks\n", most_blocks);
}

/* The picture must not jump when the blocks get other text */
static void Scrolling_through_a_licence_is_smooth(void)
{
    static lv_color_t before[H][W];
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_LicencesScreen);
    tap_at(180, ROW_Y(3));
    lv_obj_t * page = settings_list();
    int first = ui_LicenceScreen_first_block(), changes = 0;
    for(int i = 0; i < 400; i++) {
        const int step = i < 200 ? 7 : -7;
        memcpy(before, s_shown, sizeof(before));
        lv_obj_scroll_by_bounded(page, 0, (lv_coord_t)-step, LV_ANIM_OFF);
        wait(40);
        changes += first != ui_LicenceScreen_first_block();
        first = ui_LicenceScreen_first_block();
        if(i == 200) continue;
        int wrong = 0;
        for(int y = 20; y < H - 20; y++) wrong += memcmp(s_shown[y], before[y + step], sizeof(before[0])) != 0;
        if(first > 0 || i > 20) CHECK(wrong == 0);
    }
    CHECK(changes > 20);
}

/* ---- picking a number ---- */
static int s_next_count, s_next_hour;

static void on_next(int hour)
{
    s_next_count++;
    s_next_hour = hour;
    ui_open(&EMPTY);
}

static void open_hour(int hour)
{
    ui_open_now(&ui_WelcomeScreen);
    s_next_count = 0;
    ui_AlarmHourScreen_open(hour, on_next);
    wait(500);
    CHECK(ui_is_open(&ui_AlarmHourScreen));
}

/* The first text on the screen: the hour at the top */
static int hour_at_the_top(void)
{
    return atoi(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 0), 0)));
}

/* The number whose middle is this close to the middle of the box, or -1. picker is a child of the screen */
static int number_in_box(int picker, int within)
{
    lv_obj_t * area = lv_obj_get_child(lv_scr_act(), picker);
    lv_area_t box, text;
    lv_obj_update_layout(area);
    lv_obj_get_coords(lv_obj_get_child(area, -1), &box);
    for(int i = 0; i < UI_NUMBER_PICKER_SHOWN + 1; i++) {
        lv_obj_t * label = lv_obj_get_child(lv_obj_get_child(area, i), 0);
        lv_obj_get_coords(label, &text);
        if(LV_ABS((text.x1 + text.x2) - (box.x1 + box.x2)) <= 2 * within) return atoi(lv_label_get_text(label));
    }
    return -1;
}

#define HOUR_IN_BOX() number_in_box(3, 3)

static const char * clock_shows(int hour, int minute)
{
    ui_open_now(&ui_ClockScreen);
    ui_ClockScreen_set_time(hour, minute);
    return lv_label_get_text(lv_obj_get_child(lv_scr_act(), 0));
}

static void The_clock_and_the_alarm_hour_can_have_24_hours(void)
{
    ui_ClockScreen_set_24_hour(true);
    ui_AlarmHourScreen_set_24_hour(true);
    CHECK(strcmp(clock_shows(19, 41), "19:41") == 0);
    CHECK(strcmp(clock_shows(0, 5), "0:05") == 0);

    /* The screensaver too */
    ui_open_now(&ui_WelcomeScreen);
    ui_open(&ui_Screensaver);
    ui_ClockScreen_set_time(19, 41);
    lv_obj_t * cover = lv_obj_get_child(lv_layer_top(), 0);
    CHECK(strcmp(lv_label_get_text(lv_obj_get_child(cover, 0)), "19:41") == 0);
    ui_close_screensaver();

    open_hour(23);
    CHECK(HOUR_IN_BOX() == 23);
    tap(250, 180);  /* The next one */
    wait(1000);
    CHECK(HOUR_IN_BOX() == 0);
    tap(101, 180);  /* And back */
    wait(1000);
    CHECK(HOUR_IN_BOX() == 23);

    ui_ClockScreen_set_24_hour(false);
    ui_AlarmHourScreen_set_24_hour(false);
    CHECK(strcmp(clock_shows(19, 41), "7:41") == 0);
    open_hour(23);
    CHECK(HOUR_IN_BOX() == 12);
}

/* Nothing that moved may leave pixels behind */
static void check_display_is_clean(void)
{
    static lv_color_t before[H][W];
    lv_refr_now(NULL);
    memcpy(before, s_shown, sizeof(before));
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(NULL);
    CHECK(memcmp(before, s_shown, sizeof(before)) == 0);
}

static void drag_to(int x, int y)
{
    s_finger.point.x = (lv_coord_t)x;
    s_finger.point.y = (lv_coord_t)y;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(40);
}

static void Dragging_picks_an_hour_and_snaps(void)
{
    open_hour(3);
    CHECK(hour_at_the_top() == 3 && HOUR_IN_BOX() == 3);

    /* 5 follows the finger into the box after the first 12 px, and the hour at the top changes on the way */
    drag_to(312, 180);
    int seen = 3;
    for(int x = 312; x >= 168; x -= 6) {
        drag_to(x, 180);
        const int hour = hour_at_the_top();
        CHECK(hour == seen || hour == seen + 1);
        seen = hour;
    }
    drag_to(165, 180);
    wait(300);  /* Held still, so it doesn't go on by itself */
    check_display_is_clean();
    CHECK(seen == 5 && HOUR_IN_BOX() == 5);
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(1000);
    CHECK(hour_at_the_top() == 5 && HOUR_IN_BOX() == 5);

    /* Let go between two numbers. It stops at the nearest one, wherever that is */
    for(int x = 170; x >= 60; x -= 7) {
        drag_to(180, 180);
        drag_to(x, 180);
        drag_to(x, 180);
        wait(300);
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait(1000);
        CHECK(HOUR_IN_BOX() == hour_at_the_top());
        check_display_is_clean();
    }
    CHECK(s_next_count == 0 && ui_is_open(&ui_AlarmHourScreen));
}

static void Hours_wrap_around(void)
{
    open_hour(12);
    CHECK(HOUR_IN_BOX() == 12);
    tap(250, 180);
    wait(1000);
    CHECK(hour_at_the_top() == 1 && HOUR_IN_BOX() == 1);
    tap(44, 180);
    wait(1000);
    CHECK(hour_at_the_top() == 11 && HOUR_IN_BOX() == 11);

    /* Every hour, twice around in both directions */
    for(int i = 0; i < 48; i++) {
        const int before = hour_at_the_top();
        tap(i < 24 ? 250 : 101, 180);
        wait(1000);
        CHECK(hour_at_the_top() == (i < 24 ? before % 12 + 1 : (before + 10) % 12 + 1) && HOUR_IN_BOX() == hour_at_the_top());
    }
    CHECK(hour_at_the_top() == 11);
}

static void A_fast_swipe_goes_on_and_slows_down(void)
{
    open_hour(3);
    swipe_without_waiting(300, 180, 60, 180);
    const int chosen = hour_at_the_top();
    int last = lv_obj_get_x(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 3), 2)), moves = 0;
    for(int i = 0; i < 70; i++) {
        wait(10);
        const int x = lv_obj_get_x(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 3), 2));
        moves += x != last;
        last = x;
        CHECK(hour_at_the_top() == chosen);  /* Already the one they will stop at */
    }
    CHECK(moves >= 10);
    wait(500);
    CHECK(HOUR_IN_BOX() == chosen && hour_at_the_top() == chosen && chosen != 3);
    check_display_is_clean();

    /* A tap stops numbers that move, and does nothing else */
    swipe_without_waiting(300, 180, 60, 180);
    tap(180, 180);
    CHECK(s_next_count == 0);
    wait(1000);
    CHECK(s_next_count == 0 && HOUR_IN_BOX() == hour_at_the_top());
}

static void flick(void) { swipe_without_waiting(240, 180, 120, 180); }

static void Leaving_while_the_numbers_move_gives_the_one_they_stop_at(void)
{
    open_hour(3);
    flick();
    wait(1000);
    const int stops_at = HOUR_IN_BOX();
    int moving = 0;
    for(int later = 0; later <= 800; later += 20) {
        open_hour(3);
        flick();
        wait((uint32_t)later);
        CHECK(hour_at_the_top() == stops_at);
        moving += HOUR_IN_BOX() != stops_at;
        swipe(280, 80, 80, 80);
        wait(500);
        CHECK(s_next_count == 1 && s_next_hour == stops_at);
        ui_back();
        wait(500);
        CHECK(hour_at_the_top() == stops_at && HOUR_IN_BOX() == stops_at);
    }
    CHECK(moving >= 5);

    /* Stopping them with a finger chooses another: the nearest one, at once */
    int others = 0;
    for(int later = 0; later <= 800; later += 10) {
        open_hour(3);
        flick();
        wait((uint32_t)later);
        press(250, 180);
        const int stopped_at = hour_at_the_top();
        CHECK(number_in_box(3, 40) != -1);
        others += stopped_at != stops_at;
        lift();
        wait(1000);
        CHECK(s_next_count == 0 && HOUR_IN_BOX() == hour_at_the_top());
        /* After they stopped by themselves, it is a tap on the number beside the box */
        CHECK(hour_at_the_top() == stopped_at || (stopped_at == stops_at && hour_at_the_top() == stops_at % 12 + 1));
    }
    CHECK(others >= 3);
}

static void Next_and_cancel(void)
{
    /* Tapping the box, and swiping left above or below the numbers */
    for(int way = 0; way < 3; way++) {
        open_hour(3);
        tap(250, 180);
        wait(1000);
        if(way == 0) tap(180, 180);
        if(way == 1) swipe(280, 80, 80, 80);
        if(way == 2) swipe(280, 300, 80, 300);
        wait(500);
        CHECK(s_next_count == 1 && s_next_hour == 4 && ui_is_open(&EMPTY));

        SWIPE_RIGHT();  /* Back from the next screen */
        CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 4 && HOUR_IN_BOX() == 4);
        tap(180, 180);
        wait(500);
        CHECK(s_next_count == 2 && s_next_hour == 4 && ui_is_open(&EMPTY));
        ui_open(&ui_WelcomeScreen);  /* The last step is done */
        wait(500);
        ui_back();
        wait(500);
        CHECK(ui_is_open(&ui_WelcomeScreen));
    }
    open_hour(3);
    swipe(80, 300, 280, 300);
    CHECK(ui_is_open(&ui_WelcomeScreen) && s_next_count == 0);

    /* Dragging the numbers does neither, and quick settings still opens above them */
    open_hour(3);
    SWIPE_LEFT();
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_AlarmHourScreen) && s_next_count == 0);
    swipe(180, 10, 180, 200);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_AlarmHourScreen));
    ui_back();
    wait(500);

    open_hour(99);
    CHECK(hour_at_the_top() == 12);
    open_hour(-5);
    CHECK(hour_at_the_top() == 1);
}

static void A_message_during_a_drag_leaves_a_number_in_the_box(void)
{
    open_hour(3);
    drag_to(180, 180);
    drag_to(150, 180);
    drag_to(125, 180);
    CHECK(HOUR_IN_BOX() == -1);
    open_message(&ERROR_MESSAGE);
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(1000);
    CHECK(HOUR_IN_BOX() == hour_at_the_top());
    ui_MessageDialog_close();
    wait(100);
}

/* Two on one screen, as for a timer. The first is like AlarmMinuteScreen */
static int s_minute, s_minutes_seen, s_big;

static void on_minute(int minute)
{
    CHECK(minute == (s_minute + 1) % 60);
    s_minute = minute;
    s_minutes_seen++;
}

static void on_big(int big) { s_big = big; }

static void create_two_pickers(lv_obj_t * screen)
{
    ui_NumberPicker_create(screen, &(ui_number_picker_t){
        .min = 0, .max = 59, .value = s_minute, .leading_zeros = true,
        .x = {37.875f, 93, 152.625f, 219, 292.125f}, .y = 60, .changed = on_minute,
    });
    ui_NumberPicker_create(screen, &(ui_number_picker_t){
        .min = 100, .max = 101, .value = 100, .x = {48.375f, 103.5f, 163.125f, 229.5f, 302.625f}, .y = 240, .changed = on_big,
    });
}

static const ui_screen_t TWO_PICKERS = { .name = "TwoPickers", .create = create_two_pickers };

static void Minutes_have_leading_zeros_and_wrap(void)
{
    s_minute = 58;
    s_minutes_seen = s_big = 0;
    ui_open_now(&TWO_PICKERS);
    wait(100);
    lv_obj_t * last = lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 0), 4), 0);
    CHECK(strcmp(lv_label_get_text(last), "00") == 0);
    for(int i = 0; i < 61; i++) {
        tap(245, 80);
        wait(1000);
        CHECK(number_in_box(0, 3) == s_minute);
    }
    CHECK(s_minutes_seen == 61 && s_minute == 59 && s_big == 0);
    CHECK(strcmp(lv_label_get_text(last), "01") == 0);
    tap(180, 80);  /* Without a function for it */
    tap(245, 260);
    wait(1000);
    CHECK(s_big == 101 && number_in_box(1, 3) == 101 && s_minutes_seen == 61);
    ui_open_now(&ui_WelcomeScreen);
}

static void Closing_while_the_numbers_move(void)
{
    open_hour(3);
    swipe_without_waiting(300, 180, 60, 180);
    ui_back();
    wait(1000);
    CHECK(ui_is_open(&ui_WelcomeScreen));
}

/* The hour and then the minute, as when setting the clock by hand */
static int s_chosen_hour, s_chosen_minute, s_times_chosen;

static void on_time(int hour, int minute)
{
    s_chosen_hour = hour;
    s_chosen_minute = minute;
    s_times_chosen++;
    ui_open(&ui_WelcomeScreen);  /* That was the last step */
}

static void on_time_with_more_to_ask(int hour, int minute)
{
    s_chosen_hour = hour;
    s_chosen_minute = minute;
    s_times_chosen++;
    ui_open(&EMPTY);
}

static void tap_the_box(void)
{
    tap(180, 185);
    wait(500);
}

/* From WelcomeScreen, as a caller would, and on to the minute */
static void open_minute(int hour, int minute, void (*next)(int hour, int minute))
{
    ui_open_now(&ui_WelcomeScreen);
    ui_AlarmTime_open(hour, minute, next);
    wait(500);
    CHECK(ui_is_open(&ui_AlarmHourScreen));
    tap_the_box();
    CHECK(ui_is_open(&ui_AlarmMinuteScreen));
}

/* The hour and the minute at the top, such as "3:07" */
static const char * time_at_the_top(void)
{
    static char text[16];
    lv_obj_t * screen = lv_scr_act();
    lv_snprintf(text, sizeof(text), "%s:%s", lv_label_get_text(lv_obj_get_child(lv_obj_get_child(screen, 0), 0)),
                lv_label_get_text(lv_obj_get_child(lv_obj_get_child(screen, 2), 0)));
    return text;
}

#define MINUTE_IN_BOX() number_in_box(4, 3)
#define CHECK_MINUTE(minute) do { \
        char expected[16]; \
        lv_snprintf(expected, sizeof(expected), "11:%02d", (int)(minute)); \
        CHECK(strcmp(time_at_the_top(), expected) == 0 && MINUTE_IN_BOX() == (minute)); \
    } while(0)

static void Dragging_picks_a_minute_and_snaps(void)
{
    open_minute(11, 58, NULL);
    CHECK_MINUTE(58);

    /* From the number in the box to the left, over 59 and 00 */
    for(int i = 0; i < 3; i++) {
        drag_to(240, 180);
        for(int x = 240; x >= 105; x -= 6) drag_to(x, 180);
        wait(300);  /* Held still, so it doesn't go on by itself */
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait(1000);
        CHECK_MINUTE((58 + 2 * (i + 1)) % 60);
        check_display_is_clean();
    }

    /* Let go between two numbers. It stops at the nearest one, wherever that is */
    for(int x = 170; x >= 60; x -= 7) {
        drag_to(180, 180);
        drag_to(x, 180);
        drag_to(x, 180);
        wait(300);
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait(1000);
        CHECK_MINUTE(MINUTE_IN_BOX());
    }

    /* Tapping the box, or swiping left, without a function to call */
    tap(176, 190);
    swipe(280, 80, 80, 80);
    CHECK(ui_is_open(&ui_AlarmMinuteScreen));
}

static void Every_minute_can_be_chosen_in_both_directions(void)
{
    open_minute(11, 0, NULL);
    int minute = 0;
    for(int i = 0; i < 122; i++) {
        CHECK_MINUTE(minute);
        tap(i < 61 ? 240 : 115, 185);
        wait(1000);
        minute = (minute + (i < 61 ? 1 : 59)) % 60;
    }
    CHECK_MINUTE(0);
    open_minute(0, -1, NULL);
    CHECK(strcmp(time_at_the_top(), "1:00") == 0);
    open_minute(13, 60, NULL);
    CHECK(strcmp(time_at_the_top(), "12:59") == 0);
}

static void The_minute_comes_after_the_hour(void)
{
    ui_open_now(&ui_WelcomeScreen);
    s_times_chosen = 0;
    ui_AlarmTime_open(3, 58, on_time);
    wait(500);
    tap(250, 180);
    wait(1000);
    tap_the_box();
    CHECK(ui_is_open(&ui_AlarmMinuteScreen) && strcmp(time_at_the_top(), "4:58") == 0);

    /* Back to the hour, which is kept, also below the numbers */
    for(int y = 80; y <= 300; y += 220) {
        swipe(80, y, 280, y);
        CHECK(ui_is_open(&ui_AlarmHourScreen) && s_times_chosen == 0 && hour_at_the_top() == 4 && HOUR_IN_BOX() == 4);
        tap_the_box();
        CHECK(ui_is_open(&ui_AlarmMinuteScreen));
    }

    /* Another hour, and on to the end */
    swipe(80, 80, 280, 80);
    tap(250, 180);
    wait(1000);
    tap_the_box();
    CHECK(strcmp(time_at_the_top(), "5:58") == 0);
    for(int i = 0; i < 3; i++) {
        tap(240, 185);
        wait(1000);
    }
    CHECK(strcmp(time_at_the_top(), "5:01") == 0);
    tap_the_box();
    CHECK(s_times_chosen == 1 && s_chosen_hour == 5 && s_chosen_minute == 1 && ui_is_open(&ui_WelcomeScreen));
    ui_back();  /* The steps are closed, so this can't go back into them */
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen));

    /* Swiping left goes on too, and dragging the numbers does neither */
    for(int y = 80; y <= 300; y += 220) {
        open_minute(5, 7, on_time);
        SWIPE_LEFT();
        SWIPE_RIGHT();
        wait(1000);
        const int minute = MINUTE_IN_BOX();
        CHECK(ui_is_open(&ui_AlarmMinuteScreen) && s_times_chosen == (y == 80 ? 1 : 2));
        swipe(280, y, 80, y);
        CHECK(s_times_chosen == (y == 80 ? 2 : 3) && s_chosen_minute == minute && ui_is_open(&ui_WelcomeScreen));
    }
}

static void The_minute_is_kept_until_the_caller_starts_again(void)
{
    for(int moving = 0; moving < 2; moving++) {
        s_times_chosen = 0;
        open_minute(3, 20, on_time_with_more_to_ask);
        tap(240, 185);
        wait(moving ? 50 : 1000);  /* Also when it goes back before the numbers stopped */
        CHECK(strcmp(time_at_the_top(), "3:21") == 0);

        /* Back to the hour, twice, and on again. Another hour changes nothing about the minute */
        swipe(80, 80, 280, 80);
        CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 3 && HOUR_IN_BOX() == 3);
        tap_the_box();
        CHECK(strcmp(time_at_the_top(), "3:21") == 0 && MINUTE_IN_BOX() == 21);
        swipe(80, 80, 280, 80);
        tap(250, 180);
        wait(1000);
        tap_the_box();
        CHECK(strcmp(time_at_the_top(), "4:21") == 0 && MINUTE_IN_BOX() == 21);

        /* On to a next step, back over both, and on again */
        tap_the_box();
        CHECK(ui_is_open(&EMPTY) && s_times_chosen == 1 && s_chosen_hour == 4 && s_chosen_minute == 21);
        SWIPE_RIGHT();
        CHECK(ui_is_open(&ui_AlarmMinuteScreen) && strcmp(time_at_the_top(), "4:21") == 0 && MINUTE_IN_BOX() == 21);
        swipe(80, 80, 280, 80);
        tap_the_box();
        tap_the_box();
        CHECK(ui_is_open(&EMPTY) && s_times_chosen == 2 && s_chosen_hour == 4 && s_chosen_minute == 21);

        /* Starting again gives the caller's time, after the last step and after cancelling */
        open_minute(9, 45, on_time_with_more_to_ask);
        CHECK(strcmp(time_at_the_top(), "9:45") == 0 && MINUTE_IN_BOX() == 45);
        tap(240, 185);
        wait(1000);
        CHECK(strcmp(time_at_the_top(), "9:46") == 0);
        swipe(80, 80, 280, 80);
        swipe(80, 80, 280, 80);
        CHECK(ui_is_open(&ui_WelcomeScreen) && s_times_chosen == 2);
        open_minute(9, 45, on_time_with_more_to_ask);
        CHECK(strcmp(time_at_the_top(), "9:45") == 0 && MINUTE_IN_BOX() == 45);

        /* Not while it is open */
        ui_AlarmTime_open(1, 1, NULL);
        wait(500);
        CHECK(ui_is_open(&ui_AlarmMinuteScreen) && strcmp(time_at_the_top(), "9:45") == 0);
        swipe(80, 80, 280, 80);
        ui_AlarmTime_open(1, 1, NULL);
        wait(500);
        CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 9);
        tap_the_box();
        CHECK(strcmp(time_at_the_top(), "9:45") == 0);
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* AM / PM and the days, after the hour and the minute */
static ui_alarm_t s_alarm;
static int s_alarms;

static void on_alarm(const ui_alarm_t * alarm)
{
    s_alarm = *alarm;
    s_alarms++;
    ui_open(&ui_WelcomeScreen);  /* The screen that started it, which closes every step */
}

/* Stays, so that the result can be asked for again */
static void on_alarm_stay(const ui_alarm_t * alarm)
{
    s_alarm = *alarm;
    s_alarms++;
}

#define TAP_AM()      tap(91, 101)
#define TAP_PM()      tap(269, 101)
#define TAP_DAY(day)  tap(170, 135 + 32 * (day))
#define TAP_DONE()    tap(288, 243)

/* From WelcomeScreen, as a caller would, and on to the days */
static void open_alarm_days(int hour, int minute, uint8_t days, void (*done)(const ui_alarm_t * alarm))
{
    ui_open_now(&ui_WelcomeScreen);
    s_alarms = 0;
    ui_Alarm_open(&(ui_alarm_t){ .hour = hour, .minute = minute, .days = days }, done);
    wait(500);
    CHECK(ui_is_open(&ui_AlarmHourScreen));
    tap_the_box();
    tap_the_box();
    CHECK(ui_is_open(&ui_AlarmRepeatScreen));
}

/* The AM or PM that has the box around it, or "" */
static const char * chosen_half(void)
{
    const bool am = lv_obj_has_state(lv_obj_get_child(lv_scr_act(), 3), LV_STATE_CHECKED);
    const bool pm = lv_obj_has_state(lv_obj_get_child(lv_scr_act(), 5), LV_STATE_CHECKED);
    return am == pm ? "" : am ? "AM" : "PM";
}

static int ticked_days(void)
{
    int days = 0;
    for(int day = 0; day < 7; day++) {
        if(ui_CheckRow_is_ticked(lv_obj_get_child(lv_scr_act(), 7 + day))) days |= (int)UI_ALARM_DAY(day);
    }
    return days;
}

static void The_alarm_days_come_after_the_minute_and_are_kept(void)
{
    open_alarm_days(15, 42, 0, on_alarm);
    CHECK(strcmp(time_at_the_top(), "3:42") == 0 && strcmp(chosen_half(), "PM") == 0 && ticked_days() == 0);
    TAP_AM();
    TAP_AM();  /* It stays chosen */
    TAP_DAY(0);
    TAP_DAY(4);
    TAP_DAY(4);
    TAP_DAY(6);
    CHECK(strcmp(chosen_half(), "AM") == 0 && ticked_days() == 0x41 && s_alarms == 0);

    /* Back to the minute, also with a swipe that starts on a day or on the tick, which does nothing else */
    for(int way = 0; way < 3; way++) {
        const int y = way == 0 ? 60 : way == 1 ? 231 : 243;
        swipe(way == 2 ? 290 : 130, y, way == 2 ? 350 : 300, y);
        CHECK(ui_is_open(&ui_AlarmMinuteScreen) && strcmp(time_at_the_top(), "3:42") == 0 && s_alarms == 0);
        tap_the_box();
        CHECK(ui_is_open(&ui_AlarmRepeatScreen) && strcmp(chosen_half(), "AM") == 0 && ticked_days() == 0x41);
    }

    /* Back to the hour, and another time. AM and the days stay */
    swipe(80, 60, 280, 60);
    swipe(80, 80, 280, 80);
    CHECK(ui_is_open(&ui_AlarmHourScreen));
    tap(250, 180);
    wait(1000);
    tap_the_box();
    tap(240, 185);
    wait(1000);
    tap_the_box();
    CHECK(strcmp(time_at_the_top(), "4:43") == 0 && strcmp(chosen_half(), "AM") == 0 && ticked_days() == 0x41);
    SWIPE_LEFT();  /* Only the tick finishes */
    CHECK(ui_is_open(&ui_AlarmRepeatScreen) && s_alarms == 0);
    TAP_DONE();
    wait(500);
    CHECK(s_alarms == 1 && s_alarm.hour == 4 && s_alarm.minute == 43 && s_alarm.days == 0x41);
    CHECK(ui_is_open(&ui_WelcomeScreen));
    ui_back();  /* The steps are closed */
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen));
}

static void Every_mix_of_days_can_be_chosen(void)
{
    open_alarm_days(7, 0, 0, on_alarm_stay);
    TAP_DONE();
    CHECK(s_alarms == 1 && s_alarm.days == 0);  /* Once only */
    int days = 0;
    for(int i = 1; i < 128; i++) {
        int day = 0;  /* One day changes each time, and every mix comes once */
        while(!(i & (1 << day))) day++;
        days ^= 1 << day;
        TAP_DAY(day);
        TAP_DONE();
        CHECK(s_alarm.days == days && ticked_days() == days && s_alarm.hour == 7 && s_alarm.minute == 0);
    }
    CHECK(s_alarms == 128);
    open_alarm_days(7, 0, 0xFF, on_alarm);  /* A caller's days are shown, and there is no eighth */
    CHECK(ticked_days() == 0x7F);
    TAP_DONE();
    wait(500);
    CHECK(s_alarm.days == 0x7F);
}

static void The_alarm_hour_has_24_hours(void)
{
    for(int hour = 0; hour < 24; hour++) {
        open_alarm_days(hour, 5, 0, on_alarm_stay);
        char expected[16];
        lv_snprintf(expected, sizeof(expected), "%d:05", hour % 12 ? hour % 12 : 12);
        CHECK(strcmp(time_at_the_top(), expected) == 0 && strcmp(chosen_half(), hour < 12 ? "AM" : "PM") == 0);
        TAP_DONE();
        CHECK(s_alarm.hour == hour);
        TAP_PM();
        TAP_DONE();
        CHECK(s_alarm.hour == hour % 12 + 12);
        TAP_AM();
        TAP_DONE();
        CHECK(s_alarm.hour == hour % 12);
    }
    open_alarm_days(99, 99, 0, on_alarm_stay);
    TAP_DONE();
    CHECK(s_alarm.hour == 23 && s_alarm.minute == 59);

    /* Not while one of the three is open */
    const ui_screen_t * const steps[] = { &ui_AlarmRepeatScreen, &ui_AlarmMinuteScreen, &ui_AlarmHourScreen };
    for(int step = 0; step < 3; step++) {
        CHECK(ui_is_open(steps[step]));
        ui_Alarm_open(&(ui_alarm_t){ .hour = 1 }, on_alarm);
        wait(500);
        CHECK(ui_is_open(steps[step]));
        if(step == 0) {
            TAP_DONE();
            CHECK(s_alarm.hour == 23);  /* Still the first caller's function and time */
        }
        if(step < 2) swipe(80, 80, 280, 80);
    }

    /* Back from the hour cancels */
    s_alarms = 0;
    swipe(80, 80, 280, 80);
    CHECK(ui_is_open(&ui_WelcomeScreen) && s_alarms == 0);
}

static void The_24_hour_display_has_no_AM_or_PM(void)
{
    ui_AlarmRepeatScreen_set_24_hour(true);
    open_alarm_days(15, 30, 0, on_alarm_stay);
    CHECK(strcmp(time_at_the_top(), "15:30") == 0);
    for(int i = 3; i <= 6; i++) CHECK(lv_obj_has_flag(lv_obj_get_child(lv_scr_act(), i), LV_OBJ_FLAG_HIDDEN));
    TAP_AM();
    TAP_DONE();
    CHECK(s_alarms == 1 && s_alarm.hour == 15 && s_alarm.minute == 30);

    ui_AlarmRepeatScreen_set_24_hour(false);  /* Also while it is open */
    CHECK(strcmp(time_at_the_top(), "3:30") == 0 && strcmp(chosen_half(), "PM") == 0);
    for(int i = 3; i <= 6; i++) CHECK(!lv_obj_has_flag(lv_obj_get_child(lv_scr_act(), i), LV_OBJ_FLAG_HIDDEN));
    ui_AlarmRepeatScreen_set_24_hour(true);
    CHECK(strcmp(time_at_the_top(), "15:30") == 0);

    /* The hour picker then offers 0 to 23, so that both halves of the day can be chosen */
    open_alarm_days(15, 30, 0, on_alarm_stay);
    swipe(80, 60, 280, 60);
    swipe(80, 80, 280, 80);
    CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 15);
    tap(250, 180);  /* One hour on */
    wait(1000);
    tap_the_box();
    tap_the_box();
    CHECK(strcmp(time_at_the_top(), "16:30") == 0);
    TAP_DONE();
    CHECK(s_alarm.hour == 16 && s_alarm.minute == 30);

    ui_AlarmRepeatScreen_set_24_hour(false);
    ui_AlarmHourScreen_set_24_hour(false);
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- ColorPickerScreen and the colours it changes ---- */
static bool same_color(lv_color_t color, uint32_t hex) { return color.full == lv_color_hex(hex).full; }

/* The three examples in Figma, each as its layers have it */
static void One_hue_makes_the_colours_of_the_examples(void)
{
    static const struct { int hue; uint32_t background, dark; } EXAMPLES[] = {
        { 338, 0xFFD5E5, 0x9F3C60 },  /* AppMenuScreen:theme-rose */
        { 155, 0xD5FFEE, 0x2D7658 },  /* NowPlayingScreen:theme-mint */
        { 38,  0xFFF0D5, 0x816431 },  /* MoodPickerScreen:theme-amber */
    };
    ui_colors_t colors, original;
    ui_theme_colors(UI_THEME_ORIGINAL, &original);
    CHECK(memcmp(&original, &ui_colors, sizeof(original)) == 0);
    for(size_t i = 0; i < sizeof(EXAMPLES) / sizeof(EXAMPLES[0]); i++) {
        ui_theme_colors(EXAMPLES[i].hue, &colors);
        CHECK(same_color(colors.background, EXAMPLES[i].background) && same_color(colors.text_blue, EXAMPLES[i].dark));

        /* What stays */
        CHECK(colors.text.full == original.text.full && colors.icon.full == original.icon.full);
        CHECK(colors.error.full == original.error.full && colors.track.full == original.track.full);
        CHECK(colors.mood_sad.full == original.mood_sad.full && colors.mood_neutral.full == original.mood_neutral.full &&
              colors.mood_happy.full == original.mood_happy.full);
    }
    ui_theme_colors(338, &colors);
    CHECK(same_color(colors.accent, 0xCB8CA4) && same_color(colors.accent_soft, 0xFAC1D6));  /* As they look there */
}

static double linear(int channel, int most)
{
    const double c = (double)channel / most;
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

/* Of the colours as the display shows them. https://www.w3.org/TR/WCAG22/#dfn-contrast-ratio */
static double contrast(lv_color_t a, lv_color_t b)
{
    const double one = 0.2126 * linear(a.ch.red, 31) + 0.7152 * linear(a.ch.green, 63) + 0.0722 * linear(a.ch.blue, 31),
                 other = 0.2126 * linear(b.ch.red, 31) + 0.7152 * linear(b.ch.green, 63) + 0.0722 * linear(b.ch.blue, 31);
    return (LV_MAX(one, other) + 0.05) / (LV_MIN(one, other) + 0.05);
}

static void Text_can_be_read_in_every_colour(void)
{
    ui_colors_t original;
    ui_theme_colors(UI_THEME_ORIGINAL, &original);
    double worst = 21;
    for(int hue = 0; hue < 360; hue++) {
        ui_colors_t c;
        ui_theme_colors(hue, &c);
        /* Titles, and the pale text on dark buttons */
        const double title = contrast(c.text_blue, c.background);
        worst = LV_MIN(worst, title);
        CHECK(title >= 4.5);
        /* Titles and icons on rows, buttons and keys, where the original colours have a little less than 4.5 */
        CHECK(contrast(c.text_blue, c.accent_soft) >= LV_MIN(4.5, contrast(original.text_blue, original.accent_soft)) - 0.05);
        CHECK(contrast(c.text_blue, c.accent_mid) >= contrast(original.text_blue, original.accent_mid) - 0.05);
        CHECK(contrast(c.text_blue, c.key) >= contrast(original.text_blue, original.key) - 0.05);
        /* Black text */
        const lv_color_t behind[] = { c.background, c.accent, c.accent_soft, c.accent_mid, c.key, c.keyboard };
        for(size_t i = 0; i < sizeof(behind) / sizeof(behind[0]); i++) CHECK(contrast(c.text, behind[i]) >= 4.5);
    }
    printf("  the least contrast of a title is %.2f\n", worst);
}

static void open_colours(void)
{
    ui_theme_set(UI_THEME_ORIGINAL);
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();
    ui_open(&ui_ClockScreen);
    wait(500);
    ui_open(&ui_ColorPickerScreen);
    memset(&ui_sim_colours, 0, sizeof(ui_sim_colours));
    ui_ColorPickerScreen_refresh();
    wait(500);
}

static bool is_original(void)
{
    ui_colors_t original;
    ui_theme_colors(UI_THEME_ORIGINAL, &original);
    return ui_sim_colours.themes == 0 && memcmp(&original, &ui_colors, sizeof(original)) == 0;
}

#define PANEL_COLOR() s_shown[230][60]  /* Next to its text */

static void Dragging_previews_a_colour_and_changes_nothing(void)
{
    open_colours();
    const lv_color_t before = PANEL_COLOR();
    CHECK(READS("Drag to pick\na colour") && READS("Close") && !READS("Keep it"));
    press(44, 118);
    CHECK(READS("Like this?") && READS("Keep it") && READS("Cancel") && READS("Back to original"));
    const lv_color_t rose = PANEL_COLOR();
    ui_colors_t colors;
    ui_theme_colors(333, &colors);
    CHECK(rose.full != before.full && rose.full == colors.background.full);

    /* The ring and the colours follow the finger, also as far as a swipe in every direction */
    static const lv_point_t STOPS[] = { {300, 118}, {180, 60}, {180, 180}, {60, 100} };
    lv_color_t last = rose;
    for(size_t i = 0; i < sizeof(STOPS) / sizeof(STOPS[0]); i++) {
        slide_slowly(STOPS[i].x, STOPS[i].y);
        wait(50);
        CHECK(ui_is_open(&ui_ColorPickerScreen) && !ui_has_overlay());
        CHECK(PANEL_COLOR().full != last.full);
        last = PANEL_COLOR();
        CHECK(s_shown[STOPS[i].y][STOPS[i].x - 23].full == lv_color_white().full);  /* The edge of the ring */
        CHECK(is_original());
    }
    lift();
    CHECK(PANEL_COLOR().full == last.full && READS("Keep it"));  /* It stays while the user thinks */

    /* The finger can go anywhere. The ring stops short of the question */
    press(180, 100);
    static const lv_point_t EDGES[] = { {0, 0}, {359, 0}, {359, 359}, {180, 359}, {0, 359}, {180, 0}, {0, 180} };
    for(size_t i = 0; i < sizeof(EDGES) / sizeof(EDGES[0]); i++) {
        drag_to(EDGES[i].x, EDGES[i].y);
        wait(50);
        CHECK(s_shown[230][60].full == s_shown[340][180].full);
        CHECK(READS("Like this?") && is_original());
    }
    lift();
    CHECK(ui_is_open(&ui_ColorPickerScreen) && READS("Keep it") && is_original());
}

/* Cancel shows the old colours again, and so does every other way out */
static void Only_keep_it_changes_the_colours(void)
{
    open_colours();
    const lv_color_t before = PANEL_COLOR();
    for(int i = 0; i < 2; i++) {
        tap_at(300, 118);
        CHECK(PANEL_COLOR().full != before.full);
        tap_at(119, 280);  /* Cancel */
        CHECK(PANEL_COLOR().full == before.full && READS("Close") && !READS("Keep it") && is_original());
        CHECK(ui_is_open(&ui_ColorPickerScreen));
    }
    tap_at(180, 310);  /* Close */
    CHECK(ui_is_open(&ui_ClockScreen) && is_original());

    open_colours();
    tap_at(300, 118);
    swipe(80, 236, 280, 236);  /* On the panel */
    CHECK(ui_is_open(&ui_ClockScreen) && is_original());

    open_colours();
    tap_at(300, 118);
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen) && is_original());
    CHECK(count_pixels(ui_colors.background) > 10000);

    /* Between the buttons there is nothing to press, and not the gradient either */
    open_colours();
    tap_at(100, 230);
    CHECK(READS("Close") && ui_is_open(&ui_ColorPickerScreen));
}

static void Keep_it_colours_what_opens_and_is_remembered(void)
{
    open_colours();
    tap_at(300, 118);
    const lv_color_t chosen = PANEL_COLOR();
    tap_at(241, 280);
    CHECK(ui_is_open(&ui_ClockScreen) && ui_sim_colours.themes == 1);
    CHECK(ui_colors.background.full == chosen.full && count_pixels(chosen) > 10000);
    ui_colors_t colors;
    ui_theme_colors(ui_sim_colours.hue, &colors);
    CHECK(memcmp(&colors, &ui_colors, sizeof(colors)) == 0);

    /* The picker itself has them now, and Cancel goes back to them */
    ui_open(&ui_ColorPickerScreen);
    wait(500);
    CHECK(PANEL_COLOR().full == chosen.full);
    tap_at(100, 118);
    CHECK(PANEL_COLOR().full != chosen.full);
    tap_at(119, 280);
    CHECK(PANEL_COLOR().full == chosen.full && ui_sim_colours.themes == 1);

    /* Back to original */
    tap_at(100, 118);
    tap_at(180, 325);
    CHECK(ui_is_open(&ui_ClockScreen) && ui_sim_colours.themes == 2 && ui_sim_colours.hue == UI_THEME_ORIGINAL);
    CHECK(same_color(ui_colors.background, 0xD6D5FF) && count_pixels(ui_colors.background) > 10000);

    /* With nothing to go back to, as after the command that opens a screen by name */
    ui_open_now(&ui_ColorPickerScreen);
    ui_screen_forget_history();
    wait(100);
    tap_at(300, 118);
    tap_at(241, 280);
    CHECK(ui_is_open(&ui_ColorPickerScreen) && READS("Close") && PANEL_COLOR().full == chosen.full);
    ui_theme_set(UI_THEME_ORIGINAL);
    ui_open_now(&ui_WelcomeScreen);
}

/* How many of the seven dots are dark */
static int days_shown(void)
{
    int days = 0;
    for(int i = 0; i < 7; i++) days += s_shown[243][114 + 22 * i].full == ui_colors.text_blue.full;
    return days;
}

static void Seven_days_unlock_the_colours(void)
{
    open_colours();
    ui_sim_colours.locked = true;
    for(int days = 0; days <= 6; days++) {
        ui_sim_colours.days = days;
        ui_ColorPickerScreen_refresh();
        wait(100);
        CHECK(days_shown() == days && READS("To-do list") && !READS("Close"));
    }
    swipe(60, 118, 60, 60);  /* There is no gradient to drag on */
    CHECK(!READS("Keep it") && is_original());
    tap_at(180, 288);
    CHECK(ui_is_open(&ui_ToDoScreen));
    ui_ColorPickerScreen_refresh();  /* Closed */
    ui_back();
    wait(500);
    CHECK(ui_is_open(&ui_ColorPickerScreen) && days_shown() == 6);

    /* It opens by itself, also under a finger */
    press(180, 288);
    ui_sim_colours.locked = false;
    ui_ColorPickerScreen_refresh();
    wait(100);
    lift();
    wait(500);
    CHECK(ui_is_open(&ui_ColorPickerScreen) && READS("Drag to pick\na colour"));

    /* What is being chosen stays when something else changes */
    press(300, 118);
    ui_sim_colours.days = 0;
    ui_ColorPickerScreen_refresh();
    lift();
    CHECK(READS("Keep it"));
    ui_open_now(&ui_WelcomeScreen);
}

/* False if one of the colours that the user can change is on the display as it was originally */
static bool has_no_original_colour(const char * name)
{
    ui_colors_t o;
    ui_theme_colors(UI_THEME_ORIGINAL, &o);
    const struct { const char * name; lv_color_t color; } OLD[] = {
        {"background", o.background}, {"text_blue", o.text_blue}, {"key", o.key}, {"keyboard", o.keyboard},
        {"tick_box", o.tick_box}, {"accent", o.accent}, {"accent_soft", o.accent_soft}, {"accent_mid", o.accent_mid},
        {"tint", o.tint},
    };
    bool none = true;
    for(size_t k = 0; k < sizeof(OLD) / sizeof(OLD[0]); k++) {
        const int count = count_pixels(OLD[k].color);
        if(count <= 20) continue;  /* A few pixels of a picture may have it by chance */
        printf("  %s has %d pixels of the original %s\n", name, count, OLD[k].name);
        none = false;
    }
    return none;
}

/* A new screen that has a colour of its own where it should use ui_colors fails here */
static void Every_screen_follows_the_colour(void)
{
    static const int HUES[] = { 338, 155, 38 };
    const ui_screen_t * screen;
    for(size_t i = 0; (screen = ui_test_screen(i)) != NULL; i++) {
        for(size_t j = 0; j < sizeof(HUES) / sizeof(HUES[0]); j++) {
            ui_theme_set(UI_THEME_ORIGINAL);
            ui_open_now(&ui_WelcomeScreen);
            wait(100);
            ui_theme_set(HUES[j]);
            CHECK(ui_show_screen(screen->name));
            wait(500);
            CHECK(has_no_original_colour(screen->name));
            ui_close_message();  /* Also LowBatteryScreen, or it would hide those after it */
            ui_close_screensaver();
        }
    }
    ui_theme_set(UI_THEME_ORIGINAL);
    ui_open_now(&ui_WelcomeScreen);
    wait(500);
}

/* Opens the screen in another colour, after it was open in the original ones */
static void open_recoloured(const ui_screen_t * screen)
{
    ui_theme_set(UI_THEME_ORIGINAL);
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(screen);
    wait(100);
    ui_open_now(&ui_WelcomeScreen);
    ui_theme_set(338);
    ui_open_now(screen);
}

static void set_setup(ui_setup_state_t state, const char * chosen);

/* The same for what the screens of the alarms, the timer, uploads, songs and the radio show in their other states */
static void Every_state_of_a_screen_follows_the_colour(void)
{
    open_recoloured(&ui_NowPlayingScreen);
    ui_sim_timer_set(UI_TIMER_PAUSED, 600, 384000);
    for(int state = UI_RADIO_STOPPED; state <= UI_RADIO_LIVE; state++) {
        ui_NowPlayingScreen_set_radio(&(ui_radio_t){ .state = (ui_radio_state_t)state, .station = "Radio", .song = "Song" });
        ui_NowPlayingScreen_set_unread(2);
        wait(500);
        CHECK(has_no_original_colour("NowPlayingScreen with the radio"));
    }

    static const ui_timer_state_t TIMERS[] = { UI_TIMER_RUNNING, UI_TIMER_PAUSED, UI_TIMER_FINISHED };
    for(int i = 0; i < 3; i++) {
        ui_sim_timer_set(TIMERS[i], 600, i < 2 ? 384000 : 0);
        open_recoloured(&ui_TimerRunningScreen);
        wait(200);
        CHECK(ui_is_open(&ui_TimerRunningScreen) && has_no_original_colour("TimerRunningScreen"));
    }
    ui_sim_timer_set(UI_TIMER_NONE, 0, 0);
    ui_sim_sound = UI_SOUND_MUSIC;
    open_recoloured(&ui_TimerSetScreen);
    wait(500);
    CHECK(has_no_original_colour("TimerSetScreen with music"));
    ui_sim_sound = UI_SOUND_NONE;

    static const ui_ringing_t RINGING[] = { { .alarm = true }, { .timer = true }, { .alarm = true, .timer = true } };
    for(int i = 0; i < 3; i++) {
        ui_RingingScreen_show(&RINGING[i]);
        wait(100);
        CHECK(has_no_original_colour("RingingScreen"));
    }
    ui_RingingScreen_show(&(ui_ringing_t){ 0 });

    for(int state = UI_UPLOAD_STARTING; state <= UI_UPLOAD_UNREADABLE_CARD; state++) {
        open_recoloured(&ui_UploadScreen);
        ui_UploadScreen_set(&(ui_upload_t){
            .state = (ui_upload_state_t)state, .address = "http://192.168.1.20", .pin = "482913", .network = "Mika-upload",
            .password = "starlight", .file = "Song.mp3", .percent = 62, .files = 2,
        });
        wait(200);
        CHECK(has_no_original_colour("UploadScreen"));
        /* A code can only be read if it is dark on light, so it is black on white in every colour */
        if(state == UI_UPLOAD_READY || state == UI_UPLOAD_HOTSPOT) {
            CHECK(count_pixels(lv_color_white()) > 3000 && count_pixels(lv_color_black()) > 2000);
        }
    }

    for(int state = UI_SETUP_STARTING; state <= UI_SETUP_FAILED; state++) {
        open_recoloured(&ui_PhoneSetupScreen);
        set_setup((ui_setup_state_t)state, "Home Wi-Fi");
        wait(200);
        CHECK(has_no_original_colour("PhoneSetupScreen"));
        if(state == UI_SETUP_WAITING) CHECK(count_pixels(lv_color_white()) > 3000 && count_pixels(lv_color_black()) > 2000);
    }

    static const ui_headphones_t HEADPHONES[] = {
        { .address = {1}, .name = "Sony", .paired = true, .connected = true, .battery = 80 },
        { .address = {2}, .name = "New", .battery = -1 },
    };
    for(int state = UI_BLUETOOTH_OFF; state <= UI_BLUETOOTH_OTHER_FIRMWARE; state++) {
        open_recoloured(&ui_BluetoothDevicesScreen);
        ui_BluetoothDevicesScreen_set((ui_bluetooth_t)state, HEADPHONES, 1);
        wait(200);
        CHECK(has_no_original_colour("BluetoothDevicesScreen"));
    }
    for(int count = 0; count <= 2; count++) {
        open_recoloured(&ui_BluetoothAddScreen);
        ui_BluetoothAddScreen_set(HEADPHONES, count, count == 1);
        wait(200);
        CHECK(has_no_original_colour("BluetoothAddScreen"));
    }
    for(int state = UI_HEADPHONES_CONNECTING; state <= UI_HEADPHONES_NO_MUSIC; state++) {
        ui_BluetoothStatusScreen_set((ui_headphones_state_t)state, "Sony", 80);
        open_recoloured(&ui_BluetoothStatusScreen);
        wait(200);
        CHECK(has_no_original_colour("BluetoothStatusScreen"));
    }
    for(int state = UI_QUICK_BLUETOOTH_OFF; state <= UI_QUICK_BLUETOOTH_FAILED; state++) {
        ui_QuickSettingsScreen_set_bluetooth((ui_quick_bluetooth_t)state);
        open_recoloured(&ui_QuickSettingsScreen);
        wait(200);
        CHECK(has_no_original_colour("QuickSettingsScreen with Bluetooth"));
    }
    ui_QuickSettingsScreen_set_bluetooth(UI_QUICK_BLUETOOTH_NONE);

    static const ui_alarm_item_t ALARMS[] = { { 1, { 6, 30, 0x1F }, true }, { 2, { 9, 0, 0 }, false } };
    for(int count = 0; count <= 2; count++) {
        open_recoloured(&ui_AlarmListScreen);
        ui_AlarmListScreen_set(ALARMS, count, count != 1, 440);  /* With one, the time is unknown */
        wait(200);
        CHECK(has_no_original_colour("AlarmListScreen"));
    }

    static const char * const NAMES[] = { "Groove Salad", "Radio Paradise" };
    for(int i = 0; i < 4; i++) {
        open_recoloured(&ui_RadioStationsScreen);
        ui_RadioStationsScreen_set(NAMES, i ? 2 : 0, i != 1);
        ui_RadioStationsScreen_set_playing(i ? 1 : -1, i == 3);
        wait(200);
        CHECK(has_no_original_colour("RadioStationsScreen"));
    }

    for(int i = 0; i < 4; i++) {
        ui_sim_songs = (ui_sim_songs_t){ .count = i > 1 ? 5 : 0 };
        open_recoloured(&ui_LibraryScreen);
        ui_LibraryScreen_set_playing(2);
        ui_LibraryScreen_update(i == 0);
        wait(200);
        CHECK(has_no_original_colour("LibraryScreen"));
        if(i < 2) continue;
        if(i == 2) lv_event_send(lv_obj_get_child(lv_scr_act(), -1), LV_EVENT_CLICKED, NULL);  /* A-Z */
        else {
            lv_obj_t * row = lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 0), 4);
            lv_event_send(row, LV_EVENT_PRESSED, NULL);
            lv_event_send(row, LV_EVENT_LONG_PRESSED, NULL);
        }
        wait(200);
        CHECK(READS("Cancel") && has_no_original_colour("The panels of LibraryScreen"));
    }
    ui_sim_songs = (ui_sim_songs_t){ 0 };

    ui_theme_set(UI_THEME_ORIGINAL);
    ui_open_now(&ui_WelcomeScreen);
    wait(500);
}

static bool open_and_close(int times, const ui_screen_t * extra)
{
    int32_t blocks, bytes;
    const bool passed = ui_test_open_close(times, extra, wait, &blocks, &bytes);
    ui_screen_forget_history();  /* Or a later test that opens a screen would go back to where this one had it */
    printf("  %s: %d blocks never freed, %d bytes less free. %s\n", extra ? extra->name : "All screens",
           (int)blocks, (int)bytes, passed ? "No leak" : "Leaks");
    return passed;
}

/* ---- The timer ---- */
/* TimerSetScreen as the menu would leave it, without a timer: with home to go back to */
static void open_timer(uint32_t custom)
{
    ui_sim_timer_set(UI_TIMER_NONE, 0, 0);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_screen_forget_history();
    ui_TimerSetScreen_set_custom(custom);
    ui_open(&ui_TimerSetScreen);
    wait(500);
    CHECK(ui_is_open(&ui_TimerSetScreen));
}

#define TAP_CUSTOM() tap_at(180, 254)

/* The time at the top of the screens that ask for a custom one. The first label, as on the date screens */
static bool timer_at_the_top(const char * time)
{
    return strcmp(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 0), 0)), time) == 0;
}

static void Quick_timers_start_at_once(void)
{
    static const struct { int x, y; uint32_t seconds; } PRESETS[] = {
        { 113, 114, 60 }, { 247, 114, 300 }, { 113, 182, 600 }, { 247, 182, 1500 },
    };
    for(size_t i = 0; i < sizeof(PRESETS) / sizeof(PRESETS[0]); i++) {
        open_timer(900);
        tap_at(PRESETS[i].x, PRESETS[i].y);
        CHECK(ui_sim_asked.timer_starts == 1 && ui_sim_asked.timer_seconds == PRESETS[i].seconds);
        CHECK(ui_is_open(&ui_TimerRunningScreen));
        CHECK(ui_sim_asked.timer_custom == 0);  /* Not a custom time */
    }

    open_timer(900);
    swipe(60, 114, 300, 114);  /* Back, from on top of the buttons */
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.timer_starts == 0);

    /* One that cannot be started leaves the screen */
    ui_sim_timer_refused = true;
    open_timer(900);
    tap_at(113, 114);
    CHECK(ui_sim_asked.timer_starts == 1 && ui_is_open(&ui_TimerSetScreen));
    ui_sim_timer_refused = false;
}

static void A_custom_timer_is_asked_for_and_remembered(void)
{
    open_timer(900);
    TAP_CUSTOM();
    CHECK(ui_is_open(&ui_TimerHoursScreen) && timer_at_the_top("0:15:00"));
    tap(245, 185);  /* 1 hour */
    wait(1000);
    tap_the_box();
    CHECK(ui_is_open(&ui_TimerMinutesScreen));
    tap(300, 185);  /* 2 more minutes */
    wait(1000);
    swipe(280, 80, 80, 80);  /* On, from above the numbers */
    CHECK(ui_is_open(&ui_TimerSecondsScreen));
    tap(115, 185);  /* The second before 0 */
    wait(1000);
    CHECK(timer_at_the_top("1:17:59") && ui_sim_asked.timer_starts == 0);

    /* Each step keeps its number when going back and on again */
    swipe(80, 60, 280, 60);
    CHECK(ui_is_open(&ui_TimerMinutesScreen) && timer_at_the_top("1:17:59"));
    swipe(80, 60, 280, 60);
    CHECK(ui_is_open(&ui_TimerHoursScreen) && timer_at_the_top("1:17:59"));
    tap_the_box();
    tap_the_box();
    tap_the_box();
    CHECK(ui_sim_asked.timer_starts == 1 && ui_sim_asked.timer_seconds == 3600 + 17 * 60 + 59);
    CHECK(ui_sim_asked.timer_custom == 3600 + 17 * 60 + 59 && ui_is_open(&ui_TimerRunningScreen));
    SWIPE_RIGHT();  /* Home, and not back to the seconds */
    CHECK(ui_is_open(&ui_NowPlayingScreen));

    /* It is offered next time, and going back keeps nothing */
    ui_event_timer_cancel();
    ui_open(&ui_TimerSetScreen);
    wait(500);
    TAP_CUSTOM();
    CHECK(timer_at_the_top("1:17:59"));
    tap(245, 185);
    wait(1000);
    swipe(80, 60, 280, 60);
    CHECK(ui_is_open(&ui_TimerSetScreen));
    TAP_CUSTOM();
    CHECK(timer_at_the_top("1:17:59") && ui_sim_asked.timer_starts == 1);
}

static void A_custom_timer_is_from_5_seconds_to_24_hours(void)
{
    /* The seconds of less than a minute start at 5, after which comes 5 again */
    open_timer(5);
    TAP_CUSTOM();
    tap_the_box();
    tap_the_box();
    CHECK(timer_at_the_top("0:00:05"));
    tap(115, 185);
    wait(1000);
    CHECK(timer_at_the_top("0:00:59"));
    tap(245, 185);
    wait(1000);
    CHECK(timer_at_the_top("0:00:05"));
    tap_the_box();
    CHECK(ui_sim_asked.timer_seconds == 5);

    /* Also after taking the last minute away */
    open_timer(62);
    TAP_CUSTOM();
    tap_the_box();
    tap(115, 185);  /* No minutes */
    wait(1000);
    tap_the_box();
    CHECK(timer_at_the_top("0:00:05"));
    tap_the_box();
    CHECK(ui_sim_asked.timer_seconds == 5);

    /* 24 hours is the end: there are no minutes and seconds to ask for */
    open_timer(24 * 60 * 60 - 1);
    TAP_CUSTOM();
    CHECK(timer_at_the_top("23:59:59"));
    tap(245, 185);
    wait(1000);
    CHECK(timer_at_the_top("24:00:00"));
    tap_the_box();
    CHECK(ui_sim_asked.timer_starts == 1 && ui_sim_asked.timer_seconds == 24 * 60 * 60);
    CHECK(ui_is_open(&ui_TimerRunningScreen));

    /* And after it come 0 hours again, with the minutes and seconds as they were */
    ui_event_timer_cancel();
    wait(500);
    ui_open(&ui_TimerSetScreen);
    wait(500);
    TAP_CUSTOM();
    CHECK(timer_at_the_top("24:00:00"));
    tap(245, 185);
    wait(1000);
    CHECK(timer_at_the_top("0:00:00"));
    tap_the_box();
    tap_the_box();
    CHECK(ui_is_open(&ui_TimerSecondsScreen) && timer_at_the_top("0:00:05"));
}

#define TAP_TIMER_CANCEL() tap_at(118, 240)
#define TAP_TIMER_MAIN()   tap_at(242, 240)
#define TAP_TIMER_MARK()   tap_at(263, 106)

/* The text of the label in the nth thing on TimerRunningScreen: 2 for the time, 3 for what is below it, and 4 and 5 for
 * the buttons, whose label is one deeper */
static const char * running_text(uint32_t n)
{
    lv_obj_t * obj = lv_obj_get_child(lv_obj_get_child(lv_scr_act(), (int32_t)n), 0);
    return lv_label_get_text(n < 4 ? obj : lv_obj_get_child(obj, 0));
}

static bool running_says(const char * time, const char * caption, const char * cancel, const char * main)
{
    if(!ui_is_open(&ui_TimerRunningScreen)) return false;
    const bool right = !strcmp(running_text(2), time) && !strcmp(running_text(3), caption) &&
                       !strcmp(running_text(4), cancel) && !strcmp(running_text(5), main);
    if(!right) printf("    says %s, %s, %s, %s\n", running_text(2), running_text(3), running_text(4), running_text(5));
    return right;
}

/* The end of the ring in degrees, or 0 while it is empty */
static int ring_end(void)
{
    lv_obj_t * ring = lv_obj_get_child(lv_scr_act(), 1);
    return lv_obj_has_flag(ring, LV_OBJ_FLAG_HIDDEN) ? 0 : lv_arc_get_angle_end(ring);
}

/* The marks are the last things on NowPlayingScreen */
#define TIMER_MARK()  lv_obj_get_child(lv_scr_act(), -2)
#define UNREAD_MARK() lv_obj_get_child(lv_scr_act(), -1)

/* What the timer's mark says. NULL while it is hidden */
static const char * mark_text(void)
{
    lv_obj_t * mark = TIMER_MARK();
    return lv_obj_has_flag(mark, LV_OBJ_FLAG_HIDDEN) ? NULL : lv_label_get_text(lv_obj_get_child(mark, 1));
}

static bool mark_says(const char * time)
{
    return ui_is_open(&ui_NowPlayingScreen) && mark_text() && strcmp(mark_text(), time) == 0;
}

static void The_running_timer_pauses_resumes_and_cancels(void)
{
    open_timer(900);
    tap_at(113, 182);
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384500);
    wait(100);
    CHECK(running_says("6:25", "of 10 min", "Cancel", "Pause"));
    wait(1000);
    CHECK(running_says("6:24", "of 10 min", "Cancel", "Pause"));

    TAP_TIMER_MAIN();
    CHECK(ui_sim_timer.state == UI_TIMER_PAUSED);
    const uint32_t left = ui_sim_timer.left_ms;
    const char * const time = left > 383000 ? "6:24" : "6:23";
    CHECK(running_says(time, "Paused", "Cancel", "Resume"));
    wait(5000);
    CHECK(ui_sim_timer.left_ms == left && running_says(time, "Paused", "Cancel", "Resume"));
    TAP_TIMER_MAIN();
    wait(2000);
    CHECK(ui_sim_timer.state == UI_TIMER_RUNNING && ui_sim_timer.left_ms < left - 2000);
    CHECK(running_says(ui_sim_timer.left_ms > 381000 ? "6:22" : "6:21", "of 10 min", "Cancel", "Pause"));

    TAP_TIMER_CANCEL();
    CHECK(ui_sim_timer.state == UI_TIMER_NONE && ui_is_open(&ui_NowPlayingScreen) && !mark_text());
    CHECK(ui_sim_asked.timer_starts == 1);

    /* An hour or more, and a paused one can be cancelled too */
    ui_sim_timer_set(UI_TIMER_PAUSED, 5400, 3984000);
    ui_open(&ui_TimerRunningScreen);
    wait(500);
    CHECK(running_says("1:06:24", "Paused", "Cancel", "Resume"));
    TAP_TIMER_CANCEL();
    CHECK(ui_sim_timer.state == UI_TIMER_NONE && ui_is_open(&ui_NowPlayingScreen));
}

/* The seconds change on time, and the ring moves by a degree or two at a time, whatever the length */
static void The_running_timer_moves_smoothly(void)
{
    static const uint32_t SECONDS[] = { 20, 60, 1500 };
    for(size_t i = 0; i < sizeof(SECONDS) / sizeof(SECONDS[0]); i++) {
        open_timer(900);
        ui_event_timer_start(SECONDS[i]);
        ui_open_now(&ui_TimerRunningScreen);
        wait(100);
        int most = 0, late = 0, before = ring_end();
        for(int t = 0; t < 15000; t += 10) {
            wait(10);
            const int now = ring_end();
            most = LV_MAX(most, before - now);
            if(now > before) most = 360;  /* It only drains */
            before = now;
            ui_timer_t timer;
            char text[16];
            ui_event_timer_now(&timer);
            ui_format_time_left(text, sizeof(text), timer.left_ms);
            late = strcmp(running_text(2), text) ? late + 10 : 0;
            if(late > 50) break;
        }
        CHECK(late <= 50 && most <= 2);
        CHECK(LV_ABS(before - (int)(360 * ui_sim_timer.left_ms / (SECONDS[i] * 1000))) <= 4);
    }
}

static void A_timer_goes_on_behind_other_screens_and_its_mark_leads_back(void)
{
    ui_sim_timer_set(UI_TIMER_NONE, 0, 0);
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_screen_forget_history();
    ui_NowPlayingScreen_set(&SONG);
    wait(200);
    CHECK(!mark_text());
    TAP_TIMER_MARK();  /* Nothing is there */
    CHECK(ui_is_open(&ui_NowPlayingScreen));

    ui_open(&ui_TimerSetScreen);
    wait(500);
    tap_at(113, 182);
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384900);
    SWIPE_RIGHT();  /* Home, and not TimerSetScreen, which would lead forward again */
    CHECK(mark_says("6:25"));
    wait(3000);
    CHECK(mark_says("6:22"));
    TAP_TIMER_MARK();
    CHECK(running_says("6:21", "of 10 min", "Cancel", "Pause"));

    /* On any other screen it counts too, and the menu's Timer shows it */
    ui_AppMenu_button();
    wait(10500);
    CHECK(ui_is_open(&ui_AppMenuScreen));
    lift();
    TAP(180, 264);
    wait(600);
    CHECK(ui_is_open(&ui_TimerRunningScreen) && ui_sim_timer.left_ms < 372000);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_AppMenuScreen));
    ui_AppMenu_button();
    wait(600);
    CHECK(mark_text() != NULL);

    /* Paused, it stays and stands still */
    ui_event_timer_pause();
    ui_sim_timer.left_ms = 384000;
    wait(3000);
    CHECK(mark_says("6:24"));
    TAP_TIMER_MARK();
    CHECK(running_says("6:24", "Paused", "Cancel", "Resume"));
    SWIPE_RIGHT();
    ui_event_timer_cancel();
    wait(200);
    CHECK(ui_is_open(&ui_NowPlayingScreen) && !mark_text());
}

/* Where an object is on the screen, with the area around it that takes touches if it has one */
static lv_area_t touched_area(lv_obj_t * obj)
{
    lv_area_t area;
    lv_obj_get_click_area(obj, &area);
    return area;
}

/* Whether this mark covers no label, picture, button or other mark of NowPlayingScreen, nor takes the touches of a button
 * or of any part of the other mark */
static bool is_clear(lv_obj_t * mark)
{
    lv_obj_t * screen = lv_scr_act();
    lv_area_t shown, both;
    lv_obj_get_coords(mark, &shown);
    const lv_area_t touched = touched_area(mark);
    for(int i = 0; i < (int)lv_obj_get_child_cnt(screen); i++) {
        lv_obj_t * other = lv_obj_get_child(screen, i);
        if(other == mark || lv_obj_has_flag(other, LV_OBJ_FLAG_HIDDEN)) continue;
        if(_lv_area_intersect(&both, &shown, &other->coords)) return false;
        const bool is_mark = other == TIMER_MARK() || other == UNREAD_MARK();
        const lv_area_t area = is_mark ? other->coords : touched_area(other);
        if(lv_obj_has_flag(other, LV_OBJ_FLAG_CLICKABLE) && _lv_area_intersect(&both, &touched, &area)) return false;
    }
    return true;
}

static bool mark_is_clear(void) { return is_clear(TIMER_MARK()); }

/* Whether both marks are there, and neither is in the way of anything */
static bool both_marks_are_clear(const char * time, const char * unread)
{
    lv_obj_update_layout(lv_scr_act());
    if(!mark_says(time) || lv_obj_has_flag(UNREAD_MARK(), LV_OBJ_FLAG_HIDDEN)) return false;
    return !strcmp(lv_label_get_text(lv_obj_get_child(UNREAD_MARK(), 0)), unread) && is_clear(TIMER_MARK()) &&
           is_clear(UNREAD_MARK());
}

static void The_marks_of_the_timer_and_the_messages_leave_each_other_room(void)
{
    /* The timer's is the widest there is. Both stay whatever the screen comes to show */
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_screen_forget_history();
    ui_sim_timer_set(UI_TIMER_PAUSED, 24 * 60 * 60, 24 * 60 * 60 * 1000);
    ui_NowPlayingScreen_set_unread(10);
    wait(200);
    CHECK(both_marks_are_clear("24:00:00", "10"));  /* No song was chosen */

    ui_now_playing_t now = SONG;
    ui_radio_t radio = { .station = "Radio Suisse Classique", .song = "Orchestre de la Suisse Romande - Symphony No. 9" };
    for(int i = 0; i < 9; i++) {
        /* Playing, paused, no card, the three states of the radio, and then the music again */
        const bool is_radio = i >= 3 && i < 6;
        if(is_radio) {
            radio.state = (ui_radio_state_t[]){ UI_RADIO_CONNECTING, UI_RADIO_LIVE, UI_RADIO_STOPPED }[i - 3];
            ui_NowPlayingScreen_set_radio(&radio);
        }
        else {
            now.playing = i % 3 == 0;
            now.music = i % 3 == 2 ? UI_MUSIC_NO_CARD : UI_MUSIC_READY;
            ui_NowPlayingScreen_set(&now);
        }
        wait(200);
        CHECK(both_marks_are_clear("24:00:00", "10"));

        /* Each opens its own screen, up to its edges. Coming back brings neither the radio nor the messages by itself */
        const lv_area_t timer = TIMER_MARK()->coords, unread = UNREAD_MARK()->coords;
        for(int edge = 0; edge < 2; edge++) {
            TAP(timer.x1 + 40, edge ? timer.y1 + 1 : timer.y2 - 1);
            wait(500);
            CHECK(ui_is_open(&ui_TimerRunningScreen));
            SWIPE_RIGHT();
            for(int again = 0; again < 2; again++) {
                if(is_radio) ui_NowPlayingScreen_set_radio(&radio);
                else ui_NowPlayingScreen_set(&now);
                ui_NowPlayingScreen_set_unread(10);
                wait(200);
                if(again) break;
                TAP(unread.x1 + 25, edge ? unread.y1 + 1 : unread.y2 - 1);
                wait(500);
                CHECK(ui_is_open(&ui_MessagesScreen));
                SWIPE_RIGHT();
            }
            CHECK(both_marks_are_clear("24:00:00", "10"));
        }
    }

    /* They can be read while the radio is on */
    ui_NowPlayingScreen_set_radio(&radio);
    ui_NowPlayingScreen_set_unread(0);
    wait(100);
    CHECK(lv_obj_has_flag(UNREAD_MARK(), LV_OBJ_FLAG_HIDDEN) && mark_text() != NULL);
    radio.state = UI_RADIO_LIVE;
    ui_NowPlayingScreen_set_radio(&radio);
    CHECK(lv_obj_has_flag(UNREAD_MARK(), LV_OBJ_FLAG_HIDDEN));
    ui_event_timer_cancel();
    wait(200);
}

static void The_timer_mark_is_there_with_the_radio_too(void)
{
    ui_sim_timer_set(UI_TIMER_NONE, 0, 0);
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_screen_forget_history();
    ui_radio_t radio = { .station = "Radio Suisse Classique, the station with a long name",
                         .song = "Orchestre de la Suisse Romande - Symphony No. 9 in D minor, Op. 125" };
    static const ui_radio_state_t STATES[] = { UI_RADIO_CONNECTING, UI_RADIO_LIVE, UI_RADIO_STOPPED };
    for(int i = 0; i < 3; i++) {
        radio.state = STATES[i];
        ui_event_timer_cancel();
        ui_NowPlayingScreen_set_radio(&radio);
        wait(200);
        CHECK(!mark_text());
        TAP_TIMER_MARK();  /* Nothing is there */
        CHECK(ui_is_open(&ui_NowPlayingScreen));

        /* With the longest time, which makes the mark the widest */
        ui_sim_timer_set(UI_TIMER_PAUSED, 24 * 60 * 60, 24 * 60 * 60 * 1000);
        wait(200);
        CHECK(mark_says("24:00:00") && mark_is_clear());

        ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384900);
        wait(200);
        CHECK(mark_says("6:25") && mark_is_clear());
        memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
        TAP_TIMER_MARK();
        CHECK(ui_is_open(&ui_TimerRunningScreen) && ui_sim_asked.nexts == 0 && ui_sim_asked.plays == 0);
        SWIPE_RIGHT();
        ui_NowPlayingScreen_set_radio(&radio);  /* As NowPlaying_Show does when it opens */
        wait(200);
        CHECK(ui_is_open(&ui_NowPlayingScreen) && mark_text() != NULL && mark_is_clear());
        TAP_NEXT();     /* The button below it still works */
        CHECK(ui_sim_asked.nexts == 1 && ui_is_open(&ui_NowPlayingScreen));
    }

    /* It stays when the radio or the music takes over. Without music, it is above the title of the problem, and then the
     * radio has it beside the picture again */
    ui_now_playing_t now = SONG;
    ui_NowPlayingScreen_set(&now);
    wait(50);
    CHECK(mark_text() != NULL && mark_is_clear());
    now.music = UI_MUSIC_NO_CARD;
    ui_NowPlayingScreen_set(&now);
    wait(50);
    CHECK(mark_text() != NULL && mark_is_clear());
    radio.state = UI_RADIO_CONNECTING;
    ui_NowPlayingScreen_set_radio(&radio);
    wait(50);
    CHECK(mark_text() != NULL && mark_is_clear());
    TAP_TIMER_MARK();
    CHECK(ui_is_open(&ui_TimerRunningScreen));
    SWIPE_RIGHT();
    ui_event_timer_cancel();
    wait(200);
}

/* As main/impl does it: the ringing stops the radio, and starts it again afterwards */
static void A_timer_rings_over_the_radio(void)
{
    static const ui_ringing_t timer = { .timer = true, .timer_seconds = 5 }, nothing = { 0 };
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_screen_forget_history();
    ui_radio_t radio = { .state = UI_RADIO_LIVE, .station = "Radio Paradise", .song = "Miles Davis - So What" };
    ui_NowPlayingScreen_set_radio(&radio);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_event_timer_start(5);
    wait(5200);
    CHECK(ui_sim_timer.state == UI_TIMER_FINISHED && mark_says("0:00"));
    ui_RingingScreen_show(&timer);
    wait(700);
    static lv_color_t before[H][W];
    memcpy(before, s_shown, sizeof(before));

    /* What the radio does below does not show, and takes no finger off the Stop button */
    press(180, 216);
    radio.state = UI_RADIO_STOPPED;
    ui_NowPlayingScreen_set_radio(&radio);
    wait(100);
    lift();
    CHECK(ui_sim_asked.ringing_stops == 1 && ui_sim_asked.plays == 0);
    wait(500);
    CHECK(ui_is_open(&ui_RingingScreen) && memcmp(before, s_shown, sizeof(before)) == 0);
    TAP_NEXT();
    CHECK(ui_sim_asked.nexts == 0);

    ui_RingingScreen_show(&nothing);
    radio.state = UI_RADIO_CONNECTING;
    ui_NowPlayingScreen_set_radio(&radio);
    wait(200);
    CHECK(READS("Radio Paradise") && READS("Connecting\xE2\x80\xA6") && mark_says("0:00"));
    radio.state = UI_RADIO_LIVE;
    ui_NowPlayingScreen_set_radio(&radio);
    wait(200);
    CHECK(READS("Miles Davis - So What") && mark_says("0:00") && mark_is_clear());
    TAP_TIMER_MARK();
    CHECK(running_says("0:00", "of 5 s", "Close", "Again"));
    TAP_TIMER_CANCEL();
    CHECK(ui_is_open(&ui_NowPlayingScreen) && !mark_text());
}

/* RingingScreen is opened as Update_Ringing in main/impl/UiTask.cpp does */
static void A_timer_that_rang_can_run_again(void)
{
    static const ui_ringing_t timer = { .timer = true, .timer_seconds = 5 }, nothing = { 0 };
    open_timer(900);
    ui_event_timer_start(5);
    ui_open_over(&ui_TimerRunningScreen, &ui_NowPlayingScreen);
    wait(4500);
    CHECK(running_says("0:01", "of 5 s", "Cancel", "Pause") && ring_end() > 0);
    wait(1000);
    CHECK(ui_sim_timer.state == UI_TIMER_FINISHED);
    ui_RingingScreen_show(&timer);
    wait(700);
    ui_RingingScreen_show(&nothing);
    TAP_TIMER_MAIN();  /* A second tap on the big Stop button, which was over this one */
    CHECK(ui_sim_asked.timer_starts == 1);
    wait(600);
    CHECK(running_says("0:00", "of 5 s", "Close", "Again") && ring_end() == 0);
    TAP_TIMER_MAIN();
    CHECK(ui_sim_asked.timer_starts == 2 && ui_sim_asked.timer_seconds == 5);
    CHECK(running_says("0:05", "of 5 s", "Cancel", "Pause"));

    /* From now playing, by the mark. Close goes back and takes the mark away */
    SWIPE_RIGHT();
    wait(5000);
    CHECK(mark_says("0:00"));
    TAP_TIMER_MARK();
    CHECK(running_says("0:00", "of 5 s", "Close", "Again"));
    TAP_TIMER_CANCEL();
    CHECK(ui_sim_timer.state == UI_TIMER_NONE && ui_is_open(&ui_NowPlayingScreen) && !mark_text());

    /* A finished one does not keep the menu's Timer from starting another */
    ui_sim_timer_set(UI_TIMER_FINISHED, 5, 0);
    ui_open(&ui_TimerSetScreen);
    wait(500);
    CHECK(ui_is_open(&ui_TimerSetScreen));

    /* When it is no longer offered, the screen goes, but closes no overlay instead */
    ui_open_over(&ui_TimerRunningScreen, &ui_NowPlayingScreen);
    wait(500);
    ui_open(&ui_QuickSettingsScreen);
    wait(500);
    ui_event_timer_cancel();
    wait(500);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_TimerRunningScreen));
    ui_back();
    wait(800);
    CHECK(ui_is_open(&ui_NowPlayingScreen) && !ui_has_overlay());
}

#define TAP_STOP_MUSIC()  tap_at(180, 308)
#define TAP_END_OF_SONG() tap_at(247, 182)

/* SleepTimerScreen, from the menu's Timer while this plays */
static void open_sleep_timer(ui_sound_t sound)
{
    ui_sim_sound = sound;
    open_timer(900);
    TAP_STOP_MUSIC();
    CHECK(ui_is_open(&ui_SleepTimerScreen));
}

static void Music_can_stop_instead_of_ringing(void)
{
    /* With nothing to stop, it is not offered. It comes and goes with the sound */
    ui_sim_sound = UI_SOUND_NONE;
    open_timer(900);
    TAP_STOP_MUSIC();
    CHECK(ui_is_open(&ui_TimerSetScreen));
    ui_sim_sound = UI_SOUND_MUSIC;
    wait(300);
    ui_sim_sound = UI_SOUND_NONE;
    wait(300);
    TAP_STOP_MUSIC();
    CHECK(ui_is_open(&ui_TimerSetScreen));

    static const struct { int x, y; uint32_t seconds; } PRESETS[] = {
        { 113, 114, 900 }, { 247, 114, 1800 }, { 113, 182, 3600 },
    };
    for(size_t i = 0; i < sizeof(PRESETS) / sizeof(PRESETS[0]); i++) {
        open_sleep_timer(i == 0 ? UI_SOUND_RADIO : UI_SOUND_MUSIC);
        tap_at(PRESETS[i].x, PRESETS[i].y);
        CHECK(ui_sim_asked.sleep_starts == 1 && ui_sim_asked.sleep_seconds == PRESETS[i].seconds);
        CHECK(ui_sim_asked.timer_starts == 0 && ui_is_open(&ui_TimerRunningScreen));
    }
    ui_sim_timer.left_ms = 1104000;
    wait(100);
    CHECK(running_says("18:24", "until the music stops", "Cancel", "Pause"));
    TAP_TIMER_MAIN();
    CHECK(running_says("18:24", "Paused", "Cancel", "Resume"));
    TAP_TIMER_MAIN();
    CHECK(running_says("18:24", "until the music stops", "Cancel", "Pause"));

    /* Home from there, with the mark. At the end it is just gone: nothing rings, and nothing is offered again */
    SWIPE_RIGHT();
    CHECK(mark_text() != NULL);
    TAP_TIMER_MARK();
    CHECK(ui_is_open(&ui_TimerRunningScreen));
    ui_sim_timer.left_ms = 1000;
    wait(2000);
    CHECK(ui_sim_timer.state == UI_TIMER_NONE && ui_is_open(&ui_NowPlayingScreen) && !mark_text());

    /* A custom time, which is not the one of the timer that rings */
    open_sleep_timer(UI_SOUND_MUSIC);
    TAP_CUSTOM();
    CHECK(ui_is_open(&ui_TimerHoursScreen) && timer_at_the_top("0:45:00"));
    ui_TimerHoursScreen.swipe(LV_DIR_LEFT);
    wait(500);
    ui_TimerMinutesScreen.swipe(LV_DIR_LEFT);
    wait(500);
    ui_TimerSecondsScreen.swipe(LV_DIR_LEFT);
    wait(500);
    CHECK(ui_sim_asked.sleep_starts == 1 && ui_sim_asked.sleep_seconds == 2700 && ui_sim_asked.timer_custom == 0);
    CHECK(running_says("45:00", "until the music stops", "Cancel", "Pause"));

    /* Swiping right goes back to the timer, and while one runs neither screen opens */
    open_sleep_timer(UI_SOUND_MUSIC);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_TimerSetScreen) && ui_sim_asked.sleep_starts == 0);
    ui_event_timer_start(60);
    ui_open(&ui_SleepTimerScreen);
    wait(500);
    CHECK(ui_is_open(&ui_TimerRunningScreen));

    ui_sim_timer_refused = true;
    open_sleep_timer(UI_SOUND_MUSIC);
    tap_at(113, 114);
    CHECK(ui_sim_asked.sleep_starts == 1 && ui_is_open(&ui_SleepTimerScreen));
    ui_sim_timer_refused = false;
    ui_sim_sound = UI_SOUND_NONE;
}

/* As main/impl does it: at the end of the time the radio stops, and the home screen goes on showing the station */
static void The_radio_can_stop_instead_of_ringing(void)
{
    ui_radio_t radio = { .state = UI_RADIO_LIVE, .station = "Radio Paradise", .song = "Miles Davis - So What" };
    open_sleep_timer(UI_SOUND_RADIO);
    tap_at(113, 114);
    CHECK(ui_sim_asked.sleep_starts == 1 && ui_is_open(&ui_TimerRunningScreen));
    SWIPE_RIGHT();
    ui_NowPlayingScreen_set_radio(&radio);
    ui_sim_timer.left_ms = 1000;
    wait(100);
    CHECK(mark_says("0:01") && mark_is_clear() && READS("Miles Davis - So What"));
    wait(1500);
    radio.state = UI_RADIO_STOPPED;
    ui_NowPlayingScreen_set_radio(&radio);
    ui_sim_sound = UI_SOUND_NONE;
    wait(200);
    CHECK(ui_is_open(&ui_NowPlayingScreen) && !ui_has_overlay() && !mark_text());
    CHECK(READS("Radio Paradise") && !READS("Miles Davis - So What"));
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    TAP_PLAY();
    CHECK(ui_sim_asked.plays == 1);

    /* Until it plays again, there is nothing to stop */
    ui_open(&ui_TimerSetScreen);
    wait(500);
    TAP_STOP_MUSIC();
    CHECK(ui_is_open(&ui_TimerSetScreen));
}

static void Music_can_stop_at_the_end_of_the_song(void)
{
    /* The radio has none. The choice comes back with the music */
    open_sleep_timer(UI_SOUND_RADIO);
    TAP_END_OF_SONG();
    CHECK(ui_sim_asked.sleep_starts == 0 && ui_is_open(&ui_SleepTimerScreen));
    ui_sim_sound = UI_SOUND_MUSIC;
    wait(300);
    TAP_END_OF_SONG();
    CHECK(ui_sim_asked.sleep_starts == 1 && ui_sim_asked.sleep_seconds == 0);
    CHECK(ui_is_open(&ui_TimerRunningScreen));
    CHECK(!strcmp(running_text(3), "until this song ends") && ring_end() > 180);

    /* It cannot be paused, so Cancel is alone in the middle */
    TAP_TIMER_MAIN();
    CHECK(ui_sim_timer.state == UI_TIMER_RUNNING);
    ui_sim_timer.seconds = 0;  /* A song whose length is unknown */
    ui_sim_timer.left_ms = 60000;
    wait(100);
    CHECK(!strcmp(running_text(2), "--:--"));
    SWIPE_RIGHT();
    CHECK(mark_says("--:--"));
    TAP_TIMER_MARK();
    tap_at(180, 240);
    CHECK(ui_sim_timer.state == UI_TIMER_NONE && ui_is_open(&ui_NowPlayingScreen) && !mark_text());

    /* Another timer has both buttons again, also if it comes while the screen is open */
    ui_sim_timer_set(UI_TIMER_RUNNING, 200, 100000);
    ui_sim_timer.end = UI_TIMER_STOPS_AFTER_SONG;
    ui_open(&ui_TimerRunningScreen);
    wait(500);
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384500);
    wait(100);
    TAP_TIMER_MAIN();
    CHECK(ui_sim_timer.state == UI_TIMER_PAUSED);
    TAP_TIMER_CANCEL();
    CHECK(ui_sim_timer.state == UI_TIMER_NONE);
    ui_sim_sound = UI_SOUND_NONE;
}

/* ---- AppMenuScreen ---- */
static void The_button_opens_the_menu_and_leaves_it_for_home(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_screen_forget_history();
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen));
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_NowPlayingScreen));

    /* Also over an overlay, which it closes to show the menu below it */
    ui_AppMenu_button();
    wait(600);
    SWIPE_DOWN();
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen) && !ui_is_open(&ui_QuickSettingsScreen));

    /* From a screen deep in the history, leaving the menu still goes home */
    ui_open_now(&ui_ToDoScreen);
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_NowPlayingScreen));
    SWIPE_RIGHT();  /* Nothing to go back to */
    CHECK(ui_is_open(&ui_NowPlayingScreen));

    /* Not under a message, which must be answered first */
    ui_MessageDialog_open(&QUESTION);
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_NowPlayingScreen));
    ui_MessageDialog_close();
    wait(600);
}

static void The_button_under_a_resting_finger_presses_nothing(void)
{
    open_now_playing(&SONG);
    ui_screen_forget_history();
    press(90, 84);  /* Where Playlists comes to be */
    ui_AppMenu_button();
    wait(600);
    lift();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen) && !ui_is_open(&ui_PlaylistsScreen));

    press(180, 166);  /* Where play / pause comes to be */
    ui_AppMenu_button();
    wait(600);
    lift();
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.plays == 0);
}

static void Every_menu_entry_opens_its_screen_and_swipes_back(void)
{
    static const struct { int x, y; const ui_screen_t * screen; } ENTRY[] = {
        {90, 84, &ui_PlaylistsScreen},
        {180, 84, &ui_LibraryScreen},
        {270, 84, &ui_CoverFlowScreen},
        {90, 174, &ui_RadioStationsScreen},
        {180, 174, &ui_UploadScreen},
        {270, 174, &ui_ToDoScreen},
        {90, 264, &ui_AlarmListScreen},
        {180, 264, &ui_TimerSetScreen},
        {270, 264, &ui_SettingsScreen},
        /* The second page */
        {90, 84, &ui_MoodIntroScreen},
        {180, 84, &ui_MessagesScreen},
        {270, 84, &ui_RelaxStartScreen},
        {90, 174, &ui_ColorPickerScreen},
        {180, 174, &ui_WeatherScreen},
        {270, 174, &ui_CalendarScreen},
    };
    ui_AppMenu_button();
    wait(600);
    for(size_t i = 0; i < sizeof(ENTRY) / sizeof(ENTRY[0]); i++) {
        if(i == 9) {
            SWIPE_LEFT();
            wait(600);
        }
        const ui_screen_t * const page = i < 9 ? &ui_AppMenuScreen : &ui_AppMenuPage2;
        CHECK(ui_is_open(page));
        TAP(ENTRY[i].x, ENTRY[i].y);
        wait(600);
        CHECK(ui_is_open(ENTRY[i].screen));
        /* Above what keeps drags on CoverFlowScreen, and below the gradient that keeps them on ColorPickerScreen */
        const int y = ENTRY[i].screen == &ui_ColorPickerScreen ? 240 : 60;
        swipe(80, y, 280, y);
        wait(600);
        CHECK(ui_is_open(page));
    }
    ui_AppMenu_button();
    wait(600);
}

static void The_menu_has_a_second_page_when_one_is_not_enough(void)
{
    static ui_menu_entry_t entries[10];
    for(int i = 0; i < 10; i++) {
        entries[i] = (ui_menu_entry_t){"Clock", "ClockEntry", &ui_img_menu_alarm, &ui_ClockScreen};
    }
    ui_AppMenu_set_entries(entries, 10);
    ui_AppMenu_button();
    wait(600);
    SWIPE_LEFT();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuPage2));
    TAP(90, 84);  /* The tenth */
    wait(600);
    CHECK(ui_is_open(&ui_ClockScreen));
    SWIPE_RIGHT();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuPage2));
    SWIPE_RIGHT();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen));
    SWIPE_LEFT();
    wait(600);
    ui_AppMenu_button();  /* Also leaves it from the second page */
    wait(600);
    CHECK(ui_is_open(&ui_NowPlayingScreen));

    ui_AppMenu_set_entries(NULL, 0);
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen));
    SWIPE_LEFT();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuPage2));
    TAP(90, 84);  /* The tenth feature */
    wait(600);
    CHECK(ui_is_open(&ui_MoodIntroScreen));
    SWIPE_RIGHT();
    wait(600);
    SWIPE_RIGHT();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen));
    ui_AppMenu_button();
    wait(600);
}

/* ---- MessagesScreen ---- */
#define MAILS()       lv_obj_get_child(lv_scr_act(), 0)
#define MAIL_COUNT(n) (lv_obj_get_child_cnt(MAILS()) == (n))

static const ui_mail_t TWO_MAILS[] = {
    { 2, UI_MESSAGE_COLOURS, true, true }, { 1, UI_MESSAGE_THURSDAY, false, false },
};

static void open_messages(const ui_mail_t * mails, int count)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open(&ui_MessagesScreen);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_MessagesScreen_set(mails, count);
    wait(500);
}

/* The text in this child of the list, whose first is the title */
static const char * mail_text(int child)
{
    return lv_label_get_text(lv_obj_get_child(lv_obj_get_child(MAILS(), child), 0));
}

static void Unread_messages_show_at_home_and_in_the_menu(void)
{
    open_now_playing(&SONG);
    TAP(247, 72);  /* Nothing is there yet */
    CHECK(ui_is_open(&ui_NowPlayingScreen));
    ui_NowPlayingScreen_set_unread(2);
    wait(100);
    TAP(247, 72);
    CHECK(ui_is_open(&ui_MessagesScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_NowPlayingScreen));
    ui_NowPlayingScreen_set_unread(3);
    ui_NowPlayingScreen_set_unread(0);
    wait(100);
    TAP(247, 72);
    CHECK(ui_is_open(&ui_NowPlayingScreen));

    ui_AppMenu_set_unread(1);  /* The menu is closed */
    ui_AppMenu_button();
    wait(600);
    ui_AppMenu_set_unread(1);  /* The messages are on the second page */
    SWIPE_LEFT();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuPage2));
    const lv_color_t plain = s_shown[42][295];
    ui_AppMenu_set_unread(10);
    wait(100);
    CHECK(s_shown[42][205].full == ui_colors.text_blue.full && s_shown[42][295].full == plain.full);
    TAP(205, 50);  /* The number is part of the entry */
    CHECK(ui_is_open(&ui_MessagesScreen));
    ui_AppMenu_set_unread(1);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_AppMenuPage2));
    ui_AppMenu_set_unread(1);
    ui_AppMenu_set_unread(0);
    wait(100);
    CHECK(s_shown[42][205].full != ui_colors.text_blue.full);
    ui_AppMenu_button();
    wait(600);
}

static void New_messages_keep_their_mark_until_the_screen_closes(void)
{
    open_messages(NULL, 0);
    CHECK(ui_sim_asked.messages_read == 0 && MAIL_COUNT(5));  /* The title, two texts and two pictures */

    ui_MessagesScreen_set(TWO_MAILS, 2);
    wait(100);
    CHECK(ui_sim_asked.messages_read == 1);
    CHECK(MAIL_COUNT(6));  /* The title, the mark, a text, the button, a text and the space at the end */
    lv_obj_t * text = lv_obj_get_child(MAILS(), 2);

    /* Now they are read, which changes nothing here */
    ui_mail_t read[] = { TWO_MAILS[0], TWO_MAILS[1] };
    read[0].unread = false;
    ui_MessagesScreen_set(read, 2);
    CHECK(ui_sim_asked.messages_read == 1 && MAIL_COUNT(6) && lv_obj_get_child(MAILS(), 2) == text);

    /* Another one comes while the screen is open */
    const ui_mail_t three[] = { { 3, "It is late", true, false }, read[0], read[1] };
    ui_MessagesScreen_set(three, 3);
    wait(100);
    CHECK(ui_sim_asked.messages_read == 2 && MAIL_COUNT(8) && strcmp(mail_text(2), "It is late") == 0);

    /* Opened again, only those that are unread are new */
    open_messages(read, 2);
    CHECK(ui_sim_asked.messages_read == 0 && MAIL_COUNT(5));
    ui_open_now(&ui_WelcomeScreen);
    ui_MessagesScreen_set(TWO_MAILS, 2);  /* Closed */
    wait(100);
    CHECK(ui_sim_asked.messages_read == 0);
}

static void A_message_is_read_once_it_can_be_seen(void)
{
    static const ui_light_t DARK[] = { UI_LIGHT_DIMMED, UI_LIGHT_OFF };
    for(int i = 0; i < 2; i++) {
        open_messages(NULL, 0);
        set_light(DARK[i]);
        ui_MessagesScreen_set(TWO_MAILS, 2);
        wait(500);
        CHECK(ui_sim_asked.messages_read == 0);
        set_light(UI_LIGHT_ON);
        wait(500);
        CHECK(ui_sim_asked.messages_read == 1 && MAIL_COUNT(6));  /* Once, and it still has its mark */
    }

    static const ui_screen_t * const COVERS[] = {
        &ui_QuickSettingsScreen, &ui_MessageDialog, &ui_Screensaver, &ui_RingingScreen,
    };
    for(int i = 0; i < 4; i++) {
        open_messages(NULL, 0);
        if(COVERS[i] == &ui_MessageDialog) open_message(&QUESTION);
        else ui_open(COVERS[i]);
        ui_MessagesScreen_set(TWO_MAILS, 2);
        wait(500);
        CHECK(ui_is_open(COVERS[i]) && ui_sim_asked.messages_read == 0);
        if(COVERS[i] == &ui_MessageDialog) ui_close_message();
        else if(COVERS[i] == &ui_Screensaver) ui_close_screensaver();
        else if(COVERS[i] == &ui_RingingScreen) ui_close_ringing();
        else ui_back();
        wait(500);
        CHECK(ui_sim_asked.messages_read == 1 && MAIL_COUNT(6));
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void The_button_of_a_message_opens_the_colours(void)
{
    open_messages(TWO_MAILS, 2);
    TAP(180, 120);  /* The text */
    CHECK(ui_is_open(&ui_MessagesScreen));
    TAP(180, 222);
    CHECK(ui_is_open(&ui_ColorPickerScreen));
    TAP(180, 310);  /* Close */
    CHECK(ui_is_open(&ui_MessagesScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WelcomeScreen));
}

static void Many_messages_scroll_and_fit_in_memory(void)
{
    /* A list that fits leaves the pull down to quick settings, from everywhere */
    open_messages(&TWO_MAILS[1], 1);
    SWIPE_UP();
    CHECK(lv_obj_get_scroll_y(MAILS()) == 0);
    SWIPE_DOWN();
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_MessagesScreen));
    ui_back();
    wait(500);

    ui_mail_t mails[UI_MAILS_MAX];
    for(int i = 0; i < UI_MAILS_MAX; i++) {
        mails[i] = (ui_mail_t){ .id = (uint32_t)(100 - i), .text = UI_MESSAGE_COLOURS, .unread = true, .colours = true };
    }
    open_messages(mails, UI_MAILS_MAX);
    for(int i = 0; i < 14; i++) SWIPE_UP();
    lv_obj_update_layout(MAILS());
    CHECK(ui_is_open(&ui_MessagesScreen) && lv_obj_get_scroll_bottom(MAILS()) == 0);
    TAP(180, 278);  /* The button of the last one ends at y 300 */
    CHECK(ui_is_open(&ui_ColorPickerScreen));
    ui_back();
    wait(500);

    /* What is being read stays in its place when a new one comes */
    ui_MessagesScreen_set(&mails[1], 5);
    lv_obj_scroll_by_bounded(MAILS(), 0, -200, LV_ANIM_OFF);
    lv_area_t before, after;
    lv_obj_get_coords(lv_obj_get_child(MAILS(), 5), &before);  /* The text of the second */
    ui_MessagesScreen_set(mails, 6);
    lv_obj_get_coords(lv_obj_get_child(MAILS(), 8), &after);
    CHECK(LV_ABS(after.y1 - before.y1) <= 27);  /* The first text is wider, so it can have a line less */
    open_messages(mails, UI_MAILS_MAX);
    ui_MessagesScreen_set(mails, 1);  /* Shorter, and so not scrolled any more */
    lv_obj_scroll_to_y(MAILS(), 0, LV_ANIM_OFF);
    ui_MessagesScreen_set(mails, UI_MAILS_MAX);

    /* The most there can be: all of them, quick settings, a message, the screensaver and the ringing screen */
    ui_open_now(&ui_QuickSettingsScreen);
    open_message(&QUESTION);
    ui_open(&ui_Screensaver);
    ui_open(&ui_RingingScreen);
    wait(100);
    lv_mem_monitor_t heap;
    lv_mem_monitor(&heap);
    printf("  10 messages with buttons under everything else leave %.1f KB of %.0f free\n", heap.free_size / 1024.0,
           heap.total_size / 1024.0);
    CHECK(ui_is_open(&ui_Screensaver) && ui_is_open(&ui_RingingScreen) && heap.free_size > 4096);
    ui_close_ringing();
    ui_close_screensaver();
    ui_close_message();
    ui_back();
    wait(500);
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- MessagesSettingsScreen ---- */
static void The_messages_page_changes_its_settings(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_sim_show_messages_settings(false);
    ui_open(&ui_MessagesSettingsScreen);
    wait(500);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_sim_asked.messages = ui_sim_asked.ask_mood = ui_sim_asked.bedtime = -1;
    tap_at(180, ROW_Y(0));
    CHECK(ui_sim_asked.messages == 0 && ui_sim_asked.ask_mood == -1);
    tap_at(180, ROW_Y(0));
    tap_at(180, ROW_Y(1));
    CHECK(ui_sim_asked.messages == 1 && ui_sim_asked.ask_mood == 0);
    tap_at(180, ROW_Y(1));
    CHECK(ui_sim_asked.ask_mood == 1 && ui_sim_asked.mood_clears == 0);
    tap_at(180, ROW_Y(3));
    CHECK(ui_sim_asked.mood_clears == 1 && ui_sim_asked.bedtime == -1);

    /* 8:30 PM, then 8:30 AM */
    tap_at(180, ROW_Y(2));
    CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 8);
    tap_the_box();
    CHECK(ui_is_open(&ui_AlarmMinuteScreen) && strcmp(time_at_the_top(), "8:30") == 0);
    tap_the_box();
    CHECK(ui_is_open(&ui_AmPmScreen) && ui_sim_asked.bedtime == -1);
    tap_at(180, ROW_Y(1));  /* AM */
    CHECK(ui_is_open(&ui_MessagesSettingsScreen) && ui_sim_asked.bedtime == 8 * 60 + 30);

    /* The choice is only made at the end */
    tap_at(180, ROW_Y(2));
    tap_the_box();
    swipe(80, 60, 280, 60);
    swipe(80, 60, 280, 60);
    CHECK(ui_is_open(&ui_MessagesSettingsScreen) && ui_sim_asked.bedtime == 8 * 60 + 30);

    /* Midnight and noon, and the 24-hour display */
    for(int pm = 0; pm < 2; pm++) {
        ui_event_set_bedtime(5);
        tap_at(180, ROW_Y(2));
        CHECK(hour_at_the_top() == 12);
        tap_the_box();
        tap_the_box();
        tap_at(180, ROW_Y(1 + pm));
        CHECK(ui_sim_asked.bedtime == 5 + pm * 12 * 60);
    }
    ui_event_set_bedtime(22 * 60 + 15);
    ui_sim_show_messages_settings(true);
    ui_sim_asked.bedtime = -1;
    tap_at(180, ROW_Y(2));
    CHECK(hour_at_the_top() == 22);
    tap_the_box();
    tap_the_box();
    CHECK(ui_is_open(&ui_MessagesSettingsScreen) && ui_sim_asked.bedtime == 22 * 60 + 15);
    ui_back();
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen));

    ui_event_set_bedtime(20 * 60 + 30);
    ui_sim_show_messages_settings(false);
    ui_AlarmHourScreen_set_24_hour(false);
}

/* ---- MoodIntroScreen ---- */
static void The_mood_question_starts_and_is_put_off(void)
{
    ui_open_now(&ui_NowPlayingScreen);
    ui_sim_asked.mood_skips = 0;

    /* A tap just after it appeared was meant for what was there before */
    ui_open_now(&ui_MoodAskedScreen);
    wait(100);
    TAP(180, 272);
    CHECK(ui_is_open(&ui_MoodAskedScreen) && ui_sim_asked.mood_skips == 0);
    wait(600);
    TAP(180, 272);  /* Not today */
    wait(600);
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.mood_skips == 1);

    /* So does a swipe right, and no other swipe */
    ui_open(&ui_MoodAskedScreen);
    wait(1000);
    SWIPE_LEFT();
    CHECK(ui_is_open(&ui_MoodAskedScreen) && ui_sim_asked.mood_skips == 1);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.mood_skips == 2);

    /* A tap on the button's edge is still for the button, and one anywhere else starts */
    ui_open(&ui_MoodAskedScreen);
    wait(1000);
    TAP(180, 298);
    wait(600);
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.mood_skips == 3);
    static const int START_Y[] = {320, 180, 70};
    for(size_t i = 0; i < sizeof(START_Y) / sizeof(START_Y[0]); i++) {
        ui_open(&ui_MoodAskedScreen);
        wait(1000);
        TAP(180, START_Y[i]);
        wait(600);
        CHECK(ui_is_open(&ui_MoodPickerScreen));
        SWIPE_RIGHT();
        CHECK(ui_is_open(&ui_MoodAskedScreen));
        SWIPE_RIGHT();
        CHECK(ui_is_open(&ui_NowPlayingScreen));
    }
}

static void The_mood_intro_leads_to_the_chart_once_there_is_one(void)
{
    ui_sim_asked.mood_skips = 0;
    ui_open_now(&ui_NowPlayingScreen);
    ui_MoodIntroScreen_set_history(true);  /* Does nothing while it is closed */

    ui_open(&ui_MoodIntroScreen);
    wait(600);
    TAP(180, 272);  /* No button there */
    wait(600);
    CHECK(ui_is_open(&ui_MoodPickerScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_MoodIntroScreen));

    ui_MoodIntroScreen_set_history(true);
    ui_MoodIntroScreen_set_history(true);
    TAP(180, 272);
    wait(600);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_MoodIntroScreen));

    ui_MoodIntroScreen_set_history(true);
    ui_MoodIntroScreen_set_history(false);  /* The moods were cleared */
    TAP(180, 272);
    wait(600);
    CHECK(ui_is_open(&ui_MoodPickerScreen));
    SWIPE_RIGHT();
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.mood_skips == 0);  /* The user opened it, so nothing is put off */
}

/* ---- MoodPickerScreen ---- */
#define SAD_X     84
#define NEUTRAL_X 180
#define HAPPY_X   276
#define FACE_Y    165

/* Goes from the app menu to the picker, on a day whose mood is this one */
static void open_mood_picker(ui_mood_t today)
{
    ui_open_now(&ui_NowPlayingScreen);
    ui_open_now(&ui_AppMenuScreen);
    ui_open_now(&ui_MoodIntroScreen);
    ui_open(&ui_MoodPickerScreen);
    ui_MoodPickerScreen_set_today(true, today);
    wait(600);
    ui_sim_asked.mood_choices = 0;
}

static void A_tap_on_a_face_saves_it_reacts_and_goes_on_to_the_chart(void)
{
    static const struct {
        int x;
        ui_mood_t mood;
        const char * reaction;
    } FACES[] = {
        {SAD_X, UI_MOOD_SAD, "Oh no. Here\nis a hug. :("},
        {NEUTRAL_X, UI_MOOD_NEUTRAL, "Okay is\nokay. :)"},
        {HAPPY_X, UI_MOOD_HAPPY, "Yay! I am\nhappy too. :D"},
    };
    for(size_t i = 0; i < sizeof(FACES) / sizeof(FACES[0]); i++) {
        open_mood_picker(UI_MOOD_NONE);
        TAP(180, 270);  /* Not on a face */
        CHECK(ui_sim_asked.mood_choices == 0);
        TAP(FACES[i].x, FACE_Y);
        CHECK(ui_sim_asked.mood_choices == 1 && ui_sim_asked.mood == FACES[i].mood);
        CHECK(READS(FACES[i].reaction));

        /* The service tells the screen what it chose itself, and more taps change nothing */
        ui_MoodPickerScreen_set_today(true, FACES[i].mood);
        CHECK(READS(FACES[i].reaction) && !READS("You said okay today.\nTap another face\nto change it."));
        TAP(SAD_X, FACE_Y);
        TAP(HAPPY_X, FACE_Y);
        CHECK(ui_sim_asked.mood_choices == 1 && ui_is_open(&ui_MoodPickerScreen));

        wait(3000);
        CHECK(ui_is_open(&ui_MoodChartScreen));
        SWIPE_RIGHT();  /* The question is answered, so not back to that */
        CHECK(ui_is_open(&ui_AppMenuScreen));
        wait(3000);  /* And nothing opens the chart again */
        CHECK(ui_is_open(&ui_AppMenuScreen));
    }
}

static void The_question_of_the_device_goes_back_to_what_was_open(void)
{
    ui_open_now(&ui_NowPlayingScreen);
    ui_open_now(&ui_ClockScreen);
    ui_open_now(&ui_MoodAskedScreen);
    wait(1000);
    TAP(180, 180);
    wait(600);
    TAP(HAPPY_X, FACE_Y);
    wait(3500);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_ClockScreen));
}

static void The_mood_of_today_is_changed_from_the_chart(void)
{
    open_mood_picker(UI_MOOD_SAD);
    CHECK(READS("You said sad today.\nTap another face\nto change it."));
    ui_MoodPickerScreen_set_today(true, UI_MOOD_HAPPY);
    CHECK(READS("You said happy today.\nTap another face\nto change it."));
    ui_MoodPickerScreen_set_today(true, UI_MOOD_NONE);  /* Midnight */
    CHECK(!READS("You said happy today.\nTap another face\nto change it."));
    SWIPE_RIGHT();  /* Leaves without a choice */
    CHECK(ui_is_open(&ui_MoodIntroScreen) && ui_sim_asked.mood_choices == 0);

    ui_open_now(&ui_AppMenuScreen);
    ui_open_now(&ui_MoodChartScreen);
    ui_open(&ui_MoodPickerScreen);
    ui_MoodPickerScreen_set_today(true, UI_MOOD_NEUTRAL);
    wait(600);
    CHECK(READS("You said okay today.\nTap another face\nto change it."));
    TAP(SAD_X, FACE_Y);
    CHECK(ui_sim_asked.mood_choices == 1 && ui_sim_asked.mood == UI_MOOD_SAD);
    CHECK(!READS("You said okay today.\nTap another face\nto change it."));
    wait(3000);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_AppMenuScreen));
}

static void The_reaction_can_be_cut_short_and_covered(void)
{
    /* A swipe to either side goes on at once */
    open_mood_picker(UI_MOOD_NONE);
    TAP(NEUTRAL_X, FACE_Y);
    SWIPE_RIGHT();
    wait(600);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    SWIPE_RIGHT();
    wait(3000);
    CHECK(ui_is_open(&ui_AppMenuScreen));

    /* Quick settings stay open as long as the user wants, and then it goes on */
    open_mood_picker(UI_MOOD_NONE);
    TAP(NEUTRAL_X, FACE_Y);
    SWIPE_DOWN();
    wait(5000);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_MoodPickerScreen));
    SWIPE_UP();
    wait(1000);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_MoodChartScreen));

    /* The button leaves it, and the chart does not open later */
    open_mood_picker(UI_MOOD_NONE);
    TAP(NEUTRAL_X, FACE_Y);
    ui_AppMenu_button();
    wait(4000);
    CHECK(ui_is_open(&ui_AppMenuScreen));
}

static void Without_the_date_no_mood_can_be_chosen(void)
{
    open_mood_picker(UI_MOOD_NONE);
    ui_MoodPickerScreen_set_today(false, UI_MOOD_NONE);
    CHECK(READS("I do not know what\nday it is yet, so I\ncannot save a mood.") && !READS("day going"));
    TAP(SAD_X, FACE_Y);
    TAP(HAPPY_X, FACE_Y);
    CHECK(ui_sim_asked.mood_choices == 0 && ui_is_open(&ui_MoodPickerScreen));
    TAP(180, 256);
    wait(600);
    CHECK(ui_is_open(&ui_ClockSettingsScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_MoodPickerScreen));

    /* It becomes known while the screen is open */
    ui_MoodPickerScreen_set_today(false, UI_MOOD_NONE);
    ui_MoodPickerScreen_set_today(true, UI_MOOD_NONE);
    CHECK(READS("day going") && !READS("--:--"));
    TAP(HAPPY_X, FACE_Y);
    CHECK(ui_sim_asked.mood_choices == 1 && READS("Yay! I am\nhappy too. :D"));

    /* A choice that is not taken gets no reaction */
    open_mood_picker(UI_MOOD_NONE);
    ui_sim_clock_unknown = true;
    TAP(HAPPY_X, FACE_Y);
    wait(3000);
    ui_sim_clock_unknown = false;
    CHECK(ui_sim_asked.mood_choices == 0 && !READS("Yay! I am\nhappy too. :D") && ui_is_open(&ui_MoodPickerScreen));
    ui_open_now(&ui_NowPlayingScreen);
    ui_MoodPickerScreen_set_today(true, UI_MOOD_SAD);  /* Does nothing while it is closed */
}

/* ---- MoodChartScreen ---- */
#define PLUS_THURSDAY() TAP(230, 193)

/* A Thursday without a mood, a week with dates, and one that is the first */
static void open_mood_chart(void)
{
    ui_sim_weeks[0] = (ui_mood_week_t){ .moods = { UI_MOOD_HAPPY }, .days = 4, .present = true, .earlier = true };
    ui_sim_weeks[1] = (ui_mood_week_t){ .days = 7, .earlier = true, .first = { 12, 21 }, .last = { 12, 27 } };
    ui_sim_weeks[2] = (ui_mood_week_t){ .moods = { UI_MOOD_SAD }, .days = 7, .first = { 11, 30 }, .last = { 12, 6 } };
    ui_sim_week_count = 3;
    ui_open_now(&ui_NowPlayingScreen);
    ui_open(&ui_MoodChartScreen);
    wait(600);
}

static void The_mood_chart_goes_back_week_by_week(void)
{
    open_mood_chart();
    CHECK(READS("Earlier") && !READS("Dec 21 to 27"));
    SWIPE_LEFT();
    CHECK(READS("Dec 21 to 27") && READS("Earlier"));
    TAP(180, 329);
    CHECK(READS("Nov 30 to Dec 6") && !READS("Earlier"));  /* The first one */
    wait(100);
    SWIPE_LEFT();
    TAP(180, 329);
    CHECK(READS("Nov 30 to Dec 6") && ui_is_open(&ui_MoodChartScreen));
    SWIPE_RIGHT();
    CHECK(READS("Dec 21 to 27"));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_MoodChartScreen) && !READS("Dec 21 to 27") && READS("Earlier"));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_NowPlayingScreen));

    /* It opens on this week again, and quick settings still open over it */
    open_mood_chart();
    CHECK(!READS("Nov 30 to Dec 6"));
    SWIPE_DOWN();
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_MoodChartScreen));
    SWIPE_UP();
    wait(600);
}

static void Only_today_in_the_chart_opens_the_picker(void)
{
    open_mood_chart();
    TAP(140, 88);   /* Monday, which has a mood */
    TAP(247, 159);  /* Wednesday, which was missed */
    TAP(140, 240);  /* Friday, which is still to come */
    wait(600);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    PLUS_THURSDAY();
    wait(600);
    CHECK(ui_is_open(&ui_MoodPickerScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_MoodChartScreen));
    TAP(100, 190);  /* So does its name */
    wait(600);
    CHECK(ui_is_open(&ui_MoodPickerScreen));
    SWIPE_RIGHT();

    /* In an earlier week there is no today */
    SWIPE_LEFT();
    for(int y = 85; y < 310; y += 34) TAP(140, y);
    wait(600);
    CHECK(ui_is_open(&ui_MoodChartScreen));

    /* On Sunday it is just above "Earlier", and each takes its own taps */
    ui_open_now(&ui_NowPlayingScreen);
    ui_sim_weeks[0].days = 7;
    ui_open(&ui_MoodChartScreen);
    wait(600);
    TAP(180, 312);
    CHECK(READS("Dec 21 to 27"));
    SWIPE_RIGHT();
    wait(100);
    TAP(180, 304);
    wait(600);
    CHECK(ui_is_open(&ui_MoodPickerScreen));
    ui_open_now(&ui_NowPlayingScreen);
}

static void The_mood_chart_follows_changes(void)
{
    open_mood_chart();
    const uint32_t children = lv_obj_get_child_cnt(lv_scr_act());
    lv_obj_t * title = lv_obj_get_child(lv_scr_act(), 0);
    ui_MoodChartScreen_refresh();  /* Every minute */
    CHECK(lv_obj_get_child(lv_scr_act(), 0) == title && lv_obj_get_child_cnt(lv_scr_act()) == children);

    /* Midnight: a finger that taps where today was finds nothing, and the new day is below it */
    ui_sim_weeks[0].days = 5;
    ui_MoodChartScreen_refresh();
    wait(100);
    PLUS_THURSDAY();
    wait(600);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    TAP(214, 229);
    wait(600);
    CHECK(ui_is_open(&ui_MoodPickerScreen));
    SWIPE_RIGHT();

    /* The week that is shown can go, and all of them */
    SWIPE_LEFT();
    SWIPE_LEFT();
    CHECK(READS("Nov 30 to Dec 6"));
    ui_sim_week_count = 1;
    ui_sim_weeks[0].earlier = false;
    ui_MoodChartScreen_refresh();
    CHECK(!READS("Nov 30 to Dec 6") && !READS("Earlier"));
    ui_sim_week_count = 0;
    ui_MoodChartScreen_refresh();
    SWIPE_LEFT();
    CHECK(ui_is_open(&ui_MoodChartScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_NowPlayingScreen));
    ui_MoodChartScreen_refresh();  /* Does nothing while it is closed */
}

static void The_menu_opens_the_chart_once_today_has_a_mood(void)
{
    ui_open_now(&ui_NowPlayingScreen);
    ui_AppMenu_set_mood_chosen(true);
    ui_AppMenu_button();
    wait(600);
    SWIPE_LEFT();
    wait(600);
    TAP(90, 84);
    wait(600);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_AppMenuPage2));
    ui_AppMenu_set_mood_chosen(false);  /* Midnight, or the moods were cleared */
    TAP(90, 84);
    wait(600);
    CHECK(ui_is_open(&ui_MoodIntroScreen));
    ui_open_now(&ui_NowPlayingScreen);
}

static void Opening_and_closing_200_times_loses_no_memory(void)
{
    CHECK(open_and_close(200, NULL));
    for(int i = 0; i < UI_CURVED_TITLE_TEST_COUNT; i++) CHECK(open_and_close(200, &ui_CurvedTitleTestScreens[i]));
    CHECK(ui_CurvedTitle_drawings == 0 && ui_RelaxSquiggle_maps == 0);
}

/* Like a new screen would be. It doesn't leak, but leaves the free memory in more pieces */
static lv_timer_t * s_timer;

static void on_timer(lv_timer_t * timer) { (void)timer; }

static void create_new_screen(lv_obj_t * screen)
{
    lv_label_set_text(lv_label_create(screen), "A new screen");
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_center(button);
    lv_label_set_text(lv_label_create(button), "Press");
    lv_obj_align(lv_slider_create(screen), LV_ALIGN_CENTER, 0, 60);
    s_timer = lv_timer_create(on_timer, 1000, NULL);
}

static void destroy_new_screen(void) { lv_timer_del(s_timer); }

static const ui_screen_t NEW_SCREEN = { .name = "New screen", .create = create_new_screen, .destroy = destroy_new_screen };

static int s_opened;

static void leak_one_object(lv_obj_t * screen)
{
    (void)screen;
    if(++s_opened == 5) lv_obj_create(lv_layer_sys());
}

static void leak_timers(lv_obj_t * screen)
{
    (void)screen;
    lv_timer_create(on_timer, 1000, NULL);
}

/* So that the leaks after this one have the memory that they had */
static void delete_leaked_timers(void)
{
    lv_timer_t * next;
    for(lv_timer_t * timer = lv_timer_get_next(NULL); timer; timer = next) {
        next = lv_timer_get_next(timer);
        if(timer->timer_cb == on_timer) lv_timer_del(timer);
    }
}

static void leak_styles(lv_obj_t * screen)
{
    lv_style_t style;
    lv_style_init(&style);
    lv_style_set_text_color(&style, lv_color_black());
    lv_style_set_bg_color(&style, lv_color_black());
    (void)screen;
}

/* The number of blocks stays the same: LVGL keeps the callbacks in one block, which grows */
static void leak_callbacks(lv_obj_t * screen)
{
    (void)screen;
    lv_obj_add_event_cb(lv_layer_sys(), on_draw, LV_EVENT_PRESSED, NULL);
}

/* ---- PlaylistsScreen ---- */
#define FOLDERS 500  /* More than fit in LVGL's coordinates */

/* The text of the visible label at this point, or NULL */
static const char * text_at(lv_obj_t * obj, const lv_point_t * point)
{
    if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return NULL;
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    if(lv_obj_check_type(obj, &lv_label_class) && _lv_area_is_point_on(&area, point, 0)) return lv_label_get_text(obj);
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(obj); i++) {
        const char * text = text_at(lv_obj_get_child(obj, (int32_t)i), point);
        if(text) return text;
    }
    return NULL;
}

/* The numbers of the folders whose names are on the screen, top to bottom. False unless each follows the one before */
static bool folders_on_screen(int * first, int * last)
{
    *first = *last = -1;
    for(int y = 40; y < 340; y++) {
        const lv_point_t point = { 130, (lv_coord_t)y };
        const char * text = text_at(lv_scr_act(), &point);
        int number;
        if(!text || sscanf(text, "Folder %d", &number) != 1 || number == *last) continue;
        if(*first < 0) *first = number;
        else if(number != *last + 1) return false;
        *last = number;
    }
    return *first >= 0;
}

static void open_playlists(const ui_playlist_t * playlists, uint32_t count)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_PlaylistsScreen);
    ui_PlaylistsScreen_set(playlists, count, false);
    wait(100);
    ui_sim_asked.playlist_plays = 0;
}

static const ui_playlist_t THREE_PLAYLISTS[] = { { 0, "All songs" }, { 7, "Jazz" }, { 9, "French" } };

static void Tapping_a_playlist_plays_it_and_opens_now_playing(void)
{
    static const int ys[] = { 117, 181, 245 };
    for(int i = 0; i < 3; i++) {
        open_playlists(THREE_PLAYLISTS, 3);
        tap(120, ys[i]);
        wait(500);
        CHECK(ui_sim_asked.playlist_plays == 1 && ui_sim_asked.playlist == THREE_PLAYLISTS[i].id);
        CHECK(ui_is_open(&ui_NowPlayingScreen) && !ui_is_open(&ui_PlaylistsScreen));
    }

    open_playlists(THREE_PLAYLISTS, 3);
    tap(270, 260);  /* The speech bubble, level with the third row */
    wait(500);
    CHECK(ui_sim_asked.playlist_plays == 0 && ui_is_open(&ui_PlaylistsScreen));
    swipe(80, 181, 280, 181);  /* Back, over a row */
    CHECK(ui_sim_asked.playlist_plays == 0 && ui_is_open(&ui_WelcomeScreen));
}

/* The dot of the row whose middle is at y */
static bool is_marked(int y)
{
    lv_obj_t * list = lv_obj_get_child(lv_scr_act(), 0);
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(list); i++) {
        lv_obj_t * row = lv_obj_get_child(list, (int32_t)i);
        lv_area_t area;
        lv_obj_get_coords(row, &area);
        if(lv_obj_get_child_cnt(row) == 2 && !lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN) && area.y1 <= y && area.y2 >= y) {
            return lv_obj_get_style_bg_color(lv_obj_get_child(row, 0), 0).full == ui_colors.text_blue.full;
        }
    }
    return false;
}

static void The_playlist_in_use_is_marked(void)
{
    open_playlists(THREE_PLAYLISTS, 3);
    CHECK(!is_marked(117) && !is_marked(181) && !is_marked(245));
    ui_PlaylistsScreen_set_playing(7);
    CHECK(!is_marked(117) && is_marked(181) && !is_marked(245));
    ui_PlaylistsScreen_set_playing(0);
    CHECK(is_marked(117) && !is_marked(181));
    ui_PlaylistsScreen_set_playing(UI_NO_PLAYLIST);
    CHECK(!is_marked(117) && !is_marked(181) && !is_marked(245));
}

static void An_empty_card_says_why_there_is_nothing(void)
{
    const lv_point_t title = { 180, 122 };
    open_playlists(NULL, 0);
    const char * text = text_at(lv_scr_act(), &title);
    CHECK(text && strcmp(text, "No music yet") == 0);
    tap(120, 117);
    wait(300);
    CHECK(ui_sim_asked.playlist_plays == 0 && ui_is_open(&ui_PlaylistsScreen));
    ui_PlaylistsScreen_set(NULL, 0, true);
    wait(50);
    text = text_at(lv_scr_act(), &title);
    CHECK(text && strcmp(text, "Looking for music...") == 0);
    ui_PlaylistsScreen_set(THREE_PLAYLISTS, 3, false);
    wait(50);
    text = text_at(lv_scr_act(), &title);
    CHECK(!text || strcmp(text, "Looking for music...") != 0);
    tap(120, 181);
    wait(500);
    CHECK(ui_sim_asked.playlist == 7);
}

/* Holds the row at y while the list changes from 'before' to 'after', then lifts the finger */
static void change_under_a_finger(const ui_playlist_t * before, uint32_t count, int y, const ui_playlist_t * after,
                                  uint32_t new_count)
{
    open_playlists(before, count);
    press(120, y);
    ui_PlaylistsScreen_set(after, new_count, false);
    wait(100);
    lift();
    wait(500);
}

static const ui_playlist_t SIX_PLAYLISTS[] = {
    { 0, "All songs" }, { 1, "Ambient" }, { 2, "Film music" }, { 3, "French" }, { 4, "Jazz" }, { 5, "Road trip" },
};

static void A_row_that_goes_away_under_a_finger_plays_nothing(void)
{
    change_under_a_finger(SIX_PLAYLISTS, 6, 245, SIX_PLAYLISTS, 2);
    CHECK(ui_sim_asked.playlist_plays == 0 && ui_is_open(&ui_PlaylistsScreen));
}

static void An_emptied_list_under_a_finger_plays_nothing(void)
{
    change_under_a_finger(SIX_PLAYLISTS, 6, 117, NULL, 0);
    CHECK(ui_sim_asked.playlist_plays == 0 && ui_is_open(&ui_PlaylistsScreen));
}

static void A_playlist_that_moves_under_a_finger_is_not_swapped_for_another(void)
{
    static const ui_playlist_t before[] = { { 0, "All songs" }, { 2, "Jazz" }, { 3, "Pop" } };
    static const ui_playlist_t added_above[] = { { 0, "All songs" }, { 1, "Ambient" }, { 2, "Jazz" }, { 3, "Pop" } };
    static const ui_playlist_t added_below[] = { { 0, "All songs" }, { 2, "Jazz" }, { 3, "Pop" }, { 4, "Rock" } };
    change_under_a_finger(before, 3, 181, added_above, 4);
    CHECK(ui_sim_asked.playlist_plays == 0 && ui_is_open(&ui_PlaylistsScreen));
    tap(120, 181);  /* A new touch plays what is there now */
    wait(500);
    CHECK(ui_sim_asked.playlist_plays == 1 && ui_sim_asked.playlist == 1);
    /* A change that leaves the row alone does not lose the tap */
    change_under_a_finger(before, 3, 181, added_below, 4);
    CHECK(ui_sim_asked.playlist_plays == 1 && ui_sim_asked.playlist == 2);
}

static void Many_playlists_scroll_all_the_way_and_back(void)
{
    static char names[FOLDERS][16];
    static ui_playlist_t many[FOLDERS];
    for(int i = 0; i < FOLDERS; i++) {
        snprintf(names[i], sizeof(names[i]), "Folder %d", i);
        many[i] = (ui_playlist_t){ .id = 1000 + i, .name = names[i] };
    }
    open_playlists(many, FOLDERS);
    int first, last, before = -1, swipes = 0;
    CHECK(folders_on_screen(&first, &last) && first == 0);

    while(last != FOLDERS - 1 && swipes++ < 400) {
        swipe(180, 290, 180, 90);
        CHECK(folders_on_screen(&first, &last) && first >= before);
        before = first;
    }
    CHECK(last == FOLDERS - 1);
    swipe(180, 290, 180, 90);
    swipe(180, 290, 180, 90);  /* Stays at the end */
    CHECK(folders_on_screen(&first, &last) && first == FOLDERS - 4 && last == FOLDERS - 1);
    tap(120, 245);
    wait(500);
    CHECK(ui_sim_asked.playlist_plays == 1 && ui_sim_asked.playlist == 1000 + FOLDERS - 1);

    open_playlists(many, FOLDERS);
    for(int i = 0; i < 40; i++) swipe(180, 290, 180, 90);
    CHECK(folders_on_screen(&first, &last) && first > 100);
    /* More songs are found: the list stays where it is */
    int after, after_last;
    many[FOLDERS - 1].name = "Folder X";
    ui_PlaylistsScreen_set(many, FOLDERS, true);
    wait(100);
    CHECK(folders_on_screen(&after, &after_last) && after == first && after_last == last);
    /* Swipes without a pause, which reach further than the list follows at once */
    for(int i = 0; i < 80; i++) swipe_without_waiting(180, 90, 180, 290);
    wait(1000);
    for(swipes = 0; first != 0 && swipes < 400; swipes++) {
        swipe(180, 90, 180, 290);
        if(ui_has_overlay()) { ui_back(); wait(500); }
        CHECK(folders_on_screen(&first, &last));
    }
    CHECK(first == 0);

    /* A list that gets shorter does not stay past its end */
    for(int i = 0; i < 20; i++) swipe(180, 290, 180, 90);
    ui_PlaylistsScreen_set(many, 2, false);
    wait(100);
    CHECK(folders_on_screen(&first, &last) && first == 0 && last == 1);
    ui_open_now(&ui_WelcomeScreen);
}

/* The leaks stay until the end of the run, so fewer rounds than above, or the heap does not last */
static void Only_leaks_count_as_leaks(void)
{
    static const ui_screen_t object = { .name = "One leaked object", .create = leak_one_object };
    static const ui_screen_t timers = { .name = "Leaked timers", .create = leak_timers };
    static const ui_screen_t styles = { .name = "Leaked styles", .create = leak_styles };
    static const ui_screen_t callbacks = { .name = "Leaked callbacks", .create = leak_callbacks };
    CHECK(open_and_close(200, &NEW_SCREEN));
    CHECK(!open_and_close(200, &object));
    CHECK(!open_and_close(40, &timers));
    CHECK(!open_and_close(40, &styles));
    CHECK(!open_and_close(20, &callbacks));  /* LVGL allows 63 on one object */
}

static void Only_one_screen_and_overlay_ever_existed(void)
{
    CHECK(s_most_screens == 1);
    CHECK(s_most_overlays == 1);
}

/* ---- The screensaver ---- */
static void The_screensaver_looks_like_the_clock_and_tells_the_time(void)
{
    static lv_color_t clock[H][W];
    static const int TIMES[][2] = { {-1, -1}, {15, 42} };  /* The first before the device knows the time */
    for(int i = 0; i < 2; i++) {
        ui_open_now(&ui_ClockScreen);
        if(TIMES[i][0] >= 0) ui_ClockScreen_set_time(TIMES[i][0], TIMES[i][1]);
        wait(100);
        memcpy(clock, s_shown, sizeof(clock));
        ui_open_now(&ui_WelcomeScreen);
        wait(100);
        ui_open(&ui_Screensaver);
        if(TIMES[i][0] >= 0) ui_ClockScreen_set_time(TIMES[i][0], TIMES[i][1]);
        wait(100);  /* It does not slide */
        CHECK(memcmp(clock, s_shown, sizeof(clock)) == 0);
        lv_obj_t * cover = lv_obj_get_child(lv_layer_top(), 0);
        CHECK(strcmp(lv_label_get_text(lv_obj_get_child(cover, 0)), i == 0 ? "--:--" : "3:42") == 0);
        ui_close_screensaver();
    }
    /* Over the clock itself, and each shows the newest time */
    ui_open_now(&ui_ClockScreen);
    ui_open(&ui_Screensaver);
    ui_ClockScreen_set_time(9, 5);
    wait(100);
    memcpy(clock, s_shown, sizeof(clock));
    ui_close_screensaver();
    wait(100);
    CHECK(ui_is_open(&ui_ClockScreen) && !ui_is_open(&ui_Screensaver));
    CHECK(memcmp(clock, s_shown, sizeof(clock)) == 0);
    ui_ClockScreen_set_time(9, 6);  /* The screensaver is closed, and its label gone */
    ui_open_now(&ui_WelcomeScreen);
}

static void The_screensaver_leaves_what_is_below_as_it_was(void)
{
    static lv_color_t before[H][W];
    s_typing_lost = 0;
    ui_open_now(&ui_SettingsScreen);
    swipe(180, 280, 180, 150);  /* Scroll the list, which opening it again would not keep */
    ui_open_now(&TYPING);
    lv_label_set_text(s_typing, "Blue7");
    wait(100);
    memcpy(before, s_shown, sizeof(before));
    const uint32_t round_layer = lv_obj_get_child_cnt(lv_layer_top());

    ui_open(&ui_Screensaver);
    wait(100);
    CHECK(ui_is_open(&ui_Screensaver) && ui_is_open(&TYPING) && ui_is_open(&ui_SettingsScreen));
    CHECK(memcmp(before, s_shown, sizeof(before)) != 0);
    ui_open(&ui_Screensaver);  /* Only one */
    CHECK(lv_obj_get_child_cnt(lv_layer_top()) == round_layer + 1);
    ui_close_screensaver();
    ui_close_screensaver();    /* Closing it again changes nothing */
    wait(100);
    CHECK(!ui_is_open(&ui_Screensaver) && ui_is_open(&TYPING) && ui_is_open(&ui_SettingsScreen));
    CHECK(s_typing_lost == 0 && lv_obj_get_child_cnt(lv_layer_top()) == round_layer);
    CHECK(memcmp(before, s_shown, sizeof(before)) == 0);
    ui_open_now(&ui_WelcomeScreen);
}

/* The same as on the device, where the idle timer keeps the touch that wakes it from LVGL */
static void The_touch_that_wakes_the_screensaver_does_nothing_else(void)
{
    ui_open_now(&BUTTON);
    s_clicks = 0;
    for(int way = 0; way < 3; way++) {
        set_light(UI_LIGHT_DIMMED);
        ui_open(&ui_Screensaver);
        wait(100);
        /* The finger stays down while the UI task uncovers the screen */
        s_finger.point.x = 180;
        s_finger.point.y = way == 2 ? 20 : 180;
        s_finger.state = LV_INDEV_STATE_PRESSED;
        wait(100);
        CHECK(s_light == UI_LIGHT_ON);
        ui_close_screensaver();
        wait(100);
        if(way == 1) s_finger.point.x = 320;  /* A swipe right would go back */
        if(way == 2) s_finger.point.y = 250;  /* A pull from the top would open quick settings */
        wait(100);
        lift();
        wait(400);
        CHECK(s_clicks == 0 && ui_is_open(&BUTTON) && !ui_is_open(&ui_QuickSettingsScreen));
    }
    TAP(180, 180);  /* The next one counts again */
    CHECK(s_clicks == 1);
    ui_open_now(&ui_WelcomeScreen);
}

/* Such as one that the screen manager shows by name while nothing woke the display: nothing below gets its touches */
static void A_swipe_on_the_screensaver_does_nothing(void)
{
    ui_open_now(&BUTTON);
    s_clicks = 0;
    ui_open(&ui_Screensaver);
    wait(100);
    TAP(180, 180);
    SWIPE_RIGHT();
    SWIPE_DOWN();
    swipe(180, 20, 180, 250);
    CHECK(s_clicks == 0 && ui_is_open(&ui_Screensaver) && ui_is_open(&BUTTON) && !ui_is_open(&ui_QuickSettingsScreen));
    ui_close_screensaver();
    ui_open_now(&ui_WelcomeScreen);
}

static void A_message_stays_above_the_screensaver(void)
{
    ui_open_now(&ui_WelcomeScreen);
    for(int screensaver_first = 0; screensaver_first < 2; screensaver_first++) {
        if(screensaver_first) ui_open(&ui_Screensaver);
        open_message(&QUESTION);
        if(!screensaver_first) ui_open(&ui_Screensaver);
        wait(700);
        const uint32_t count = lv_obj_get_child_cnt(lv_layer_top());
        CHECK(count == 2 && ui_is_open(&ui_MessageDialog) && ui_is_open(&ui_Screensaver));
        TAP_NO();  /* The message is what is seen and touched */
        CHECK(!ui_is_open(&ui_MessageDialog) && ui_is_open(&ui_Screensaver));
        ui_close_screensaver();
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- RingingScreen ---- */
static const ui_ringing_t AN_ALARM = { .alarm = true, .hour = 6, .minute = 30 };
static const ui_ringing_t A_TIMER = { .timer = true, .timer_seconds = 600 };
static const ui_ringing_t NOTHING = { 0 };

static void The_ringing_screen_covers_everything_and_leaves_it_as_it_was(void)
{
    static lv_color_t before[H][W];
    s_typing_lost = 0;
    ui_open_now(&ui_SettingsScreen);
    swipe(180, 280, 180, 150);  /* Scroll the list, which opening it again would not keep */
    ui_open_now(&TYPING);
    lv_label_set_text(s_typing, "Blue7");
    wait(100);
    memcpy(before, s_shown, sizeof(before));

    ui_RingingScreen_show(&AN_ALARM);
    wait(700);
    CHECK(ui_is_open(&ui_RingingScreen) && ui_is_open(&TYPING) && ui_is_open(&ui_SettingsScreen));
    CHECK(memcmp(before, s_shown, sizeof(before)) != 0);
    SWIPE_RIGHT();  /* No swipe ends it, goes back or opens quick settings */
    SWIPE_UP();
    SWIPE_DOWN();
    swipe(180, 20, 180, 250);
    TAP(30, 180);   /* Beside the buttons */
    CHECK(ui_is_open(&ui_RingingScreen) && !ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&TYPING));

    ui_RingingScreen_show(&NOTHING);
    ui_RingingScreen_show(&NOTHING);  /* Closing it again changes nothing */
    wait(100);
    CHECK(!ui_is_open(&ui_RingingScreen) && s_typing_lost == 0);
    CHECK(memcmp(before, s_shown, sizeof(before)) == 0);
    ui_open_now(&ui_WelcomeScreen);
}

static void The_ringing_buttons_stop_and_snooze(void)
{
    ui_open_now(&BUTTON);
    s_clicks = 0;
    const int stops = ui_sim_asked.ringing_stops, snoozes = ui_sim_asked.ringing_snoozes;

    ui_RingingScreen_show(&AN_ALARM);
    wait(100);
    TAP(180, 160);  /* So soon, the tap was meant for what was there */
    CHECK(ui_sim_asked.ringing_snoozes == snoozes);
    wait(600);
    TAP(180, 160);
    CHECK(ui_sim_asked.ringing_snoozes == snoozes + 1 && ui_sim_asked.ringing_stops == stops);
    TAP(180, 258);
    CHECK(ui_sim_asked.ringing_stops == stops + 1);
    CHECK(ui_is_open(&ui_RingingScreen));  /* Only what rings no more closes it */

    ui_RingingScreen_show(&A_TIMER);
    wait(700);
    TAP(180, 216);
    CHECK(ui_sim_asked.ringing_stops == stops + 2 && ui_sim_asked.ringing_snoozes == snoozes + 1);

    /* An alarm joins: a finger that was on the timer's button presses nothing */
    s_finger.point.x = 180;
    s_finger.point.y = 170;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(100);
    const ui_ringing_t both = { .alarm = true, .timer = true, .hour = 6, .minute = 30, .timer_seconds = 600 };
    ui_RingingScreen_show(&both);
    wait(700);
    lift();
    wait(100);
    CHECK(ui_sim_asked.ringing_stops == stops + 2 && ui_sim_asked.ringing_snoozes == snoozes + 1);

    ui_RingingScreen_show(&NOTHING);
    wait(100);
    CHECK(s_clicks == 0 && ui_is_open(&BUTTON));
    ui_open_now(&ui_WelcomeScreen);
}

static void Nothing_opens_over_the_ringing_screen(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_RingingScreen_show(&AN_ALARM);
    lv_obj_t * ringing = lv_obj_get_child(lv_layer_top(), -1);
    open_message(&QUESTION);
    CHECK(lv_obj_get_child(lv_layer_top(), -1) == ringing);
    ui_open(&ui_Screensaver);
    CHECK(lv_obj_get_child(lv_layer_top(), -1) == ringing);
    ui_open(&ui_QuickSettingsScreen);
    wait(700);
    CHECK(lv_obj_get_child(lv_layer_top(), -1) == ringing);
    ui_open(&ui_ClockScreen);
    wait(700);
    CHECK(lv_obj_get_child(lv_layer_top(), -1) == ringing && ui_is_open(&ui_ClockScreen));

    /* A tap where the message has a button is for the ringing screen */
    const int stops = ui_sim_asked.ringing_stops;
    TAP_NO();
    CHECK(ui_sim_asked.ringing_stops == stops + 1 && ui_is_open(&ui_MessageDialog));

    /* What came meanwhile is there afterwards */
    ui_close_screensaver();
    CHECK(ui_is_open(&ui_MessageDialog));
    ui_RingingScreen_show(&NOTHING);
    wait(700);
    TAP_NO();
    CHECK(!ui_is_open(&ui_MessageDialog) && ui_is_open(&ui_ClockScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* The heap holds it over whatever can be open. An LVGL assert ends the test if not */
static void The_screensaver_fits_over_every_screen(void)
{
    static const char * const NAMES[] = {
        "SettingsScreen", "DisplaySettingsScreen", "AboutScreen", "StorageScreen", "LicencesScreen", "LicenceScreen",
        "AlarmHourScreen", "AlarmMinuteScreen", "AlarmRepeatScreen", "WifiStatusScreen", "LowBatteryScreen",
        "UploadScreen", "PhoneSetupScreen",
    };
    for(size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
        CHECK(ui_show_screen(NAMES[i]));
        ui_open_now(&ui_QuickSettingsScreen);
        open_message(&QUESTION);
        ui_open(&ui_Screensaver);
        wait(100);
        CHECK(ui_is_open(&ui_Screensaver));
        ui_RingingScreen_show(&AN_ALARM);  /* And the ringing screen over all of that */
        wait(100);
        CHECK(ui_is_open(&ui_RingingScreen));
        ui_RingingScreen_show(&NOTHING);
        ui_close_screensaver();
        ui_close_message();
        ui_back();
        wait(500);
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- WifiStatusScreen ---- */
static void open_wifi(ui_wifi_state_t state)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_WifiStatusScreen_set(state, "Home Wi-Fi");
    ui_open_now(&ui_WifiStatusScreen);
    wait(100);
}

static void Wifi_cancel_and_retry(void)
{
    ui_sim_wifi_cancels = ui_sim_wifi_retries = 0;
    open_wifi(UI_WIFI_CONNECTING);
    TAP(180, 276);
    CHECK(ui_sim_wifi_cancels == 1 && ui_is_open(&ui_WelcomeScreen));

    open_wifi(UI_WIFI_CONNECTING);
    SWIPE_RIGHT();
    CHECK(ui_sim_wifi_cancels == 2 && ui_is_open(&ui_WelcomeScreen));

    open_wifi(UI_WIFI_NOT_FOUND);  /* A wrong password asks for it again instead, see the tests of the list */
    press(247, 276);
    lift();
    CHECK(ui_sim_wifi_retries == 1 && ui_is_open(&ui_WifiStatusScreen));
    ui_WifiStatusScreen_set(UI_WIFI_CONNECTING, "Home Wi-Fi");
    press(220, 276);  /* A second tap on Retry, where Cancel is now */
    lift();
    CHECK(ui_sim_wifi_cancels == 2 && ui_is_open(&ui_WifiStatusScreen));
    wait(600);
    TAP(220, 276);
    CHECK(ui_sim_wifi_cancels == 3 && ui_is_open(&ui_WelcomeScreen));

    open_wifi(UI_WIFI_NOT_FOUND);
    TAP(113, 276);
    CHECK(ui_sim_wifi_cancels == 4 && ui_is_open(&ui_WelcomeScreen));

    ui_sim_wifi_forgotten = true;
    open_wifi(UI_WIFI_NO_INTERNET);
    TAP(247, 276);
    CHECK(ui_sim_wifi_retries == 2 && ui_is_open(&ui_WelcomeScreen));
    ui_sim_wifi_forgotten = false;
}

static void Wifi_goes_back_by_itself(void)
{
    open_wifi(UI_WIFI_CONNECTING);
    wait(5000);
    CHECK(ui_is_open(&ui_WifiStatusScreen));
    ui_WifiStatusScreen_set(UI_WIFI_CONNECTED, "Home Wi-Fi");
    wait(1500);
    CHECK(ui_is_open(&ui_WifiStatusScreen));
    wait(1000);
    CHECK(ui_is_open(&ui_WelcomeScreen));

    /* Not while an overlay is on top, which going back would close instead */
    open_wifi(UI_WIFI_CONNECTED);
    ui_open(&ui_QuickSettingsScreen);
    wait(5000);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_WifiStatusScreen));
    ui_back();
    wait(1500);
    CHECK(ui_is_open(&ui_WifiStatusScreen));
    wait(1000);
    CHECK(ui_is_open(&ui_WelcomeScreen));

    open_wifi(UI_WIFI_CONNECTING);
    ui_WifiStatusScreen_stopped();
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen));
    open_wifi(UI_WIFI_WRONG_PASSWORD);
    ui_WifiStatusScreen_stopped();  /* A failure stays */
    wait(5000);
    CHECK(ui_is_open(&ui_WifiStatusScreen));
}

/* The widgets are moved, not made again, so every change must leave nothing of the state before */
static void Wifi_changes_look_like_opening(void)
{
    static lv_color_t fresh[H][W];
    static const ui_wifi_state_t STATES[] = {UI_WIFI_CONNECTED, UI_WIFI_WRONG_PASSWORD, UI_WIFI_NO_INTERNET};
    for(int from = 0; from < 3; from++) {
        for(int to = 0; to < 3; to++) {
            if(from == to) continue;
            open_wifi(STATES[to]);
            wait(300);
            memcpy(fresh, s_shown, sizeof(fresh));
            open_wifi(STATES[from]);
            ui_WifiStatusScreen_set(STATES[to], "Home Wi-Fi");
            wait(300);
            CHECK(memcmp(fresh, s_shown, sizeof(fresh)) == 0);
        }
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- UploadScreen ---- */
static void set_upload(ui_upload_state_t state, int percent, int files)
{
    ui_UploadScreen_set(&(ui_upload_t){
        .state = state, .address = "http://192.168.1.20", .pin = "482913", .network = "Mika-upload",
        .password = "starlight", .file = state == UI_UPLOAD_RECEIVING ? "Song.mp3" : "", .percent = percent, .files = files,
    });
}

static void open_upload(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_sim_asked.upload_ons = ui_sim_asked.upload_offs = 0;
    ui_open_now(&ui_UploadScreen);
    wait(100);
}

static void Uploads_are_on_while_the_screen_is_open(void)
{
    open_upload();
    CHECK(ui_sim_asked.upload_ons == 1 && ui_sim_asked.upload_offs == 0);
    SWIPE_DOWN();  /* Quick settings cover it, and it stays open below them */
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_sim_asked.upload_offs == 0);
    ui_back();
    wait(600);
    ui_open(&ui_Screensaver);
    wait(600);
    ui_close_screensaver();
    wait(600);
    CHECK(ui_is_open(&ui_UploadScreen) && ui_sim_asked.upload_ons == 1 && ui_sim_asked.upload_offs == 0);

    /* Every way out: a swipe, the button, another screen on top */
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WelcomeScreen) && ui_sim_asked.upload_offs == 1);
    open_upload();
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen) && ui_sim_asked.upload_offs == 1);
    open_upload();
    ui_open(&ui_ClockScreen);
    wait(600);
    CHECK(ui_sim_asked.upload_ons == 1 && ui_sim_asked.upload_offs == 1);
    ui_back();  /* It opens again, so they are on again */
    wait(600);
    CHECK(ui_is_open(&ui_UploadScreen) && ui_sim_asked.upload_ons == 2 && ui_sim_asked.upload_offs == 1);
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();  /* The button put the home screen in it */
}

static void Upload_screen_goes_back_when_uploads_end(void)
{
    open_upload();
    set_upload(UI_UPLOAD_HOTSPOT, 0, 0);
    ui_UploadScreen_stopped();
    wait(600);
    CHECK(ui_is_open(&ui_WelcomeScreen) && ui_sim_asked.upload_offs == 1);

    open_upload();  /* Not while an overlay is on top, which going back would close instead */
    ui_open(&ui_QuickSettingsScreen);
    wait(600);
    ui_UploadScreen_stopped();
    wait(600);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_UploadScreen));
    ui_back();
    wait(1000);
    CHECK(ui_is_open(&ui_WelcomeScreen));
    ui_UploadScreen_stopped();  /* Too late, and not remembered for the next time */
    open_upload();
    wait(1000);
    CHECK(ui_is_open(&ui_UploadScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* Whatever it showed before, a state looks as if the screen had opened with it */
static void Upload_changes_look_like_opening(void)
{
    static lv_color_t fresh[H][W];
    static const ui_upload_state_t STATES[] = {UI_UPLOAD_READY, UI_UPLOAD_HOTSPOT, UI_UPLOAD_RECEIVING, UI_UPLOAD_NO_CARD};
    for(int from = 0; from < 4; from++) {
        for(int to = 0; to < 4; to++) {
            open_upload();
            set_upload(STATES[to], 40, 1);
            wait(300);
            memcpy(fresh, s_shown, sizeof(fresh));
            open_upload();
            set_upload(STATES[from], 90, 3);
            wait(300);
            set_upload(STATES[to], 40, 1);
            wait(4000);
            CHECK(memcmp(fresh, s_shown, sizeof(fresh)) == 0);
        }
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void Upload_progress_stays_between_two_files(void)
{
    static lv_color_t ready[H][W], between[H][W];
    open_upload();
    set_upload(UI_UPLOAD_READY, 0, 0);
    wait(300);
    memcpy(ready, s_shown, sizeof(ready));
    set_upload(UI_UPLOAD_RECEIVING, 99, 0);
    wait(5000);  /* However long it takes */
    set_upload(UI_UPLOAD_READY, 100, 1);
    wait(300);
    memcpy(between, s_shown, sizeof(between));
    CHECK(memcmp(ready, between, sizeof(ready)) != 0);
    wait(1500);
    CHECK(memcmp(s_shown, between, sizeof(between)) == 0);
    set_upload(UI_UPLOAD_RECEIVING, 10, 1);  /* The next one */
    wait(3000);
    set_upload(UI_UPLOAD_READY, 100, 2);
    wait(1500);
    CHECK(memcmp(ready, s_shown, sizeof(ready)) != 0);
    wait(2000);
    CHECK(memcmp(ready, s_shown, sizeof(ready)) == 0);

    set_upload(UI_UPLOAD_RECEIVING, 10, 2);  /* A card that is taken out shows at once */
    set_upload(UI_UPLOAD_NO_CARD, 10, 2);
    wait(300);
    memcpy(between, s_shown, sizeof(between));
    wait(4000);
    CHECK(memcmp(s_shown, between, sizeof(between)) == 0);
    ui_open_now(&ui_WelcomeScreen);
}

/* A timer that runs out, and rings, while a file arrives */
static void Ringing_leaves_uploads_on(void)
{
    static lv_color_t later[H][W];
    open_upload();
    set_upload(UI_UPLOAD_RECEIVING, 60, 0);
    wait(100);
    memcpy(later, s_shown, sizeof(later));

    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_screen_forget_history();
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 2000);
    ui_sim_asked.upload_ons = ui_sim_asked.upload_offs = 0;
    ui_open(&ui_UploadScreen);
    wait(600);
    set_upload(UI_UPLOAD_RECEIVING, 20, 0);
    wait(2000);
    ui_timer_t timer;
    ui_event_timer_now(&timer);
    CHECK(timer.state == UI_TIMER_FINISHED);
    ui_RingingScreen_show(&A_TIMER);
    wait(700);
    SWIPE_RIGHT();
    set_upload(UI_UPLOAD_RECEIVING, 60, 0);  /* It goes on below */
    wait(700);
    CHECK(ui_is_open(&ui_RingingScreen) && ui_is_open(&ui_UploadScreen));
    ui_RingingScreen_show(&NOTHING);
    wait(100);
    CHECK(ui_sim_asked.upload_ons == 1 && ui_sim_asked.upload_offs == 0);
    CHECK(memcmp(later, s_shown, sizeof(later)) == 0);

    /* Uploads end while it rings: the screen goes back below it, to now playing with the mark of the timer */
    ui_RingingScreen_show(&A_TIMER);
    lv_obj_t * ringing = lv_obj_get_child(lv_layer_top(), -1);
    ui_UploadScreen_stopped();
    wait(1000);
    CHECK(ui_is_open(&ui_NowPlayingScreen) && ui_sim_asked.upload_offs == 1);
    CHECK(ui_is_open(&ui_RingingScreen) && lv_obj_get_child(lv_layer_top(), -1) == ringing);
    ui_RingingScreen_show(&NOTHING);
    wait(200);
    CHECK(mark_says("0:00"));
    ui_event_timer_cancel();

    /* Below quick settings, only once those close. The heap also holds the QR code with all that can cover it */
    open_upload();
    set_upload(UI_UPLOAD_HOTSPOT, 0, 0);
    ui_open_now(&ui_QuickSettingsScreen);
    open_message(&QUESTION);
    ui_open(&ui_Screensaver);
    ui_RingingScreen_show(&AN_ALARM);
    ui_UploadScreen_stopped();
    wait(1000);
    ui_RingingScreen_show(&NOTHING);
    ui_close_screensaver();
    ui_close_message();
    wait(1000);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_UploadScreen) && ui_sim_asked.upload_offs == 0);
    ui_back();
    wait(1000);
    CHECK(ui_is_open(&ui_WelcomeScreen) && !ui_has_overlay() && ui_sim_asked.upload_offs == 1);
    ui_screen_forget_history();  /* Now playing is in it */
}

/* ---- AlarmListScreen ---- */
#define ALARM_Y(row)      (100 + 64 * (row))  /* The middle of a row, while the list is not scrolled */
#define TAP_ALARM(row)    tap_at(110, ALARM_Y(row))
#define TAP_SWITCH(row)   tap_at(268, ALARM_Y(row))
#define TAP_ADD_ALARM()   tap_at(180, 276)    /* Also "Add alarm" below three alarms */
#define ALARM_SCROLL()    lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), 0))

/* Alarm i has the number 100 + i, and is at 6:0i, once. Those with an even number are on */
static ui_alarm_item_t s_items[UI_ALARM_MAX];

static void set_alarms(int count)
{
    for(int i = 0; i < count; i++) {
        s_items[i] = (ui_alarm_item_t){ .id = (uint32_t)(100 + i), .at = { .hour = 6, .minute = i }, .on = i % 2 == 0 };
    }
    ui_AlarmListScreen_set(s_items, count, true, 440);
    wait(50);
}

static void open_alarm_list(int count)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_AlarmListScreen);
    set_alarms(count);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
}

static void hold_at(int x, int y)
{
    press(x, y);
    wait(600);
    lift();
}

static void An_alarm_is_added_with_its_time_and_days(void)
{
    open_alarm_list(0);
    CHECK(READS("No alarms yet."));
    for(int count = 0; count <= 3; count += 3) {
        open_alarm_list(count);
        TAP_ADD_ALARM();
        CHECK(ui_is_open(&ui_AlarmHourScreen));
        tap(240, 185);  /* From 7 to 8 */
        wait(1000);
        tap_the_box();
        CHECK(ui_is_open(&ui_AlarmMinuteScreen));
        tap(240, 185);
        wait(1000);
        tap_the_box();
        CHECK(ui_is_open(&ui_AlarmRepeatScreen) && ticked_days() == 0 && ui_sim_asked.alarm_adds == 0);
        TAP_PM();
        TAP_DAY(6);
        TAP_DONE();
        wait(500);
        CHECK(ui_is_open(&ui_AlarmListScreen) && ui_sim_asked.alarm_adds == 1 && ui_sim_asked.alarm_changes == 0);
        CHECK(ui_sim_asked.alarm_hour == 20 && ui_sim_asked.alarm_minute == 1 && ui_sim_asked.alarm_days == 0x40);
        SWIPE_RIGHT();  /* The steps are gone */
        CHECK(ui_is_open(&ui_WelcomeScreen));
    }

    /* Going back out of the steps adds nothing */
    open_alarm_list(0);
    TAP_ADD_ALARM();
    swipe(80, 80, 280, 80);
    CHECK(ui_is_open(&ui_AlarmListScreen) && ui_sim_asked.alarm_adds == 0);
}

static void A_tap_on_an_alarm_changes_it(void)
{
    open_alarm_list(3);
    s_items[1].at = (ui_alarm_t){ .hour = 21, .minute = 15, .days = 0x03 };
    ui_AlarmListScreen_set(s_items, 3, true, 440);
    TAP_ALARM(1);
    CHECK(ui_is_open(&ui_AlarmHourScreen));
    tap_the_box();
    CHECK(strcmp(time_at_the_top(), "9:15") == 0);
    tap_the_box();
    CHECK(strcmp(chosen_half(), "PM") == 0 && ticked_days() == 0x03);
    TAP_DAY(0);
    TAP_DONE();
    wait(500);
    CHECK(ui_is_open(&ui_AlarmListScreen) && ui_sim_asked.alarm_changes == 1 && ui_sim_asked.alarm_adds == 0);
    CHECK(ui_sim_asked.alarm_id == 101 && ui_sim_asked.alarm_hour == 21 && ui_sim_asked.alarm_minute == 15 &&
          ui_sim_asked.alarm_days == 0x02);
    CHECK(ui_sim_asked.alarm_turns == 0 && ui_sim_asked.alarm_deletes == 0);
}

/* It takes touches in the last 96 px of the row, over its full height */
static void The_switch_turns_an_alarm_on_or_off(void)
{
    open_alarm_list(3);
    TAP_SWITCH(0);
    CHECK(ui_sim_asked.alarm_turns == 1 && ui_sim_asked.alarm_id == 100 && !ui_sim_asked.alarm_on);
    TAP_SWITCH(1);
    CHECK(ui_sim_asked.alarm_turns == 2 && ui_sim_asked.alarm_id == 101 && ui_sim_asked.alarm_on);
    static const lv_point_t CORNERS[] = {{222, 74}, {313, 74}, {222, 125}, {313, 125}};
    for(int i = 0; i < 4; i++) tap_at(CORNERS[i].x, CORNERS[i].y);
    CHECK(ui_sim_asked.alarm_turns == 6 && ui_is_open(&ui_AlarmListScreen));
    tap_at(217, 100);  /* Beside it */
    CHECK(ui_sim_asked.alarm_turns == 6 && ui_is_open(&ui_AlarmHourScreen));
    ui_open_now(&ui_WelcomeScreen);
}

static void Holding_an_alarm_asks_to_delete_it(void)
{
    open_alarm_list(3);
    hold_at(110, ALARM_Y(2));
    CHECK(ui_sim_asked.alarm_deletes == 1 && ui_sim_asked.alarm_id == 102);
    hold_at(268, ALARM_Y(1));  /* Also on the switch, which stays as it is */
    CHECK(ui_sim_asked.alarm_deletes == 2 && ui_sim_asked.alarm_id == 101);
    CHECK(ui_sim_asked.alarm_turns == 0 && ui_is_open(&ui_AlarmListScreen));
    set_alarms(2);
    CHECK(lv_obj_get_child_cnt(lv_obj_get_child(lv_scr_act(), 0)) == 4 + 2);
    set_alarms(0);
    CHECK(READS("No alarms yet."));
}

static void An_unknown_clock_is_explained_and_leads_to_the_clock_settings(void)
{
    open_alarm_list(2);
    ui_AlarmListScreen_set(s_items, 2, false, -1);
    CHECK(READS("The clock is not\nset, so alarms\ncannot ring.") && !READS("Add alarm"));
    tap_at(180, 256);
    CHECK(ui_is_open(&ui_ClockSettingsScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_AlarmListScreen));

    /* The time arrives under a finger on the button, where the switch of the third alarm comes to be */
    ui_AlarmListScreen_set(s_items, 2, false, -1);
    wait(100);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    press(260, 245);
    set_alarms(3);
    lift();
    CHECK(READS("Next in 7 h 20 min"));
    CHECK(ui_sim_asked.alarm_turns == 0 && ui_is_open(&ui_AlarmListScreen));
}

static void The_time_until_the_next_alarm_is_in_words(void)
{
    static const struct { int minutes; const char * text; } CASES[] = {
        {-1, "No alarm is on"},           {1, "Next in 1 min"},           {59, "Next in 59 min"},
        {60, "Next in 1 h"},              {61, "Next in 1 h 1 min"},      {1439, "Next in 23 h 59 min"},
        {1440, "Next in 1 day"},          {1500, "Next in 1 day 1 h"},    {2880, "Next in 2 days"},
        {10079, "Next in 6 days 23 h"},
    };
    open_alarm_list(1);
    for(size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
        ui_AlarmListScreen_set(s_items, 1, true, CASES[i].minutes);
        CHECK(READS(CASES[i].text));
    }
}

static void A_long_alarm_list_scrolls_by_whole_rows(void)
{
    const int end = 16 + 7 * 64;
    open_alarm_list(UI_ALARM_MAX);
    swipe(110, 280, 110, 150);
    wait(1000);
    const int scrolled = ALARM_SCROLL();
    CHECK(scrolled > 0 && scrolled % 64 == 16);
    CHECK(ui_is_open(&ui_AlarmListScreen) && ui_sim_asked.alarm_deletes == 0);
    set_alarms(UI_ALARM_MAX);  /* A change leaves the list where it is */
    CHECK(ALARM_SCROLL() == scrolled);
    tap_at(268, 84);  /* The switch of the row at the top */
    CHECK(ui_sim_asked.alarm_turns == 1 && ui_sim_asked.alarm_id == (uint32_t)(100 + scrolled / 64));

    for(int i = 0; i < 8; i++) swipe(110, 280, 110, 100);
    wait(1000);
    CHECK(ALARM_SCROLL() == end);
    tap_at(180, 280);  /* "Add alarm", with no room for another */
    CHECK(ui_sim_asked.alarm_full == 1 && ui_is_open(&ui_AlarmListScreen));

    set_alarms(5);  /* And never past its end */
    CHECK(ALARM_SCROLL() == 16 + 2 * 64);
    for(int i = 0; i < 3; i++) swipe(110, 100, 110, 280);
    wait(1000);
    CHECK(ALARM_SCROLL() == 0);

    open_alarm_list(3);  /* A list that fits leaves a pull down to quick settings */
    swipe(110, 100, 110, 290);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_sim_asked.alarm_turns == 0);
    ui_back();
    wait(500);
}

static void The_alarm_list_comes_back_to_the_same_place(void)
{
    /* The list comes with the screen, as ui_event_opened() brings it */
    open_alarm_list(UI_ALARM_MAX);
    for(int i = 0; i < 2; i++) swipe(110, 280, 110, 150);
    wait(1000);
    const int scrolled = ALARM_SCROLL();
    CHECK(scrolled > 64);
    tap_at(110, 84);
    CHECK(ui_is_open(&ui_AlarmHourScreen));
    swipe(80, 80, 280, 80);
    CHECK(ui_is_open(&ui_AlarmListScreen));
    set_alarms(UI_ALARM_MAX);
    CHECK(ALARM_SCROLL() == scrolled);

    /* What was changed is brought into view, wherever it now is */
    tap_at(110, 84);
    tap_the_box();
    tap_the_box();
    TAP_DONE();
    wait(500);
    CHECK(ui_sim_asked.alarm_changes == 1);
    for(int i = 0; i < UI_ALARM_MAX; i++) s_items[i].at.minute = 30 + i;
    s_items[0].at = (ui_alarm_t){ .hour = 6, .minute = ui_sim_asked.alarm_minute };
    ui_AlarmListScreen_set(s_items, UI_ALARM_MAX, true, 440);
    CHECK(ALARM_SCROLL() == 16);
    ui_AlarmListScreen_set(s_items, UI_ALARM_MAX, true, 439);  /* Once */
    CHECK(ALARM_SCROLL() == 16);

    open_alarm_list(UI_ALARM_MAX);  /* Opened anew, it starts at the top */
    CHECK(ALARM_SCROLL() == 0);
}

static void The_longest_alarm_list_fits_in_memory(void)
{
    open_alarm_list(UI_ALARM_MAX);
    lv_mem_monitor_t before, after;
    lv_mem_monitor(&before);
    for(int i = 0; i < 20; i++) {
        set_alarms(i % 2 ? 3 : 0);
        ui_AlarmListScreen_set(s_items, UI_ALARM_MAX, i % 3 != 0, 440);
        set_alarms(UI_ALARM_MAX);
    }
    lv_mem_monitor(&after);
    CHECK(after.used_cnt == before.used_cnt);

    open_message(&QUESTION);
    ui_open(&ui_QuickSettingsScreen);
    ui_open(&ui_Screensaver);
    ui_RingingScreen_show(&(ui_ringing_t){ .alarm = true, .hour = 6, .minute = 30 });
    wait(500);
    lv_mem_monitor(&after);
    printf("  10 alarms and all that can cover them leave %.1f KB of %.0f free\n", after.free_size / 1024.0,
           after.total_size / 1024.0);
    CHECK(after.free_size > 4096);
    ui_RingingScreen_show(&(ui_ringing_t){ 0 });
    ui_close_screensaver();
    ui_close_message();
    ui_back();
    wait(500);
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- ToDoScreen ---- */
#define TODO_Y(line)      (104 + 32 * (line))  /* The middle of a line that is shown */
#define TAP_LINE(line)    tap(150, TODO_Y(line))
#define TAP_ADD()         do { tap(264, 295); wait(500); } while(0)

static ui_todo_t s_todos[UI_TODO_MAX];
static char s_todo_texts[UI_TODO_MAX][UI_TODO_LENGTH + 1];

static void set_todos(int count)
{
    for(int i = 0; i < count; i++) {
        lv_snprintf(s_todo_texts[i], sizeof(s_todo_texts[i]), "Item %d", i + 1);
        s_todos[i] = (ui_todo_t){ .id = (uint32_t)(100 + i), .text = s_todo_texts[i] };
    }
    ui_ToDoScreen_set(s_todos, count);
    wait(50);
}

static void open_todo(int count)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_ToDoScreen);
    set_todos(count);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
}

static lv_obj_t * todo_list(void)
{
    return lv_obj_get_child(lv_scr_act(), 1);
}

static void hold_line(int line)
{
    s_finger.point.x = 150;
    s_finger.point.y = (lv_coord_t)TODO_Y(line);
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(900);  /* Past the long press, and the keyboard's slide */
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(100);
}

static void A_tap_ticks_and_unticks_a_line(void)
{
    open_todo(3);
    TAP_LINE(1);
    CHECK(ui_sim_asked.todo_ticks == 1 && ui_sim_asked.todo_id == 101 && ui_sim_asked.todo_ticked);
    CHECK(ui_CheckRow_is_ticked(lv_obj_get_child(todo_list(), 1)));
    TAP_LINE(1);
    CHECK(ui_sim_asked.todo_ticks == 2 && !ui_sim_asked.todo_ticked);
    TAP_LINE(4);  /* No line there */
    CHECK(ui_sim_asked.todo_ticks == 2 && !ui_is_open(&ui_KeyboardScreen));
}

static void Holding_a_line_changes_its_text_or_deletes_it(void)
{
    open_todo(3);
    hold_line(2);
    CHECK(ui_is_open(&ui_KeyboardScreen) && ui_is_open(&ui_ToDoScreen));
    CHECK(ui_sim_asked.todo_ticks == 0);  /* Letting go ticks nothing */
    TAP_DELETE();
    TAP_RETURN();
    CHECK(ui_sim_asked.todo_edits == 1 && ui_sim_asked.todo_id == 102 && strcmp(ui_sim_asked.todo_text, "Item ") == 0);
    CHECK(ui_is_open(&ui_ToDoScreen) && !ui_is_open(&ui_KeyboardScreen));

    hold_line(0);
    for(int i = 0; i < 6; i++) TAP_DELETE();
    TAP_RETURN();
    CHECK(ui_sim_asked.todo_edits == 2 && ui_sim_asked.todo_id == 100 && ui_sim_asked.todo_text[0] == '\0');

    hold_line(0);
    TAP_CANCEL();
    wait(500);
    CHECK(ui_sim_asked.todo_edits == 2 && ui_sim_asked.todo_ticks == 0 && ui_is_open(&ui_ToDoScreen));
}

static void The_keyboard_button_adds_a_line(void)
{
    open_todo(0);
    TAP_ADD();
    CHECK(ui_is_open(&ui_KeyboardScreen));
    TAP_SPACE();
    TAP_RETURN();
    CHECK(ui_sim_asked.todo_adds == 0);  /* Nothing to show */
    TAP_ADD();
    tap(32, 130);
    TAP_RETURN();
    CHECK(ui_sim_asked.todo_adds == 1 && strcmp(ui_sim_asked.todo_text, "Q") == 0);

    /* The new line is shown, also at the end of a long list */
    open_todo(9);
    TAP_ADD();
    tap(32, 130);
    TAP_RETURN();
    set_todos(10);
    CHECK(lv_obj_get_scroll_y(todo_list()) == 4 * 32);
}

static void A_full_list_takes_no_more(void)
{
    open_todo(UI_TODO_MAX);
    TAP_ADD();
    CHECK(ui_sim_asked.todo_full == 1 && !ui_is_open(&ui_KeyboardScreen));
}

static void A_long_list_scrolls_by_whole_lines(void)
{
    open_todo(UI_TODO_MAX);
    swipe(150, 260, 150, 120);
    wait(1000);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(todo_list());
    CHECK(scrolled > 0 && scrolled % 32 == 0);
    CHECK(ui_sim_asked.todo_ticks == 0 && !ui_is_open(&ui_KeyboardScreen) && !ui_is_open(&ui_QuickSettingsScreen));
    TAP_LINE(0);
    CHECK(ui_sim_asked.todo_ticks == 1 && ui_sim_asked.todo_id == (uint32_t)(100 + scrolled / 32));

    set_todos(UI_TODO_MAX);  /* A change leaves the list where it is */
    CHECK(lv_obj_get_scroll_y(todo_list()) == scrolled);
    for(int i = 0; i < 12; i++) swipe(150, 260, 150, 100);
    wait(1000);
    CHECK(lv_obj_get_scroll_y(todo_list()) == (UI_TODO_MAX - 6) * 32);
    set_todos(8);  /* And never past its end */
    CHECK(lv_obj_get_scroll_y(todo_list()) == 2 * 32);

    swipe(80, TODO_Y(2), 280, TODO_Y(2));  /* Back, from on the list */
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen));

    open_todo(3);  /* A list that fits leaves a pull down to quick settings */
    swipe(150, TODO_Y(0), 150, TODO_Y(5));
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_sim_asked.todo_ticks == 0);
    ui_back();
    wait(500);
}

static void The_longest_list_and_the_keyboard_fit_in_memory(void)
{
    open_todo(UI_TODO_MAX);
    lv_mem_monitor_t before, after;
    lv_mem_monitor(&before);
    for(int i = 0; i < 20; i++) {
        set_todos(i % 2 ? UI_TODO_MAX : 0);
        set_todos(UI_TODO_MAX);
    }
    lv_mem_monitor(&after);
    CHECK(after.used_cnt == before.used_cnt);

    hold_line(3);
    ui_MessageDialog_open(&(ui_message_t){ .title = "List is full", .text = "A second line of text" });
    wait(100);
    CHECK(ui_is_open(&ui_KeyboardScreen) && ui_is_open(&ui_MessageDialog));
    lv_mem_monitor(&after);
    printf("  20 lines, the keyboard and a message leave %.1f KB of %.0f free\n", after.free_size / 1024.0,
           after.total_size / 1024.0);
    CHECK(after.free_size > 4096);
    ui_MessageDialog_close();
    ui_back();
    wait(500);
}

/* ---- RadioStationsScreen ---- */
static const char * const STATIONS[] = { "Groove Salad", "Radio Paradise", "Swiss Jazz", "FIP", "Drone Zone", "Lush" };

static void open_stations(int count, bool wifi)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();  /* Or now playing may be in it, and opening it goes back to it */
    ui_open_now(&ui_RadioStationsScreen);
    ui_RadioStationsScreen_set(STATIONS, count, wifi);
    wait(100);
    ui_sim_asked.station_plays = ui_sim_asked.station_removes = 0;
    ui_sim_asked.station = -1;
}

/* Rows are 64 px apart. This is the middle of one that is wholly on the screen */
#define ROW_Y(row) (84 + 64 * (row))
#define TAP_ROW(row) tap_at(180, ROW_Y(row))

static void hold_station(int row)
{
    press(180, ROW_Y(row));
    wait(900);
}

static void A_tap_plays_a_station_and_opens_now_playing(void)
{
    for(int i = 0; i < 4; i++) {
        open_stations(6, true);
        TAP_ROW(i);
        wait(600);
        CHECK(ui_sim_asked.station_plays == 1 && ui_sim_asked.station == i && ui_sim_asked.station_removes == 0);
        CHECK(ui_is_open(&ui_NowPlayingScreen));
    }
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_RadioStationsScreen));

    open_stations(6, true);
    swipe(180, 280, 180, 150);  /* To the end */
    CHECK(ui_sim_asked.station_plays == 0);
    TAP_ROW(3);
    CHECK(ui_sim_asked.station_plays == 1 && ui_sim_asked.station == 5);

    open_stations(6, true);  /* The upload page removed it, and the screen has not heard of that yet */
    ui_sim_asked.station_gone = true;
    TAP_ROW(1);
    wait(600);
    CHECK(ui_sim_asked.station_plays == 1 && ui_is_open(&ui_RadioStationsScreen));
    ui_sim_asked.station_gone = false;
}

static void Holding_a_station_asks_to_remove_it(void)
{
    open_stations(6, true);
    hold_station(2);
    CHECK(ui_sim_asked.station_removes == 1 && ui_sim_asked.station == 2);
    lift();
    CHECK(ui_sim_asked.station_plays == 0 && ui_sim_asked.station_removes == 1 && ui_is_open(&ui_RadioStationsScreen));

    /* As in the firmware, the question opens under the finger */
    hold_station(2);
    ui_MessageDialog_open(&(ui_message_t){ .title = "Remove station?", .text = "", .button = "Remove", .cancel = "Cancel" });
    wait(500);
    lift();
    CHECK(ui_is_open(&ui_MessageDialog) && ui_sim_asked.station_plays == 0);
    ui_MessageDialog_close();

    ui_RadioStationsScreen_set(STATIONS, 5, true);  /* The last one was removed */
    wait(100);
    TAP_ROW(0);
    CHECK(ui_sim_asked.station_plays == 1 && ui_sim_asked.station == 0);
}

/* The bars icon, which the row of the station has that the radio is on */
static bool has_bars(int row)
{
    int blue = 0;
    for(int x = 64; x < 91; x++) {
        for(int y = ROW_Y(row) - 13; y < ROW_Y(row) + 14; y++) blue += is_blue(x, y);
    }
    return blue > 50;
}

static void The_station_that_the_radio_is_on_is_marked(void)
{
    open_stations(4, true);
    CHECK(!has_bars(0) && !has_bars(1) && !has_bars(2) && !has_bars(3));
    ui_RadioStationsScreen_set_playing(1, true);
    wait(100);
    CHECK(!has_bars(0) && has_bars(1) && !has_bars(2) && !has_bars(3));
    static lv_color_t connecting[20][100];
    for(int y = 0; y < 20; y++) memcpy(connecting[y], &s_shown[ROW_Y(1) + 4 + y][100], sizeof(connecting[y]));
    ui_RadioStationsScreen_set_playing(1, false);
    wait(100);
    int changed = 0;
    for(int y = 0; y < 20; y++) changed += memcmp(connecting[y], &s_shown[ROW_Y(1) + 4 + y][100], sizeof(connecting[y])) != 0;
    CHECK(has_bars(1) && changed > 5);  /* "Playing" in place of "Connecting..." */
    ui_RadioStationsScreen_set_playing(3, false);
    wait(100);
    CHECK(!has_bars(1) && has_bars(3));
    ui_RadioStationsScreen_set_playing(-1, false);
    wait(100);
    CHECK(!has_bars(3));
}

static void Without_wifi_or_stations_it_says_what_to_do(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_RadioStationsScreen);
    wait(100);
    CHECK(READS("Radio") && !READS("No stations yet.\nAdd them from\nthe upload page."));  /* Nobody knows yet */

    open_stations(0, true);
    CHECK(READS("Radio") && READS("No stations yet.\nAdd them from\nthe upload page.") && READS("Add stations"));
    open_stations(4, false);
    CHECK(READS("Radio") && READS("The radio needs\nWi-Fi to play.") && READS("Join Wi-Fi"));
    CHECK(!READS("Add stations"));
    open_stations(0, false);
    CHECK(READS("Join Wi-Fi") && !READS("Add stations"));
    tap_at(180, 272);
    wait(600);
    CHECK(ui_is_open(&ui_WifiListScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_RadioStationsScreen));

    /* The network is there again while the finger is on the button, where the third row is then */
    open_stations(4, false);
    press(180, 250);
    ui_RadioStationsScreen_set(STATIONS, 4, true);
    wait(1000);
    lift();
    CHECK(!READS("Join Wi-Fi") && ui_is_open(&ui_RadioStationsScreen));
    CHECK(ui_sim_asked.station_plays == 0 && ui_sim_asked.station_removes == 0);
    TAP_ROW(3);
    CHECK(ui_sim_asked.station_plays == 1);
}

static void Without_stations_it_leads_to_the_upload_page_and_back(void)
{
    open_stations(0, true);
    ui_sim_asked.upload_ons = ui_sim_asked.upload_offs = 0;
    tap_at(180, 276);
    wait(600);
    CHECK(ui_is_open(&ui_UploadScreen) && ui_sim_asked.upload_ons == 1 && ui_sim_asked.upload_offs == 0);

    /* Back with what was added there */
    SWIPE_RIGHT();
    ui_RadioStationsScreen_set(STATIONS, 2, true);  /* As StationList_Show does when it opens */
    wait(100);
    CHECK(ui_is_open(&ui_RadioStationsScreen) && ui_sim_asked.upload_offs == 1 && !READS("Add stations"));
    TAP_ROW(1);
    CHECK(ui_sim_asked.station_plays == 1 && ui_sim_asked.station == 1);

    /* The same when the uploads end by themselves */
    open_stations(0, true);
    tap_at(180, 276);
    wait(600);
    ui_UploadScreen_stopped();
    wait(1000);
    CHECK(ui_is_open(&ui_RadioStationsScreen));
    ui_RadioStationsScreen_set(STATIONS, 0, true);
    CHECK(READS("Add stations"));
}

static void The_station_list_stays_where_it_was_when_it_changes(void)
{
    static char names[UI_STATIONS_MAX][UI_STATION_NAME_LENGTH + 1];
    const char * list[UI_STATIONS_MAX + 1];
    for(int i = 0; i < UI_STATIONS_MAX; i++) {
        lv_snprintf(names[i], sizeof(names[i]), "%02d%s", i, " a name that is as long as a name can be, which is 64 bytes..");
        list[i] = names[i];
    }
    list[UI_STATIONS_MAX] = "One too many";
    open_stations(0, true);
    lv_mem_monitor_t before, after;
    for(int i = 0; i < 30; i++) {
        ui_RadioStationsScreen_set(list, i % 2 ? 1 : UI_STATIONS_MAX + 1, i % 3 != 0);
        ui_RadioStationsScreen_set(list, UI_STATIONS_MAX + 1, true);
        if(i == 0) lv_mem_monitor(&before);
    }
    lv_mem_monitor(&after);
    CHECK(after.used_cnt == before.used_cnt);
    printf("  %d stations leave %.1f KB of %.0f free\n", UI_STATIONS_MAX, after.free_size / 1024.0, after.total_size / 1024.0);
    CHECK(after.free_size > 12 * 1024);  /* For quick settings, a message and the screensaver over it */

    wait(100);
    lv_obj_t * rows = lv_obj_get_child(lv_scr_act(), 0);
    ui_SettingsList_scroll_to(rows, 64 * 10);
    ui_RadioStationsScreen_set(list, UI_STATIONS_MAX, true);  /* The same: nothing moves */
    CHECK(lv_obj_get_child(lv_scr_act(), 0) == rows && lv_obj_get_scroll_y(rows) == 640);
    ui_RadioStationsScreen_set(list, 20, true);
    CHECK(lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), 0)) == 640);
    wait(100);
    TAP_ROW(0);
    CHECK(ui_sim_asked.station == 10);
    open_stations(6, true);
}

/* ---- CalendarScreen ---- */
static void open_calendar(ui_calendar_state_t state)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();
    ui_sim_calendar_reset();
    ui_sim_calendar.state = state;
    ui_open_now(&ui_CalendarScreen);
    wait(100);
}

static void leave_calendar(void)
{
    ui_open_now(&ui_WelcomeScreen);
    wait(100);
    ui_sim_calendar_reset();
}

static void The_calendar_is_watched_and_follows_changes(void)
{
    open_calendar(UI_CALENDAR_LOADING);
    CHECK(ui_sim_calendar_watched && READS("Calendar") && READS("Reading your\ncalendar..."));
    ui_sim_calendar.state = UI_CALENDAR_READY;
    wait(600);
    CHECK(READS("Today") && READS("2:30 PM") && READS("Physics lab") && READS("In 25 minutes") && READS("Do not\nbe late!"));

    /* Nothing is drawn again while nothing changes, also with a name that ends in dots */
    s_sent = 0;
    wait(3000);
    CHECK(s_sent == 0);
    lv_snprintf(ui_sim_calendar.name, sizeof(ui_sim_calendar.name), "A meeting with a name that is much too long for the two "
                "lines there are for it");
    wait(600);
    s_sent = 0;
    wait(3000);
    CHECK(s_sent == 0);
    ui_sim_calendar.minutes = 24;
    wait(600);
    CHECK(READS("In 24 minutes") && s_sent > 0 && s_sent < W * 40);

    /* It begins, and then the next one is there */
    ui_sim_calendar.show = UI_EVENT_NOW;
    ui_sim_calendar.minutes = 90;
    ui_sim_calendar.has_then = true;
    ui_sim_calendar.then = (ui_date_time_t){ 2026, 12, 28, 16, 0 };
    lv_snprintf(ui_sim_calendar.name, sizeof(ui_sim_calendar.name), "Physics lab");
    lv_snprintf(ui_sim_calendar.then_name, sizeof(ui_sim_calendar.then_name), "Tea");
    wait(600);
    CHECK(READS("Now") && READS("2:30 - 4:00") && READS("1 hour 30 min left") && READS("Then 4:00 PM, Tea"));
    CHECK(READS("Shh, it\nhas begun!") && !READS("Today"));

    /* 24 hours */
    ui_sim_calendar.hour_24 = true;
    wait(600);
    CHECK(READS("14:30 - 16:00") && READS("Then 16:00, Tea"));

    ui_sim_calendar.state = UI_CALENDAR_NOT_SET_UP;  /* The link was removed on the upload page */
    wait(600);
    CHECK(READS("Add your\ncalendar from the\nupload page.") && !READS("Physics lab"));
    leave_calendar();
    CHECK(!ui_sim_calendar_watched);
}

static void What_is_said_about_an_event_fits_its_time(void)
{
    static const struct { ui_event_show_t show; uint32_t minutes; int more; const char * when, * words; } EVENT[] = {
        { UI_EVENT_NEXT, 1, 0, "In 1 minute", "Do not\nbe late!" },
        { UI_EVENT_NEXT, 60, 0, "In 1 hour", "Do not\nbe late!" },
        { UI_EVENT_NEXT, 61, 0, "In 1 hour 1 min", "Plenty\nof time!" },
        { UI_EVENT_NEXT, 23 * 60 + 59, 0, "In 23 hours 59 min", "Plenty\nof time!" },
        { UI_EVENT_NOW, 1, 0, "1 minute left", "Shh, it\nhas begun!" },
        { UI_EVENT_WHOLE_DAY, 0, 0, "Nothing else today", "All day\nlong? :O" },
        { UI_EVENT_WHOLE_DAY, 0, 2, "And 2 more all day", "All day\nlong? :O" },
    };
    open_calendar(UI_CALENDAR_READY);
    for(size_t i = 0; i < sizeof(EVENT) / sizeof(EVENT[0]); i++) {
        ui_sim_calendar.show = EVENT[i].show;
        ui_sim_calendar.minutes = EVENT[i].minutes;
        ui_sim_calendar.more_whole_days = EVENT[i].more;
        wait(600);
        CHECK(READS(EVENT[i].when) && READS(EVENT[i].words));
    }

    /* How old it is only matters once it is late */
    ui_sim_calendar.age_minutes = 44;
    wait(600);
    CHECK(!READS("From 44 minutes ago"));
    ui_sim_calendar.late = true;
    wait(600);
    CHECK(READS("From 44 minutes ago") && READS("I got no\nanswer. :("));
    ui_sim_calendar.connected = false;
    ui_sim_calendar.age_minutes = 119;
    wait(600);
    CHECK(READS("From 1 hour ago, no Wi-Fi") && READS("I cannot\nlook. :("));
    leave_calendar();
}

static void The_next_day_with_an_event_is_told(void)
{
    static const struct { int days, weekday, month, day; bool whole_day, hour_24; const char * when; } LATER[] = {
        { 1, 2, 12, 29, false, false, "Tomorrow, 9:00 AM" },
        { 2, 3, 12, 30, true, false, "Wednesday, all day" },
        { 6, 0, 1, 3, false, true, "Sunday, 9:00" },
        { 7, 1, 1, 4, false, false, "Jan 4, 9:00 AM" },  /* Not "Monday", because today is one */
        { 13, 0, 1, 10, true, false, "Jan 10, all day" },
    };
    open_calendar(UI_CALENDAR_READY);
    ui_sim_calendar.show = UI_EVENT_NOTHING_TODAY;
    wait(600);
    CHECK(READS("Calendar") && READS("Nothing left today") && READS("Nor in the next 14 days") && READS("Nap time!\n:D"));
    ui_sim_calendar.has_then = true;
    lv_snprintf(ui_sim_calendar.then_name, sizeof(ui_sim_calendar.then_name), "Dentist");
    for(size_t i = 0; i < sizeof(LATER) / sizeof(LATER[0]); i++) {
        ui_sim_calendar.then_days = LATER[i].days;
        ui_sim_calendar.then_weekday = LATER[i].weekday;
        ui_sim_calendar.then = (ui_date_time_t){ 2026, LATER[i].month, LATER[i].day, 9, 0 };
        ui_sim_calendar.then_whole_day = LATER[i].whole_day;
        ui_sim_calendar.hour_24 = LATER[i].hour_24;
        wait(600);
        CHECK(READS("Next: Dentist") && READS(LATER[i].when));
    }
    leave_calendar();
}

static void A_calendar_without_events_says_what_to_do(void)
{
    open_calendar(UI_CALENDAR_NO_ANSWER);
    CHECK(READS("I got no answer.\nI will try again\nin a minute."));
    open_calendar(UI_CALENDAR_NO_WIFI);
    tap_at(180, 272);
    CHECK(ui_is_open(&ui_WifiListScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_CalendarScreen));
    open_calendar(UI_CALENDAR_BAD_LINK);
    CHECK(READS("That link does not\nwork. Add it again."));
    tap_at(180, 276);
    CHECK(ui_is_open(&ui_UploadScreen));
    open_calendar(UI_CALENDAR_NOT_SET_UP);
    tap_at(180, 276);
    CHECK(ui_is_open(&ui_UploadScreen));

    /* The events come while a finger is on the button, and nothing is pressed */
    open_calendar(UI_CALENDAR_BAD_LINK);
    press(180, 276);
    ui_sim_calendar.state = UI_CALENDAR_READY;
    wait(1000);
    lift();
    CHECK(ui_is_open(&ui_CalendarScreen) && READS("Physics lab"));
    leave_calendar();
}

static bool is_line_shown(lv_obj_t * clock, const char * when, const char * name)
{
    lv_obj_t * line = lv_obj_get_child(clock, -1);
    return lv_obj_get_child_cnt(line) == 2 && strcmp(lv_label_get_text(lv_obj_get_child(line, 0)), when) == 0 &&
           strcmp(lv_label_get_text(lv_obj_get_child(line, 1)), name) == 0;
}

static void The_clock_and_the_screensaver_show_the_next_event(void)
{
    ui_sim_calendar_reset();
    ui_ClockScreen_set_event(&ui_sim_calendar);  /* Closed, so nothing happens */
    clock_shows(15, 42);
    const uint32_t parts = lv_obj_get_child_cnt(lv_scr_act());
    ui_ClockScreen_set_event(&ui_sim_calendar);
    wait(100);  /* A label only knows whether its text fits once it was laid out */
    CHECK(lv_obj_get_child_cnt(lv_scr_act()) == parts + 1 && is_line_shown(lv_scr_act(), "2:30 PM", "Physics lab"));
    s_sent = 0;
    ui_ClockScreen_set_event(&ui_sim_calendar);  /* The same: nothing is drawn */
    wait(100);
    CHECK(s_sent == 0);
    ui_sim_calendar.show = UI_EVENT_NOW;
    ui_ClockScreen_set_event(&ui_sim_calendar);
    CHECK(is_line_shown(lv_scr_act(), "Now", "Physics lab"));
    ui_sim_calendar.show = UI_EVENT_WHOLE_DAY;
    ui_ClockScreen_set_event(&ui_sim_calendar);
    CHECK(is_line_shown(lv_scr_act(), "All day", "Physics lab"));
    ui_sim_calendar.show = UI_EVENT_NOTHING_TODAY;
    ui_ClockScreen_set_event(&ui_sim_calendar);
    CHECK(lv_obj_get_child_cnt(lv_scr_act()) == parts);

    ui_open(&ui_Screensaver);
    lv_obj_t * cover = lv_obj_get_child(lv_layer_top(), 0);
    ui_sim_calendar.show = UI_EVENT_NEXT;
    ui_sim_calendar.hour_24 = true;
    ui_ClockScreen_set_event(&ui_sim_calendar);
    wait(100);
    CHECK(is_line_shown(cover, "14:30", "Physics lab") && is_line_shown(lv_scr_act(), "14:30", "Physics lab"));
    ui_sim_calendar.state = UI_CALENDAR_NO_WIFI;
    ui_ClockScreen_set_event(&ui_sim_calendar);
    CHECK(lv_obj_get_child_cnt(cover) == parts && lv_obj_get_child_cnt(lv_scr_act()) == parts);
    ui_close_screensaver();
    leave_calendar();
}

/* ---- WeatherScreen, and the screens that it leads to ---- */
static void open_weather(ui_weather_state_t state)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();
    ui_sim_weather_reset();
    ui_sim_weather.now.state = state;
    ui_open_now(&ui_WeatherScreen);
    wait(100);
}

static void leave_weather(void)
{
    ui_open_now(&ui_WelcomeScreen);
    wait(100);
    ui_sim_weather_reset();
}

static void The_weather_is_watched_and_follows_changes(void)
{
    open_weather(UI_WEATHER_LOADING);
    CHECK(ui_sim_weather.watched && READS("Weather") && READS("Looking outside..."));
    ui_sim_weather.now.state = UI_WEATHER_READY;
    wait(600);
    CHECK(READS("Vancouver") && READS("9\xC2\xB0") && READS("Light rain") && READS("10 minutes ago"));
    CHECK(READS("Take an\numbrella!") && READS("Weather data by Open-Meteo.com") && !READS("Looking outside..."));

    /* Nothing is drawn again while nothing changes */
    s_sent = 0;
    wait(3000);
    CHECK(s_sent == 0);
    ui_sim_weather.now.age_minutes = 11;
    wait(600);
    CHECK(READS("11 minutes ago") && s_sent > 0 && s_sent < W * 40);

    ui_sim_weather.now.state = UI_WEATHER_NO_WIFI;
    wait(600);
    CHECK(READS("The weather\nneeds Wi-Fi.") && !READS("Light rain"));
    leave_weather();
    CHECK(!ui_sim_weather.watched);
}

static void The_age_of_the_weather_is_told(void)
{
    static const struct { uint32_t minutes; bool late, connected; const char * age, * words; } AGE[] = {
        { 0, false, true, "Just now", "Take an\numbrella!" },
        { 1, false, true, "1 minute ago", "Take an\numbrella!" },
        { 59, true, true, "59 minutes ago", "I got no\nanswer. :(" },
        { 40, false, false, "40 minutes ago", "Take an\numbrella!" },
        { 60, true, false, "From 1 hour ago, no Wi-Fi", "I cannot\nlook. :(" },
        { 23 * 60 + 59, true, false, "From 23 hours ago, no Wi-Fi", "I cannot\nlook. :(" },
    };
    open_weather(UI_WEATHER_READY);
    for(size_t i = 0; i < sizeof(AGE) / sizeof(AGE[0]); i++) {
        ui_sim_weather.now.age_minutes = AGE[i].minutes;
        ui_sim_weather.now.late = AGE[i].late;
        ui_sim_weather.now.connected = AGE[i].connected;
        wait(600);
        CHECK(READS(AGE[i].age) && READS(AGE[i].words));
    }
    leave_weather();
}

static void A_weather_without_an_answer_says_what_to_do(void)
{
    open_weather(UI_WEATHER_NO_ANSWER);
    CHECK(READS("I got no answer.\nI will try again\nin a minute."));
    open_weather(UI_WEATHER_NO_WIFI);
    tap_at(180, 272);
    CHECK(ui_is_open(&ui_WifiListScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WeatherScreen));
    open_weather(UI_WEATHER_NO_PLACE);
    CHECK(READS("I cannot find\nout where\nwe are."));
    tap_at(180, 276);
    CHECK(ui_is_open(&ui_WeatherPlaceScreen));

    /* The weather comes while a finger is on the button, and nothing is pressed */
    open_weather(UI_WEATHER_NO_PLACE);
    press(180, 276);
    ui_sim_weather.now.state = UI_WEATHER_READY;
    wait(1000);
    lift();
    CHECK(ui_is_open(&ui_WeatherScreen) && READS("Light rain"));
    leave_weather();
}

static void The_place_leads_to_the_weather_settings(void)
{
    open_weather(UI_WEATHER_READY);
    tap_at(180, 38);
    CHECK(ui_is_open(&ui_WeatherSettingsScreen));
    tap_at(180, ROW_Y(1));
    CHECK(ui_sim_weather.fahrenheit);
    tap_at(180, ROW_Y(1));
    CHECK(!ui_sim_weather.fahrenheit);
    s_sent = 0;
    wait(1500);
    CHECK(s_sent == 0);
    lv_snprintf(ui_sim_weather.place.found, sizeof(ui_sim_weather.place.found), "Oslo");
    wait(600);
    CHECK(s_sent > 0);  /* The row shows it */
    tap_at(180, ROW_Y(0));
    CHECK(ui_is_open(&ui_WeatherPlaceScreen));
    swipe(80, 330, 280, 330);
    CHECK(ui_is_open(&ui_WeatherSettingsScreen));
    leave_weather();
}

static void A_city_is_typed_and_chosen(void)
{
    open_weather(UI_WEATHER_READY);
    tap_at(180, 38);
    tap_at(180, ROW_Y(0));
    tap_at(180, ROW_Y(1));  /* Choose a city */
    CHECK(ui_is_open(&ui_KeyboardScreen));
    type("  ");
    TAP_RETURN();
    wait(500);
    CHECK(ui_sim_weather.searches == 0 && ui_is_open(&ui_WeatherPlaceScreen));

    tap_at(180, ROW_Y(1));
    type("Vancouver");
    TAP_RETURN();
    wait(600);
    CHECK(ui_sim_weather.searches == 1 && strcmp(ui_sim_weather.name, "Vancouver") == 0);
    CHECK(ui_is_open(&ui_WeatherCityScreen) && READS("Looking for\nthat city..."));
    ui_sim_weather.search = UI_CITIES_NONE;
    wait(600);
    CHECK(READS("I do not know\na city with\nthat name."));

    tap_at(180, 276);  /* Try again, from here */
    CHECK(ui_is_open(&ui_KeyboardScreen));
    type("van");
    TAP_RETURN();
    wait(600);
    CHECK(ui_sim_weather.searches == 2 && ui_is_open(&ui_WeatherCityScreen) && READS("Looking for\nthat city..."));
    ui_sim_weather.search = UI_CITIES_FOUND;
    wait(600);
    CHECK(READS("Which one?"));
    tap_at(180, ROW_Y(1));
    CHECK(ui_sim_weather.chosen == 1 && !ui_sim_weather.place.automatic && ui_is_open(&ui_WeatherScreen));

    /* Going back does not lead through the steps again */
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WelcomeScreen) || ui_is_open(&ui_WeatherScreen));
    CHECK(!ui_is_open(&ui_WeatherCityScreen) && !ui_is_open(&ui_WeatherPlaceScreen));

    /* Back to automatic: the row of the chosen city goes away, and the last one takes its place */
    ui_open_now(&ui_WeatherPlaceScreen);
    tap_at(180, ROW_Y(1));
    CHECK(!ui_is_open(&ui_KeyboardScreen) && !ui_sim_weather.place.automatic);
    tap_at(180, ROW_Y(0));
    CHECK(ui_sim_weather.place.automatic);
    tap_at(180, ROW_Y(1));
    CHECK(ui_is_open(&ui_KeyboardScreen));
    leave_weather();
}

static void Cities_that_are_gone_are_not_chosen(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_sim_weather_reset();
    ui_open_now(&ui_WeatherCityScreen);
    wait(100);
    ui_sim_weather.count = 1;
    tap_at(180, ROW_Y(2));
    CHECK(ui_sim_weather.chosen == -1 && ui_is_open(&ui_WeatherCityScreen));
    leave_weather();
}

/* ---- CoverFlowScreen ---- */
#define FLOW()         lv_obj_get_child(lv_scr_act(), 0)
#define MIDDLE_COVER() lv_obj_get_child(FLOW(), -1)  /* It lies on top */
#define COVER_BAR()    lv_obj_get_child(lv_scr_act(), 3)
#define SONG_TEXT()    lv_label_get_text(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 4), 0))
#define ALBUM_TEXT()   lv_label_get_text(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 5), 0))
#define ALBUM_IS(name) (strcmp(ALBUM_TEXT(), name) == 0)

/* The middle cover is in its place, large */
static bool cover_at_rest(void)
{
    lv_obj_update_layout(lv_scr_act());
    return lv_obj_get_x(MIDDLE_COVER()) == 125 && lv_obj_get_y(MIDDLE_COVER()) == 47 &&
           lv_obj_get_width(MIDDLE_COVER()) == 105;
}

static void open_covers(int count, int playing)
{
    s_finger.state = LV_INDEV_STATE_RELEASED;
    ui_open_now(&ui_WelcomeScreen);
    ui_sim_albums = (ui_sim_albums_t){ .count = count, .playing = playing, .played = -1 };
    ui_open_now(&ui_CoverFlowScreen);
    wait(100);
}

static void lift_and_settle(void)
{
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(1000);
}

/* Covers are only kept for the albums around this one, and large ones for those beside it */
static bool only_nearby_covers_are_held(int middle)
{
    int small = 0, large = 0;
    for(int slot = 0; slot < 8; slot++) {
        const int beside = ui_sim_albums.held[slot][0] - 1, near = ui_sim_albums.held[slot][1] - 1;
        if(beside >= 0) {
            small++;
            if(LV_ABS(beside - middle) > 4) return false;
        }
        if(near >= 0) {
            large++;
            if(LV_ABS(near - middle) > 1) return false;
        }
    }
    return small >= 1 && small <= 8 && large >= 1 && large <= 3;
}

static void Covers_follow_the_finger_and_snap_with_the_title(void)
{
    open_covers(13, 2);
    CHECK(ALBUM_IS("Kingdom of fear") && cover_at_rest());

    drag_to(250, 180);
    drag_to(230, 180);  /* Far enough to be a drag. From here the covers stay under the finger */
    drag_to(214, 180);
    lv_obj_update_layout(lv_scr_act());
    CHECK(LV_ABS(lv_obj_get_x(MIDDLE_COVER()) - (125 - 16)) <= 1);
    CHECK(ALBUM_IS("Kingdom of fear"));
    drag_to(182, 180);  /* Three quarters of the way to the next album */
    CHECK(ALBUM_IS("Album 3"));
    wait(400);          /* Held still, so letting go only snaps */
    lift_and_settle();
    CHECK(ALBUM_IS("Album 3") && cover_at_rest() && ui_sim_albums.played == -1);
}

static void Covers_go_on_after_a_flick_and_stop_at_the_ends(void)
{
    open_covers(13, 2);
    swipe_without_waiting(280, 180, 120, 180);
    wait(1500);
    CHECK(cover_at_rest() && !ALBUM_IS("Kingdom of fear") && !ALBUM_IS("Album 3") && !ALBUM_IS("Album 4"));
    for(int i = 0; i < 8; i++) swipe(60, 180, 340, 180);
    CHECK(ui_is_open(&ui_CoverFlowScreen));  /* A swipe to the right over the covers is not back */
    CHECK(ALBUM_IS("Album 0") && cover_at_rest());
    for(int i = 0; i < 8; i++) swipe(340, 180, 20, 180);
    CHECK(ALBUM_IS("Album 12") && cover_at_rest());
    swipe(60, 65, 320, 65);  /* Above the covers it is */
    CHECK(ui_is_open(&ui_WelcomeScreen));
}

static void Only_a_tap_on_the_middle_cover_plays_its_album(void)
{
    open_covers(13, 2);
    tap_at(70, 180);   /* A cover beside it */
    tap_at(180, 96);   /* The title */
    tap_at(280, 300);
    CHECK(ui_sim_albums.played == -1 && ALBUM_IS("Kingdom of fear"));
    tap_at(180, 180);
    CHECK(ui_sim_albums.played == 2);

    ui_sim_albums.played = -1;
    swipe_without_waiting(280, 180, 120, 180);
    press(180, 180);   /* Touching covers that move stops them */
    lift_and_settle();
    CHECK(ui_sim_albums.played == -1 && cover_at_rest());
}

static void The_bar_shows_the_place_and_can_be_dragged(void)
{
    open_covers(13, 2);
    drag_to(86, 258);
    drag_to(330, 258);
    CHECK(ALBUM_IS("Album 12"));
    CHECK(only_nearby_covers_are_held(12));
    drag_to(174, 258);  /* The middle of its travel */
    CHECK(ALBUM_IS("Album 6"));
    CHECK(only_nearby_covers_are_held(6));
    drag_to(10, 258);
    CHECK(ALBUM_IS("Album 0"));
    drag_to(108, 258);  /* Between albums 3 and 4 */
    lift_and_settle();
    CHECK(cover_at_rest() && ALBUM_IS("Album 3"));
    CHECK(ui_is_open(&ui_CoverFlowScreen) && ui_sim_albums.played == -1);
}

static void Covers_load_as_their_albums_come_near(void)
{
    open_covers(100, 50);
    CHECK(only_nearby_covers_are_held(50));
    ui_sim_albums.loading = true;
    drag_to(174, 258);
    lift_and_settle();
    lv_color_t placeholder = s_shown[135][130];  /* In the middle cover */
    CHECK(placeholder.full == ui_colors.accent_soft.full);
    ui_sim_albums.loading = false;
    ui_CoverFlowScreen_update_covers();
    wait(100);
    CHECK(s_shown[135][130].full != ui_colors.accent_soft.full);
    ui_back();
    wait(500);
    for(int slot = 0; slot < 8; slot++) CHECK(ui_sim_albums.held[slot][0] == 0 && ui_sim_albums.held[slot][1] == 0);
}

static void The_cover_flow_comes_back_to_the_album_it_showed(void)
{
    open_covers(13, -1);
    drag_to(86, 258);
    drag_to(174, 258);
    lift_and_settle();
    CHECK(ALBUM_IS("Album 6"));
    ui_back();
    wait(500);
    ui_open(&ui_CoverFlowScreen);
    wait(500);
    CHECK(ALBUM_IS("Album 6"));
    ui_back();
    wait(500);
    ui_sim_albums.playing = 9;  /* But the album that plays comes first */
    ui_open(&ui_CoverFlowScreen);
    wait(500);
    CHECK(ALBUM_IS("Album 9"));
}

static void The_titles_and_covers_follow_the_library(void)
{
    open_covers(0, -1);
    CHECK(ALBUM_IS("No albums") && lv_obj_has_flag(COVER_BAR(), LV_OBJ_FLAG_HIDDEN));
    tap_at(180, 180);
    swipe(280, 180, 80, 180);
    CHECK(ui_sim_albums.played == -1);
    ui_CoverFlowScreen_update_albums(true);
    CHECK(ALBUM_IS("Looking for music..."));
    ui_sim_albums.count = 13;
    ui_sim_albums.playing = 2;
    ui_CoverFlowScreen_update_albums(true);
    wait(50);
    CHECK(ALBUM_IS("Kingdom of fear") && cover_at_rest() && !lv_obj_has_flag(COVER_BAR(), LV_OBJ_FLAG_HIDDEN));

    /* An album is found that comes before this one, which stays in the middle, now in the next place */
    ui_sim_albums.count = 14;
    ui_sim_albums.first_id = (uint32_t)-1;
    ui_sim_albums.playing = -1;
    ui_CoverFlowScreen_update_albums(false);
    wait(50);
    CHECK(ALBUM_IS("Album 3") && cover_at_rest());

    /* The same while a finger drags: the covers stay where they are */
    drag_to(250, 180);
    drag_to(230, 180);
    drag_to(214, 180);
    lv_obj_update_layout(lv_scr_act());
    const lv_coord_t x = lv_obj_get_x(MIDDLE_COVER());
    ui_sim_albums.count = 15;
    ui_sim_albums.first_id = (uint32_t)-2;
    ui_CoverFlowScreen_update_albums(false);
    drag_to(214, 180);
    lv_obj_update_layout(lv_scr_act());
    CHECK(lv_obj_get_x(MIDDLE_COVER()) == x && ALBUM_IS("Album 4"));
    drag_to(150, 180);
    CHECK(ALBUM_IS("Album 5"));
    wait(400);
    lift_and_settle();
    CHECK(cover_at_rest() && ALBUM_IS("Album 5"));

    ui_sim_albums.song = "Another song";
    ui_CoverFlowScreen_update_song();
    CHECK(strcmp(SONG_TEXT(), "Another song") == 0);
    ui_sim_albums.count = 2;  /* A card with less on it */
    ui_sim_albums.first_id = 100;
    ui_CoverFlowScreen_update_albums(false);
    wait(50);
    CHECK(ALBUM_IS("Album 1") && cover_at_rest());
}

static void A_message_during_a_drag_leaves_a_cover_in_the_middle(void)
{
    open_covers(13, 2);
    drag_to(250, 180);
    drag_to(230, 180);
    drag_to(200, 180);
    open_message(&ERROR_MESSAGE);
    lift_and_settle();
    ui_MessageDialog_close();
    wait(100);
    CHECK(cover_at_rest() && ui_sim_albums.played == -1);
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- WifiListScreen ---- */
/* name, level, secured, supported, saved, connected, in_range */
static const ui_wifi_network_t NETWORKS[] = {
    {"Saved",      3, true,  true,  true,  true,  true},
    {"Cafe",       2, false, true,  false, false, true},
    {"Locked",     2, true,  true,  false, false, true},
    {"Enterprise", 1, true,  false, false, false, true},
    {"Old open",   0, false, true,  true,  false, false},
};
#define NETWORK_COUNT 5

static void open_wifi_list(const ui_wifi_network_t * networks, int count)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_WifiStatusScreen_set(UI_WIFI_CONNECTING, "Home Wi-Fi");  /* What a join shows. Here nothing reports one */
    ui_open_now(&ui_WifiListScreen);
    ui_WifiListScreen_set(networks, count, false);
    wait(100);
}

/* NULL if no row shows it */
static lv_obj_t * network_row(const char * name)
{
    lv_obj_t * list = lv_obj_get_child(lv_scr_act(), 0);
    for(uint32_t i = 3; i < lv_obj_get_child_cnt(list); i++) {  /* After the title, the mascot's place and "Use phone" */
        lv_obj_t * row = lv_obj_get_child(list, (int32_t)i);
        const ui_wifi_network_t * network = lv_obj_get_user_data(row);
        if(network && strcmp(network->name, name) == 0) return row;
    }
    return NULL;
}

static int network_rows(void)
{
    return (int)lv_obj_get_child_cnt(lv_obj_get_child(lv_scr_act(), 0)) - 3;  /* Also after "Use phone" */
}

/* At this point of the row, from its top left corner */
static void tap_network(const char * name, int x, int y)
{
    lv_obj_t * row = network_row(name);
    CHECK(row != NULL);
    if(!row) return;
    lv_area_t area;
    lv_obj_get_coords(row, &area);
    TAP(area.x1 + x, area.y1 + y);
}

static enum { WIFI_SCANNING, WIFI_LIST, WIFI_EMPTY } wifi_view(void)
{
    lv_obj_t * first = lv_obj_get_child(lv_scr_act(), 0);
    if(!lv_obj_check_type(first, &lv_label_class)) return WIFI_LIST;
    /* The second is the signal with its three parts, or the mascot */
    return lv_obj_get_child_cnt(lv_obj_get_child(lv_scr_act(), 1)) == 3 ? WIFI_SCANNING : WIFI_EMPTY;
}

static void Wifi_list_scans_and_shows_what_it_found(void)
{
    ui_sim_wifi.scans = 0;
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_WifiListScreen);
    wait(100);
    CHECK(ui_sim_wifi.scans == 1 && wifi_view() == WIFI_SCANNING);
    ui_WifiListScreen_set(&NETWORKS[4], 1, true);  /* A saved one, before the first scan is done */
    CHECK(wifi_view() == WIFI_SCANNING);
    ui_WifiListScreen_set(NULL, 0, false);
    CHECK(wifi_view() == WIFI_EMPTY);
    ui_WifiListScreen_set(NULL, 0, true);  /* Looking again by itself */
    CHECK(wifi_view() == WIFI_EMPTY);

    wait(50);  /* Or the button that was just made has no layout yet */
    TAP(180, 276);  /* Scan again */
    CHECK(ui_sim_wifi.scans == 2 && wifi_view() == WIFI_SCANNING);
    ui_WifiListScreen_set(NULL, 0, false);
    CHECK(wifi_view() == WIFI_EMPTY);
    wait(9000);
    CHECK(ui_sim_wifi.scans == 2);
    wait(2000);
    CHECK(ui_sim_wifi.scans == 3);
    wait(10000);
    CHECK(ui_sim_wifi.scans == 4);

    ui_WifiListScreen_set(&NETWORKS[4], 1, false);  /* Out of range, so that it can be forgotten */
    CHECK(wifi_view() == WIFI_LIST && network_row("Old open"));
    ui_open_now(&ui_WelcomeScreen);
    wait(20000);
    CHECK(ui_sim_wifi.scans == 4);
}

static void Wifi_list_joins_what_is_tapped(void)
{
    memset(&ui_sim_wifi, 0, sizeof(ui_sim_wifi));
    ui_sim_wifi_retries = 0;

    open_wifi_list(NETWORKS, NETWORK_COUNT);
    tap_network("Saved", 100, 28);
    CHECK(ui_sim_wifi.saved_joins == 1 && ui_sim_wifi.joins == 0 && strcmp(ui_sim_wifi.name, "Saved") == 0);
    CHECK(ui_is_open(&ui_WifiStatusScreen));

    open_wifi_list(NETWORKS, NETWORK_COUNT);
    tap_network("Cafe", 100, 28);
    CHECK(ui_sim_wifi.joins == 1 && strcmp(ui_sim_wifi.name, "Cafe") == 0 && ui_sim_wifi.password[0] == '\0');
    CHECK(ui_is_open(&ui_WifiStatusScreen) && !ui_has_overlay());

    open_wifi_list(NETWORKS, NETWORK_COUNT);
    tap_network("Enterprise", 100, 28);
    CHECK(ui_sim_wifi.joins == 1 && ui_sim_wifi.saved_joins == 1 && !ui_has_overlay());

    ui_sim_wifi_forgotten = true;  /* Since the list was made */
    tap_network("Saved", 100, 28);
    CHECK(ui_is_open(&ui_WifiListScreen));
    ui_sim_wifi_forgotten = false;

    open_wifi_list(NETWORKS, NETWORK_COUNT);
    tap_network("Locked", 100, 28);
    CHECK(ui_is_open(&ui_KeyboardScreen) && ui_sim_wifi.joins == 1);
    TAP_CANCEL();
    wait(500);
    CHECK(ui_is_open(&ui_WifiListScreen) && !ui_has_overlay() && ui_sim_wifi.joins == 1);

    tap_network("Locked", 100, 28);
    TAP_RETURN();  /* Nothing typed */
    CHECK(ui_is_open(&ui_WifiListScreen) && !ui_has_overlay() && ui_sim_wifi.joins == 1);

    tap_network("Locked", 100, 28);
    type("wrong pass");
    TAP_RETURN();
    CHECK(ui_sim_wifi.joins == 2 && strcmp(ui_sim_wifi.name, "Locked") == 0);
    CHECK(strcmp(ui_sim_wifi.password, "wrong pass") == 0);
    CHECK(ui_is_open(&ui_WifiStatusScreen) && !ui_has_overlay());

    /* A wrong password comes back to the keyboard, with the text still there */
    ui_WifiStatusScreen_set(UI_WIFI_WRONG_PASSWORD, "Locked");
    memset(ui_sim_wifi.password, 0, sizeof(ui_sim_wifi.password));
    wait(100);
    TAP(247, 276);  /* Retry */
    CHECK(ui_is_open(&ui_KeyboardScreen) && ui_is_open(&ui_WifiStatusScreen) && ui_sim_wifi_retries == 0);
    type("2");
    TAP_RETURN();
    CHECK(ui_sim_wifi.joins == 3 && strcmp(ui_sim_wifi.password, "wrong pass2") == 0);
    CHECK(ui_is_open(&ui_WifiStatusScreen) && !ui_has_overlay());

    /* Cancelling that keyboard leaves the failure, and Cancel there goes back to the list, which forgets the text */
    ui_WifiStatusScreen_set(UI_WIFI_WRONG_PASSWORD, "Locked");
    wait(100);
    TAP(247, 276);
    TAP_CANCEL();
    wait(500);
    CHECK(ui_is_open(&ui_WifiStatusScreen) && !ui_has_overlay() && ui_sim_wifi.joins == 3);
    wait(600);
    TAP(113, 276);
    CHECK(ui_is_open(&ui_WifiListScreen));
    ui_WifiListScreen_set(NETWORKS, NETWORK_COUNT, false);
    wait(100);
    tap_network("Locked", 100, 28);
    TAP_RETURN();
    CHECK(ui_sim_wifi.joins == 3);

    /* A saved network whose password changed has no text to start with */
    ui_WifiStatusScreen_set(UI_WIFI_WRONG_PASSWORD, "Saved");
    ui_open_now(&ui_WifiStatusScreen);
    wait(100);
    TAP(247, 276);
    TAP_RETURN();
    CHECK(ui_sim_wifi.joins == 3 && ui_sim_wifi_retries == 0);
}

static void Wifi_bin_forgets_a_saved_network(void)
{
    memset(&ui_sim_wifi, 0, sizeof(ui_sim_wifi));
    open_wifi_list(NETWORKS, NETWORK_COUNT);

    /* The last 56 x 56 of the row */
    static const lv_point_t CORNERS[] = {{218, 2}, {268, 2}, {218, 53}, {268, 53}, {244, 28}};
    for(int i = 0; i < 5; i++) tap_network("Saved", CORNERS[i].x, CORNERS[i].y);
    CHECK(ui_sim_wifi.forgets == 5 && ui_sim_wifi.forgets_password && strcmp(ui_sim_wifi.name, "Saved") == 0);
    CHECK(ui_sim_wifi.saved_joins == 0 && ui_is_open(&ui_WifiListScreen));

    tap_network("Saved", 210, 28);  /* Beside it */
    CHECK(ui_sim_wifi.forgets == 5 && ui_sim_wifi.saved_joins == 1);

    open_wifi_list(&NETWORKS[4], 1);
    tap_network("Old open", 244, 28);
    CHECK(ui_sim_wifi.forgets == 6 && !ui_sim_wifi.forgets_password);

    /* Only saved networks have one */
    open_wifi_list(NETWORKS, NETWORK_COUNT);
    tap_network("Cafe", 244, 28);
    CHECK(ui_sim_wifi.forgets == 6 && ui_sim_wifi.joins == 1);

    /* The row gets and loses its bin as the network is saved and forgotten */
    ui_wifi_network_t cafe = NETWORKS[1];
    open_wifi_list(&cafe, 1);
    CHECK(lv_obj_get_child_cnt(network_row("Cafe")) == 0);
    cafe.saved = true;
    wait(1100);
    ui_WifiListScreen_set(&cafe, 1, false);
    CHECK(lv_obj_get_child_cnt(network_row("Cafe")) == 1);
    cafe.saved = false;
    ui_WifiListScreen_set(&cafe, 1, false);
    CHECK(lv_obj_get_child_cnt(network_row("Cafe")) == 0);
}

/* 12 networks, called first and a number */
static void many_networks(ui_wifi_network_t * networks, int count, const char * first)
{
    for(int i = 0; i < count; i++) {
        networks[i] = (ui_wifi_network_t){.level = 2, .secured = true, .supported = true, .in_range = true};
        lv_snprintf(networks[i].name, sizeof(networks[i].name), "%s %d", first, i);
    }
}

static void Wifi_list_refreshes_without_jumping(void)
{
    ui_wifi_network_t before[12], after[12];
    many_networks(before, 12, "Old");
    many_networks(after, 12, "New");
    open_wifi_list(before, 12);
    lv_obj_t * list = lv_obj_get_child(lv_scr_act(), 0);

    swipe(180, 260, 180, 130);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(list);
    CHECK(scrolled > 0 && scrolled % 64 == 0);  /* At a whole row */

    /* A finger that rests beside the rows */
    wait(2000);
    press(20, 180);
    ui_WifiListScreen_set(after, 12, false);
    wait(3000);
    CHECK(network_row("Old 0") && !network_row("New 0") && lv_obj_get_scroll_y(list) == scrolled);
    lift();
    CHECK(network_row("Old 0"));  /* Not at once */
    wait(1000);
    CHECK(network_row("New 0") && !network_row("Old 0") && lv_obj_get_scroll_y(list) == scrolled);

    /* A finger that drags the list */
    wait(2000);
    press(20, 250);
    s_finger.point.y = 190;
    wait(100);
    const lv_coord_t dragged = lv_obj_get_scroll_y(list);
    CHECK(dragged > scrolled);
    ui_WifiListScreen_set(before, 12, false);
    wait(2000);
    CHECK(network_row("New 0") && lv_obj_get_scroll_y(list) == dragged);
    lift();
    wait(1500);
    CHECK(network_row("Old 0") && lv_obj_get_scroll_y(list) % 64 == 0);

    /* The same list again, and a shorter one, which cannot stay scrolled that far */
    wait(2000);
    const lv_coord_t rested = lv_obj_get_scroll_y(list);
    ui_WifiListScreen_set(before, 12, false);
    CHECK(lv_obj_get_scroll_y(list) == rested && network_rows() == 12);
    ui_WifiListScreen_set(before, 3, false);
    CHECK(network_rows() == 3 && lv_obj_get_scroll_y(list) == 0);
    ui_WifiListScreen_set(before, 12, false);
    CHECK(network_rows() == 12 && lv_obj_get_scroll_y(list) == 0);
}

/* What appears under a finger that is down would take its tap */
static void Wifi_list_views_do_not_change_under_a_finger(void)
{
    ui_wifi_network_t open[6];
    many_networks(open, 6, "Open");
    for(int i = 0; i < 6; i++) open[i].secured = false;

    open_wifi_list(open, 0);
    CHECK(wifi_view() == WIFI_EMPTY);
    memset(&ui_sim_wifi, 0, sizeof(ui_sim_wifi));
    press(180, 276);  /* "Scan again", and where the fourth row of a list is */
    ui_WifiListScreen_set(open, 6, false);
    wait(2000);
    CHECK(wifi_view() == WIFI_EMPTY);
    lift();
    CHECK(wifi_view() == WIFI_LIST && ui_sim_wifi.scans == 1);  /* The button got its tap, then the list came */
    CHECK(ui_sim_wifi.joins == 0 && ui_is_open(&ui_WifiListScreen) && !ui_has_overlay());

    /* While scanning there is nothing to press, but the finger may rest until after the change */
    for(int count = 0; count <= 6; count += 6) {
        ui_open_now(&ui_WelcomeScreen);
        ui_open_now(&ui_WifiListScreen);
        wait(100);
        memset(&ui_sim_wifi, 0, sizeof(ui_sim_wifi));
        press(180, 276);
        ui_WifiListScreen_set(open, count, false);
        wait(2000);
        CHECK(wifi_view() == WIFI_SCANNING);
        lift();
        CHECK(wifi_view() == (count ? WIFI_LIST : WIFI_EMPTY));
        CHECK(ui_sim_wifi.joins == 0 && ui_is_open(&ui_WifiListScreen) && !ui_has_overlay());
    }
}

static void Wifi_list_comes_back_to_the_same_place(void)
{
    ui_wifi_network_t networks[12];
    many_networks(networks, 12, "Net");
    for(int i = 0; i < 12; i++) networks[i].saved = i == 6;
    open_wifi_list(networks, 12);
    swipe(180, 280, 180, 100);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), 0));
    CHECK(scrolled > 0);
    tap_network("Net 6", 100, 28);
    CHECK(ui_is_open(&ui_WifiStatusScreen));
    wait(600);
    TAP(180, 276);  /* Cancel */
    CHECK(ui_is_open(&ui_WifiListScreen));
    ui_WifiListScreen_set(networks, 12, false);
    wait(100);
    CHECK(lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), 0)) == scrolled);

    open_wifi_list(networks, 12);  /* Opened anew, it starts at the top */
    CHECK(lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), 0)) == 0);
}

static void Wifi_list_keeps_the_saved_networks_when_there_are_too_many(void)
{
    ui_wifi_network_t networks[40];
    many_networks(networks, 40, "Net");
    for(int i = 32; i < 40; i++) {
        networks[i].saved = true;
        networks[i].in_range = false;
    }
    open_wifi_list(networks, 40);
    CHECK(network_rows() == 20);
    CHECK(network_row("Net 0") && network_row("Net 11") && !network_row("Net 12"));
    for(int i = 32; i < 40; i++) CHECK(network_row(networks[i].name) != NULL);

    /* The most the heap holds */
    ui_WifiStatusScreen_ask_password("Net 0");
    ui_MessageDialog_open(&(ui_message_t){ .title = "Forget network?", .text = "I will forget the password of Net 0.",
                                           .button = "Forget", .cancel = "Cancel" });
    wait(500);
    CHECK(ui_is_open(&ui_KeyboardScreen) && ui_is_open(&ui_MessageDialog));
    ui_MessageDialog_close();
    ui_back();
    wait(500);
}

static void Wifi_list_opens_from_quick_settings_and_settings(void)
{
    ui_open_now(&ui_WelcomeScreen);
    SWIPE_DOWN();
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    TAP(180, 311);
    CHECK(ui_is_open(&ui_WifiListScreen) && !ui_has_overlay());
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WelcomeScreen));

    ui_open_now(&ui_SettingsScreen);
    wait(100);
    TAP(180, 84);  /* The first row */
    CHECK(ui_is_open(&ui_WifiListScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_SettingsScreen));

    /* Over the list itself it only closes quick settings */
    open_wifi_list(NETWORKS, NETWORK_COUNT);
    SWIPE_DOWN();
    TAP(180, 311);
    CHECK(ui_is_open(&ui_WifiListScreen) && !ui_has_overlay() && network_row("Cafe"));
}

/* ---- Bluetooth headphones ----
 * address, name, paired, connecting, connected, battery */
static const ui_headphones_t KNOWN[] = {
    {{1}, "Sony",  true, false, true,  80},
    {{2}, "Pixel", true, false, false, -1},
    {{3}, "Bose",  true, false, false, -1},
    {{4}, "JBL",   true, false, false, -1},
    {{5}, "Beats", true, false, false, -1},
};
static const ui_headphones_t FOUND[] = {
    {{6}, "New",   false, false, false, -1},
    {{7}, "Other", false, false, false, -1},
};

static void open_bluetooth(ui_bluetooth_t state, int count)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_BluetoothDevicesScreen);
    ui_BluetoothDevicesScreen_set(state, KNOWN, count);
    wait(100);
    memset(&ui_sim_bluetooth, 0, sizeof(ui_sim_bluetooth));
}

/* From the list, as a user does. It has asked for one scan then */
static void open_add(void)
{
    open_bluetooth(UI_BLUETOOTH_ON, 0);
    TAP(180, 148);  /* Below the switch */
    wait(500);
    CHECK(ui_is_open(&ui_BluetoothAddScreen) && ui_sim_bluetooth.scans == 1);
}

/* The rows of the list that is open, with the switch and the last one */
static int bluetooth_rows(void)
{
    return (int)lv_obj_get_child_cnt(lv_obj_get_child(lv_scr_act(), 0)) - 2;  /* After the title and the mascot's place */
}

static void Bluetooth_is_only_there_with_a_chip(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_SettingsScreen_set_bluetooth(false);
    ui_open_now(&ui_SettingsScreen);
    wait(100);
    TAP(180, 148);  /* The second row */
    CHECK(ui_is_open(&ui_DisplaySettingsScreen));
    SWIPE_RIGHT();
    ui_SettingsScreen_set_bluetooth(true);  /* The chip answers while the list is open */
    wait(100);
    TAP(180, 148);
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_SettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_SettingsScreen);  /* And it is known when it opens */
    wait(100);
    TAP(180, 148);
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen));
    ui_SettingsScreen_set_bluetooth(false);

    ui_open_now(&ui_WelcomeScreen);
    ui_QuickSettingsScreen_set_bluetooth(UI_QUICK_BLUETOOTH_NONE);
    SWIPE_DOWN();
    TAP(152, 322);
    CHECK(!ui_is_open(&ui_BluetoothDevicesScreen));
    TAP(180, 311);
    CHECK(ui_is_open(&ui_WifiListScreen));

    static const ui_quick_bluetooth_t STATES[] = {
        UI_QUICK_BLUETOOTH_OFF, UI_QUICK_BLUETOOTH_ON, UI_QUICK_BLUETOOTH_CONNECTING, UI_QUICK_BLUETOOTH_CONNECTED,
        UI_QUICK_BLUETOOTH_FAILED,
    };
    for(int i = 0; i < 5; i++) {
        ui_open_now(&ui_WelcomeScreen);
        ui_QuickSettingsScreen_set_bluetooth(STATES[i]);
        SWIPE_DOWN();
        TAP(152, 322);
        CHECK(ui_is_open(&ui_BluetoothDevicesScreen) && !ui_has_overlay());
        SWIPE_DOWN();
        TAP(208, 322);
        CHECK(ui_is_open(&ui_WifiListScreen) && !ui_has_overlay());
    }
    ui_QuickSettingsScreen_set_bluetooth(UI_QUICK_BLUETOOTH_NONE);
}

/* The widgets are moved while it is open, so every change must leave nothing of the state before */
static void Quick_settings_change_with_bluetooth_as_if_opened_anew(void)
{
    static lv_color_t fresh[H][W];
    static const ui_quick_bluetooth_t STATES[] = {
        UI_QUICK_BLUETOOTH_NONE, UI_QUICK_BLUETOOTH_OFF, UI_QUICK_BLUETOOTH_CONNECTED, UI_QUICK_BLUETOOTH_FAILED,
    };
    for(int from = 0; from < 4; from++) {
        for(int to = 0; to < 4; to++) {
            ui_open_now(&ui_WelcomeScreen);
            ui_QuickSettingsScreen_set_bluetooth(STATES[to]);
            ui_open_now(&ui_QuickSettingsScreen);
            wait(300);
            memcpy(fresh, s_shown, sizeof(fresh));
            ui_open_now(&ui_WelcomeScreen);
            ui_QuickSettingsScreen_set_bluetooth(STATES[from]);
            ui_open_now(&ui_QuickSettingsScreen);
            wait(300);
            ui_QuickSettingsScreen_set_bluetooth(UI_QUICK_BLUETOOTH_CONNECTING);
            wait(1000);
            ui_QuickSettingsScreen_set_bluetooth(STATES[to]);
            wait(300);
            CHECK(memcmp(fresh, s_shown, sizeof(fresh)) == 0);
        }
    }
    ui_QuickSettingsScreen_set_bluetooth(UI_QUICK_BLUETOOTH_CONNECTED);  /* The controls work where they are now */
    ui_sim_asked = (ui_sim_asked_t){ -1, -1, -1 };
    swipe(120, 170, 120, 83);
    swipe(240, 83, 240, 288);
    swipe(120, 273, 120, 273);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    CHECK(ui_sim_asked.volume > 90 && ui_sim_asked.brightness == 5 && ui_sim_asked.muted == 1);
    ui_QuickSettingsScreen_set_bluetooth(UI_QUICK_BLUETOOTH_NONE);
    ui_open_now(&ui_WelcomeScreen);
}

static void The_bluetooth_switch_turns_it_on_and_off(void)
{
    open_bluetooth(UI_BLUETOOTH_OFF, 0);
    CHECK(READS("Turn it on to use\nwireless headphones."));
    TAP(268, 84);
    CHECK(ui_sim_bluetooth.turns == 1 && ui_sim_bluetooth.on);
    CHECK(READS("Turn it on to use\nwireless headphones."));  /* Until the chip is on its way */
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_STARTING, NULL, 0);
    wait(150);
    CHECK(READS("Starting..."));
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_ON, KNOWN, 2);
    wait(150);
    CHECK(!READS("Starting...") && READS("Add headphones") && bluetooth_rows() == 4);
    TAP(100, 84);
    CHECK(ui_sim_bluetooth.turns == 2 && !ui_sim_bluetooth.on);
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_OFF, NULL, 0);
    wait(150);  /* At once, without waiting for the list to be left alone */
    CHECK(READS("Turn it on to use\nwireless headphones."));

    static const struct { ui_bluetooth_t state; const char * text; } BAD[] = {
        {UI_BLUETOOTH_BROKEN, "The Bluetooth chip\ndoes not answer."},
        {UI_BLUETOOTH_OTHER_FIRMWARE, "The Bluetooth chip\nneeds new firmware."},
        {UI_BLUETOOTH_STARTING, "Starting..."},
    };
    for(int i = 0; i < 3; i++) {
        open_bluetooth(BAD[i].state, 0);
        CHECK(READS(BAD[i].text));
        TAP(268, 84);  /* It can be turned off all the same */
        CHECK(ui_sim_bluetooth.turns == 1 && !ui_sim_bluetooth.on);
    }
}

static void Tapping_headphones_connects_them(void)
{
    open_bluetooth(UI_BLUETOOTH_ON, 2);
    TAP(150, ROW_Y(2));
    CHECK(ui_is_open(&ui_BluetoothStatusScreen) && READS("Connecting...") && READS("Pixel"));
    CHECK(ui_sim_bluetooth.connects == 1 && ui_sim_bluetooth.last.address[0] == 2);
    wait(600);
    SWIPE_RIGHT();  /* It goes on connecting */
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen) && ui_sim_bluetooth.disconnects == 0);

    open_bluetooth(UI_BLUETOOTH_ON, 2);
    TAP(150, ROW_Y(1));
    CHECK(ui_is_open(&ui_BluetoothStatusScreen) && READS("Connected") && READS("Sony") && READS("Battery 80%"));

    /* The bin asks, and does nothing else. It takes the last 56 x 56 of the row */
    open_bluetooth(UI_BLUETOOTH_ON, 2);
    static const lv_point_t CORNERS[] = {{262, 122}, {312, 122}, {262, 173}, {312, 173}, {288, 148}};
    for(int i = 0; i < 5; i++) TAP(CORNERS[i].x, CORNERS[i].y);
    CHECK(ui_sim_bluetooth.forgets == 5 && ui_sim_bluetooth.last.address[0] == 1);
    TAP(288, ROW_Y(2));
    CHECK(ui_sim_bluetooth.forgets == 6 && ui_sim_bluetooth.last.address[0] == 2);
    CHECK(ui_sim_bluetooth.connects == 0 && ui_is_open(&ui_BluetoothDevicesScreen));
    TAP(254, ROW_Y(2));  /* Beside it */
    CHECK(ui_sim_bluetooth.forgets == 6 && ui_sim_bluetooth.connects == 1);
}

static void The_headphones_do_not_change_under_a_finger(void)
{
    open_bluetooth(UI_BLUETOOTH_ON, 5);
    lv_obj_t * list = lv_obj_get_child(lv_scr_act(), 0);
    CHECK(bluetooth_rows() == 7);
    swipe(180, 280, 180, 200);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(list);
    CHECK(scrolled > 0 && scrolled <= 128 && scrolled % 64 == 0);  /* As far as one row less can */

    wait(2000);
    press(20, 180);
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_ON, KNOWN, 4);
    wait(3000);
    CHECK(bluetooth_rows() == 7);
    lift();
    CHECK(bluetooth_rows() == 7);  /* Not at once */
    wait(1100);
    CHECK(bluetooth_rows() == 6 && lv_obj_get_scroll_y(list) == scrolled);
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_ON, KNOWN, 5);
    CHECK(bluetooth_rows() == 7 && lv_obj_get_scroll_y(list) == scrolled);

    press(180, 180);  /* Also not another view */
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_OFF, NULL, 0);
    wait(300);
    CHECK(!READS("Turn it on to use\nwireless headphones."));
    s_finger.point.x = 20;  /* So that it is no tap */
    lift();
    wait(200);
    CHECK(READS("Turn it on to use\nwireless headphones.") && ui_is_open(&ui_BluetoothDevicesScreen));

    /* It comes back to the same place, but starts at the top when it is opened anew */
    open_bluetooth(UI_BLUETOOTH_ON, 5);
    swipe(180, 280, 180, 200);
    TAP(150, ROW_Y(2));
    CHECK(ui_is_open(&ui_BluetoothStatusScreen));
    wait(600);
    SWIPE_RIGHT();
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_ON, KNOWN, 5);
    wait(100);
    CHECK(lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), 0)) == scrolled);
    open_bluetooth(UI_BLUETOOTH_ON, 5);
    CHECK(lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), 0)) == 0);
}

static void Adding_headphones_scans_and_pairs(void)
{
    open_add();
    CHECK(READS("Looking for headphones\nin pairing mode..."));
    ui_BluetoothAddScreen_set(FOUND, 1, true);
    wait(100);
    CHECK(READS("Still looking...") && bluetooth_rows() == 2);
    TAP(180, 148);  /* That is no button */
    CHECK(ui_is_open(&ui_BluetoothAddScreen) && ui_sim_bluetooth.connects == 0);
    wait(1100);
    ui_BluetoothAddScreen_set(FOUND, 2, true);
    CHECK(READS("Still looking...") && bluetooth_rows() == 3);
    wait(1100);
    ui_BluetoothAddScreen_set(FOUND, 2, false);
    CHECK(!READS("Still looking...") && READS("Scan again") && bluetooth_rows() == 3);
    TAP(180, ROW_Y(2));
    CHECK(ui_sim_bluetooth.scans == 2 && READS("Looking for headphones\nin pairing mode..."));

    ui_BluetoothAddScreen_set(NULL, 0, false);
    wait(100);
    CHECK(READS("I found none.\nAre they in\npairing mode?"));
    TAP(180, 276);
    CHECK(ui_sim_bluetooth.scans == 3 && READS("Looking for headphones\nin pairing mode..."));

    ui_BluetoothAddScreen_set(FOUND, 2, true);
    wait(100);
    TAP(150, ROW_Y(1));
    wait(500);
    CHECK(ui_sim_bluetooth.connects == 1 && ui_sim_bluetooth.last.address[0] == 7 && ui_sim_bluetooth.scan_ends == 0);
    CHECK(ui_is_open(&ui_BluetoothStatusScreen) && READS("Other"));
    SWIPE_RIGHT();  /* To the list, where they are now */
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen));

    open_add();  /* Leaving ends the scan */
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen) && ui_sim_bluetooth.scan_ends == 1);

    open_add();  /* As does Bluetooth, but not while an overlay is on top, which going back would close instead */
    ui_open(&ui_QuickSettingsScreen);
    wait(600);
    ui_BluetoothAddScreen_stopped();
    wait(600);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_BluetoothAddScreen));
    ui_back();
    wait(1000);
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen));
    ui_BluetoothAddScreen_stopped();  /* Too late, and not remembered for the next time */
    open_add();
    wait(1000);
    CHECK(ui_is_open(&ui_BluetoothAddScreen));
}

/* What appears under a finger that is down would take its tap */
static void Found_headphones_do_not_appear_under_a_finger(void)
{
    open_add();
    press(180, ROW_Y(0));
    ui_BluetoothAddScreen_set(FOUND, 2, true);
    wait(1500);
    CHECK(READS("Looking for headphones\nin pairing mode..."));
    lift();
    wait(200);
    CHECK(READS("Still looking...") && ui_sim_bluetooth.connects == 0 && ui_is_open(&ui_BluetoothAddScreen));

    wait(1100);
    press(180, ROW_Y(2));  /* The message there turns into "Scan again" */
    ui_BluetoothAddScreen_set(FOUND, 2, false);
    wait(1500);
    lift();
    wait(200);
    CHECK(ui_sim_bluetooth.scans == 1 && READS("Still looking..."));
    wait(1100);
    CHECK(READS("Scan again") && ui_sim_bluetooth.scans == 1);
}

static void open_headphones(ui_headphones_state_t state, int battery)
{
    open_bluetooth(UI_BLUETOOTH_ON, 2);
    ui_BluetoothStatusScreen_set(state, "Sony", battery);
    ui_open_now(&ui_BluetoothStatusScreen);
    wait(100);
}

static void The_headphones_can_be_cancelled_retried_and_disconnected(void)
{
    open_headphones(UI_HEADPHONES_CONNECTING, -1);
    TAP(180, 276);  /* Cancel */
    CHECK(ui_sim_bluetooth.disconnects == 1 && ui_is_open(&ui_BluetoothDevicesScreen));

    open_headphones(UI_HEADPHONES_CONNECTED, -1);
    CHECK(READS("Battery unknown"));
    ui_BluetoothStatusScreen_set(UI_HEADPHONES_CONNECTED, "Sony", 100);
    CHECK(READS("Battery 100%"));
    wait(10000);
    CHECK(ui_is_open(&ui_BluetoothStatusScreen));  /* It stays, unlike that of Wi-Fi, because it can disconnect */
    TAP(180, 278);
    CHECK(ui_sim_bluetooth.disconnects == 1 && ui_is_open(&ui_BluetoothDevicesScreen));
    open_headphones(UI_HEADPHONES_CONNECTED, 50);
    SWIPE_RIGHT();
    CHECK(ui_sim_bluetooth.disconnects == 0 && ui_is_open(&ui_BluetoothDevicesScreen));

    static const struct { ui_headphones_state_t state; const char * text; } FAILED[] = {
        {UI_HEADPHONES_NOT_FOUND, "Are they on and nearby?"},
        {UI_HEADPHONES_NOT_PAIRED, "Is pairing mode on?"},
        {UI_HEADPHONES_NO_MUSIC, "They cannot play music."},
    };
    for(int i = 0; i < 3; i++) {
        open_headphones(FAILED[i].state, -1);
        CHECK(READS("Can't connect") && READS(FAILED[i].text));
        press(210, 276);
        lift();
        CHECK(ui_sim_bluetooth.retries == 1 && ui_is_open(&ui_BluetoothStatusScreen) && READS("Connecting..."));
        press(210, 276);  /* A second tap in the same place, which is on Cancel now */
        lift();
        CHECK(ui_sim_bluetooth.disconnects == 0 && ui_is_open(&ui_BluetoothStatusScreen));
        wait(600);
        TAP(200, 276);
        CHECK(ui_sim_bluetooth.disconnects == 1 && ui_is_open(&ui_BluetoothDevicesScreen));

        open_headphones(FAILED[i].state, -1);
        press(210, 276);
        lift();
        ui_BluetoothStatusScreen_set(UI_HEADPHONES_CONNECTED, "Sony", 80);  /* At once, and it is on Disconnect now */
        press(210, 276);
        lift();
        CHECK(ui_sim_bluetooth.disconnects == 0 && ui_is_open(&ui_BluetoothStatusScreen) && READS("Connected"));

        open_headphones(FAILED[i].state, -1);
        TAP(113, 276);  /* Nothing is left to stop */
        CHECK(ui_sim_bluetooth.disconnects == 0 && ui_is_open(&ui_BluetoothDevicesScreen));
    }
}

static void The_headphones_screen_goes_back_when_they_are_gone(void)
{
    open_headphones(UI_HEADPHONES_CONNECTED, 50);
    ui_BluetoothStatusScreen_stopped();
    wait(600);
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen) && ui_sim_bluetooth.disconnects == 0);

    open_headphones(UI_HEADPHONES_CONNECTED, 50);
    ui_open(&ui_QuickSettingsScreen);
    wait(600);
    ui_BluetoothStatusScreen_stopped();
    wait(600);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_BluetoothStatusScreen));
    ui_back();
    wait(1000);
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen));
    ui_BluetoothStatusScreen_stopped();  /* Too late, and not remembered for the next time */
    open_headphones(UI_HEADPHONES_CONNECTED, 50);
    wait(1000);
    CHECK(ui_is_open(&ui_BluetoothStatusScreen));

    open_headphones(UI_HEADPHONES_CONNECTING, -1);  /* Nothing ever tells how it went */
    wait(85000);
    CHECK(ui_is_open(&ui_BluetoothStatusScreen));
    wait(10000);
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen));
}

static void tell_the_headphones(void)
{
    ui_BluetoothDevicesScreen_set(UI_BLUETOOTH_ON, KNOWN, 2);
}

/* The new screen slides in below the finger, but nothing of it was there to be touched */
static void The_list_is_complete_while_a_swipe_leads_back_to_it(void)
{
    open_headphones(UI_HEADPHONES_CONNECTED, 50);
    ui_sim_opened = tell_the_headphones;
    press(80, 180);
    for(int x = 100; x <= 280; x += 20) drag_to(x, 180);
    wait(500);  /* It has slid in, and the finger is still down */
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen) && bluetooth_rows() == 4 && !READS("Turn it on to use\nwireless headphones."));
    lift();
    wait(500);
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen) && bluetooth_rows() == 4);
    ui_sim_opened = NULL;

    ui_open_now(&ui_WelcomeScreen);  /* It shows something even if it is told nothing */
    ui_open_now(&ui_BluetoothDevicesScreen);
    wait(200);
    CHECK(READS("Turn it on to use\nwireless headphones."));
}

static void A_finger_that_rests_when_a_screen_goes_back_presses_nothing(void)
{
    static void (* const STOPPED[])(void) = { ui_BluetoothStatusScreen_stopped, ui_BluetoothAddScreen_stopped };
    for(int screen = 0; screen < 2; screen++) {
        for(int y = 84; y <= 212; y += 64) {  /* On the switch, and on both headphones */
            if(screen == 0) open_headphones(UI_HEADPHONES_CONNECTED, 50);
            else open_add();
            ui_sim_opened = tell_the_headphones;
            memset(&ui_sim_bluetooth, 0, sizeof(ui_sim_bluetooth));
            press(110, y);
            STOPPED[screen]();
            wait(1000);
            CHECK(ui_is_open(&ui_BluetoothDevicesScreen));
            lift();
            wait(300);
            CHECK(ui_is_open(&ui_BluetoothDevicesScreen) && bluetooth_rows() == 4);
            CHECK(ui_sim_bluetooth.connects == 0 && ui_sim_bluetooth.turns == 0);
            ui_sim_opened = NULL;
        }
    }
}

static void Headphones_that_were_gone_meanwhile_are_not_gone_back_to(void)
{
    open_headphones(UI_HEADPHONES_CONNECTED, 50);
    SWIPE_DOWN();
    TAP(180, 311);
    CHECK(ui_is_open(&ui_WifiListScreen));
    ui_BluetoothStatusScreen_stopped();
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_BluetoothDevicesScreen));

    open_headphones(UI_HEADPHONES_CONNECTED, 50);  /* But those that are still there are */
    SWIPE_DOWN();
    TAP(180, 311);
    ui_BluetoothStatusScreen_set(UI_HEADPHONES_CONNECTED, "Sony", 40);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_BluetoothStatusScreen) && READS("Battery 40%"));
}

/* The widgets are moved, not made again, so every change must leave nothing of the state before */
static void Headphones_changes_look_like_opening(void)
{
    static lv_color_t fresh[H][W];
    static const struct { ui_headphones_state_t state; int battery; } STATES[] = {
        {UI_HEADPHONES_CONNECTED, 80}, {UI_HEADPHONES_CONNECTED, -1}, {UI_HEADPHONES_CONNECTED, 10},
        {UI_HEADPHONES_NOT_FOUND, -1}, {UI_HEADPHONES_NO_MUSIC, -1}, {UI_HEADPHONES_CONNECTING, -1},
    };
    for(int from = 0; from < 6; from++) {
        for(int to = 0; to < 6; to++) {
            if(from == to) continue;
            open_headphones(STATES[to].state, STATES[to].battery);
            wait(200);
            memcpy(fresh, s_shown, sizeof(fresh));
            open_headphones(STATES[from].state, STATES[from].battery);
            wait(700);  /* The symbol has changed its colour by now */
            ui_BluetoothStatusScreen_set(STATES[to].state, "Sony", STATES[to].battery);
            wait(300);
            CHECK(memcmp(fresh, s_shown, sizeof(fresh)) == 0);
        }
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void The_home_screen_marks_headphones(void)
{
    static lv_color_t before[H][W], with[H][W];
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);
    ui_NowPlayingScreen_set_battery(80);
    wait(300);
    memcpy(before, s_shown, sizeof(before));
    ui_NowPlayingScreen_set_headphones(true);
    wait(300);
    memcpy(with, s_shown, sizeof(with));
    CHECK(memcmp(before, with, sizeof(before)) != 0);
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_NowPlayingScreen);  /* It opens with it */
    ui_NowPlayingScreen_set_battery(80);
    wait(300);
    CHECK(memcmp(with, s_shown, sizeof(with)) == 0);
    /* Through the radio and back */
    ui_NowPlayingScreen_set_radio(&(ui_radio_t){ .state = UI_RADIO_LIVE, .station = "Radio", .song = "Song" });
    wait(100);
    ui_NowPlayingScreen_set(&(ui_now_playing_t){ .music = UI_MUSIC_NO_CARD });
    wait(100);
    ui_NowPlayingScreen_set(&(ui_now_playing_t){ .music = UI_MUSIC_READY });
    wait(300);
    CHECK(memcmp(with, s_shown, sizeof(with)) == 0);
    ui_NowPlayingScreen_set_headphones(false);
    wait(300);
    CHECK(memcmp(before, s_shown, sizeof(before)) == 0);
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();
}

/* ---- PhoneSetupScreen ---- */
static void set_setup(ui_setup_state_t state, const char * chosen)
{
    ui_PhoneSetupScreen_set(&(ui_setup_t){
        .state = state, .failure = UI_WIFI_NOT_FOUND, .network = "Mika-3f7a", .password = "k7wm3xpqh4ne",
        .address = "http://192.168.4.1", .chosen = chosen,
    });
    wait(100);  /* Until its labels have a size, they are cut to nothing and have dots */
}

/* From the list, as a user does */
static void open_setup(void)
{
    open_wifi_list(NETWORKS, NETWORK_COUNT);
    ui_sim_asked.setup_ons = ui_sim_asked.setup_offs = 0;
    TAP(180, 84);  /* The first row */
    wait(1000);
    CHECK(ui_is_open(&ui_PhoneSetupScreen));
}

static void Use_phone_sets_up_while_its_screen_is_open(void)
{
    open_setup();
    CHECK(ui_sim_asked.setup_ons == 1 && ui_sim_asked.setup_offs == 0);
    CHECK(READS("One moment...") && !READS("Scan with phone"));
    set_setup(UI_SETUP_WAITING, "");
    CHECK(READS("Scan with phone") && READS("Mika-3f7a") && READS("Password: k7wm3xpqh4ne"));
    set_setup(UI_SETUP_PHONE, "");
    CHECK(READS("No page? Open 192.168.4.1") && !READS("Mika-3f7a"));
    set_setup(UI_SETUP_JOINING, "Cafe");
    CHECK(READS("Connecting...") && READS("Cafe"));
    set_setup(UI_SETUP_FAILED, "Cafe");
    CHECK(READS("Not found") && READS("Try again on your phone."));
    SWIPE_DOWN();  /* Quick settings cover it, and it stays open below them */
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_sim_asked.setup_offs == 0);
    ui_back();
    wait(600);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WifiListScreen) && ui_sim_asked.setup_ons == 1 && ui_sim_asked.setup_offs == 1);
    open_setup();
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen) && ui_sim_asked.setup_offs == 1);
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();  /* The button put the home screen in it */
}

static void Setup_ends_in_the_right_place(void)
{
    open_setup();  /* It worked, so the usual screen shows the rest, and the list is below that */
    ui_WifiStatusScreen_set(UI_WIFI_CONNECTING, "Cafe");
    ui_PhoneSetupScreen_ended(true);
    wait(1000);
    CHECK(ui_is_open(&ui_WifiStatusScreen) && READS("Cafe") && ui_sim_asked.setup_offs == 1);
    ui_WifiStatusScreen_set(UI_WIFI_CONNECTED, "Cafe");
    wait(3000);
    CHECK(ui_is_open(&ui_WifiListScreen));

    open_setup();
    ui_PhoneSetupScreen_ended(false);
    wait(600);
    CHECK(ui_is_open(&ui_WifiListScreen));

    open_setup();  /* Not while an overlay is on top, which going back would close instead */
    ui_open(&ui_QuickSettingsScreen);
    wait(600);
    ui_PhoneSetupScreen_ended(true);
    wait(600);
    CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&ui_PhoneSetupScreen));
    ui_back();
    wait(1000);
    CHECK(ui_is_open(&ui_WifiStatusScreen));
    ui_PhoneSetupScreen_ended(false);  /* Too late, and not remembered for the next time */
    set_setup(UI_SETUP_WAITING, "");
    open_setup();
    wait(1000);
    CHECK(ui_is_open(&ui_PhoneSetupScreen));
    ui_open_now(&ui_WelcomeScreen);
    ui_WifiStatusScreen_set(UI_WIFI_CONNECTING, "Home Wi-Fi");
}

/* ---- Setting the clock by hand ---- */
static void open_clock_settings(bool hour_24, bool unknown)
{
    ui_sim_clock = (ui_date_time_t){ 2026, 12, 26, 14, 41 };
    ui_sim_clock_unknown = unknown;
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    ui_open_now(&ui_WelcomeScreen);
    ui_ClockSettingsScreen_set_24_hour(hour_24);
    ui_open(&ui_ClockSettingsScreen);
    wait(500);
    CHECK(ui_is_open(&ui_ClockSettingsScreen));
}

static bool time_is(int year, int month, int day, int hour, int minute)
{
    const ui_date_time_t * t = &ui_sim_asked.time;
    return t->year == year && t->month == month && t->day == day && t->hour == hour && t->minute == minute;
}

/* The date at the top of the three date screens */
static const char * date_at_the_top(void)
{
    return lv_label_get_text(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), 0), 0));
}

/* Swiping right from here leads to the screen before the Clock page, so the steps are closed */
static void check_steps_are_closed(void)
{
    CHECK(ui_is_open(&ui_ClockSettingsScreen));
    ui_back();
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen));
}

static void The_time_is_set_with_pickers_and_AM_or_PM(void)
{
    open_clock_settings(false, false);
    tap_at(180, ROW_Y(1));
    CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 2);
    tap_the_box();
    CHECK(ui_is_open(&ui_AlarmMinuteScreen) && strcmp(time_at_the_top(), "2:41") == 0);
    tap_the_box();
    CHECK(ui_is_open(&ui_AmPmScreen) && ui_sim_asked.time_sets == 0);
    swipe(80, 60, 280, 60);  /* Back to the minute, and on again */
    CHECK(ui_is_open(&ui_AlarmMinuteScreen));
    tap_the_box();
    tap_at(180, ROW_Y(1));  /* AM */
    CHECK(ui_sim_asked.time_sets == 1 && ui_sim_asked.date_sets == 0 && time_is(2026, 12, 26, 2, 41));
    check_steps_are_closed();

    /* 12 at night is 0 o'clock, and 12 at noon is 12 */
    for(int pm = 0; pm < 2; pm++) {
        open_clock_settings(false, false);
        ui_sim_clock.hour = 0;
        ui_sim_clock.minute = 5;
        tap_at(180, ROW_Y(1));
        CHECK(hour_at_the_top() == 12);
        tap_the_box();
        tap_the_box();
        tap_at(180, ROW_Y(1 + pm));
        CHECK(ui_sim_asked.time_sets == 1 && ui_sim_asked.time.hour == 12 * pm && ui_sim_asked.time.minute == 5);
    }

    /* With the 24 hour display, the hour is from 0 to 23 and AM / PM are not asked for */
    open_clock_settings(true, false);
    tap_at(180, ROW_Y(1));
    CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 14);
    tap_the_box();
    tap_the_box();
    CHECK(ui_sim_asked.time_sets == 1 && time_is(2026, 12, 26, 14, 41));
    check_steps_are_closed();

    /* The day is the one when the time is chosen, which may be the next one by then */
    open_clock_settings(true, false);
    tap_at(180, ROW_Y(1));
    ui_sim_clock.day = 27;
    tap_the_box();
    tap_the_box();
    CHECK(time_is(2026, 12, 27, 14, 41));

    /* Going back sets nothing */
    open_clock_settings(false, false);
    tap_at(180, ROW_Y(1));
    tap_the_box();
    tap_the_box();
    swipe(80, 60, 280, 60);
    swipe(80, 60, 280, 60);
    swipe(80, 60, 280, 60);
    CHECK(ui_is_open(&ui_ClockSettingsScreen) && ui_sim_asked.time_sets == 0);
    ui_ClockSettingsScreen_set_24_hour(false);
    ui_AlarmHourScreen_set_24_hour(false);
}

static void The_date_is_set_with_pickers_and_has_only_days_that_exist(void)
{
    open_clock_settings(false, false);
    tap_at(180, ROW_Y(2));
    CHECK(ui_is_open(&ui_DateYearScreen) && strcmp(date_at_the_top(), "2026") == 0);
    tap(280, 185);  /* The year after */
    wait(1000);
    tap_the_box();
    CHECK(ui_is_open(&ui_DateMonthScreen) && strcmp(date_at_the_top(), "Dec 2027") == 0);
    tap_the_box();
    CHECK(ui_is_open(&ui_DateDayScreen) && strcmp(date_at_the_top(), "26 Dec 2027") == 0);
    swipe(80, 60, 280, 60);
    CHECK(ui_is_open(&ui_DateMonthScreen) && strcmp(date_at_the_top(), "Dec 2027") == 0 && ui_sim_asked.date_sets == 0);
    swipe(280, 80, 80, 80);  /* Above the numbers */
    CHECK(ui_is_open(&ui_DateDayScreen));
    tap_the_box();
    CHECK(ui_sim_asked.date_sets == 1 && ui_sim_asked.time_sets == 0 && time_is(2027, 12, 26, 0, 0));
    check_steps_are_closed();

    /* The day before the first is the last one of the month */
    static const struct { int year, month; const char * last; } MONTHS[] = {
        { 2027, 1, "31 Jan 2027" }, { 2027, 2, "28 Feb 2027" }, { 2028, 2, "29 Feb 2028" }, { 2027, 4, "30 Apr 2027" },
    };
    for(size_t i = 0; i < sizeof(MONTHS) / sizeof(MONTHS[0]); i++) {
        ui_open_now(&ui_WelcomeScreen);
        ui_Date_open(MONTHS[i].year, MONTHS[i].month, 1, NULL);
        wait(500);
        tap_the_box();
        tap_the_box();
        CHECK(ui_is_open(&ui_DateDayScreen));
        tap(115, 185);
        wait(1000);
        CHECK(strcmp(date_at_the_top(), MONTHS[i].last) == 0);
    }

    /* A shorter month takes the day with it */
    ui_open_now(&ui_WelcomeScreen);
    ui_Date_open(2027, 1, 31, NULL);
    wait(500);
    tap_the_box();
    tap(245, 185);  /* February */
    wait(1000);
    tap_the_box();
    CHECK(strcmp(date_at_the_top(), "28 Feb 2027") == 0);

    /* The years start and end where the clock does */
    ui_open_now(&ui_WelcomeScreen);
    ui_Date_open(1970, 6, 1, NULL);
    wait(500);
    CHECK(strcmp(date_at_the_top(), "2026") == 0);
    tap(80, 185);
    wait(1000);
    CHECK(strcmp(date_at_the_top(), "2099") == 0);
    ui_open_now(&ui_WelcomeScreen);
}

static void An_unknown_clock_is_asked_for_the_date_and_the_time(void)
{
    /* The time first */
    open_clock_settings(false, true);
    tap_at(180, ROW_Y(1));
    CHECK(ui_is_open(&ui_AlarmHourScreen) && hour_at_the_top() == 12);
    tap_the_box();
    tap_the_box();
    tap_at(180, ROW_Y(2));  /* PM */
    CHECK(ui_is_open(&ui_DateYearScreen) && ui_sim_asked.time_sets == 0);
    tap_the_box();
    tap_the_box();
    tap_the_box();
    CHECK(ui_sim_asked.time_sets == 1 && ui_sim_asked.date_sets == 0 && time_is(2026, 1, 1, 12, 0));
    check_steps_are_closed();

    /* The date first */
    open_clock_settings(true, true);
    tap_at(180, ROW_Y(2));
    tap_the_box();
    tap_the_box();
    tap_the_box();
    CHECK(ui_is_open(&ui_AlarmHourScreen) && ui_sim_asked.date_sets == 0 && ui_sim_asked.time_sets == 0);
    swipe(80, 60, 280, 60);  /* Back to the day, and on again */
    CHECK(ui_is_open(&ui_DateDayScreen));
    tap_the_box();
    tap_the_box();
    tap_the_box();
    CHECK(ui_sim_asked.time_sets == 1 && ui_sim_asked.date_sets == 0 && time_is(2026, 1, 1, 12, 0));
    check_steps_are_closed();

    ui_sim_clock_unknown = false;
    ui_ClockSettingsScreen_set_24_hour(false);
    ui_AlarmHourScreen_set_24_hour(false);
}

static void The_clock_page_leads_to_the_time_zone_and_switches_to_24_hours(void)
{
    open_clock_settings(false, false);
    tap_at(180, ROW_Y(0));
    CHECK(ui_is_open(&ui_TimezoneScreen));
    swipe(80, 60, 280, 60);
    CHECK(ui_is_open(&ui_ClockSettingsScreen));
    ui_sim_asked.hour_24 = -1;
    tap_at(180, ROW_Y(3));
    CHECK(ui_sim_asked.hour_24 == 1);
    tap_at(180, ROW_Y(3));
    CHECK(ui_sim_asked.hour_24 == 0 && ui_is_open(&ui_ClockSettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- LibraryScreen ---- */
#define SONGS 2000
#define ROW_Y(row) (84 + 64 * (row))  /* The middle of a row, counted from the top of the list as it is first */

/* The number of the song in the row at this height, or 0 */
static int song_at(int y)
{
    const lv_point_t point = { 130, (lv_coord_t)y };
    const char * text = text_at(lv_scr_act(), &point);
    int number;
    return text && sscanf(text, "Song %d", &number) == 1 ? number : 0;
}

static int top_song(void)
{
    for(int y = 40; y < 340; y++) {
        const int song = song_at(y);
        if(song) return song;
    }
    return 0;
}

/* The list is the first object of the screen. Its title and end marker come before the rows */
static lv_obj_t * song_list(void)
{
    return lv_obj_get_child(lv_scr_act(), 0);
}

/* As far as a finger could: no further than the list goes, and a part at a time, because the list follows when it
 * stops */
static void scroll_songs(int by)
{
    while(by != 0) {
        const int step = LV_CLAMP(-1000, by, 1000);
        by -= step;
        const int up = lv_obj_get_scroll_top(song_list()), down = lv_obj_get_scroll_bottom(song_list());
        const int bounded = LV_CLAMP(-LV_MAX(0, up), step, LV_MAX(0, down));
        if(bounded == 0) break;
        lv_obj_scroll_by(song_list(), 0, (lv_coord_t)-bounded, LV_ANIM_OFF);
        lv_event_send(song_list(), LV_EVENT_SCROLL_END, NULL);
        wait(100);
    }
}

static void open_library(int count, bool scanning, const int * letters)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_screen_forget_history();
    ui_sim_songs = (ui_sim_songs_t) {.count = count, .letters = letters};
    ui_open_now(&ui_LibraryScreen);
    ui_LibraryScreen_set_playing(0);
    ui_LibraryScreen_update(scanning);
    wait(100);
}

static void reopen_library(bool scanning)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_LibraryScreen);
    ui_LibraryScreen_update(scanning);
    wait(100);
}

static void To_the_top(void)
{
    open_library(3, false, NULL);
    lv_obj_scroll_to_y(song_list(), 0, LV_ANIM_OFF);
}

static void Thousands_of_songs_need_only_a_few_rows(void)
{
    To_the_top();
    open_library(SONGS, false, NULL);
    const uint32_t objects = lv_obj_get_child_cnt(song_list());
    CHECK(objects <= 7 + 2);
    CHECK(top_song() == 1);
    lv_mem_monitor_t before, after;
    lv_mem_monitor(&before);
    for(int i = 1; i < 1500; i++) {
        scroll_songs(64);
        if(top_song() != i + 1) {
            printf("  after %d rows, song %d is at the top\n", i, top_song());
            CHECK(false);
            break;
        }
    }
    lv_mem_monitor(&after);
    CHECK(lv_obj_get_child_cnt(song_list()) == objects);
    CHECK(before.free_size < after.free_size + 512);
    for(int i = 0; i < 1600; i++) scroll_songs(64);  /* Goes no further than the end */
    scroll_songs(-64);
    scroll_songs(64);
    CHECK(song_at(ROW_Y(3)) == SONGS);  /* The last row ends at y 304, as the fourth does at first */
}

static void Dragging_scrolls_the_songs(void)
{
    To_the_top();
    open_library(SONGS, false, NULL);
    swipe(180, 280, 180, 80);
    wait(1500);
    CHECK(top_song() > 2);
    CHECK(ui_sim_songs.plays == 0 && ui_is_open(&ui_LibraryScreen));
}

static void Tapping_a_song_plays_the_list_from_it(void)
{
    To_the_top();
    open_library(10, false, NULL);
    tap(180, ROW_Y(2));
    wait(500);
    CHECK(ui_sim_songs.plays == 1 && ui_sim_songs.id == 3 && ui_sim_songs.playlist == UI_ALL_SONGS);
    CHECK(ui_is_open(&ui_NowPlayingScreen));
}

/* The list goes on by itself afterwards */
static void fling_songs(void)
{
    swipe_without_waiting(180, 280, 180, 80);
    const int before = lv_obj_get_scroll_y(song_list());
    wait(30);
    CHECK(lv_obj_get_scroll_y(song_list()) > before);
}

/* The list is still there, without "Play next", and no song was asked for */
static bool nothing_was_chosen(void)
{
    const bool nothing = ui_sim_songs.plays == 0 && ui_sim_songs.nexts == 0 && ui_is_open(&ui_LibraryScreen) &&
                         top_song() > 0;
    CHECK(nothing);
    return nothing;
}

static void Stopping_the_moving_songs_chooses_none(void)
{
    static const int COUNTS[] = {30, SONGS};  /* Without and with a window that follows the list */
    for(int i = 0; i < 2; i++) {
        /* A tap, on every height, so also between two rows */
        for(int y = 150; y < 150 + 64; y += 8) {
            To_the_top();
            open_library(COUNTS[i], false, NULL);
            fling_songs();
            tap(180, y);
            if(!nothing_was_chosen()) return;
            const int stopped = lv_obj_get_scroll_y(song_list());
            wait(500);
            CHECK(lv_obj_get_scroll_y(song_list()) == stopped);

            /* The next tap is one again */
            int row = 200;
            while(song_at(row) == 0) row++;
            const int song = song_at(row);
            tap(180, row);
            wait(500);
            CHECK(ui_sim_songs.plays == 1 && ui_sim_songs.id == (uint32_t)song && ui_is_open(&ui_NowPlayingScreen));
        }

        /* Holding */
        To_the_top();
        open_library(COUNTS[i], false, NULL);
        fling_songs();
        press(180, 200);
        wait(1000);
        if(!nothing_was_chosen()) return;
        lift();
        if(!nothing_was_chosen()) return;

        /* The finger that stopped the list can drag it on */
        To_the_top();
        open_library(COUNTS[i], false, NULL);
        fling_songs();
        const int before = lv_obj_get_scroll_y(song_list());
        swipe(180, 280, 180, 80);
        if(!nothing_was_chosen()) return;
        CHECK(lv_obj_get_scroll_y(song_list()) > before + 100);
    }
}

static void Touching_songs_that_spring_back_chooses_none(void)
{
    for(int hold = 0; hold < 2; hold++) {
        for(int y = 180; y < 180 + 64; y += 16) {
            To_the_top();
            open_library(SONGS, false, NULL);
            press(180, 100);
            drag_to(180, 200);
            drag_to(180, 300);
            wait(200);
            s_finger.state = LV_INDEV_STATE_RELEASED;
            wait(60);
            CHECK(lv_obj_get_scroll_y(song_list()) < 0);
            press(180, y);  /* Below the top of the list, which is about 100 px too low */
            if(hold) wait(1000);
            if(!nothing_was_chosen()) return;
            lift();
            if(!nothing_was_chosen()) return;
            wait(500);
            CHECK(lv_obj_get_scroll_y(song_list()) == 0);
        }
    }
}

static void A_tap_right_after_the_songs_came_to_rest_plays(void)
{
    To_the_top();
    open_library(SONGS, false, NULL);
    fling_songs();
    int waited = 0, y = 200;
    while(lv_obj_is_scrolling(song_list()) && waited++ < 500) wait(TICK_MS);
    CHECK(waited < 500);
    while(song_at(y) == 0) y++;
    const int song = song_at(y);
    tap(180, y);
    wait(500);
    CHECK(ui_sim_songs.plays == 1 && ui_sim_songs.id == (uint32_t)song && ui_is_open(&ui_NowPlayingScreen));
}

static void A_long_press_offers_to_play_next(void)
{
    To_the_top();
    open_library(10, false, NULL);
    press(180, ROW_Y(1));
    wait(600);
    CHECK(text_at(lv_scr_act(), &(lv_point_t) {180, 200}) != NULL);  /* "Play next", where the third row was */
    lift();
    CHECK(ui_is_open(&ui_LibraryScreen) && ui_sim_songs.plays == 0 && ui_sim_songs.nexts == 0);
    tap(180, 200);
    wait(100);
    CHECK(ui_sim_songs.nexts == 1 && ui_sim_songs.id == 2 && ui_sim_songs.plays == 0);
    CHECK(top_song() == 1);

    /* Cancel, and a swipe to the right, come back to the list without asking for anything */
    for(int way = 0; way < 2; way++) {
        press(180, ROW_Y(1));
        wait(600);
        lift();
        if(way == 0) tap(180, 278);
        else SWIPE_RIGHT();
        wait(100);
        CHECK(ui_is_open(&ui_LibraryScreen) && top_song() == 1);
    }
    CHECK(ui_sim_songs.nexts == 1);

    /* The finger that stays down presses nothing of what appears under it */
    press(180, ROW_Y(2));
    wait(1500);
    lift();
    CHECK(ui_sim_songs.nexts == 1 && ui_sim_songs.plays == 0);
    SWIPE_RIGHT();
    SWIPE_RIGHT();  /* Now from the list, so back */
    wait(100);
    CHECK(!ui_is_open(&ui_LibraryScreen));
}

static void Jumping_to_a_letter(void)
{
    static int letters[UI_SONG_LETTERS];
    for(int i = 0; i < UI_SONG_LETTERS; i++) letters[i] = -1;
    letters[1] = 0;
    letters[2] = 700;                      /* 'B', far outside the window */
    letters[UI_SONG_LETTERS - 1] = SONGS - 1;
    To_the_top();
    open_library(SONGS, false, letters);
    tap(180, 330);  /* A-Z */
    wait(100);
    tap(108, 80);   /* '#', which has no songs */
    CHECK(song_at(ROW_Y(0)) == 0);
    tap(204, 80);   /* 'B' */
    wait(100);
    CHECK(top_song() == 701 && song_at(ROW_Y(0)) == 701);

    /* The last song cannot come to the top, but it is there */
    tap(180, 330);
    wait(100);
    tap(300, 272);
    wait(100);
    CHECK(song_at(ROW_Y(3)) == SONGS);

    tap(180, 330);
    wait(100);
    tap(180, 326);  /* Cancel */
    wait(100);
    CHECK(song_at(ROW_Y(3)) == SONGS);
}

static void The_list_comes_back_to_the_same_songs(void)
{
    To_the_top();
    open_library(SONGS, false, NULL);
    scroll_songs(64 * 300 + 20);
    const int top = top_song(), third = song_at(ROW_Y(2));
    CHECK(top > 290);
    reopen_library(false);
    CHECK(top_song() == top && song_at(ROW_Y(2)) == third);

    /* A scan finds more songs that are sorted before these */
    ui_sim_songs.count += 50;
    ui_sim_songs.added += 50;
    ui_LibraryScreen_update(false);
    wait(100);
    CHECK(top_song() == top && song_at(ROW_Y(2)) == third);

    /* Also while the screen is closed */
    ui_open_now(&ui_WelcomeScreen);
    ui_sim_songs.count += 50;
    ui_sim_songs.added += 50;
    reopen_library(false);
    CHECK(top_song() == top && song_at(ROW_Y(2)) == third);

    /* At the top, it stays at the top */
    scroll_songs(-64 * SONGS * 2);
    ui_sim_songs.count += 50;
    ui_sim_songs.added += 50;
    ui_LibraryScreen_update(false);
    wait(100);
    CHECK(song_at(ROW_Y(0)) == top_song() && lv_obj_get_scroll_y(song_list()) == 0);
}

static void Songs_can_be_played_while_the_scan_goes_on(void)
{
    To_the_top();
    open_library(0, true, NULL);
    CHECK(top_song() == 0);
    ui_sim_songs.count = 3;
    ui_LibraryScreen_update(true);
    wait(100);
    CHECK(top_song() == 1 && lv_obj_get_child_cnt(lv_scr_act()) == 1);  /* Only the list, so no A-Z */
    ui_sim_songs.count = 30;
    ui_LibraryScreen_update(false);
    wait(100);
    CHECK(top_song() == 1 && lv_obj_get_child_cnt(lv_scr_act()) == 2);

    /* A finger that is on a song when the list changes under it plays nothing */
    press(180, ROW_Y(0));
    ui_sim_songs.added = 1;
    ui_LibraryScreen_update(false);
    lift();
    CHECK(ui_sim_songs.plays == 0 && ui_is_open(&ui_LibraryScreen));
}

/* The A-Z button comes and goes with a scan, and the list is made again for it */
static void A_scan_under_a_finger_chooses_no_song(void)
{
    for(int starts = 0; starts < 2; starts++) {
        for(int way = 0; way < 6; way++) {
            To_the_top();
            open_library(SONGS, !starts, NULL);
            if(way / 2 == 0) press(180, 200);  /* Rests on a song */
            else if(way / 2 == 1) {            /* Drags the list */
                press(180, 280);
                drag_to(180, 200);
            }
            else {                             /* Has just stopped it */
                fling_songs();
                press(180, 200);
            }
            ui_LibraryScreen_update(starts);
            wait(way % 2 ? 1000 : 100);        /* Holds it, or lifts it soon */
            bool nothing = nothing_was_chosen();
            lift();
            wait(500);
            nothing = nothing_was_chosen() && nothing;
            if(!nothing) {
                printf("  the scan %s, way %d\n", starts ? "starts" : "ends", way);
                return;
            }

            /* The next tap is one again */
            int row = 200;
            while(song_at(row) == 0) row++;
            const int song = song_at(row);
            tap(180, row);
            wait(500);
            CHECK(ui_sim_songs.plays == 1 && ui_sim_songs.id == (uint32_t)song);
        }
    }

    /* The songs that appear where "Add songs" was */
    To_the_top();
    open_library(0, false, NULL);
    press(180, 276);
    ui_sim_songs.count = 30;
    ui_LibraryScreen_update(false);
    wait(100);
    lift();
    wait(500);
    nothing_was_chosen();

    /* A finger on an overlay above the list still presses what it is on */
    To_the_top();
    open_library(SONGS, false, NULL);
    ui_open(&DIALOG);
    wait(600);
    press(180, 180);
    ui_LibraryScreen_update(true);
    wait(100);
    lift();
    wait(500);
    CHECK(ui_is_open(&ui_ClockScreen) && ui_sim_songs.plays == 0);  /* Its button opens that */
}

static void Add_songs_opens_the_upload_page(void)
{
    To_the_top();
    open_library(0, false, NULL);
    ui_sim_asked = (ui_sim_asked_t) {0};
    tap(180, 276);
    wait(600);
    CHECK(ui_is_open(&ui_UploadScreen) && ui_sim_asked.upload_ons == 1);
    ui_sim_songs.count = 3;  /* They were added there */
    SWIPE_RIGHT();
    ui_LibraryScreen_update(false);
    wait(100);
    CHECK(ui_is_open(&ui_LibraryScreen) && top_song() == 1 && ui_sim_asked.upload_offs == 1);
    CHECK(ui_sim_songs.plays == 0);
}

static void A_folder_has_its_own_songs_and_place(void)
{
    To_the_top();
    open_library(SONGS, false, NULL);
    scroll_songs(64 * 100);
    const int top = top_song();
    ui_LibraryScreen_open_folder(7, "Jazz");
    ui_LibraryScreen_update(false);
    wait(600);
    CHECK(ui_is_open(&ui_LibraryFolderScreen) && ui_sim_songs.listed == 7);
    CHECK(top_song() == 1 && lv_obj_get_child_cnt(lv_scr_act()) == 1);  /* No A-Z */
    tap(180, ROW_Y(1));
    wait(500);
    CHECK(ui_sim_songs.plays == 1 && ui_sim_songs.playlist == 7 && ui_sim_songs.id == 2);
    reopen_library(false);
    CHECK(ui_sim_songs.listed == UI_ALL_SONGS && top_song() == top);
}

static void The_library_panels_lose_no_memory(void)
{
    static int letters[UI_SONG_LETTERS];
    To_the_top();
    open_library(SONGS, false, letters);
    lv_mem_monitor_t before, after;
    for(int i = 0; i < 40; i++) {
        if(i == 2) lv_mem_monitor(&before);
        tap(180, 330);        /* A-Z */
        tap(180, 326);        /* Cancel */
        press(180, ROW_Y(1));
        wait(600);
        lift();
        tap(180, 278);        /* Cancel */
    }
    lv_mem_monitor(&after);
    CHECK(before.free_size < after.free_size + 512);
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- The relax session ---- */
#define RELAX_SCREENS 9

static struct {
    bool waits, no_instruction;
    int starts, touches, moves;
    uint32_t time, lasts;  /* ms in the active phase, and when to finish, or 0 */
    lv_obj_t * instruction, * area;
} s_relax;

static void start_relaxing(void) { s_relax.starts++; }
static void touch_relax(lv_event_t * e) { (void)e; s_relax.touches++; }
static void move_on_relax(lv_event_t * e) { (void)e; s_relax.moves++; }

static void tick_relax(uint32_t ms)
{
    CHECK(s_relax.starts == 1);
    s_relax.time += ms;
    if(s_relax.lasts && s_relax.time >= s_relax.lasts) ui_Relax_finish(false);
}

/* An activity that keeps all drags for itself, on the whole screen, as RelaxSpiralScreen does */
static void create_relax(lv_obj_t * screen)
{
    s_relax.starts = s_relax.touches = s_relax.moves = 0;
    s_relax.time = 0;
    s_relax.area = lv_obj_create(screen);
    lv_obj_remove_style_all(s_relax.area);
    lv_obj_set_size(s_relax.area, W, H);
    lv_obj_clear_flag(s_relax.area, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_relax.area, touch_relax, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_relax.area, move_on_relax, LV_EVENT_PRESSING, NULL);
    s_relax.instruction = lv_label_create(screen);
    lv_label_set_text(s_relax.instruction, "Trace");
    lv_obj_center(s_relax.instruction);
    ui_Relax_begin(screen, &(ui_relax_activity_t){
        .instruction = s_relax.no_instruction ? NULL : s_relax.instruction,
        .start = start_relaxing, .tick = tick_relax, .waits = s_relax.waits,
    });
}

static const ui_screen_t RELAX[RELAX_SCREENS] = {
    { .name = "Relax1", .create = create_relax }, { .name = "Relax2", .create = create_relax },
    { .name = "Relax3", .create = create_relax }, { .name = "Relax4", .create = create_relax },
    { .name = "Relax5", .create = create_relax }, { .name = "Relax6", .create = create_relax },
    { .name = "Relax7", .create = create_relax }, { .name = "Relax8", .create = create_relax },
    { .name = "Relax9", .create = create_relax },
};
static const ui_screen_t * RELAX_LIST[RELAX_SCREENS];

#define TAP_LEAVE() tap_at(152, 312)
#define TAP_SKIP()  tap_at(208, 312)
#define FADE_WAIT   1200  /* From one activity to the next, or from the instruction to the active phase */

/* From LIST, with so many activities. Ends on the first one, or on the end screen */
static void start_session(int count, bool waits)
{
    for(int i = 0; i < RELAX_SCREENS; i++) RELAX_LIST[i] = &RELAX[i];
    ui_Relax_set_activities(RELAX_LIST, count);
    s_relax.waits = waits;
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&LIST);
    ui_open_now(&ui_RelaxStartScreen);
    CHECK(!ui_Relax_is_running());
    tap_at(180, 180);
    wait(FADE_WAIT);
}

static void end_session(void)
{
    ui_Relax_set_activities(NULL, 0);
    ui_open_now(&ui_WelcomeScreen);
    CHECK(!ui_Relax_is_running());
}

static void The_relax_session_opens_from_the_menu_and_goes_through_all_activities(void)
{
    static const ui_screen_t * const ORDER[] = {
        &ui_RelaxBreatheScreen, &ui_RelaxSpiralScreen, &ui_RelaxFiveThingsScreen,
        &ui_RelaxColorsScreen, &ui_RelaxNumbersScreen, &ui_RelaxSquiggleScreen,
    };
    ui_open_now(&ui_NowPlayingScreen);
    ui_AppMenu_button();
    wait(600);
    SWIPE_LEFT();
    wait(600);
    TAP(270, 84);
    CHECK(ui_is_open(&ui_RelaxStartScreen) && !ui_Relax_is_running());
    tap_at(180, 40);  /* Anywhere, also on the title */
    for(int round = 0; round < 2; round++) {
        wait(FADE_WAIT);
        for(int i = 0; i < 6; i++) {
            CHECK(ui_is_open(ORDER[i]) && ui_Relax_is_running());
            tap_at(180, 180);  /* Ends the instruction */
            wait(FADE_WAIT);
            CHECK(ui_is_open(ORDER[i]));
            TAP_SKIP();
            wait(FADE_WAIT);
        }
        CHECK(ui_is_open(&ui_RelaxEndScreen) && !ui_Relax_is_running());
        if(round == 0) tap_at(113, 276);  /* Again */
    }
    tap_at(247, 276);  /* Done */
    wait(500);
    CHECK(ui_is_open(&ui_AppMenuPage2));  /* Where it was opened, and not its start screen */
    SWIPE_RIGHT();
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_NowPlayingScreen));
}

static void A_relax_session_works_with_any_number_of_activities(void)
{
    static const int COUNTS[] = {0, 1, 2, RELAX_SCREENS};
    for(int c = 0; c < 4; c++) {
        start_session(COUNTS[c], true);
        for(int round = 0; round < 2; round++) {
            for(int i = 0; i < COUNTS[c]; i++) {
                CHECK(ui_is_open(&RELAX[i]) && ui_Relax_is_running());
                tap_at(180, 180);
                wait(FADE_WAIT);
                ui_Relax_finish(false);
                wait(FADE_WAIT);
            }
            CHECK(ui_is_open(&ui_RelaxEndScreen) && !ui_Relax_is_running());
            if(round == 0) tap_at(113, 276);
            wait(FADE_WAIT);
        }
        tap_at(247, 276);
        wait(500);
        CHECK(ui_is_open(&LIST));
    }
    end_session();
}

static void The_relax_instruction_fades_after_4_seconds_or_a_tap(void)
{
    for(int tapped = 0; tapped < 2; tapped++) {
        start_session(2, true);
        CHECK(s_relax.starts == 0 && s_relax.touches == 0 && !lv_obj_has_flag(s_relax.instruction, LV_OBJ_FLAG_HIDDEN));
        ui_Relax_finish(false);  /* Too early to count */
        /* The controls are not there yet, so this only ends the instruction */
        if(tapped) TAP_SKIP();
        else wait(2500);
        CHECK(tapped || (s_relax.starts == 0 && lv_obj_get_style_opa(s_relax.instruction, 0) == LV_OPA_COVER));
        wait(tapped ? 300 : 1600);
        CHECK(ui_is_open(&RELAX[0]) && s_relax.starts == 1 && s_relax.touches == 0);
        CHECK(lv_obj_has_flag(s_relax.instruction, LV_OBJ_FLAG_HIDDEN));
        tap_at(100, 100);
        CHECK(s_relax.touches == 1);
        end_session();
    }

    /* An activity can keep all it shows. Then nothing has to go first, so the first tap counts */
    s_relax.no_instruction = true;
    start_session(2, true);
    CHECK(s_relax.starts == 1 && s_relax.touches == 0);
    tap_at(100, 100);
    CHECK(s_relax.starts == 1 && s_relax.touches == 1);
    CHECK(!lv_obj_has_flag(s_relax.instruction, LV_OBJ_FLAG_HIDDEN));
    s_relax.no_instruction = false;

    /* A finger that has been down since the instruction touches nothing below it */
    start_session(2, true);
    press(100, 100);
    wait(5000);
    slide_slowly(150, 150);
    CHECK(s_relax.starts == 1 && s_relax.touches == 0);
    lift();
    CHECK(s_relax.touches == 0);
    end_session();
}

static void The_relax_controls_work_above_an_activity_that_keeps_all_drags(void)
{
    start_session(3, true);
    tap_at(180, 180);
    wait(FADE_WAIT);
    SWIPE_RIGHT();  /* The activity has it */
    SWIPE_DOWN();
    CHECK(ui_is_open(&RELAX[0]) && !ui_has_overlay() && s_relax.touches == 2);
    tap_at(180, 312);  /* Between the buttons, too */
    CHECK(ui_is_open(&RELAX[0]) && s_relax.touches == 3);
    TAP_SKIP();
    wait(FADE_WAIT);
    CHECK(ui_is_open(&RELAX[1]));
    tap_at(180, 180);
    wait(FADE_WAIT);
    /* A line that begins on a button does nothing, neither there nor in the activity, also to the right */
    static const int ENDS[][2] = {{60, 200}, {152, 270}, {300, 312}};
    for(int i = 0; i < 6; i++) {
        press(i < 3 ? 152 : 208, 312);
        if(i % 2) slide_slowly(ENDS[i % 3][0], ENDS[i % 3][1]);
        else s_finger.point = (lv_point_t){ (lv_coord_t)ENDS[i % 3][0], (lv_coord_t)ENDS[i % 3][1] };  /* Fast */
        wait(100);
        lift();
        wait(FADE_WAIT);
        CHECK(ui_is_open(&RELAX[1]) && s_relax.touches == 0 && s_relax.moves == 0);
    }
    TAP_LEAVE();
    wait(500);
    CHECK(ui_is_open(&LIST) && !ui_Relax_is_running());

    /* During the instruction, a swipe leaves too */
    start_session(3, true);
    SWIPE_RIGHT();
    CHECK(ui_is_open(&LIST) && !ui_Relax_is_running());

    /* And the button of the device, at any time */
    start_session(3, true);
    ui_AppMenu_button();
    wait(600);
    CHECK(ui_is_open(&ui_AppMenuScreen) && !ui_Relax_is_running());
    end_session();
}

static void A_relax_reaction_stays_for_a_moment_and_takes_no_touches(void)
{
    start_session(2, false);
    tap_at(180, 180);
    wait(FADE_WAIT);
    const uint32_t widgets = lv_obj_get_child_cnt(lv_scr_act());
    ui_Relax_finish(true);
    CHECK(lv_obj_get_child_cnt(lv_scr_act()) == widgets - 1);  /* The controls are gone */
    TAP_SKIP();
    tap_at(100, 100);
    ui_Relax_finish(false);  /* Only the first one counts */
    const uint32_t time = s_relax.time;
    wait(400);
    CHECK(ui_is_open(&RELAX[0]) && s_relax.touches == 0 && ui_Relax_is_running());
    CHECK(s_relax.time == time);  /* The active phase is over */
    wait(2500);
    CHECK(ui_is_open(&RELAX[1]));

    /* Nor from the finger that ended the activity and is still down */
    start_session(2, false);
    tap_at(180, 180);
    wait(FADE_WAIT);
    press(100, 100);
    CHECK(s_relax.moves > 0);
    ui_Relax_finish(true);
    s_relax.moves = 0;
    slide_slowly(150, 150);
    CHECK(s_relax.moves == 0);
    lift();
    CHECK(ui_is_open(&RELAX[0]) && s_relax.touches == 1);
    end_session();
}

static void cover_relax(int with, bool covered)
{
    static const ui_screen_t * const OVERLAYS[] = { &ui_QuickSettingsScreen, &ALARM };
    if(with < 2 && covered) ui_open(OVERLAYS[with]);
    if(with < 2 && !covered) ui_back();
    if(with == 2 && covered) ui_MessageDialog_open(&QUESTION);
    if(with == 2 && !covered) ui_MessageDialog_close();
    if(with == 3 && covered) ui_open(&ui_Screensaver);
    if(with == 3 && !covered) ui_close_screensaver();
    if(with == 3) set_light(covered ? UI_LIGHT_DIMMED : UI_LIGHT_ON);
    if(with == 4) set_light(covered ? UI_LIGHT_OFF : UI_LIGHT_ON);
}

static void An_activity_that_runs_by_itself_stands_still_while_it_is_covered(void)
{
    s_relax.lasts = 30 * 1000;
    for(int with = 0; with < 5; with++) {
        start_session(2, false);
        CHECK(s_relax.time == 0);  /* Not during the instruction */
        tap_at(180, 180);
        wait(FADE_WAIT);
        wait(10 * 1000);
        const uint32_t before = s_relax.time;
        CHECK(before > 10 * 1000 && before < 12 * 1000);

        cover_relax(with, true);
        wait(60 * 1000);
        CHECK(s_relax.time == before && ui_is_open(&RELAX[0]) && ui_Relax_is_running());

        /* It goes on where it was, without the time that it missed */
        cover_relax(with, false);
        wait(1000);
        CHECK(s_relax.time > before && s_relax.time <= before + 1000);
        wait(30 * 1000 - (s_relax.time + 500));
        CHECK(ui_is_open(&RELAX[0]));
        wait(1000);
        CHECK(ui_is_open(&RELAX[1]) && ui_Relax_is_running());

        /* The 5 minutes go on */
        cover_relax(with, true);
        wait(5 * 60 * 1000 + 1000);
        CHECK(!ui_Relax_is_running());
        cover_relax(with, false);
        wait(1000);
        CHECK(ui_is_open(&LIST));
        end_session();
    }
    s_relax.lasts = 0;
}

static void cover_with(const ui_screen_t * cover)
{
    if(cover == &ui_MessageDialog) ui_MessageDialog_open(&QUESTION);
    else if(cover == &ui_RingingScreen) ui_RingingScreen_show(&AN_ALARM);
    else ui_open(cover);
}

static void uncover(const ui_screen_t * cover)
{
    if(cover == &ui_MessageDialog) ui_MessageDialog_close();
    else if(cover == &ui_RingingScreen) ui_RingingScreen_show(&NOTHING);
    else ui_back();
}

static void A_covered_relax_session_waits(void)
{
    static const ui_screen_t * const COVERS[] = { &ALARM, &ui_MessageDialog, &ui_RingingScreen };
    for(int i = 0; i < 3; i++) {
        start_session(2, false);
        cover_with(COVERS[i]);
        wait(10 * 1000);
        CHECK(s_relax.starts == 0);
        uncover(COVERS[i]);
        wait(500);
        CHECK(ui_is_open(&RELAX[0]) && s_relax.starts == 0);
        tap_at(180, 180);
        wait(FADE_WAIT);

        /* An activity that ends below an alarm must not close it */
        cover_with(COVERS[i]);
        wait(600);
        ui_Relax_finish(false);
        wait(5000);
        CHECK(ui_is_open(&RELAX[0]) && ui_is_open(COVERS[i]) && ui_Relax_is_running());
        uncover(COVERS[i]);
        wait(FADE_WAIT + 300);
        CHECK(ui_is_open(&RELAX[1]));
    }
    end_session();
}

static void A_forgotten_relax_session_ends(void)
{
    /* One that waits for touches */
    start_session(2, true);
    wait(4 * 60 * 1000);
    tap_at(100, 100);  /* The 5 minutes start again */
    wait(4 * 60 * 1000 + 50 * 1000);
    CHECK(ui_is_open(&RELAX[0]) && ui_Relax_is_running());
    wait(12 * 1000);
    CHECK(ui_is_open(&LIST) && !ui_Relax_is_running());

    /* Not one that runs by itself, unless something is open above it */
    start_session(2, false);
    wait(20 * 60 * 1000);
    CHECK(ui_is_open(&RELAX[0]) && ui_Relax_is_running());
    ui_open(&ui_QuickSettingsScreen);
    wait(4 * 60 * 1000);
    CHECK(ui_Relax_is_running());
    wait(61 * 1000);
    CHECK(!ui_Relax_is_running() && ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(&RELAX[0]));
    CHECK(ui_Relax_is_open());  /* So the mood question waits */
    ui_back();
    wait(1000);
    CHECK(ui_is_open(&LIST) && !ui_Relax_is_open());
    end_session();
}

static void create_dark(lv_obj_t * screen) { lv_obj_set_style_bg_color(screen, lv_color_black(), 0); }
static const ui_screen_t DARK = { .name = "Dark", .create = create_dark };

static void Replacing_a_screen_fades_and_is_forgotten_by_back(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&LIST);
    ui_open_now(&ui_RelaxEndScreen);
    wait(100);
    const lv_color_t before = s_shown[200][10];
    ui_replace(&DARK);
    int last = lv_color_brightness(before), steps = 0;
    for(int t = 0; t < 700; t += TICK_MS) {
        wait(TICK_MS);
        const int now = lv_color_brightness(s_shown[200][10]);
        CHECK(now <= last && last - now < 40);  /* No jump */
        steps += now != last;
        last = now;
    }
    CHECK(last == 0 && steps > 10 && ui_is_open(&DARK));

    /* A slide after a fade that was cut short shows its pictures as they are */
    ui_replace(&ui_RelaxEndScreen);
    wait(200);
    ui_open(&DARK);
    wait(TICK_MS * 3);
    CHECK(lv_color_brightness(s_shown[200][2]) == lv_color_brightness(before));
    wait(500);
    ui_replace(&LIST);  /* It is in the history, which then ends before it */
    wait(700);
    ui_back();
    wait(500);
    CHECK(ui_is_open(&ui_WelcomeScreen));
}

static void A_resting_finger_presses_nothing_on_a_screen_that_replaces_another(void)
{
    ui_open_now(&ui_WelcomeScreen);
    wait(100);
    s_clicks = 0;
    press(100, 100);
    ui_replace(&BUTTON);
    wait(1000);
    CHECK(ui_is_open(&BUTTON) && !lv_obj_has_state(lv_obj_get_child(lv_scr_act(), 0), LV_STATE_PRESSED));
    lift();
    CHECK(s_clicks == 0);
    tap_at(100, 100);
    CHECK(s_clicks == 1);

    /* So a finger that is still on an activity does not end the next instruction */
    start_session(2, true);
    tap_at(180, 180);
    wait(FADE_WAIT);
    press(100, 100);
    ui_Relax_finish(false);
    wait(FADE_WAIT);
    lift();
    wait(1000);
    CHECK(ui_is_open(&RELAX[1]) && s_relax.starts == 0);
    end_session();

    /* And neither does one that comes down while the next one still fades in */
    start_session(2, true);
    tap_at(180, 180);
    wait(FADE_WAIT);
    ui_Relax_finish(false);
    wait(400);
    press(100, 100);
    CHECK(lv_scr_act() != s_relax.area->parent);
    wait(FADE_WAIT);
    lift();
    wait(1000);
    CHECK(ui_is_open(&RELAX[1]) && s_relax.starts == 0);
    end_session();
}

/* ---- The colours of a relax session ---- */
static void start_colours(void)
{
    static const ui_screen_t * const LIST_WITH_COLOURS[] = { &ui_RelaxColorsScreen, &RELAX[0] };
    ui_Relax_set_activities(LIST_WITH_COLOURS, 2);
    s_relax.waits = true;
    ui_open_now(&LIST);
    ui_Relax_start();
    wait(FADE_WAIT);
    CHECK(ui_is_open(&ui_RelaxColorsScreen) && ui_Relax_is_running());
}

static bool prompt_can_be_read(void) { return s_shown[126][180].full == ui_colors.background.full; }

static void The_colours_last_30_seconds_or_until_a_tap(void)
{
    /* Without a tap: the prompt for 4 seconds, and then the picture for 30. Twice, as after "Again" */
    for(int round = 0; round < 2; round++) {
        start_colours();
        CHECK(prompt_can_be_read());
        wait(5000 - FADE_WAIT);
        CHECK(!prompt_can_be_read());
        wait(28 * 1000);
        CHECK(ui_is_open(&ui_RelaxColorsScreen));
        wait(3000);
        CHECK(ui_is_open(&RELAX[0]) && ui_Relax_is_running());
    }

    /* The first tap ends the prompt, and the next one the picture */
    start_colours();
    tap_at(180, 180);
    wait(FADE_WAIT);
    CHECK(ui_is_open(&ui_RelaxColorsScreen) && !prompt_can_be_read());
    /* Sliding off the cross or the arrow cancels it, and is no tap on the picture either */
    for(int x = 152; x <= 208; x += 56) {
        press(x, 312);
        slide_slowly(x, 280);
        lift();
        wait(FADE_WAIT);
        CHECK(ui_is_open(&ui_RelaxColorsScreen));
    }
    tap_at(60, 180);
    wait(FADE_WAIT);
    CHECK(ui_is_open(&RELAX[0]) && ui_Relax_is_running());

    /* Quick settings stop the 30 seconds, and closing them is not a tap */
    start_colours();
    tap_at(180, 180);
    wait(FADE_WAIT);
    SWIPE_DOWN();
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    wait(60 * 1000);
    ui_back();
    wait(20 * 1000);
    CHECK(ui_is_open(&ui_RelaxColorsScreen));
    wait(10 * 1000);
    CHECK(ui_is_open(&RELAX[0]));
    end_session();
}

static void Relax_sessions_lose_no_memory(void)
{
    lv_mem_monitor_t before = {0}, after;
    for(int i = 0; i <= 30; i++) {
        start_session(2, true);
        tap_at(180, 180);
        wait(FADE_WAIT);
        if(i % 3 == 0) ui_Relax_finish(true);
        if(i % 3 == 1) TAP_LEAVE();
        end_session();
        wait(100);
        if(i == 0) lv_mem_monitor(&before);
    }
    lv_mem_monitor(&after);
    CHECK(after.used_cnt == before.used_cnt);
}

/* ---- RelaxNumbersScreen ---- */
#define NUMBERS 10

/* The circle that marks a number, from 1. All are there from the start, and hidden */
static lv_obj_t * number_mark(int number)
{
    lv_obj_t * screen = lv_scr_act();
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(screen); i++) {
        lv_obj_t * obj = lv_obj_get_child(screen, (int32_t)i);
        if(lv_obj_get_width(obj) == 48 && lv_obj_get_height(obj) == 48 && --number == 0) return obj;
    }
    return NULL;
}

static lv_point_t number_place(int number)
{
    const lv_obj_t * mark = number_mark(number);
    CHECK(mark);
    if(!mark) return (lv_point_t){ 0, 0 };
    return (lv_point_t){ (lv_coord_t)(mark->coords.x1 + 24), (lv_coord_t)(mark->coords.y1 + 24) };
}

static int numbers_marked(void)
{
    int marked = 0;
    for(int i = 1; i <= NUMBERS; i++) marked += !lv_obj_has_flag(number_mark(i), LV_OBJ_FLAG_HIDDEN);
    return marked;
}

static void open_numbers(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&LIST);
    ui_open_now(&ui_RelaxNumbersScreen);
    lv_obj_update_layout(lv_scr_act());
}

/* In the active phase, with the controls */
static void open_finding(void)
{
    open_numbers();
    tap_at(180, 180);
    wait(FADE_WAIT);
}

static int distance_squared(lv_point_t a, lv_point_t b)
{
    return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
}

static void Numbers_are_somewhere_else_every_time_and_never_overlap(void)
{
    static const lv_point_t MIDDLE = { 180, 180 };
    lv_point_t before[NUMBERS + 1] = {0};
    int quarters[NUMBERS + 1][4] = {0};
    for(int round = 0; round < 1000; round++) {
        open_numbers();
        int moved = 0;
        lv_point_t places[NUMBERS + 1];
        for(int i = 1; i <= NUMBERS; i++) {
            const lv_point_t at = places[i] = number_place(i);
            /* All that can be tapped, 62 px across, is in the round area and beside the buttons at the bottom */
            CHECK(distance_squared(at, MIDDLE) <= (180 - 31) * (180 - 31));
            CHECK(at.x + 31 <= 130 || at.x - 31 >= 230 || at.y + 31 <= 290);
            for(int other = 1; other < i; other++) CHECK(distance_squared(at, places[other]) >= 62 * 62);
            moved += distance_squared(at, before[i]) > 0;
            quarters[i][(at.x > 180) + 2 * (at.y > 180)]++;
        }
        CHECK(moved >= NUMBERS - 2);
        memcpy(before, places, sizeof(before));
    }
    /* Every number gets to all parts of the screen */
    for(int i = 1; i <= NUMBERS; i++) {
        for(int quarter = 0; quarter < 4; quarter++) CHECK(quarters[i][quarter] > 100);
    }
}

static void Numbers_are_marked_in_order_and_a_wrong_tap_does_nothing(void)
{
    for(int round = 0; round < 12; round++) {
        open_numbers();
        const lv_point_t first = number_place(1);
        tap_at(first.x, first.y);  /* Only ends the instruction */
        wait(FADE_WAIT);
        CHECK(numbers_marked() == 0);
        for(int i = 1; i <= NUMBERS; i++) {
            const lv_point_t at = number_place(i);
            /* One that comes later, and one that was found */
            const lv_point_t wrong = number_place(i < NUMBERS ? i + 1 : 1);
            tap_at(wrong.x, wrong.y);
            CHECK(numbers_marked() == i - 1);
            if(round == 0) {
                /* Just beside it, and a swipe that ends on it. To the left, because one to the right leaves */
                tap_at(at.x < 180 ? at.x + 32 : at.x - 32, at.y);
                CHECK(numbers_marked() == i - 1);
                if(at.x < 260) swipe(at.x + 90, at.y, at.x, at.y);
                CHECK(numbers_marked() == i - 1);
            }

            /* Near the edge of its area, each time on another side */
            static const lv_point_t SIDES[4] = { {30, 0}, {-21, 21}, {0, -30}, {21, 21} };
            const lv_point_t * side = &SIDES[(i + round) % 4];
            tap_at(at.x + side->x, at.y + side->y);
            CHECK(ui_is_open(&ui_RelaxNumbersScreen) && numbers_marked() == i);
            CHECK(!lv_obj_has_flag(number_mark(i), LV_OBJ_FLAG_HIDDEN));
        }
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void Finding_all_numbers_gives_a_reaction_and_moves_on(void)
{
    open_finding();
    CHECK(READS("1") && READS("10") && !READS("You found\nthem all! :D"));
    for(int i = 1; i <= NUMBERS; i++) {
        const lv_point_t at = number_place(i);
        press(at.x, at.y);
        lift();
    }
    CHECK(ui_is_open(&ui_RelaxNumbersScreen) && READS("You found\nthem all! :D") && numbers_marked() == NUMBERS);
    CHECK(lv_obj_get_style_bg_opa(number_mark(1), 0) > 46);  /* On its way to pale */
    wait(600);
    CHECK(!READS("1") && !READS("10"));
    for(int i = 1; i <= NUMBERS; i++) CHECK(lv_obj_get_style_bg_opa(number_mark(i), 0) == 46);
    tap_at(152, 312);  /* The controls are gone */
    CHECK(ui_is_open(&ui_RelaxNumbersScreen));
    wait(2500);
    CHECK(ui_is_open(&ui_RelaxSquiggleScreen) && ui_Relax_is_running());
    ui_open_now(&ui_WelcomeScreen);
}

/* Ten in the middle of the instruction, and 4 between its lines and the edge */
static void The_instruction_of_the_numbers_can_be_read(void)
{
    static const lv_point_t PLACES[NUMBERS] = {
        { 110, 250 }, { 40, 165 }, { 300, 150 }, { 278, 240 }, { 225, 70 },
        { 75, 100 }, { 165, 100 }, { 130, 40 }, { 205, 240 }, { 185, 172 },
    };
    ui_RelaxNumbersScreen_set_places(PLACES);
    open_numbers();
    CHECK(READS("Find the\nnumbers 1-10") && !READS("10"));
    for(char digit = '1'; digit <= '9'; digit++) CHECK(READS(((char[]){ digit, '\0' })));
    tap_at(180, 180);
    wait(FADE_WAIT);
    CHECK(!READS("Find the\nnumbers 1-10") && READS("10"));
    ui_RelaxNumbersScreen_set_places(NULL);
    ui_open_now(&ui_WelcomeScreen);
}

static void Leaving_the_numbers_at_any_moment_loses_no_memory(void)
{
    lv_mem_monitor_t before = {0}, after;
    for(int round = 0; round <= 20; round++) {
        open_finding();
        for(int i = 1; i <= NUMBERS; i++) {
            const lv_point_t at = number_place(i);
            press(at.x, at.y);
            if(i < NUMBERS) lift();
        }
        /* While the numbers fade, and with the finger still on the last one */
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait((uint32_t)round * 30);
        ui_open_now(&ui_WelcomeScreen);
        wait(600);
        if(round == 0) lv_mem_monitor(&before);
    }
    lv_mem_monitor(&after);
    CHECK(after.used_cnt == before.used_cnt);
}

/* ---- RelaxBreatheScreen ---- */

/* A visible label that starts so. NULL if there is none */
static lv_obj_t * label_starting(const char * start)
{
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(lv_scr_act()); i++) {
        lv_obj_t * const child = lv_obj_get_child(lv_scr_act(), (int32_t)i);
        if(!lv_obj_check_type(child, &lv_label_class) || lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) continue;
        if(strncmp(lv_label_get_text(child), start, strlen(start)) == 0) return child;
    }
    return NULL;
}

static bool waves_are_at(const float tops[4])
{
    for(int i = 0; i < 4; i++) {
        if(LV_ABS(ui_RelaxBreatheScreen_edge(i, 20) - 20 - tops[i]) > 0.1f) return false;
    }
    return true;
}

static void Breathing_goes_4_seconds_in_and_6_out_5_times(void)
{
    static const float FULL[] = {-12, 60, 134, 207}, EMPTY[] = {78, 150, 224, 297};  /* As in Figma */
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_RelaxBreatheScreen);
    wait(100);
    const float rest = ui_RelaxBreatheScreen_edge(3, 180);
    wait(3000);
    CHECK(ui_RelaxBreatheScreen_edge(3, 180) == rest && label_starting("Breathe in\nand out"));
    while(!label_starting("1 of 5")) wait(TICK_MS);
    CHECK(LV_ABS(ui_RelaxBreatheScreen_edge(3, 180) - rest) < 1);  /* The first breath starts from there */

    for(int breath = 1; breath <= 5; breath++) {
        for(int out = 0; out < 2; out++) {
            char count[8];
            lv_snprintf(count, sizeof(count), "%d of 5", breath);
            const uint32_t start = lv_tick_get();
            float before[4];
            for(int i = 0; i < 4; i++) before[i] = ui_RelaxBreatheScreen_edge(i, 180);
            while(ui_is_open(&ui_RelaxBreatheScreen) && label_starting(out ? "Breathe out" : "Breathe in")) {
                CHECK(label_starting(count));
                for(int i = 0; i < 4; i++) {
                    /* Up while breathing in and down while breathing out, never by a jump */
                    const float now = ui_RelaxBreatheScreen_edge(i, 180), moved = out ? now - before[i] : before[i] - now;
                    CHECK(moved >= 0 && moved < 1.5f);
                    before[i] = now;
                }
                wait(TICK_MS);
                /* In the last moment it has turned, or will be gone. It is slow there, so this is close enough */
                if(lv_tick_elaps(start) == (out ? 5940 : 3940)) CHECK(waves_are_at(out ? EMPTY : FULL));
            }
            const uint32_t took = lv_tick_elaps(start);
            CHECK(took >= (out ? 5940 : 3940) && took <= (out ? 6060 : 4060));
        }
    }
    CHECK(ui_is_open(&ui_RelaxSpiralScreen));  /* It ended with the last breath out */
    ui_open_now(&ui_WelcomeScreen);
}

/* Each frame only draws what moved. Together that must look the same as when everything is drawn */
static void Breathing_leaves_no_traces_of_where_the_waves_were(void)
{
    static lv_color_t shown[H][W];
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_RelaxBreatheScreen);
    tap_at(180, 180);
    wait(1000);
    for(int i = 0; i < 40; i++) {
        wait(330);
        lv_refr_now(NULL);
        memcpy(shown, s_shown, sizeof(shown));
        lv_obj_invalidate(lv_scr_act());
        lv_refr_now(NULL);
        CHECK(memcmp(shown, s_shown, sizeof(shown)) == 0);
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void Breathing_goes_on_where_it_was_after_an_alarm(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_RelaxBreatheScreen);
    tap_at(180, 180);
    wait(3000);
    ui_open(&ALARM);
    const float before = ui_RelaxBreatheScreen_edge(3, 180);
    wait(60 * 1000);
    CHECK(ui_RelaxBreatheScreen_edge(3, 180) == before && label_starting("1 of 5"));
    ui_back();
    wait(1000);
    CHECK(ui_RelaxBreatheScreen_edge(3, 180) < before && label_starting("1 of 5"));
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- Follow the squiggle ---- */
static lv_obj_t * find_dot(void)
{
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(lv_scr_act()); i++) {
        lv_obj_t * child = lv_obj_get_child(lv_scr_act(), (int32_t)i);
        if(lv_obj_get_width(child) == 22 && lv_obj_get_height(child) == 22) return child;
    }
    return NULL;
}

static bool dot_is_at(int x, int y)
{
    lv_obj_t * dot = find_dot();
    return dot && LV_ABS(dot->coords.x1 + 11 - x) <= 2 && LV_ABS(dot->coords.y1 + 11 - y) <= 2;
}

/* Ends the instruction, and returns as soon as the dot is there */
static void wait_for_the_dot(void)
{
    press(180, 180);
    lift();
    for(int t = 0; t < 1000 && !find_dot(); t += TICK_MS) wait(TICK_MS);
}

/* From LIST, as the only activity */
static void open_squiggle(void)
{
    static const ui_screen_t * const ONLY[] = { &ui_RelaxSquiggleScreen };
    ui_Relax_set_activities(ONLY, 1);
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&LIST);
    ui_open_now(&ui_RelaxStartScreen);
    tap_at(180, 180);
    wait(FADE_WAIT);
    CHECK(ui_is_open(&ui_RelaxSquiggleScreen) && !find_dot());  /* The instruction */
    wait_for_the_dot();
}

static void The_dot_follows_the_squiggle_once_and_then_the_activity_ends(void)
{
    open_squiggle();
    CHECK(dot_is_at(21, 167));  /* The left end */
    int x = 21, y = 167, furthest = 0;
    float gone = 0, half = 0;
    for(int t = 0; t < 40 * 1000 - 100; t += 100) {
        wait(100);
        CHECK(find_dot());
        const int new_x = find_dot()->coords.x1 + 11, new_y = find_dot()->coords.y1 + 11;
        const int dx = new_x - x, dy = new_y - y;
        furthest = LV_MAX(furthest, dx * dx + dy * dy);
        gone += sqrtf((float)(dx * dx + dy * dy));
        if(t == 20 * 1000) half = gone;
        x = new_x;
        y = new_y;
    }
    CHECK(furthest <= 8 * 8);  /* 5 px, and what rounding adds: slowly, and never a jump */
    CHECK(half > gone * 0.48f && half < gone * 0.52f);
    CHECK(gone > 1950 && gone < 2150);
    CHECK(x > 300 && LV_ABS(y - 162) <= 2 && ui_Relax_is_running());  /* Almost at the right end */
    wait(200);
    CHECK(dot_is_at(312, 162) || ui_is_open(&ui_RelaxEndScreen));
    wait(FADE_WAIT);
    CHECK(ui_is_open(&ui_RelaxEndScreen) && ui_RelaxSquiggle_maps == 0);

    /* Again starts at the beginning */
    tap_at(113, 276);
    wait(FADE_WAIT);
    wait_for_the_dot();
    CHECK(dot_is_at(21, 167));
    end_session();
    CHECK(ui_RelaxSquiggle_maps == 0);
}

static void The_dot_stands_still_while_it_is_covered(void)
{
    open_squiggle();
    wait(10 * 1000);
    ui_open(&ui_QuickSettingsScreen);
    wait(600);
    const lv_area_t before = find_dot()->coords;
    wait(60 * 1000);
    CHECK(_lv_area_is_equal(&find_dot()->coords, &before));
    ui_back();
    wait(1000);
    CHECK(!_lv_area_is_equal(&find_dot()->coords, &before) && ui_Relax_is_running());
    end_session();
}

/* Only the part around the dot is drawn again. That must give the same picture as drawing everything, also after a
 * moment in which the UI task had no time and the dot has to jump */
static void Nothing_of_the_trail_is_left_out_or_behind(void)
{
    static lv_color_t shown[H][W];
    open_squiggle();
    for(int i = 0; i < 13; i++) {
        wait(2000);
        lv_tick_inc(1000);
        lv_timer_handler();
        s_light = UI_LIGHT_OFF;  /* The dot stands still */
        wait(100);
        memcpy(shown, s_shown, sizeof(shown));
        lv_obj_invalidate(lv_scr_act());
        wait(100);
        CHECK(memcmp(shown, s_shown, sizeof(shown)) == 0);
        s_light = UI_LIGHT_ON;
    }
    CHECK(count_pixels(ui_colors.text_blue) > 2000);
    end_session();
}

static void The_squiggle_without_memory_still_has_its_dot(void)
{
    ui_RelaxSquiggle_no_memory = true;
    open_squiggle();
    CHECK(ui_RelaxSquiggle_maps == 0 && dot_is_at(21, 167));
    wait(20 * 1000);
    CHECK(find_dot() && !dot_is_at(21, 167));
    wait(21 * 1000);
    CHECK(ui_is_open(&ui_RelaxEndScreen));
    ui_RelaxSquiggle_no_memory = false;
    end_session();
}

/* ---- RelaxFiveThingsScreen ---- */
/* How many parts of the ring are full, from the first one on. -1 if a later one is, or if one is only partly full */
static int things_found(void)
{
    static const lv_point_t PART[5][3] = {  /* Near its start, in its middle and near its end */
        {{200, 14}, {278, 44}, {331, 109}}, {{343, 148}, {338, 231}, {293, 302}}, {{260, 326}, {180, 347}, {99, 326}},
        {{66, 302}, {21, 231}, {16, 148}}, {{28, 109}, {81, 44}, {159, 14}},
    };
    int found = 0;
    for(int i = 0; i < 5; i++) {
        int blue = 0;
        for(int p = 0; p < 3; p++) blue += s_shown[PART[i][p].y][PART[i][p].x].full == ui_colors.text_blue.full;
        if((blue != 0 && blue != 3) || (blue == 3 && found != i)) return -1;
        if(blue == 3) found++;
    }
    return found;
}

static void name_a_thing(int x, int y)
{
    s_finger.point.x = (lv_coord_t)x;
    s_finger.point.y = (lv_coord_t)y;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(60);
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(60);
}

static void open_five_things(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&LIST);
    ui_open_now(&ui_RelaxFiveThingsScreen);
}

static void Each_thing_fills_a_fifth_of_the_ring_and_the_fifth_moves_on(void)
{
    open_five_things();
    CHECK(READS("Name 5 things\nyou can see") && !READS("Tap for each one"));
    wait(600);  /* The text stays, so there is nothing to wait for or to tap away */
    CHECK(things_found() == 0 && READS("Name 5 things\nyou can see") && READS("Tap for each one"));
    for(int i = 1; i <= 4; i++) {
        name_a_thing(60 * i, 170);  /* Anywhere */
        wait(150);
        CHECK(things_found() == -1);  /* It fills gently */
        wait(300);
        CHECK(things_found() == i && READS("Tap for each one"));
    }
    name_a_thing(180, 312);  /* Also between the controls */
    wait(500);
    CHECK(things_found() == 5 && READS("You found\nall 5! :D"));
    CHECK(!READS("Name 5 things\nyou can see") && !READS("Tap for each one"));
    static lv_color_t bit_by_bit[H][W];  /* As the sweeps left it. Drawing all of it again changes nothing */
    memcpy(bit_by_bit, s_shown, sizeof(bit_by_bit));
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(NULL);
    CHECK(memcmp(bit_by_bit, s_shown, sizeof(bit_by_bit)) == 0);
    name_a_thing(180, 100);  /* One more does nothing */
    wait(1700);
    CHECK(ui_is_open(&ui_RelaxFiveThingsScreen) && things_found() == 5);
    wait(FADE_WAIT);
    CHECK(ui_is_open(&ui_RelaxColorsScreen) && ui_Relax_is_running());

    /* Another session starts with an empty ring, also after one that was left halfway. Fast taps all count */
    for(int round = 0; round < 2; round++) {
        open_five_things();
        wait(600);
        CHECK(things_found() == 0);
        for(int i = 0; i < 3; i++) name_a_thing(180, 100);
        wait(500);
        CHECK(things_found() == 3);
        if(round == 0) TAP_LEAVE();
        else TAP_SKIP();
        wait(FADE_WAIT);
        CHECK(ui_is_open(round == 0 ? &LIST : &ui_RelaxColorsScreen));
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void Finding_five_things_has_no_time_limit_and_ignores_swipes(void)
{
    open_five_things();
    wait(5000);
    CHECK(things_found() == 0 && READS("Tap for each one"));
    for(int i = 1; i <= 4; i++) {
        wait(4 * 60 * 1000 + 30 * 1000);
        CHECK(ui_is_open(&ui_RelaxFiveThingsScreen) && things_found() == i - 1);
        tap_at(180, 100);
        wait(500);
    }
    SWIPE_LEFT();
    SWIPE_DOWN();
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    SWIPE_UP();
    CHECK(!ui_has_overlay() && ui_is_open(&ui_RelaxFiveThingsScreen) && things_found() == 4);

    /* Sliding off the cross or the arrow cancels it, and is not a thing either. The next tap is */
    open_five_things();
    wait(600);
    for(int i = 0; i < 2; i++) {
        press(152 + 56 * i, 312);
        slide_slowly(152 + 56 * i, 270);
        lift();
        wait(500);
        CHECK(ui_is_open(&ui_RelaxFiveThingsScreen) && things_found() == i);
        name_a_thing(152 + 56 * i, 270);
        wait(500);
        CHECK(things_found() == i + 1);
    }
    SWIPE_RIGHT();
    CHECK(ui_is_open(&LIST) && !ui_Relax_is_running());
    ui_open_now(&ui_WelcomeScreen);
}

/* Closing it at any moment, also while the ring fills or the new text appears */
static void Leaving_five_things_loses_no_memory(void)
{
    lv_mem_monitor_t before = {0}, after;
    for(int i = 0; i <= 30; i++) {
        open_five_things();
        wait(i % 4 < 2 ? 600 : 100);  /* Or while the ring appears */
        for(int t = 0; t < i % 6; t++) name_a_thing(180, 100);
        wait(TICK_MS * (i % 5));
        ui_open_now(&ui_WelcomeScreen);
        wait(600);
        if(i == 0) lv_mem_monitor(&before);
    }
    lv_mem_monitor(&after);
    CHECK(after.used_cnt == before.used_cnt);
}

/* ---- The spiral of the relax session ---- */
static void open_spiral(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&LIST);
    ui_open_now(&ui_RelaxSpiralScreen);
    tap_at(180, 180);  /* Ends the instruction */
    wait(FADE_WAIT);
}

/* How far along the spiral the dot is, which is where the filled part ends. The dot is on top of everything */
static float spiral_filled(void)
{
    const lv_obj_t * dot = lv_obj_get_child(lv_scr_act(), -1);
    const float dot_x = (float)dot->coords.x1 + 15, dot_y = (float)dot->coords.y1 + 15;
    float filled = 0, nearest = 1000;
    for(float angle = 0; angle < UI_SPIRAL_END; angle = ui_Spiral_ahead(angle, 0.5f)) {
        float x, y;
        ui_Spiral_point(angle, &x, &y);
        const float distance = hypotf(x - dot_x, y - dot_y);
        if(distance >= nearest) continue;
        nearest = distance;
        filled = angle;
    }
    CHECK(nearest < 1.5f);
    return filled;
}

static float px_between(float from, float to)
{
    float distance = 0;
    for(; from < to; from = ui_Spiral_ahead(from, 1)) distance++;
    return distance;
}

/* Puts the finger next to the spiral there, so many px further out, or further in if below 0 */
static void point_at_spiral(float angle, float beside)
{
    float x, y, middle_x, middle_y;
    ui_Spiral_point(angle, &x, &y);
    ui_Spiral_point(0, &middle_x, &middle_y);
    const float out = hypotf(x - middle_x, y - middle_y);
    if(out > 0) {
        x += (x - middle_x) / out * beside;
        y += (y - middle_y) / out * beside;
    }
    s_finger.point.x = (lv_coord_t)LV_CLAMP(8, x, W - 9);  /* Nearer to the edge, the glass sees no finger */
    s_finger.point.y = (lv_coord_t)LV_CLAMP(8, y, H - 9);
}

/* How far behind the finger the end may be when that is lifted: it is read every 30 ms, and not any more when it lifts */
#define LIFT_LOSS(speed) ((speed) * 0.03f + 4)

/* A finger traces from here to there. beside: how far it slips off the line, first to one side and then to the other */
static void trace_spiral(float from, float to, float speed, float beside)
{
    float gone = 0;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    for(float angle = from; angle < to; gone += speed * TICK_MS / 1000) {
        angle = LV_MIN(ui_Spiral_ahead(angle, speed * TICK_MS / 1000), to);
        point_at_spiral(angle, beside * sinf(gone / 60));
        wait(TICK_MS);
    }
}

static void Tracing_the_spiral_to_the_end_gives_a_reaction_and_moves_on(void)
{
    static const float SPEEDS[] = {100, 400, 1200};  /* px per second */
    for(int i = 0; i < 6; i++) {
        open_spiral();
        const uint32_t started = lv_tick_get();
        trace_spiral(0, UI_SPIRAL_END, SPEEDS[i % 3], i < 3 ? 0 : 35);
        wait(300);
        CHECK(lv_tick_elaps(started) < 25 * 1000);
        CHECK(ui_is_open(&ui_RelaxSpiralScreen) && ui_Relax_is_running());
        /* The dot and the controls are gone, and the text is there. The session's cover is on top of all */
        const lv_color_t filled = lv_color_mix(ui_colors.tint, ui_colors.accent_soft, 56);
        wait(400);
        CHECK(count_pixels(ui_colors.text_blue) > 1000 && count_pixels(ui_colors.text_blue) < 3000);
        CHECK(count_pixels(filled) > 15000);
        if(i % 2) lift();
        wait(2500);
        CHECK(ui_is_open(&ui_RelaxFiveThingsScreen));  /* Also when the finger stays down */
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait(600);
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void Lifting_the_finger_keeps_what_is_traced(void)
{
    open_spiral();
    CHECK(spiral_filled() < 0.2f);
    trace_spiral(0, 7, 300, 0);
    lift();
    const float before = spiral_filled();
    CHECK(px_between(before, 7) < LIFT_LOSS(300) && before < 7.1f);
    wait(60 * 1000);
    CHECK(ui_is_open(&ui_RelaxSpiralScreen) && spiral_filled() == before);

    /* A finger that comes down elsewhere fills nothing and undoes nothing, and swipes do nothing */
    tap_at(60, 60);
    tap_at(180, 200);
    SWIPE_RIGHT();
    swipe(100, 40, 100, 200);
    point_at_spiral(12, 0);
    press(s_finger.point.x, s_finger.point.y);
    lift();
    CHECK(ui_is_open(&ui_RelaxSpiralScreen) && !ui_has_overlay() && spiral_filled() == before);

    /* It goes on from a little before the end, and in several goes */
    trace_spiral(6.5f, 9, 300, 0);
    lift();
    CHECK(px_between(spiral_filled(), 9) < LIFT_LOSS(300));
    trace_spiral(9, UI_SPIRAL_END, 300, 0);
    lift();
    wait(3000);
    CHECK(ui_is_open(&ui_RelaxFiveThingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

static void The_spiral_forgives_a_small_slip_and_waits_after_a_large_one(void)
{
    open_spiral();
    trace_spiral(0, 9, 300, 35);
    wait(200);
    CHECK(px_between(spiral_filled(), 9) < 25);

    /* Too far off. It waits where it was, and goes on when the finger is back there */
    const float before = spiral_filled();
    for(float angle = 9; angle < 14; angle = ui_Spiral_ahead(angle, 5)) {
        point_at_spiral(angle, -60);
        wait(TICK_MS);
    }
    CHECK(px_between(before, spiral_filled()) < 60 && spiral_filled() < 10);
    trace_spiral(9, 14, 300, 0);
    wait(200);
    CHECK(px_between(spiral_filled(), 14) < 4);
    lift();
    ui_open_now(&ui_WelcomeScreen);
}

static void The_spiral_has_no_short_cuts(void)
{
    /* Straight across the turns, to the end */
    open_spiral();
    press(164, 194);
    slide_slowly(350, 190);
    lift();
    CHECK(px_between(0, spiral_filled()) < 250);

    /* A finger that rests, or taps in one place, does not go on by itself */
    for(int place = 0; place < 16; place++) {
        open_spiral();
        for(int i = 0; i < 30; i++) tap_at(104 + place % 4 * 40, 134 + place / 4 * 40);
        press(104 + place % 4 * 40, 134 + place / 4 * 40);
        wait(3000);
        lift();
        CHECK(px_between(0, spiral_filled()) < 150);
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* The line comes within 10 px of the button that leaves the session */
static void A_finger_on_the_dot_does_not_press_the_controls(void)
{
    for(float angle = 6.8f; angle < 8.6f; angle += 0.1f) {
        open_spiral();
        trace_spiral(0, angle, 600, 0);
        lift();
        float x, y;
        ui_Spiral_point(spiral_filled(), &x, &y);
        tap_at((int)x, (int)y + 14);
        wait(600);
        CHECK(ui_is_open(&ui_RelaxSpiralScreen));
        trace_spiral(angle, 10, 600, 0);
        lift();
        CHECK(px_between(spiral_filled(), 10) < LIFT_LOSS(600));
    }
    /* The buttons still work, also with the dot beside them */
    for(int skip = 0; skip < 2; skip++) {
        open_spiral();
        trace_spiral(0, 8, 600, 0);
        lift();
        if(skip) TAP_SKIP();
        else TAP_LEAVE();
        wait(FADE_WAIT);
        CHECK(ui_is_open(skip ? &ui_RelaxFiveThingsScreen : &LIST));
    }
    ui_open_now(&ui_WelcomeScreen);
}

static void The_spiral_follows_the_finger_smoothly(void)
{
    open_spiral();
    int most = 0;
    float furthest_behind = 0, longest_step = 0, before = 0;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    for(float angle = 0; angle < 16;) {
        angle = ui_Spiral_ahead(angle, 300.0f * TICK_MS / 1000);
        point_at_spiral(angle, 0);
        s_sent = 0;
        wait(TICK_MS);
        const float filled = spiral_filled();
        furthest_behind = LV_MAX(furthest_behind, px_between(filled, angle));
        longest_step = LV_MAX(longest_step, px_between(before, filled));
        before = filled;
        most = LV_MAX(most, s_sent);
    }
    printf("  behind %.0f px, longest step %.0f px, most redrawn %d px\n", furthest_behind, longest_step, most);
    CHECK(furthest_behind < 30);  /* 0.1 s */
    CHECK(longest_step < 10);
    CHECK(most < 6000);  /* Of 129,600 */
    lift();

    /* Nothing is drawn while the finger rests */
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(500);
    s_sent = 0;
    wait(1000);
    CHECK(s_sent == 0);
    lift();
    ui_open_now(&ui_WelcomeScreen);
}

static void The_spiral_stands_still_while_it_is_covered(void)
{
    open_spiral();
    trace_spiral(0, 8, 300, 0);
    ui_MessageDialog_open(&QUESTION);
    const float before = spiral_filled();
    trace_spiral(8, 12, 300, 0);
    lift();
    CHECK(spiral_filled() == before);
    ui_MessageDialog_close();
    wait(500);
    trace_spiral(8, 12, 300, 0);
    lift();
    CHECK(px_between(spiral_filled(), 12) < LIFT_LOSS(300));
    ui_open_now(&ui_WelcomeScreen);
}

static void The_spiral_works_without_memory_for_its_picture(void)
{
    ui_open_now(&ui_WelcomeScreen);
    CHECK(ui_Spiral_drawings == 0);
    ui_Spiral_no_memory = true;
    open_spiral();
    CHECK(ui_Spiral_drawings == 0);
    trace_spiral(0, UI_SPIRAL_END, 600, 0);
    lift();
    wait(3000);
    CHECK(ui_is_open(&ui_RelaxFiveThingsScreen));
    ui_Spiral_no_memory = false;

    /* Closing it in the middle of the reaction */
    open_spiral();
    CHECK(ui_Spiral_drawings == 1);
    trace_spiral(0, UI_SPIRAL_END, 600, 0);
    lift();
    ui_open_now(&ui_WelcomeScreen);
    CHECK(ui_Spiral_drawings == 0);
    wait(1000);
}

/* ---- What rings, over the mood, the messages, relaxing and the colours ---- */
static bool ringing_is_on_top(void)
{
    return ui_is_open(&ui_RingingScreen) && ui_is_covered() && lv_obj_get_child_cnt(lv_layer_top()) > 0 &&
           reads(lv_obj_get_child(lv_layer_top(), -1), "Snooze");
}

static void An_alarm_shows_at_once_and_can_be_ended_over_everything(void)
{
    static const ui_screen_t * const BELOW[] = {
        &ui_MoodAskedScreen, &ui_MoodPickerScreen, &ui_MoodChartScreen, &ui_MessagesScreen, &ui_ColorPickerScreen,
        &ui_RelaxStartScreen, &ui_RelaxBreatheScreen, &ui_RelaxSpiralScreen, &ui_RelaxFiveThingsScreen,
        &ui_RelaxColorsScreen, &ui_RelaxNumbersScreen, &ui_RelaxSquiggleScreen, &ui_RelaxEndScreen,
    };
    memset(&ui_sim_colours, 0, sizeof(ui_sim_colours));
    ui_ringing_t both = AN_ALARM;
    both.timer = true;
    for(size_t i = 0; i < sizeof(BELOW) / sizeof(BELOW[0]); i++) {
        for(int resting = 0; resting < 2; resting++) {  /* With a finger on the screen when it starts */
            ui_open_now(&ui_WelcomeScreen);
            ui_open_now(BELOW[i]);
            wait(100);
            if(ui_Relax_is_open()) tap_at(180, 180);  /* Ends the instruction */
            wait(resting ? 900 : 300);  /* Also while something fades in */
            if(resting) press(180, 258);
            memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
            const int hues = ui_sim_colours.themes;
            ui_RingingScreen_show(resting ? &both : &AN_ALARM);
            CHECK(ringing_is_on_top());
            wait(700);
            lift();
            CHECK(ui_sim_asked.ringing_stops == 0 && ui_sim_asked.ringing_snoozes == 0);
            TAP(180, 160);
            CHECK(ui_sim_asked.ringing_snoozes == 1);
            SWIPE_RIGHT();
            SWIPE_DOWN();
            CHECK(ringing_is_on_top() && ui_is_open(BELOW[i]) && !ui_has_overlay());
            TAP(180, 258);
            CHECK(ui_sim_asked.ringing_stops == 1);
            CHECK(ui_sim_asked.mood_choices == 0 && ui_sim_asked.mood_skips == 0 && ui_sim_colours.themes == hues);
            ui_RingingScreen_show(&NOTHING);
            wait(100);
            CHECK(ui_is_open(BELOW[i]) && !ui_is_covered());
        }
    }
    ui_open_now(&ui_WelcomeScreen);
    wait(500);
}

/* What goes on below asks to ignore the finger, which is not on that */
static void What_changes_below_takes_no_finger_off_the_ringing_buttons(void)
{
    /* The mascot has reacted to a mood, and the chart opens */
    open_mood_picker(UI_MOOD_NONE);
    tap(HAPPY_X, FACE_Y);
    CHECK(ui_sim_asked.mood_choices == 1);
    ui_RingingScreen_show(&AN_ALARM);
    wait(700);
    memset(&ui_sim_asked, 0, sizeof(ui_sim_asked));
    press(180, 258);
    wait(5000);
    CHECK(ui_is_open(&ui_MoodChartScreen));
    lift();
    CHECK(ui_sim_asked.ringing_stops == 1);
    ui_RingingScreen_show(&NOTHING);

    /* A message, one screen that fades into another, and the colours that unlock */
    ui_open_now(&ui_ColorPickerScreen);
    ui_sim_colours.locked = true;
    ui_ColorPickerScreen_refresh();
    for(int i = 0; i < 3; i++) {
        ui_RingingScreen_show(&AN_ALARM);
        wait(700);
        press(180, 160);
        if(i == 0) {
            ui_sim_colours.locked = false;
            ui_ColorPickerScreen_refresh();
        }
        else if(i == 1) open_message(&QUESTION);
        else ui_replace(&ui_RelaxStartScreen);
        wait(1000);
        lift();
        CHECK(ui_sim_asked.ringing_snoozes == i + 1 && ringing_is_on_top());

        /* A finger that rests when the ringing ends does nothing to what was below */
        press(247, 276);
        ui_RingingScreen_show(&NOTHING);
        lift();
        CHECK(!ui_is_open(&ui_RingingScreen) && s_yes == 0);
        if(i == 1) {
            CHECK(ui_is_open(&ui_MessageDialog));
            ui_close_message();
        }
    }
    CHECK(ui_is_open(&ui_RelaxStartScreen));
    ui_open_now(&ui_WelcomeScreen);
    wait(500);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t disp;
    lv_disp_draw_buf_init(&draw_buf, s_buf1, s_buf2, W * H / 10);
    lv_disp_drv_init(&disp);
    disp.hor_res = W;
    disp.ver_res = H;
    disp.flush_cb = flush;
    disp.draw_buf = &draw_buf;
    lv_disp_drv_register(&disp);
    static lv_indev_drv_t indev;
    lv_indev_drv_init(&indev);
    indev.type = LV_INDEV_TYPE_POINTER;
    indev.read_cb = read_finger;
    lv_indev_drv_register(&indev);

    ui_init();

#define RUN(test) (printf("%s\n", #test), test())
    RUN(The_welcome_screen_is_drawn_at_once_and_left_for_home);
    RUN(Now_playing_is_the_home_screen);
    RUN(The_controls_of_the_home_screen_ask_the_player);
    RUN(Dragging_the_progress_bar_seeks);
    RUN(The_home_screen_says_why_there_is_no_music);
    RUN(A_long_title_scrolls);
    RUN(The_radio_takes_the_place_of_the_music);
    ui_open_now(&ui_WelcomeScreen);  /* Where the tests below start, with nothing to go back to */
    ui_screen_forget_history();
    RUN(The_overlay_slides_over_the_screen);
    RUN(Swiping_between_screens);
    RUN(Swiping_down_opens_the_overlay_from_any_screen);
    RUN(Quick_settings_sliders_mute_and_closing);
    RUN(A_scrolling_list_still_scrolls);
    RUN(A_list_stops_scrolling_when_something_opens_over_it);
    RUN(Swiping_presses_nothing_but_tapping_does);
    RUN(Back_returns_the_way_you_came);
    RUN(Opening_during_a_slide);
    RUN(A_slide_shows_both_screens_as_they_are);
    RUN(A_see_through_overlay_can_open_a_screen);
    RUN(Touches_at_the_top_are_forgotten_when_they_end);
    RUN(Pulling_down_from_above_a_list);
    RUN(An_overlay_that_opens_during_a_touch_stays);
    RUN(Lifting_a_finger_does_not_touch_what_just_opened);
    RUN(A_message_answers_only_to_its_own_taps);
    RUN(Only_errors_close_by_themselves);
    RUN(An_error_that_closes_under_a_finger_presses_nothing);
    RUN(A_message_leaves_what_is_below_as_it_was);
    RUN(A_low_battery_warning_closes_on_a_tap_or_a_swipe);
    RUN(The_good_night_screen_cannot_be_closed);
    RUN(A_message_during_a_slide);
    RUN(An_alarm_opens_above_a_message);
    RUN(Sliding_off_a_button_answers_nothing);
    RUN(An_alarm_that_closes_above_a_question_answers_nothing);
    RUN(A_missed_read_is_not_a_lifted_finger);
    RUN(A_display_that_dims_or_turns_off_answers_nothing);
    RUN(An_error_waits_while_the_display_is_off);
    RUN(Only_a_clean_tap_says_yes_whatever_happens);
    RUN(Strange_texts_do_no_harm);
    RUN(Hundreds_of_messages_lose_no_memory);
    RUN(Dragging_a_widget_that_opted_out_is_not_a_swipe);
    RUN(Keyboard_types_every_password_character);
    RUN(Keyboard_stops_at_the_maximum_length);
    RUN(Keyboard_hides_and_shows_a_password);
    RUN(Keyboard_shows_the_end_of_long_text);
    RUN(Closing_the_keyboard_cancels_and_wipes);
    RUN(A_password_is_never_in_the_pictures);
    RUN(Keyboard_deletes);
    RUN(Keyboard_shift);
    RUN(Keys_reach_the_round_edge);
    RUN(Sliding_over_keys_changes_the_key);
    RUN(Keyboard_can_open_again_when_it_closes);
    RUN(Typing_test_screen);
    RUN(A_message_over_the_keyboard_keeps_the_text);
    RUN(Fast_typing_loses_no_letters_after_a_message);
    RUN(A_display_that_dims_or_turns_off_keeps_the_text);
    RUN(Every_settings_row_opens_its_page_wherever_it_is_tapped);
    RUN(Settings_pages_can_be_left_at_any_moment);
    RUN(Settings_lists_stop_at_whole_rows);
    RUN(Lists_come_back_to_the_same_place);
    RUN(The_brightness_follows_the_finger);
    RUN(Choosing_the_times_to_dim_and_turn_off);
    RUN(Choosing_a_time_zone);
    RUN(Time_zone_times_change_when_told);
    RUN(Hundreds_of_time_zones_fit);
    RUN(Storage_is_measured_again_while_the_page_is_open);
    RUN(About_asks_for_a_factory_reset);
    RUN(The_sound_page_asks_for_what_is_dragged);
    RUN(The_quick_volume_stops_at_the_limit);
    RUN(Licences_can_be_read_completely);
    RUN(Scrolling_through_a_licence_is_smooth);
    RUN(Dragging_picks_an_hour_and_snaps);
    RUN(Hours_wrap_around);
    RUN(The_clock_and_the_alarm_hour_can_have_24_hours);
    RUN(A_fast_swipe_goes_on_and_slows_down);
    RUN(Leaving_while_the_numbers_move_gives_the_one_they_stop_at);
    RUN(Next_and_cancel);
    RUN(A_message_during_a_drag_leaves_a_number_in_the_box);
    RUN(Minutes_have_leading_zeros_and_wrap);
    RUN(Closing_while_the_numbers_move);
    RUN(Dragging_picks_a_minute_and_snaps);
    RUN(Every_minute_can_be_chosen_in_both_directions);
    RUN(The_minute_comes_after_the_hour);
    RUN(The_minute_is_kept_until_the_caller_starts_again);
    RUN(Wifi_cancel_and_retry);
    RUN(Wifi_goes_back_by_itself);
    RUN(Wifi_changes_look_like_opening);
    RUN(Uploads_are_on_while_the_screen_is_open);
    RUN(Upload_screen_goes_back_when_uploads_end);
    RUN(Upload_changes_look_like_opening);
    RUN(Upload_progress_stays_between_two_files);
    RUN(Ringing_leaves_uploads_on);
    RUN(Wifi_list_scans_and_shows_what_it_found);
    RUN(Wifi_list_joins_what_is_tapped);
    RUN(Wifi_bin_forgets_a_saved_network);
    RUN(Wifi_list_refreshes_without_jumping);
    RUN(Wifi_list_views_do_not_change_under_a_finger);
    RUN(Wifi_list_comes_back_to_the_same_place);
    RUN(Wifi_list_keeps_the_saved_networks_when_there_are_too_many);
    RUN(Wifi_list_opens_from_quick_settings_and_settings);
    RUN(Bluetooth_is_only_there_with_a_chip);
    RUN(Quick_settings_change_with_bluetooth_as_if_opened_anew);
    RUN(The_bluetooth_switch_turns_it_on_and_off);
    RUN(Tapping_headphones_connects_them);
    RUN(The_headphones_do_not_change_under_a_finger);
    RUN(Adding_headphones_scans_and_pairs);
    RUN(Found_headphones_do_not_appear_under_a_finger);
    RUN(The_headphones_can_be_cancelled_retried_and_disconnected);
    RUN(The_headphones_screen_goes_back_when_they_are_gone);
    RUN(The_list_is_complete_while_a_swipe_leads_back_to_it);
    RUN(A_finger_that_rests_when_a_screen_goes_back_presses_nothing);
    RUN(Headphones_that_were_gone_meanwhile_are_not_gone_back_to);
    RUN(Headphones_changes_look_like_opening);
    RUN(The_home_screen_marks_headphones);
    RUN(Use_phone_sets_up_while_its_screen_is_open);
    RUN(Setup_ends_in_the_right_place);
    RUN(The_alarm_days_come_after_the_minute_and_are_kept);
    RUN(Every_mix_of_days_can_be_chosen);
    RUN(The_alarm_hour_has_24_hours);
    RUN(The_24_hour_display_has_no_AM_or_PM);
    RUN(An_alarm_is_added_with_its_time_and_days);
    RUN(A_tap_on_an_alarm_changes_it);
    RUN(The_switch_turns_an_alarm_on_or_off);
    RUN(Holding_an_alarm_asks_to_delete_it);
    RUN(An_unknown_clock_is_explained_and_leads_to_the_clock_settings);
    RUN(The_time_until_the_next_alarm_is_in_words);
    RUN(A_long_alarm_list_scrolls_by_whole_rows);
    RUN(The_alarm_list_comes_back_to_the_same_place);
    RUN(The_longest_alarm_list_fits_in_memory);
    RUN(The_time_is_set_with_pickers_and_AM_or_PM);
    RUN(The_date_is_set_with_pickers_and_has_only_days_that_exist);
    RUN(An_unknown_clock_is_asked_for_the_date_and_the_time);
    RUN(The_clock_page_leads_to_the_time_zone_and_switches_to_24_hours);
    RUN(Quick_timers_start_at_once);
    RUN(A_custom_timer_is_asked_for_and_remembered);
    RUN(A_custom_timer_is_from_5_seconds_to_24_hours);
    RUN(The_running_timer_pauses_resumes_and_cancels);
    RUN(The_running_timer_moves_smoothly);
    RUN(A_timer_goes_on_behind_other_screens_and_its_mark_leads_back);
    RUN(A_timer_that_rang_can_run_again);
    RUN(Music_can_stop_instead_of_ringing);
    RUN(The_radio_can_stop_instead_of_ringing);
    RUN(Music_can_stop_at_the_end_of_the_song);
    RUN(The_timer_mark_is_there_with_the_radio_too);
    RUN(The_marks_of_the_timer_and_the_messages_leave_each_other_room);
    RUN(A_timer_rings_over_the_radio);
    RUN(A_tap_ticks_and_unticks_a_line);
    RUN(Holding_a_line_changes_its_text_or_deletes_it);
    RUN(The_keyboard_button_adds_a_line);
    RUN(A_full_list_takes_no_more);
    RUN(A_long_list_scrolls_by_whole_lines);
    RUN(The_longest_list_and_the_keyboard_fit_in_memory);
    RUN(A_tap_plays_a_station_and_opens_now_playing);
    RUN(Holding_a_station_asks_to_remove_it);
    RUN(The_station_that_the_radio_is_on_is_marked);
    RUN(Without_wifi_or_stations_it_says_what_to_do);
    RUN(Without_stations_it_leads_to_the_upload_page_and_back);
    RUN(The_station_list_stays_where_it_was_when_it_changes);
    RUN(The_calendar_is_watched_and_follows_changes);
    RUN(What_is_said_about_an_event_fits_its_time);
    RUN(The_next_day_with_an_event_is_told);
    RUN(A_calendar_without_events_says_what_to_do);
    RUN(The_clock_and_the_screensaver_show_the_next_event);
    RUN(The_weather_is_watched_and_follows_changes);
    RUN(The_age_of_the_weather_is_told);
    RUN(A_weather_without_an_answer_says_what_to_do);
    RUN(The_place_leads_to_the_weather_settings);
    RUN(A_city_is_typed_and_chosen);
    RUN(Cities_that_are_gone_are_not_chosen);
    RUN(Covers_follow_the_finger_and_snap_with_the_title);
    RUN(Covers_go_on_after_a_flick_and_stop_at_the_ends);
    RUN(Only_a_tap_on_the_middle_cover_plays_its_album);
    RUN(The_bar_shows_the_place_and_can_be_dragged);
    RUN(Covers_load_as_their_albums_come_near);
    RUN(The_cover_flow_comes_back_to_the_album_it_showed);
    RUN(The_titles_and_covers_follow_the_library);
    RUN(A_message_during_a_drag_leaves_a_cover_in_the_middle);
    RUN(Setters_and_names);
    RUN(The_screensaver_looks_like_the_clock_and_tells_the_time);
    RUN(The_screensaver_leaves_what_is_below_as_it_was);
    RUN(The_touch_that_wakes_the_screensaver_does_nothing_else);
    RUN(A_swipe_on_the_screensaver_does_nothing);
    RUN(A_message_stays_above_the_screensaver);
    RUN(The_ringing_screen_covers_everything_and_leaves_it_as_it_was);
    RUN(The_ringing_buttons_stop_and_snooze);
    RUN(Nothing_opens_over_the_ringing_screen);
    RUN(The_screensaver_fits_over_every_screen);
    RUN(Fonts_have_accented_letters);
    RUN(Images_are_not_copied);
    RUN(Curved_title_is_in_the_picture_and_follows_the_theme);
    RUN(Curved_title_is_not_drawn_again_while_nothing_changes);
    RUN(Curved_title_without_memory_is_straight);
    RUN(Curved_title_reports_a_missing_letter);
    RUN(Tapping_a_playlist_plays_it_and_opens_now_playing);
    RUN(The_playlist_in_use_is_marked);
    RUN(An_empty_card_says_why_there_is_nothing);
    RUN(A_row_that_goes_away_under_a_finger_plays_nothing);
    RUN(An_emptied_list_under_a_finger_plays_nothing);
    RUN(A_playlist_that_moves_under_a_finger_is_not_swapped_for_another);
    RUN(Many_playlists_scroll_all_the_way_and_back);
    RUN(Thousands_of_songs_need_only_a_few_rows);
    RUN(Dragging_scrolls_the_songs);
    RUN(Tapping_a_song_plays_the_list_from_it);
    RUN(Stopping_the_moving_songs_chooses_none);
    RUN(Touching_songs_that_spring_back_chooses_none);
    RUN(A_tap_right_after_the_songs_came_to_rest_plays);
    RUN(A_long_press_offers_to_play_next);
    RUN(Jumping_to_a_letter);
    RUN(The_list_comes_back_to_the_same_songs);
    RUN(Songs_can_be_played_while_the_scan_goes_on);
    RUN(A_scan_under_a_finger_chooses_no_song);
    RUN(Add_songs_opens_the_upload_page);
    RUN(A_folder_has_its_own_songs_and_place);
    RUN(The_library_panels_lose_no_memory);
    RUN(The_button_opens_the_menu_and_leaves_it_for_home);
    RUN(The_button_under_a_resting_finger_presses_nothing);
    RUN(Every_menu_entry_opens_its_screen_and_swipes_back);
    RUN(The_menu_has_a_second_page_when_one_is_not_enough);
    RUN(The_mood_question_starts_and_is_put_off);
    RUN(The_mood_intro_leads_to_the_chart_once_there_is_one);
    RUN(A_tap_on_a_face_saves_it_reacts_and_goes_on_to_the_chart);
    RUN(The_question_of_the_device_goes_back_to_what_was_open);
    RUN(The_mood_of_today_is_changed_from_the_chart);
    RUN(The_reaction_can_be_cut_short_and_covered);
    RUN(Without_the_date_no_mood_can_be_chosen);
    RUN(The_mood_chart_goes_back_week_by_week);
    RUN(Only_today_in_the_chart_opens_the_picker);
    RUN(The_mood_chart_follows_changes);
    RUN(The_menu_opens_the_chart_once_today_has_a_mood);
    RUN(Unread_messages_show_at_home_and_in_the_menu);
    RUN(New_messages_keep_their_mark_until_the_screen_closes);
    RUN(A_message_is_read_once_it_can_be_seen);
    RUN(The_button_of_a_message_opens_the_colours);
    RUN(Many_messages_scroll_and_fit_in_memory);
    RUN(The_messages_page_changes_its_settings);
    RUN(The_relax_session_opens_from_the_menu_and_goes_through_all_activities);
    RUN(A_relax_session_works_with_any_number_of_activities);
    RUN(The_relax_instruction_fades_after_4_seconds_or_a_tap);
    RUN(The_relax_controls_work_above_an_activity_that_keeps_all_drags);
    RUN(A_relax_reaction_stays_for_a_moment_and_takes_no_touches);
    RUN(A_covered_relax_session_waits);
    RUN(An_activity_that_runs_by_itself_stands_still_while_it_is_covered);
    RUN(A_forgotten_relax_session_ends);
    RUN(Replacing_a_screen_fades_and_is_forgotten_by_back);
    RUN(A_resting_finger_presses_nothing_on_a_screen_that_replaces_another);
    RUN(The_colours_last_30_seconds_or_until_a_tap);
    RUN(Relax_sessions_lose_no_memory);
    RUN(Numbers_are_somewhere_else_every_time_and_never_overlap);
    RUN(Numbers_are_marked_in_order_and_a_wrong_tap_does_nothing);
    RUN(Finding_all_numbers_gives_a_reaction_and_moves_on);
    RUN(The_instruction_of_the_numbers_can_be_read);
    RUN(Leaving_the_numbers_at_any_moment_loses_no_memory);
    RUN(Breathing_goes_4_seconds_in_and_6_out_5_times);
    RUN(Breathing_leaves_no_traces_of_where_the_waves_were);
    RUN(Breathing_goes_on_where_it_was_after_an_alarm);
    RUN(The_dot_follows_the_squiggle_once_and_then_the_activity_ends);
    RUN(The_dot_stands_still_while_it_is_covered);
    RUN(Nothing_of_the_trail_is_left_out_or_behind);
    RUN(The_squiggle_without_memory_still_has_its_dot);
    RUN(Each_thing_fills_a_fifth_of_the_ring_and_the_fifth_moves_on);
    RUN(Finding_five_things_has_no_time_limit_and_ignores_swipes);
    RUN(Leaving_five_things_loses_no_memory);
    RUN(Tracing_the_spiral_to_the_end_gives_a_reaction_and_moves_on);
    RUN(Lifting_the_finger_keeps_what_is_traced);
    RUN(The_spiral_forgives_a_small_slip_and_waits_after_a_large_one);
    RUN(The_spiral_has_no_short_cuts);
    RUN(A_finger_on_the_dot_does_not_press_the_controls);
    RUN(The_spiral_follows_the_finger_smoothly);
    RUN(The_spiral_stands_still_while_it_is_covered);
    RUN(The_spiral_works_without_memory_for_its_picture);
    RUN(One_hue_makes_the_colours_of_the_examples);
    RUN(Text_can_be_read_in_every_colour);
    RUN(Dragging_previews_a_colour_and_changes_nothing);
    RUN(Only_keep_it_changes_the_colours);
    RUN(Keep_it_colours_what_opens_and_is_remembered);
    RUN(Seven_days_unlock_the_colours);
    RUN(Every_screen_follows_the_colour);
    RUN(Every_state_of_a_screen_follows_the_colour);
    RUN(An_alarm_shows_at_once_and_can_be_ended_over_everything);
    RUN(What_changes_below_takes_no_finger_off_the_ringing_buttons);
    RUN(Opening_and_closing_200_times_loses_no_memory);
    RUN(Only_one_screen_and_overlay_ever_existed);
    RUN(Only_leaks_count_as_leaks);  /* Last, because it leaks */

    lv_mem_monitor_t heap;
    lv_mem_monitor(&heap);
    printf("LVGL heap peak %.1f of %.0f KB\n", heap.max_used / 1024.0, heap.total_size / 1024.0);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
