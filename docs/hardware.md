# Hardware reference: Waveshare ESP32-S3-Touch-LCD-1.85C

Pin assignments come from Waveshare's V1 and V2 schematics, cross-checked against the
drivers in `components/`. Where Waveshare's web pages disagree with the schematics, the
schematics win. Items marked *(derived)* were worked out from the schematic, not printed on it.

Last checked: 2026-12-22

## Board revisions

Two revisions exist with **different audio hardware**. Everything else in this document
applies to both.

| | V1 (discontinued) | V2 (current, from 2026-01-30) |
|---|---|---|
| Speaker DAC / codec | PCM5101APWR (no I2C control) | ES8311 (I2C `0x18`) |
| Amplifier | NS8002, always on | NS4150B, enabled by GPIO15 |
| Microphone | 1x ICS-43434 digital I2S mic | 2x analog mics through ES7210 ADC (I2C) |
| Echo cancellation reference | No | Yes, speaker output is fed to ES7210 MIC3 |
| Volume knob | Yes, a small analog part (R42) in the amplifier circuit | No |

**This project uses a V1 board** (PCM5101A chip seen on the board, 2026-12-22), and the firmware targets V1 (`components/Audio_PCM5101`).
It would need a new audio driver to run on V2: it does not configure the ES8311 or enable the
amplifier. V1 is discontinued, so a replacement bought new will probably be a V2.

To identify a board: V2 has "Rev2.0" on the PCB silkscreen and a "V2" sticker on the case;
V1 has a PCM5101A chip. In software, only V2 answers at I2C address `0x18`.

## Specifications

| Item | Detail |
|---|---|
| MCU | ESP32-S3R8, dual-core Xtensa LX7, up to 240 MHz |
| Internal memory | 512 KB SRAM, 384 KB ROM |
| PSRAM | 8 MB, in the ESP32-S3R8 package (octal) |
| Flash | 16 MB, W25Q128JVSI |
| Wireless | 2.4 GHz Wi-Fi b/g/n, Bluetooth 5 LE. No Bluetooth Classic, so no A2DP audio |
| Antenna | Onboard ceramic; IPEX1 connector selectable by moving a resistor |
| Display | 1.85" round TFT, 360 x 360, 262K colours, ST77916 over QSPI |
| Touch | CST816, capacitive, single point, I2C |
| RTC | PCF85063ATL with its own 32.768 kHz crystal |
| IO expander | TCA9554PWR, 8 IOs |
| Storage | microSD (TF) slot, wired for 1-bit SDMMC |
| USB | Type-C, wired directly to the ESP32-S3 native USB (no USB-UART chip) |
| 3.3 V supply | MP1605GTF-Z buck converter, up to 2 A |
| Battery | 3.7 V lithium, ETA6098 charger, slide switch, voltage sensing |
| Buttons | BOOT (GPIO0), RESET |
| LEDs | Power (red), charge (green). Neither is software controlled |
| Size | 58.0 mm diameter x 17.0 mm; 51.1 mm tall with speaker box. Touch viewing area 46.08 mm diameter |

There is **no IMU**. Waveshare links a QMI8658 datasheet and its demo code mentions one, but
neither schematic contains the part.

Sold as Standard, BOX (speaker box and battery) and BOX-EN (speaker box, no battery).

## Pinout

### Display (ST77916, QSPI)

| Signal | Pin |
|---|---|
| SCK | GPIO40 |
| CS | GPIO21 |
| SDA0 / SDA1 / SDA2 / SDA3 | GPIO46 / GPIO45 / GPIO42 / GPIO41 |
| TE (tearing effect, output *from* the panel) | GPIO18 |
| RST | EXIO2 |
| Backlight PWM, active high | GPIO5 |

On V1, GPIO5 switches the backlight's ground through a small transistor (DMG1012T) with 1K before it. A 10K resistor to
ground keeps the backlight off until the firmware turns it on.

### I2C bus

SCL = GPIO10, SDA = GPIO11, with 10K pull-ups on the board. All I2C devices share this bus,
so these pins cannot be reused.

| Address | Device | Revision |
|---|---|---|
| `0x15` | CST816 touch | both |
| `0x18` | ES8311 codec | V2 |
| `0x20` | TCA9554 IO expander | both |
| `0x40` *(derived: AD0 and AD1 tied low)* | ES7210 mic ADC | V2 |
| `0x51` | PCF85063 RTC | both |

