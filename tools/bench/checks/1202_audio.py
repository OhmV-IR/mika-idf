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
PUREST_NOTES = 5   # Of the 7 that must be pure. A speaker this small hardly plays the lowest
PURE = 10          # Decibels that a note is louder than everything that does not belong to it
AUDIBLE = 10       # Decibels above the silence of the room
LOUDER = 3         # Decibels from one volume to the next. The firmware makes it 12 or more, but microphones even it out


def record(board, name, seconds, play):
    """Returns the sound and the silence before it"""
    with audio.Recording() as sound:
        board.watch(1)
        play()
        board.watch(seconds)
    sound.save(board.folder / f"{name}.wav")
    return sound.samples[int(0.1 * audio.RATE):int(0.8 * audio.RATE)], sound.samples[int(0.8 * audio.RATE):]


def expect_notes(board, name, room, samples, notes, seconds, how_many):
    found = audio.find_notes(samples, notes, seconds, room)
    good = [note for note in found if note.purity >= PURE and note.above_room >= AUDIBLE]
    board.note(f"{name}: " + ", ".join(f"{n.hz:.0f} Hz {n.purity:.0f} dB pure, {n.above_room:.0f} dB above the room" for n in found))
    board.expect(len(good) >= how_many, f"{name}: only {len(good)} of {len(notes)} notes could be heard clearly")
    return found


def test_sound(board, volume, what="test"):
    board.set("muted", 0)
    board.set("volume", volume)
    name = f"{what} at volume {volume}"
    room, samples = record(board, name.replace(" ", "-"), 4, lambda: board.command(f"play {what}"))
    found = expect_notes(board, name, room, samples, TEST_SOUND, 0.45, PUREST_NOTES)
    clicks = audio.count_clicks(samples, room)
    board.expect(clicks == 0, f"{name}: {clicks} clicks")
    return sum(note.level for note in found) / len(found)


@check("The test sound is clean at low, medium and full volume, and gets louder",
       must_fail=lambda board: test_sound(board, 50, "broken"),
       try_later="Listen whether the test sound is pleasant at full volume. If that is too quiet, turn R42 on the board up once")
def clean(board):
    levels = [test_sound(board, volume) for volume in (20, 50, 100)]
    for quieter, louder in zip(levels, levels[1:]):
        board.expect(louder >= quieter + LOUDER, f"It hardly got louder: {[round(level) for level in levels]} dB")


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
    room, samples = record(board, f"changes-{what}", 1, play)
    found = audio.find_notes(samples, TEST_SOUND[:1], 0.45, room)
    board.expect(found[0].above_room >= AUDIBLE, "Nothing could be heard")
    clicks = audio.count_clicks(samples, room)
    board.expect(clicks == 0, f"{clicks} clicks while the sound started, changed volume, was muted and stopped")


@check("No clicks when starting, stopping, muting or changing the volume", must_fail=lambda board: changes(board, "broken"))
def no_clicks(board):
    changes(board, "test")


def right_only(loudness):
    """A sound file with nothing on the left: 440 and 660 Hz, half a second each. Not at the rate of the test sound"""
    rate, frames = 16000, []
    for hz in (440, 660):
        for i in range(rate // 2):
            ramp = min(1, i / 320, (rate // 2 - i) / 320)
            frames.append(struct.pack("<hh", 0, round(loudness * ramp * math.sin(2 * math.pi * hz * i / rate))))
    file = io.BytesIO()
    with wave.open(file, "wb") as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(rate)
        out.writeframes(b"".join(frames))
    return file.getvalue()


def plays_right_channel(board, loudness):
    path = board.put_file("right.wav", right_only(loudness))
    board.set("muted", 0)
    board.set("volume", 80)
    room, samples = record(board, f"right-{loudness}", 3, lambda: board.command(f"play file {path}"))
    expect_notes(board, "File with sound only on the right", room, samples, [440, 660], 0.5, 2)


@check("A file on the SD card with sound only on the right can be heard", must_fail=lambda board: plays_right_channel(board, 0))
def right_channel(board):
    plays_right_channel(board, 29000)
