from runner import check

PRESETS = {"Preset1Button": 60, "Preset5Button": 300, "Preset10Button": 600, "Preset25Button": 1500}


def stay_awake(board):
    """A press or a tap on a dimmed screen only wakes it"""
    board.set("off_after", 3600)
    board.set("dim_after", 600)


def open_timer(board):
    """From home, by the BOOT button and the menu. Without a timer, or that would open"""
    board.command("timer 0")
    board.show("NowPlayingScreen")
    board.press("single")
    board.watch(0.8)
    board.tap("TimerEntry")
    board.watch(0.8)
    screen = board.open()["screen"]
    board.expect(screen == "TimerSetScreen", f"The menu's Timer opened {screen}")


def quick(board, presets, layer=None):
    stay_awake(board)
    for button, seconds in presets.items():
        open_timer(board)
        board.follow_events()
        board.tap(layer or button)
        started = board.wait_event(f"timer running {seconds} {seconds}", 3)
        screen = board.open()["screen"]
        board.expect(screen == "TimerRunningScreen", f"After the start {screen} was open")
        counted = board.wait_event(f"timer running {seconds} {seconds - 3}", 6) - started
        board.expect(2 <= counted <= 4.5, f"3 seconds of the timer took {counted:.1f} s")
    board.note(f"{len(presets)} quick choices each started with one tap and counted down")


@check("Each quick choice starts its timer with one tap, from the menu", must_fail=lambda board: quick(board, PRESETS, "Title"))
def quick_choices(board):
    quick(board, PRESETS)
    open_timer(board)
    board.shot("TimerSetScreen")


def custom(board, seconds, steps):
    """Goes through the custom screens with a tap on the box, as often as steps"""
    stay_awake(board)
    board.command("timer 0")
    board.show("TimerSetScreen")
    board.watch(0.5)
    board.tap("CustomButton")
    board.watch(0.8)
    screen = board.open()["screen"]
    board.expect(screen == "TimerHoursScreen", f"Custom opened {screen}")
    board.follow_events()
    for _ in range(steps):
        board.tap(180, 185)
        board.watch(0.8)
    board.wait_event(f"timer running {seconds} .*", 3)


@check("A custom time starts the timer, and is remembered after a restart",
       must_fail=lambda board: (board.set("timer_custom", 4679), custom(board, 4679, 2)))  # Not on to the seconds
def custom_time(board):
    board.set("timer_custom", 4679)  # 1:17:59
    custom(board, 4679, 3)

    board.command("timer 0")
    board.show("TimerSetScreen")
    board.watch(0.5)
    board.tap("CustomButton")
    board.watch(0.8)
    board.tap(245, 185)  # The next hour
    board.watch(1.2)
    board.follow_events()
    for _ in range(3):
        board.tap(180, 185)
        board.watch(0.8)
    board.wait_event("timer running 8279 .*", 3)  # 2:17:59
    board.expect(board.get("timer_custom") == 8279, "The custom time was not kept")

    board.watch(5)  # Until it is in flash
    board.restart()
    custom(board, 8279, 3)
    board.note("2:17:59 set on the pickers, and offered again after a restart")
    board.command("timer 0")
