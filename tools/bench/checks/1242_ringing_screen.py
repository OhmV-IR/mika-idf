import http.client
import io
import threading
import time
import wave
from datetime import datetime, timedelta

import numpy
from PIL import ImageChops

from device import CouldNotRun, fields
from hotspot import Hotspot
from runner import check

ALARM_TONE = 1318.51  # Hz, from main/impl/AlarmSound.cpp
TOO_EARLY = 1         # Seconds. RingingScreen ignores a tap for half a second after it appears


def ringing(board):
    return board.open()["ringing"] == "RingingScreen"


def rings(board, seconds=2):
    """Starts a short timer and waits until it has gone off"""
    board.command(f"timer {seconds}")
    board.watch(seconds + TOO_EARLY)
    board.expect(ringing(board), "The ringing screen did not appear")


def wire(board):
    """1.3 seconds of what goes to the speaker, a little more than one round of beeps"""
    board.command("listen 1300 wire")
    board.watch(1.4)
    while fields(board.command("heard"))["listening"]:
        board.watch(0.1)
    count, digits = fields(board.command("heard"))["samples"], ""
    while len(digits) < count * 4:
        digits += board.command(f"heard {len(digits) // 4}")
    return numpy.frombuffer(bytes.fromhex(digits), "<i2") / 32768


def silent(samples):
    return len(samples) == 0 or abs(samples).max() < 0.002


def alarm_share(samples):
    """How much of the sound is the tone of the alarm"""
    if silent(samples):
        return 0
    power = numpy.abs(numpy.fft.rfft(samples)) ** 2
    hz = numpy.fft.rfftfreq(len(samples), 1 / 48000)
    return power[abs(hz - ALARM_TONE) < 60].sum() / max(power[hz > 100].sum(), 1e-12)


def dark(board, seconds):
    board.follow_events()
    board.press("long")
    board.wait_event("screen off", 2)
    board.watch(0.5)
    board.follow_events()
    board.command(f"timer {seconds}")
    board.wait_event("screen active", 8)
    board.watch(TOO_EARLY)
    board.expect(ringing(board), "The ringing screen did not appear")
    board.shot("ringing-timer")
    board.set("dim_after", 5)
    board.follow_events()
    board.watch(12)
    board.expect(board.take_events("screen (dimmed|off)") == [], "The screen dimmed while ringing")
    board.press("single")
    board.watch(0.8)
    board.expect(not ringing(board), "A press did not stop the timer")


@check("Rings with the screen off, and keeps it on", must_fail=lambda board: dark(board, 60),
       try_later="Let an alarm go off in a dark room: is the screen's brightness comfortable, and Snooze easy to hit?")
def screen_off(board):
    dark(board, 3)


def presses_end_it(board, time_down=None):
    for kind in ("single", "double", "long"):
        rings(board)
        before = board.open()
        board.follow_events()
        board.press(time_down or kind)
        board.watch(1.5)
        after = board.open()
        board.expect(after["ringing"] == "-", f"A {kind} press did not stop the timer")
        board.expect(after == {**before, "ringing": "-"}, f"A {kind} press did more: {before} became {after}")
        board.expect(board.take_events("screen (dimmed|off)") == [], f"A {kind} press turned the screen off")
        board.expect(silent(wire(board)), f"A {kind} press started a sound")


# A press of 10 ms is what a contact that bounces looks like, and is ignored
@check("A single, a double and a long press each stop the timer, and do nothing else",
       must_fail=lambda board: presses_end_it(board, "10"))
def presses(board):
    presses_end_it(board)


def wait_until_it_rings(board, seconds):
    deadline = time.monotonic() + seconds
    while not ringing(board):
        board.expect(time.monotonic() < deadline, f"The alarm did not go off within {seconds} s")
        board.watch(1)
    board.watch(TOO_EARLY)


def alarm_goes_off(board):
    wait_until_it_rings(board, 75)
    board.expect(alarm_share(wire(board)) > 0.6, "The alarm cannot be heard on the wire to the speaker")


def ends(board, what, action):
    action()
    board.watch(1)
    board.expect(not ringing(board), f"{what} did not end the ringing")
    board.expect(silent(wire(board)), f"The sound went on after {what}")


def alarms(board, snooze):
    """Three alarms a minute apart. snooze taps the first one away, the button the second, and Stop ends the third
    together with the timer"""
    if not fields(board.command("clock"))["trusted"]:
        board.command(f"clock set {int(time.time())}")
    first = datetime.fromisoformat(fields(board.command("clock"))["local"]) + timedelta(seconds=65)
    for at in (first + timedelta(minutes=minutes) for minutes in range(3)):
        board.command(f"alarm {at.hour} {at.minute}")

    alarm_goes_off(board)
    board.shot("ringing-alarm")
    ends(board, "Snooze", snooze)

    alarm_goes_off(board)
    before = board.open()
    ends(board, "A press of the button", lambda: board.press("single"))
    board.expect(board.open() == {**before, "ringing": "-"}, "The press did more than snooze the alarm")

    alarm_goes_off(board)
    board.command("timer 2")
    board.watch(2 + TOO_EARLY)
    board.shot("ringing-both")
    ends(board, "Stop", lambda: board.tap("StopButton"))


