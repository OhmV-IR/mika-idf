from runner import check

NUMBERS = [f"Number{i}" for i in range(1, 11)]
RADIUS = 31  # TAP_RADIUS in ui_RelaxNumbersScreen.c


def open_numbers(board):
    """Opens the activity, waits until its instruction has gone, and returns the middle of each number"""
    board.show("WelcomeScreen")
    board.show("RelaxNumbersScreen")
    board.watch(0.3)
    board.tap(180, 180)
    board.watch(1)
    places = [board.where(number) for number in NUMBERS]
    return [(place["x"] + place["width"] // 2, place["y"] + place["height"] // 2) for place in places]


def is_marked(board, number):
    return board.device.request(f"where FoundMark{number}")[0]


def find_all(board, off_by=20):
    places = open_numbers(board)
    for i, (x, y) in enumerate(places):
        if i < 9:
            board.tap(*places[i + 1])  # Too early
            board.watch(0.2)
            board.expect(not is_marked(board, i + 2), f"{i + 2} was marked before {i + 1}")
        board.tap(x + (off_by if x < 180 else -off_by), y)
        board.watch(0.2)
        board.expect(is_marked(board, i + 1), f"A tap {off_by} px from the middle of {i + 1} did not mark it")
    board.watch(1)
    board.expect(board.open()["screen"] == "RelaxNumbersScreen", "The reaction did not stay")
    board.watch(3)
    board.expect(board.open()["screen"] == "RelaxSquiggleScreen", "The next activity did not come")


@check("The numbers 1 to 10 are found in order, and then the next activity comes",
       must_fail=lambda board: find_all(board, off_by=RADIUS + 4),
       try_later="Find the numbers with a finger, and look whether they are easy to hit and the end is gentle")
def finds(board):
    find_all(board)


def places_differ(board, first, second):
    moved = sum(a != b for a, b in zip(first, second))
    board.expect(moved >= 8, f"Only {moved} of the 10 numbers moved")
    board.note(f"{moved} of the 10 numbers moved")


def places_now(board):
    """Without opening the activity again, so nothing chose new places"""
    places = [board.where(number) for number in NUMBERS]
    return [(place["x"] + place["width"] // 2, place["y"] + place["height"] // 2) for place in places]


@check("The numbers are elsewhere every time",
       must_fail=lambda board: places_differ(board, open_numbers(board), places_now(board)))
def moves(board):
    places_differ(board, open_numbers(board), open_numbers(board))


def first_after_a_start(board, seconds):
    """The places depend on the ms since the start, so give each start another number of seconds, as a user would"""
    board.restart()
    board.watch(seconds)
    return open_numbers(board)


# Chance that begins the same after every start would put them in the same places the first time
@check("The first time after a restart, the numbers are elsewhere than the first time after the one before",
       must_fail=lambda board: places_differ(board, first_after_a_start(board, 2), places_now(board)))
def moves_after_a_restart(board):
    places_differ(board, first_after_a_start(board, 2), first_after_a_start(board, 5))
