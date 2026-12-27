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


def places_differ(board, again):
    first = open_numbers(board)
    second = again(board)
    moved = sum(a != b for a, b in zip(first, second))
    board.expect(moved >= 8, f"Only {moved} of the 10 numbers moved")
    board.note(f"{moved} of the 10 numbers moved")


def after_a_restart(board):
    board.restart()
    return open_numbers(board)


def the_same_once_more(board):
    """The activity stays open, so nothing chose new places"""
    places = [board.where(number) for number in NUMBERS]
    return [(place["x"] + place["width"] // 2, place["y"] + place["height"] // 2) for place in places]


@check("The numbers are elsewhere every time, also after a restart",
       must_fail=lambda board: places_differ(board, the_same_once_more))
def moves(board):
    places_differ(board, open_numbers)
    places_differ(board, after_a_restart)
