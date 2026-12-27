from device import CouldNotRun
from runner import check

MINUTES = 25
# The middle of the mark on NowPlayingScreen, which has no name there, because the Figma frame lacks it. Without music on
# the card it is at the top
MARK = (263, 87)


def stay_awake(board):
    """A press or a tap on a dimmed screen only wakes it"""
    board.set("off_after", 3600)
    board.set("dim_after", 600)


def start(board, seconds):
    """Starts a timer and shows it"""
    stay_awake(board)
    board.follow_events()
    board.command(f"timer {seconds}")
    board.wait_event(f"timer running {seconds} {seconds}", 3)
    board.show("NowPlayingScreen")
    board.show("TimerRunningScreen")
    board.watch(0.5)


def steer(board, pause="MainButton"):
    start(board, 300)
    board.shot("running")
    board.tap(pause)
    board.wait_event("timer paused .*", 2)
    board.shot("paused")
    board.watch(4)
    board.expect(board.take_events("timer .*") == [], "The timer went on while paused")
    board.tap("MainButton")
    resumed = board.wait_event("timer running .*", 2)
    for _ in range(3):
        after = board.wait_event("timer running .*", 2)
    board.expect(2 <= after - resumed <= 4, f"3 seconds of the timer took {after - resumed:.1f} s")
    board.tap("CancelButton")
    board.wait_event("timer idle .*", 2)
    board.watch(0.8)
    screen = board.open()["screen"]
    board.expect(screen == "NowPlayingScreen", f"After Cancel {screen} was open")


@check("Pause, Resume and Cancel work by touch", must_fail=lambda board: steer(board, "Caption"))
def buttons(board):
    steer(board)


def plays(board, during):
    """If anything can be heard on the wire to the speaker"""
    heard, _ = board.listen(2, during)
    return abs(heard).max() >= 0.002


def need_songs(board):
    board.set("muted", 0)
    board.set("volume", 30)
    board.watch(3)  # Until the library is loaded
    if not plays(board, lambda: board.press("double")):
        raise CouldNotRun(f"No music played. The SD card needs songs for {MINUTES} minutes")


def leave_and_return(board, mark=MARK):
    need_songs(board)
    board.press("double")  # Stops them again
    start(board, 8)
    board.drag(80, 180, 280, 180)
    board.watch(1)
    screen = board.open()["screen"]
    board.expect(screen == "NowPlayingScreen", f"Swiping right opened {screen}")
    board.shot("mark")
    board.wait_event("timer ringing 8 0", 9)
    board.watch(1.5)  # RingingScreen ignores a tap that comes too soon
    board.tap("StopButton")
    board.wait_event("timer finished 8 0", 2)
    board.watch(1)
    board.tap(*mark)
    board.watch(0.8)
    screen = board.open()["screen"]
    board.expect(screen == "TimerRunningScreen", f"The mark opened {screen}")
    board.shot("finished")
    board.tap("MainButton")
    board.wait_event("timer running 8 8", 2)
    board.command("timer 0")


@check("It rings behind another screen, and the mark leads back to run it again",
       must_fail=lambda board: leave_and_return(board, (175, 87)))
def mark(board):
    leave_and_return(board)


def on_time(board, seconds, set_to):
    """The PC's clock stands in for the phone. Its steady clock is good to a few hundredths of a second in 25 minutes"""
    need_songs(board)
    board.follow_events()
    board.command(f"timer {set_to}")
    started = board.wait_event(f"timer running {set_to} {set_to}", 3)
    rang = board.wait_event(f"timer ringing {set_to} 0", seconds + 5)
    off = rang - started - seconds
    board.note(f"{seconds} seconds during music took {off:+.2f} s more than on the PC")
    board.expect(abs(off) <= 1, f"The timer was {off:+.2f} s off")  # The limit is the ticket's
    board.watch(1.5)  # RingingScreen ignores a tap that comes too soon
    board.tap("StopButton")
    board.watch(1)
    # The music only comes back after the ringing if it still played when that began
    if not plays(board, lambda: None):
        raise CouldNotRun("The music ended before the timer did")
    board.command("timer 0")
    board.press("double")


@check(f"{MINUTES} minutes during music are within 1 second", must_fail=lambda board: on_time(board, 60, 62))
def accuracy(board):
    on_time(board, MINUTES * 60, MINUTES * 60)
