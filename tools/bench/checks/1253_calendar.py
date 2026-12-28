"""CalendarScreen, with the real calendar service and what a fetch costs. The laptop's hotspot must have internet.

The link is of a public calendar with the holidays of Canada. Never use a private one here, because the log has every command."""
import time

import audio
from device import fields
from hotspot import Hotspot
from runner import check

NEEDS_HANDS = [
    "Add the private link of a Google calendar on the upload page: CalendarScreen, the clock and the screensaver show its next event",
    "The same with a published ICS link of Outlook",
    "Move, change and cancel one time of a repeating event in the calendar: after half an hour the device shows it that way",
    "After adding a link, look through the log of idf.py monitor: nothing of it but its server is there",
    "Reset the secret address in Google Calendar: after half an hour the device asks for a new link and shows no event",
    "Leave the device on for a day with Wi-Fi and the calendar: it does not restart, and music does not stutter"]

PUBLIC = "https://calendar.google.com/calendar/ical/en.canadian%23holiday%40group.v.calendar.google.com/public/basic.ics"
WRONG = "https://calendar.google.com/calendar/ical/nobody/private-0/basic.ics"
JOINED = 60     # Seconds, see 1206_wifi.py
READ = 60       # Up to 3 s until the service looks, then a request. It gives up after 20 s a step
SOUND = 4       # Seconds. The test sound takes this long
LEAST_LEFT = 1500  # Bytes of internal memory. Less than this could take sound or Wi-Fi down


def calendar(board, words=""):
    """What Bench.cpp says: state, minutes, late, shows, then"""
    return fields(board.command(f"calendar {words}".strip()))


def wait_for(board, what, seconds, is_there):
    deadline = time.time() + seconds
    while not is_there(calendar(board)):
        board.expect(time.time() < deadline, f"{what}: {calendar(board)}")
        board.watch(0.5)


def join(board, router):
    board.follow_events()
    board.wifi("join", router.name, router.password)
    board.wait_event("wifi connected", JOINED)


def comes(board, link=PUBLIC):
    calendar(board, "remove")
    board.show("CalendarScreen")
    board.watch(1)
    board.expect(board.command("text Message").startswith("Add your"), "It does not ask for a calendar")
    calendar(board, f"link {link}")
    board.watch(1)
    board.expect(board.command("text Message") == "The calendar needs Wi-Fi.", "It does not say that it needs Wi-Fi")
    with Hotspot() as router:
        router.on()
        before = board.memory()
        join(board, router)
        wait_for(board, "The calendar was not read", READ, lambda now: now["state"] == "ready")
        board.watch(2)
        now, after = calendar(board), board.memory()
        board.expect(now["minutes"] == 0 and now["late"] == 0, f"It is not new: {now}")
        board.expect(board.command("text Time"), "Time is empty")
        board.note(f"It shows {now['shows']}")
        board.shot("calendar")
        board.note(f"Internal memory: {before['internal']} bytes free before Wi-Fi, {after['internal']} after the calendar was "
                   f"read, {after['lowest']} at the least")
        board.expect(after["lowest"] > LEAST_LEFT, f"Only {after['lowest']} bytes of internal memory were left at the least")

        calendar(board, f"link {WRONG}")
        wait_for(board, "A wrong link is not noticed", READ, lambda now: now["state"] == "bad_link")
        calendar(board, f"link {PUBLIC}")
        wait_for(board, "The calendar was not read again", READ, lambda now: now["state"] == "ready")
        router.off()
    board.watch(5)
    board.expect(calendar(board)["state"] == "ready", "Without Wi-Fi the events are gone")
    calendar(board, "remove")
    board.expect(calendar(board)["state"] == "none", "The link was not removed")


@check("Reads a calendar, notices a wrong link, and forgets the calendar when it is removed", fresh=True,
       must_fail=lambda board: comes(board, link=WRONG))
def reads(board):
    comes(board)


def read_during_sound(board, what="test"):
    with Hotspot() as router:
        router.on()
        join(board, router)
        board.set("muted", 0)
        board.set("volume", 50)

        def play():
            board.command(f"play {what}")
            calendar(board, f"link {PUBLIC}")
            wait_for(board, "The calendar was not read within the sound", SOUND, lambda now: now["state"] == "ready")

        samples, room = board.listen(SOUND, play)
        audio.save(samples, board.folder / f"during-{what}.wav")
        clicks = audio.count_clicks(samples, room)
        board.expect(abs(samples).max() > 0.01, "Nothing played")
        board.expect(clicks == 0, f"{clicks} clicks while the calendar was read")
        board.watch(5)  # Until the link is in flash
        board.restart()
        board.watch(3)
        board.expect(calendar(board)["state"] != "none", "The link was not kept over a restart")
        calendar(board, "remove")
        board.watch(5)


@check("Reading a calendar does not disturb sound, and the link is kept over a restart", fresh=True,
       must_fail=lambda board: read_during_sound(board, "broken"))
def keeps_quiet(board):
    read_during_sound(board)