Touch also uses INT = GPIO4 and RST = EXIO1.

### IO expander (TCA9554)

`EXIOn` is expander port `P(n-1)`.

| Pin | Function |
|---|---|
| EXIO1 | Touch reset |
| EXIO2 | LCD reset |
| EXIO3 | microSD D3 |
| EXIO4 | RTC interrupt (input, active low) |
| EXIO5, EXIO6, EXIO8 | Free, on the 28-pin header. Inputs until used: call `Mode_EXIO` |
| EXIO7 | Turns the added Bluetooth chip on, see below |

The expander's own INT line appears to be pulled up and not connected to the ESP32: the 0R
link to GPIO0 is marked NC *(derived)*. RTC alarms therefore need polling over I2C and cannot
wake the chip from sleep unless that link is fitted.

### microSD

| Signal | Pin |
|---|---|
| CLK | GPIO14 |
| CMD | GPIO17 |
| D0 | GPIO16 |
| D3 | EXIO3, must be high for SDMMC mode |
| D1, D2 | Not connected to the ESP32, so 1-bit mode only |
| Card detect | Not connected to the ESP32 |

### Audio

| GPIO | V1 | V2 |
|---|---|---|
| GPIO48 | Speaker I2S BCK | I2S BCK, shared by ES8311 and ES7210 |
| GPIO38 | Speaker I2S LRCK | I2S LRCK, shared |
| GPIO47 | Speaker data out | Speaker data out |
| GPIO39 | Mic data in | Mic data in |
| GPIO2 | Mic WS | I2S MCLK |
| GPIO15 | Mic SCK | Amplifier enable (PA_CTRL) |

On V1 the speaker and mic have separate I2S clocks. The ESP32-S3 can still run both from one of
its two I2S controllers, because transmit and receive are independent. Only the DAC's left output
is wired to the V1 amplifier, so stereo audio must be mixed to mono. The V1 mic's L/R pin is tied high, which places its data in the right channel. On V2 both directions
share one full-duplex bus.

On V1 the amplifier's gain is 2 x (R40 + part of R42) / (R39 + rest of R42), with R39 = 15K, R40 = 1K and R42 = 10K
adjustable, so from 0.08 to 1.47. The DAC gives up to 2.1 V RMS. The amplifier runs directly from USB or the battery.
`LIMIT_DB` in `main/impl/AudioEngine.cpp` uses these to protect the speaker.

With the added Bluetooth chip, the same sound can go to the header instead: clock on GPIO1, word select on GPIO6 and data on
GPIO7. While it does, GPIO47 stays low, so the speaker is silent. A second I2S stream would need 23 KB more internal memory.

### Power and battery

| Item | Detail |
|---|---|
| Battery voltage | GPIO8 (ADC1 channel 7), through a 200K/100K divider: multiply by 3 |
| Power switch | Hardware slide switch on the battery. Firmware cannot latch or cut power |
| Charge state | Not readable by firmware, only shown on the LED |
| Charge current | About 2 A, from the 82K ISET resistor and the ETA6098 datasheet. Use a cell rated for it |

### Other

| Function | Pin |
|---|---|
| BOOT button | GPIO0, usable as an app button after boot. Wakes the device from deep sleep |
| USB D- / D+ | GPIO19 / GPIO20 |
| UART0 TX / RX | GPIO43 / GPIO44 |
| Used internally by PSRAM | GPIO33 to GPIO37 |

## Connectors

Pin 1 first.

| Connector | Pins |
|---|---|
| I2C (J6) | SCL, SDA, 3V3, GND |
| UART (J8) | RXD, TXD, 3V3, GND |
| Battery (J1, MX1.25) | BAT+, GND. Check polarity before connecting; battery leads vary |
| RTC battery (J9) | +, GND |
| Speaker (J10) | VOLP, VOLN |

**RTC battery: rechargeable cells only.** 3V3 feeds this connector through a diode, so a
primary cell such as a CR1220 would be charged. Without a battery the clock resets on power loss.

