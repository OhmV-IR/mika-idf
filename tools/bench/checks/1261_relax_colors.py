from runner import check

LOOKING = 30  # Seconds, from "Relax" in docs/feature-design.md

NEEDS_HANDS = [
    "Open Relax in the app menu, skip to the colours, and look at the picture for a while. It must look smooth, without "
    "steps in the dark purple and the blue. Its fine grain is part of the design, and so are very faint straight lines, "
    "50 pixels apart. Say so if you can see them"]


def look_at_the_picture(board):
    board.show("WelcomeScreen")  # Or a round before this one could have left it open
    board.show("RelaxColorsScreen")
    board.watch(0.5)
    board.tap(60, 180)  # Ends the prompt
    board.watch(1)
    board.expect(board.open()["screen"] == "RelaxColorsScreen", "The tap on the prompt also ended the picture")


def ends_after(board, seconds):
    look_at_the_picture(board)
    board.watch(seconds - 3)
    board.expect(board.open()["screen"] == "RelaxColorsScreen", f"The picture ended before {seconds} s")
    board.watch(4)
    board.expect(board.open()["screen"] != "RelaxColorsScreen", f"The picture was still there after {seconds} s")


@check("The colours go on after 30 seconds", must_fail=lambda board: ends_after(board, LOOKING / 2))
def by_itself(board):
    ends_after(board, LOOKING)


def ends_with_a_touch(board, touch):
    look_at_the_picture(board)
    board.shot("colours")
    touch()
    board.watch(1)
    board.expect(board.open()["screen"] != "RelaxColorsScreen", "The picture is still there")


# Pulling to the left is not a tap
@check("A tap ends the colours",
       must_fail=lambda board: ends_with_a_touch(board, lambda: board.drag(300, 180, 60, 180)))
def with_a_tap(board):
    ends_with_a_touch(board, lambda: board.tap(60, 180))
