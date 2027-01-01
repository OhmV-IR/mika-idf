# Feature design: portable music speaker

Status: work packages created in OpenProject (project `mika-idf`).

Board details and pins are in [hardware.md](hardware.md). Screens are listed in [screens.md](screens.md).

## Epics

| Epic | Contents |
|---|---|
| **1. Device foundation** | Drivers working and fixed, plus the settings that use them: Wi-Fi, clock, volume, brightness, storage, power |
| **2. Primary features** | Music from SD card, now playing, web radio, uploads, app menu, to-do, alarm, timer, clock, screensaver |
| **3. Secondary features** | USB or battery indicator, mood, messages, relax, colours, weather, calendar, Spotify, AirPlay, phone app, wireless updates (low priority) |
| **4. Hardware modifications** | Bluetooth audio, USB power sensing and charging screen, extra buttons |

## Decisions made

| Topic | Decision |
|---|---|
| Board | V1, confirmed by its PCM5101A chip |
| Selling | No, personal project. The GPL-3.0 audio library can stay |
| Battery | Protected 3.7 V cell, 2000 mAh or more, rated for 2 A charging |
| Hardware changes | Anything needing one goes in Epic 4 |
| Bluetooth audio | Epic 4, using an added original ESP32 |
| Radio | Web radio over Wi-Fi |
| Volume | Software slider only |
| Speaker | Stereo mixed down to mono |
| Navigation | Now playing is home. Swipe down for quick settings. The button opens the app menu |
| Playlists | A playlist is a folder on the SD card |
| Quick settings | A small pop-up: volume, brightness and Wi-Fi, and Bluetooth on a device with the added chip. Charging status joins when supported |
| Button | Single press: app menu. Double: play / pause. Long: screen on / off |
| Battery % | A rough figure in Epic 2. The charging screen stays in Epic 4 |
| User data format | LittleFS, because the slide switch can cut power in the middle of a save |
| Automatic sleep | None at first, apart from low battery, so alarms and timers always work. Measure battery life, then decide |
| Time zone | Looked up online, which shares the device's internet address with an outside service. Can be set by hand |
| ESP-IDF version | v5.5.6 everywhere |
| Storage | Music lives only on the SD card. Settings and small user data live in internal flash and survive flashing |
| To-dos | Ticks clear at midnight, items stay |
| Errors | Keep working where possible and show a clear message |
| Missing screens | Drawn in Figma first, then built in LVGL, as two separate tickets |

## Workflow for screens

1. **Figma ticket** (only for screens not drawn yet): create the 360 x 360 frame, reusing the existing style.
2. **LVGL ticket:** build it with the `figma-to-lvgl` skill and check it with `ui-check`. Blocked by the Figma ticket.
3. The feature behind the screen has its own ticket.

## Epic 1: Device foundation

### App structure

Services do the work and publish events; screens show state and send commands. Only the UI task touches LVGL.

| Service | Responsibility |
|---|---|
| Audio | Playback, queue, volume. One active source at a time, so other sources and outputs can be added later |
| Library | SD card scan, song tags, album art |
| Network | Wi-Fi, saved networks, upload page |
| Power | Battery reading, low-battery shutdown |
| Input | Button and gestures |
| Display | Brightness, idle timer, screensaver |
| Clock | Time, time zone, alarms, timer |
| Mood | When to ask for a mood, and the mood of each day |
| Settings | Saved preferences, written a few seconds after the last change |
| Mailbox | The messages that the device leaves, and the days in a row that the to-do list was finished |
| Weather | The weather now, and the place that it is for |
| Bluetooth | The added Bluetooth chip: pairing, connecting, and moving the sound to headphones and back |
| Calendar | The next events of an online calendar |
| System | How full the storage is, and the factory reset |

**Adding a service.** Clock (`main/impl/ClockService.cpp`) is the shortest example.

1. Write `main/include/<Name>Service.h` and `main/impl/<Name>Service.cpp` with a `bool <Name>_Start()`. It sets up its
   hardware, starts a task with `Service_StartTaskInPsram` if it needs one, and returns false if the service cannot work.
   `main/include/Services.h` says which tasks need `Service_StartTask` instead.
2. Add it to `SERVICES` in `main/main.cpp`, after the services it needs. They start in that order, and one that
   fails is logged and skipped, so check that yours copes when one it uses is missing.
3. Add its events to `main/include/Events.h`, and publish them with `Events_Publish`.
4. To show an event on a screen, add it to the inbox in `main/impl/UiTask.cpp` and pass it to the screen in `Show`
   there. That runs on the UI task, the only one that may call LVGL. When a screen opens, `Show` is called with the
   newest event of every type, so the screen starts with current values.
5. A command from a screen is also an event, which only the service that carries it out receives. That service has an
   `EventInbox` of its own and waits in `Receive`, so the screen never waits for the work.

An `EventInbox` can safely be a static variable at the top of a file, and one there misses no events. Other global
variables are constructed before FreeRTOS runs and in no fixed order between files, so their constructors must not
publish events, use a lock or driver, or start a task. Do that in `<Name>_Start` instead.

I2C devices are read and written with `I2C_Read` and `I2C_Write`, never with `Wire`, which mixes up reads from two tasks.
Code that uses only standard C++, like the events, can be tested on the PC in `tests/`.

**Showing a message.** Any task can call `Message_Show` to show an error, or `Message_Ask` to ask a question, whose answer
arrives as an event. `main/include/Messages.h` has an example. Messages wait in a queue, repeats are merged, and each
shows as `MessageDialog` on top of whatever is open, which stays as it was. An error closes by itself after 4 seconds plus
0.07 for each letter. A question waits for its answer. Only something that opens later, such as an alarm, covers a message.
Showing a message wakes the screen, but does not keep it on. While the screen is off, an error's time stands still, and it
starts again when the screen wakes. A finger that was there when the screen dimmed, turned off or woke answers nothing.

**Adding a setting.** A setting is one line in `main/include/Settings.h`, with its type (`IntSetting`, `BoolSetting` or
`TextSetting`), key, default and range. That file also explains how settings behave.

- The service that uses it applies `Get()` when it starts, and again after each `EVENT_SETTING` about it. Whoever changes
  it, such as a slider's function in `main/impl`, only calls `Set`, which is quick enough for the UI task.
- `Events_Latest` knows only the setting that changed last. A screen that shows settings needs all of them filled in from
  `Get()` when it opens, in `ui_event_opened` in `main/impl/UiTask.cpp`.
- Each setting is stored on its own, so a power cut can keep one change and lose another made at the same time. Put
  values that belong together, such as a network's name and password, in one `TextSetting`.
- Settings are for choices. A value that keeps changing by itself would hold up the writing of all of them.
- Values are never logged, because they can be passwords. Keep it that way.

**Playing sound.** `main/include/AudioService.h` plays a file, the built-in test sound or any other `AudioSource`, one at a
time. Sources go through `AudioEngine`, which mixes them to mono, applies the volume and fades, to an `AudioOutput`.

- **A new source** is an `AudioSource` that you pass to `Audio_Play`. It can calculate its sound, as `TestSound.cpp` and
  the alarm's `AlarmSound.cpp` do. One that must be heard also while muted says how loud with `MinimumVolume`.
- **Web radio** is `main/include/RadioService.h`. Its stream and the files share one decoder, in `AudioFile.cpp`.
  Playing anything else stops the radio, and starting the radio stops what else plays.
- **Outputs** are an `AudioOutput`: the speaker, and Bluetooth headphones while they are connected. Both are in
  `AudioService.cpp`. A source that must be heard without wearing headphones, such as an alarm, says so with `OnlyOnSpeaker`.
- The volume is `SETTING_VOLUME`, or `SETTING_HEADPHONES_VOLUME` for headphones, with `SETTING_MUTED` to mute both.
  `Audio_VolumeSetting` is the one of where the sound goes now. Its upper limit is `LIMIT_DB` in `AudioEngine.cpp`.
