from runner import check


def presses(board, kind, time, times=20):
    board.follow_events()
    for _ in range(times):
        board.press(time)
        board.watch(0.6)  # Longer than the 350 ms in which a second press would make it a double one
        if kind == "long":  # It turned the screen off, and the next press only wakes it
            board.press()
            board.watch(0.6)
    heard = board.take_events("button .*")
    board.expect(heard == [f"button {kind}"] * times, f"{times} {kind} presses came in as {heard}")
    board.note(f"{times} of {times} {kind} presses")


# A press of 10 ms is what a contact that bounces looks like, and is ignored
@check("20 single, double and long presses are all told apart", must_fail=lambda board: presses(board, "single", "10"),
       try_later="Press the real button a few times: once, twice and long")
def all_kinds(board):
    for kind in ("single", "double", "long"):
        presses(board, kind, kind)


def wakes(board, state, already_awake=False):
    board.set("dim_after", 5)
    board.set("off_after", 10)
    board.follow_events()
    board.wait_event(f"screen {state}", 15)
    if already_awake:
        board.press()
        board.watch(0.6)
    board.follow_events()
    board.press()
    board.watch(0.6)
    board.expect(board.take_events("(screen|button) .*") == ["screen active"], f"The press on a {state} screen did more than wake it")
    board.press()
    board.watch(0.6)
    board.expect(board.take_events("button .*") == ["button single"], "The press after that did not count")


# Also what is left of ticket 1203
@check("A press wakes a dimmed and a dark screen, and does nothing else",
       must_fail=lambda board: wakes(board, "dimmed", already_awake=True))
def wake(board):
    for state in ("dimmed", "off"):
        wakes(board, state)


def turns_off(board, time):
    board.follow_events()
    board.press(time)
    board.wait_event("screen off", 1)
    board.no_event("screen active", 2)


@check("A long press turns the screen off", must_fail=lambda board: turns_off(board, "single"))
def long_press(board):
    turns_off(board, "long")
