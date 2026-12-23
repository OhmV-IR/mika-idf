### How to update UI
The UI is hand-written LVGL code in `main/ui`. Check it against the Figma design on your PC, without flashing:

    python tools/ui_check/check.py --selftest
    python tools/ui_check/check.py HomeScreen:playing

This needs CMake and Visual Studio 2022 Build Tools (C++). `.claude/skills/ui-check/SKILL.md` describes the full loop, including how to add Figma frames and take screenshots from the device.

### How to run the tests
These run on your PC, without flashing. They need CMake 3.25 or later and a C++ compiler:

    cd tests
    cmake --workflow --preset test
