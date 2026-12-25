---
name: board-check
description: Prove something on the real board with tools/bench, without the user. Use for every "Check on the board" item of a ticket, and before anything else that flashes the board, opens its COM port or reads its log.
---

# Check on the real board

`python tools/bench/bench.py run <ticket>` waits for the board, builds, flashes, runs the ticket's checks, puts the normal firmware back and writes a report. Use it for every board check it can do, and ask the user only for what is left. `bench.py --help` lists the other commands. Commands below run from the repo root. If your branch has no `tools/bench`, merge the integration branch into it.

The user has agreed to this in advance:

- You may flash and use the board at any time without asking, **through `bench.py` only**. It lets one session at a time have the board and makes the others wait. `idf.py flash`, `idf.py monitor`, `esptool` and your own serial scripts skip that queue and break another session's check.
- Settings, saved Wi-Fi networks and files in internal flash may be lost. On the SD card, only the folder `/bench/` is yours.
- The laptop's hotspot may be used while a check runs, through `hotspot.py`. The user's own Wi-Fi name and password stay out of every check.
- If `bench.py status` says the board is reserved, the user has it. Only the user releases it. Carry on with other work.

## 1. Sort the items

| What the item needs | How |
|---|---|
| Startup, stability, memory, stacks, touch, screens, brightness, idle times, settings, events, frame times, the clock | Write a check |
| The BOOT button | `board.press("single")`, `"double"`, `"long"` or times in ms. The chip pulls the button's own pin low, so the firmware reads a real press. Example: `1204_button.py` |
| Sound | `board.listen()` records exactly what the firmware sends to the speaker, and with `to="microphone"` what the board's own microphone hears of it. `audio.find_notes` tells if the right notes are there, and `audio.count_clicks` if something is wrong with them. Example: `1202_audio.py` |
| Wi-Fi, a wrong password, a router that goes off | `Hotspot` makes this laptop the router. Example: `1206_wifi.py` |
| Stored data, a restart, a factory reset | `@check(..., fresh=True)` starts with nothing stored, and what the board had is put back afterwards. `board.restart()`, `board.restarting()` and `board.read_flash()` do the rest. Example: `1200_settings.py` |
| A file on the SD card | `board.put_file()`, and `board.card()` to prove that no other file changed |
| Something the tool can measure only indirectly, such as a smooth slide by its frame rate | Write a check, with `try_later` saying what a person should look at some time |
| A command that `main/impl/Bench.cpp` does not have yet | Add it there if it is small, such as one more setting or event. If it needs new test equipment, treat it as the next row |
| A real power cut, parts, wiring, measuring, or how something looks, feels or sounds | `NEEDS_HANDS` if the ticket depends on it, otherwise `try_later` |

A ticket without a check file still gets the check that it starts and runs for a minute without a fault. That is worth running for any firmware change.

## 2. Write the check

Put it in `tools/bench/checks/<ticket>_<name>.py`, committed on the ticket's branch. `1203_brightness.py` is a good example, and `class Board` in `tools/bench/device.py` has everything a check can use on the board.

```python
from runner import check

NEEDS_HANDS = ["Read the label of the speaker"]  # Leave out if there is nothing


def swipe_to_the_clock(board, to_x):
    board.show("WelcomeScreen")
    board.drag(300, 180, to_x, 180)
    board.watch(0.5)
    board.expect(board.open()["screen"] == "ClockScreen", "Swiping left did not open the clock")


@check("Swiping left opens the clock", must_fail=lambda board: swipe_to_the_clock(board, 290))  # Too short
def swipes(board):
    swipe_to_the_clock(board, 60)
```

- `must_fail` runs the same check with a deliberate mistake, and has to fail. Make the mistake in what the board does, not in the comparison, so that it shows the check would notice a real fault.
- Take limits from the ticket or the docs, and write down where they come from. If the firmware misses a limit, fix the firmware or report it.
- Any crash, watchdog message, restart or service that did not start fails the check by itself.

To try things out first: `bench.py flash bench`, then `bench.py cmd "tap 180 90"` and `bench.py shot picture.png`. Afterwards `bench.py flash normal`.

## 3. Run it

Commit first, so that the report names the code it tested. Then run it in the background: the first run in a checkout builds for about 40 minutes, later ones only what changed, and other sessions may be ahead in the queue. It takes the board only after building.

| Result | Exit code | What to do |
|---|---|---|
| `passed` | 0 | The item is proved |
| `passed, try later` | 0 | The item is proved. Its "try by hand" lines go on the user's list, see below |
| `failed` | 1 | Find the cause in `serial.log` in the report's folder. Fix the firmware, or the check if that is wrong, and run it again |
| `could not run` | 2 | Says nothing about the firmware and never counts as a pass. Fix the stated reason and run it again. After two tries, report it |
| `needs hands` | 3 | The checks passed, and the listed steps are left for the user |

Done when every "Check on the board" item is proved by a report for the final commit, or is in the report as something only a person can do.

Give `report.md` word for word to whoever keeps the ticket: the orchestrator, or add it as a comment yourself if the user asked you directly. Lines under "To try by hand some time" also go to ticket 1290, as a comment that names the ticket they come from. They hold up nothing.
