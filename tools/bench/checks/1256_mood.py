from device import fields
from runner import check

NOON = 1830427200  # 2028-01-02T12:00:00Z. Without a time zone, local time is UTC
DAY = 24 * 60 * 60
RING = {"SadFace": 47, "NeutralFace": 143, "HappyFace": 239}  # Where ChosenRing is around each, from ui_MoodPickerScreen.c


def set_clock(board, seconds):
    board.follow_events()
    board.command(f"clock set {seconds}")
    board.wait_event("clock_change jumped=1 .*", 5)


def choose(board, face):
    board.show("MoodPickerScreen")
    board.watch(0.5)
    board.tap(face)
    board.watch(1)
    board.expect(board.open()["screen"] == "MoodPickerScreen", "The mascot had no time to react")
    board.watch(3)
    board.expect(board.open()["screen"] == "MoodChartScreen", "The chart did not open after the reaction")


def expect_chosen(board, face):
    board.show("ClockScreen")  # Or the picker would stay as it is, if it is open
    board.show("MoodPickerScreen")
    board.watch(0.5)
    marked, place = board.device.request("where ChosenRing")  # Not with where(), because without a mood there is none
    board.expect(marked and fields(place)["x"] == RING[face], f"{face} is not marked: {place}")


def keeps(board, before_restart=lambda board: None):
    set_clock(board, NOON)
    choose(board, "SadFace")
    expect_chosen(board, "SadFace")
    choose(board, "HappyFace")  # Which replaces it
    set_clock(board, NOON + DAY)
    choose(board, "NeutralFace")
    board.watch(3)  # Until it is in flash
    before_restart(board)
    board.restart()
    board.watch(3)
    expect_chosen(board, "NeutralFace")
    saved = board.read_flash("storage")
    for line in (b"day 2028-01-02 happy\n", b"day 2028-01-03 neutral\n"):
        board.expect(line in saved, f"{line} is not in flash")
    board.note("Two days, one of them changed, were there after a restart")


@check("A tap saves the mood of today, and it is there after a restart", fresh=True,
       must_fail=lambda board: keeps(board, lambda board: choose(board, "SadFace")),
       try_later="Choose a mood with a finger: do the faces, the reaction and its 2.5 seconds feel right?")
def saved(board):
    keeps(board)


def refuses(board, before_looking=lambda board: None):
    board.command("clock forget")
    board.restart()
    board.watch(3)
    board.expect(not fields(board.command("clock"))["trusted"], "The board trusts a time that nobody told it")
    before_looking(board)
    board.show("MoodPickerScreen")
    board.watch(0.5)
    board.shot("mood-without-the-date")
    board.tap(180, 256)
    board.watch(1)
    board.expect(board.open()["screen"] == "ClockSettingsScreen", "The button does not open the clock settings")


@check("Without the date it says so, and leads to the clock settings", fresh=True,
       must_fail=lambda board: refuses(board, lambda board: set_clock(board, NOON)))
def no_date(board):
    refuses(board)
