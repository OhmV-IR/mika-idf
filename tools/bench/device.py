"""Talks to the board over USB, and keeps an eye on its log. main/include/BenchLogic.h describes the lines."""
import random
import re
import sys
import threading
import time
import zlib
from contextlib import contextmanager
from pathlib import Path

USB_ID = (0x303A, 0x1001)  # The USB port that is built into the ESP32-S3
SETTLE = 0.3               # Seconds. A crash prints more than the line that gives it away
PATIENCE = 2               # Seconds until a command is sent again. Doubles each time, as the board may be busy with it
FILE_PIECE = 120           # Bytes. LONGEST_LINE in UsbCommands.cpp has room for twice as many digits
SAVED_AFTER = 4            # Seconds until settings are in flash, see Settings.h

FAULTS = [
    ("crashed", re.compile(r"Guru Meditation Error|abort\(\) was called|assert failed|Stack canary|stack overflow|"
                           r"CORRUPT HEAP|^Rebooting\.\.\.|^Backtrace:")),
    ("was held up, according to the watchdog", re.compile(r"Task watchdog got triggered|Interrupt wdt timeout")),
    ("did not start everything", re.compile(r"FAILED to start")),
]
START = re.compile(r"^rst:0x")         # The first thing the chip prints after a restart
OUR_RESET = re.compile(r"^rst:0x15 ")  # Of reset()
STARTED = re.compile(r"^Free memory( after startup)?: ")  # The last line of setup() in main.cpp


class Failed(Exception):
    """The board does not do what it should."""


class CouldNotRun(Exception):
    """Something else stopped the check, so it says nothing about the board."""


def checksum(text):
    return f"{zlib.crc32(text.encode()):08x}"


def request_line(number, command):
    return f"#{number} {checksum(f'{number} {command}')} {command}"


def find_port(known):
    """The board's port. known is a file that remembers its serial number, so that no other ESP32 is ever flashed."""
    from serial.tools import list_ports
    boards = [p for p in list_ports.comports() if (p.vid, p.pid) == USB_ID and p.serial_number]
    if not known.exists():
        if len(boards) != 1:
            raise CouldNotRun(f"{len(boards)} ESP32 boards are connected. Connect only the right one the first time")
        known.parent.mkdir(parents=True, exist_ok=True)
        known.write_text(boards[0].serial_number)
    right = known.read_text()
    for board in boards:
        if board.serial_number == right:
            return board.device
    raise CouldNotRun("The board is not connected by USB" + (", but another ESP32 is" if boards else ""))


def open_port(name):
    import serial
    port = serial.Serial()
    port.port, port.timeout, port.write_timeout = name, 0.1, 2
    port.dtr = port.rts = False  # Don't reset the board
    port.open()
    return port


