from hotspot import Hotspot
from runner import check

JOINED = 60      # Seconds. main/impl/WifiLogic.cpp gives up after 20 to join, 15 for an address and 60 for the internet
NOTICED = 30     # Until the board knows that the router is gone
BACK = 100       # The delay between two attempts grows, and is up to 40 seconds after an outage this short


def join(board, router, password, expected):
    board.follow_events()
    board.wifi("join", router.name, password)
    board.wait_event("wifi connecting", 10)
    board.wait_event(f"wifi {expected}", JOINED)


@check("Tells a wrong password from a right one, joins, and joins again after a restart", fresh=True,
       must_fail=lambda board: joins(board, right_password=False),
       try_later="Join the Wi-Fi at home, and an iPhone's hotspot with \"Maximize Compatibility\" turned on")
def joins_and_remembers(board):
    joins(board)


def joins(board, right_password=True):
    with Hotspot() as router:
        router.on()
        join(board, router, "wrong-password", "failed wrong_password")
        board.expect(board.wifi("saved") == "0", "A network with a wrong password was saved")
        join(board, router, router.password if right_password else "wrong-too", "connected")
        board.expect(router.clients() == 1, "Windows does not see the board on its hotspot")
        board.watch(5)  # Until it is in flash
        board.restart()
        board.follow_events()
        board.wait_event("wifi connected", JOINED)
        board.expect(board.wifi("saved") == "1", "The network was not remembered")


def outage(board, comes_back=True):
    with Hotspot() as router:
        router.on()
        join(board, router, router.password, "connected")
        board.follow_events()
        router.off()
        gone = board.wait_event("wifi (disconnected|connecting)", NOTICED)
        board.watch(20)
        if comes_back:
            router.on()
        back = board.wait_event("wifi connected", BACK)
        board.note(f"Connected again {back - gone:.0f} s after the router went off, which it was for about 20 s")


@check("Comes back by itself after the router was off", must_fail=lambda board: outage(board, comes_back=False), fresh=True)
def comes_back(board):
    outage(board)
