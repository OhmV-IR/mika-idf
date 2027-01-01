#!/usr/bin/env python3
"""Render the LVGL UI on the PC and compare it with its Figma frames.

  check.py HomeScreen:playing      check one screen (":default" if no state is given)
  check.py --all                   check every screen in screens.json
  check.py --render HomeScreen     only render, no comparison
  check.py --test                  test swipes and the screen manager, and open and close every screen 200 times
  check.py --selftest              prove that the tool catches known mistakes
  check.py HomeScreen --device --port COM5
                                   compare a real device screenshot instead (pixels only)
  check.py --test --device --port COM5
                                   open and close every screen 200 times on the device
  check.py --slides --device --port COM5
                                   measure what the time of a slide between two screens goes to
  check.py --import-ref HomeScreen --file-key KEY --node 1:2 --png f.png --metadata m.xml
                                   save a Figma frame as the reference

Results go to out/<screen>.<state>/: report.json, side_by_side.png (Figma | LVGL | diff).
Exit code: 0 pass, 1 differences found, 2 could not build, render or load.
"""
import argparse
import base64
import json
import os
import re
import shutil
import subprocess
import sys
import time
import venv
import xml.etree.ElementTree as ET
import zlib
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
BUILD, OUT, REFS, VENV = HERE / "build", HERE / "out", HERE / "refs", HERE / ".venv"
SIZE = (360, 360)
# Names Figma gives layers nobody renamed. They can't be linked to an LVGL object.
AUTO_NAME = re.compile(r"(Rectangle|Ellipse|Frame|Group|Vector|Line|Polygon|Star|Union|Subtract|"
                       r"Intersect|Exclude|Mask group|image|Component)( \d+)?$")


class CheckError(Exception):
    """Something stopped the check from running (exit code 2)."""


def use_venv():
    """Re-run inside the tool's own venv, creating it the first time."""
    python = VENV / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    if Path(sys.prefix).resolve() == VENV.resolve():
        return
    stamp = VENV / "requirements.txt"
    wanted = (HERE / "requirements.txt").read_text()
    if not stamp.exists() or stamp.read_text() != wanted:
        print("Setting up tools/ui_check/.venv ...", flush=True)
        venv.create(VENV, with_pip=True)
        subprocess.run([python, "-m", "pip", "install", "-q", "--disable-pip-version-check",
                        "-r", HERE / "requirements.txt"], check=True)
        stamp.write_text(wanted)
    sys.exit(subprocess.run([python, *sys.argv]).returncode)


# ---------------------------------------------------------------- build and render

def run_tool(args, what, timeout):
    try:
        p = subprocess.run([str(a) for a in args], capture_output=True, text=True, errors="replace", timeout=timeout)
    except FileNotFoundError:
        raise CheckError(f"{what}: {args[0]} is not installed or not on PATH")
    except subprocess.TimeoutExpired:
        raise CheckError(f"{what}: no result after {timeout} s")
    if p.returncode:
        text = (p.stdout + p.stderr).strip()
        if p.returncode < 0 or p.returncode >= 0xC0000000:
            raise CheckError(f"{what} crashed (exit code {p.returncode & 0xFFFFFFFF:#x}). Often a NULL object, "
                             "or the LVGL heap is full.\n" + text)
        errors = [l.strip() for l in text.splitlines() if re.search(r"\berror\b|unresolved|undefined reference", l, re.I)]
        raise CheckError(f"{what} failed:\n" + "\n".join(dict.fromkeys(errors) if errors else text.splitlines()[-20:]))
    return p.stdout


