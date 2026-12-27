import io
import math
import struct
import wave

import numpy

from device import CouldNotRun, fields
from runner import check

RATE = 8000        # Of the tone. So low that sending it to the card is quick
FADE = 8           # Seconds. A sleep timer shorter than 20 seconds fades from its start, as evenly
WATCHED = 6        # Of those
ALIKE = 2          # Decibels


def tone(seconds):
    file = io.BytesIO()
    with wave.open(file, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(b"".join(struct.pack("<h", round(20000 * math.sin(2 * math.pi * 500 * i / RATE)))
                                 for i in range(seconds * RATE)))
    return file.getvalue()


def wire(board, samples):
    """This many samples of what goes to the speaker, as fast as they are played"""
    board.command(f"listen {samples // 48} wire")
    while fields(board.command("heard"))["listening"]:
        board.watch(0.1)
    count, digits = fields(board.command("heard"))["samples"], ""
    while len(digits) < count * 4:
        digits += board.command(f"heard {len(digits) // 4}")
    return numpy.frombuffer(bytes.fromhex(digits), "<i2") / 32768


def level(samples):
    """In decibels. Only means something next to another one"""
    return 20 * math.log10(max(float(numpy.sqrt(numpy.mean(samples ** 2))), 1e-6)) if len(samples) else -120


def silent(samples):
    return len(samples) == 0 or abs(samples).max() < 0.002


def fades(board, command):
    path = board.put_file("tone.wav", tone(FADE + 4))
    board.set("muted", 0)
    board.set("volume", 60)
    board.command(f"play file {path}")
    board.watch(1.5)
    board.command(f"{command} {FADE}")
    heard = wire(board, WATCHED * RATE)
    board.command("timer 0")
    board.command("play nothing")
    if silent(heard[:RATE]):
        raise CouldNotRun("The tone did not play")
    levels = [level(heard[second * RATE:(second + 1) * RATE]) for second in range(WATCHED)]
    board.note("The level in each second of the fade: " + ", ".join(f"{at - levels[0]:.1f} dB" for at in levels))
    # Half the volume, a quarter of the voltage, is left after half the time. See DecodedSource::Fade in AudioFile.cpp
    for second, at in enumerate(levels):
        middle = 40 * math.log10((1 - (second + 0.5) / FADE) / (1 - 0.5 / FADE))
        board.expect(abs(at - levels[0] - middle) <= ALIKE,
                     f"In second {second + 1} the sound was {at - levels[0]:.1f} dB, and not {middle:.1f} dB")


@check("The sound fades out evenly", must_fail=lambda board: fades(board, "timer"),
       try_later="Start a sleep timer of a minute with music, and then with the radio: is the fade pleasant to fall asleep to?")
def fade(board):
    fades(board, "sleep")


def start_music(board):
    board.set("off_after", 3600)
    board.set("dim_after", 600)
    board.set("muted", 0)
    board.set("volume", 30)
    board.watch(3)  # Until the library is loaded
    board.press("double")
    board.watch(3)
    if silent(wire(board, 48000)):
        raise CouldNotRun("No music played. The SD card needs songs")


def stops(board, during=lambda board: None):
    start_music(board)
    board.show("NowPlayingScreen")
    board.show("TimerSetScreen")
    board.watch(0.5)
    board.shot("stop-music")
    board.follow_events()
    board.tap("StopMusicButton")
    board.watch(0.8)
    board.shot("sleep-timer")
    board.tap("SleepSongButton")
    board.wait_event("timer running .*", 2)
    board.watch(0.8)
    board.shot("until-the-song-ends")
    board.tap("CancelButton")
    board.wait_event("timer idle .*", 2)

    board.command("sleep 5")
    during(board)
    board.wait_event("timer idle .*", 7)
    board.watch(1)
    board.expect(silent(wire(board, 48000)), "The music did not stop")
    board.expect(board.take_events("timer ringing .*") == [], "The timer rang")
    board.expect(board.get("volume") == 30, "The volume setting changed")
    board.press("double")
    board.watch(1.5)
    board.expect(not silent(wire(board, 48000)), "The music did not come back as loud as before")
    board.press("double")


@check("The music stops at the end, and comes back as loud as before",
       must_fail=lambda board: stops(board, lambda board: board.command("timer 0")))
def stop(board):
    stops(board)


def rings_as_before(board, volume_afterwards=60):
    """The timer's sound stands in for an alarm's: they are the same"""
    def rings():
        board.command("timer 1")
        board.watch(2)
        loud = level(wire(board, 96000))
        board.command("timer 0")
        board.watch(1)
        return loud

    start_music(board)
    board.set("volume", 60)
    before = rings()  # The music makes way, and comes back
    board.command("sleep 4")
    board.watch(6)
    board.set("volume", volume_afterwards)
    after = rings()
    board.note(f"The alarm was {after - before:+.1f} dB louder after a sleep timer than before it")
    board.expect(abs(after - before) <= ALIKE, "The alarm is not as loud after a sleep timer as before it")
    board.expect(silent(wire(board, 48000)), "The ringing started the music again")


@check("An alarm is as loud after a sleep timer as before it", must_fail=lambda board: rings_as_before(board, 90))
def alarm(board):
    rings_as_before(board)
