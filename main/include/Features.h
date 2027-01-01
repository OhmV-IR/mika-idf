/**
 * What the options of main/Kconfig.projbuild mean for features that share something. The build includes this at the start
 * of every file of main, so that an #if on an option that nobody defined cannot leave something out without a word.
 *
 * An option itself is used as `#if CONFIG_MIKA_RADIO`. main/features.cmake leaves out the files of what is off.
 */
#pragma once
#include "sdkconfig.h"

// The home screen is NowPlayingScreen, otherwise ClockScreen
#if CONFIG_MIKA_MUSIC || CONFIG_MIKA_RADIO
#define FEATURE_PLAYBACK 1
#else
#define FEATURE_PLAYBACK 0
#endif

// The alarm service, which also has the timer
#if CONFIG_MIKA_ALARMS || CONFIG_MIKA_TIMER
#define FEATURE_RINGING 1
#else
#define FEATURE_RINGING 0
#endif

#define FEATURE_SOUND (FEATURE_PLAYBACK || FEATURE_RINGING)

// KeyboardScreen, for whatever is typed on the device
#if CONFIG_MIKA_WIFI || CONFIG_MIKA_TODO || CONFIG_UI_KEYBOARD_TEST
#define FEATURE_KEYBOARD 1
#else
#define FEATURE_KEYBOARD 0
#endif