- The sound settings page has `SETTING_BASS`, `SETTING_MID` and `SETTING_TREBLE` (-6 to 6 dB, split at 300 and 3000 Hz)
  and `SETTING_VOLUME_LIMIT`, where the volume stops. The engine applies them to every source. Nothing goes above the
  limit, which is never above `LIMIT_DB`. So that a changed tone cannot clip, it turns the whole sound down as far as
  needed: hardly at a low volume, and at the limit by 6 dB for bass at +6 dB, and never by more than 11 dB.
- To check the speaker by ear, flash the firmware that `sdkconfig.audio-test` describes. It goes through the test step by
  step on the screen. The last step needs a file on the SD card, from `python tools/audio_test/make_right_wav.py E:/`.

**Adding a screen.** `main/ui/screens/ui_ClockScreen.c` is an example that shows a live value and pictures. The screen
manager is described in `main/ui/ui_screen.h`.

1. Write `main/ui/screens/ui_<Name>.h` and `.c`, where `<Name>` is the Figma frame's name. Define a
   `const ui_screen_t ui_<Name>` with the name and a `create` function. `create` gets an empty object of 360 x 360 that
   already has the background colour, and adds the content to it.
2. Include the header in `main/ui/ui.h` and add the screen to `SCREENS` in `main/ui/ui.c`. That lets `ui-check`, device
   screenshots and the open and close test find it.
3. Open it with `ui_open(&ui_<Name>)`. Swiping right goes back, as does `ui_back()`. `ui_replace` opens it in place of the
   present screen instead, with a fade. A screen that uses swipes itself sets `swipe`. Swiping down opens quick settings
   from every screen, apart from widgets that keep drags (see below).
4. For live values, write a function such as `ui_<Name>_set_time`, which starts with
   `if(!ui_is_open(&ui_<Name>)) return;`, and call it from `Show` in `main/impl/UiTask.cpp`.
   Something that must move smoothly can instead ask for its value with an LVGL timer, as `TimerRunningScreen` does.
5. A button calls a function declared in `main/ui/ui_events.h` and implemented in `main/impl`, which publishes a command
   event.
6. If `create` starts a timer, set `destroy` and delete the timer there. Widgets are deleted for you.
7. A feature that the user opens goes in the app menu: add one line to `ENTRIES` in
   `main/ui/screens/ui_AppMenuScreen.c`, with its name, the Figma layer's name, its icon and its screen. The icons of all
   planned features are there, and the order is that of the design. Every screen needs a way back.

Things to know:

- **Overlays** are the same with `.overlay = true`. An overlay is shown on top of the current screen and closed by
  swiping up. If its background is see-through, such as for a dialog, it appears at once instead of sliding.
- **Colours, text styles and fonts** are in `main/ui/ui_theme.h`, which says how to add one. A new font size also goes
  in `main/ui/fonts/make_fonts.py`.
- **The colour that the user chose** needs no work: a screen that takes its colours from `ui_colors` and the shared styles
  has it, because screens are created each time they open. So never write a colour of the design with `lv_color_hex`. If
  Figma has one that `ui_colors` lacks, add it there. Icons are `a8` images with `img_recolor`. `check.py --test` opens
  every screen in three other colours and fails if one still has an original colour. To see a screen in another colour,
  call `ui_theme_set` with a hue in its scenario in `tools/ui_check/scenarios.c`, as `AppMenuScreen:theme-rose` does.
- **Curved titles** that follow the round edge, on `CoverFlowScreen`, `ToDoScreen`, `MoodIntroScreen`, `MoodPickerScreen`,
  `MessagesScreen` and `RelaxStartScreen`: `ui_CurvedTitle_create` in `main/ui/components/ui_CurvedTitle.h`, with the
  position and size of the text-path layer in Figma. `main/ui/screens/ui_CurvedTitleTestScreens.c` has the call for each
  of these. The title is drawn once, into about 6 KB of PSRAM that is freed with the screen, and follows theme changes. Its
  font holds only the letters of existing titles: add a new title to `CURVED_TITLES` in `main/ui/fonts/make_fonts.py` and
  run `python main/ui/fonts/make_fonts.py 56`. `ui-check` fails if a letter is missing; the device then shows it straight.
- **Dragging:** a widget that is dragged, such as a slider or an area to draw on, needs
  `lv_obj_clear_flag(widget, LV_OBJ_FLAG_GESTURE_BUBBLE)`, or a drag also counts as a swipe. It then keeps every drag
  that starts on it or on anything inside it, also at the top edge. When it covers the whole screen, as on
  `RelaxSpiralScreen` and `ColorPickerScreen`, no swipe works there: neither back nor quick settings. Give such a screen
  another way out, such as a button that calls `ui_back()`. Relax activities get `RelaxControls` for this.
- **Asking for text:** `ui_KeyboardScreen_open` shows the on-screen keyboard over the current screen, and calls a function
  with the text when the user confirms. `main/ui/screens/ui_KeyboardScreen.h` has an example.
- **Picking a number:** `ui_NumberPicker_create` in `main/ui/components/ui_NumberPicker.h` is a row of numbers to drag, for
  any range, which starts again after the last number. `AlarmHourScreen` is an example.
  `ui_AlarmTime_open` in `main/ui/screens/ui_AlarmMinuteScreen.h` asks for an hour and then a minute, on these two
  screens. They go on with a tap on the box or a swipe to the left outside the numbers.
  `ui_Alarm_open` in `main/ui/screens/ui_AlarmRepeatScreen.h` asks for a whole alarm: the time, then AM / PM and days.
- **Ticking lines:** `ui_CheckRow_create` in `main/ui/components/ui_CheckRow.h` is one line of a checklist.
- `ui_forget` takes a screen out of the way back, such as a question that is answered. `MoodPickerScreen` is an example.
- After `ui_open` or `ui_back`, the screen that called it may no longer exist, so return without touching its widgets.
- A touch that is going on when an overlay or a message opens or closes is ignored until the finger is lifted.
- A read of the touch panel can fail. The finger then stays as it was for up to 100 ms of failing reads, and counts as
  lifted if they go on. `Touch_Read_Finger` in `components/Touch_CST816` does this, and logs how many reads failed, at
  most every 10 seconds. Where a wrong tap does harm, see how `MessageDialog` also waits before a finger counts as lifted.
- Swipes, opening and closing are tested with `python tools/ui_check/check.py --test`.

**Adding a settings page.** `SettingsScreen` lists the pages in `PAGES` in `main/ui/screens/ui_SettingsScreen.c`.

1. Write the page like any other screen, such as `ui_StorageScreen.c`. If it is a list, make it with
   `main/ui/components/ui_SettingsList.h`, which has the title, the rows, the slider and the scrolling of the design. For
   a list of hundreds of rows, use `ui_SettingsList_add_details`, whose rows take little of LVGL's heap.
2. Include its header in `main/ui/ui.h`, and add one line to `PAGES`: its label, the row's name in Figma, its icon and the
   screen. The order is Wi-Fi, Bluetooth, Display, Sound, Clock, Messages, Storage, About. Do not add it to
   `SCREENS` too. Screens that open from the page, such as a list of networks, do go there.
3. If it shows settings, fill them in from `Show_Settings` in `main/impl/UiTask.cpp`.

The app menu opens the settings. `sdkconfig.settings-test` builds firmware that starts with a button for them, and shows
what is stored in flash.

**Making a feature optional.** Anything that a device can do without gets an option under "Mika features" in
`main/Kconfig.projbuild`, on by default. [configuration.md](configuration.md) lists them.

1. Add the option, with `depends on` for what it needs, and a help text that says what is different without it.
2. List the files that only this feature needs in `main/features.cmake`. They are then not built when it is off.
3. Wrap each use in other files in `#if CONFIG_MIKA_<NAME>`, in code of main/, `tests/` and `tools/ui_check`. One that was
   forgotten does not link, so it cannot be missed. A setting of the feature goes inside such an `#if` too. Never reuse
   the name of a setting or file of a feature that can be off, because what older firmware saved is still there.
   `main/include/Features.h` is part of every file, and has names for what several features share.
4. Where many files ask the feature something, give its header inline functions for when it is off, as at the end of
   `main/include/RadioService.h`.
