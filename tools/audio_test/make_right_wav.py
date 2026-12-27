"""Writes right.wav, a 4 second test file with sound only on the right channel. The left one is silent.

    python tools/audio_test/make_right_wav.py E:/

where E:/ is the SD card. Firmware built with sdkconfig.audio-test plays it.
"""
import array
import math
import pathlib
import sys
import wave

RATE = 44100  # Not that of the built-in test sound, so changing the speed is tested too
SECONDS = 4
FADE = RATE // 50

if len(sys.argv) != 2:
    sys.exit(__doc__)
path = pathlib.Path(sys.argv[1]) / "right.wav"
total = RATE * SECONDS
samples = array.array("h")
for i in range(total):
    # Two notes in turn, half a second each
    note = i // (RATE // 2)
    in_note = i % (RATE // 2)
    ramp = min(1, in_note / FADE, (RATE // 2 - in_note) / FADE)
    samples.append(0)
    samples.append(round(29000 * ramp * math.sin(2 * math.pi * (440, 660)[note % 2] * in_note / RATE)))
if sys.byteorder == "big":
    samples.byteswap()
with wave.open(str(path), "wb") as file:
    file.setnchannels(2)
    file.setsampwidth(2)
    file.setframerate(RATE)
    file.writeframes(samples.tobytes())
print(f"Wrote {path}")
