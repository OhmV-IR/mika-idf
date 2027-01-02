### How to flash without losing user data
User data is what the device saves for you, such as to-dos, alarms and radio stations. It has its own 512 KB of the internal flash.

| Command | Firmware | User data | Settings and Wi-Fi networks |
|---|---|---|---|
| `idf.py -p COM4 flash` | Replaced | Kept | Kept |
| `idf.py -p COM4 erase-user-data` | Kept | **Erased** | Kept |
| `idf.py -p COM4 erase-flash` | **Erased** | **Erased** | **Erased** |
| "Factory reset" on the device, in settings under About | Kept | **Erased** | **Erased** |

Replace `COM4` with your port. None of them touch the music on the SD card. After user data is erased, the device sets up empty storage the next time it starts.

If you change `storage` in `partitions.csv`:

- **Larger, same start address:** user data is kept, but only the old size is used until you run `erase-user-data`.
- **Smaller, same start address:** storage is not used and nothing is erased. The log says so at every start. Restore the size to get the data back, or run `erase-user-data` to start empty.
- **Other start address:** user data is lost. Always run `erase-user-data` after flashing. Without it, the next start usually formats the storage, but it can also find old leftovers there and load wrong data.

An offset left empty in `partitions.csv` also moves when a partition before it changes size.

### How to leave features out
Each feature, such as the radio, the alarms or the calendar, can be turned off under "Mika features" in `idf.py menuconfig`. Its code, screens and memory are then not in the firmware. "Mika defaults and limits" has the volume, time zone, snooze time and the like. `docs/configuration.md` has the list, what each one saves, and what cannot be left out.

### How to update UI
The UI is hand-written LVGL code in `main/ui`. Check it against the Figma design on your PC, without flashing:

    python tools/ui_check/check.py --selftest
    python tools/ui_check/check.py HomeScreen:playing

This needs CMake and Visual Studio 2022 Build Tools (C++). `.claude/skills/ui-check/SKILL.md` describes the full loop, including how to add Figma frames and take screenshots from the device.

### How to run the tests
These run on your PC, without flashing. They need CMake 3.25 or later and a C++ compiler:

    cd tests
    cmake --workflow --preset test

### What CI checks
GitHub Actions and Jenkins check every push, both through `tools/ci/ci.sh`, so they check the same things. To run one of the checks yourself on Linux, or in WSL:

    bash tools/ci/ci.sh unit-tests

| Check | What fails it |
|---|---|
| `firmware` | The build, a GCC warning about our code, or licence notices that are out of date |
| `test-firmware` | The same build and warnings, with every development option on (`sdkconfig.bench` and the `*-test` files) |
| `minimal-firmware` | The same build and warnings, with every feature left out that can be (`sdkconfig.minimal`) |
| `bluetooth-firmware` | The same for the firmware of the added Bluetooth chip, in `bluetooth/` |
| `clang-tidy`, `cppcheck` | Any finding |
| `unit-tests` | A test in `tests/` |
| `ui-check` | A screen that differs from its Figma frame, a broken swipe or a leak |
| `bench-selftest` | The board check tool, tried with a pretended board |
| `fonts` | LVGL fonts that are out of date |

`firmware`, `test-firmware`, `minimal-firmware`, `bluetooth-firmware` and `clang-tidy` need the environment of ESP-IDF. The top of `ci.sh` says how to run them. The board checks in `tools/bench/checks` need the board, so CI does not run them.

The build machine of Jenkins needs g++, 32-bit GCC (`gcc-multilib`), and Python 3.12 or later with `venv`. Jenkins installs the rest when a build needs it: the `Jenkinsfile` names the tools, and the settings of Jenkins (Manage Jenkins > Tools) have to have them under the same names. They are `idf-5.5.6` (ESP-IDF v5.5.6 with `esp-clang`), `cmake-4` (CMake 3.25 or later), `ninja-1`, `node24` and `cppcheck-1.5.3` (the Python package).

### How to check for leaks and warnings
Any finding of cppcheck, clang-tidy or GCC in `main`, `bluetooth/main` or our `components` fails CI. The library `ESP32-audioI2S` is not checked.

cppcheck takes a second to run on your PC. After `pip install cppcheck==1.5.3`:

    cppcheck --platform=unix32 --enable=warning,performance,portability --check-level=exhaustive --inline-suppr --suppress=missingInclude --quiet -i components/ESP32-audioI2S -i main/ui/fonts -i main/ui/images main components bluetooth/main

If a finding is a false alarm, silence that one line and say why: `// NOLINT(check-name): reason` for clang-tidy, or `// cppcheck-suppress check-name` on the line above for cppcheck.
