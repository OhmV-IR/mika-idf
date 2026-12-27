import math

from device import fields
from runner import check

END = 6 * math.pi  # Of the spiral, as an angle
LONG = 400  # ms. Pieces that take longer show how smooth it is


def spiral(angle, beside=0):
    """The same line as in main/ui/components/ui_Spiral.c, or so many px further out"""
    x, y = 10.4078 * angle * math.cos(angle), 11.0784 * angle * math.sin(angle)
    out = 1 + beside / max(math.hypot(x, y), 1)
    return tuple(min(max(round(place), 8), 351) for place in (163.816 + x * out, 193.992 + y * out))


def straight_pieces():
    """Drags are straight, so the finger traces in pieces that stay within 25 px of the line. It may be 40 px beside it."""
    start = 0
    while start < END:
        end = start
        while end < END:
            further = min(end + 0.05, END)
            (x0, y0), (x1, y1) = spiral(start), spiral(further)
            middle_x, middle_y = spiral((start + further) / 2)
            if math.hypot((x0 + x1) / 2 - middle_x, (y0 + y1) / 2 - middle_y) > 25:
                break
            end = further
        yield start, end
        start = end


def trace(board, beside=0, hold_up=0):
    """Traces it to the end. Returns the fewest frames in 250 ms of a piece. hold_up: ms that the UI stands still in each"""
    board.show("WelcomeScreen")  # Or the spiral of a round before this one would stay
    board.tap(180, 330)  # The display may have dimmed, and then the first touch only wakes it
    board.show("RelaxSpiralScreen")
    board.tap(180, 180)  # Ends the instruction
    board.watch(1)
    rates, longest, busy = [], 0, 0
    for start, end in straight_pieces():
        begin, finish = spiral(start, beside), spiral(end, beside)
        ms = round(math.dist(begin, finish) / 0.3)  # 300 px, or 4 cm, per second
        board.command("frames start")
        if hold_up and ms > LONG:
            board.command(f"spin {hold_up}")
        board.drag(*begin, *finish, ms)
        shown = fields(board.command("frames"))
        if end == END:
            break  # The reaction is there now, without the dot
        dot = board.where("FingerDot")
        behind = math.dist((dot["x"] + 15, dot["y"] + 15), finish)
        # The dot must still touch the finger, and its radius is 15 px. Lifting loses up to 30 ms, which is 9 px
        board.expect(behind < 25, f"The line stopped {behind:.0f} px behind the finger")
        if ms > LONG:
            rates.append(250 * shown["frames"] / ms)
            longest = max(longest, shown["longest"])
            busy = max(busy, shown["busy"] / max(shown["frames"], 1))
    board.note(f"At least {min(rates):.1f} frames in 250 ms, at most {longest} ms apart, and {busy:.0f} ms of work each")
    return min(rates)


def to_the_end(board, beside=0):
    trace(board, beside)
    board.watch(4)  # The reaction, and then the next activity
    board.expect(board.open()["screen"] == "RelaxFiveThingsScreen", "The end of the spiral did not open the next activity")


@check("The spiral keeps up with the finger, and its end opens the next activity",
       must_fail=lambda board: to_the_end(board, beside=60))  # Too far beside the line
def keeps_up(board):
    to_the_end(board)


def smoothly(board, hold_up=0):
    rate = trace(board, hold_up=hold_up)
    # docs/feature-design.md: a slide of 250 ms was smooth with 13.2 frames, and not with 8.0. The line moves 12.5 times
    board.expect(rate >= 10, f"Only {rate:.1f} frames in 250 ms")


@check("Tracing the spiral is smooth", must_fail=lambda board: smoothly(board, hold_up=350),
       try_later="Trace the spiral with a finger, and feel whether the line keeps up with it")
def smooth(board):
    smoothly(board)
