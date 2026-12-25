from runner import check


def swipe_to_the_clock(board, to_x):
    board.show("WelcomeScreen")
    board.drag(300, 180, to_x, 180, 200)
    board.watch(0.5)  # The slide
    board.expect(board.open()["screen"] == "ClockScreen", "Swiping left did not open the clock")


@check("Swiping goes from screen to screen, and opens and closes quick settings",
       must_fail=lambda board: swipe_to_the_clock(board, 290))
def swipes(board):
    for _ in range(5):
        swipe_to_the_clock(board, 60)
        board.drag(180, 10, 180, 250, 200)
        board.watch(0.5)
        board.expect(board.open()["overlay"] == "QuickSettingsScreen", "Swiping down did not open quick settings")
        board.drag(180, 300, 180, 60, 200)
        board.watch(0.5)
        board.expect(board.open()["overlay"] == "-", "Swiping up did not close quick settings")
        board.drag(60, 180, 300, 180, 200)
        board.watch(0.5)
        board.expect(board.open()["screen"] == "WelcomeScreen", "Swiping right did not go back")
    board.note("5 rounds of 4 swipes")


def slides_smoothly(board, fewest_frames):
    text = board.device.plain("slides 20", r"^(\d+) slides of (\d+) ms, with ([\d.]+) frames each.*", 100)
    board.expect(float(text[3]) >= fewest_frames, f"Only {text[3]} frames per slide")
    board.note(text[0])


# docs/feature-design.md measured 13.2 frames when a person found it smooth, and 8.0 when it was not
@check("A slide has at least 12 frames", must_fail=lambda board: slides_smoothly(board, 60),
       try_later="Swipe between two screens, and look whether it is smooth")
def smooth(board):
    slides_smoothly(board, 12)


def open_and_close(board, rounds):
    result = board.device.plain(f"openclose {rounds}", r"@TEST (.*)", 60 + 10 * rounds)[1]
    board.expect(result.startswith("No leak"), result)
    board.note(result)


def with_a_leak(board):
    board.command("leak")
    open_and_close(board, 5)


@check("Opening and closing every screen 200 times loses no memory", must_fail=with_a_leak)
def leaks_nothing(board):
    open_and_close(board, 200)
