/**
 * @file ui.h
 * Entry point for the LVGL UI. Include this from application code and from screens.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

#include "ui_events.h"
#include "ui_relax.h"
#include "ui_screen.h"
#include "ui_theme.h"
#include "components/ui_comp.h"
#include "components/ui_CheckRow.h"
#include "components/ui_CurvedTitle.h"
#include "components/ui_NumberPicker.h"
#include "components/ui_QrCode.h"
#include "components/ui_RelaxControls.h"
#include "components/ui_Spiral.h"
#include "components/ui_TimerMark.h"
#include "components/ui_WifiSignal.h"
#include "components/ui_SettingsList.h"
#include "components/ui_WifiRow.h"

/* Screens. Also add each one to SCREENS in ui.c, or to PAGES in ui_SettingsScreen.c */
#include "screens/ui_AboutScreen.h"
#include "screens/ui_AlarmHourScreen.h"
#include "screens/ui_AlarmListScreen.h"
#include "screens/ui_AlarmMinuteScreen.h"
#include "screens/ui_AlarmRepeatScreen.h"
#include "screens/ui_AmPmScreen.h"
#include "screens/ui_AppMenuScreen.h"
#include "screens/ui_CalendarScreen.h"
#include "screens/ui_BluetoothDevicesScreen.h"
#include "screens/ui_BluetoothStatusScreen.h"
#include "screens/ui_ClockScreen.h"
#include "screens/ui_ClockSettingsScreen.h"
#include "screens/ui_ColorPickerScreen.h"
#include "screens/ui_CoverFlowScreen.h"
#include "screens/ui_DateScreens.h"
#include "screens/ui_DisplaySettingsScreen.h"
#include "screens/ui_KeyboardScreen.h"
#include "screens/ui_KeyboardTestScreen.h"
#include "screens/ui_LibraryScreen.h"
#include "screens/ui_LicencesScreen.h"
#include "screens/ui_MessageDialog.h"
#include "screens/ui_MessagesScreen.h"
#include "screens/ui_MessagesSettingsScreen.h"
#include "screens/ui_MoodChartScreen.h"
#include "screens/ui_MoodIntroScreen.h"
#include "screens/ui_MoodPickerScreen.h"
#include "screens/ui_NowPlayingScreen.h"
#include "screens/ui_PhoneSetupScreen.h"
#include "screens/ui_PlaylistsScreen.h"
#include "screens/ui_QuickSettingsScreen.h"
#include "screens/ui_RelaxStartScreen.h"
#include "screens/ui_RelaxBreatheScreen.h"
#include "screens/ui_RelaxSpiralScreen.h"
#include "screens/ui_RelaxFiveThingsScreen.h"
#include "screens/ui_RelaxColorsScreen.h"
#include "screens/ui_RelaxNumbersScreen.h"
#include "screens/ui_RelaxSquiggleScreen.h"
#include "screens/ui_RelaxEndScreen.h"
#include "screens/ui_RadioStationsScreen.h"
#include "screens/ui_RingingScreen.h"
#include "screens/ui_SettingsScreen.h"
#include "screens/ui_SettingsTestScreen.h"
#include "screens/ui_SoundSettingsScreen.h"
#include "screens/ui_StorageScreen.h"
#include "screens/ui_TimerCustomScreens.h"
#include "screens/ui_TimerRunningScreen.h"
#include "screens/ui_TimerSetScreen.h"
#include "screens/ui_TimezoneScreen.h"
#include "screens/ui_ToDoScreen.h"
#include "screens/ui_UploadScreen.h"
#include "screens/ui_WeatherScreen.h"
#include "screens/ui_WeatherSettingsScreens.h"
#include "screens/ui_WelcomeScreen.h"
#include "screens/ui_LowBatteryScreen.h"
#include "screens/ui_WifiListScreen.h"
#include "screens/ui_WifiStatusScreen.h"

