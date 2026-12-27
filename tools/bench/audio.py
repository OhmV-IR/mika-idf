"""Tells what the board's own microphone heard of its speaker, see Board.listen.

The microphone and a speaker this small both change the sound, so nothing here measures how good it is. It tells whether
the expected notes are there, and whether something is there that should not be: clicks, crackling or silence.
"""
import wave

import numpy

from device import CouldNotRun

RATE = 48000    # Of the microphone, LISTEN_RATE in main/impl/BenchDevices.cpp
WINDOW = 2400   # Samples, so 50 ms. Enough to tell notes apart that are 20 Hz from each other
STEP = 480      # 10 ms
LOWEST, HIGHEST = 150, 12000  # Hz. Below is the hum of a room, and above there is little but noise
INAUDIBLE_CLICK = -45  # Decibels, next to the sound around it
EDGE = 0.06     # Seconds at both ends of a note that are left out, as it fades in and out there


def save(samples, path):
    with wave.open(str(path), "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes((samples * 32767).astype("<i2").tobytes())


def _power(samples, window, step):
    """[moment, frequency], and the frequency of each column"""
    count = max(0, (len(samples) - window) // step + 1)
    if count == 0:
        raise CouldNotRun("The recording is too short")
    pieces = numpy.lib.stride_tricks.sliding_window_view(samples, window)[::step]
    return numpy.abs(numpy.fft.rfft(pieces * numpy.hanning(window))) ** 2 / window ** 2, \
        numpy.fft.rfftfreq(window, 1 / RATE)


def decibels(ratio):
    return 10 * numpy.log10(max(float(ratio), 1e-15))


class Note:
    """One note in a recording. Levels are in decibels, and only mean something next to each other."""

    def __init__(self, hz, start, level, above_room, purity):
        self.hz = hz
        self.start = start            # Seconds into the recording
        self.level = level            # Of the note with its overtones, which a small speaker always adds
        self.above_room = above_room  # How much louder everything is than the room was
        self.purity = purity          # How much louder the note with its overtones is than everything else


def find_notes(samples, notes, seconds, room):
    """Looks for these notes (Hz), each this long, one after the other. Returns a Note for each, at the place that fits
    best: if they were not played, that place has a low purity. room: a recording of the silence before."""
    power, hz = _power(samples, WINDOW, STEP)
    heard = (hz >= LOWEST) & (hz <= HIGHEST)
    total = power[:, heard].sum(axis=1)
    quiet = numpy.median(_power(room, WINDOW, STEP)[0][:, heard].sum(axis=1))
    parts = []
    for note in notes:
        overtone = numpy.round(hz / note)
        near = heard & (overtone >= 1) & (numpy.abs(hz - overtone * note) <= 60)
        parts.append(power[:, near].sum(axis=1))
    length = int(seconds * RATE / STEP)
    inside = slice(int(EDGE * RATE / STEP), int((seconds - EDGE) * RATE / STEP) - WINDOW // STEP)
    last = len(total) - length * len(notes)
    if last < 0:
        raise CouldNotRun("The recording is shorter than the notes")

    def share(start, i):
        frames = slice(start + i * length + inside.start, start + i * length + inside.stop)
        return parts[i][frames].sum() / max(total[frames].sum(), 1e-30)

    best = max(range(last + 1), key=lambda start: sum(share(start, i) for i in range(len(notes))))
    found = []
    for i, note in enumerate(notes):
        frames = slice(best + i * length + inside.start, best + i * length + inside.stop)
        of_note, all_of_it = parts[i][frames].mean(), total[frames].mean()
        found.append(Note(note, (best + i * length) * STEP / RATE, decibels(of_note), decibels(all_of_it / max(quiet, 1e-30)),
                          decibels(of_note / max(all_of_it - of_note, 1e-30))))
    return found


def count_clicks(samples, room, times_louder=6):
    """How many short bursts are in the high frequencies, which a click has and a note does not. room: as above"""
    power, hz = _power(samples, 256, 64)
    high = (hz >= 5000) & (hz <= HIGHEST)
    now, everything = power[:, high].sum(axis=1), power[:, hz >= LOWEST].sum(axis=1)
    quiet = numpy.percentile(_power(room, 256, 64)[0][:, high].sum(axis=1), 99)
    # Next to the 60 ms around it, because a loud note can have high overtones all the time
    near = [slice(max(0, i - 22), i + 23) for i in range(len(now))]
    around = numpy.array([numpy.median(now[frames]) for frames in near])
    # And next to the sound itself, as the silence on a wire is perfect. Measured there: -68 dB for the test sound, and -22 dB
    # with clicks in it
    loudest = numpy.array([everything[frames].max() for frames in near])
    burst = now > numpy.maximum(numpy.maximum(around, quiet) * times_louder, loudest * 10 ** (INAUDIBLE_CLICK / 10))
    starts = numpy.flatnonzero(burst)
    if len(starts) == 0:
        return 0
    return 1 + int((numpy.diff(starts) * 64 / RATE > 0.02).sum())  # What follows within 20 ms is its echo
