"""The board's clock is compared with this PC's, and that with time servers other than the board's."""
import socket
import struct
import time

from device import CouldNotRun, fields
from hotspot import Hotspot
from runner import check

SERVERS = ("time.google.com", "time.cloudflare.com")
SINCE_1900 = 2208988800
WITHIN = 1000      # ms, from the ticket
JOINED = 60        # Seconds, as in 1206_wifi.py
SYNCED = 45        # ESP-IDF waits up to 5 s before it asks. A lost answer costs 30 s: 15 s waiting, 15 s more
SYNCED_AGAIN = 110 # sdkconfig.bench makes it ask every 64 s. The same 30 s on top for a lost answer


def pc_is_behind():
    """Seconds that this PC's clock is behind the time servers. The same on both of them, or it would prove nothing."""
    behind = []
    for server in SERVERS:
        answers = []
        for _ in range(4):
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as link:
                link.settimeout(3)
                try:
                    sent = time.time()
                    link.sendto(b"\x23" + bytes(47), (server, 123))
                    answer = link.recv(48)
                    arrived = time.time()
                except OSError:
                    continue
            if len(answer) < 48 or not 1 <= answer[1] <= 15:  # Its stratum. Others do not know the time
                continue
            received, replied = (seconds - SINCE_1900 + part / 2**32 for seconds, part in
                                 (struct.unpack(">II", answer[at:at + 8]) for at in (32, 40)))
            answers.append((arrived - sent, (received - sent + replied - arrived) / 2))
        if not answers:
            raise CouldNotRun(f"{server} did not tell this PC the time")
        behind.append(min(answers)[1])
    if abs(behind[0] - behind[1]) > 0.1:
        raise CouldNotRun(f"The time servers disagree: {behind}")
    return sum(behind) / len(behind)


def ahead(board, behind):
    """How many ms the board's clock is ahead of the real time"""
    results = []
    for _ in range(5):
        asked = time.time()
        clock = fields(board.command("clock"))
        answered = time.time()
        board.expect(clock["trusted"], "The board does not trust its time")
        results.append((answered - asked, clock["unix"] + clock["ms"] / 1000 - (asked + answered) / 2 - behind))
    return round(min(results)[1] * 1000)


def forget(board):
    """As after losing all power"""
    board.command("clock forget")
    board.restart()
    board.watch(3)
    board.expect(not fields(board.command("clock"))["trusted"], "The board trusts a time that nobody told it")


def sync(board, router):
    board.follow_events()
    board.wifi("join", router.name, router.password)
    board.wait_event("wifi connected", JOINED)
    board.wait_event("clock_change jumped=1 minute=1 day=1", SYNCED)


def syncs(board, off_by=0):
    behind = pc_is_behind()
    board.note(f"This PC's clock is {behind * 1000:.0f} ms behind {' and '.join(SERVERS)}. That is taken into account")
    forget(board)
    board.follow_events()
    board.show("ClockScreen")
    board.watch(3)
    board.expect(not board.take_events("clock.*"), "There are clock events although the time is not known")
    board.shot("clock-not-known")
    before = board.memory()["internal"]
    with Hotspot() as router:
        router.on()
        sync(board, router)
        if off_by:
            board.command(f"clock set {int(time.time() + behind + off_by)}")
        error = ahead(board, behind)
        board.note(f"After syncing, the board is {error} ms ahead of the real time")
        board.expect(abs(error) < WITHIN, f"The board's clock is {error} ms ahead")
        board.watch(1)
        board.shot("clock-synced")
        board.note(f"Free internal memory: {before // 1024} KB before connecting, {board.memory()['internal'] // 1024} KB after "
                   "syncing")

        board.follow_events()
        board.command(f"clock set {int(time.time()) + 1000}")
        board.wait_event("clock_change jumped=1 .*", 5)
        board.expect(ahead(board, behind) > 900_000, "Setting the clock by hand did not work")
        board.wait_event("clock_change jumped=1 .*", SYNCED_AGAIN)
        error = ahead(board, behind)
        board.note(f"Set 1000 s ahead by hand, the next regular sync brought it back to {error} ms ahead")
        board.expect(abs(error) < WITHIN, f"After the next sync, the board's clock is {error} ms ahead")


@check("Syncs after connecting, is right within a second, and syncs again later", fresh=True,
       must_fail=lambda board: syncs(board, off_by=3))
def synced(board):
    syncs(board)


def keeps(board, before_restart=lambda board: None):
    behind = pc_is_behind()
    forget(board)
    with Hotspot() as router:
        router.on()
        sync(board, router)
        board.watch(5)  # Until it is in the clock chip, and the network in flash
        router.off()
    before_restart(board)
    board.restart()
    board.follow_events()
    board.wait_event(r"clock \d\d:\d\d:\d\d", 5)
    error = ahead(board, behind)
    board.expect(abs(error) < WITHIN, f"After the restart, the board's clock is {error} ms ahead")
    board.watch(60)
    later = ahead(board, behind)
    board.expect(abs(later) < WITHIN, f"A minute after the restart, the board's clock is {later} ms ahead")
    board.expect(not board.take_events("wifi connected"), "The board was connected after all")
    board.note(f"After a restart without Wi-Fi, the board is {error} ms ahead of the real time, and {later} ms a minute later")


@check("Keeps the time through a restart with Wi-Fi off", fresh=True,
       must_fail=lambda board: keeps(board, lambda board: board.command("clock forget")))
def restart(board):
    keeps(board)


def midnight(board, start):
    board.follow_events()
    board.command(f"clock set {start}")
    board.wait_event("clock_change jumped=1 .*", 5)
    board.wait_event("clock 00:00:00", 10)
    board.wait_event("clock_change jumped=0 minute=1 day=1", 1)
    board.no_event("clock_change.*", 50)
    board.wait_event("clock_change jumped=0 minute=1 day=0", 15)


NEW_YEAR = 1830297600  # 2028-01-01T00:00:00Z


@check("Tells when the day and the minute change", must_fail=lambda board: midnight(board, NEW_YEAR - 3605), fresh=True)
def day(board):
    midnight(board, NEW_YEAR - 5)
    board.command("clock forget")  # It is not the right time
