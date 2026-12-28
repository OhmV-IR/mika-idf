#!/usr/bin/env python3
"""Make ui_licences.c: the licence notices that settings show under About, for every font, icon and library in the firmware.

  python main/ui/licences/make_licences.py

Build the firmware first: this reads its map, and fails if a library in it is not in LIBRARIES below. Run it again after
adding a font or a library, or after updating ESP-IDF or a component. The texts are copied from the licence files of
the repository, its managed components, ESP-IDF and the compiler. Only line breaks, indentation and dividing lines change.

Some code is adapted from code of others, without their notice. notices/ has those, downloaded from where the code came
from. This script also fails if a file in components/ says at its start that it comes from elsewhere and is not in ADAPTED.
"""
import json
import re
import struct
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent.parent
COMPONENTS, MANAGED, FONTS = REPO / "components", REPO / "managed_components", REPO / "main/ui/fonts"
MAP = REPO / "build/mika-idf.map"
MOST_BYTES = 65535  # ui_LicencesScreen.c counts in 16 bits

try:
    BUILD = json.loads((REPO / "build/project_description.json").read_text(encoding="utf-8"))
except FileNotFoundError:
    sys.exit("Build the firmware first")
IDF = Path(BUILD["idf_path"]) / "components"
NOTICES = HERE / "notices"
COMPILER = Path(BUILD["c_compiler"]).parent.parent / "share/licenses"


# ---------------------------------------------------------------- taking texts from files

def read(path):
    data = path.read_bytes()
    try:
        return data.decode("utf-8").replace("\r\n", "\n")
    except UnicodeDecodeError:
        return data.decode("latin-1").replace("\r\n", "\n")


def flow(text):
    """Join the lines of each paragraph, because the screen is narrower than the lines in the files."""
    text = re.sub(r"^\W{5,}$", "", text, flags=re.M)  # Dividing lines, such as ------
    out = []
    for paragraph in re.split(r"\n\s*\n", text.strip()):
        lines = [" ".join(line.split()) for line in paragraph.split("\n")]
        width = max(60, *(len(line) for line in lines))
        joined = lines[0]
        last = lines[0]
        for line in lines[1:]:
            # The author broke the line here because the next word did not fit. Otherwise it is a heading or a list
            full = line and len(last) + 1 + len(line.split()[0]) > width
            joined += (" " if full and not re.match(r"[-*•] ", line) else "\n") + line
            last = line
        out.append(joined)
    result = "\n\n".join(out)
    assert result.split() == text.split(), "flow() changed the text"
    return result


def whole(path):
    return flow(read(path))


def comment(path, first, last):
    """The part of a comment from the line with `first` to the one with `last`, without the comment signs."""
    lines = read(path).split("\n")
    start = next(i for i, line in enumerate(lines) if first in line)
    end = next(i for i, line in enumerate(lines) if i >= start and last in line)
    return flow("\n".join(re.sub(r"^\s*(/\*+|\*+/|\*+|//|/)? ?|\s*\*+/?\s*$", "", line) for line in lines[start:end + 1]))


def copyright_in(font):
    """The copyright line inside a .ttf or .woff file."""
    data = font.read_bytes()
    if data[:4] == b"wOFF":
        entries = [struct.unpack_from(">4sIII", data, 44 + 20 * i) for i in range(struct.unpack_from(">H", data, 12)[0])]
        offset, stored, size = next(e[1:] for e in entries if e[0] == b"name")
        table = data[offset:offset + stored]
        table = zlib.decompress(table) if stored < size else table
    else:
        entries = [struct.unpack_from(">4sIII", data, 12 + 16 * i) for i in range(struct.unpack_from(">H", data, 4)[0])]
        offset, size = next(e[2:] for e in entries if e[0] == b"name")
        table = data[offset:offset + size]
    count, strings = struct.unpack_from(">HH", table, 2)
    for i in range(count):
        platform, _, _, name, length, at = struct.unpack_from(">6H", table, 6 + 12 * i)
        if name == 0:
            return table[strings + at:strings + at + length].decode("utf-16-be" if platform in (0, 3) else "latin-1")
    raise SystemExit(f"{font} has no copyright line")


def same(*paths):
    """The text of the first file, after checking that the others say the same."""
    texts = [read(p).split() for p in paths]
    for path, text in zip(paths, texts):
        if text != texts[0]:
            raise SystemExit(f"{path} differs from {paths[0]}: give it its own entry")
    return whole(paths[0])


