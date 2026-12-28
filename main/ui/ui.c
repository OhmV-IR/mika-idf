#include "ui.h"

#include <string.h>

#include "screens/ui_CurvedTitleTestScreens.h"

/* Every screen, so that it can be opened by name and tested. The pages of SettingsScreen are in its own list. */
static const ui_screen_t * const SCREENS[] = {
    &ui_WelcomeScreen,
    &ui_NowPlayingScreen,
    &ui_ClockScreen,
    &ui_Screensaver,
    &ui_QuickSettingsScreen,
    &ui_KeyboardScreen,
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
    &ui_WifiStatusScreen,
    &ui_BluetoothAddScreen,
    &ui_BluetoothStatusScreen,
    &ui_PhoneSetupScreen,
    &ui_AlarmRepeatScreen,
    &ui_AlarmListScreen,
    &ui_AmPmScreen,
    &ui_DateYearScreen,
    &ui_DateMonthScreen,
    &ui_DateDayScreen,
    &ui_LowBatteryScreen,
    &ui_ToDoScreen,
    &ui_PlaylistsScreen,
    &ui_LibraryScreen,
    &ui_LibraryFolderScreen,
    &ui_CoverFlowScreen,
    &ui_AppMenuScreen,
    &ui_AppMenuPage2,
    &ui_TimerSetScreen,
    &ui_SleepTimerScreen,
    &ui_TimerHoursScreen,
    &ui_TimerMinutesScreen,
    &ui_TimerSecondsScreen,
    &ui_TimerRunningScreen,
    &ui_RingingScreen,
    &ui_UploadScreen,
    &ui_RadioStationsScreen,
    &ui_MoodIntroScreen,
    &ui_MoodAskedScreen,
    &ui_MoodPickerScreen,
    &ui_MoodChartScreen,
    &ui_MessagesScreen,
    &ui_ColorPickerScreen,
    &ui_CalendarScreen,
    &ui_WeatherScreen,
    &ui_WeatherSettingsScreen,
    &ui_WeatherPlaceScreen,
    &ui_WeatherCityScreen,
    &ui_RelaxStartScreen,
    &ui_RelaxBreatheScreen,
    &ui_RelaxSpiralScreen,
    &ui_RelaxFiveThingsScreen,
    &ui_RelaxColorsScreen,
    &ui_RelaxNumbersScreen,
    &ui_RelaxSquiggleScreen,
    &ui_RelaxEndScreen,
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
    ui_open_now(&ui_NowPlayingScreen);  /* Home */
    ui_screen_forget_history();         /* Nothing goes back to WelcomeScreen */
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
        /* It takes the message's place, so above it did not open */
        ui_open(&ui_LowBatteryScreen);
        wait(WAIT_FOR_SLIDE_MS);
        ui_close_message();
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
