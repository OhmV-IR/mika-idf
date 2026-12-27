import time
from datetime import datetime, timezone

from PIL import ImageChops

from device import CouldNotRun, fields
from runner import check

TOO_EARLY = 1         # Seconds. RingingScreen ignores a tap for half a second after it appears
SNOOZE = 9 * 60       # Seconds, from main/include/AlarmLogic.h
ROW = (44, 72, 316, 128)  # Of the first alarm, in a list that is not scrolled
NEXT = (180, 185)     # The box on the pickers
ONE_MORE = (240, 185) # The number after the one in the box


def ringing(board):
    return board.open()["ringing"] == "RingingScreen"


def set_clock(board, hour, minute):
    """Local time. A board that starts fresh has no time zone, so it is the same as UTC"""
    board.command(f"clock set {int(datetime(2027, 1, 5, hour, minute, tzinfo=timezone.utc).timestamp())}")
    local = datetime.fromisoformat(fields(board.command("clock"))["local"])
    if (local.hour, local.minute) != (hour, minute):
        raise CouldNotRun(f"The clock shows {local} and not {hour}:{minute:02d}")


def expect_screen(board, name, after):
    board.watch(1)
    now = board.open()["screen"]
    board.expect(now == name, f"{after} opened {now} instead of {name}")


def add_alarm(board):
    """Once, at 7:01 AM: a minute after the time that a new alarm starts with"""
    board.show("AlarmListScreen")
    board.watch(1)
    board.tap("MainButton")
    expect_screen(board, "AlarmHourScreen", "Add alarm")
    board.tap(*NEXT)
    expect_screen(board, "AlarmMinuteScreen", "The hour")
    board.tap(*ONE_MORE)
    board.watch(1.5)
    board.tap(*NEXT)
    expect_screen(board, "AlarmRepeatScreen", "The minute")
    board.tap("Checkbox")
    expect_screen(board, "AlarmListScreen", "The tick")
    return board.shot("alarm-list")


def wait_until_it_rings(board, earliest, latest):
    start = time.monotonic()
    while not ringing(board):
        board.expect(time.monotonic() - start < latest, f"The alarm did not go off within {latest} s")
        board.watch(1)
    waited = time.monotonic() - start
    board.expect(waited > earliest, f"The alarm went off after {waited:.0f} s, before {earliest} s")
    board.watch(TOO_EARLY)


def rings(board, turn_off=False):
    set_clock(board, 6, 59)
    add_alarm(board)
    if turn_off:
        place = board.where("AlarmRow")
        board.tap(place["x"] + place["width"] - 48, place["y"] + place["height"] // 2)
    wait_until_it_rings(board, 90, 130)
    board.shot("alarm-rings")
    board.tap("SnoozeButton")
    board.watch(1)
    board.expect(not ringing(board), "Snooze did not end the ringing")
    wait_until_it_rings(board, SNOOZE - 15, SNOOZE + 10)
    board.tap("StopButton")
    board.watch(1)
    board.expect(not ringing(board), "Stop did not end the ringing")


@check("An alarm set two minutes ahead with the screens rings, comes back after a snooze, and stops", fresh=True,
       must_fail=lambda board: rings(board, turn_off=True),
       try_later="Set an alarm for the morning with a finger. Are its switch and a long press on it easy to hit?")
def alarm_rings(board):
    rings(board)


def survives_a_restart(board, delete=False):
    set_clock(board, 6, 59)
    before = add_alarm(board).crop(ROW)
    if delete:
        board.hold(1000, "AlarmRow")
        board.watch(0.5)
        board.expect(board.open()["message"] == "MessageDialog", "Holding the alarm did not ask whether to delete it")
        board.tap("MainButton")
    board.watch(3)  # Until it is saved
    board.restart()
    board.show("AlarmListScreen")
    board.watch(1)
    after = board.shot("alarm-list-after-restart").crop(ROW)
    board.expect(ImageChops.difference(before, after).getbbox() is None, "The alarm is not as it was before the restart")


@check("An alarm is still there after a restart, and a deleted one is not", fresh=True,
       must_fail=lambda board: survives_a_restart(board, delete=True))
def restart(board):
    survives_a_restart(board)


def without_the_time(board, tell=False):
    board.command("clock forget")
    board.restart()
    board.watch(3)
    if tell:
        set_clock(board, 6, 59)
    board.show("AlarmListScreen")
    board.watch(1)
    board.shot("alarm-list-no-clock")
    board.tap("MainButton")
    expect_screen(board, "ClockSettingsScreen", "The button")


@check("Without the time, the screen leads to the clock settings", fresh=True,
       must_fail=lambda board: without_the_time(board, tell=True))
def no_clock(board):
    without_the_time(board)
