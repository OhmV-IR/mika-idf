"""Choosing the time zone on TimezoneScreen, and setting the clock by hand from ClockSettingsScreen. The finger moves as on
the PC in tools/ui_check/sim/tests.c, but here the lists are the real ones, with up to 104 cities, the choice goes through
the board's flash and the time through its clock chip."""
from device import fields
from runner import check

TOP_ROW = (180, 84)  # The middle of the first whole row
BOX = (180, 185)     # Of a number picker. A tap goes on
NEXT = (240, 185)    # The number right of the box. A tap chooses it


def bring_into_view(board, row):
    """Scrolls until the middle of the row is where a finger can reach it"""
    for _ in range(10):
        place = board.where(row)
        middle = place["y"] + place["height"] // 2
        if place["visible"] and 60 <= middle <= 290:
            return
        distance = max(-120, min(120, 180 - middle))
        board.drag(180, 180, 180, 180 + distance, 400)
        board.watch(0.6)
    board.expect(False, f"{row} can't be scrolled into view")


def tap_row(board, row):
    bring_into_view(board, row)
    board.tap(row)
    board.watch(1)


def zone(board):
    return board.command("zone")


def choose(board, city_at=TOP_ROW):
    board.show("TimezoneScreen")
    board.watch(0.5)
    tap_row(board, "AsiaRow")
    board.expect(board.open()["screen"] == "TimezoneCitiesScreen", "Tapping Asia did not open its cities")
    board.tap(*city_at)  # Nothing is chosen yet, so the list starts with its first city
    board.watch(1)
    board.expect(board.open()["screen"] == "TimezoneScreen", "Tapping a city did not go back to the regions")
    board.expect(zone(board) == "automatic=0 zone=Asia/Aden", f"Tapping the first city of Asia chose {zone(board)}")


def choose_and_restart(board, before_restart=lambda board: None):
    choose(board)
    before_restart(board)
    board.watch(5)  # Until it is in flash
    board.restart()
    board.expect(zone(board) == "automatic=0 zone=Asia/Aden", f"After a restart: {zone(board)}")


@check("A city and Automatic are chosen with a finger, and the city is kept over a restart", fresh=True,
       must_fail=lambda board: choose_and_restart(board, lambda board: board.command("zone auto")),  # The city is lost
       try_later="Scroll the cities of North America with a finger, and see that it is smooth")
def chosen(board):
    choose_and_restart(board)

    board.show("TimezoneScreen")
    board.watch(0.5)
    tap_row(board, "AutomaticRow")
    board.expect(zone(board).startswith("automatic=1"), f"Tapping Automatic gave {zone(board)}")

    tap_row(board, "NorthAmericaRow")  # The longest list
    memory = board.memory()
    board.expect(board.open()["screen"] == "TimezoneCitiesScreen", "Tapping North America did not open its cities")
    for _ in range(5):
        board.drag(180, 280, 180, 80, 150)
        board.watch(1)
    board.note(f"With the cities of North America open, LVGL had {memory['lvgl']} bytes free, the largest piece "
               f"{memory['lvgl_largest']}")


def step(board, place, screen):
    """Taps, and expects this screen afterwards"""
    board.tap(*place)
    board.watch(1.5)  # The numbers move for up to 0.7 s, and the screens slide
    board.expect(board.open()["screen"] == screen, f"Expected {screen} after tapping {place}, not {board.open()['screen']}")


def clock(board):
    return fields(board.command("clock"))


def set_by_hand(board, before_restart=lambda board: None):
    board.command("clock forget")  # As after losing all power
    board.restart()
    board.watch(3)
    board.expect(not clock(board)["trusted"], "The board trusts a time that nobody told it")
    board.show("ClockSettingsScreen")
    board.watch(1)
    # The pickers start at 1 January 2026, 12:00. Each gets one more than that
    step(board, ("TimeRow",), "AlarmHourScreen")
    step(board, NEXT, "AlarmHourScreen")
    step(board, BOX, "AlarmMinuteScreen")
    step(board, NEXT, "AlarmMinuteScreen")
    step(board, BOX, "AmPmScreen")
    step(board, ("PmRow",), "DateYearScreen")
    board.expect(not clock(board)["trusted"], "The clock was set before the date was chosen")
    step(board, (280, 185), "DateYearScreen")  # The years are further apart
    step(board, BOX, "DateMonthScreen")
    step(board, NEXT, "DateMonthScreen")
    step(board, BOX, "DateDayScreen")
    step(board, NEXT, "DateDayScreen")
    step(board, BOX, "ClockSettingsScreen")
    set_to = clock(board)
    board.expect(set_to["trusted"] and set_to["local"].startswith("2027-02-02T13:01"),
                 f"After setting 2 February 2027 1:01 PM by hand: {set_to}")
    board.shot("clock-set-by-hand")

    board.watch(5)  # Until it is in the clock chip
    before_restart(board)
    board.restart()
    board.follow_events()
    board.watch(10)
    kept = clock(board)
    board.expect(kept["trusted"] and kept["local"].startswith("2027-02-02T13:0"), f"After a restart: {kept}")
    board.expect(not board.take_events("wifi connected"), "The board was connected, so the time may be the server's")
    board.note(f"Set by hand to 2027-02-02 13:01, and after a restart without Wi-Fi it is {kept['local']}")


@check("A time and date set by hand with the pickers are kept over a restart without Wi-Fi", fresh=True,
       must_fail=lambda board: set_by_hand(board, lambda board: board.command("clock forget")))
def by_hand(board):
    set_by_hand(board)
    board.command("clock forget")  # It is not the right time