5. Add it to `sdkconfig.minimal` and to the list in `docs/configuration.md`. CI builds that firmware. To see the screens
   without the feature, see `tools/ui_check/sim/features.c`.

**Licences.** Settings show the licence of every font and library under About. After adding or updating one, build the
firmware and run `python main/ui/licences/make_licences.py`. It says so if a library in the firmware has no entry yet.

**Screen memory.** LVGL has 32 KB for widgets, of which the shared styles and the screen manager use about 2.5 KB. The
screen manager creates a screen when it opens and destroys it when it closes. What slides is a picture of each screen,
kept in 506 KB of PSRAM, because two screens never exist at once. Artwork is compiled into flash and read from there
directly, so it does not need to be copied into RAM. Album art is decoded into PSRAM and only the visible covers are kept.

**Slide speed.** Measured on the board with 40 slides between `WelcomeScreen` and `ClockScreen`, before and after ticket 1287:

| | Before | After |
|---|---|---|
| Frames in a slide of 250 ms | 8.0 | 13.2 |
| Making the pictures of the two screens, before the slide | 64 ms | 48 ms |
| One frame | 34.3 ms | 19.6 ms |
| of which drawing the two pictures | 18.5 ms | 8.7 ms |
| of which swapping the bytes of each pixel, which the display needs | 3.9 ms | 2.8 ms |
| of which waiting for the display | 4.3 ms | 2.2 ms |
| of which between frames: touch, events and the 5 ms pause in `loop()` | 7.7 ms | 6.0 ms |
| Sending a frame, mostly at the same time as the drawing | 11.5 ms | 8.5 ms |

Copying the pictures out of PSRAM takes 4.4 ms of the drawing. To measure again, flash a build with
`CONFIG_UI_SCREENSHOT=y` and run `python tools/ui_check/check.py --slides --device --port COM4`. A screen with more to
draw takes longer to make a picture of, but its slide has as many frames. The display is sent to without waiting for its
sync signal (GPIO18), so a frame can be shown while it is half replaced.

**Internal memory.** The log says how much is free after startup, and again after each check for internet. The largest users
are the sound buffers (48 KB), the two drawing buffers (51 KB), LVGL's widgets (32 KB) and the stacks of the tasks that
make sound, use Wi-Fi, read the button, watch the power, or write flash (for settings, a factory reset and storage). The
other services have their stack in PSRAM, 68 KB in all. Wi-Fi adds buffers and a stack of about 30 KB in all (calculated),
and keeps the rest in PSRAM: see `sdkconfig.defaults`. Memory for something big belongs in PSRAM, with `heap_caps_malloc`
and `MALLOC_CAP_SPIRAM`.

### Storage

- `idf.py flash` leaves the 512 KB storage partition alone, so **the normal flash command preserves user data**.
- `idf.py erase-user-data` erases only that partition.
- The factory reset in settings erases that partition and the one of NVS, and restarts once both are done. Both are really
  erased, because otherwise passwords could still be read from the chip. Every Wi-Fi network is forgotten first, so that
  none is saved while it is going on. A power cut before the end leaves a working device with a part of its data, so reset
  it again. ESP-IDF keeps the radio's calibration in NVS too, and makes it again when it is missing.
- Settings and Wi-Fi networks go in NVS (20 KB), which normal flashing already preserves.
- To-dos, alarms, radio stations and similar go in the storage partition as small files. Save and load them with
  `Storage_Save` and `Storage_Load` from `main/include/Storage.h`. An interrupted save keeps the previous version.
- The partition is formatted only when it is blank or damaged beyond use. After a failed read, too little memory or a
  firmware downgrade, the device runs without it, erases nothing, and tries again at the next start.
- `idf.py erase-flash` still wipes everything. A smaller partition is not used until its size is restored or it is erased.
  A larger one works at its old size. After moving its start, run `idf.py erase-user-data`: see the README.

### Wi-Fi

- Scan, choose a network, type the password, and get a clear result: connected, wrong password, not found, or no internet.
- Remembers 8 networks and joins the strongest one. A ninth replaces the one unused for longest. Networks can be forgotten.
- Runs in the background. After losing the network it searches after 1 second, then 5, 10, 20, 40, 80 and 160, and then every
  5 minutes. Without internet it stays on the network and checks again after the same times.
- To check for internet, it opens a small test page of Cloudflare, or of Google if that fails, each time it joins a network.
- `WifiListScreen` lists the networks, and opens from the settings and from the Wi-Fi symbol in quick settings. It scans
  every 10 seconds while the screen is on, and its rows stay as they are while it is touched or scrolls. Open and saved
  networks join with one tap. After a wrong password, Retry brings the keyboard back with what was typed.
- The services use `main/include/WifiService.h`, which explains how to join and list networks. Screens ask through
  `main/ui/ui_events.h`.
- To join a network without the screens, open `idf.py monitor` and type `wifi`, which lists the commands. Passwords are not
  shown. `CONFIG_WIFI_COMMANDS=n` leaves this out.
- **Limits:** 2.4 GHz only (iPhone hotspots need "Maximize Compatibility"). No hotel-style login pages or company
  networks that need a username. Typing on a 1.85" keyboard needs an early usability test.

### Wi-Fi setup from a phone

- "Use phone", the first row of `WifiListScreen`, opens `PhoneSetupScreen`. The device makes its own network and shows a
  QR code for it. A phone that scans the code joins, and the page to choose a network and type its password opens by
  itself. No app is needed. If the page does not open, the screen shows the address to type.
- The page opens by itself because the device answers every name that the phone looks up with its own address, and sends
  every other page to its own. Phones look for such a page when they join a network.
- The device's network stays on while the device joins the chosen one, so the page can tell that a password was wrong and
  ask again. It ends once the network let the device in, when the screen closes, and after 5 minutes without use. The
  internet is checked after that, as for any network. While it is on, the device is on no other network.
- **Who can see the password:** the page is plain HTTP, because browsers trust no certificate that the device could have.
  The radio between the phone and the device is encrypted (WPA2) with a password that is new each time and only on the
  screen, and one phone can join. So the password can only be read by somebody who saw the screen and also recorded the
  radio nearby at that moment. The page never shows a saved password or which networks are saved.
- `main/include/SetupService.h` is for screens. `setup on` in the test commands does the same without the screen.
- To try the page on a PC, with pretended networks: see `tests/setup_host.cpp`.
- **Limits:** the device and the phone share one channel, so the phone may lose the device's network for a moment while it
  joins a network on another channel. The page waits for it, and says to look at the screen if it does not come back.
  A network whose name is not UTF-8 text can only be joined on the device.

### Clock

- Syncs with `pool.ntp.org` after connecting and then every hour, and stores UTC in the RTC chip, which sets the system
  time after a restart. A chip that does not answer is logged and tried again. The device works without it, but then
  does not know the time after a restart until it syncs.
- `main/include/ClockService.h` describes how services and screens use the time. There are no clock events until the time can
  be trusted. The system time is always UTC; only what people see is local time.
- Finds the time zone from the internet connection's location, with a manual override. Handles daylight saving: see
  "Time zone" below.
- The time and date can be set by hand on the Clock page of settings, with the alarm's hour and minute pickers, AM / PM,
  and pickers for the year, month and day. It counts until the next sync. While the time is unknown, the page asks for
  both before it sets the clock. `main/include/LocalTime.h` says what a time means that daylight saving skips or repeats.
- A time set by hand while there is no time zone stays on the screen when one is chosen or found, also after a restart:
  the RTC chip keeps that it was set so, and it is turned into UTC then. A sync replaces it, as any time set by hand.
- **Limit:** without a rechargeable RTC battery, the time is lost when power is removed, until the next sync.

### Time zone

- `main/include/TimeZoneService.h` describes it, and has the zones by region and city, the choice and setting it.
- Automatic is the default: looked up after the first connection since the start, then once a day. After a failure the
  last zone is kept, and it is tried again after 1 minute, then twice as long each time, up to an hour. A zone chosen by
  hand always wins, and then nothing is looked up.
