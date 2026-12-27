from runner import check, crash


@check("Runs for 10 minutes with no watchdog resets", must_fail=crash)
def ten_minutes(board):
    board.watch(600)
    board.note(f"Uptime {board.info()['uptime'] // 1000} s, {board.memory()['internal'] // 1024} KB of internal memory free")


def held_up(board):
    board.command("spin 8000")
    board.watch(10)


@check("The watchdog is on, and does not complain while screens change", must_fail=held_up)
def watchdog(board):
    for _ in range(10):
        for screen in ("ClockScreen", "WelcomeScreen"):
            board.show(screen)
            board.watch(0.5)
