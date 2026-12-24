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

### How to update UI
The UI is hand-written LVGL code in `main/ui`. Check it against the Figma design on your PC, without flashing:

    python tools/ui_check/check.py --selftest
    python tools/ui_check/check.py HomeScreen:playing

This needs CMake and Visual Studio 2022 Build Tools (C++). `.claude/skills/ui-check/SKILL.md` describes the full loop, including how to add Figma frames and take screenshots from the device.

### How to run the tests
These run on your PC, without flashing. They need CMake 3.25 or later and a C++ compiler:

    cd tests
    cmake --workflow --preset test

### How to check for leaks and warnings
GitHub checks every push with cppcheck, clang-tidy and GCC's own warnings. Any finding in `main` or our `components` fails the check. The libraries `cbor` and `ESP32-audioI2S` are not checked.

cppcheck takes a second to run on your PC. After `pip install cppcheck==1.5.3`:

    cppcheck --platform=unix32 --enable=warning,performance,portability --check-level=exhaustive --inline-suppr --suppress=missingInclude --quiet -i components/cbor -i components/ESP32-audioI2S -i main/ui/fonts -i main/ui/images main components

If a finding is a false alarm, silence that one line and say why: `// NOLINT(check-name): reason` for clang-tidy, or `// cppcheck-suppress check-name` on the line above for cppcheck.
