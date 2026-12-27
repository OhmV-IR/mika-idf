"""The stored rules are read by the board's own C library, and the zone is found through this PC's internet connection."""
import time

from device import fields
from hotspot import Hotspot
from runner import check

JOINED = 60  # Seconds, as in 1206_wifi.py
FOUND = 40   # One HTTPS request. main/impl/TimeZoneDriver.cpp gives up after 10 s a step

# (zone, seconds since 1970, local time): half a minute before a change, or at it. The local times are from what zic makes
# of tzdata 2026f, as in tests/timezone_tests.cpp. One of each kind of rule in main/impl/TimeZoneData.cpp that the board's
# C library might read differently from a PC's
RULES = (
    ("America/New_York", 1805007570, "2027-03-14T01:59"),
    ("America/New_York", 1805007600, "2027-03-14T03:00"),
    ("Europe/Dublin", 1806195600, "2027-03-28T02:00"),        # Saves time in winter
    ("Europe/Dublin", 1824944400, "2027-10-31T01:00"),
    ("Australia/Lord_Howe", 1822491000, "2027-10-03T02:30"),  # South, and half an hour
    ("Asia/Kathmandu", 1815652800, "2027-07-15T17:45"),       # <+0545>
    ("Pacific/Chatham", 1821880800, "2027-09-26T03:45"),      # A change at 2:45
    ("America/Santiago", 1806807600, "2027-04-03T23:00"),     # A change at 24:00
    ("America/Edmonton", 1805014800, "2027-03-14T03:00"),     # No more changes since 2026
    ("America/Havana", 1805000370, "2027-03-14T00:59"),       # A fixed offset until then
    ("America/Havana", 1825563600, "2027-11-07T00:00"),       # The rule after it
    ("America/Nuuk", 1806195600, "2027-03-28T00:00"),         # Fixed offsets only
    ("Asia/Gaza", 1806105600, "2027-03-27T03:00"),
)


def zone(board, name=""):
    return fields(board.command(f"zone {name}".strip()))


def local_time(board, at):
    board.command(f"clock set {at}")
    board.watch(0.3)  # The time zone service sets another rule after a jump, if that is due
    return fields(board.command("clock"))["local"]


def rules(board, one_zone=None):
    wrong = []
    for name, at, expected in RULES:
        zone(board, one_zone or name)
        local = local_time(board, at)
        if not local.startswith(expected):
            wrong.append(f"{name}: {local}, not {expected}")
    board.command("clock forget")  # It is not the right time
    board.expect(not wrong, "; ".join(wrong))
    board.note(f"{len(RULES)} moments around changes came out as in the tz database")


@check("Shows the right local time around changes, from the stored rules", fresh=True,
       must_fail=lambda board: rules(board, one_zone="Etc/UTC"))
def stored_rules(board):
    rules(board)


def same_as_this_pc(board):
    """The board's offset from UTC is this PC's"""
    now = int(time.time())
    local = local_time(board, now)
    expected = [time.strftime("%Y-%m-%dT%H:%M", time.localtime(now + later)) for later in (0, 60)]
    board.expect(local[:16] in expected, f"The board shows {local}, this PC {expected[0]}. With a VPN on this PC, the "
                                         "zone that is found is the VPN's")


def finds(board, by_hand=True):
    board.expect(zone(board) == {"automatic": 1, "zone": ""}, "There is a zone although nothing was stored")
    board.follow_events()
    with Hotspot() as router:
        router.on()
        board.wifi("join", router.name, router.password)
        board.wait_event("wifi connected", JOINED)
        deadline = time.time() + FOUND
        while not zone(board)["zone"] and time.time() < deadline:
            board.watch(1)
        found = zone(board)
        board.expect(found["automatic"] == 1 and found["zone"], "No zone was found")
        same_as_this_pc(board)
        board.note("The zone was found after connecting, and the board's local time is this PC's")
        if by_hand:
            zone(board, "Asia/Kathmandu")
        board.watch(5)  # Until it is in flash
        router.off()
    board.restart()
    board.watch(3)
    board.expect(zone(board) == {"automatic": 0, "zone": "Asia/Kathmandu"}, "The zone chosen by hand was not kept")
    zone(board, "auto")
    board.expect(zone(board) == found, "Back on automatic without Wi-Fi, the zone that was found is not there")
    same_as_this_pc(board)
    board.note("After a restart without Wi-Fi, the zone chosen by hand was still there, and the found one too")


@check("Finds the zone after connecting, and keeps it and a choice by hand over a restart", fresh=True,
       must_fail=lambda board: finds(board, by_hand=False))
def found(board):
    finds(board)