- Chosen by hand on `TimezoneScreen`, which gets each city's time from `TimeZone_SecondsAhead`, through the functions in
  `main/ui/ui_events.h` that `main/impl/ui_zones.cpp` has. The Clock page of settings leads to it.
- Times are shown in 12 or 24 hours after `SETTING_HOUR_24`, which the switch on the Clock page changes.
- **Daylight saving rules** are in the firmware (`main/impl/TimeZoneData.cpp`, from tzdata 2026f, released 2026-10-27), so
  clocks change on time without a network. Rules change a few times a year: to update, see
  `tools/timezones/make_zones.py`, and give the new firmware to the device.
- Cuba until March 2027, and Gaza, Hebron and most of Greenland for longer, cannot be written as one rule. Their changes are listed one
  by one, and the service switches them, which needs it to run: a time worked out ahead, such as of an alarm beyond the
  next change, can be an hour off there.
- **Limit:** the zone is that of the internet connection. Behind a VPN, or with some mobile networks, it can be another
  one. Choose it by hand then.

**Lookup service: [ipwho.is](https://ipwho.is)**, by ipwhois.io. It is asked for
`https://ipwho.is/?fields=success,timezone.id`, without a key or account. Its terms, read 2026-12-25:

| Where | What it says |
|---|---|
| [Documentation](https://ipwhois.io/documentation) | The free endpoint costs $0, needs no key, takes HTTPS, allows 1,000 requests a day for each address and allows commercial use. No uptime guarantee |
| [Terms of Service](https://ipwhois.io/terms), last updated 2026-05-21 | Use of the API is granted "for your personal or internal business purposes". No reselling or passing on of the service. Fair use: access can be limited for excessive use. Provided as is. They can change without notice |
| [Privacy Policy](https://ipwhois.io/privacy), last updated 2026-01-18 | Usage data, which may include the IP address, can be kept in log files |

Looked at and not chosen: [ipapi.co](https://ipapi.co/terms/), whose terms forbid keeping its data for more than 24 hours;
[freeipapi.com](https://freeipapi.com), which answers with every zone of the country; and
[GeoJS](https://www.geojs.io/tos/), whose terms do not say that it is free.

### Volume, brightness and quick settings

- One pop-up with volume and brightness sliders, applied live and saved. Includes mute, which changing the volume ends.
  A swipe up closes it, and so does a tap beside the controls. It does not open over the keyboard or a message.
- Its Wi-Fi shortcut is dark when connected, pale when not, fades in and out while joining, and has a red cross after a
  failure or without internet. A tap on it opens the list of networks.
- Brightness has a minimum of about 5%, so the screen cannot be made unreadable. Its steps look even to the eye, so 50%
  is 18% of the light.
- One idle timer dims the screen, turns it off and wakes it. A screen or service that needs the display awake, or must
  be seen while it is off, uses `main/include/DisplayService.h`. The touch that wakes the screen never reaches LVGL.
- The V1 schematic has a small analog volume part (R42). If the speaker is too quiet at full software volume,
  look for it on the board and adjust it once.

### Button

BOOT is the only button firmware can read.

| Press | Action |
|---|---|
| Single | Open the app menu; press again to return to now playing |
| Double | Play / pause |
| Long | Screen on / off |

- Each press is an `EVENT_BUTTON`. The long press already works, and so does the double press, which the player takes.
  The single press goes from `OnEvent` in `main/impl/UiTask.cpp` to `ui_AppMenu_button`. A screen that needs it for
  something else is handled there, not in `Show`, which also gets old events.
- Any press wakes a dimmed or dark screen and does nothing else. So a double press then counts as a single one.
- While something rings, any press snoozes an alarm, so that a sleepy press cannot switch it off for good, and stops a
  finished timer, and does nothing else. `Ringing_Snooze` does both. `InputService` marks such a press with
  `event.button.ringing`; whoever acts on presses must leave a marked one alone.
- To add a button, add it to `Button` in `Events.h` and to `BUTTONS` in `main/impl/InputService.cpp`.

**Limit:** holding BOOT while powering on enters download mode, so the device looks dead until restarted.

### Power

- `EVENT_BATTERY` has the voltage and a rough battery %, which reads high while charging. It is unknown when the
  reading makes no sense, such as with the slide switch off.
- Low battery: `LowBatteryScreen` warns at 20% and at 10%, once each per discharge. The warning stays until a tap or a
  swipe up or right. It takes the place of a message, so the two wait for each other.
- At 3.40 V for half a minute, the device saves the settings, stops playback, uploads and the library scan, closes the
  SD card and enters deep sleep. It waits at most 15 seconds for them, and leaves the card mounted if one is still
  using it. BOOT wakes it. Below 3.60 V it says good night and sleeps again. `main/include/BatteryGuard.h` has the numbers.
- If BOOT still reads as held 10 seconds into the sleep, the device sleeps without it. RESET starts it again, or the slide switch when USB is unplugged.
- Something new that must be saved or closed before a shutdown goes in `Shut_Down` in `main/impl/PowerService.cpp`, and
  something new that uses the SD card goes in `CARD_USERS` there. It also holds a `CardUse` of `main/include/CardUse.h`
  while it has a file or folder open, so that no card is mounted under it.
- The slide switch is the only true off.

### Bluetooth

There is no Bluetooth work in Epic 1. The chip's Bluetooth Low Energy cannot carry audio, and nothing in Epics 1 or 2 uses it.

### Error handling

One shared message pop-up, used everywhere. See "Showing a message" above.

| Problem | Behaviour |
|---|---|
| No SD card, or removed while playing | Stop cleanly and show a message. Radio, to-dos, alarm and clock keep working |
| Unreadable card | Ask for a FAT32 card. Never format automatically |
| Unplayable song | Skip it with a short message; stop after several in a row |
| Wi-Fi lost | Reconnect in the background. SD music is unaffected |
| Station unavailable | Retry a few times, then show a message |
| Clock not set | Show `--:--`, and do not allow alarms |

## Epic 2: Primary features

### Music from the SD card

- FAT32 cards. MP3, AAC, FLAC, WAV, Ogg and Opus.
- Folders are playlists; all songs also appear in one list.
- The scan runs in the background, and its result is saved so startup stays fast.
- Screens and the player use `main/include/LibraryService.h`. Songs can be used as they are found.
- The result is saved on the card, in `/.mika/library.bin`, because 2,000 songs do not fit in the internal storage. It is
  all that the library writes, and it can be deleted: the next start then reads every file again. Only files whose size or
  date changed are read again.
- Hidden and system files and folders, and names that start with a dot, are ignored. A damaged file is left out.
- **Covers:** the picture inside the song file, else an image in its folder named `cover`, `folder`, `front`, `albumart` or
  `album` (`.jpg`, `.jpeg` or `.png`), else a placeholder. Screens use `main/include/CoverService.h` and
  `main/ui/components/ui_Cover.h`. Pictures up to 4096 pixels a side, about 9 megapixels and 10 MB can be used. The
  decoders are our own (`main/impl/JpegDecoder.cpp` and `PngDecoder.cpp`), because those that come with ESP-IDF and
  LVGL cannot read progressive JPEG.

**Player features**

| Feature | Behaviour |
|---|---|
| Play / pause, next, previous | Previous restarts the song after 3 seconds, otherwise goes back one |
| Seek | Drag the progress bar |
| Shuffle | Each song plays once before any repeats |
| Repeat | Off, all, one |
| Queue | Plays the chosen folder or list from the chosen song. "Play next" adds a song |
| Resume | Remembers song, position, shuffle and repeat after a restart, and starts paused |
| End of list | Stops unless repeat is on |
| Sound | Bass, mid and treble, plus a volume cap to protect the speaker |
| Sleep timer | The timer can stop the music instead of ringing, after a time or at the end of the song. See the timer below |

- The player is `main/include/PlayerService.h`: it publishes `EVENT_PLAYER` and takes commands from any task. The sound
  settings are not part of it, and of the sleep timer only stopping after a song.
- A song that cannot be played is skipped with a message, and after 5 in a row the music stops. When the card is removed
  it stops with a message, and a card that is put in is mounted and scanned again, once nothing has a file open any
  more.
- When the radio or another sound starts, the music pauses and keeps its place. A double press plays and pauses, and
  stops and starts the radio while that is what plays.
- Where it was is kept in NVS, in the namespace `player`, not in a setting: the position is saved every 10 seconds while
  playing. After a restart with shuffle on, the order of the other songs is mixed anew.
- The `music` commands of the development build choose what plays too, typed where the `wifi` ones are.
- **Now playing** is the home screen. It shows title, artist, album art, progress, shuffle and repeat, with small battery
  and Wi-Fi icons. Long titles scroll and dragging the progress bar seeks. Without a card or without songs, it says so.
- **Limits:** quieter on battery than on USB. The amplifier cannot be switched off, so faint hiss is possible.
  Check the speaker's label before setting the volume cap.

### Web radio

- Saved station list, played through the normal player. Shows the station and, if sent, the current song.
- Shows "Live" instead of a progress bar. Previous and next change station. No seek, shuffle or repeat.
- Stations are added, changed, reordered, removed, imported and exported on the upload page. A new address is tested by
  playing it silently before it can be saved. The test stops what the speaker plays, and a station that played goes on.
- The list is the file `radio.txt` in user data, one station on a line: the name, a tab and the address.
- Plays MP3 and AAC over HTTP and HTTPS, and playlist links. It does not check the certificate of an HTTPS station.
- After a dropout it connects again, up to 4 times, and waits 3 minutes for lost Wi-Fi to come back.
- `RadioStationsScreen`, from the app menu, plays the station that is tapped, and asks to remove one that is held. Without
  Wi-Fi it leads to the Wi-Fi settings, and without stations to `UploadScreen`.
- `NowPlayingScreen` shows whichever of music and radio played last, also after that stopped, and its buttons steer it.
- The `radio` commands of the development build control it too, typed where the `wifi` ones are.
- **Limits:** needs internet, about 58 MB per hour at 128 kbps. Some stations block other regions or change address.

### Upload page

- A web page served by the device, to add, rename and delete music and cover pictures from a phone or computer on the same
  network. Folders are playlists. It also manages the radio stations and the calendar, with or without an SD card.
- Off until turned on, also after a restart. Screens use `main/include/UploadService.h`, which explains how.
- After the PIN it asks the device what this firmware has (`/api/parts`), and only shows the parts for that.
- Protected by a PIN of 6 digits shown on the device, new each time. After 10 wrong ones none is accepted until uploads
  are turned off and on again.
- It only reaches the music area of the card: no hidden or system entry, nothing whose name starts with a dot, and no other
  kind of file than music, JPG and PNG. Nothing is written over. Deleting a folder keeps what else is in it.
- A file arrives in `/.mika/upload` and is moved into its folder once it is complete and looks like what its name says, so
  a dropped connection leaves no broken song. After a power cut, half a file is deleted, and a file that had arrived but
  was not yet in its folder is moved there. It stays hidden in `/.mika/upload` only if that cannot be done, such as when
  its folder is gone or something of its name is there.
- A request without the right PIN is given up after 10 seconds, so a slow client cannot keep the server from others for
  long, and turning uploads off does not wait for any client.
- The library hears of changes 2 seconds after the last one, see `Library_Rescan`.
- `UploadScreen`, in the app menu, turns it on when it opens and off when it closes. After 10 minutes without use it turns
  itself off, and the screen goes back. The display stays on meanwhile, for reading the address and PIN. `wifi upload on`
  in `idf.py monitor` also turns it on, see Wi-Fi.
- Without Wi-Fi, the device makes its own network, `Mika-upload` (WPA2, a new password each time, at most two devices). It
  first looks for the saved networks. The network belongs to the upload service, so whatever ends uploads ends it too, and
  then the device searches again at once. While it is on, the device joins nothing by itself. It has no internet, so a
  phone may warn about that. The QR code then joins the network, and the address is typed.
- To try the page on a PC, with a folder for the card: see `tests/upload_host.cpp`.
- **Limits:** plain HTTP, so anyone who can listen on the network can read the PIN, the files, and the
  link of a calendar in the moment that it is sent. FAT cannot move a file in
  one step: a power cut in the moment of renaming can leave a song or folder under both its old and new name, and deleting
  one of the two then damages the other. Copy the card's music to a computer before deleting either. After a power cut
  during an upload, start the device once before editing its card on a computer.

### App menu, to-do, alarm, timer, clock

- **App menu:** a grid of the features that exist, nine to a page, opened by the button. The button again, or a swipe
  right on the first page, returns to now playing. Music plays on.
- **To-do:** daily checklist of up to 20 items of 40 characters, edited with the on-screen keyboard. A tap ticks an item,
  holding it changes its text, and clearing the text deletes it. Ticks clear at local midnight, or at the next start if
  the device was off, and never while the time is unknown; a date that moves back clears nothing. The days on which the
  whole list was ticked off are kept for the messages and colours of Epic 3. `main/include/TodoService.h` has the list and
  those days.
- **Alarm:** several alarms with repeat days, stop and snooze. Uses a built-in sound, so it works without an SD card.
- **Timer:** countdown with quick presets (1, 5, 10, 25 minutes) and custom time, pause and cancel. It keeps running
  while other screens are open and shares the alarm's ringing screen. A mark on now playing leads back to it. For at least
  10 minutes after it rang, that mark and `TimerRunningScreen` offer to run it again.
- **Sleep timer:** the same timer with another end, so there is one or the other. While music or the radio plays,
  `TimerSetScreen` has a button "Stop music" to `SleepTimerScreen`: 15, 30 or 60 minutes, a custom time, or the end of the
  song that plays. The sound fades out over the last 20 seconds, so it is silent when the time is up, and then pauses. The
  next time it is as loud as before: the fade is not in the volume setting, so nothing can keep the quiet one. A double
  press then goes on with the same music or station. Nothing rings and the screen stays dark.
- For the end of the song, that is whichever song plays by then, and the player waits at the start of the next one. It can
  be cancelled but not paused. The radio has no songs that end, and starting it cancels this. A song whose length is not
  known stops at its end without fading.
- An alarm is as loud as ever during the fade and after it. If the sleep timer ends while something rings, the music stays
  off afterwards.
- **Limits:** alarms and timers cannot ring when the slide switch is off or the battery is flat.

`main/include/AlarmService.h` describes how screens set alarms and the timer, and stop or snooze what rings.

- Up to 10 alarms, kept in `alarms.txt` in the storage partition. They ring at local time: one in the hour that daylight
  saving skips rings when the clock jumps, and one in the repeated hour rings once.
- An alarm that was due while the device was off, or the time unknown, is told in a message and not rung. While it runs,
  one that a correction of the clock skips by up to 10 minutes still rings.
- After a change of time zone, an alarm rings the next time the clock there shows its time, and a move west never
  reports one as missed that was not due. A move east can skip past one, which then counts as above.
- The timer and a snooze are lost at a restart.
- Ringing beeps quietly at first and louder over 30 seconds, at least at volume 50 also while muted, unless the volume
  limit is lower. Music and radio wait, and go on afterwards.
- `RingingScreen` covers everything while something rings, also a message, and leaves what it covers as it was. It has
  Snooze and Stop for an alarm and Stop for the timer; when both ring, the alarm's two buttons with the title "Alarm and
  timer". The screen is as bright as the brightness setting. `Update_Ringing` in `UiTask.cpp` opens and closes it.
- `AlarmListScreen`, in the app menu, shows the alarms by the time of day and how long until the next one, also a snoozed
  one. A tap changes an alarm, which also turns it on, holding it asks whether to delete it, and its switch turns it on or
  off. `AlarmList.cpp` gives the screen its alarms and carries out what it asks for.

### Screensaver

- After 20 seconds idle: dimmed `ClockScreen`. After 5 minutes: backlight off, music continues. Both can be changed.
- Any touch or button press wakes it, and that first touch does nothing else.
- It is `ui_Screensaver`, which covers what was open without closing it, so waking shows that as it was, also a list's
  scroll position. A message stays above it. `UiTask.cpp` opens it when the display dims and closes it when it wakes.
- It does not appear while the screen is kept awake with `Display_KeepAwake`. An open keyboard does that, for up to 15
  minutes, and so do the upload page while it is on and a relax session. A ringing alarm or timer does it too, with
  `AWAKE_RINGING`, and calls `Display_Wake`. One that is already there when a hold starts stays until something wakes the
  screen.

## Epic 3: Secondary features

| Feature | Notes |
|---|---|
| USB or battery indicator | Prototype first, see below |
| Mood check-in and weekly chart | See "Mood" below |
| Messages | Built-in encouragement and reminders, see "Messages from the device" below |
| Relax activities | See "Relax" below |
| Colour picker and themes | Unlocked by finishing the to-do list, see "Colours" below |
| Weather | See "Weather" below |
| Calendar | See "Calendar" below |
| Spotify, AirPlay | See below |
| Phone app over Bluetooth LE | A separate app project. Remote control only; files stay on Wi-Fi, because Bluetooth LE takes 1 to 2 minutes per song |
| Wi-Fi setup from a phone | A page in the phone's browser, no app: see "Wi-Fi setup from a phone" above |
| Wireless firmware updates | **Low priority.** The flash layout already has two update slots |

### Mood

- Asks once a day: the first time the screen wakes after 18:00 local time, `MoodIntroScreen` opens. It never interrupts
  typing, uploading or ringing, and never asks while the time is unknown. When it could not ask, it tries at the next wake.
- "Not today", or a swipe right, skips the day it asked, also after midnight. The next evening it asks again. "Ask my mood"
  on `MessagesSettingsScreen` turns the question off, and the app menu still opens it.
- The switching on of the device is no wake, but a dimmed screen that lights up is. While uploads are on, they count as
  uploading. A message, the low battery screen or a relax session is not interrupted either, nor are the mood screens
  themselves.
- `main/include/MoodService.h` decides this. It keeps the day that was asked or skipped, and the moods, in `mood.txt`. When
  the question opens, that day counts as asked, also if the user leaves it some other way. A day with a mood is not asked.
- One mood for each local day: sad, neutral or happy. Only today's can be changed, also after "Not today". A tap on a
  face saves it, the mascot reacts for 2.5 seconds, and then the chart opens. A swipe to the side goes on at once. The
  chart then goes back to where the question was opened.
- The day is that of the tap: after midnight it is the new day, whose evening then does not ask. While the date is unknown,
  `MoodPickerScreen` has no faces, says why and offers the clock settings.
- A year of days is kept, which is the last 366 that have a mood, only on the device, in the storage partition. "Clear
  moods" erases all after a confirmation.
- "Mood" in the app menu opens `MoodIntroScreen` until today has a mood, and then `MoodChartScreen`. The intro has "See
  chart" when there is any history.
- The chart shows a week from Monday to Sunday. A swipe left, or "Earlier", goes a week back, and a swipe right comes
  forward again and then leaves. Missed days have a dashed ring, today without a mood has a plus, and future days are
  pale. A tap on today opens `MoodPickerScreen`. "Earlier" is there as long as an earlier day has a mood.
- While the date is unknown, the chart starts at the week of the last mood, with its dates, and has no today.
- "Clear moods" is also the way out when `mood.txt` cannot be read, which otherwise is left as it is and saves nothing.

### Messages from the device

- Built in only: nobody can send one. All wording is in one file, which is easy to edit.
- They make no sound and do not wake the screen. A small mark on `NowPlayingScreen` and on the entry in the app menu
  shows how many are unread. Opening `MessagesScreen` marks them read. One that comes while it is open
  counts as read only once the display is awake and nothing covers the screen.
- The newest 10 are kept, also after a restart, newest first. Each comes at most once for each occasion.

| When | Text |
|---|---|
| The whole to-do list is finished, once a day | "You did your whole to-do list today. Great job! :D" |
| It was finished 7 days in a row, for the first time | "You did your whole to-do list 7 days in a row! Now you can change my colours. Great job. :D", with a button to the colours. It takes the place of the one above |
| Again after every further 7 days in a row | "You did your whole to-do list 7 days in a row, again! Great job. :D" |
| Bedtime, 20:30 unless changed on `MessagesSettingsScreen` | "It is 8:30. You should get ready, so you can have a productive day tomorrow. :)", with the time that was set |
| Thursday at 16:00 | "Hello, you are almost at Friday. Keep up the good work. :0" |

- "Messages" on `MessagesSettingsScreen` turns all of them off. The colours are still unlocked then.
- An occasion that passed while the device was off, or while the time was unknown, is left out. A list that was finished
  shortly before the time became known still gets its message, because its day goes on.
- "Pick a colour" and the wording are in `main/ui/ui_message_texts.h`. `main/include/Mailbox.h` has the exact rules,
  also for a clock that is set forward or back, and `main/include/MailboxService.h` what other code uses. They are kept
  in `mailbox.txt` in the storage partition. Not to be confused with `main/include/Messages.h`, which shows a dialog.
- Turning messages off leaves those that are there, and their marks. Messages stay new on the screen until it closes.

### Relax

- A session is a fixed order: breathe, spiral, five things, colours, numbers, squiggle. It takes about 5 minutes.
- Each activity first shows its instruction, for 4 seconds or until a tap. Then that fades, and `RelaxControls` appear:
  the cross leaves the session, and the arrow skips to the next activity. Five things keeps its text, so there the controls
  appear at once and the first tap already counts.
- Breathe is 5 breaths of 4 seconds in and 6 seconds out. Colours lasts 30 seconds or until a tap, and the squiggle one
  pass of about 40 seconds. The other three go at the user's own pace.
- The spiral is traced from the middle outwards. A dot shows where to go on, also after the finger was lifted. A finger up to
  40 px (5 mm) beside the line still counts, so small slips do no harm. Further off, the line waits.
- It has no sound of its own, and music that plays goes on. Alarms and timers still ring.
- The screen does not dim during a session. After 5 minutes without a touch on an activity that waits for one, the session
  ends by itself, so that a forgotten one cannot drain the battery.
- After the last activity, `RelaxEndScreen` offers to go again. Leaving early goes straight back to where it was opened.
- While an alarm, a message or quick settings covers an activity, or the screen is turned off, the session stands still. The
  5 minutes do not.

`main/ui/ui_relax.h` is the session, and shows what an activity looks like in code. **Adding an activity:**

1. Write it as a screen, as in "Adding a screen". At the end of `create`, call `ui_Relax_begin` with what must fade, the
   function that starts the active phase, and whether it waits for touches. Do not add `RelaxControls`. What moves or ends
   by itself takes its time from `tick`, which stands still with the session. LVGL's timers and animations do not.
2. When it is done, show the reaction, if it has one, and call `ui_Relax_finish`. The next activity opens by itself.
3. Add the screen to `ui.h`, to `SCREENS`, and to `ACTIVITIES` in `main/ui/ui_relax.c`, which is the order. Each
   activity has an option under "Relax" in `main/Kconfig.projbuild`, see "Making a feature optional".
4. In `tools/ui_check/scenarios.c`, `relax_active` opens an activity in its active phase.

The phases and times are in `main/ui/ui_relax_logic.c`, which `tests/relax_tests.cpp` tests.

### Colours

- One hue, chosen on `ColorPickerScreen`, changes the background, titles, buttons and icons of every screen. Black text,
  the mood faces, covers, mascots and the red of errors stay the same.
- The background is that hue at 92% lightness. The dark colour of titles and buttons gets darker until its contrast with the
  background is at least 4.5 to 1, so text can be read in every colour. `ui_theme_colors` in `main/ui/ui_theme.c` has the
  rest, which reproduces the three examples in Figma.
- Dragging anywhere on the gradient previews it on the panel below. "Keep it" applies it to all screens and remembers it,
  "Cancel" keeps the old one, and "Back to original" returns to the colours of Figma.
- Unlocked for good once the whole to-do list was finished 7 days in a row, on any weekdays. Until then
  `ColorPickerScreen:locked` shows how many days in a row there are now. `Mailbox_ColoursUnlocked` and
  `Mailbox_TodoStreak` in `main/include/MailboxService.h` tell both.

### Weather

- `WeatherScreen`, in the app menu, shows the weather now: the place, the sky, the temperature, how old that is, and what
  the mascot makes of it. No forecast. `main/include/WeatherService.h` describes the service behind it.
- **The place** is that of the internet connection, looked up after connecting, once a day and on another network. A tap on
  it leads to `WeatherSettingsScreen`, where a city can be chosen instead by typing its name. It is then kept in the
  settings, and nothing is looked up about the connection. Behind a VPN the automatic place can be wrong, as with the zone.
- Celsius, or Fahrenheit with the switch on `WeatherSettingsScreen` (`SETTING_FAHRENHEIT`).
- **When it is asked for:** after the first connection, and then every 30 minutes. After a failure again after 1 minute, then
  twice as long each time up to 30, and every minute while the screen is open. Joining Wi-Fi again asks at once if the last
  try failed, or if it is another network and the place is automatic.
- **Old data:** the screen always says how old the weather is. From 45 minutes on the mascot also says that it could not
  look. After 24 hours it is no longer shown. Without internet nothing is tried and no message appears.
- It is kept in memory only. Writing it to flash every half hour could disturb sound, for something that is old after a
  restart anyway. The chosen city is written once.
- **Memory:** a request takes about 5 KB of internal memory for about a second, and all of it comes back. The rest,
  such as the 16 KB buffers of the encryption and the task's stack, is in PSRAM. With less than 8 KB free, the request is
  skipped and tried again later. Measured with the real code in Espressif's emulator, where another 6 KB went to the
  packets of its network card. On the board those are Wi-Fi's, which are in PSRAM too. Not measured on the board yet, which
  `python tools/bench/bench.py run 1252` does.
- The task has the lowest priority of all services, because the encryption keeps the processor busy.

**Weather service: [Open-Meteo](https://open-meteo.com)**. It is asked over HTTPS, without a key or account, for
`https://api.open-meteo.com/v1/forecast` with the latitude and longitude, rounded to about a kilometre. Cities are looked up
at `https://geocoding-api.open-meteo.com/v1/search`, with only the name that was typed. Its terms, read 2026-12-27:

| Where | What it says |
|---|---|
| [Terms](https://open-meteo.com/en/terms) | The free service is for non-commercial use, such as private apps without advertisements or subscriptions. Fewer than 10,000 requests a day, 5,000 an hour, 600 a minute and 300,000 a month. This device makes about 50 a day. No guarantee. Logs with the requests, which can have the coordinates, are kept for up to 90 days |
| [Licence](https://open-meteo.com/en/licence) | The data is under CC BY 4.0, and its source must be named next to it. `WeatherScreen` does, and so does "Weather data" under About, which also names [GeoNames](https://www.geonames.org), where the cities are from |

The place of the connection is from the same service as the time zone, [ipwho.is](https://ipwho.is), as
`https://ipwho.is/?fields=success,city,latitude,longitude`. Its terms are under "Time zone".

Looked at and not chosen: [MET Norway](https://api.met.no/doc/TermsOfService), which wants a way to contact the maker in every
request, and that would be public here.

If the device is ever sold, or shows advertisements, another service or a paid plan is needed.

### Calendar

- `CalendarScreen`, in the app menu, shows the next event of today: when, what, and how long until then. `ClockScreen` and
  the screensaver have it in a line below the time, and no line without an event today. Only the time and the name of an
  event are kept, nothing else about it. `main/include/CalendarService.h` describes the service behind it.
- **The link:** there is no account on the device. The user gives it the private link of a calendar, such as the "secret
  address in iCal format" of Google Calendar or a published ICS link of Outlook, on the upload page. Anyone who has that link
  can read the calendar, and the page says so. Only links that start with `https://` or `webcal://` are taken, and both are
  read over HTTPS.
- It is stored in the settings on the device, unencrypted like the Wi-Fi passwords. It is in no message in the log, no screen
  and no answer of the upload page, which only name its server. "Remove" on that page and the factory reset delete it. Someone
  who has a copy of it can still use it, until it is reset in Google Calendar or unpublished in Outlook.
- **Which event:**
  - One that has begun stays until it ends, with the next one of today below it. Of two at the same time it is the one that
    began last.
  - Then the next one that starts today.
  - Then one for the whole day, the shortest first, so a birthday comes before the holidays that it is in. One with a time
    that lasts a day or longer is like these once it has begun.
  - Then "Nothing left today", with the next event of the 14 days after now.
- **When it is read:** every 30 minutes, and sooner after a failure, as the weather. From 45 minutes on the screen
  says how old the events are, and after 24 hours they are no longer shown. They are in memory only, so after a restart they
  come back once there is internet.
- If the server does not know the link any more, or gives something else than a calendar, the events are gone at once and the
  screen asks for a new link. The old one is still tried, at least every 30 minutes, because a server can be wrong.
- **Large calendars:** a link gives the whole calendar each time, also years of it. It is read in pieces of 1 KB and only
  the soonest 128 events of the next 14 days are kept. One of 56 MB was read that way on the PC, with 70 KB of PSRAM. Even a
  file that is made to take much stays below 400 KB. On the device it gives up after 32 MB or 4 minutes. The request takes the same internal memory as one for the
  weather, and the two take turns.
- **Understood:** repeating events by day, week, month and year, also with single ones that were moved, changed or cancelled,
  events for whole days, and all time zones that the firmware or the calendar itself describes, also with the names that
  Outlook gives them.
- **Not understood:** events that repeat every hour or more often, or by the number of a week or day in the year, of which only
  the first time is known. A single change that is marked as one for all later times too (`RANGE=THISANDFUTURE`) counts for that
  one time only. Events that the user declined are shown like others. Emoji are left out of names, and the fonts have no Greek,
  Cyrillic or Asian letters.

Not measured on the board yet, which `python tools/bench/bench.py run 1253` does, with a public calendar.

### Frames that are not used

`Screen 16` and `Screen 26 - Mmmm` in Figma are not built. The first is blank, and the app menu already offers the choice
between timer and alarm of the second.

### USB or battery indicator without soldering

The board has no direct signal for this, but three clues can be combined:

| Situation | Clue |
|---|---|
| Plugged into a computer | The USB port sees the computer (`usb_serial_jtag_is_connected`) |
| Plugged into a wall charger | Many chargers join the two USB data lines together, and firmware can briefly test for that |
| Battery switch off, but running | The battery reading drops to near zero, so power must be from USB |
| Anything else | A sudden rise in battery voltage suggests USB was connected |

This is likely to work for most chargers but not all, for example with charge-only cables. **It starts with a small
prototype on the real board.** The data line test uses very short pulses so fast chargers do not misread it.
If the prototype is unreliable, the indicator waits for the resistor change in Epic 4.

### Spotify and AirPlay scope

Both are possible on this chip. Neither is official, and either could stop working after a change by Spotify or Apple.

| | Spotify Connect | AirPlay 2 |
|---|---|---|
| Best project found | [spotifyesp](https://github.com/abserapiao/spotifyesp) | [airplay-esp32](https://github.com/rbouteiller/airplay-esp32) |
| Activity | Last commit 2026-12-19. The `cspot` library it is built on was last updated in July 2024 | Last commit 2026-11-12 |
| What plays | Spotify only, **Premium required** | Any sound from Apple devices. No Android |
| Fit with our build | Good: ESP-IDF 5.5.6, tested with the same flash and PSRAM sizes | Poor: asks for ESP-IDF 6.1 or later; its display code uses LVGL 9, ours is 8.3 |
| Form | Complete firmware, so the receiver must be extracted | Same |
| Main risks | Memory: it reports only about 58 to 64 KB of internal RAM free *without* our interface. Stores the login unencrypted | Moving ESP-IDF version, and separating it from its own app. Memory use not stated |
| Official route | Closed to individuals | Not researched |
| Licence | GPL-3.0, fine for this project | GPL-3.0, fine for this project |
| Song details on our screen | Not documented, needs checking | Track details are supported; album art not stated |
| **Difficulty** | **High** | **Very high** |
| **Size** | Large: similar to the whole SD card player | Extra large: the above plus an ESP-IDF upgrade |
| Chance of a good result *(judgement)* | Moderate | Low to moderate |

**Recommended approach**
1. A small trial ticket for each: flash the unmodified project onto the board with only the pins changed, and
   listen for dropouts. This is cheap and answers the biggest question.
2. Only if the trial is good, write tickets to integrate it.
3. Try Spotify first. AirPlay is worth it if you mainly use an iPhone, because it covers most of what a Bluetooth
   speaker does without extra hardware.
4. Only one runs at a time, and never alongside SD card or radio playback.

## Epic 4: Hardware modifications

### Bluetooth audio (Bluetooth Classic)

Espressif states that the ESP32-S3 "supports Bluetooth LE only, and does not support Classic Bluetooth or LE Audio",
so this needs an added Bluetooth chip.

**Options compared** (prices seen 2026-12-22, before shipping)

| | Feasycom FSC-BT1026C | KCX_BT_EMITTER | Original ESP32 module |
|---|---|---|---|
| Price | $5.90 | $2.35, plus a separate I2S DAC board | About $3 to $5 |
| Audio connection | Digital (I2S) | Analog only, so it needs the DAC | Digital (I2S) |
| Second firmware to write | No, controlled by text commands | No, text commands | **Yes** |
| Sends to headphones | Yes, per the command guide | Yes | Yes |
| Receives from a phone | Yes, by switching mode | Yes, but as analog output | Yes, by switching mode |
| Headphone battery % | The command guide has an event for it | Not documented | Possible, needs its own trial |
| Codecs | SBC, AAC (aptX needs a licence) | SBC, AAC | SBC |

**Decision: original ESP32.** It is the cheapest digital option and gives full control, at the cost of a second
firmware project. It must be the *original* ESP32: the S2, S3, C3 and C6 versions have no Bluetooth Classic.

**Parts needed**

| Part | Notes |
|---|---|
| ESP32 development board | For the prototype. It has its own USB port and pins, so no adapter board is needed |
| ESP32 module, such as ESP32-WROOM-32E | For the finished device. It has solder pads, so it needs a small adapter board |
| 2x14 connector, 1.27 mm pitch | Fits the board's 28-pin header. On Waveshare's photo of the V1 board that is a socket, which needs a connector with pins. Look at yours before buying |
| Pull-down resistor and power capacitors | Resistor keeps the ESP32 off at startup; follow its datasheet for capacitors |

Leave its programming pins reachable, because its firmware is flashed separately from the main board.

**Wiring** (keep these pins free until then)

| Use | Header pins |
|---|---|
| Power | 3V3 (9 or 10), GND (11 or 12) |
| Audio to the ESP32: clock, word select, data | GPIO1 (15), GPIO6 (21), GPIO7 (23) |
| Commands: TX, RX | GPIO12 (20), GPIO13 (18) |
| ESP32 enable (EN pin) | EXIO7 (24) |
| Audio from the ESP32, only for receiving from a phone | GPIO3 (17). It is a startup pin, so check it is not driven while booting |

**Second firmware**
- Built with ESP-IDF, in its own folder in this repo.
- Receives audio over I2S and streams it to the headphones.
- Takes simple serial commands from the main board (scan, pair, connect, volume, choose mode) and reports status.

Its firmware is in `bluetooth/`, with a [guide to the wiring, flashing and messages](../bluetooth/README.md). On the
screen, everything about it is hidden until the chip has answered once. Then settings and quick settings lead to
`BluetoothDevicesScreen`. `main/impl/HeadphonesList.cpp` tells its screens what the Bluetooth service says.

**Prototype first**, before any case or adapter design. It should prove that music plays without dropouts while Wi-Fi
is on, that pairing works from the main board, and whether real headphones report their battery level.

**Limits**
- Plan on switching between sending and receiving. ESP-IDF's documentation does not say both can run at once.
- SBC is the only codec ESP-IDF v5.5 supports.
- Headphone battery has no documented ESP-IDF event. Reports probably arrive as unrecognised headset commands
  (`ESP_HF_UNAT_RESPONSE_EVT`), which the prototype must confirm.
- Headphone battery works only with headphones that report it.
- Two radios in a small case may interfere, so test the ESP32's position before designing the case.

### USB power sensing and charging screen

- Two resistors from USB_5V (header pin 1) to GPIO9. GPIO9 is not 5 V tolerant, so the divider is required.
- Makes `ChargingScreen` and charging status reliable. "Fully charged" is still inferred from voltage.

### Extra buttons

- Up to three, from EXIO5, EXIO6 and EXIO8 to ground. They already have pull-up resistors.
- They cannot wake the device from deep sleep.

## Open items

| # | Item | Status |
|---|---|---|
| 1 | Figma Education plan | Done. The design file is in the Education team with a Full seat, and reading and writing both work |
| 2 | Font files | Done, see [screens.md](screens.md) |
| 3 | Epic 3 details for mood, messages, relax and themes | Done, see Epic 3 |

## Testing

- Each driver and feature ticket lists what to check on the real board before it is closed.
- Code that does not need the hardware has tests in `tests/`. From that folder: `cmake --workflow --preset test`.
- `python tools/bench/bench.py run <ticket>` does checks on the board without anybody touching it. It builds firmware
  with `CONFIG_BENCH=y`, which takes commands over USB: they put a pretended finger under LVGL and the idle timer, pull
  the button's pin low from inside the chip, and read the settings, events and memory. They also record the sound that
  goes to the speaker, or what the board's own microphone hears. The laptop is the Wi-Fi router. Then the normal
  firmware is put back. The checks are in `tools/bench/checks`. It can't prove what the glass, the button's contacts,
  the colours or flicker are like, and a restart over USB is no power cut.
- Screens are checked against Figma with `ui-check`. `python tools/ui_check/check.py --test` tests swiping between them,
  and that opening and closing each one 200 times loses no memory.
- End of Epic 2: a long playback test with Wi-Fi on and screens changing, watching for dropouts and memory loss.

## Sources

- [Espressif: Bluetooth audio by chip](https://docs.espressif.com/projects/esp-adf/en/latest/solution-center/bluetooth-audio.html)
- ESP-IDF v5.5.4: [A2DP](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32/api-reference/bluetooth/esp_a2dp.html), [hands-free gateway](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32/api-reference/bluetooth/esp_hf_ag.html), [Wi-Fi and Bluetooth coexistence](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/api-guides/coexist.html), [Wi-Fi provisioning](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/api-reference/provisioning/wifi_provisioning.html), [external RAM](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/api-guides/external-ram.html)
- [ETA6098 charger datasheet](https://www.eta-semi.com/wp-content/uploads/2022/03/ETA6098_V1.1.pdf)
- Spotify: [spotifyesp](https://github.com/abserapiao/spotifyesp), [cspot](https://github.com/feelfreelinux/cspot), [official hardware programme](https://developer.spotify.com/documentation/commercial-hardware)
- AirPlay: [airplay-esp32](https://github.com/rbouteiller/airplay-esp32), [squeezelite-esp32](https://github.com/sle118/squeezelite-esp32) (AirPlay 1 only, ESP-IDF 4.4)
- Bluetooth modules: [FSC-BT1026C](https://www.feasystore.com/product/fsc-bt1026c/), [BT1026 command guide](https://document.feasycom.com/docs/audio/BT1026_EN/latest/BT1026_programming_user_guide.html), [KCX_BT_EMITTER](https://store.siqma.com/kcx-bt-emitter.html), [ESP32-WROOM-32D](https://www.lcsc.com/product-detail/C529578.html)
- Figma: [rate limits](https://developers.figma.com/docs/figma-mcp-server/rate-limits-access/), [writing to files](https://developers.figma.com/docs/figma-mcp-server/write-to-canvas/)
- Bluetooth LE speed reports: [esp32.com](https://esp32.com/viewtopic.php?p=134183)
