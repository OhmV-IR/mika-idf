import time

from runner import check

SECONDS = 1.5  # How far the times may be off


def dims_and_turns_off(board, dim_after, off_after, expected_dim):
    board.set("dim_after", dim_after)
    board.set("off_after", off_after)
    board.follow_events()
    board.tap(180, 330)  # The idle time starts when it is over
    touched = time.monotonic()
    dimmed = board.wait_event("screen dimmed", expected_dim + 5) - touched
    off = board.wait_event("screen off", off_after - dim_after + 5) - touched
    board.expect(abs(dimmed - expected_dim) < SECONDS, f"It dimmed after {dimmed:.1f} s instead of {expected_dim} s")
    board.expect(abs(off - off_after) < SECONDS, f"It turned off after {off:.1f} s instead of {off_after} s")
    board.note(f"Dimmed after {dimmed:.1f} s and turned off after {off:.1f} s, set to {dim_after} s and {off_after} s")


@check("Dims and turns off after the times in the settings", must_fail=lambda board: dims_and_turns_off(board, 9, 14, 5))
def idle(board):
    dims_and_turns_off(board, 5, 12, 5)
    dims_and_turns_off(board, 20, 25, 20)


def first_touch_only_wakes(board, state, already_awake=False):
    board.set("dim_after", 5)
    board.set("off_after", 10)
    board.show("WelcomeScreen")
    board.follow_events()
    board.tap(180, 330)
    board.wait_event(f"screen {state}", 15)
    if already_awake:
        board.tap(180, 330)
    board.drag(300, 180, 60, 180, 200)
    board.wait_event("screen active", 2)
    board.watch(0.5)
    board.expect(board.open()["screen"] == "WelcomeScreen", f"The swipe that woke the {state} screen also opened the clock")
    board.drag(300, 180, 60, 180, 200)
    board.watch(0.5)
    board.expect(board.open()["screen"] == "ClockScreen", "The swipe after that did nothing")


@check("A touch wakes a dimmed and a dark screen, and does nothing else",
       must_fail=lambda board: first_touch_only_wakes(board, "dimmed", already_awake=True),
       try_later="Look whether changes are smooth and nothing flickers at 5% brightness")
def wakes(board):
    for state in ("dimmed", "off"):
        first_touch_only_wakes(board, state)
