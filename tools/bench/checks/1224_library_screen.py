"""LibraryScreen on the board: a long list scrolls while a song from it plays, and the sound has no dropouts.

The check puts its own songs in /bench: a tone, and many short ones to make the list long. Their names start with 000, 001
and so on, so they are at the top of the list, above the user's own. No name of those ends up in the report."""
import io
import math
import struct
import time
import wave

import numpy

import audio
from device import CouldNotRun
from runner import check

RATE = 16000    # Of the tone, and so of the wire while it plays
HZ = 440
SECONDS = 18    # More than is recorded
SONGS = 400     # The short ones


def wav(samples):
    file = io.BytesIO()
    with wave.open(file, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack(f"<{len(samples)}h", *samples))
    return file.getvalue()


def open_the_list(board):
    """With the check's songs in it, at the top"""
    short = wav([0] * 80)
    for i in range(1, SONGS + 1):
        board.put_file(f"{i:03}-short.wav", short)
    board.put_file("000-tone.wav", wav([round(20000 * math.sin(2 * math.pi * HZ * i / RATE)) for i in range(SECONDS * RATE)]))
    board.restart()  # The library looks through the card when it starts
    board.show("LibraryScreen")
    for _ in range(180):
        # The A-Z button is there once the scan is over
        if board.device.request("where JumpButton", 10)[0]:
            return
        board.watch(1)
    raise CouldNotRun("The library did not finish its scan")


def faults(samples):
    """How often the recorded tone jumps, and how many stretches of 10 ms of it are silent or faint"""
    loud = numpy.flatnonzero(numpy.abs(samples) > 0.01)
    if len(loud) == 0:
        raise CouldNotRun("Nothing played")
    tone = samples[loud[0] + RATE // 2:-RATE // 10]
    if len(tone) < 8 * RATE:
        raise CouldNotRun("Too little of the tone was recorded")
    crossings = numpy.count_nonzero(numpy.diff(numpy.signbit(tone))) * RATE / len(tone) / 2
    if abs(crossings - HZ) > 20:
        raise CouldNotRun(f"Not the tone of {HZ} Hz played. Is a song of the user's sorted above 000-tone?")
    # Each sample of a sine follows from the two before it, unless some are missing, repeated or silent
    rest = tone[2:] - 2 * math.cos(2 * math.pi * HZ / RATE) * tone[1:-1] + tone[:-2]
    jumps = numpy.flatnonzero(numpy.abs(rest) > 0.1 * numpy.percentile(numpy.abs(tone), 99))
    count = 1 + int((numpy.diff(jumps) > RATE // 50).sum()) if len(jumps) else 0
    pieces = tone[:len(tone) // (RATE // 100) * (RATE // 100)].reshape(-1, RATE // 100)
    level = numpy.sqrt((pieces ** 2).mean(axis=1))
    return count, int((level < 0.5 * numpy.median(level)).sum()), len(tone) / RATE


def scroll_while_it_plays(board, spoil):
    open_the_list(board)
    board.set("muted", 0)
    board.set("volume", 40)
    drags = []

    def play():
        board.tap("SongRow")  # The first of the list, which is the tone
        board.watch(1.5)
        board.expect(board.open()["screen"] == "NowPlayingScreen", "Tapping a song did not open now playing")
        board.show("LibraryScreen")
        until = time.monotonic() + 9
        while time.monotonic() < until:
            if len(drags) // 8 % 2 == 0:  # Eight flicks down, far enough for the list to move its window, then eight up
                board.drag(180, 280, 180, 60, 120)
            else:
                board.drag(180, 80, 180, 280, 120)
            drags.append(1)
            if len(drags) == 4:
                board.expect(board.where("Title")["visible"] == 0, "The list did not scroll")
                if spoil:
                    board.set("muted", 1)
                    board.watch(0.3)
                    board.set("muted", 0)
            board.watch(0.3)

    samples, _ = board.listen(4, play)  # The wire is slower than the recording expects, so this is 14 s of it
    audio.save(samples, board.folder / f"scrolling{'-spoilt' if spoil else ''}.wav")
    jumps, silent, seconds = faults(samples)
    board.expect(jumps == 0 and silent == 0, f"While the list scrolled, the sound jumped {jumps} times and was silent in "
                 f"{silent} stretches of 10 ms")
    board.note(f"{SONGS + 1} songs of the check in the list, {len(drags)} flicks, {seconds:.1f} s of the song heard without "
               "a dropout")
    board.restart()  # Stops the player, so that it has no file open when the songs are removed


@check("Scrolling a long list during playback causes no dropouts",
       must_fail=lambda board: scroll_while_it_plays(board, True),
       try_later="Scroll the songs with a finger while music plays, and see whether the list is smooth")
def scrolling(board):
    scroll_while_it_plays(board, False)