# ---------------------------------------------------------------- what is in the firmware

LVGL, AUDIO, HELIX = MANAGED / "lvgl__lvgl", COMPONENTS / "ESP32-audioI2S", MANAGED / "chmorgan__esp-libhelix-mp3/libhelix-mp3"
BUILT_IN_FONTS = LVGL / "scripts/built_in_font"
END_MIT, END_BSD = "OTHER DEALINGS IN", "POSSIBILITY OF SUCH DAMAGE"

APACHE = same(MANAGED / "espressif__esp-dsp/LICENSE", MANAGED / "espressif__esp_diagnostics/LICENSE",
              MANAGED / "espressif__esp_lcd_st77916/license.txt", IDF.parent / "LICENSE")
OFL = whole(FONTS / "Festive/OFL.txt").split("\n\n", 1)[1]

LICENCES = {
    "Mogra": [copyright_in(FONTS / "Mogra/Mogra-Regular.ttf"), whole(FONTS / "Mogra/OFL.txt")],
    "Festive": [whole(FONTS / "Festive/OFL.txt")],
    "Montserrat": [
        "LVGL has this font built in, with symbols from Font Awesome 5 Free.",
        copyright_in(BUILT_IN_FONTS / "Montserrat-Medium.ttf"),
        copyright_in(BUILT_IN_FONTS / "FontAwesome5-Solid+Brands+Regular.woff"), OFL],
    "Material icons": [
        "Most icons are from Material Symbols by Google, under the Apache License 2.0.", APACHE],
    "Weather data": [
        "By Open-Meteo.com, under the Creative Commons Attribution 4.0 licence, https://creativecommons.org/licenses/by/4.0/. "
        "The device rounds the temperature and puts the kind of weather in its own words.",
        "Cities are from GeoNames, www.geonames.org, under the same licence, as Open-Meteo.com gives them."],
    "LVGL": [
        whole(LVGL / "LICENCE.txt"),
        "LVGL contains a printf implementation:", comment(LVGL / "src/misc/lv_printf.c", "(c) Marco Paland", "THE SOFTWARE."),
        "LVGL contains the QR Code generator library by Project Nayuki:",
        comment(LVGL / "src/extra/libs/qrcode/qrcodegen.c", "Copyright (c) Project Nayuki", "*   Software.")],
    "ESP32-audioI2S": ["Plays the music. By Wolle (schreibfaul1).", whole(AUDIO / "LICENSE")],
    "Opus decoder": [
        "Part of ESP32-audioI2S.", comment(AUDIO / "src/opus_decoder/celt.cpp", "Copyright (c) 2007-2008 CSIRO", END_BSD),
        comment(AUDIO / "src/opus_decoder/silk.cpp", "Skype Limited", END_BSD),
        "It also has parts of Opus whose notices are missing there, such as Kiss FFT:",
        whole(NOTICES / "opus.txt")],  # https://github.com/xiph/opus/blob/main/COPYING
    "Vorbis decoder": [
        "Part of ESP32-audioI2S.", comment(AUDIO / "src/vorbis_decoder/vorbis_decoder.cpp", "THIS FILE IS PART", "xiph.org"),
        whole(NOTICES / "xiph-vorbis.txt")],  # https://github.com/xiph/vorbis/blob/master/COPYING
    "FLAC decoder": [
        "Part of ESP32-audioI2S, and adapted from this one:",
        whole(NOTICES / "nayuki-flac.txt")],  # https://www.nayuki.io/res/simple-flac-implementation/SimpleDecodeFlacToWav.java
    "Helix MP3": ["The MP3 decoder in ESP32-audioI2S is based on this one.", whole(HELIX / "LICENSE.txt"), whole(HELIX / "RPSL.txt")],
    "FAAD2": [
        "The AAC decoder in ESP32-audioI2S. Under the GNU General Public License, version 2 or any later version.",
        "Code from FAAD2 is copyright (c) Nero AG, www.nero.com",  # FAAD2's authors ask for exactly this line
        comment(AUDIO / "src/aac_decoder/libfaad/neaacdec.h", "FAAD2 - Freeware", "Mpeg4AAClicense"),
        whole(COMPILER / "gcc/COPYING")],  # The text of version 2
    "Waveshare": [
        "The drivers for the parts on the board started as Waveshare's example code for ESP32-S3-Touch-LCD-1.85C, and were "
        "changed since then. Copyright Waveshare, under the Apache License 2.0.", APACHE],
    "Arduino core": [
        "Arduino core for the ESP32. Copyright Espressif Systems, Arduino and others, as said in each source file, such as:",
        comment(MANAGED / "espressif__arduino-esp32/cores/esp32/WString.h", "WString.h", "02110-1301"),
        whole(COMPILER / "gcc/COPYING.LIB")],
    "ESP-IDF": [
        "The software of Espressif for this chip, with ESP-DSP, ESP Diagnostics and the ST77916 display driver. "
        "It contains Mbed TLS, Copyright The Mbed TLS Contributors, which is used under the same licence.", APACHE],
    "FreeRTOS": [comment(IDF / "freertos/FreeRTOS-Kernel/tasks.c", "FreeRTOS Kernel V", "DEALINGS IN THE SOFTWARE")],
    "lwIP": [whole(IDF / "lwip/lwip/COPYING")],
    "wpa_supplicant": [
        "Makes the Wi-Fi connection safe.",
        whole(NOTICES / "wpa-supplicant.txt")],  # https://w1.fi/cgit/hostap/plain/wpa_supplicant/README
    "FreeBSD net80211": [
        "Part of Espressif's Wi-Fi driver.",
        whole(NOTICES / "freebsd-net80211.txt")],  # https://github.com/freebsd/freebsd-src/blob/main/sys/net80211/ieee80211.c
    "HTTP parser": [comment(IDF / "http_parser/LICENSE.txt", "Based on src/http", "IN THE SOFTWARE.")],
    "Newlib": [whole(IDF / "newlib/COPYING.NEWLIB")],
    "LittleFS": [
        "esp_littlefs:", whole(MANAGED / "joltwallet__littlefs/LICENSE"),
        "littlefs:", whole(MANAGED / "joltwallet__littlefs/src/littlefs/LICENSE.md")],
    "TLSF": [
        "Manages memory, in LVGL and in ESP-IDF.",
        comment(LVGL / "src/misc/lv_tlsf.h", "Two Level Segregated Fit", END_BSD)],
    "SD card driver": [comment(IDF / "sdmmc/sdmmc_common.c", "Uwe Stuehler", "PERFORMANCE OF THIS SOFTWARE")],
    "FatFs": [comment(IDF / "fatfs/src/ff.c", "FatFs - Generic", "by use of this software")],
    "Xtensa": [
        "Low-level code for the processor.",
        comment(IDF / "xtensa/xtensa_intr.c", "Copyright (c) 2015-2019 Cadence", "SOFTWARE OR THE USE")],
}

