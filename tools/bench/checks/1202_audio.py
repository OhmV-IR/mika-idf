import io
import math
import struct
import wave

import audio
from runner import check

NEEDS_HANDS = [
    "Read the label of the speaker. It is 4 ohm 5 W or 8 ohm 2 W, and then LIMIT_DB in main/impl/AudioEngine.cpp can go up "
    "to -2 or -3. The present -4 is safe for both"]

TEST_SOUND = [220.00, 440.00, 554.37, 659.26, 880.00, 1760.00, 440.00]  # Hz, from main/impl/TestSound.cpp
NOTE = 0.45        # Seconds
PURE = 30          # Decibels that a note on the wire is louder than everything that does not belong to it
STEPS = {20: 0, 50: 40 * math.log10(50 / 20), 100: 40 * math.log10(100 / 20)}  # Decibels, from Audio_Gain in AudioEngine.cpp


def record(board, name, seconds, play, to="wire"):
    samples, room = board.listen(seconds, play, to)
    audio.save(samples, board.folder / f"{name}.wav")
    return samples, room


def test_sound(board, volume, what="test"):
    board.set("muted", 0)
    board.set("volume", volume)
    name = f"{what} at volume {volume}"
    samples, room = record(board, name.replace(" ", "-"), 4, lambda: board.command(f"play {what}"))
    found = audio.find_notes(samples, TEST_SOUND, NOTE, room)
    for note in found:
        board.expect(note.purity >= PURE, f"{name}: the note of {note.hz:.0f} Hz is only {note.purity:.0f} dB louder than what does not belong to it")
    clicks = audio.count_clicks(samples, room)
    board.expect(clicks == 0, f"{name}: {clicks} clicks")
    board.expect(abs(samples).max() < 0.99, f"{name}: too loud, so the tops of the waves are cut off")
    return sum(note.level for note in found) / len(found), min(note.purity for note in found)


@check("What goes to the speaker is clean at low, medium and full volume", must_fail=lambda board: test_sound(board, 50, "broken"))
def clean(board):
    levels = {}
    for volume in STEPS:
        levels[volume], purest = test_sound(board, volume)
        louder = levels[volume] - levels[20]
        board.note(f"Volume {volume}: 7 clean notes, each at least {purest:.0f} dB above the rest, {louder:.1f} dB louder than volume 20")
        board.expect(abs(louder - STEPS[volume]) < 1, f"Volume {volume} is {louder:.1f} dB louder than 20, instead of {STEPS[volume]:.1f}")


def changes(board, what):
    def play():
        board.command(f"play {what}")
        board.watch(0.5)
        for volume in (100, 20, 60):
            board.command(f"set volume {volume}")
        board.command("set muted 1")
        board.watch(0.4)
        board.command("set muted 0")
        board.watch(0.4)
        board.command("play nothing")

    board.set("muted", 0)
    board.set("volume", 50)
    samples, room = record(board, f"changes-{what}", 3, play)
    board.expect(abs(samples).max() > 0.01, "Nothing played")
    clicks = audio.count_clicks(samples, room)
    board.expect(clicks == 0, f"{clicks} clicks while the sound started, changed volume, was muted and stopped")


@check("No clicks when starting, stopping, muting or changing the volume", must_fail=lambda board: changes(board, "broken"))
def no_clicks(board):
    changes(board, "test")


FILE_RATE = 24000  # Not that of the test sound, so changing the speed is tested too


def right_only(loudness):
    """A sound file with nothing on the left: 440 and 660 Hz, half a second each"""
    frames, note = [], FILE_RATE // 2
    for hz in (440, 660):
        for i in range(note):
            ramp = min(1, i / 480, (note - i) / 480)
            frames.append(struct.pack("<hh", 0, round(loudness * ramp * math.sin(2 * math.pi * hz * i / FILE_RATE))))
    file = io.BytesIO()
    with wave.open(file, "wb") as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(FILE_RATE)
        out.writeframes(b"".join(frames))
    return file.getvalue()


def plays_right_channel(board, loudness):
    path = board.put_file("right.wav", right_only(loudness))
    board.set("muted", 0)
    board.set("volume", 80)
    samples, room = record(board, f"right-{loudness}", 5, lambda: board.command(f"play file {path}"))
    faster = audio.RATE / FILE_RATE  # How the recording looks, as the wire has fewer samples a second now
    for note in audio.find_notes(samples, [440 * faster, 660 * faster], 0.5 / faster, room):
        board.expect(note.purity >= 20, f"The note of {note.hz / faster:.0f} Hz from the right channel does not reach the speaker")


@check("A file on the SD card with sound only on the right reaches the speaker", must_fail=lambda board: plays_right_channel(board, 0))
def right_channel(board):
    plays_right_channel(board, 29000)


def is_heard(board, volume):
    board.set("muted", 0)
    board.set("volume", volume)
    samples, room = record(board, f"microphone-{volume}", 4, lambda: board.command("play test"), "microphone")
    found = audio.find_notes(samples, TEST_SOUND, NOTE, room)
    good = [note for note in found if note.purity >= 10 and note.above_room >= 10]
    board.note("The microphone heard: " + ", ".join(f"{n.hz:.0f} Hz {n.above_room:.0f} dB above the room" for n in found))
    # A speaker this small hardly plays the lowest
    board.expect(len(good) >= 5, f"The board's microphone, next to the speaker, heard only {len(good)} of the 7 notes at volume {volume}. "
                 "If the other checks pass, the firmware sends the right sound. Then look at the hardware: is a speaker connected, and "
                 "is R42 on the board turned up?")


@check("The speaker can be heard", must_fail=lambda board: is_heard(board, 0),
       try_later="Listen whether the test sound is pleasant at full volume. If that is too quiet, turn R42 on the board up once")
def heard(board):
    is_heard(board, 100)
