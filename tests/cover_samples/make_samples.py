"""Made the sample files in this folder. Needs Pillow and ffmpeg, and ../library_samples/.

    python make_samples.py

cover_tests.cpp expects these names and colours. A picture in quarters is red, green, blue and yellow, from the top left.
"""
import base64
import io
import os
import struct
import subprocess
import zlib

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
SONGS = os.path.join(HERE, "..", "library_samples")

RED, GREEN, BLUE, YELLOW = (220, 30, 30), (30, 200, 30), (30, 30, 220), (230, 220, 30)
CYAN, MAGENTA = (30, 200, 210), (210, 30, 200)


def out(name):
    return os.path.join(HERE, name)


def quarters(width, height):
    image = Image.new("RGB", (width, height), RED)
    image.paste(GREEN, (width // 2, 0, width, height // 2))
    image.paste(BLUE, (0, height // 2, width // 2, height))
    image.paste(YELLOW, (width // 2, height // 2, width, height))
    return image


def encoded(image, kind, **options):
    data = io.BytesIO()
    image.save(data, kind, **options)
    return data.getvalue()


def save(name, data):
    with open(out(name), "wb") as file:
        file.write(data)


def chunk(name, data):
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))


def interlaced_png(image):
    """Pillow cannot write these."""
    width, height = image.size
    raw = image.tobytes()
    lines = bytearray()
    for x0, y0, dx, dy in ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2),
                           (0, 1, 1, 2)):
        if x0 >= width:
            continue
        for y in range(y0, height, dy):
            lines.append(0)
            for x in range(x0, width, dx):
                lines += raw[(y * width + x) * 3:(y * width + x) * 3 + 3]
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 1)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(lines), 9)) + \
        chunk(b"IEND", b"")


def pictures():
    four = quarters(300, 300)
    save("quarters.jpg", encoded(four, "JPEG", quality=92))
    save("progressive.jpg", encoded(four, "JPEG", quality=92, progressive=True))
    save("restarts.jpg", encoded(quarters(203, 301), "JPEG", quality=92, subsampling=1, restart_marker_blocks=3))
    save("cmyk.jpg", encoded(four.convert("CMYK"), "JPEG", quality=92))
    save("grey.jpg", encoded(four.convert("L"), "JPEG", quality=92))
    save("big.jpg", encoded(quarters(3000, 3000), "JPEG", quality=60))
    save("big-progressive.jpg", encoded(quarters(3000, 3000), "JPEG", quality=60, progressive=True, subsampling=0))
    save("quarters.png", encoded(four, "PNG"))
    save("palette.png", encoded(four.quantize(4), "PNG", bits=2))
    save("interlaced.png", interlaced_png(quarters(101, 99)))
    clear = four.convert("RGBA")
    clear.paste((0, 0, 0, 0), (0, 0, 150, 150))  # The red quarter becomes see-through
    save("clear.png", encoded(clear, "PNG"))
    grey = bytes(byte for value in four.convert("L").tobytes() for byte in (value, 99))
    save("grey16.png", encoded(Image.frombytes("I;16B", four.size, grey), "PNG"))
    wide = Image.new("RGB", (400, 200), (0, 0, 0))  # Black at both sides, which are cut off
    wide.paste(quarters(200, 200), (100, 0))
    save("wide.png", encoded(wide, "PNG"))


# ---- Songs with pictures, made from those of the library's tests ----

def read(name):
    with open(os.path.join(SONGS, name), "rb") as file:
        return file.read()


def without_id3(data):
    if data[:3] != b"ID3":
        return data
    size = data[6] << 21 | data[7] << 14 | data[8] << 7 | data[9]
    return data[10 + size:]


def id3(*pictures):
    """ID3v2.3 with an APIC frame for each (kind, mime, data)."""
    frames = b""
    for kind, mime, data in pictures:
        content = b"\x00" + mime + b"\x00" + bytes([kind]) + b"a description\x00" + data
        frames += b"APIC" + struct.pack(">I", len(content)) + b"\x00\x00" + content
    size = len(frames)
    return b"ID3\x03\x00\x00" + bytes([size >> 21 & 127, size >> 14 & 127, size >> 7 & 127, size & 127]) + frames


def flac_picture(data, mime=b"image/png", kind=3):
    return struct.pack(">II", kind, len(mime)) + mime + struct.pack(">IIIIII", 0, 64, 64, 24, 0, len(data)) + data


def flac_with(picture):
    data = read("lossless.flac")
    length = int.from_bytes(data[5:8], "big")
    first = data[4:8 + length]  # STREAMINFO
    block = flac_picture(picture)
    return data[:4] + bytes([first[0] & 0x7F]) + first[1:] + bytes([6 | (first[0] & 0x80)]) + \
        len(block).to_bytes(3, "big") + block + data[8 + length:]


def ffmpeg(*arguments):
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-fflags", "+bitexact", *arguments],
                   check=True, cwd=HERE)


def songs():
    red = encoded(Image.new("RGB", (64, 64), RED), "JPEG", quality=92)
    green = encoded(Image.new("RGB", (64, 64), GREEN), "PNG")
    cyan = encoded(Image.new("RGB", (64, 64), CYAN), "JPEG", quality=92)

    save("apic.mp3", id3((3, b"image/jpeg", red)) + without_id3(read("cbr.mp3")))
    save("apic.aac", id3((3, b"image/png", green)) + without_id3(read("adts.aac")))
    # The back cover comes first in the file, but the front one is wanted
    save("front-last.mp3", id3((4, b"image/jpeg", cyan), (3, b"image/jpeg", red)) + without_id3(read("cbr.mp3")))
    save("back-only.mp3", id3((4, b"image/jpeg", cyan)) + without_id3(read("cbr.mp3")))
    save("broken-picture.mp3", id3((3, b"image/jpeg", red[:len(red) // 2])) + without_id3(read("cbr.mp3")))

    wav = read("pcm.wav")
    tag = id3((3, b"image/jpeg", red))
    wav += b"id3 " + struct.pack("<I", len(tag)) + tag + b"\x00" * (len(tag) & 1)
    save("apic.wav", wav[:4] + struct.pack("<I", len(wav) - 8) + wav[8:])

    save("picture.flac", flac_with(green))

    save("cover-input.jpg", red)
    ffmpeg("-i", os.path.join(SONGS, "itunes.m4a"), "-i", "cover-input.jpg", "-map", "0:a", "-map", "1", "-c", "copy",
           "-disposition:v", "attached_pic", "covr.m4a")
    os.remove(out("cover-input.jpg"))
    text = base64.b64encode(flac_picture(green)).decode()
    for source, name in (("vorbis.ogg", "picture.ogg"), ("voice.opus", "picture.opus"), ("flac-in.oga",
                                                                                         "picture.oga")):
        ffmpeg("-i", os.path.join(SONGS, source), "-c", "copy", "-metadata", "METADATA_BLOCK_PICTURE=" + text,
               "-flags:a", "+bitexact", name)


pictures()
songs()