/* Images, drawn straight from flash */
LV_IMG_DECLARE(ui_img_color_gradient);
LV_IMG_DECLARE(ui_img_color_preview);
LV_IMG_DECLARE(ui_img_mascot1);
LV_IMG_DECLARE(ui_img_mascot2);
LV_IMG_DECLARE(ui_img_mascot3);
LV_IMG_DECLARE(ui_img_mascot4);
LV_IMG_DECLARE(ui_img_mascot5);
LV_IMG_DECLARE(ui_img_mascot_connected);
LV_IMG_DECLARE(ui_img_mascot_small);
LV_IMG_DECLARE(ui_img_mascot_settings);
LV_IMG_DECLARE(ui_img_mascot_alarm);
LV_IMG_DECLARE(ui_img_mascot_timer);
LV_IMG_DECLARE(ui_img_mascot_tiny);
LV_IMG_DECLARE(ui_img_speech_bubble);
LV_IMG_DECLARE(ui_img_speech_bubble_mood);
LV_IMG_DECLARE(ui_img_todo_bubble);
LV_IMG_DECLARE(ui_img_todo_mascot);
LV_IMG_DECLARE(ui_img_hello_bubble);
LV_IMG_DECLARE(ui_img_mascot_stars);
LV_IMG_DECLARE(ui_img_mascot_playlists);
LV_IMG_DECLARE(ui_img_bubble_playlists);
LV_IMG_DECLARE(ui_img_bubble_messages);
LV_IMG_DECLARE(ui_img_mascot_star);
LV_IMG_DECLARE(ui_img_speech_bubble_wide);
LV_IMG_DECLARE(ui_img_relax_colours);          /* The whole screen: 253 KB */

/* Icons, one colour each. Set it with img_recolor */
LV_IMG_DECLARE(ui_img_about);
LV_IMG_DECLARE(ui_img_add);
LV_IMG_DECLARE(ui_img_bedtime);
LV_IMG_DECLARE(ui_img_bluetooth);
LV_IMG_DECLARE(ui_img_bluetooth_large);
LV_IMG_DECLARE(ui_img_brightness);
LV_IMG_DECLARE(ui_img_cancel);
LV_IMG_DECLARE(ui_img_chevron);
LV_IMG_DECLARE(ui_img_clock);
LV_IMG_DECLARE(ui_img_color_lock);
LV_IMG_DECLARE(ui_img_cross);
LV_IMG_DECLARE(ui_img_delete);
LV_IMG_DECLARE(ui_img_display);
LV_IMG_DECLARE(ui_img_forget);
LV_IMG_DECLARE(ui_img_headphones);
LV_IMG_DECLARE(ui_img_headphones_large);
LV_IMG_DECLARE(ui_img_headphones_small);
LV_IMG_DECLARE(ui_img_hide);
LV_IMG_DECLARE(ui_img_keyboard);
LV_IMG_DECLARE(ui_img_menu_alarm);
LV_IMG_DECLARE(ui_img_menu_calendar);
LV_IMG_DECLARE(ui_img_menu_colours);
LV_IMG_DECLARE(ui_img_menu_cover_flow);
LV_IMG_DECLARE(ui_img_menu_messages);
LV_IMG_DECLARE(ui_img_menu_mood);
LV_IMG_DECLARE(ui_img_menu_playlists);
LV_IMG_DECLARE(ui_img_menu_radio);
LV_IMG_DECLARE(ui_img_menu_relax);
LV_IMG_DECLARE(ui_img_menu_settings);
LV_IMG_DECLARE(ui_img_menu_songs);
LV_IMG_DECLARE(ui_img_menu_timer);
LV_IMG_DECLARE(ui_img_menu_todo);
LV_IMG_DECLARE(ui_img_menu_upload);
LV_IMG_DECLARE(ui_img_menu_weather);
LV_IMG_DECLARE(ui_img_messages);
LV_IMG_DECLARE(ui_img_mood_missed);
LV_IMG_DECLARE(ui_img_mood_sad_33);
LV_IMG_DECLARE(ui_img_mood_sad_54);
LV_IMG_DECLARE(ui_img_mood_sad_78);
LV_IMG_DECLARE(ui_img_mood_neutral_33);
LV_IMG_DECLARE(ui_img_mood_neutral_54);
LV_IMG_DECLARE(ui_img_mood_neutral_78);
LV_IMG_DECLARE(ui_img_mood_happy_33);
LV_IMG_DECLARE(ui_img_mood_happy_54);
LV_IMG_DECLARE(ui_img_mood_happy_78);
LV_IMG_DECLARE(ui_img_pause);
LV_IMG_DECLARE(ui_img_playing);
LV_IMG_DECLARE(ui_img_play);
LV_IMG_DECLARE(ui_img_radio);
LV_IMG_DECLARE(ui_img_radio_large);
LV_IMG_DECLARE(ui_img_repeat);
LV_IMG_DECLARE(ui_img_lock);
LV_IMG_DECLARE(ui_img_quick_wifi);
LV_IMG_DECLARE(ui_img_relax_leave);
LV_IMG_DECLARE(ui_img_relax_skip);
LV_IMG_DECLARE(ui_img_return);
LV_IMG_DECLARE(ui_img_save);
LV_IMG_DECLARE(ui_img_sd_card);
LV_IMG_DECLARE(ui_img_shift);
LV_IMG_DECLARE(ui_img_show);
LV_IMG_DECLARE(ui_img_shuffle);
LV_IMG_DECLARE(ui_img_skip_next);
LV_IMG_DECLARE(ui_img_skip_previous);
LV_IMG_DECLARE(ui_img_sound);
LV_IMG_DECLARE(ui_img_stop);
LV_IMG_DECLARE(ui_img_storage);
LV_IMG_DECLARE(ui_img_tick);
LV_IMG_DECLARE(ui_img_todo_weee);
LV_IMG_DECLARE(ui_img_unread);
LV_IMG_DECLARE(ui_img_volume_off);
LV_IMG_DECLARE(ui_img_volume_up);
LV_IMG_DECLARE(ui_img_weather_clear_day);
LV_IMG_DECLARE(ui_img_weather_clear_night);
LV_IMG_DECLARE(ui_img_weather_partly_day);
LV_IMG_DECLARE(ui_img_weather_partly_night);
LV_IMG_DECLARE(ui_img_weather_cloudy);
LV_IMG_DECLARE(ui_img_weather_fog);
LV_IMG_DECLARE(ui_img_weather_rain);
LV_IMG_DECLARE(ui_img_weather_snow);
LV_IMG_DECLARE(ui_img_weather_thunder);
LV_IMG_DECLARE(ui_img_wifi);
LV_IMG_DECLARE(ui_img_wifi_dot);
LV_IMG_DECLARE(ui_img_wifi_inner_arc);
LV_IMG_DECLARE(ui_img_wifi_large);
LV_IMG_DECLARE(ui_img_wifi_outer_arc);
LV_IMG_DECLARE(ui_img_wifi_small_dot);
LV_IMG_DECLARE(ui_img_wifi_small_inner_arc);
LV_IMG_DECLARE(ui_img_wifi_small_outer_arc);