class Device:
    """Keeps the port open, and opens it again when the board drops off the USB bus, as it may when it restarts."""

    def __init__(self, open_port, log):
        self.open_port = open_port
        self.log = open(log, "a", encoding="utf-8", newline="\n")
        self.port = None
        self.news = threading.Condition()
        self.lines = []     # (time, text), without the pixels of screenshots
        self.faults = []    # What the board did wrong since the last reset
        self.answers = {}
        self.events = []    # (time, text)
        self.next_event = None
        self.lost_events = False
        self.pixels = None  # The lines of a screenshot, while one is taken
        self.starting = False
        self.was_reset = False
        self.starts = 0
        self.reset_at = None
        self.number = random.randrange(1 << 31)  # Not one of an earlier run, or the board repeats that answer
        self.closing = False
        self.lent = False   # The port, to another program
        self.problem = "not opened yet"
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.closing = True
        self.reader.join()
        self.log.close()

    # ---- Reading ----

    def _read(self):
        rest = b""
        while not self.closing:
            if self.lent:
                self._drop_port()
                time.sleep(0.05)
                continue
            try:
                if self.port is None:
                    port = self.open_port()
                    with self.news:
                        self.port = port
                        self.news.notify_all()
                chunk = self.port.read(max(1, self.port.in_waiting))
            except (OSError, CouldNotRun) as e:  # serial.SerialException is an OSError too
                self.problem = str(e)
                self._drop_port()
                rest = b""  # Half a line, whose other half is lost
                time.sleep(0.05)
                continue
            *lines, rest = (rest + chunk).split(b"\n")
            for line in lines:
                self._on_line(line.decode("utf-8", "replace").strip("\r"))
        self._drop_port()

    def _drop_port(self):
        with self.news:
            port, self.port = self.port, None
        if port is not None:
            self._note("USB connection closed" if self.closing or self.lent else "USB connection lost")
            try:
                port.close()
            except OSError:
                pass

    def _note(self, text):
        with self.news:
            self.log.write(f"{time.strftime('%H:%M:%S')}      ---- {text}\n")
            self.log.flush()

    def _on_line(self, line):
        now = time.monotonic()
        with self.news:
            if self.starting and not self.was_reset and OUR_RESET.search(line):
                self._forget()  # The last words of the firmware before the reset
                self.was_reset, self.starts = True, 0
            if line.startswith("@S ") and self.pixels is not None:
                self.pixels.append(line)
                return
            shown = line if len(line) < 400 else f"{line[:60]} ... ({len(line)} characters)"  # A recording
            self.log.write(f"{time.strftime('%H:%M:%S')}.{int(time.time() * 1000) % 1000:03d}  {shown}\n")
            self.log.flush()
            self.lines.append((now, line))
            self._look_for_faults(line)
            self._look_for_answer(now, line)
            self.news.notify_all()

    def _look_for_faults(self, line):
        for what, pattern in FAULTS:
            if pattern.search(line):
                self.faults.append(f"The board {what}: {line.strip()}")
        if START.search(line):
            self.starts += 1
            if not self.starting or self.starts > 1:
                self.faults.append(f"The board restarted by itself: {line.strip()}")

    def _look_for_answer(self, now, line):
        match = re.fullmatch(r"@([BE]) ((\d+) (.*)) ([0-9a-f]{8})", line)
        if not match or checksum(match[2]) != match[5]:
            return
        number = int(match[3])
        if match[1] == "B":
            result, _, text = match[4].partition(" ")
            self.answers[number] = (result == "ok", text)
        elif self.next_event is not None:
            if number != self.next_event:
                self.lost_events = True
            self.next_event = number + 1
            self.events.append((now, match[4]))

    # ---- Waiting ----

    def _fail_on_fault(self):
        if self.faults:
            self.news.wait_for(lambda: False, SETTLE)
            raise Failed(self.faults[0])

    def wait(self, look, timeout, faults=True):
        """Waits until look() returns something, and returns that. None if it takes too long."""
        deadline = time.monotonic() + timeout
        with self.news:
            while True:
                if faults:
                    self._fail_on_fault()
                found = look()
                left = deadline - time.monotonic()
                if found or left <= 0:
                    return found or None
                self.news.wait(min(left, 0.5))

    def watch(self, seconds):
        """Lets the board run, and fails as soon as something goes wrong."""
        self.wait(lambda: None, seconds)

    def wait_line(self, pattern, timeout, since=0):
        """The first line since then that matches, as a match object. None if there is none in time."""
        return self.wait(lambda: next((m for t, line in list(self.lines) if t >= since and (m := re.search(pattern, line))),
                                      None), timeout)

    # ---- Doing ----

    @contextmanager
    def lend_port(self):
        """Meanwhile another program, such as esptool, can use the port. Call start() after it."""
        self.lent = True
        try:
            if self.wait(lambda: self.port is None, 5, faults=False) is None:
                raise CouldNotRun("The USB port did not close")
            yield
        finally:
            self.lent = False

    @contextmanager
    def restarting(self, timeout=40):
        """What happens inside must make the board restart by itself, once. Returns when it has started again."""
        with self.news:
            self.starting, self.was_reset, self.starts = True, True, 0
        since = time.monotonic()
        yield
        if not self.wait(lambda: self.starts, timeout):
            raise Failed(f"The board did not restart in {timeout} s")
        self.reset_at = time.monotonic()
        if not self.wait_line(STARTED, timeout, max(since, self.reset_at - 1)):
            raise Failed(f"The board did not finish starting in {timeout} s after it restarted")
        self.starting = False
        with self.news:
            self.events, self.next_event, self.lost_events = [], None, False

    def _use_port(self, use):
        if not self.wait(lambda: self.port, 10, faults=False):
            raise CouldNotRun(f"Cannot open the board's USB port: {self.problem}. "
                              "If the board is connected, close any serial monitor")
        try:
            use(self.port)
        except (OSError, AttributeError):
            pass  # The connection was just lost. The caller notices that nothing came of it

    def reset(self):
        def hold(port):
            port.rts = True
            port.dtr = False  # Windows only sends RTS to the board when DTR is written too

        def let_go(port):
            port.rts = False
            port.dtr = False

        self._note("Reset")
        with self.news:  # Before it, because the board restarts at once
            self._forget()
            self.starting, self.was_reset, self.starts = True, False, 0
            self.reset_at = time.monotonic()
        self._use_port(hold)
        time.sleep(0.1)
        self._use_port(let_go)

    def _forget(self):
        self.lines, self.faults, self.answers, self.events = [], [], {}, []
        self.next_event, self.lost_events = None, False

    def start(self, timeout=40):
        """Resets the board and waits until all its services have started. Returns the line about free memory."""
        self.reset()
        started = self.wait_line(STARTED, timeout)
        if not started:
            said = [line for _, line in self.lines if line.strip()]
            if not said:
                raise CouldNotRun("The board was reset, but said nothing")
            raise Failed(f"The board did not finish starting in {timeout} s. Its last line: {said[-1]}")
        self.starting = False
        return started.string

    def request(self, command, timeout=10):
        """Sends a command until its answer arrives. The board runs it once. Returns whether it worked, and the answer."""
        self.number = (self.number + 1) % (1 << 32)
        number, deadline = self.number, time.monotonic() + timeout
        line, patience = f"{request_line(number, command)}\n".encode(), PATIENCE
        while True:
            self._use_port(lambda port: port.write(line))
            answer = self.wait(lambda: self.answers.pop(number, None), min(patience, max(0, deadline - time.monotonic())))
            if answer:
                return answer
            patience *= 2
            if time.monotonic() >= deadline:
                raise Failed(f"The board did not answer '{command}' in {timeout} s")

    def plain(self, command, done, timeout):
        """Sends one of the commands in Screenshot.cpp, which have no number. Returns its answer, a match object."""
        since = time.monotonic()
        self._use_port(lambda port: port.write(f"{command}\n".encode()))
        answer = self.wait_line(done, timeout, since)
        if not answer:
            raise Failed(f"The board did not finish '{command}' in {timeout} s")
        return answer


