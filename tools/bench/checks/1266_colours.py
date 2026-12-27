from runner import check

ORIGINAL = -1
SCREENS = ("ClockScreen", "AlarmHourScreen", "AppMenuScreen", "ToDoScreen", "QuickSettingsScreen")


def unlock(board):
    board.command("unlock")
    board.restart()


def backgrounds(board, name):
    """The colour near the lower edge of some screens"""
    colours = []
    for screen in SCREENS:
        board.show(screen)
        board.watch(0.5)
        colours.append(board.shot(f"{name}-{screen}").convert("RGB").getpixel((180, 355)))
    return colours


def choose(board, button):
    """Opens the picker, drags to a colour and answers. Returns the colour that is set then."""
    board.show("ClockScreen")
    board.show("ColorPickerScreen")
    board.watch(0.5)
    board.drag(180, 60, 60, 110, 800)
    board.watch(0.3)
    board.expect(board.open()["screen"] == "ColorPickerScreen", "The drag also counted as a swipe")
    board.expect(board.get("theme") == ORIGINAL, "The colour changed before the user kept it")
    board.tap(button)
    board.watch(0.7)
    return board.get("theme")


def keeps(board, button):
    unlock(board)
    before = backgrounds(board, "before")
    board.expect(choose(board, "CancelButton") == ORIGINAL, "Cancel changed the colour")
    hue = choose(board, button)
    board.expect(hue != ORIGINAL, "The chosen colour was not kept")
    board.expect(board.open()["screen"] == "ClockScreen", "The picker did not close")
    board.watch(5)  # Until it is in flash
    board.restart()
    board.expect(board.get("theme") == hue, "The colour was gone after a restart")
    after = backgrounds(board, "after")
    for screen, old, new in zip(SCREENS, before, after):
        board.expect(old != new, f"{screen} still has the old background")
    board.expect(len(set(after)) == 1, f"The backgrounds differ: {after}")
    board.note(f"Hue {hue} on {len(SCREENS)} screens, also after a restart")


@check("A colour that is kept is on every screen, also after a restart", fresh=True,
       must_fail=lambda board: keeps(board, "CancelButton"),
       try_later="Drag slowly over the gradient, and look whether the colours follow the finger smoothly. Keep a yellow, a "
                 "green and a blue one, and look whether titles, icons and buttons are easy to read on the real display")
def keep(board):
    keeps(board, "KeepButton")


def is_locked(board):
    board.show("ColorPickerScreen")
    board.watch(0.5)
    found, _ = board.device.request("where ToDoButton")
    board.expect(found, "The picker is not locked")
    board.drag(180, 60, 60, 110, 800)
    board.watch(0.3)
    board.expect(board.get("theme") == ORIGINAL, "The colour changed while it was locked")
    board.show("ColorPickerScreen")
    board.watch(0.5)
    board.tap("ToDoButton")
    board.watch(0.7)
    board.expect(board.open()["screen"] == "ToDoScreen", "The button did not open the to-do list")


def unlocked_too_soon(board):
    unlock(board)
    is_locked(board)


@check("Without 7 finished days, the picker leads to the to-do list instead", fresh=True, must_fail=unlocked_too_soon)
def locked(board):
    is_locked(board)
