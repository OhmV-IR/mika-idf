# Screens

Status: work packages created in OpenProject (project `mika-idf`). Figma is the source of truth for layout; this list
only names and describes. Epics are explained in [feature-design.md](feature-design.md).

- **Drawn in Figma** (35): one LVGL ticket each.
- **Not drawn yet** (9): one Figma ticket and one LVGL ticket each.

## Drawn in Figma

Figma: the design file on the Education account, page `Main`, read 2026-12-22. The OpenProject tickets link to each frame.
It replaces the older `ESP32-Test` file; node IDs are unchanged. Frames have the
names below. The two Messages frames are one screen with two states, named `MessagesScreen:messages` and `MessagesScreen:empty`.

| Name | Epic | Figma node | Description |
|---|---|---|---|
| `QuickSettingsScreen` | 1 | 134:254 | Swipe-down pop-up: volume with mute, brightness and a Wi-Fi shortcut. The space at the top is for Bluetooth and charging later |
| `SettingsScreen` | 1 | 58716:285, 58716:338, 58716:391 | List of settings pages: Wi-Fi, display, sound, clock, storage, about. States: `top`, `scrolled`, `end`. Example pages: `display` (58716:444), `about` (58716:473). Built without a frame, from the same rows: `StorageScreen`, `DimAfterScreen`, `TurnOffAfterScreen`, `LicencesScreen` and `LicenceScreen` |
| `KeyboardScreen` | 1 | 134:251 | On-screen keyboard for Wi-Fi passwords and to-do items. Figma shows only the capitals. The prompt, typed text, lowercase, digits, symbols and show / hide button are in the code |
| `MessageDialog` | 1 | 58713:235, 58713:244 | Shared pop-up for errors and confirmations: title, a message of up to 4 lines (about 90 characters), one or two buttons. States: `error`, `confirm` |
| `LowBatteryScreen` | 1 | 58713:255, 58713:264 | Warning before the device shuts itself down. States: `warning`, `shutting-down` |
| `WifiListScreen` | 1 | 58730:458, 58730:468, 58730:531 | Networks with signal strength, lock and saved status. States: `scanning`, `list`, `empty`. The bin on a saved network asks before it forgets: `MessageDialog:forget-network` (58730:575) |
| `WifiStatusScreen` | 1 | 58730:538, 58730:550, 58730:559 | Joining a network. States: `connecting`, `connected`, `failed`. `failed` says why: "Wrong password" / "Check it and try again.", "Not found" / "Is it on and nearby?", or "No internet" / "Is the router online?". Limits: title 240 px, message one line of 280 px. After a wrong password, "Retry" asks for it again on `KeyboardScreen` |
| `WelcomeScreen` | 2 | 129:273 | Handwritten "hello" shown at startup |
| `NowPlayingScreen` | 2 | 129:266 | Home. Title, album art, controls with shuffle and repeat, and progress. Drawn playing; the hidden `PlayButton` layer is for paused |
| `CoverFlowScreen` | 2 | 129:259 | Swipeable album covers |
| `PlaylistsScreen` | 2 | 129:271 | List of playlists, which are SD card folders *(purpose assumed)* |
| `ClockScreen` | 2 | 129:270 | Time with the star-catching mascots; the screensaver |
| `ToDoScreen` | 2 | 134:252 | Daily checklist |
| `AlarmHourScreen` | 1 | 129:268 | Alarm step 1: pick the hour. Also used to set the clock by hand. Figma shows no next or cancel: tap the box or swipe left for next, swipe right to cancel |
| `AlarmMinuteScreen` | 1 | 129:269 | Alarm step 2: pick the minute, 00 to 59, with leading zeros. Also used to set the clock by hand. Goes on and back like `AlarmHourScreen` |
| `TimezoneScreen` | 1 | 58735:483, 58735:595, 58735:707, 58735:794, 58736:619 | Choose a time zone by hand: automatic, or a region and then a city, each with its current time. States: `regions`, `regions-by-hand`, `cities`, `cities-chosen`, `cities-long-title`. Rows are `TimezoneRow` (58735:482), whose description says how it behaves. In LVGL also `TimezoneCitiesScreen`, the cities of a region |
| `ClockSettingsScreen` | 1 | 58768:836 | The Clock page of settings: the time zone (two lines, leads to `TimezoneScreen`), the time, the date and the 24-hour switch. The time and date show `--:--` and `--` while the clock is unknown |
| `AmPmScreen` | 1 | 58768:889 | Setting the clock by hand: AM or PM, after `AlarmHourScreen` and `AlarmMinuteScreen`. A tick on the present one. Left out with the 24-hour display |
| `DateYearScreen` | 1 | 58768:963 | Setting the date by hand, step 1: the year, 2026 to 2099. Goes on and back like `AlarmHourScreen`. In LVGL the three date screens are `ui_DateScreens.h`. The frame shows 2025 left of 2026; the device shows 2099 there, because the numbers wrap |
| `DateMonthScreen` | 1 | 58768:931 | Step 2: the month, 01 to 12 |
| `DateDayScreen` | 1 | 58768:947 | Step 3: the day, only those that the month has |
| `AlarmRepeatScreen` | 2 | 134:253 | Alarm step 3: AM/PM and repeat days. The ticked box on the right finishes. Figma shows nothing chosen: the chosen one of AM and PM has a box around it, like the number on the pickers, and a ticked day has a filled circle |
| `ColorPickerScreen` | 3 | 129:261 | Colour gradient for choosing a colour *(purpose assumed)* |
| `MessagesScreen` | 3 | 129:257, 129:258 | Encouragement and reminders. States: `messages`, `empty` |
| `MoodIntroScreen` | 3 | 129:263 | "It will only take 1 minute" prompt |
| `MoodPickerScreen` | 3 | 129:262 | Sad, neutral or happy face |
| `MoodChartScreen` | 3 | 129:264 | The week's moods, one face per day |
| `RelaxStartScreen` | 3 | 129:260 | "Ready to relax", tap to start |
| `RelaxSpiralScreen` | 3 | 129:251 | Trace the spiral with your finger |
| `RelaxColorsScreen` | 3 | 129:252 | Name all the colours in a vivid image |
| `RelaxBreatheScreen` | 3 | 129:253 | Breathe in and out with moving waves |
| `RelaxFiveThingsScreen` | 3 | 129:254 | Name 5 things you can see |
| `RelaxNumbersScreen` | 3 | 129:255 | Find the numbers 1 to 10 |
| `RelaxSquiggleScreen` | 3 | 129:256 | Follow the squiggle with your mind |
| `ChargingScreen` | 4 | 129:267 | Ring showing charge progress and battery % |