/* Sets up the theme and screen manager, and opens WelcomeScreen. */
void ui_init(void);

/* What the device shows when nothing else is opened */
#if FEATURE_PLAYBACK
#define UI_HOME ui_NowPlayingScreen
#else
#define UI_HOME ui_ClockScreen
#endif

/* Call once, when the device has got ready: leaves WelcomeScreen for the home screen. */
void ui_startup_done(void);

/* Opens a screen by name, for example "ClockScreen", without sliding. Returns false if there is
 * no such screen. Used for device screenshots. */
bool ui_show_screen(const char * name);

#ifdef UI_SIM
/* For tests: every screen, counted from 0. NULL after the last one */
const ui_screen_t * ui_test_screen(size_t i);
#endif

#if defined(UI_SIM) || CONFIG_UI_SCREENSHOT
/* For tests: slides every screen open and closed again this many times, and returns true if none of them leaks.
 * extra is one more screen to include, or NULL. wait must keep LVGL running for that long.
 * blocks: how many allocations in the LVGL heap were never freed.
 * bytes: how much less of it is free. A few are normal, because memory in more pieces needs more bookkeeping. */
bool ui_test_open_close(int times, const ui_screen_t * extra, void (*wait)(uint32_t ms),
                        int32_t * blocks, int32_t * bytes);

/* For measuring: slides between two full screens and back this many times. See ui_screen_watch for picture and slide */
void ui_test_slides(int times, void (*wait)(uint32_t ms), void (*picture)(bool starts), void (*slide)(bool starts));
#endif

#ifdef __cplusplus
}
#endif