@check("Snooze and Stop work by touch, the button snoozes an alarm, also together with the timer", fresh=True,
       must_fail=lambda board: alarms(board, lambda: board.tap(30, 180)))  # Beside the button
def touch(board):
    alarms(board, lambda: board.tap("SnoozeButton"))


def typing(board, types_afterwards=False):
    board.show("KeyboardScreen")
    board.watch(0.5)
    for x in (32, 64, 95):  # Q, W and E
        board.tap(x, 131)
    board.watch(0.5)
    before = board.shot("typing-before")
    rings(board)
    board.shot("ringing-over-the-keyboard")
    board.tap("StopButton")
    board.watch(1)
    if types_afterwards:
        board.tap(127, 131)
        board.watch(0.5)
    after = board.shot("typing-after")
    board.expect(board.open()["overlay"] == "KeyboardScreen" and not ringing(board), "The keyboard did not come back")
    board.expect(ImageChops.difference(before, after).getbbox() is None, "What was typed is not as it was")


@check("Rings while typing, and the text is there afterwards",
       must_fail=lambda board: typing(board, types_afterwards=True))
def while_typing(board):
    typing(board)


def music(board, playing=True):
    board.set("muted", 0)
    board.set("volume", 30)
    board.watch(3)  # Until the library is loaded
    if playing:
        board.press("double")
        board.watch(3)
        if silent(wire(board)):
            raise CouldNotRun("No music played. The SD card needs a song")
    rings(board)
    board.expect(alarm_share(wire(board)) > 0.6, "The music did not make way for the ringing")
    board.tap("StopButton")
    board.watch(3)
    after = wire(board)
    board.expect(not silent(after) and alarm_share(after) < 0.3, "The music did not come back")
    board.press("double")  # Stops it again


@check("Rings during music, which comes back afterwards", must_fail=lambda board: music(board, playing=False))
def during_music(board):
    music(board)


def song():
    """A file of 600 KB that the upload page takes"""
    file = io.BytesIO()
    with wave.open(file, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(8000)
        out.writeframes(bytes(600_000))
    return file.getvalue()


def send(address, pin, result):
    """Sends the file as the upload page does, but slowly, over about 20 seconds"""
    try:
        body = b"/bench\nring.wav\n" + song()
        connection = http.client.HTTPConnection(address.removeprefix("http://"), timeout=60)
        connection.putrequest("POST", "/api/upload")
        connection.putheader("X-Pin", pin)
        connection.putheader("Content-Length", str(len(body)))
        connection.endheaders()
        for at in range(0, len(body), 8192):
            connection.send(body[at:at + 8192])
            time.sleep(0.25)
        result.append(connection.getresponse().status)
    except OSError as error:
        result.append(str(error))


def wait_for_upload(board, what, condition):
    for _ in range(40):
        state = fields(board.command("upload"))
        if condition(state):
            return state
        board.watch(0.5)
    board.expect(False, what)


def uploading(board, timer):
    board.device.request("file remove ring.wav")  # Of an earlier run that was cut off. Nothing is ever written over
    board.put_file("here.txt", b"x")  # Makes the folder /bench
    result, sender = [], None
    with Hotspot() as router:
        router.on()
        board.follow_events()
        board.wifi("join", router.name, router.password)
        board.wait_event("wifi connected", 60)
        try:
            board.command("upload on")
            state = wait_for_upload(board, "Uploads did not turn on", lambda s: s["state"] == 2 and s["address"] != "-")
            sender = threading.Thread(target=send, args=(state["address"], f"{int(state['pin']):06d}", result))
            sender.start()
            wait_for_upload(board, "The file did not start to arrive", lambda s: s["receiving"] == 1)
            board.command(f"timer {timer}")
            board.watch(2 + TOO_EARLY)
            board.expect(ringing(board), "The ringing screen did not appear")
            board.expect(fields(board.command("upload"))["receiving"] == 1, "The upload had already ended")
            board.shot("ringing-during-upload")
            board.tap("StopButton")
            board.watch(1)
            board.expect(not ringing(board), "Stop did not stop the timer")
            wait_for_upload(board, "The upload did not finish", lambda s: s["files"] == 1)
        finally:
            board.command("timer 0")
            if sender:
                sender.join()
            if result == [200]:
                board.files.append("ring.wav")  # Removed with the other one at the end
            board.command("upload off")
        board.expect(result == [200], f"The upload answered {result}")


@check("Rings during an upload, which goes on", fresh=True, must_fail=lambda board: uploading(board, 600))
def during_upload(board):
    uploading(board, 2)