# Files that contain code of others, and the entry above that has the notice
ADAPTED = {
    **dict.fromkeys(["ESP32-audioI2S/src/aac_decoder/" + name for name in (
        "aac_decoder.cpp", "aac_decoder.h", "libfaad/defines.h", "libfaad/neaacdec.cpp", "libfaad/neaacdec.h",
        "libfaad/settings.h", "libfaad/structs.h", "libfaad/tables.h")], "FAAD2"),
    "ESP32-audioI2S/src/flac_decoder/flac_decoder.cpp": "FLAC decoder",
    "ESP32-audioI2S/src/mp3_decoder/mp3_decoder.h": "Helix MP3",
    **dict.fromkeys(["ESP32-audioI2S/src/opus_decoder/" + name for name in (
        "celt.cpp", "celt.h", "silk.cpp", "silk.h", "opus_decoder.cpp", "opus_decoder.h")], "Opus decoder"),
    **dict.fromkeys(["ESP32-audioI2S/src/vorbis_decoder/" + name for name in ("vorbis_decoder.cpp", "vorbis_decoder.h")],
                    "Vorbis decoder"),
    # Written for this repository, under the licence of the library it is part of, which its start says
    "ESP32-audioI2S/src/mika_seek.h": "ESP32-audioI2S",
}
FROM_ELSEWHERE = re.compile(
    r"copyright|licen[cs]e|\b(adapted|ported|derived|based o[nm]|taken from|copied from|source code from)\b", re.I)

