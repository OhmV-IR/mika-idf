# Screens

Status: work packages created in OpenProject (project `mika-idf`). Figma is the source of truth for layout; this list
only names and describes. Epics are explained in [feature-design.md](feature-design.md).

- **Drawn in Figma** (51): one LVGL ticket each.
- Firmware that leaves features out, see [configuration.md](configuration.md), does not have their screens, and leaves out what
  other screens say of them. Home is then `NowPlayingScreen` while there is music or radio, and `ClockScreen` otherwise.

## Drawn in Figma

Figma: the design file on the Education account, page `Main`, read 2026-12-22. The OpenProject tickets link to each frame.
It replaces the older `ESP32-Test` file; node IDs are unchanged. Frames have the
names below. The two Messages frames are one screen with two states, named `MessagesScreen:messages` and `MessagesScreen:empty`.

| Name | Epic | Figma node | Description |
|---|---|---|---|
| `QuickSettingsScreen` | 1 | 134:254, 58806:1510, 58806:1534 | Swipe-down pop-up: volume with mute, brightness and a Wi-Fi shortcut. States with the added Bluetooth chip: `bluetooth` (also a shortcut to `BluetoothDevicesScreen`, and the rest is a little higher) and `headphones` (the volume is that of the connected headphones, and has their icon). The symbol is pale while Bluetooth is off, fades while it connects, and has a cross if the chip does not work |
| `SettingsScreen` | 1 | 58716:285, 58716:338, 58774:1085, 58806:1627 | List of settings pages: Wi-Fi, display, sound, clock, messages, storage, about. With the added Bluetooth chip also Bluetooth, in second place: `top-with-bluetooth`. Other states: `top`, `scrolled`, `end`. Example pages: `display` (58716:444), `about` (58716:473). Built without a frame, from the same rows: `SoundSettingsScreen`, `StorageScreen`, `DimAfterScreen`, `TurnOffAfterScreen`, `LicencesScreen` and `LicenceScreen` |
| `KeyboardScreen` | 1 | 134:251 | On-screen keyboard for Wi-Fi passwords and to-do items. Figma shows only the capitals. The prompt, typed text, lowercase, digits, symbols and show / hide button are in the code |
| `MessageDialog` | 1 | 58713:235, 58713:244 | Shared pop-up for errors and confirmations: title, a message of up to 4 lines (about 90 characters), one or two buttons. States: `error`, `confirm` |
| `LowBatteryScreen` | 1 | 58713:255, 58713:264 | Warning before the device shuts itself down. States: `warning`, `shutting-down` |
| `WifiListScreen` | 1 | 58730:458, 58790:1118, 58730:531 | Networks with signal strength, lock and saved status. The first row, `UsePhoneRow` (58793:1168), opens `PhoneSetupScreen`; `scanning` and `empty` are drawn without it. States: `scanning`, `list`, `empty`. The bin on a saved network asks before it forgets: `MessageDialog:forget-network` (58730:575) |
| `WifiStatusScreen` | 1 | 58730:538, 58730:550, 58730:559 | Joining a network. States: `connecting`, `connected`, `failed`. `failed` says why: "Wrong password" / "Check it and try again.", "Not found" / "Is it on and nearby?", or "No internet" / "Is the router online?". Limits: title 240 px, message one line of 280 px. After a wrong password, "Retry" asks for it again on `KeyboardScreen` |
| `PhoneSetupScreen` | 3 | 58790:1206, 58790:1215, 58790:1229, 58790:1241 | Wi-Fi setup from a phone. States: `waiting` (the QR code joins the device's own Wi-Fi; its name and password below), `phone-connected`, `joining` (the signal moves), `failed`. `failed` says why: "Wrong password" / "Check it on your phone.", or "Not found" or "No answer" / "Try again on your phone.". Once it worked, `WifiStatusScreen` takes its place. In LVGL, `QrCode` is a real code. Built without a frame: `starting`, which looks like `joining` |
| `WelcomeScreen` | 2 | 129:273 | Handwritten "hello" shown at startup |
| `NowPlayingScreen` | 2 | 129:266, 58756:774, 58756:847, 58762:778, 58806:1560 | Home. Title, album art, controls with shuffle and repeat, and progress. Drawn playing; the hidden `PlayButton` layer is for paused. Radio states: `live` (58756:774: station name, current song, or no line if the station sends none, and "Live" instead of the progress bar; no shuffle or repeat; the centre button stops), `connecting` (58756:847) and `stopped` (58762:778: the centre button plays again; no song line, waveform or "Live". Also after a failure, behind its message). The waveform and speech bubble are decoration. Built without a frame: `paused`, `nothing-playing`, `no-card`, `unreadable-card`, `searching`, `no-songs` and the small battery and Wi-Fi icons. `headphones` (58806:1560): `HeadphonesMark` is left of the cover, or of the picture of the station, while the sound goes to Bluetooth headphones |
| `AppMenuScreen` | 2 | 58757:719, 58799:1358 | All features, opened by the button, as pages of 3 x 3. Swipe left for `page-2`; swipe right is back, from `page-2` to `page-1` and from `page-1` out of the menu. Only features that exist are shown, filling the places in order, so there is one page without dots while there are nine or fewer. States: `page-1` (playlists, songs, cover flow, radio, upload, to-do, alarm, timer, settings), `page-2` (the Epic 3 entries: mood, messages, relax, colours, weather, calendar; it replaces 58788:1300 and 58757:720). The examples `unread` and `theme-rose` are from before there was a weather entry. Entries are `AppMenuEntry` (58757:714), whose description gives the sizes |
| `UploadScreen` | 2 | 58752:643, 58752:650, 58752:661, 58752:670 | Add music from a phone or computer: QR code, address and PIN. States: `ready`, `uploading` (file name, progress, files added), `hotspot` (the QR code joins the device's Wi-Fi; name, password, address and PIN), `no-card`. In LVGL, `QrCode` is a real code for the address or network. Built without a frame: `starting` (looking for Wi-Fi) and `unreadable_card` |
| `CoverFlowScreen` | 2 | 129:259 | Swipeable album covers. An album is a folder of the card with songs. The bar shows which album is in the middle and can be dragged, and a tap on the middle cover plays it. To stay smooth, covers are not scaled as they move: the one nearest the middle is large and the others small |
| `PlaylistsScreen` | 2 | 129:271 | List of playlists, which are SD card folders |
| `LibraryScreen` | 2 | 58759:744, 58759:773, 58759:800, 58759:805, 58759:812, 58759:872, 58764:786, 58764:814 | All songs with title and artist, the playing one marked. States: `list`, `scrolled`, `folder`, `scanning-list` (songs can be played while the scan goes on; no jumping until it ends), `scanning` (none found yet), `empty`, `letters` (jump by letter, from the `A-Z` button; letters without songs are faded), `actions` (long press on a song: "Play next"). The title scrolls with the rows. In `list` the rows end at y 304 and the `A-Z` button below them stays put. A folder's songs are in track order, so for them the title is the folder's name (one line of 140 px, which keeps it inside the round edge, ending in dots) and there is no `A-Z`. Jumps follow the library order: `#` is the top (digits and symbols), and `É` is for every title sorted after Z, such as accented ones. Rows are `SongRow` (58759:743), whose description says how it behaves. Nothing opens a folder's songs yet: `ui_LibraryScreen_open_folder` does that |
| `RadioStationsScreen` | 2 | 58756:665, 58756:754, 58756:761 | Saved stations, the one that the radio is on marked. States: `list`, `empty`, `no-wifi`. Rows are `StationRow` (58756:664), whose description says how it behaves. Not in Figma: holding a station asks to remove it |
| `ClockScreen` | 2 | 129:270, 58799:1394 | Time with the star-catching mascots; the screensaver. State `next-event`: the next event of the calendar in a line below the time, whose name ends in dots if it is long |
| `ToDoScreen` | 2 | 134:252 | Daily checklist. Six lines show, and more scroll. Figma shows nothing ticked and no way to edit: a ticked line has a filled circle, holding a line edits it, and an empty list says "Nothing to do yet" |
| `AlarmHourScreen` | 1 | 129:268 | Alarm step 1: pick the hour. Also used to set the clock by hand. Figma shows no next or cancel: tap the box or swipe left for next, swipe right to cancel |
| `AlarmMinuteScreen` | 1 | 129:269 | Alarm step 2: pick the minute, 00 to 59, with leading zeros. Also used to set the clock by hand. Goes on and back like `AlarmHourScreen` |
| `TimezoneScreen` | 1 | 58735:483, 58735:595, 58735:707, 58735:794, 58736:619 | Choose a time zone by hand: automatic, or a region and then a city, each with its current time. States: `regions`, `regions-by-hand`, `cities`, `cities-chosen`, `cities-long-title`. Rows are `TimezoneRow` (58735:482), whose description says how it behaves. In LVGL also `TimezoneCitiesScreen`, the cities of a region |
| `ClockSettingsScreen` | 1 | 58768:836 | The Clock page of settings: the time zone (two lines, leads to `TimezoneScreen`), the time, the date and the 24-hour switch. The time and date show `--:--` and `--` while the clock is unknown |
| `AmPmScreen` | 1 | 58768:889 | Setting the clock by hand: AM or PM, after `AlarmHourScreen` and `AlarmMinuteScreen`. A tick on the present one. Left out with the 24-hour display |
| `DateYearScreen` | 1 | 58768:963 | Setting the date by hand, step 1: the year, 2026 to 2099. Goes on and back like `AlarmHourScreen`. In LVGL the three date screens are `ui_DateScreens.h`. The frame shows 2025 left of 2026; the device shows 2099 there, because the numbers wrap |
| `DateMonthScreen` | 1 | 58768:931 | Step 2: the month, 01 to 12 |
| `DateDayScreen` | 1 | 58768:947 | Step 3: the day, only those that the month has |
| `AlarmRepeatScreen` | 2 | 134:253 | Alarm step 3: AM/PM and repeat days. The ticked box on the right finishes. Figma shows nothing chosen: the chosen one of AM and PM has a box around it, like the number on the pickers, and a ticked day has a filled circle |
| `AlarmListScreen` | 2 | 58760:777, 58760:799, 58760:806, 58764:842 | All alarms: time, repeat days and an on / off switch, how long until the next one, and an add button, which is the last item of the list. The title and countdown scroll with the rows. The switch takes touches over the full row height in the row's last 96 px. States: `list`, `scrolled`, `empty`, `clock-not-set` (no alarms can be added; the button opens the clock settings). Not in Figma: the alarms are in the order of the time of day, and the countdown reads "Next in 2 days 3 h" from a day on and "No alarm is on" without one. Rows are `AlarmRow` (58760:776), whose description says how it behaves |
| `RingingScreen` | 2 | 58760:814, 58760:823 | An alarm or timer going off. States: `alarm` (large Snooze above Stop) and `timer` (Stop). Any press of the device button snoozes an alarm, so that a sleepy press cannot switch it off for good, and stops a finished timer. When both ring, it shows the `alarm` layout titled "Alarm and timer", which is not in Figma. Swipes do nothing: no back and no quick settings. Only Stop, Snooze or the device button ends it, or else it stops by itself after 10 minutes |
| `TimerSetScreen` | 2 | 58753:644 | Start a timer of 1, 5, 10 or 25 minutes. `Custom` asks for a time from 5 seconds to 24 hours with the shared number picker, so for hours, minutes and seconds; those steps are not drawn. In LVGL they are `TimerHoursScreen`, `TimerMinutesScreen` and `TimerSecondsScreen`, laid out like the date screens. Going on with 24 hours starts the timer at once |
| `SleepTimerScreen` | 2 | none | Not in Figma: laid out like `TimerSetScreen`, with the title "Stop music" and the choices 15 min, 30 min, 1 hour, `End of song` and `Custom`. `End of song` is faded while the radio plays. A button "Stop music" on `TimerSetScreen` leads here. It takes the mascot's place while music or the radio plays |
| `TimerRunningScreen` | 2 | 58753:658, 58753:669 | Time left, with a ring around the edge that drains, pause and cancel. States: `running`, `paused`. Built without a frame: `finished`, after it rang: "0:00", an empty ring, and Close and Again in place of the two buttons, and a sleep timer, which says "until the music stops" or "until this song ends", the latter with only Cancel. `TimerSetScreen` opens this instead while a timer runs or is paused |
| `ColorPickerScreen` | 3 | 129:261, 58776:1018, 58776:1025, 58776:1037 | Choose the colour of the whole device by dragging over the gradient. 129:261 is only the gradient; the states are `opened`, `choosing` (the panel shows the new colours) and `locked` (how many days in a row the to-do list was finished). Examples of other colours: `AppMenuScreen:theme-rose` (58776:1054), `NowPlayingScreen:theme-mint` (58776:1079, whose progress bar lacks its played part, so `ui-check` has no reference of it) and `MoodPickerScreen:theme-amber` (58776:1143) |
| `MessagesScreen` | 3 | 129:257, 129:258, 58774:975 | Encouragement and reminders. States: `messages`, `empty`, `unread` (the new ones are marked, and the one that unlocks the colours has a button to them). It scrolls, with the title. The first two frames have older sample wording. The marks for unread messages: `NowPlayingScreen:unread` (58774:984) and `AppMenuScreen:unread` (58774:1044) |
| `MessagesSettingsScreen` | 3 | 58774:1055 | The Messages page of settings: messages on or off, the mood question on or off, bedtime, and clearing the moods, which asks first: `MessageDialog:clear-moods` (58774:964). With its row, the end of the settings list is `SettingsScreen:end-with-messages` (58774:1085), which replaces the older `end` (58716:391). `top` and `scrolled` are from before it |
| `MoodIntroScreen` | 3 | 129:263, 58773:878, 58773:886 | "It will only take 1 minute" prompt. States: `default` (from the app menu, before there is any history), `asked` (it opened by itself: "Not today") and `from-menu` ("See chart"). A tap anywhere but on the button starts. In LVGL `asked` is a screen of its own, `MoodAskedScreen` |
| `MoodPickerScreen` | 3 | 129:262, 58773:894, 58773:910, 58773:926, 58773:942, 58773:957 | Sad, neutral or happy face. States: `default`, `saved-happy`, `saved-neutral`, `saved-sad`, `change` (today already has a mood) and `no-date` |
| `MoodChartScreen` | 3 | 129:264, 58774:882, 58774:919 | The week's moods, one face per day. States: `default` (a full week, with nothing earlier), `partly` (missed, today and future days) and `earlier` (with its dates) |
| `WeatherScreen` | 3 | 58787:1085, 58787:1107, 58787:1131, 58787:1148, 58787:1167, 58787:1172, 58787:1185, 58787:1192 | The weather now, opened from the app menu. The place at the top leads to `WeatherSettingsScreen`. States: `ready`, `sunny`, `cold-night` (at 0 °C or less the mascot is cold), `old` (says why there is no newer one), `loading`, `no-wifi`, `no-place` (the internet connection does not tell where it is) and `no-answer`. The pictures are the component set `WeatherIcon` (58787:1078), baked at 104 px. The place is at most 144 px wide and ends in dots. Not in Figma: what the mascot says about the other kinds of weather |
| `WeatherSettingsScreen` | 3 | 58788:1056 | The place, and the switch for Fahrenheit. The mascot is right below the rows, as on the next two |
| `WeatherPlaceScreen` | 3 | 58788:1087, 58788:1151 | Where the weather is for. States: `automatic` and `by-hand`, which has a row for the chosen city. "Choose a city" opens `KeyboardScreen` |
| `WeatherCityScreen` | 3 | 58788:1216, 58788:1281, 58788:1286, 58788:1293 | The cities of the name that was typed, up to 8. States: `list`, `searching`, `none` and `no-answer` |
| `CalendarScreen` | 3 | 58799:1179, 58799:1204, 58799:1229, 58799:1255, 58799:1306, 58799:1280, 58799:1331, 58799:1338, 58799:1351, 58799:1428, 58799:1433 | The next event, opened from the app menu. States: `event`, `long-name` (two lines, smaller), `now` (it has begun, with the one after it), `all-day`, `nothing-today` (with the next one after today), `old` (says why there is nothing newer), `not-set-up` and `bad-link` (both lead to `UploadScreen`, whose page takes the link), `no-wifi`, `loading` and `no-answer`. Not in Figma: what it says with nothing in the next 14 days |
| `RelaxStartScreen` | 3 | 129:260 | "Ready to relax", tap to start |
| `RelaxSpiralScreen` | 3 | 129:251, 58775:1006, 58775:1019 | Trace the spiral with your finger, from the middle outwards. States: `default` (the instruction), `tracing`, `done` |
| `RelaxColorsScreen` | 3 | 58775:1051, 58775:1055 | Name all the colours in a vivid image. States: `prompt` (replaces 129:252, whose text is hard to read on the picture), `looking`. The picture is baked, 360 x 360 in RGB565: 259,200 bytes (253 KB) of flash. Its grain hides the steps between the colours of RGB565 |
| `RelaxBreatheScreen` | 3 | 129:253, 58775:976, 58775:991 | Breathe in and out with moving waves. States: `default` (at rest, the instruction), `in`, `out` |
| `RelaxFiveThingsScreen` | 3 | 129:254, 58775:1025, 58775:1042 | Name 5 things you can see, with a tap for each. States: `default` (the instruction), `counting`, `done` |
| `RelaxNumbersScreen` | 3 | 129:255, 58775:1065, 58775:1088 | Find the numbers 1 to 10. States: `default` (the instruction), `finding`, `done` |
| `RelaxSquiggleScreen` | 3 | 129:256, 58775:1111 | Follow the squiggle with your mind. States: `default` (the instruction), `following` |
| `RelaxEndScreen` | 3 | 58775:1125 | The end of a relax session: again, or done |
| `BluetoothDevicesScreen` | 4 | 58806:1218, 58806:1232, 58806:1328, 58806:1340, 58806:1423, 58806:1430, 58806:1444, 58806:1463, 58806:1481 | Bluetooth headphones, on a device with the added chip. States: `off`, `list` (the paired ones; a tap connects them, or shows those that are connected), `scanning`, `found`, `none`, `connecting`, `connected`, `connected-battery-unknown` and `failed`. In LVGL these are three screens: `BluetoothDevicesScreen` (`off` and `list`), `BluetoothAddScreen` (`scanning`, `found` and `none`), which "Add headphones" opens, and `BluetoothStatusScreen` (the others). `failed` says why: "Are they on and nearby?", "Is pairing mode on?" or "They cannot play music.". The bin asks first: `MessageDialog:forget-headphones` (58806:1499). Built without a frame: "Starting...", "The Bluetooth chip does not answer." and "The Bluetooth chip needs new firmware.", laid out like `off`, and a "Scan again" row below what was found, once the scan is over |
| `ChargingScreen` | 4 | 129:267 | Ring showing charge progress and battery % |

Weather and calendar (Epic 3) appear on the original quick settings design, kept as the frame
`QuickSettingsScreen original (Epic 3)` (58698:251). It still uses Apple's fonts, so do not import it. Both got screens of
their own instead. The frame `Option QuickSettingsScreen:next-event` (58799:1406) was another idea for the calendar.

## Style for new screens

- All frames are 360 x 360. Keep content inside the circle.
- Text is Mogra, 12 px or more: black, or the Figma variable `text blue` (`#435998`) for titles and secondary text.
- Use the sizes and colours in `main/ui/ui_theme.h`, which already exist as LVGL fonts and styles.
- Give every layer that matters a real name, because `ui-check` skips default ones such as `Rectangle 1`.
- Put a rotated or flipped layer in an upright frame that has the real name, or its position is imported wrongly.
- Shared components, below the screens on the page: `CheckRow` (58698:324) for lists with ticks, `Keyboard` (58698:452) and
  `VerticalSlider` (58698:526).
- While there is a timer, `NowPlayingScreen` shows `TimerMark` (58753:680): a small ring and the time left. A tap opens
  `TimerRunningScreen`. In LVGL: `ui_TimerMark.h`. Figma does not say where it goes: it is right of the cover, or of
  the picture of a radio station, below the place of `UnreadMark` (58773:867).
- `UnreadMark` (58773:867) shows how many messages are unread, and `RelaxControls` (58773:871) leave or skip a relax
  activity. The controls are at x 130, y 290 on every activity, once its instruction has faded.
- Settings pages are lists of `SettingsRow` (58716:282), which has the styles `open`, `switch`, `slider` and `value`. Its
  description in Figma gives the sizes and says how rows move at the round edge. In LVGL: `ui_SettingsList.h`.
- The radio, playing and stop icons are the components `Icon/radio` (58756:646), `Icon/playing` (58756:649) and `Icon/stop`
  (58756:652), from Google's Material icons.
- The app menu icons are `Icon/radio` and, in the same style, `Icon/playlists`, `songs`, `cover-flow`, `upload`, `to-do`,
  `alarm`, `timer`, `settings`, `mood`, `messages`, `relax` and `colours` (58757:680 to 58757:713), `weather` (58787:1082)
  and `calendar` (58799:1178).
- Lists of alarms use `AlarmRow` (58760:776), with the states `on` and `off`.
- Lists of songs use `SongRow` (58759:743), with the states `idle` and `playing`.
- Lists of networks use `WifiRow` (58730:457) and `WifiSignal` (58730:405). Their descriptions say how they behave.
- Lists of headphones use `HeadphonesRow` (58805:1300), with the states `connected`, `saved` and `found`, whose description
  says how it behaves, and the icons `Icon/headphones` (58805:1215) and `Icon/add` (58805:1218).

Not named, and not prepared for import: `Screen 16` (129:265), which is blank, and `Screen 26 - Mmmm` (129:272), a choice of
timer or alarm, which are both not needed; a loose draft message, an alarm icon, two dots, and the "Hello" font samples.

## Fonts

| Font | Used for | Action |
|---|---|---|
| **Mogra Regular** | Nearly all text | Converted in 12 sizes, and the digits for a temperature at 64 px. From [Google Fonts](https://fonts.google.com/specimen/Mogra) |
| **Festive Regular** | "hello" on `WelcomeScreen` | Converted at 78.75 px. From [Google Fonts](https://fonts.google.com/specimen/Festive) |
| SF Pro, SF Compact | Only the kept copy of the original quick settings | Do not use. Apple licenses them for Apple platforms |
| Roboto | A leftover number scroller | Not needed; use Mogra |
| About 30 script fonts | Loose "Hello" samples | Not needed |

Curved titles use an extra Mogra font of 56 px that has only their letters. "Adding a screen" in
[feature-design.md](feature-design.md) explains it.

The `.ttf` files and their licences are in `main/ui/fonts/`, with `make_fonts.py`, which converts them for LVGL and is
where to add a size. The fonts have the accented letters of European languages, but no Greek, Cyrillic or Asian ones, so
a song title in those shows boxes.