def build(target):
    if target in ("ui_sim", "ui_test") and not list((REPO / "main/ui").rglob("*.c")):
        raise CheckError("No screens implemented: main/ui has no .c files yet")
    configured = BUILD / "configured.stamp"  # CMakeCache.txt also exists after a failed configure
    if not configured.exists():
        print("First build: configuring (downloads LVGL if needed) ...", flush=True)
        generator = ["-G", "Visual Studio 17 2022", "-A", "Win32"] if os.name == "nt" else ["-DCMAKE_C_FLAGS=-m32", "-DCMAKE_BUILD_TYPE=Release"]
        run_tool(["cmake", "-S", HERE / "sim", "-B", BUILD, *generator], "CMake configure", 600)
        configured.touch()
    run_tool(["cmake", BUILD], "CMake configure", 600)  # finds new source files, which the build notices too late
    run_tool(["cmake", "--build", BUILD, "--config", "Release", "--parallel", "--target", target], "Build", 600)
    exe = target + (".exe" if os.name == "nt" else "")
    return next(p for p in (BUILD / "Release" / exe, BUILD / exe) if p.exists())


def render(exe, screen, state, out, serial=False):
    from PIL import Image
    out.mkdir(parents=True, exist_ok=True)
    for old in out.iterdir():
        if old.is_file():
            old.unlink()
    run_tool([exe, "--screen", screen, "--state", state, "--out", out] + ["--serial"] * serial,
             f"Render {screen}:{state}", 30)
    with Image.open(out / "frame.ppm") as im:
        image = im.convert("RGB")
    image.save(out / "lvgl.png")
    (out / "frame.ppm").unlink()
    return image, json.loads((out / "tree.json").read_text(encoding="utf-8"))


# ---------------------------------------------------------------- Figma references

def read_metadata(text):
    """Flatten Figma get_metadata XML into named layers, positioned relative to the frame."""
    start, end = text.find("<"), text.rfind(">")
    try:
        root = ET.fromstring(text[start:end + 1])
    except ET.ParseError as e:
        raise CheckError(f"Figma metadata is not valid XML: {e}")
    num = lambda node, key: float(node.get(key, 0))
    size = (round(num(root, "width")), round(num(root, "height")))
    if size != SIZE:
        raise CheckError(f"Figma frame is {size[0]}x{size[1]}, but the display is {SIZE[0]}x{SIZE[1]}")
    layers, skipped, used = [], [], {}

    def walk(node, ox, oy):
        for child in node:
            if child.get("hidden") == "true":
                continue
            name, x, y = child.get("name", ""), ox + num(child, "x"), oy + num(child, "y")
            if not name or AUTO_NAME.match(name):
                skipped.append(name or child.tag)
            else:
                used[name] = used.get(name, 0) + 1
                if used[name] > 1:
                    name = f"{name} #{used[name]}"
                layers.append({"name": name, "type": child.tag,
                               "box": [round(v, 2) for v in (x, y, num(child, "width"), num(child, "height"))]})
            walk(child, x, y)

    walk(root, 0, 0)
    return layers, skipped


def load_png(path):
    from PIL import Image
    if not path.exists():
        raise CheckError(f"Missing reference image {path}")
    with Image.open(path) as im:
        rgba = im.convert("RGBA")
    if rgba.size != SIZE:
        raise CheckError(f"{path.name} is {rgba.width}x{rgba.height}, expected {SIZE[0]}x{SIZE[1]}; export at scale 1")
    return Image.alpha_composite(Image.new("RGBA", SIZE, "black"), rgba).convert("RGB")


def import_ref(args, config):
    screen, state = split(args.import_ref)
    if not (args.png and args.metadata and args.file_key and args.node):
        raise CheckError("--import-ref also needs --file-key, --node, --png and --metadata")
    layers, skipped = read_metadata(Path(args.metadata).read_text(encoding="utf-8"))
    load_png(Path(args.png))
    REFS.mkdir(exist_ok=True)
    shutil.copyfile(args.png, REFS / f"{screen}.{state}.png")
    (REFS / f"{screen}.{state}.json").write_text(json.dumps({"layers": layers}, indent=2) + "\n", encoding="utf-8")
    entry = config["screens"].setdefault(screen, {}).setdefault(state, {"ignore": []})
    entry.update(fileKey=args.file_key, nodeId=args.node)
    (HERE / "screens.json").write_text(json.dumps(config, indent=2) + "\n", encoding="utf-8")
    print(f"Saved {screen}:{state}. Layers to link with UI_NAME: {', '.join(l['name'] for l in layers) or 'none'}")
    if skipped:
        print(f"Skipped {len(skipped)} layers with default names; rename them in Figma to have them checked: "
              + ", ".join(sorted(set(skipped))))
    return 0


