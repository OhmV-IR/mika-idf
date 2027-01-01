#include "ui.h"

#include <string.h>

#include "screens/ui_CurvedTitleTestScreens.h"

/* Every screen, so that it can be opened by name and tested. The pages of SettingsScreen are in its own list. */
static const ui_screen_t * const SCREENS[] = {
    &ui_WelcomeScreen,
#if FEATURE_PLAYBACK
    &ui_NowPlayingScreen,
#endif
    &ui_ClockScreen,
#if CONFIG_MIKA_SCREENSAVER
    &ui_Screensaver,
#endif
    &ui_QuickSettingsScreen,
#if FEATURE_KEYBOARD
    &ui_KeyboardScreen,
#endif
    &ui_MessageDialog,
    &ui_SettingsScreen,
    &ui_DimAfterScreen,
    &ui_TurnOffAfterScreen,
    &ui_LicencesScreen,
    &ui_LicenceScreen,
    &ui_AlarmHourScreen,
    &ui_AlarmMinuteScreen,
    &ui_TimezoneScreen,
    &ui_TimezoneCitiesScreen,
#if CONFIG_MIKA_WIFI
    &ui_WifiStatusScreen,
#endif
#if CONFIG_MIKA_BLUETOOTH
    &ui_BluetoothAddScreen,
    &ui_BluetoothStatusScreen,
#endif
#if CONFIG_MIKA_PHONE_SETUP
    &ui_PhoneSetupScreen,
#endif
#if CONFIG_MIKA_ALARMS
    &ui_AlarmRepeatScreen,
    &ui_AlarmListScreen,
#endif
    &ui_AmPmScreen,
    &ui_DateYearScreen,
    &ui_DateMonthScreen,
    &ui_DateDayScreen,
#if CONFIG_MIKA_BATTERY
    &ui_LowBatteryScreen,
#endif
#if CONFIG_MIKA_TODO
    &ui_ToDoScreen,
#endif
#if CONFIG_MIKA_MUSIC
    &ui_PlaylistsScreen,
    &ui_LibraryScreen,
    &ui_LibraryFolderScreen,
#endif
#if CONFIG_MIKA_COVER_FLOW
    &ui_CoverFlowScreen,
#endif
    &ui_AppMenuScreen,
    &ui_AppMenuPage2,
#if CONFIG_MIKA_TIMER
    &ui_TimerSetScreen,
#endif
#if CONFIG_MIKA_SLEEP_TIMER
    &ui_SleepTimerScreen,
#endif
#if CONFIG_MIKA_TIMER
    &ui_TimerHoursScreen,
    &ui_TimerMinutesScreen,
    &ui_TimerSecondsScreen,
    &ui_TimerRunningScreen,
#endif
#if FEATURE_RINGING
    &ui_RingingScreen,
#endif
#if CONFIG_MIKA_UPLOAD
    &ui_UploadScreen,
#endif
#if CONFIG_MIKA_RADIO
    &ui_RadioStationsScreen,
#endif
#if CONFIG_MIKA_MOOD
    &ui_MoodIntroScreen,
    &ui_MoodAskedScreen,
    &ui_MoodPickerScreen,
    &ui_MoodChartScreen,
#endif
#if CONFIG_MIKA_MESSAGES
    &ui_MessagesScreen,
#endif
#if CONFIG_MIKA_COLOURS
    &ui_ColorPickerScreen,
#endif
#if CONFIG_MIKA_CALENDAR
    &ui_CalendarScreen,
#endif
#if CONFIG_MIKA_WEATHER
    &ui_WeatherScreen,
    &ui_WeatherSettingsScreen,
    &ui_WeatherPlaceScreen,
    &ui_WeatherCityScreen,
#endif
#if CONFIG_MIKA_RELAX
    &ui_RelaxStartScreen,
#endif
#if CONFIG_MIKA_RELAX_BREATHE
    &ui_RelaxBreatheScreen,
#endif
#if CONFIG_MIKA_RELAX_SPIRAL
    &ui_RelaxSpiralScreen,
#endif
#if CONFIG_MIKA_RELAX_FIVE_THINGS
    &ui_RelaxFiveThingsScreen,
#endif
#if CONFIG_MIKA_RELAX_COLOURS
    &ui_RelaxColorsScreen,
#endif
#if CONFIG_MIKA_RELAX_NUMBERS
    &ui_RelaxNumbersScreen,
#endif
#if CONFIG_MIKA_RELAX_SQUIGGLE
    &ui_RelaxSquiggleScreen,
#endif
#if CONFIG_MIKA_RELAX
    &ui_RelaxEndScreen,
#endif
};
#define SCREEN_COUNT (sizeof(SCREENS) / sizeof(SCREENS[0]))

