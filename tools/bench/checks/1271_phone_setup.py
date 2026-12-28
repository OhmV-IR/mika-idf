import subprocess
import time

from device import CouldNotRun, fields
from hotspot import Hotspot
from runner import check

NEEDS_HANDS = ["In the Wi-Fi settings tap Use phone, scan the code with an iPhone, and set up the Wi-Fi at home on the page that "
               "opens. Type a wrong password first: Mika and the page both say so. Then the same with an Android phone",
               "The same with a computer: join the network with the password that Mika shows, and open the address by hand",
               "While one phone is on Mika's network, a second one cannot join it"]

JOINED = 60       # Seconds, see 1206_wifi.py
HOTSPOT = 20      # It is made at once, without a search
CHECK_STACK = 6144  # Bytes in one piece, see 1233_upload.py
ROUNDS = 5
TOLERANCE = 2048  # Bytes, see 1233_upload.py


def setup(board):
    """What Setup in Bench.cpp says: state, network, password, address"""
    return fields(board.command("setup"))


def open_screen(board):
    board.follow_events()
    board.show("WifiListScreen")
    board.watch(1)
    board.tap("UsePhoneRow")
    board.watch(1)
    board.expect(board.open()["screen"] == "PhoneSetupScreen", "Use phone did not open PhoneSetupScreen")
    board.wait_event("wifi disconnected hotspot", HOTSPOT)
    board.watch(1)
    board.expect(setup(board)["state"] == "waiting", f"It is {setup(board)}")


def swipe_back(board):
    board.drag(60, 180, 300, 180, 200)


def close_screen(board, leave=swipe_back):
    board.follow_events()
    leave(board)
    board.wait_event("wifi (disconnected|connecting|connected)", 10)
    board.watch(1)
    board.expect(setup(board)["state"] == "off", "The setup stayed on")


def in_the_air(name):
    """The security of the board's network as this laptop sees it, without joining it. None if it is not there"""
    answer = subprocess.run(["netsh", "wlan", "show", "networks", "mode=bssid"], capture_output=True, text=True,
                            errors="replace")
    if answer.returncode != 0:
        raise CouldNotRun("Windows cannot list the networks: its Wi-Fi is off, or location access is")
    return next((part for part in answer.stdout.split("\n\n") if name in part), None)


def own_network(board, leave=swipe_back):
    before = board.memory()
    open_screen(board)
    first, during = setup(board), board.memory()
    board.note(f"Free internal memory: {before['internal']} before, {during['internal']} with the setup, "
               f"{during['lowest']} at the lowest. The largest piece with the setup: {during['largest']}")
    board.expect(during["largest"] >= CHECK_STACK, f"With the setup, the largest piece is only {during['largest']} bytes")
    board.expect(first["address"] == "http://192.168.4.1" and len(str(first["password"])) == 12, f"It is {first}")
    board.shot("waiting")
    end = time.monotonic() + 90
    while not in_the_air(first["network"]):
        board.expect(time.monotonic() < end, "This laptop does not see the board's network")
        board.watch(0.5)
    board.expect("WPA2" in in_the_air(first["network"]), "The board's network has no WPA2")
    close_screen(board, leave)
    open_screen(board)
    second = setup(board)
    board.expect(second["network"] != first["network"] and second["password"] != first["password"],
                 "The second time has the name or password of the first")
    close_screen(board)


@check("Use phone makes a new WPA2 network each time, which ends with the screen", fresh=True,
       must_fail=lambda board: own_network(board, leave=lambda board: board.watch(1)))
def makes_a_network(board):
    own_network(board)


def back_to_normal(board, leaves=True):
    with Hotspot() as router:
        router.on()
        board.follow_events()
        board.wifi("join", router.name, router.password)
        board.wait_event("wifi connected", JOINED)
        board.watch(5)  # Until it is in flash
        open_screen(board)
        left = time.monotonic()
        if leaves:
            swipe_back(board)
        joined = board.wait_event("wifi connected", JOINED)
        board.note(f"On the saved network again {joined - left:.0f} s after leaving the screen")


@check("Leaving without a choice goes back to the saved network", fresh=True,
       must_fail=lambda board: back_to_normal(board, leaves=False))
def returns(board):
    back_to_normal(board)


def most_free(board):
    """Internal memory and PSRAM. The most of 15 seconds, because a search for networks and closing sockets hold some"""
    readings = []
    for _ in range(15):
        readings.append(board.memory())
        board.watch(1)
    return {kind: max(reading[kind] for reading in readings) for kind in ("internal", "psram")}


def again_and_again(board, leaks=False):
    open_screen(board)  # What only the first one makes, and then keeps, is no leak
    close_screen(board)
    before = most_free(board)
    if leaks:
        board.command("leak internal")
    for _ in range(ROUNDS):
        open_screen(board)
        close_screen(board)
    after = most_free(board)
    for kind, free in before.items():
        board.note(f"Free {kind} memory: {free} before {ROUNDS} times, {after[kind]} after")
        board.expect(free - after[kind] <= TOLERANCE, f"{ROUNDS} times took {free - after[kind]} bytes of {kind} memory")


@check(f"Setting up from a phone {ROUNDS} times loses no memory", fresh=True,
       must_fail=lambda board: again_and_again(board, leaks=True))
def loses_nothing(board):
    again_and_again(board)
