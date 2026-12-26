import secrets

from runner import check

ROWS = {
    "SettingsScreen": {"WifiRow": "WifiListScreen", "DisplayRow": "DisplaySettingsScreen", "StorageRow": "StorageScreen",
                       "AboutRow": "AboutScreen"},
    "DisplaySettingsScreen": {"DimRow": "DimAfterScreen", "TurnOffRow": "TurnOffAfterScreen"},
    "AboutScreen": {"LicencesRow": "LicencesScreen"},
}


def bring_into_view(board, row):
    """Scrolls until the middle of the row is where a finger can reach it"""
    for _ in range(8):
        place = board.where(row)
        middle = place["y"] + place["height"] // 2
        if place["visible"] and 60 <= middle <= 290:
            return place
        distance = max(-120, min(120, 180 - middle))
        board.drag(180, 180, 180, 180 + distance, 400)
        board.watch(0.6)
    board.expect(False, f"{row} can't be scrolled into view")


def taps(board, rows, off_by=0):
    count = 0
    for screen, pages in rows.items():
        for row, page in pages.items():
            for part in (0.3, 0.5, 0.7):   # Of the width of the row
                for down in (0.25, 0.75):  # Of its height
                    board.show(screen)
                    board.watch(0.3)
                    place = bring_into_view(board, row)
                    x, y = place["x"] + int(place["width"] * part), place["y"] + int(place["height"] * down)
                    board.tap(x, y + off_by * place["height"])
                    board.watch(0.5)
                    opened = board.open()["screen"]
                    board.expect(opened == page, f"Tapping {row} at {x}, {y} opened {opened} instead of {page}")
                    count += 1
    board.note(f"{count} taps, 6 on each row, all opened the right page")


@check("Every row opens its page, wherever it is tapped",
       must_fail=lambda board: taps(board, {"SettingsScreen": {"DisplayRow": "DisplaySettingsScreen"}}, off_by=1),
       try_later="Tap the rows of the settings with a finger")
def rows(board):
    taps(board, ROWS)


def reset(board, before_looking=lambda secret: None):
    secret = f"bench-{secrets.token_hex(8)}"
    board.put_file("keep-me.txt", secrets.token_bytes(200))
    card = board.card()
    normal = {name: board.get(name) for name in ("brightness", "dim_after", "off_after")}  # Nothing was stored yet
    board.command(f"secret {secret}")
    board.command("set brightness 40")
    board.command("set dim_after 60")
    board.watch(5)  # Until they are in flash
    board.expect(secret.encode() in board.read_flash("nvs"), "The secret did not get into flash, so this check proves nothing")
    board.expect(board.get("brightness") == 40, "The brightness was not remembered")

    board.show("AboutScreen")
    board.watch(0.3)
    bring_into_view(board, "FactoryResetRow")
    board.tap("FactoryResetRow")
    board.watch(1)
    board.expect(board.open()["message"] == "MessageDialog", "The factory reset did not ask for confirmation")
    with board.restarting():
        board.tap("MainButton")

    before_looking(secret)
    board.expect(board.command("secret") == "setting=0 file=0", "Some data is still there after the factory reset")
    board.expect({name: board.get(name) for name in normal} == normal, "Some settings did not go back to normal")
    board.expect(board.wifi("saved") == "0", "A Wi-Fi network is still saved")
    board.expect(board.card() == card, "Something on the SD card changed")
    for partition in ("nvs", "storage"):
        board.expect(secret.encode() not in board.read_flash(partition), f"The secret can still be read from the {partition} partition")
    board.note(f"Nothing was left in flash. The {card['files']} files on the SD card are unchanged")


@check("A factory reset erases everything in flash and nothing on the SD card", fresh=True,
       must_fail=lambda board: reset(board, lambda secret: board.command(f"secret {secret}")))
def factory_reset(board):
    reset(board)