# Every library in the firmware, and its entry above. None: our own code
LIBRARIES = {
    "ESP32-audioI2S": "ESP32-audioI2S", "lvgl__lvgl": "LVGL", "espressif__arduino-esp32": "Arduino core",
    "joltwallet__littlefs": "LittleFS", "freertos": "FreeRTOS", "lwip": "lwIP", "c": "Newlib", "m": "Newlib",
    "wpa_supplicant": "wpa_supplicant", "net80211": "FreeBSD net80211", "http_parser": "HTTP parser",
    "sdmmc": "SD card driver", "fatfs": "FatFs", "xtensa": "Xtensa", "xt_hal": "Xtensa",
    # The compiler's own libraries. Their licence asks for nothing in firmware made with it
    "gcc": None, "stdc++": None,
    "main": None,
    **dict.fromkeys(["Audio_PCM5101", "BAT_Driver", "Display_ST77916", "I2C_Driver", "LVGL_Driver", "RTC_PCF85063",
                     "SD_Card", "TCA9554PWR", "Touch_CST816"], "Waveshare"),
    **dict.fromkeys("""
        app_update bootloader_support btbb core cxx efuse esp-tls esp_adc esp_app_format esp_coex esp_common
        esp_driver_gpio esp_driver_i2c esp_driver_i2s esp_driver_ledc esp_driver_rmt esp_driver_sdmmc esp_driver_sdspi
        esp_driver_spi esp_driver_tsens esp_driver_uart esp_driver_usb_serial_jtag esp_event esp_http_client esp_http_server
        esp_hw_support esp_lcd esp_mm esp_netif esp_partition esp_phy esp_pm esp_psram esp_ringbuf esp_rom
        esp_security esp_system esp_timer esp_vfs_console esp_wifi espnow espressif__esp-dsp
        espressif__esp_diagnostics espressif__esp_lcd_st77916 hal heap log mbedcrypto mbedtls mbedx509 mesh newlib
        nvs_flash nvs_sec_provider phy pp pthread soc spi_flash tcp_transport vfs""".split(), "ESP-IDF"),
}


def check_map():
    text = MAP.read_text(encoding="utf-8", errors="replace")
    used = set(re.findall(r"^ (?:\.\S+)?\s*0x[0-9a-f]+\s+0x[0-9a-f]+ \S*?lib([^/\\\s]+)\.a\(", text, re.M))
    if "main" not in used:
        sys.exit(f"{MAP} does not look like the firmware's map")
    unknown = sorted(used - LIBRARIES.keys())
    if unknown:
        sys.exit("These libraries are in the firmware, but not in LIBRARIES: " + ", ".join(unknown)
                 + ".\nFind their licences, and add them.")
    missing = {name for name in [*LIBRARIES.values(), *ADAPTED.values()] if name} - LICENCES.keys()
    assert not missing, missing


def check_components():
    for path in sorted(COMPONENTS.rglob("*")):
        name = path.relative_to(COMPONENTS).as_posix()
        # cbor is not in the firmware
        if path.suffix not in (".c", ".cpp", ".h", ".hpp") or name.startswith("cbor/") or "/examples/" in name or name in ADAPTED:
            continue
        start = "\n".join(read(path).split("\n")[:40])
        if FROM_ELSEWHERE.search(start):
            sys.exit(f"components/{name} seems to come from elsewhere. Find its licence, and add it to ADAPTED")


def c_string(text):
    lines = text.split("\n")
    quoted = [line.replace("\\", "\\\\").replace('"', '\\"').replace("??", "?\\?") for line in lines]
    return "\n".join(f'    "{line}{chr(92) + "n" if i + 1 < len(lines) else ""}"' for i, line in enumerate(quoted))


def main():
    check_map()
    check_components()
    out = ["/* Generated by make_licences.py. Do not edit. */", '#include "ui_licences.h"', "", "const ui_licence_t ui_licences[] = {"]
    total = 0
    for name, parts in LICENCES.items():
        text = "\n\n".join(parts)
        size = len(text.encode("utf-8"))
        if size > MOST_BYTES:
            sys.exit(f"The text of {name} is too long: {size} bytes")
        total += size
        out.append(f'{{ "{name}",\n{c_string(text)} }},')
    out += ["};", "", "const int ui_licence_count = sizeof(ui_licences) / sizeof(ui_licences[0]);", ""]
    (HERE / "ui_licences.c").write_text("\n".join(out), encoding="utf-8", newline="\n")
    print(f"{len(LICENCES)} licences, {total / 1024:.0f} KB")


if __name__ == "__main__":
    main()