# ---------------------------------------------------------------- comparison

def compare_layout(layers, tree, limit):
    objects = {o["name"]: o for o in tree["objects"] if o["name"]}
    problems = []
    for layer in layers:
        obj = objects.pop(layer["name"], None)
        if obj is None or obj["hidden"]:
            why = "is hidden" if obj else "has no LVGL object (create it, or add UI_NAME)"
            problems.append({"layer": layer["name"], "score": 1000, "message": why})
            continue
        dx, dy, dw, dh = (round(o - f, 1) for o, f in zip(obj["box"], layer["box"]))
        notes = [f"{abs(d):g} px too {word[d > 0]}" for d, word in (
            (dx, ("far left", "far right")), (dy, ("high", "low")),
            (dw, ("narrow", "wide")), (dh, ("short", "tall"))) if abs(d) > limit]
        if notes:
            problems.append({"layer": layer["name"], "score": max(map(abs, (dx, dy, dw, dh))),
                             "message": ", ".join(notes), "figma": layer["box"], "lvgl": obj["box"]})
    for name in objects:
        problems.append({"layer": name, "score": 500, "message": "is in LVGL but not in the Figma frame"})
    return problems


def make_mask(kind, ignore):
    """White where pixels are compared."""
    from PIL import Image, ImageDraw
    mask = Image.new("L", SIZE, 0 if kind == "circle" else 255)
    draw = ImageDraw.Draw(mask)
    if kind == "circle":
        draw.ellipse((0, 0, SIZE[0] - 1, SIZE[1] - 1), fill=255)
    for x, y, w, h in ignore:
        draw.rectangle((x, y, x + w - 1, y + h - 1), fill=0)
    return mask


def compare_pixels(ref, got, layers, mask, limits):
    """Blur slightly, so text edges don't count, then find pixels that still differ.

    Each pixel belongs to the smallest layer covering it, so a wrong button is
    blamed on the button and not on the card behind it.
    """
    from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageStat
    blur = ImageFilter.GaussianBlur(1.5)
    r, g, b = ImageChops.difference(ref.filter(blur), got.filter(blur)).split()
    worst = ImageChops.lighter(ImageChops.lighter(r, g), b)
    bad = ImageChops.multiply(worst.point(lambda v: 255 if v > limits["channel_diff"] else 0), mask)
    count = lambda im: im.histogram()[255]
    total_pct = 100 * count(bad) / max(1, count(mask))

    owner = Image.new("I", SIZE, 0)
    draw = ImageDraw.Draw(owner)
    order = sorted(range(len(layers)), key=lambda i: -layers[i]["box"][2] * layers[i]["box"][3])
    for i in order:
        x, y, w, h = layers[i]["box"]
        if w >= 1 and h >= 1:
            draw.rectangle((round(x), round(y), round(x + w) - 1, round(y + h) - 1), fill=i + 1)
    owners = list(owner.get_flattened_data())
    problems = []
    for i in range(-1, len(layers)):
        own = Image.frombytes("L", SIZE, bytes(255 if v == i + 1 else 0 for v in owners))
        own = ImageChops.multiply(own, mask)
        area = count(own)
        if not area:
            continue
        pct = 100 * count(ImageChops.multiply(own, bad)) / area
        if pct > limits["layer_pct"]:
            want, have = (ImageStat.Stat(im, own).median for im in (ref, got))
            color = lambda c: "#%02X%02X%02X" % tuple(int(v) for v in c)
            message = f"{pct:.0f}% of its pixels differ"
            if max(abs(a - b) for a, b in zip(want, have)) > limits["channel_diff"]:
                message += f"; main colour is {color(have)}, Figma has {color(want)}"
            problems.append({"layer": layers[i]["name"] if i >= 0 else "(background)", "score": pct, "message": message})
    if total_pct > limits["screen_pct"]:
        problems.append({"layer": "(whole screen)", "score": total_pct,
                         "message": f"{total_pct:.1f}% of pixels differ (limit {limits['screen_pct']:g}%)"})
    return problems, total_pct, bad


