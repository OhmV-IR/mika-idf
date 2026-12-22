### How to update UI
The UI is hand-written LVGL code in `main/ui`. Check it against the Figma design on your PC, without flashing:

    python tools/ui_check/check.py --selftest
    python tools/ui_check/check.py HomeScreen:playing

This needs CMake and Visual Studio 2022 Build Tools (C++). `.claude/skills/ui-check/SKILL.md` describes the full loop, including how to add Figma frames and take screenshots from the device.