## Not drawn yet

| Name | Epic | Description |
|---|---|---|
| `AppMenuScreen` | 2 | All features, opened by the button |
| `LibraryScreen` | 2 | Scrolling list of songs |
| `RadioStationsScreen` | 2 | Saved stations |
| `UploadScreen` | 2 | Upload address, QR code and PIN |
| `AlarmListScreen` | 2 | All alarms with on / off switches |
| `RingingScreen` | 2 | Stop and snooze. States: `alarm`, `timer` |
| `TimerSetScreen` | 2 | Presets and custom time |
| `TimerRunningScreen` | 2 | Time left, pause and cancel |
| `BluetoothDevicesScreen` | 4 | Scan, pair and connect, with headphone battery |

Weather and calendar (Epic 3) appear on the original quick settings design, kept as the frame
`QuickSettingsScreen original (Epic 3)` (58698:251). It still uses Apple's fonts, so do not import it. Decide then whether
they get their own screens.

## Style for new screens

- All frames are 360 x 360. Keep content inside the circle.
- Text is Mogra, 12 px or more: black, or the Figma variable `text blue` (`#435998`) for titles and secondary text.
- Use the sizes and colours in `main/ui/ui_theme.h`, which already exist as LVGL fonts and styles.
- Give every layer that matters a real name, because `ui-check` skips default ones such as `Rectangle 1`.
- Put a rotated or flipped layer in an upright frame that has the real name, or its position is imported wrongly.
- Shared components, below the screens on the page: `CheckRow` (58698:324) for lists with ticks, `Keyboard` (58698:452) and
  `VerticalSlider` (58698:526).
- Settings pages are lists of `SettingsRow` (58716:282), which has the styles `open`, `switch`, `slider` and `value`. Its
  description in Figma gives the sizes and says how rows move at the round edge. In LVGL: `ui_SettingsList.h`.
- Lists of networks use `WifiRow` (58730:457) and `WifiSignal` (58730:405). Their descriptions say how they behave.

Not named, and not prepared for import: `Screen 16` (129:265), which looks blank; `Screen 26 - Mmmm` (129:272), which seems
to offer a choice of timer or alarm; a loose draft message, an alarm icon, two dots, and the "Hello" font samples.

## Fonts

| Font | Used for | Action |
|---|---|---|
| **Mogra Regular** | Nearly all text | Converted in 12 sizes. From [Google Fonts](https://fonts.google.com/specimen/Mogra) |
| **Festive Regular** | "hello" on `WelcomeScreen` | Converted at 78.75 px. From [Google Fonts](https://fonts.google.com/specimen/Festive) |
| SF Pro, SF Compact | Only the kept copy of the original quick settings | Do not use. Apple licenses them for Apple platforms |
| Roboto | A leftover number scroller | Not needed; use Mogra |
| About 30 script fonts | Loose "Hello" samples | Not needed |

Curved titles use an extra Mogra font of 56 px that has only their letters. "Adding a screen" in
[feature-design.md](feature-design.md) explains it.

The `.ttf` files and their licences are in `main/ui/fonts/`, with `make_fonts.py`, which converts them for LVGL and is
where to add a size. The fonts have the accented letters of European languages, but no Greek, Cyrillic or Asian ones, so
a song title in those shows boxes.
