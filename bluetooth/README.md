# Bluetooth chip firmware

Firmware for the original ESP32 that sends Mika's sound to Bluetooth headphones. The ESP32-S3 on the board cannot do that
itself. This is an ESP-IDF project of its own, flashed apart from Mika's firmware. Mika's side is
`main/include/BluetoothService.h`.

It must be the *original* ESP32, such as the ESP32-DevKitC-32E board. The S2, S3, C3 and C6 cannot send music.

Not tested on real parts yet, only with pretended headphones on a PC. See "What to check on real parts" below.

## Wiring

| Mika's header (J7) | Pin | | ESP32 board |
|---|---|---|---|
| GPIO1 | 15 | sound clock → | IO26 |
| GPIO6 | 21 | left or right → | IO25 |
| GPIO7 | 23 | sound data → | IO33 |
| GPIO12 | 20 | commands → | IO16 |
| GPIO13 | 18 | ← answers | IO17 |
| EXIO7 | 24 | on or off, **through 1 kΩ** → | EN |
| GND | 11 | | GND |
| 3V3 | 9 | power, see below | 3V3 |

- The header has a pitch of 1.27 mm, half of that of usual jumper wires. [hardware.md](../docs/hardware.md) has all its pins.
- Keep the wires short, under about 10 cm, and run a ground wire next to the sound clock.
- The 1 kΩ in the EN wire is for boards with USB: their USB chip also pulls EN low to flash it, which must not short EXIO7.
- A bare module, without a board, also needs 10 kΩ from EN to ground, so that it is off until Mika turns it on, and the
  capacitors of its datasheet at 3V3.

**Only one power supply at a time.** Either the 3V3 wire or the USB cable of the ESP32 board, never both:

| For | 3V3 wire | USB cable of the ESP32 board |
|---|---|---|
| Flashing it, or reading its log | Unplugged | Plugged in, with GND still connected |
| Normal use | Connected | Unplugged |

With the USB cable, turn Mika on first and off last. The chip's outputs would otherwise push current into a board without
power.

## Building and flashing

In the environment of ESP-IDF v5.5.6, from this folder. Replace `COM5` with the port of the ESP32 board:

    idf.py build
    idf.py -p COM5 flash monitor

Unplug the EN wire while flashing, or Mika may turn the chip off halfway.

## Using it

Swipe down on Mika and tap the Bluetooth symbol, or open Settings, Bluetooth. Turn it on, tap "Add headphones" and put the
headphones in pairing mode. The symbol and the page only exist once the chip has answered.

The same works without the screens. In `idf.py monitor` of Mika itself, type `bt` for all commands:

    bt on
    bt scan
    bt list
    bt connect 1
    bt status

The headphones must be in pairing mode while it scans. `bt status` also says how well the sound arrives: "ran empty" and
"overflowed" should stay the same while music plays.

## How it works

| File | What it does |
|---|---|
| `main.cpp` | Starts everything, and passes messages between Mika and `ChipLogic` |
| `ChipLogic` | Decides: carries out commands, connects to the last headphones again, repeats what Mika must know |
| `Radio` | Bluetooth itself, with the Bluedroid library: A2DP for the music, AVRCP for the buttons and the volume |
| `MikaSound` | Receives the sound from Mika over I2S. Mika makes the clock |
| `Retimer` | Turns Mika's sample rate into the 44100 Hz of the headphones, and follows the small difference between the two clocks |
| `PairedStore` | Keeps the list of paired headphones in flash |

`ChipLogic` and `Retimer` use only standard C++. `tests/bluetooth_chip_tests.cpp` runs them on a PC, and
`tests/bluetooth_tests.cpp` runs `ChipLogic` together with Mika's side.

- It accepts only headphones that somebody chose on Mika. It does not show up in the lists of other devices.
- The music is always 44100 Hz in the SBC codec, the only one that ESP-IDF has for this.
- After 30 seconds without sound it stops sending, so that the headphones can rest. The next sound then loses a fraction of a
  second at its start.
- Before it connects to other headphones, it waits until the present ones are gone. If they are out of range, that takes up to
  15 seconds.
- If the firmware crashes or hangs, or its Bluetooth library does, the chip restarts, and Mika restarts it if it says nothing for 5 seconds.
- The battery level of headphones is always unknown for now. The message for it is there.

## Messages between the two chips

`components/BluetoothLink` is the code for this, which both firmwares use. 115200 baud, 8 data bits, no parity, 1 stop bit.

Each message is these bytes, encoded with [COBS](https://en.wikipedia.org/wiki/Consistent_Overhead_Byte_Stuffing) so that none
is zero, and then a zero:

| Bytes | Content |
|---|---|
| 1 | Version of the protocol, `LINK_VERSION` |
| 1 | Type: 1 command, 2 status, 3 headphones, 4 button |
| 0 to 41 | The content, below. Numbers have their lowest byte first |
| 2 | CRC-16/CCITT-FALSE of everything before it |

A message that is damaged, too long or of another version is thrown away. **When a message changes, raise `LINK_VERSION`** and
flash both chips. If they differ, Mika says that the chip needs other firmware.

**Command**, from Mika: type, number, value, address (6 bytes)

| Type | | Value |
|---|---|---|
| 1 | Mika is there. Every second | 1 while it plays something for the headphones |
| 2 | Look for headphones | 1 to start, 0 to stop |
| 3 | Connect to this address, and pair first if needed | |
| 4 | Disconnect, and do not connect again by itself | |
| 5 | Forget this address | |
| 6 | Volume, for headphones that have one of their own | 0 to 127 |
| 7 | Forget all headphones | |

All but the first have a number, from 1 to 255 and around. Mika repeats a command every 300 ms until the status has its
number. The chip carries out a repeated one only once.

**Status**, to Mika every second and at each change: firmware version, a random number for each start, number of the last
command, state (0 idle, 1 connecting, 2 connected), why connecting failed (0 it did not, 1 not found, 2 not paired, 3 takes no
music), scanning, sound on, address (6), volume, times that the volume was changed on the headphones, battery, times that the
sound ran empty (2), times that it overflowed (2), longest gap in milliseconds (2), sample rate (4). 255 as volume or battery
means unknown.

**Headphones**, to Mika when something about them changes, and one of them again every second: address (6), paired, found by
the last scan, strength in dBm (signed), name in UTF-8, up to 32 bytes. Neither paired nor found means that they are forgotten.

**Button**, to Mika once: 1 play, 2 pause or stop, 3 next, 4 previous

## What to check on real parts

1. Music from the SD card and web radio play for 30 minutes without dropouts, with Wi-Fi on. `bt status` tells of them.
2. Left and right are not swapped, also after songs with other sample rates. `python tools/audio_test/make_right_wav.py E:/`
   makes a file that plays on the right only.
3. Turn the headphones off and on ten times. They connect again each time, and the music pauses instead of moving to the speaker.
4. The buttons and the volume of the headphones work, with more than one brand if possible.
5. An alarm rings from the speaker while music plays on the headphones, and the music goes on afterwards.
6. A board without the chip works as before, and has no Bluetooth in settings and quick settings.
7. On the screen: pair headphones, connect them again from the list, disconnect them and forget them. Try to connect some that
   are off, which should say so.
