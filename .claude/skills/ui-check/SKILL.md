---
name: ui-check
description: Check LVGL screens in main/ui against their Figma frames by rendering them on the PC (or capturing the device) and comparing. Use whenever you create or change anything in main/ui, or when asked whether the UI matches the design.
---

# Check the UI against Figma

`tools/ui_check/check.py` compiles `main/ui` for the PC with the firmware's LVGL settings, renders a screen, and compares it with its saved Figma frame. The first build takes a minute or two; after that a check takes a few seconds, so run it after every change. Commands below run from the repo root.

## Add a screen (once per Figma frame)

1. The frame must be 360x360. Give layers real names in Figma; default names such as "Rectangle 12" are not checked.
2. With the Figma connector, get the frame's PNG (`download_assets`, format png, scale 1) and its `get_metadata` XML. Save both to a temporary folder. Then:
   ```
   python tools/ui_check/check.py --import-ref HomeScreen:playing --file-key KEY --node 1:2 --png frame.png --metadata frame.xml
   ```
   Compare a few of the saved boxes in `tools/ui_check/refs/*.json` with the image, especially layers inside groups: the importer assumes every position is relative to the direct parent.
3. Add a row for the screen and state to `tools/ui_check/scenarios.c`.
4. In the UI code, link each object to its layer: `UI_NAME(btn, "PlayButton");` (from `components/ui_comp.h`). For repeated layer names use the names in the refs JSON, such as `"Row #2"`.

Import a reference again only when the design changed in Figma.

## The loop

1. Run `python tools/ui_check/check.py HomeScreen:playing`.
2. Fix `layout` lines first; they are exact pixel offsets and usually cause the `pixels` lines too. Then fix colours, fonts and images.
   A line about "the letters' pixels" is a curved title (a `text-path` layer in Figma). It has a strict limit of its own: check its text, size and the position and size of its layer.
3. Open `out/<screen>.<state>/side_by_side.png` and look at it. Do this at least once before calling a screen done, even if it passes: small icons, wrong text and wrong font weights can slip under the limits.
4. When every changed screen passes, run `--all` to catch side effects, then `--test`. That swipes between screens with a pretend finger, and opens and closes every screen in `SCREENS` 200 times to find memory leaks.

Stop after 8 rounds, or after 2 rounds with no improvement, and tell the user what still differs and why.

Never do these to get a pass; ask the user instead:
- change `limits` or `mask` in `screens.json`
- add `ignore` regions (`[x, y, width, height]`, meant for content that really changes, such as a clock)
- edit files in `refs/`, or remove `UI_NAME` calls

## Rules for main/ui

- Include only LVGL and other `main/ui` headers, or the PC build breaks. Declare hardware actions in `ui_events.h`, implement them in `main/impl`, and add do-nothing versions to `tools/ui_check/scenarios.c`.
- Figma fonts must be converted to LVGL C fonts (`npx lv_font_conv`). A text layer that differs everywhere usually has the wrong font or size.
- Watch the `heap` line. The device has the same 32 KB LVGL heap, and running out ends the render with a crash or an "LVGL assert".

## Check on the device

To check behaviour on the device, use the `board-check` skill. To compare the pixels of a screen there, first `python tools/bench/bench.py flash bench`, and afterwards `python tools/bench/bench.py flash normal`. `check.py --device` does not queue for the board, so look at `python tools/bench/bench.py status` first and use it only while nobody has the board.
```
python tools/ui_check/check.py HomeScreen --device --port COM5
```
This asks the firmware to show the screen through `ui_show_screen()` and compares pixels only. It cannot select a state, so put the device in that state first. `--test --device --port COM5` opens and closes every screen 200 times on the device, and `--slides --device --port COM5` measures what the time of a slide between two screens goes to. A screenshot shows what LVGL sends to the panel, not the panel's real colour or brightness.

## If something looks wrong with the tool

Run `python tools/ui_check/check.py --selftest`. To see a screen that has no Figma frame yet, use `--render HomeScreen`.
