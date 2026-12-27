"""RadioStationsScreen and the radio on NowPlayingScreen, with the built-in stations. The laptop's hotspot must have internet."""
import io
import wave

import audio
from device import CouldNotRun, fields
from hotspot import Hotspot
from runner import check

JOINED = 60     # Seconds, see 1206_wifi.py
CONNECTS = 85   # main/impl/RadioLogic.cpp: 20 to connect, and then 4 more tries with 1, 3, 6 and 12 between them. Not all of it
SCANNED = 60    # For the library to find the song of the check


def radio(board):
    """What Bench.cpp says about the radio: state, station, stations, song"""
    return fields(board.command("radio"))


def join(board, router):
    board.follow_events()
    board.wifi("join", router.name, router.password)
    board.wait_event("wifi connected", JOINED)


def shows(board, layer, width):
    """With the width it has in Figma, because the name of a deleted widget can lead to what took its place in memory"""
    found, place = board.device.request(f"where {layer}", 10)
    return found and fields(place)["width"] == width


def open_stations(board):
    board.show("NowPlayingScreen")
    board.press()
    board.watch(0.6)
    board.tap("RadioEntry")
    board.watch(0.6)
    board.expect(board.open()["screen"] == "RadioStationsScreen", "The menu did not open RadioStationsScreen")


def hear(board, name):
    """How loud what goes to the speaker is, from 0 to 1"""
    samples, _ = board.listen(3, lambda: None)
    audio.save(samples, board.folder / f"{name}.wav")
    return abs(samples).max()


def silence():
    """A song of 20 seconds"""
    file = io.BytesIO()
    with wave.open(file, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(1)
        out.setframerate(8000)
        out.writeframes(b"\x80" * 20 * 8000)
    return file.getvalue()


def listen_to_a_station(board, tap_it=True):
    with Hotspot() as router:
        router.on()
        join(board, router)
        board.set("muted", 0)
        board.set("volume", 40)
        open_stations(board)
        board.follow_events()
        if tap_it:
            board.tap("StationRow")
        board.watch(0.6)
        board.expect(board.open()["screen"] == "NowPlayingScreen", "Tapping a station did not open now playing")
        board.expect(shows(board, "StopButton", 27), "It does not show the radio")
        tapped = board.wait_event("radio connecting", 5)
        plays = board.wait_event("radio playing", CONNECTS)
        board.note(f"The first station played {plays - tapped:.1f} s after the tap")
        board.watch(0.5)
        board.expect(shows(board, "LiveBadge", 84), "It does not say Live")
        board.expect(hear(board, "station") > 0.01, "The station is not heard")
        board.shot("live")
        memory = board.memory()
        board.note(f"Free while a station plays: {memory['internal']} bytes of internal memory, {memory['lowest']} at the "
                   f"lowest, and {memory['lvgl']} of LVGL's")

        board.tap("NextButton")
        board.wait_event("radio connecting", 5)
        board.wait_event("radio playing", CONNECTS)
        board.expect(radio(board)["station"] == 1, "The next button did not change the station")
        board.tap("StopButton")
        board.wait_event("radio stopped", 5)
        board.watch(0.5)
        board.expect(shows(board, "PlayButton", 27), "It does not show that the radio stopped")
        board.tap("PlayButton")
        board.wait_event("radio connecting", 5)
        board.wait_event("radio playing", CONNECTS)

        # The song of the check is among all songs, which are the first playlist
        board.show("PlaylistsScreen")
        board.watch(0.5)
        board.tap("PlaylistName1")
        board.wait_event("radio stopped", 10)
        board.watch(1)
        board.expect(board.open()["screen"] == "NowPlayingScreen" and shows(board, "ProgressBar", 264),
                     "The normal screen did not come back with the music")
        board.restart()  # Stops the player, so that it has no file open when the song is removed


@check("A tapped station plays and shows as live, and music brings the normal screen back", fresh=True,
       must_fail=lambda board: listen_to_a_station(board, tap_it=False),
       try_later="Play a station that sends its songs, such as Groove Salad, and see whether the title of the song is right, a "
                 "long one scrolls smoothly, and the colours of the screens look like the design")
def listening(board):
    board.put_file("silence.wav", silence())
    board.restart()  # The library looks through the card when it starts
    board.show("PlaylistsScreen")
    for _ in range(SCANNED):
        if board.device.request("where PlaylistName1", 10)[0]:
            break
        board.watch(1)
    else:
        raise CouldNotRun("The library did not find the song of the check")
    listen_to_a_station(board)


def leads_to_wifi(board, with_wifi=False):
    if with_wifi:
        with Hotspot() as router:
            router.on()
            join(board, router)
            open_stations(board)
            board.expect(shows(board, "NoWifiMark", 36), "It does not say that there is no Wi-Fi")
        return
    open_stations(board)
    board.expect(shows(board, "NoWifiMark", 36), "It does not say that there is no Wi-Fi")
    board.shot("no-wifi")
    board.tap("MainButton")
    board.watch(0.6)
    board.expect(board.open()["screen"] == "WifiListScreen", "The button did not open the Wi-Fi settings")


@check("Without Wi-Fi it leads to the Wi-Fi settings", fresh=True, must_fail=lambda board: leads_to_wifi(board, with_wifi=True))
def without_wifi(board):
    leads_to_wifi(board)


def remove_a_station(board, button="MainButton"):
    with Hotspot() as router:
        router.on()
        join(board, router)
        before = radio(board)["stations"]
        open_stations(board)
        board.hold(800, "StationRow")
        board.watch(0.6)
        board.expect(board.open()["message"] == "MessageDialog", "Holding a station asked nothing")
        board.tap(button)
        board.watch(2)
        board.expect(radio(board) == {"state": "stopped", "station": 0, "stations": before - 1, "song": 0},
                     "One station should be gone, and none play")
    board.restart()
    board.watch(1)
    board.expect(radio(board)["stations"] == before - 1, "It is back after a restart")


@check("A held station is removed after a yes, also after a restart", fresh=True,
       must_fail=lambda board: remove_a_station(board, "CancelButton"))
def removing(board):
    remove_a_station(board)
