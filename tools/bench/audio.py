"""Listens to the board with this laptop's microphone, only while a check runs. Recordings stay on this PC.

A laptop's microphone and a tiny speaker both change the sound, so nothing here measures how good it is. It tells whether
the expected notes are there, and whether something is there that should not be: clicks, crackling or silence.
"""
import os
import re
import subprocess
import threading
import time
import wave

import numpy

from device import CouldNotRun

RATE = 48000
WINDOW = 2400   # Samples, so 50 ms. Enough to tell notes apart that are 20 Hz from each other
STEP = 480      # 10 ms
LOWEST, HIGHEST = 150, 12000  # Hz. Below is the hum of a room, and above there is little but noise
EDGE = 0.06     # Seconds at both ends of a note that are left out, as it fades in and out there


def find_microphone():
    """The one built into the laptop: a headset is not near the board. BENCH_MICROPHONE names another."""
    if "BENCH_MICROPHONE" in os.environ:
        return os.environ["BENCH_MICROPHONE"]
    try:
        listed = subprocess.run(["ffmpeg", "-hide_banner", "-list_devices", "true", "-f", "dshow", "-i", "dummy"],
                                capture_output=True, text=True, errors="replace", timeout=30).stderr
    except FileNotFoundError:
        raise CouldNotRun("ffmpeg is not installed, so there is no way to record")
    for name in re.findall(r'"([^"]+)" \(audio\)', listed):
        if re.search(r"Microphone Array|Internal Mic", name):
            return name
    raise CouldNotRun("No built-in microphone was found. Name one in BENCH_MICROPHONE")


class Recording:
    """with Recording() as sound: ...    Then sound.samples has everything, from -1 to 1."""

    def __enter__(self):
        self.process = subprocess.Popen(
            ["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "dshow", "-audio_buffer_size", "50", "-i",
             f"audio={find_microphone()}", "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.chunks, self.started = [], threading.Event()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()
        if not self.started.wait(15):
            self.__exit__()
            raise CouldNotRun(f"The microphone does not record: {self.said[-300:]}")
        return self

    def _read(self):
        while chunk := self.process.stdout.read(4096):
            self.chunks.append(chunk)
            self.started.set()

    def __exit__(self, *_):
        time.sleep(0.2)  # What is still on its way
        try:
            self.process.stdin.write(b"q")  # Tells ffmpeg to stop
            self.process.stdin.close()
        except OSError:
            pass  # It stopped by itself
        self.reader.join(5)
        if self.reader.is_alive():
            self.process.kill()
            self.reader.join()
        self.said = self.process.stderr.read().decode(errors="replace").strip()
        self.process.wait()
        self.samples = numpy.frombuffer(b"".join(self.chunks), "<i2") / 32768

    def save(self, path):
        with wave.open(str(path), "wb") as file:
            file.setnchannels(1)
            file.setsampwidth(2)
            file.setframerate(RATE)
            file.writeframes((self.samples * 32767).astype("<i2").tobytes())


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
        near = heard & (overtone >= 1) & (numpy.abs(hz - overtone * note) <= 40)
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
    now = power[:, high].sum(axis=1)
    quiet = numpy.percentile(_power(room, 256, 64)[0][:, high].sum(axis=1), 99)
    # Next to the 60 ms around it, because a loud note can have high overtones all the time
    around = numpy.array([numpy.median(now[max(0, i - 22):i + 23]) for i in range(len(now))])
    burst = now > numpy.maximum(around, quiet) * times_louder
    starts = numpy.flatnonzero(burst)
    if len(starts) == 0:
        return 0
    return 1 + int((numpy.diff(starts) * 64 / RATE > 0.02).sum())  # What follows within 20 ms is its echo
