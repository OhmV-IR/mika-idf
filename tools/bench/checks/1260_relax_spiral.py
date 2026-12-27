import math

from runner import check

END = 6 * math.pi  # Of the spiral, as an angle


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


def trace(board, beside=0):
    board.show("RelaxSpiralScreen")
    board.tap(180, 180)  # Ends the instruction
    board.watch(1)
    rates, longest_gap, longest_drawing = [], 0, 0
    for start, end in straight_pieces():
        begin, finish = spiral(start, beside), spiral(end, beside)
        board.frames()
        board.drag(*begin, *finish, round(math.dist(begin, finish) / 0.3))  # 300 px, or 4 cm, per second
        frames = board.frames()
        if end == END:
            break  # The reaction is there now, without the dot
        dot = board.where("FingerDot")
        behind = math.dist((dot["x"] + 15, dot["y"] + 15), finish)
        # Lifting it loses the last 30 ms, which is 9 px, and it may also be where the straight piece is beside the line
        board.expect(behind < 25, f"The line stopped {behind:.0f} px behind the finger")
        if frames["span"] > 400:
            rates.append(250 * (frames["count"] - 1) / frames["span"])
            longest_gap = max(longest_gap, frames["gap"])
            longest_drawing = max(longest_drawing, frames["drawing"])
    # docs/feature-design.md: a slide of 250 ms was smooth with 13.2 frames, and not with 8.0
    board.expect(min(rates) >= 10, f"Only {min(rates):.1f} frames in 250 ms")
    board.expect(longest_gap <= 60, f"The line stood still for {longest_gap} ms")
    board.watch(4)  # The reaction, and then the next activity
    board.expect(board.open()["screen"] == "RelaxFiveThingsScreen", "The end of the spiral did not open the next activity")
    board.note(f"At least {min(rates):.1f} frames in 250 ms, the longest gap was {longest_gap} ms and the longest drawing "
               f"{longest_drawing} ms")


@check("Tracing the spiral is smooth and keeps up with the finger",
       must_fail=lambda board: trace(board, beside=60),  # Too far beside the line
       try_later="Trace the spiral with a finger, and feel whether the line keeps up with it")
def tracing(board):
    trace(board)