def compare_titles(ref, got, layers, mask, limit):
    """Compare the letters of curved titles, which are text-path layers in Figma, one by one.

    They are so thin that the limits for whole layers would accept a title that is missing or says something else.
    Counts the pixels that are part of a letter in only one of the two images, as a percentage of all letter pixels.
    """
    from PIL import Image, ImageChops, ImageDraw
    distance = lambda a, b: sum(abs(x - y) for x, y in zip(a, b))
    problems = []
    for layer in layers:
        if layer["type"] != "text-path":
            continue
        # The letters stand on the upper half of the ellipse in the layer's box. This leaves room for 28 px text
        x, y, w, h = layer["box"]
        band = Image.new("L", SIZE, 0)
        draw = ImageDraw.Draw(band)
        draw.ellipse((x - 14, y - 14, x + w + 14, y + h + 14), fill=255)
        draw.ellipse((x + 20, y + 20, x + w - 20, y + h - 20), fill=0)
        draw.rectangle((0, y + h / 2, *SIZE), fill=0)
        inside = ImageChops.multiply(band, mask).tobytes()
        if not any(inside):
            continue
        want, have = ([p for p, i in zip(im.get_flattened_data(), inside) if i] for im in (ref, got))
        background = Counter(want).most_common(1)[0][0]
        others = Counter(p for p in want if distance(p, background) > 96).most_common(1)
        if not others:
            problems.append({"layer": layer["name"], "score": 100, "message": "no letters found in the Figma image"})
            continue
        text = others[0][0]
        near = distance(text, background) / 2
        want, have = ([distance(p, text) < near for p in pixels] for pixels in (want, have))
        pct = 100 * sum(a != b for a, b in zip(want, have)) / (sum(want) + sum(have))
        if pct > limit:
            problems.append({"layer": layer["name"], "score": pct, "message":
                             f"{pct:.0f}% of the letters' pixels are missing, extra or in another place (limit {limit:g}%)"})
    return problems