/* SCREENS, and then the pages of SettingsScreen. NULL after the last one */
static const ui_screen_t * screen_at(size_t i)
{
    return i < SCREEN_COUNT ? SCREENS[i] : ui_SettingsScreen_page(i - SCREEN_COUNT);
}

void ui_init(void)
{
    ui_theme_init();
    ui_screen_init(&ui_QuickSettingsScreen);
    ui_open_now(&ui_WelcomeScreen);  /* Until ui_startup_done() */
}

void ui_startup_done(void)
{
    ui_open_now(&UI_HOME);
    ui_screen_forget_history();  /* Nothing goes back to WelcomeScreen */
#if CONFIG_UI_KEYBOARD_TEST
    ui_open_now(&ui_KeyboardTestScreen);
#endif
#if CONFIG_UI_CURVED_TITLE_TEST
    ui_open_now(&ui_CurvedTitleTestScreens[0]);
#endif
#if CONFIG_UI_SETTINGS_TEST
    ui_open_now(&ui_SettingsTestScreen);
#endif
}

bool ui_show_screen(const char * name)
{
    const ui_screen_t * screen;
    for(size_t i = 0; (screen = screen_at(i)) != NULL; i++) {
        if(strcmp(screen->name, name) == 0) {
            ui_close_screensaver();  /* Or it would hide what was asked for, as would this */
            ui_close_ringing();
            ui_open_now(screen);
            return true;
        }
    }
    return false;
}

#ifdef UI_SIM
const ui_screen_t * ui_test_screen(size_t i) { return screen_at(i); }
#endif

#if defined(UI_SIM) || CONFIG_UI_SCREENSHOT
#define WAIT_FOR_SLIDE_MS 400  /* Longer than a slide */

bool ui_test_open_close(int times, const ui_screen_t * extra, void (*wait)(uint32_t ms),
                        int32_t * blocks, int32_t * bytes)
{
    lv_mem_monitor_t before = {0}, after;
    for(int i = 0; i <= times; i++) {
        const ui_screen_t * screen;
        for(size_t s = 0; (screen = screen_at(s)) != NULL; s++) {
            /* Whichever screen is open, this closes it and opens another */
            ui_open(screen);
            wait(WAIT_FOR_SLIDE_MS);
            ui_close_screensaver();  /* Or it would stay over the next ones, and never be opened again. The same here */
            ui_close_ringing();
        }
        if(extra) {
            ui_open(extra);
            wait(WAIT_FOR_SLIDE_MS);
        }
        ui_MessageDialog_close();
#if CONFIG_MIKA_BATTERY
        /* It takes the message's place, so above it did not open */
        ui_open(&ui_LowBatteryScreen);
        wait(WAIT_FOR_SLIDE_MS);
        ui_close_message();
#endif
        ui_open(SCREENS[0]);  /* Closes the overlay too */
        wait(WAIT_FOR_SLIDE_MS);
        if(i == 0) lv_mem_monitor(&before);  /* The first round may allocate things that are kept */
    }
    lv_mem_monitor(&after);

    *blocks = (int32_t)(after.used_cnt - before.used_cnt);
    *bytes = (int32_t)(before.free_size - after.free_size);
    /* A leak keeps blocks, or makes one grow by at least 4 bytes, the smallest step, every round */
    return *blocks <= 0 && (*bytes <= 0 || *bytes < 4 * times);
}

void ui_test_slides(int times, void (*wait)(uint32_t ms), void (*picture)(bool starts), void (*slide)(bool starts))
{
    ui_open_now(&ui_WelcomeScreen);
    wait(WAIT_FOR_SLIDE_MS);
    ui_screen_watch(picture, slide);
    for(int i = 0; i < times; i++) {
        ui_open(&ui_ClockScreen);
        wait(WAIT_FOR_SLIDE_MS);
        ui_back();
        wait(WAIT_FOR_SLIDE_MS);
    }
    ui_screen_watch(NULL, NULL);
}
#endif