### 28-pin header (J7, 2x14, 1.27 mm)

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | USB_5V | 2 | BAT |
| 3 | GND | 4 | GND |
| 5 | USB D- (GPIO19) | 6 | SCL (GPIO10) |
| 7 | USB D+ (GPIO20) | 8 | SDA (GPIO11) |
| 9 | 3V3 | 10 | 3V3 |
| 11 | GND | 12 | GND |
| 13 | GPIO0 | 14 | UART TXD (GPIO43) |
| 15 | GPIO1 | 16 | UART RXD (GPIO44) |
| 17 | GPIO3 | 18 | GPIO13 |
| 19 | GPIO4 (touch INT) | 20 | GPIO12 |
| 21 | GPIO6 | 22 | EXIO8 |
| 23 | GPIO7 | 24 | EXIO7 |
| 25 | GPIO8 (battery ADC) | 26 | EXIO6 |
| 27 | GPIO9 | 28 | EXIO5 |

### Free pins for add-ons

- **Free:** GPIO9, EXIO5, EXIO6, EXIO8
- **For the added Bluetooth chip:** GPIO1, GPIO6, GPIO7, GPIO12, GPIO13, EXIO7. [Its wiring](../bluetooth/README.md)
- **Free with care:** GPIO3 (strapping pin)
- **Only after removing a 0R resistor:** GPIO4 (touch INT), GPIO8 (battery ADC)
- **Reusable at a cost:** GPIO43/44 (UART), GPIO19/20 (USB; every flash then needs download mode)

## Firmware compared with the hardware

Found while cross-checking, from reading the code. None of these have been tested on a device
or fixed.

| Finding | Where | Effect |
|---|---|---|
| No microphone driver | Nothing in `components/` or `main/` uses the mic pins | The mic is unused |

## Configuration

`sdkconfig.defaults` lists every setting that differs from the ESP-IDF v5.5.6 defaults, and says how
to regenerate `sdkconfig` from it.

| Setting | Value |
|---|---|
| PSRAM | Octal, 80 MHz. `malloc` uses it for blocks over 16 KB; `heap_caps_malloc` with `MALLOC_CAP_SPIRAM` asks for it directly. Wi-Fi, the network and TLS use it too |
| Compiler | Optimises for size, which also keeps the code that must be in internal memory small |
| CPU speed | 240 MHz |
| SD card filenames | Up to 255 characters, as UTF-8. FatFS needs `components/SD_Card/long_file_names.h` for names in other scripts, and `readdir` and Arduino's `openNextFile` still cut names at 255 bytes, so list folders with `f_readdir` |

**PSRAM cannot be read or written while flash is being written.** A task that writes flash (NVS, LittleFS,
updates), or reads it with those, needs its stack in internal memory, which is what `xTaskCreate` and
`Service_StartTask` give it. A task of `Service_StartTaskInPsram` has `Service_UseFlash`. An interrupt that must
run during the write needs its code in IRAM and its data in internal memory.

## Flash layout

From `partitions.csv`, filling the 16 MB exactly: two OTA app slots of 7.69 MB each and a
512 KB LittleFS partition for user data, plus NVS, OTA data and PHY data.

## Not confirmed

- **Touch chip variant:** Waveshare says CST816 and CST816T in different places, and links CST816S datasheets.
- **Speaker:** listed as 4 ohm 5 W in the docs, but as 8 ohm 2 W in the store's package contents.
- **Not published:** display brightness, battery capacity.

## Sources

- [Product docs](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.85C) and [resources](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.85C/Resources-And-Documents)
- [Older wiki page](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.85C) (describes V1)
- [V1 schematic](https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.85C/ESP32-S3-Touch-LCD-1.85C-Schematic.pdf), [V2 schematic](https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.85C/ESP32-S3-Touch-LCD-1.85C_V2.pdf), [dimensions](https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.85C/ESP32-S3-Touch-LCD-1_85C-dimension.pdf)
- [V2 example code](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.85C)
- Datasheets: [PCF85063A](https://files.waveshare.com/wiki/common/PCF85063A.pdf), [CST816S](https://files.waveshare.com/wiki/common/CST816S_Datasheet_EN.pdf), [CST816S registers](https://files.waveshare.com/wiki/common/CST816S_register_declaration.pdf), [ES8311](https://files.waveshare.com/wiki/common/ES8311.DS.pdf), [ES7210](https://files.waveshare.com/wiki/common/ES7210-datasheet.pdf)
