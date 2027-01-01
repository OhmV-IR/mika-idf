# Configuring Mika

`sdkconfig` decides what is in the firmware. Change it with `idf.py menuconfig`, which has three menus for Mika:

| Menu | What it has |
|---|---|
| Mika features | An option for each feature that a device can do without. All are on by default |
| Mika defaults and limits | The settings of a new device, such as the volume and the time zone, and limits, such as how long an alarm rings |
| Mika development | Tests and commands over USB. None are for a device in use |

A feature that is off is not hidden but gone: its code, pictures, screens, tasks and memory are not in the firmware. The
app menu, the settings, quick settings and the pages for phones leave out what belongs to it, and the rest closes the gap.

## Features

"Needs" are the options that must be on too. Turning one of those off also turns this one off. What is saved was
measured on 2027-01-01 by building the firmware without it and whatever needs it. Fixed RAM is the internal memory that is
taken before anything runs. The stacks and buffers that are saved while the device runs come on top, and are not measured.

| Option | Feature | Needs | Flash saved | Fixed RAM saved |
|---|---|---|---|---|
| `MIKA_WIFI` | Wi-Fi |  | 1.00 MB | 33 KB |
| `MIKA_PHONE_SETUP` | Set up Wi-Fi from a phone | Wi-Fi | 20 KB | 0.3 KB |
| `MIKA_TIME_SERVER` | Set the clock from the internet | Wi-Fi | 1.5 KB | 0 |
| `MIKA_TIME_ZONE_LOOKUP` | Find the time zone from the internet | Wi-Fi | 1.9 KB | 0 |
| `MIKA_UPLOAD` | Upload page | Wi-Fi | 105 KB | 2.0 KB |
| `MIKA_CALENDAR` | Calendar | Upload page | 38 KB | 0.8 KB |
| `MIKA_WEATHER` | Weather | Wi-Fi | 314 KB | 0.9 KB |
| `MIKA_MUSIC` | Music from the SD card |  | 273 KB | 4.6 KB |
| `MIKA_COVERS` | Album covers | Music | 72 KB | 1.3 KB |
| `MIKA_COVER_FLOW` | Cover flow | Album covers | 32 KB | 0.6 KB |
| `MIKA_RADIO` | Web radio | Wi-Fi | 26 KB | 1.1 KB |
| `MIKA_BLUETOOTH` | Bluetooth headphones | Music or radio | 76 KB | 1.2 KB |
| `MIKA_TONE` | Bass, mid and treble | Music or radio | 2.8 KB | 0.1 KB |
| `MIKA_ALARMS` | Alarms |  | 16 KB | 0.4 KB |
| `MIKA_TIMER` | Timer |  | 23 KB | 0.2 KB |
| `MIKA_SLEEP_TIMER` | Sleep timer | Timer, and music or radio | 2.7 KB | 0.1 KB |
| `MIKA_TODO` | To-do list |  | 81 KB | 1.8 KB |
| `MIKA_MOOD` | Mood |  | 49 KB | 0.9 KB |
| `MIKA_MESSAGES` | Messages from the device |  | 67 KB | 1.0 KB |
| `MIKA_COLOURS` | Choose the colours of the screens |  | 176 KB | 0.1 KB |
| `MIKA_COLOURS_EARNED` | Colours must be unlocked with the to-do list | Colours, to-do list and messages | 22 KB | 0 |
| `MIKA_RELAX` | Relax |  | 270 KB | 0.4 KB |
| `MIKA_RELAX_BREATHE` | Breathe | Relax | 2.3 KB | 0 |
| `MIKA_RELAX_SPIRAL` | Spiral | Relax | 3.0 KB | 0 |
| `MIKA_RELAX_FIVE_THINGS` | Five things | Relax | 1.5 KB | 0 |
| `MIKA_RELAX_COLOURS` | Colours | Relax | 254 KB | 0 |
| `MIKA_RELAX_NUMBERS` | Numbers | Relax | 1.3 KB | 0.1 KB |
| `MIKA_RELAX_SQUIGGLE` | Squiggle | Relax | 3.8 KB | 0.1 KB |
| `MIKA_SCREENSAVER` | Clock while the screen is dimmed |  | 0.2 KB | 0.1 KB |
| `MIKA_WELCOME` | Say hello at startup |  | 359 KB | 0 |
| `MIKA_BATTERY` | Watch the battery |  | 25 KB | 2.7 KB |

With everything off (`sdkconfig.minimal`) the firmware is 1.70 MB instead of 5.49 MB and saves 70 KB of fixed RAM. That is
a clock with its settings.

- **Home** is the player while there is music or radio, and otherwise the clock.
- **The button:** two presses pause and go on with the radio if there is no music, and do nothing without either.
- **Without music and radio,** the clock is home, which has no marks for unread messages, a running timer or the headphones.
  New messages then only show in the app menu.
- **A Bluetooth chip that was added** is kept switched off without "Bluetooth headphones".
- **Alarms and the timer** are one service, so the most is saved with both off.
- **A build with very little left** can have options that make no sense alone: the upload page without music, radio and
  calendar has nothing to offer, which the build warns about, and Relax without activities has nothing to do.

## What cannot be left out

| What | Why |
|---|---|
| The display, touch, the button, and the settings with brightness and the times to dim | Without them, the device cannot be used |
| The clock | It is the home screen without music and radio, and alarms, messages, mood, weather and the calendar go by it |
| The time zones | The clock needs them, also when the zone is chosen by hand |
| The storage in the internal flash, and the factory reset | The reset also has to erase what earlier firmware with more features saved, such as passwords |
| Messages and questions in a pop-up | Errors, and the question before a factory reset, are shown with it |
| About, with the licences | The licences require their notices |

## Saved data

Turning a feature off deletes nothing. Its settings and files, such as alarms, to-dos and stations, stay in the flash, and
are used again once firmware with the feature is flashed. The factory reset erases them either way.

Three things are worth knowing:

- Wi-Fi networks that firmware with Wi-Fi saved are still in the flash after flashing firmware without it. Do a factory
  reset if the device goes to somebody else.
- The headphones that an added Bluetooth chip knows are in the chip itself. A factory reset only erases those with firmware
  that has Bluetooth.
- Without "Find the time zone from the internet", a zone that was found earlier stays in use until one is chosen.

## A build of your own

`idf.py menuconfig` changes `sdkconfig` itself, which CI also builds. To keep your own options beside it, put them in a file
like `sdkconfig.minimal`, such as `sdkconfig.kitchen`, and give it a build folder of its own:

    CONFIG_MIKA_RELAX=n
    CONFIG_MIKA_MOOD=n
    CONFIG_MIKA_DEFAULT_HOUR_24=y
    CONFIG_MIKA_DEFAULT_TIME_ZONE="America/Vancouver"

<!-- -->

    idf.py -B build-kitchen -D SDKCONFIG=build-kitchen/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig;sdkconfig.kitchen" build

Delete `build-kitchen/sdkconfig` after changing the file, or the change is ignored.

Defaults count until a setting is changed on the device, and again after a factory reset.

ESP-IDF's own options are in the same `menuconfig`. `sdkconfig.defaults` says which of them Mika relies on.

## How it is tested

CI builds the firmware with everything on and with everything off, runs the screens of both on a PC, and tests a radio
without music and alarms without anything else in `tests/`. Other combinations are not built for each change. Code that
still uses something that is off does not link, so a combination that was missed fails while building, not on the device.

"Making a feature optional" in [feature-design.md](feature-design.md) says how to add an option.
