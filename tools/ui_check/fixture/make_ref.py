"""Draws ref.png, standing in for a Figma export of the fixture screen.

Drawn with Pillow rather than LVGL so the self-test compares two different
renderers, as a real Figma check does. Only needed if the fixture changes:
    ../.venv/Scripts/python make_ref.py <Montserrat-Medium.ttf from LVGL's scripts/built_in_font>
"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

image = Image.new("RGB", (360, 360), "#101820")
draw = ImageDraw.Draw(image)
draw.rectangle((60, 90, 299, 269), fill="#243447")
draw.text((180, 128), "Now playing", font=ImageFont.truetype(sys.argv[1], 20), fill="white", anchor="ms")
big = Image.new("L", (240, 240))  # drawn at 4x for smooth edges
ImageDraw.Draw(big).ellipse((0, 0, 239, 239), fill=255)
image.paste("#2BDDCE", (150, 170), big.resize((60, 60), Image.Resampling.LANCZOS))
image.save(Path(__file__).with_name("ref.png"))
