"""WeatherScreen, with the real weather service and what a fetch costs. The laptop's hotspot must have internet."""
import time

import audio
from device import fields
from hotspot import Hotspot
from runner import check

NEEDS_HANDS = [
    "Look at the weather on the device, and at another weather page: the place, temperature and sky should be about the same",
    "Leave the device on for 40 minutes with Wi-Fi: the age on the screen never gets past half an hour or so",
    "Turn the router off for an hour: the screen says how old the weather is and that there is no Wi-Fi, and no message pops up"]

JOINED = 60     # Seconds, see 1206_wifi.py
FOUND = 60      # Up to 3 s until the service looks, then two requests. It gives up after 10 s a step
CITY = "Reykjavik"
SOUND = 4       # Seconds. The test sound takes this long, and each request about one. If it is too short, try again
LEAST_LEFT = 1500  # Bytes of internal memory. Less than this could take sound or Wi-Fi down


def weather(board, words=""):
    """What Bench.cpp says: state, automatic, place, tenths, code, minutes, late, search, cities"""
    return fields(board.command(f"weather {words}".strip()))


def wait_for(board, what, seconds, is_there):
    deadline = time.time() + seconds
    while not is_there(weather(board)):
        board.expect(time.time() < deadline, f"{what}: {weather(board)}")
        board.watch(0.5)


def join(board, router):
    board.follow_events()
    board.wifi("join", router.name, router.password)
    board.wait_event("wifi connected", JOINED)


def comes(board, with_wifi=True):
    board.show("WeatherScreen")
    board.watch(1)
    board.expect(board.command("text Message") == "The weather needs Wi-Fi.", "It does not say that it needs Wi-Fi")
    with Hotspot() as router:
        router.on()
        before = board.memory()
        if with_wifi:
            join(board, router)
        wait_for(board, "No weather came", FOUND, lambda now: now["state"] == "ready")
        board.watch(2)
        now, after = weather(board), board.memory()
        board.expect(now["minutes"] == 0 and now["late"] == 0, f"It is not new: {now}")
        board.expect(-900 < now["tenths"] < 600, f"No such temperature: {now['tenths'] / 10}")
        board.note(f"It is {now['tenths'] / 10} degrees Celsius with code {now['code']}")
        for layer in ("Place", "Temperature", "Condition", "Age", "Credit"):
            board.expect(board.command(f"text {layer}"), f"{layer} is empty")
        board.shot("weather")
        board.note(f"Internal memory: {before['internal']} bytes free before Wi-Fi, {after['internal']} after the weather came, "
                   f"{after['lowest']} at the least")
        board.expect(after["lowest"] > LEAST_LEFT, f"Only {after['lowest']} bytes of internal memory were left at the least")
        router.off()
    board.watch(5)
    board.expect(weather(board)["state"] == "ready", "Without Wi-Fi the last weather is gone")


@check("Shows the weather of the place that it finds by itself, and keeps it without Wi-Fi", fresh=True,
       must_fail=lambda board: comes(board, with_wifi=False))
def automatic(board):
    comes(board)


def choose_during_sound(board, what="test"):
    """Looking for a city, and then its weather, are two requests over HTTPS, while the test sound plays"""
    with Hotspot() as router:
        router.on()
        join(board, router)
        wait_for(board, "No weather came", FOUND, lambda now: now["state"] == "ready")
        board.set("muted", 0)
        board.set("volume", 50)

        def play():
            board.command(f"play {what}")
            weather(board, f"city {CITY}")
            wait_for(board, "The city was not found within the sound", SOUND / 2, lambda now: now["search"] == "found")
            weather(board, "choose 0")
            wait_for(board, "Its weather did not come within the sound", SOUND / 2, lambda now: now["state"] == "ready")

        samples, room = board.listen(SOUND, play)
        audio.save(samples, board.folder / f"during-{what}.wav")
        clicks = audio.count_clicks(samples, room)
        board.expect(abs(samples).max() > 0.01, "Nothing played")
        board.expect(clicks == 0, f"{clicks} clicks while the weather was looked up")
        board.expect(weather(board)["automatic"] == 0, "The city is not the place")
        board.watch(5)  # Until it is in flash
        board.restart()
        board.watch(3)
        kept = weather(board)
        board.expect(kept["automatic"] == 0 and kept["place"] == 1, "The city was not kept over a restart")
        weather(board, "auto")
        board.watch(5)


@check("Looking up a city and its weather does not disturb sound, and the city is kept over a restart", fresh=True,
       must_fail=lambda board: choose_during_sound(board, "broken"))
def by_hand(board):
    choose_during_sound(board)