def fields(text):
    """{"x": 1, "name": "abc"} from "x=1 name=abc" """
    pairs = (part.partition("=") for part in text.split(" "))
    return {name: int(value) if re.fullmatch(r"-?\d+", value) else value for name, _, value in pairs}


class Board:
    """What a check can do with the board. Everything here raises Failed as soon as the log shows a fault."""

    def __init__(self, device, folder, user_data=None):
        self.device = device
        self.folder = folder
        self.user_data = user_data
        self.measured = []     # For the report
        self.settings = {}     # As they were before the check changed them
        self.files = []        # That the check put on the SD card

    def command(self, text, timeout=10):
        """Runs a command of Bench.cpp and returns its answer."""
        worked, answer = self.device.request(text, timeout)
        if not worked:
            raise CouldNotRun(f"'{text}': {answer}")
        return answer

    def expect(self, condition, text):
        if not condition:
            raise Failed(text)

    def note(self, text):
        """Something that was measured, for the report."""
        self.measured.append(text)

    def watch(self, seconds):
        self.device.watch(seconds)

    def info(self):
        return fields(self.command("info"))

    def memory(self):
        return fields(self.command("mem"))

    def stacks(self):
        """How many bytes of its stack each task has never used."""
        pairs = (part.rpartition("=") for part in self.command("stacks").split(";"))
        return {name: int(value) for name, _, value in pairs}

    def open(self):
        """The names of the open screen, overlay and message, "-" for none."""
        return fields(self.command("open"))

    def show(self, screen):
        self.command(f"screen {screen}")

    def where(self, layer):
        return fields(self.command(f"where {layer}"))

    def frames(self):
        """The frames drawn since the last call: count, span from the first to the last, and the longest gap and drawing, in
        ms. The first call only starts counting."""
        return fields(self.command("frames"))

    def tap(self, *place):
        """tap("MainButton") or tap(180, 90)"""
        self.command(" ".join(map(str, ("tap", *place))))

    def hold(self, ms, *place):
        self.command(" ".join(map(str, ("hold", ms, *place))), 10 + ms / 1000)

    def drag(self, from_x, from_y, to_x, to_y, ms=300):
        self.command(f"drag {from_x} {from_y} {to_x} {to_y} {ms}", 10 + ms / 1000)

    def touches(self):
        return fields(self.command("touch"))

    def get(self, setting):
        return int(self.command(f"get {setting}"))

    def set(self, setting, value):
        """Until the end of the check"""
        self.settings.setdefault(setting, self.get(setting))
        self.expect(int(self.command(f"set {setting} {value}")) == value, f"{setting} did not become {value}")

    def clean_up(self):
        for name in self.files:
            self.command(f"file remove {name}")
        for setting, value in self.settings.items():
            self.command(f"set {setting} {value}")
        if self.settings:
            self.watch(SAVED_AFTER)
        self.settings, self.files = {}, []

    def press(self, kind="single"):
        """Presses the BOOT button: "single", "double", "long", or times in ms such as "100 200 100", down first."""
        times = {"single": "100", "double": "100 120 100", "long": "800"}.get(kind, kind)
        self.command(f"press {times}", 10 + sum(map(int, times.split())) / 1000)

    def listen(self, seconds, play, to="wire"):
        """Records while play() runs: "wire" is exactly what the firmware sends to the speaker, and "microphone" is what the
        board's own microphone hears. Returns the samples, from -1 to 1, and the silence of 0.7 seconds before it.

        The wire has 48000 samples a second, or as many as the file that plays."""
        import numpy
        self.command(f"listen {round((seconds + 1) * 1000)} {to}")
        self.watch(1)
        play()
        self.device.wait(lambda: None, seconds)
        while fields(self.command("heard"))["listening"]:
            self.watch(0.1)
        count, digits = fields(self.command("heard"))["samples"], ""
        while len(digits) < count * 4:
            digits += self.command(f"heard {len(digits) // 4}")
        samples = numpy.frombuffer(bytes.fromhex(digits), "<i2") / 32768
        if len(samples) < seconds * 48000 or to == "microphone" and not samples.any():
            raise CouldNotRun(f"The recording of the {to} did not work")
        return samples[43200:], samples[9600:43200]  # The microphone needs a moment to start

    def put_file(self, name, contents):
        """Puts a file on the SD card until the end of the check. Returns its path for the firmware."""
        self.files.append(name)
        for at in range(0, len(contents), FILE_PIECE):
            self.command(f"file put {name} {at} {contents[at:at + FILE_PIECE].hex()}")
        return f"/bench/{name}"

    def card(self):
        """What is on the SD card. The same answer means that no file changed, came or went."""
        return fields(self.command("card", 120))

    def wifi(self, *words):
        """See Bench_Wifi in BenchDevices.cpp"""
        return self.command(" ".join(("wifi", *words)))

    def restart(self):
        """As if the power was turned off and on. What a check changed less than 4 seconds ago may be lost."""
        self.finish()
        self.device.start()

    def restarting(self, timeout=40):
        """with board.restarting(): something that makes the firmware restart by itself"""
        return self.device.restarting(timeout)

    def read_flash(self, partition):
        """Everything in "nvs" (settings and Wi-Fi) or "storage" (the user's files), byte for byte. Restarts the board."""
        file = self.folder / f"{partition}.bin"
        try:
            with self.device.lend_port():
                self.user_data.read(partition, file)
            contents = file.read_bytes()
        finally:
            file.unlink(missing_ok=True)  # It can have passwords in it
        self.device.start()
        return contents

    def follow_events(self):
        """Call this before what causes the event."""
        self.command("events off")  # Or one that is on its way now would seem to be out of order
        with self.device.news:
            self.device.events, self.device.next_event, self.device.lost_events = [], 0, False
        self.command("events on")

    def wait_event(self, pattern, timeout):
        """Returns when it arrived, in seconds. An event counts once, and so do those before it."""
        def look():
            events = self.device.events
            for i, (at, text) in enumerate(events):
                if re.fullmatch(pattern, text):
                    del events[:i + 1]
                    return at
            return None
        at = self.device.wait(look, timeout)
        if self.device.lost_events:
            raise CouldNotRun("Some events were lost on the way to the PC")
        self.expect(at, f"The event '{pattern}' did not come within {timeout} s")
        return at

    def take_events(self, pattern):
        """The events so far that match, oldest first. Each event is only returned once."""
        self.watch(0)
        with self.device.news:
            if self.device.lost_events:
                raise CouldNotRun("Some events were lost on the way to the PC")
            events, self.device.events = self.device.events, []
        return [text for _, text in events if re.fullmatch(pattern, text)]

    def no_event(self, pattern, seconds):
        try:
            self.wait_event(pattern, seconds)
        except Failed:
            self.device.watch(0)  # Raises the fault, if that is what it was
            return
        raise Failed(f"The event '{pattern}' came, but should not have")

    def shot(self, name):
        """Saves what LVGL sends to the display. Returns the picture."""
        sys.path.append(str(Path(__file__).resolve().parents[1] / "ui_check"))
        import check as ui_check
        for _ in range(3):
            self.device.pixels = []
            try:
                self.device.plain("shot", r"@SHOT END", 90)
                begin = next(line for _, line in reversed(self.device.lines) if line.startswith("@SHOT BEGIN"))
                image, missing = ui_check.decode_capture("\n".join([begin, *self.device.pixels, ""]))
            finally:
                self.device.pixels = None
            if not missing:
                image.save(self.folder / f"{name}.png")
                return image
        raise CouldNotRun("The screenshot was damaged three times in a row")

    def finish(self):
        """At the end of a check: nothing went wrong that did not show in the log."""
        info = self.info()
        passed = time.monotonic() - self.device.reset_at
        self.expect(info["uptime"] / 1000 > passed - 10, f"The board restarted unnoticed. It says why: {info['reset']}")
        if self.touches()["real"]:
            raise CouldNotRun("Somebody touched the screen during the check")
