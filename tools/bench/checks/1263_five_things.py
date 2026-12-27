from runner import check

FADE = 1.2  # Seconds from the instruction to the active phase, or from one activity to the next, with room to spare


def name_things(board, taps):
    board.show("RelaxFiveThingsScreen")
    board.watch(0.5)
    board.tap(180, 100)  # Ends the instruction, and is not a thing
    board.watch(FADE)
    for _ in range(taps):
        board.tap(180, 100)
        board.watch(0.6)  # A part of the ring fills in 0.4 s
        board.expect(board.open()["screen"] == "RelaxFiveThingsScreen", "It moved on too early")
    board.watch(2.5 + FADE)  # UI_RELAX_REACTION_MS
    board.expect(board.open()["screen"] == "RelaxColorsScreen", f"It did not move on after {taps} taps")


@check("The fifth thing moves on to the next relax activity", must_fail=lambda board: name_things(board, 4),
       try_later="Open Relax, skip to \"Name 5 things you can see\" and tap 5 times. Look whether the ring appears and "
                 "each part of it fills smoothly, and whether the dots look as soft as in Figma")
def five_things(board):
    name_things(board, 5)


def wait_a_minute(board, waits):
    board.show("RelaxFiveThingsScreen")
    board.watch(0.5)
    board.tap(180, 100)
    board.watch(FADE)
    board.tap(180, 100)
    if waits:
        board.watch(60)
    else:
        board.tap(208, 312)  # The skip button
        board.watch(FADE)
    board.expect(board.open()["screen"] == "RelaxFiveThingsScreen", "It did not wait for the user")


@check("It waits as long as the user needs", must_fail=lambda board: wait_a_minute(board, False))
def no_time_pressure(board):
    wait_a_minute(board, True)
