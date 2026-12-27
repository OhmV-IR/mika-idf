import io
import math
import struct
import wave

from device import fields
from runner import check

SECONDS = 5          # Most of a breath in, and the start of a breath out
FILE_RATE = 16000    # Of the sound file. Low, because it takes a while to put it on the card

# While breathing in, the waves move 90 px in 4 seconds, and in the middle of that at 1.5 times the average speed: 34 px a
# second. So with 25 frames a second they never move more than 1.4 px at once, and after 100 ms without a frame by 3.4 px
FEWEST_FRAMES = 25   # A second
LONGEST = 100        # ms


def song(seconds):
    """A sound file with a quiet chord"""
    samples = (round(1500 * sum(math.sin(2 * math.pi * hz * i / FILE_RATE) for hz in (220, 277, 330)))
               for i in range(seconds * FILE_RATE))
    file = io.BytesIO()
    with wave.open(file, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(FILE_RATE)
        out.writeframes(b"".join(struct.pack("<h", sample) for sample in samples))
    return file.getvalue()


def is_playing(board):
    """Whether something else than silence goes to the speaker"""
    board.command("listen 300 wire")  # At 48000 samples a second, so it takes three times as long with this file
    board.watch(1.2)
    return board.command("heard 8000").strip("0") != ""


def breathes_smoothly(board, held_up_ms=0):
    path = board.put_file("chord.wav", song(SECONDS + 4))
    board.set("muted", 0)
    board.set("volume", 40)
    board.show("WelcomeScreen")
    board.tap(180, 330)  # The display may have dimmed, and then the first touch only wakes it
    board.show("RelaxStartScreen")
    board.tap(180, 180)
    board.watch(1.5)     # The first activity fades in
    board.tap(180, 180)  # Ends its instruction
    board.command(f"play file {path}")
    board.watch(1)
    board.expect(board.open()["screen"] == "RelaxBreatheScreen", "The session did not start with breathing")
    board.command("frames start")
    if held_up_ms:
        board.command(f"spin {held_up_ms}")
    board.watch(SECONDS)
    shown = fields(board.command("frames"))
    board.expect(is_playing(board), "The sound file did not play to the end, so this says nothing about smooth movement with music")
    board.command("play nothing")
    a_second = shown["frames"] * 1000 / shown["ms"]
    board.note(f"{a_second:.0f} frames a second while a file plays from the SD card, at most {shown['longest']} ms apart, "
               f"and {shown['busy'] / max(shown['frames'], 1):.0f} ms of work each")
    board.expect(a_second >= FEWEST_FRAMES, f"Only {a_second:.0f} frames a second, and {FEWEST_FRAMES} are needed")
    board.expect(shown["longest"] <= LONGEST, f"The waves stood still for {shown['longest']} ms, and {LONGEST} are allowed")


@check("The waves move smoothly while music plays", must_fail=lambda board: breathes_smoothly(board, held_up_ms=400),
       try_later="Play an MP3 from the SD card, start Relax, and look whether the waves rise and fall smoothly while the music "
                 "plays without gaps")
def smooth(board):
    breathes_smoothly(board)
