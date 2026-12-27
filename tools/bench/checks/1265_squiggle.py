import time

from device import CouldNotRun
from runner import check

# Where the middle of the dot is on the line from Figma after so many of its 40 seconds
PLACES = {0: (21, 167), 10: (122, 60), 20: (121, 256), 30: (211, 66)}
NEAR = 25  # px, which is half a second


def wait_for_the_dot(board):
    end = time.monotonic() + 5
    while True:
        try:
            board.where("LeadDot")
            return time.monotonic()
        except CouldNotRun:  # No such layer yet
            if time.monotonic() > end:
                raise
            board.watch(0.05)


def follows_the_line(board, covered=0):
    board.show("WelcomeScreen")
    board.watch(1)
    before = board.memory()
    board.show("RelaxSquiggleScreen")
    board.watch(1)
    board.tap(180, 180)  # Ends the instruction
    started = wait_for_the_dot(board)
    for seconds, (x, y) in PLACES.items():
        board.watch(max(started + seconds - time.monotonic(), 0))
        dot = board.where("LeadDot")
        off = max(abs(dot["x"] + 11 - x), abs(dot["y"] + 11 - y))
        board.expect(off < NEAR, f"After {seconds} s the dot was {off} px from its place")
        if covered and seconds == 0:
            board.drag(180, 10, 180, 250, 200)  # Quick settings, below which it stands still
            board.watch(covered)
            board.drag(180, 300, 180, 60, 200)
    after = board.memory()
    drawings = before["psram"] - after["psram"]
    board.expect(drawings > 200 * 1024, f"The line and its trail are not drawn: only {drawings} bytes of PSRAM in use")
    board.watch(started + 39 - time.monotonic())
    board.expect(board.open()["screen"] == "RelaxSquiggleScreen", "It ended too early")
    board.watch(2.5)
    board.expect(board.open()["screen"] == "RelaxEndScreen", "The session did not go on after 40 s")
    board.note(f"The dot was within {NEAR} px of its place after {', '.join(map(str, PLACES))} s, and the end screen came "
               f"after 40 s. The screen took {drawings // 1024} KB of PSRAM and "
               f"{(before['internal'] - after['internal']) // 1024} KB of internal memory")


@check("The dot follows the line in 40 seconds, and then the session goes on",
       must_fail=lambda board: follows_the_line(board, covered=5),
       try_later="Follow the squiggle in a relax session, and look whether the dot moves smoothly and calmly")
def squiggle(board):
    follows_the_line(board)