def save_images(out, ref, got, bad, layers, tree):
    from PIL import Image, ImageDraw
    dim = got.point(lambda v: v // 3)
    diff = Image.composite(Image.new("RGB", SIZE, "#FF2050"), dim, bad)
    draw = ImageDraw.Draw(diff)
    for boxes, color in (([l["box"] for l in layers], "#30E060"),
                         ([o["box"] for o in tree["objects"] if o["name"] and not o["hidden"]] if tree else [], "#40A0FF")):
        for x, y, w, h in boxes:
            draw.rectangle((x, y, x + max(w, 1) - 1, y + max(h, 1) - 1), outline=color)
    diff.save(out / "diff.png")
    strip = Image.new("RGB", (SIZE[0] * 3 + 20, SIZE[1] + 20), "#808080")
    text = ImageDraw.Draw(strip)
    for i, (label, im) in enumerate((("Figma", ref), ("LVGL", got), ("Diff: red pixels, green Figma box, blue LVGL box", diff))):
        text.text((i * (SIZE[0] + 10) + 4, 4), label, fill="white")
        strip.paste(im, (i * (SIZE[0] + 10), 20))
    strip.save(out / "side_by_side.png")


def compare(out, ref, got, layers, tree, config, ignore):
    limits = config["limits"]
    layout = compare_layout(layers, tree, limits["layout_px"]) if tree else []
    mask = make_mask(config["mask"], ignore)
    pixels, pct, bad = compare_pixels(ref, got, layers, mask, limits)
    pixels += compare_titles(ref, got, layers, mask, limits["title_pct"])
    save_images(out, ref, got, bad, layers, tree)
    by_score = lambda p: -p["score"]
    report = {"pass": not (layout or pixels), "pixels_differing_pct": round(pct, 2),
              "layout": sorted(layout, key=by_score), "pixels": sorted(pixels, key=by_score), "ignored_regions": ignore}
    if tree:
        report["heap_peak"], report["heap_size"] = tree["heap_peak"], tree["heap_size"]
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report


def print_report(title, report, out):
    print(f"\n{'PASS' if report['pass'] else 'FAIL'}  {title}  ({report['pixels_differing_pct']}% of pixels differ)")
    for kind in ("layout", "pixels"):
        for p in report[kind]:
            print(f"  {kind:6}  {p['layer']}: {p['message']}")
    if "heap_peak" in report:
        print(f"  heap    peak {report['heap_peak'] / 1024:.1f} of {report['heap_size'] / 1024:.0f} KB")
    if report["ignored_regions"]:
        print(f"  note    ignored regions: {report['ignored_regions']}")
    print(f"  images  {out / 'side_by_side.png'}")


# ---------------------------------------------------------------- device screenshots

def decode_capture(text):
    """Rebuild the screen from the lines ScreenCapture.c sends. Damaged lines are dropped."""
    from PIL import Image
    begin = re.search(r"@SHOT BEGIN (\d+) (\d+)", text)
    if not begin:
        raise CheckError("The device sent no screenshot. Is UI_SCREENSHOT enabled in menuconfig?")
    w, h = map(int, begin.groups())
    if (w, h) != SIZE:
        raise CheckError(f"The device screen is {w}x{h}, expected {SIZE[0]}x{SIZE[1]}")
    pixels, seen = bytearray(w * h * 3), bytearray(w * h)
    for body, crc in re.findall(r"@S ([^@\r\n]*) ([0-9a-f]{8})\s*$", text[begin.end():], re.M):
        if zlib.crc32(body.encode()) != int(crc, 16):
            continue
        x, y, n, kind, data = body.split(" ")
        x, y, n, data = int(x), int(y), int(n), base64.b64decode(data)
        if kind == "L":
            data = b"".join(data[i + 1:i + 3] * data[i] for i in range(0, len(data), 3))
        if len(data) != n * 2 or x + n > w or y >= h:
            continue
        for i in range(n):
            v = data[2 * i] | data[2 * i + 1] << 8
            r, g, b = v >> 11, v >> 5 & 63, v & 31
            at = y * w + x + i  # same 5/6-bit to 8-bit rounding as lv_color_to32
            pixels[at * 3:at * 3 + 3] = bytes(((r * 263 + 7) >> 5, (g * 259 + 3) >> 6, (b * 263 + 7) >> 5))
            seen[at] = 1
    missing = seen.count(0)
    return Image.frombytes("RGB", (w, h), bytes(pixels)), missing


def open_device(port):
    """Open the board's USB port. Returns the port, and a function that sends a command and waits for the answer."""
    import serial
    try:
        link = serial.Serial()
        link.port, link.timeout = port, 1  # native USB, so there is no baud rate to set
        link.dtr = link.rts = False  # don't reset the board
        link.open()
    except (serial.SerialException, OSError) as e:
        raise CheckError(f"Cannot open {port}: {e}. Close any serial monitor that is using it.")

    def ask(command, done, timeout):
        link.reset_input_buffer()
        link.write(f"{command}\n".encode())
        text, deadline = "", time.time() + timeout
        while time.time() < deadline:
            text += link.readline().decode("ascii", "replace")
            if re.search(done, text):
                return text
        raise CheckError(f"The device did not finish '{command}' within {timeout} s")

    return link, ask


def capture(port, screen):
    link, ask = open_device(port)
    with link:
        if screen:
            reply = ask(f"screen {screen}", r"@SCREEN (OK|ERR)[^\n]*\n", 10)
            if "@SCREEN ERR" in reply:
                raise CheckError(f"The device could not show {screen}: {reply[reply.find('@SCREEN'):].strip()}")
            time.sleep(1)  # let animations finish
        for _ in range(3):
            image, missing = decode_capture(ask("shot", r"@SHOT END", 90))
            if not missing:
                return image
            print(f"Screenshot had {missing} damaged pixels, retrying ...", flush=True)
    raise CheckError("The screenshot was damaged three times in a row")


# ---------------------------------------------------------------- commands

def split(name):
    screen, _, state = name.partition(":")
    return screen, state or "default"


def check(name, config, exe, port):
    screen, state = split(name)
    entry = config["screens"].get(screen, {}).get(state)
    if entry is None:
        raise CheckError(f"{screen}:{state} is not in screens.json. Save its Figma frame with --import-ref first.")
    ref = load_png(REFS / f"{screen}.{state}.png")
    layers = json.loads((REFS / f"{screen}.{state}.json").read_text(encoding="utf-8"))["layers"]
    out = OUT / f"{screen}.{state}{'.device' if port else ''}"
    if port:
        out.mkdir(parents=True, exist_ok=True)
        got, tree = capture(port, screen), None
        got.save(out / "device.png")
    else:
        got, tree = render(exe, screen, state, out)
    report = compare(out, ref, got, layers, tree, config, entry.get("ignore", []))
    print_report(f"{screen}:{state}" + (" on device" if port else ""), report, out)
    return report["pass"]


def notices_wrong_titles(config):
    """Move every curved title in the Figma references by 3 px, and leave it out."""
    from PIL import Image, ImageChops
    mask, limit, results = make_mask(config["mask"], []), config["limits"]["title_pct"], []
    for file in sorted(REFS.glob("*.json")):
        titles = [l for l in json.loads(file.read_text(encoding="utf-8"))["layers"] if l["type"] == "text-path"]
        if titles:
            ref = load_png(file.with_suffix(".png"))
            wrong = [ImageChops.offset(ref, x, y) for x, y in ((3, 0), (-3, 0), (0, 3), (0, -3))] + [Image.new("RGB", SIZE)]
            results += [len(compare_titles(ref, image, titles, mask, limit)) == len(titles) for image in wrong]
            results.append(not compare_titles(ref, ref, titles, mask, limit))
    return bool(results) and all(results)


def selftest(config):
    from PIL import ImageChops
    exe = build("ui_sim_fixture")
    fixture = HERE / "fixture"
    ref = load_png(fixture / "ref.png")
    layers, _ = read_metadata((fixture / "metadata.xml").read_text(encoding="utf-8"))
    states = ["good", "moved", "color", "missing"]
    with ThreadPoolExecutor() as pool:
        jobs = {s: pool.submit(render, exe, "Fixture", s, OUT / f"selftest.{s}", s == "good") for s in states}
        jobs["again"] = pool.submit(render, exe, "Fixture", "good", OUT / "selftest.again")
        shots = {s: j.result() for s, j in jobs.items()}
    reports = {s: compare(OUT / f"selftest.{s}", ref, shots[s][0], layers, shots[s][1], config, []) for s in states}
    names = lambda s, kind: [p["layer"] for p in reports[s][kind]]
    text = (OUT / "selftest.good/serial.txt").read_text()
    decoded, lost = decode_capture("boot log\n" + text)
    lines = text.splitlines()
    row = next(i for i, l in enumerate(lines) if l.startswith("@S "))
    lines[row] = lines[row].replace(" L ", " L x", 1)
    results = {
        "correct screen passes": reports["good"]["pass"],
        "moved button is named, with its offset": names("moved", "layout") == ["PlayButton"]
            and reports["moved"]["layout"][0]["message"] == "6 px too low",
        "wrong colour is named": "PlayButton" in names("color", "pixels") and not names("color", "layout"),
        "missing label is named": names("missing", "layout") == ["Title"],
        "curved title that is missing or 3 px off is noticed": notices_wrong_titles(config),
        "two renders are identical": not ImageChops.difference(shots["good"][0], shots["again"][0]).getbbox(),
        "device format decodes to the same image": not lost
            and not ImageChops.difference(shots["good"][0], decoded).getbbox(),
        "damaged device line is detected": decode_capture("\n".join(lines))[1] == SIZE[0],
    }
    for state in states:
        print_report(f"fixture:{state}", reports[state], OUT / f"selftest.{state}")
    print()
    for what, ok in results.items():
        print(f"{'ok  ' if ok else 'FAIL'}  {what}")
    return 0 if all(results.values()) else 1


def test(port, times=200):
    """Run sim/tests.c and sim/features.c, showing their output as they run. On the device, only open and close every screen."""
    if port:
        link, ask = open_device(port)
        with link:
            print(f"Opening and closing every screen {times} times. This takes some minutes ...", flush=True)
            reply = ask(f"openclose {times}", r"@TEST[^\n]*\n", 3600)
        print(re.search(r"@TEST ([^\r\n]*)", reply).group(1))
        return 0 if "@TEST No leak" in reply else 1
    failed = 0
    # The second is firmware with every feature off, see sim/CMakeLists.txt
    for target in ["ui_test"] + ["ui_features"] * (os.name != "nt"):
        code = subprocess.run([build(target)]).returncode
        if code not in (0, 1):
            raise CheckError(f"The tests crashed (exit code {code & 0xFFFFFFFF:#x})")
        failed = failed or code
    return failed


def slides(port, times=20):
    """Print what the device measures while it slides between two screens and back."""
    link, ask = open_device(port)
    with link:
        reply = ask(f"slides {times}", r"@SLIDES END", 60 + 2 * times)
    print(re.search(r"@SLIDES BEGIN\s*(.*?)\s*@SLIDES END", reply, re.S).group(1).replace("\r", ""))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("screens", nargs="*", metavar="SCREEN[:STATE]")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--render", action="store_true")
    ap.add_argument("--test", action="store_true")
    ap.add_argument("--slides", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--device", action="store_true")
    ap.add_argument("--port")
    ap.add_argument("--import-ref", metavar="SCREEN[:STATE]")
    for flag in ("--file-key", "--node", "--png", "--metadata"):
        ap.add_argument(flag)
    args = ap.parse_args()
    config = json.loads((HERE / "screens.json").read_text(encoding="utf-8"))
    if args.selftest:
        return selftest(config)
    if args.import_ref:
        return import_ref(args, config)
    if args.device and not args.port:
        ap.error("--device needs --port, for example --port COM5")
    if args.slides:
        if not args.device:
            ap.error("--slides only works with --device, because the PC's speed says nothing about the board's")
        return slides(args.port)
    if args.test:
        return test(args.port if args.device else None)
    names = args.screens
    if args.all:
        names = [f"{s}:{st}" for s, states in config["screens"].items() for st in states]
        if not names:
            raise CheckError("screens.json has no screens yet. Save a Figma frame with --import-ref first.")
    if not names:
        ap.error("name a screen, or use --all, --test, --slides or --selftest")
    exe = None if args.device else build("ui_sim")
    if args.render:
        for name in names:
            screen, state = split(name)
            render(exe, screen, state, OUT / f"{screen}.{state}")
            print(OUT / f"{screen}.{state}" / "lvgl.png")
        return 0
    return 0 if all([check(n, config, exe, args.port if args.device else None) for n in names]) else 1


if __name__ == "__main__":
    use_venv()
    try:
        sys.exit(main())
    except CheckError as e:
        print(f"ERROR  {e}", file=sys.stderr)
        sys.exit(2)
