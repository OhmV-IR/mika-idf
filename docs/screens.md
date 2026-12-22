# Screens

Status: **draft for review**, no work packages created yet. Figma is the source of truth for layout; this list
only names and describes. Epics are explained in [feature-design.md](feature-design.md).

- **Drawn in Figma** (24): one LVGL ticket each.
- **Not drawn yet** (15): one Figma ticket and one LVGL ticket each.

## Drawn in Figma

Figma file `ESP32-Test`, page `Main`, read 2026-12-22. The two Messages frames are one screen with two states.

| Name | Epic | Figma node | Description |
|---|---|---|---|
| `QuickSettingsScreen` | 1 | **no frame** | Swipe-down pop-up. **Needs a Figma edit first:** reduce to volume, brightness and a Wi-Fi shortcut |
| `KeyboardScreen` | 1 | **no frame** | On-screen keyboard for Wi-Fi passwords and to-do items |
| `WelcomeScreen` | 2 | 129:273 | Handwritten "hello" shown at startup |
| `NowPlayingScreen` | 2 | 129:266 | Home. Title, album art, controls and progress. **Needs a Figma edit:** add shuffle and repeat |
| `CoverFlowScreen` | 2 | 129:259 | Swipeable album covers |
| `PlaylistsScreen` | 2 | 129:271 | List of playlists, which are SD card folders *(purpose assumed)* |
| `ClockScreen` | 2 | 129:270 | Time with the star-catching mascots; the screensaver |
| `ToDoScreen` | 2 | **no frame** | Daily checklist |
| `AlarmHourScreen` | 2 | 129:268 | Alarm step 1: pick the hour |
| `AlarmMinuteScreen` | 2 | 129:269 | Alarm step 2: pick the minute |
| `AlarmRepeatScreen` | 2 | **no frame** | Alarm step 3: AM/PM and repeat days |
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
| `SettingsScreen` | 1 | Full settings list: Wi-Fi, display, sound, clock, storage, about |
| `WifiListScreen` | 1 | Networks with signal strength, lock and saved status |
| `WifiStatusScreen` | 1 | States: `connecting`, `connected`, `failed` |
| `TimezoneScreen` | 1 | Choose a time zone by hand |
| `MessageDialog` | 1 | Shared pop-up for errors and confirmations |
| `LowBatteryScreen` | 1 | Warning before the device shuts itself down |
| `AppMenuScreen` | 2 | All features, opened by the button |
| `LibraryScreen` | 2 | Scrolling list of songs |
| `RadioStationsScreen` | 2 | Saved stations |
| `UploadScreen` | 2 | Upload address, QR code and PIN |
| `AlarmListScreen` | 2 | All alarms with on / off switches |
| `RingingScreen` | 2 | Stop and snooze. States: `alarm`, `timer` |
| `TimerSetScreen` | 2 | Presets and custom time |
| `TimerRunningScreen` | 2 | Time left, pause and cancel |
| `BluetoothDevicesScreen` | 4 | Scan, pair and connect, with headphone battery |

Weather and calendar (Epic 3) appear on the original quick settings design. Decide then whether they get their own screens.

## Check in Figma before building

- `NowPlayingScreen`: the previous and next icons look swapped.
- `RelaxBreatheScreen`: "Breath in" should be "Breathe in".
- **Four screens have no frame.** Quick settings, keyboard, to-do and alarm repeat are loose items on a 320 px circle.
  Each needs a 360 x 360 frame before it can be built. The 21 other frames are already the right size.
- Some text is only 5 to 9 px, about 1 mm tall on this display. Aim for 12 px or more.
- Several screens use pale text on a pale background, which may be hard to read on the device.
- Not named: `Screen 16` (129:265) and `Screen 26 - Mmmm` (129:272), which look blank, a loose draft message, an alarm icon, two dots, and the "Hello" font samples.

## Fonts

| Font | Used for | Action |
|---|---|---|
| **Mogra Regular** | Nearly all text | Needed: [Google Fonts](https://fonts.google.com/specimen/Mogra) |
| **Festive Regular** | "hello" on `WelcomeScreen` | Needed: [Google Fonts](https://fonts.google.com/specimen/Festive) |
| SF Pro, SF Compact | Keyboard keys and Apple widget parts | Do not use. Apple licenses them for Apple platforms. Replace with Mogra or the built-in Montserrat, and export symbols as icons |
| Roboto | A leftover number scroller | Not needed; use Mogra |
| About 30 script fonts | Loose "Hello" samples | Not needed |

Put the `.ttf` files and their licence files in `main/ui/fonts/`.
