"""Choosing the time zone on TimezoneScreen. The finger moves as on the PC in tools/ui_check/sim/tests.c, but here the
lists are the real ones, with up to 104 cities, and the choice goes through the board's flash."""
from runner import check

TOP_ROW = (180, 84)  # The middle of the first whole row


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


@check("A city and Automatic are chosen with a finger, and the city is kept over a restart", fresh=True,
       must_fail=lambda board: choose(board, city_at=(180, 30)),  # The title
       try_later="Scroll the cities of North America with a finger, and see that it is smooth")
def chosen(board):
    choose(board)
    board.watch(5)  # Until it is in flash
    board.restart()
    board.expect(zone(board) == "automatic=0 zone=Asia/Aden", f"After a restart: {zone(board)}")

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
