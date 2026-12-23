/**
 * Screens and states the PC renderer can show. Add one row per Figma frame.
 * For a state, put the screen in that state after opening it:
 *
 *   static lv_obj_t * now_playing_paused(void)
 *   {
 *       open(&ui_NowPlayingScreen);
 *       ui_NowPlayingScreen_set_playing(false);
 *       return lv_scr_act();
 *   }
 *   { "NowPlayingScreen", "paused", now_playing_paused },
 *
 * Also define do-nothing versions of the callbacks declared in main/ui/ui_events.h
 * here; the real ones live in main/impl.
 */
#include "ui_sim.h"
#include "ui.h"
#include "screens/ui_CurvedTitleTestScreens.h"

void ui_event_opened(void) {}

static lv_obj_t * open(const ui_screen_t * screen)
{
    ui_init();
    ui_open_now(screen);
    return lv_scr_act();
}

/* Only the title of each frame. Their references are the Figma frames with the rest painted in the background colour */
static lv_obj_t * title_cover_flow(void) { return open(&ui_CurvedTitleTestScreens[0]); }
static lv_obj_t * title_to_do(void) { return open(&ui_CurvedTitleTestScreens[1]); }
static lv_obj_t * title_mood_intro(void) { return open(&ui_CurvedTitleTestScreens[2]); }
static lv_obj_t * title_mood_picker(void) { return open(&ui_CurvedTitleTestScreens[3]); }
static lv_obj_t * title_messages(void) { return open(&ui_CurvedTitleTestScreens[4]); }
static lv_obj_t * title_relax_start(void) { return open(&ui_CurvedTitleTestScreens[5]); }

static lv_obj_t * welcome(void) { return open(&ui_WelcomeScreen); }
static lv_obj_t * clock_screen(void) { return open(&ui_ClockScreen); }
static lv_obj_t * quick_settings(void) { return open(&ui_QuickSettingsScreen); }

/* Below an overlay, so that the layers of a real screen are not compared with the overlay's */
static void create_nothing(lv_obj_t * screen) { (void)screen; }
static const ui_screen_t EMPTY = { .name = "Empty", .create = create_nothing };

static lv_obj_t * message(const char * title, const char * text, const char * button, const char * cancel)
{
    lv_obj_t * screen = open(&EMPTY);
    ui_MessageDialog_open(&(ui_message_t){ .title = title, .text = text, .button = button, .cancel = cancel });
    return screen;
}

/* In Figma. The other states have no frame of their own */
static lv_obj_t * message_error(void)
{
    return message("No SD card", "Put in a card to play music. The radio, alarms and to-dos still work.", "OK", NULL);
}

static lv_obj_t * message_confirm(void)
{
    return message("Factory reset?", "This erases your settings, Wi-Fi, alarms and to-dos. Music on the SD card stays.",
                   "Erase", "Cancel");
}

static lv_obj_t * message_short(void) { return message("Can't play", "Yellow", NULL, NULL); }

static lv_obj_t * message_four_lines(void)
{
    return message("Can't play this song", "The file is damaged or has a format that this speaker does not know. The next song plays now.",
                   NULL, NULL);
}

static lv_obj_t * message_too_long(void)
{
    return message("A title that is much too long for one line",
                   "Café del Mar – Ångström über Zürich, with a name so long that even four lines are not enough to show "
                   "all of it, because somebody put the whole story of the album in the file name",
                   "Understood, thanks", "Not now, maybe later");
}

const ui_scenario_t ui_scenarios[] = {
    { "WelcomeScreen", "default", welcome },
    { "CurvedTitle", "cover_flow", title_cover_flow },
    { "CurvedTitle", "to_do", title_to_do },
    { "CurvedTitle", "mood_intro", title_mood_intro },
    { "CurvedTitle", "mood_picker", title_mood_picker },
    { "CurvedTitle", "messages", title_messages },
    { "CurvedTitle", "relax_start", title_relax_start },
    { "ClockScreen", "default", clock_screen },
    { "QuickSettingsScreen", "default", quick_settings },  /* Placeholder, so it is not in screens.json yet */
    { "MessageDialog", "error", message_error },
    { "MessageDialog", "confirm", message_confirm },
    { "MessageDialog", "short", message_short },
    { "MessageDialog", "four_lines", message_four_lines },
    { "MessageDialog", "too_long", message_too_long },
    { 0 }
};
