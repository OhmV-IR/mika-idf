"""Tests the tool with a pretended board: bench.py selftest"""
import contextlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
import time
import types
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy

import audio
import device
import firmware
import hotspot
import runner
import user_data
from device import CouldNotRun, Failed

BOOT = """ESP-ROM:esp32s3-20210327
rst:0x15 (USB_UART_CHIP_RESET),boot:0x8 (SPI_FAST_FLASH_BOOT)
I (1) app_init: ELF file SHA256:  0123456789ab...
Storage: started
Settings: started
USB commands: started
Free memory: 93 KB internal (largest block 60 KB), 7000 KB PSRAM"""


class PretendedBoard:
    """The board and its USB port in one. Set the variables to make things go wrong."""

    def __init__(self):
        self.output = b""
        self.input = b""
        self.held = self.wants_held = False
        self.last_words = ""       # Of the firmware before a reset
        self.connected = True
        self.unplug_for = 0        # Seconds, at the next write
        self.lose_requests = 0
        self.damage_answers = 0
        self.silent = False        # Hangs
        self.boot = BOOT
        self.early = 0             # How much shorter its uptime is than it should be, in seconds
        self.ran = []
        self.last = None
        self.settings = {"dim_after": 20}
        self.follows = False       # Sends events
        self.files = {}            # In /bench on the SD card
        self.touch = "reads=10 failed=0 real=0"
        self.booted = time.monotonic()
        self.lock = threading.Lock()

    # ---- What pyserial has ----
    @property
    def rts(self):
        return self.held

    @rts.setter
    def rts(self, on):
        self.wants_held = on  # Windows only sends it with the next change of DTR

    @property
    def dtr(self):
        return False

    @dtr.setter
    def dtr(self, _):
        if self.wants_held and not self.held:
            if self.last_words:
                self.say(self.last_words)
            self.start()
        self.held = self.wants_held

    @property
    def in_waiting(self):
        return len(self.output)

    def read(self, count):
        if not self.connected:
            raise OSError("The device does not recognize the command")
        with self.lock:
            chunk, self.output = self.output[:count], self.output[count:]
        if not chunk:
            time.sleep(0.005)
        return chunk

    def write(self, data):
        if self.unplug_for:
            self.connected = False
            threading.Timer(self.unplug_for, lambda: setattr(self, "connected", True)).start()
            self.unplug_for = 0
            raise OSError("Write failed")
        self.input += data
        *lines, self.input = self.input.split(b"\n")
        for line in lines:
            self.on_line(line.decode())

    def close(self):
        pass

    def open(self):
        if not self.connected:
            raise CouldNotRun("The board is not connected by USB")  # As find_port does
        return self

    # ---- What the firmware does ----
    def say(self, text):
        with self.lock:
            self.output += (text + "\r\n").encode()

    def start(self):
        self.booted, self.last, self.silent = time.monotonic(), None, False
        self.say(self.boot)

    def on_line(self, line):
        if self.silent:
            return
        if self.lose_requests:
            self.lose_requests -= 1
            return
        number, _, command = re.fullmatch(r"#(\d+) (\w+) (.*)", line).groups()
        assert line == device.request_line(number, command)
        if self.last is None or self.last[0] != number:
            self.ran.append(command)
            worked, text = self.run(command)
            answer = f"{number} {'ok' if worked else 'err'} {text}"
            self.last = (number, f"@B {answer} {device.checksum(answer)}")
        answer = self.last[1]
        if self.damage_answers:
            self.damage_answers -= 1
            answer = answer[:8] + "I (5) wifi: something else" + answer[8:]
        self.say("\n" + answer)

    def run(self, command):
        words = command.split()
        if words[0] == "info":
            uptime = time.monotonic() - self.booted - self.early
            return True, f"hash=0123 reset=usb uptime={int(uptime * 1000)}"
        if words[0] == "touch":
            return True, self.touch
        if words[0] == "crash":
            self.say("abort() was called at PC 0x42001234 on core 0\nBacktrace: 0x40375c95:0x3fcab160")
            self.start()
            return True, ""
        if words[0] == "get":
            return True, str(self.settings[words[1]])
        if words[0] == "set":
            self.settings[words[1]] = int(words[2])
            return True, words[2]
        if words[0] == "events":
            if self.follows:
                self.event(41, "clock 12:00:00")  # Was on its way
            self.follows = words[1] == "on"
            return True, ""
        if words[0] == "file":
            if words[1] == "remove":
                return self.files.pop(words[2], None) is not None, ""
            start = self.files.get(words[2], b"") if words[3] != "0" else b""
            assert len(start) == int(words[3]) and len(command) < 380  # Has to fit in LONGEST_LINE
            self.files[words[2]] = start + bytes.fromhex(words[4])
            return True, ""
        if words[0] == "mem":
            return True, "internal=95232 largest=61440 lowest=90000 psram=7000000 lvgl=20000 lvgl_largest=19000"
        if words[0] == "stacks":
            return True, "IDLE0=700;Wi-Fi commands=1200"
        return False, "no such command"

    def event(self, number, text):
        self.say(f"@E {number} {text} {device.checksum(f'{number} {text}')}")


@contextlib.contextmanager
def connected(started=True):
    board = PretendedBoard()
    with tempfile.TemporaryDirectory() as folder, device.Device(board.open, Path(folder) / "serial.log") as link:
        if started:
            link.start()
        yield board, link, device.Board(link, Path(folder))


def outcome(run):
    """"Failed: why", "CouldNotRun: why", or what run returned"""
    try:
        return run()
    except (Failed, CouldNotRun, firmware.BuildError) as e:
        return f"{type(e).__name__}: {e}"


# ---- The connection ----

def test_lines_look_like_those_of_the_device():
    # The same as in tests/bench_tests.cpp
    assert device.request_line(7, "info") == "#7 83b157f9 info"
    assert device.checksum("7 ok yes") == "184304c7" and device.checksum("0 screen dimmed") == "df1b0ada"


def test_a_command_runs_once_whatever_gets_lost():
    with connected() as (board, link, _):
        board.lose_requests = 2
        assert link.request("set dim_after 5") == (True, "5")
        board.damage_answers = 2
        assert link.request("set dim_after 6") == (True, "6")
        board.unplug_for = 0.3
        assert link.request("set dim_after 7") == (True, "7")
        assert board.ran == ["set dim_after 5", "set dim_after 6", "set dim_after 7"]
        assert link.request("nonsense") == (False, "no such command")
        assert not link.faults
        assert "USB connection lost" in Path(link.log.name).read_text()


def test_a_healthy_board_has_no_faults():
    with connected() as (_, link, board):
        link.watch(0.3)
        board.finish()
        assert not link.faults


def test_what_came_before_a_reset_does_not_count():
    with connected() as (board, link, _):
        board.last_words = "abort() was called at PC 0x42001234 on core 0\nrst:0xc (RTC_SW_CPU_RST),boot:0x8"
        link.start()
        assert not link.faults and link.starts == 1


def test_a_second_restart_while_starting_is_noticed():
    with connected(started=False) as (board, link, _):
        board.boot = BOOT.partition("Settings")[0] + "\n" + BOOT
        assert "restarted by itself" in outcome(link.start)


def test_everything_that_goes_wrong_is_noticed():
    for line, expected in {
        "Guru Meditation Error: Core  1 panic'ed (LoadProhibited). Exception was unhandled.": "crashed",
        "assert failed: xQueueSemaphoreTake queue.c:1709 (( pxQueue ))": "crashed",
        "***ERROR*** A stack overflow in task UI has been detected.": "crashed",
        "E (9000) task_wdt: Task watchdog got triggered. The following tasks/users did not reset": "held up",
        "Audio: FAILED to start, continuing without it": "did not start everything",
        "rst:0xc (RTC_SW_CPU_RST),boot:0x8 (SPI_FAST_FLASH_BOOT)": "restarted by itself",
    }.items():
        with connected() as (board, link, _):
            board.say(line)
            result = str(outcome(lambda: link.watch(3)))
            assert result.startswith("Failed") and expected in result, (line, result)


def test_a_fault_during_startup_is_noticed():
    for boot, expected in {
        BOOT.replace("Settings: started", "Settings: FAILED to start, continuing without it"): "did not start everything",
        "rst:0x15 (USB)\nGuru Meditation Error: Core 0\nrst:0x3 (SW)\nGuru Meditation Error: Core 0": "crashed",
        "rst:0x15 (USB)\nStorage: started\nrst:0x3 (SW)\nStorage: started": "restarted by itself",
        "rst:0x15 (USB)\nStorage: started": "Its last line: Storage: started",
    }.items():
        with connected(started=False) as (board, link, _):
            board.boot = boot
            result = outcome(lambda: link.start(0.5))
            assert result.startswith("Failed") and expected in result, result
            board.boot = BOOT
            assert link.start().startswith("Free memory")  # Nothing of the failure is left


def test_a_board_that_says_nothing():
    with connected(started=False) as (board, link, _):
        board.boot = ""
        assert outcome(lambda: link.start(0.3)).startswith("CouldNotRun")
    with connected() as (board, link, _):
        board.silent = True
        assert "did not answer" in outcome(lambda: link.request("info", 0.5))


def test_a_restart_that_the_log_missed_is_noticed():
    with connected() as (board, link, commands):
        board.early = 5
        link.reset_at -= 8  # As if the check had taken longer
        board.booted -= 8
        commands.finish()  # Within what it allows for starting up
        board.early = 15
        assert "restarted unnoticed" in outcome(commands.finish)


def test_a_restart_that_should_happen():
    with connected() as (board, link, _):
        with link.restarting(5):
            board.say("rst:0xc (RTC_SW_CPU_RST),boot:0x8 (SPI_FAST_FLASH_BOOT)\n" + BOOT.partition("\nrst")[2].partition("\n")[2])
        assert link.request("info")[0]
        board.say("rst:0xc (RTC_SW_CPU_RST),boot:0x8 (SPI_FAST_FLASH_BOOT)")  # The next one should not
        assert "restarted by itself" in outcome(lambda: link.watch(1))

        def never():
            with link.restarting(0.2):
                pass
        link.start()
        assert "did not restart" in outcome(never)

        def crashes():
            with link.restarting(5):
                board.say("abort() was called at PC 0x42001234 on core 0")
        link.start()
        assert "crashed" in outcome(crashes)


def test_another_program_can_use_the_port():
    with connected() as (_, link, _):
        with link.lend_port():
            assert link.port is None
            time.sleep(0.2)
            assert link.port is None
        link.start()
        assert link.request("info")[0]


def test_files_arrive_whole_and_are_removed():
    contents = bytes(range(256)) * 3
    with connected() as (fake, link, _):
        def puts(board):
            fake.lose_requests = 1
            assert board.put_file("a.wav", contents) == "/bench/a.wav" and fake.files["a.wav"] == contents

        def bad(board):
            puts(board)
            raise Failed("deliberate")

        assert runner.run_check(runner.Check("Files", puts, bad, ""), link, None).outcome == runner.PASSED
        assert fake.files == {}


def test_events():
    with connected() as (board, _, commands):
        commands.follow_events()
        board.event(0, "clock 12:00:00")
        board.event(1, "screen dimmed")
        board.event(2, "screen off")
        dimmed = commands.wait_event("screen dimmed", 2)
        assert commands.wait_event("screen off", 2) >= dimmed
        assert outcome(lambda: commands.wait_event("screen off", 0.2)).startswith("Failed")
        commands.no_event("screen active", 0.2)
        board.event(3, "screen active")
        assert outcome(lambda: commands.no_event("screen active", 1)).startswith("Failed")
        board.event(5, "screen off")
        assert outcome(lambda: commands.wait_event("screen off", 1)).startswith("CouldNotRun")
        commands.follow_events()  # Again
        board.event(0, "screen dimmed")
        commands.wait_event("screen dimmed", 2)


def test_only_the_right_board_is_used():
    from serial.tools import list_ports
    esp = types.SimpleNamespace(vid=0x303A, pid=0x1001, serial_number="AA", device="COM4")
    other = types.SimpleNamespace(vid=0x303A, pid=0x1001, serial_number="BB", device="COM5")
    mouse = types.SimpleNamespace(vid=1, pid=2, serial_number=None, device="COM1")
    real, ports = list_ports.comports, []
    list_ports.comports = lambda: ports
    try:
        with tempfile.TemporaryDirectory() as folder:
            known = Path(folder) / "bench/board.json"
            assert outcome(lambda: device.find_port(known)).startswith("CouldNotRun")
            ports[:] = [esp, other]
            assert outcome(lambda: device.find_port(known)).startswith("CouldNotRun")
            ports[:] = [mouse, esp]
            assert device.find_port(known) == "COM4"
            ports[:] = [other, esp]
            assert device.find_port(known) == "COM4"
            ports[:] = [other]
            assert "another ESP32" in outcome(lambda: device.find_port(known))
    finally:
        list_ports.comports = real


# ---- The runner ----

def test_results():
    def good(board):
        board.set("dim_after", 5)
        board.note("5 s")

    def bad(board):
        board.set("dim_after", 5)
        raise Failed("too dark")

    def broken(_):
        return 1 / 0

    def touched(_):
        fake.touch = "reads=10 failed=0 real=3"

    with connected() as (fake, link, _):
        def result(run, must_fail, later=""):
            fake.touch = "reads=10 failed=0 real=0"
            return runner.run_check(runner.Check("Dims", run, must_fail, later), link, None)
        passed = result(good, bad)
        assert (passed.outcome, passed.measured) == (runner.PASSED, ["5 s"])
        assert result(good, bad, "Look at it").outcome == runner.TRY_LATER
        assert result(good, runner.crash).outcome == runner.PASSED
        failed = result(bad, bad)
        assert (failed.outcome, failed.reason) == (runner.FAILED, "too dark")
        unnoticed = result(good, good)
        assert unnoticed.outcome == runner.COULD_NOT_RUN and "proves nothing" in unnoticed.reason
        assert "ZeroDivisionError" in result(broken, bad).reason
        assert result(good, broken).outcome == runner.COULD_NOT_RUN
        assert result(touched, bad).outcome == runner.COULD_NOT_RUN
        assert result(runner.crash, bad).outcome == runner.FAILED
        assert fake.settings == {"dim_after": 20}


def test_the_worst_result_counts():
    results = [runner.Result("", o) for o in (runner.PASSED, runner.TRY_LATER, runner.COULD_NOT_RUN, runner.FAILED)]
    assert [runner.EXIT_CODES[runner.overall(results[:n], [])] for n in (1, 2, 3, 4)] == [0, 0, 2, 1]
    assert runner.EXIT_CODES[runner.overall(results[:2], ["Read the label"])] == 3
    with tempfile.TemporaryDirectory() as folder:
        results = [runner.Result("Dims", runner.TRY_LATER, "", ["after 5 s"], "Look at it"),
                   runner.Result("Wakes", runner.FAILED, "It stayed dark")]
        text = runner.report("1203", "abc on x", results, ["Read the label"], Path(folder))
        for part in ("1203: failed", "**Dims: passed, try later**", "after 5 s", "It stayed dark", "- Look at it",
                     "- Read the label"):
            assert part in text, part


def test_the_checks_load():
    tickets = {path.name.split("_")[0] for path in (runner.HERE / "checks").glob("*.py")}
    for ticket in tickets:
        checks, _ = runner.load(ticket)
        assert len(checks) > 1, f"checks/{ticket}_*.py has no check"
        assert all(callable(c.must_fail) and c.must_fail is not c.run for c in checks)
    assert [c.title for c in runner.load("0")[0]] == [runner.runs.check.title]
    assert outcome(lambda: runner.load("0", "nonsense")).startswith("CouldNotRun")


# ---- What the board has stored ----

class PretendedFlash(user_data.UserData):
    def __init__(self, folder, built):
        super().__init__(folder / "kept", built, lambda: "COM4", folder / "log.txt")
        self.flash = {0x9000: b"wifi" * 4, 0xF80000: b"to-do" * 4}
        self.broken = False

    def _esptool(self, command, *args):
        if self.broken:
            raise CouldNotRun("esptool could not do it")
        if command == "read_flash":
            args[2].write_bytes(self.flash[int(args[0], 16)])
        elif command == "erase_region":
            self.flash[int(args[0], 16)] = b"\xff" * int(args[1], 16)
        else:
            assert command == "write_flash"
            for offset, file in zip(args[::2], args[1::2]):
                self.flash[int(offset, 16)] = file.read_bytes()


def pretended_build(folder):
    table = b"".join(struct.pack("<HBBII16sI", 0x50AA, 1, 2, offset, size, name, 0)
                     for name, offset, size in ((b"nvs", 0x9000, 16), (b"storage", 0xF80000, 20)))
    (folder / "partition_table").mkdir()
    (folder / "partition_table/partition-table.bin").write_bytes(table + b"\xeb\xeb" + b"\xff" * 30)
    return folder


def test_a_fresh_board_gets_its_data_back():
    with tempfile.TemporaryDirectory() as folder, connected() as (_, link, _):
        data = PretendedFlash(Path(folder), pretended_build(Path(folder)))
        before, seen = dict(data.flash), []

        def looks(board):
            seen.append(dict(data.flash))
            data.flash[0x9000] = b"0123456789abcdef"  # The check stores something
            assert board.read_flash("nvs") == b"0123456789abcdef"

        def bad(board):
            looks(board)
            raise Failed("deliberate")

        assert runner.run_check(runner.Check("Fresh", looks, bad, "", True), link, Path(folder), data).outcome == runner.PASSED
        assert seen == [{0x9000: b"\xff" * 16, 0xF80000: b"\xff" * 20}] * 2
        assert not (Path(folder) / "nvs.bin").exists()  # Passwords do not stay in the report's folder
        data.broken = True
        assert outcome(data.put_back).startswith("CouldNotRun") and data.kept()  # Still there for the next run
        data.broken = False
        data.put_back()
        assert data.flash == before and list(data.folder.iterdir()) == []
        data.put_back()  # Nothing to do
        assert outcome(data.erase).startswith("CouldNotRun") and data.flash == before


# ---- The laptop as test equipment ----

def test_the_hotspot():
    script = """
import sys
lines = [sys.stdin.readline().strip() for _ in range(2)]
print("ready" if len(lines[1]) >= 8 else "error password", flush=True)
for command in sys.stdin:
    print({"on": "ok", "clients": "ok 1"}.get(command.strip(), "error it is broken"), flush=True)
"""
    with hotspot.Hotspot((sys.executable, "-c", script)) as router:
        router.on()
        assert router.clients() == 1
        assert outcome(router.off) == "CouldNotRun: This laptop's hotspot does not work: it is broken"
    assert router.process.poll() is not None

    def ends():
        with hotspot.Hotspot((sys.executable, "-c", "print('error in use')")):
            pass
    assert "in use" in outcome(ends)


def pretended_notes(notes, level, noise, gaps=False):
    """What a microphone hears of a small speaker, with half a second of silence at both ends"""
    count = int(0.45 * audio.RATE)
    moment = numpy.arange(count) / audio.RATE
    ramp = numpy.minimum(1, numpy.minimum(moment, moment[::-1]) / 0.015)
    waves = [numpy.sin(2 * numpy.pi * hz * moment) for hz in notes]
    sound = numpy.concatenate([(wave + 0.2 * wave ** 2 + 0.1 * wave ** 3 - 0.1) * ramp for wave in waves]) * level
    if gaps:
        sound[numpy.arange(len(sound)) % 4800 < 96] = 0
    silence = numpy.zeros(audio.RATE // 2)
    return numpy.concatenate([silence, sound, silence]) + noise.normal(0, 0.0005, len(sound) + audio.RATE)


def test_listening():
    noise = numpy.random.default_rng(1)
    notes, room = [220, 440, 880, 440], noise.normal(0, 0.0005, audio.RATE)

    def heard(samples, expected=notes):
        found = audio.find_notes(samples, expected, 0.45, room)
        return sum(note.purity >= 10 and note.above_room >= 10 for note in found), audio.count_clicks(samples, room), found[0]

    good, clicks, first = heard(pretended_notes(notes, 0.05, noise))
    assert (good, clicks) == (4, 0) and abs(first.start - 0.5) < 0.05
    assert heard(pretended_notes(notes, 0.01, noise))[:2] == (4, 0)
    assert first.level - heard(pretended_notes(notes, 0.01, noise))[2].level > 10
    assert heard(pretended_notes(notes, 0.05, noise, gaps=True))[1] > 10
    assert heard(noise.normal(0, 0.0005, 4 * audio.RATE))[:2] == (0, 0)
    room, perfect = numpy.zeros(audio.RATE), types.SimpleNamespace(normal=lambda *_: 0)  # As on the wire, in whole numbers
    for gaps in (False, True):
        samples = numpy.round(pretended_notes(notes, 0.02, perfect, gaps) * 32768) / 32768
        assert heard(samples)[0] == 4 and (heard(samples)[1] > 10) == gaps
    assert heard(pretended_notes([300, 500, 700, 300], 0.05, noise))[0] == 0
    assert outcome(lambda: heard(room)).startswith("CouldNotRun")


# ---- The firmware ----

def test_a_build_leaves_no_changes():
    with tempfile.TemporaryDirectory() as folder:
        lock = Path(folder) / "dependencies.lock"
        before = b"    source:\r\n      path: C:\\Users\\x\\mika\\components\\cbor\r\n      type: local\r\n"
        lock.write_bytes(before)
        with contextlib.suppress(KeyError), firmware.unchanged(lock):
            firmware.point_lock_here(lock, Path(r"D:\here"))
            here = os.sep.encode().join([rb"D:\here", b"components", b"cbor"])
            assert lock.read_bytes() == before.replace(rb"C:\Users\x\mika\components\cbor", here)
            raise KeyError
        assert lock.read_bytes() == before


def test_git_bash_is_hidden_from_the_build():
    before = os.environ.get("MSYSTEM")
    os.environ["MSYSTEM"] = "MINGW64"
    try:
        assert "MSYSTEM" not in firmware.environment() and "PATH" in {name.upper() for name in firmware.environment()}
    finally:
        os.environ.pop("MSYSTEM")
        if before:
            os.environ["MSYSTEM"] = before


def test_the_hash_of_a_firmware_image():
    with tempfile.TemporaryDirectory() as folder:
        image = Path(folder) / "app.bin"
        description = struct.pack("<II8s32s32s16s16s32s32s", 0xABCD5432, 0, b"", b"1", b"mika", b"", b"", b"", bytes(range(32)))
        image.write_bytes(bytes(32) + description + bytes(100))
        assert firmware.app_hash(image) == bytes(range(32)).hex()
        image.write_bytes(bytes(500))
        assert outcome(lambda: firmware.app_hash(image)).startswith("BuildError")


def test_flashing_writes_only_what_the_build_lists():
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / "CMakeCache.txt").write_text(f"X:STRING=1\nPYTHON:UNINITIALIZED={sys.executable}\n")
        (folder / "flasher_args.json").write_text(
            '{"write_flash_args": ["--flash_mode", "dio"], "flash_files": {"0x20000": "mika.bin"},'
            ' "extra_esptool_args": {"chip": "esp32s3"}}')
        command = firmware.flash_command(folder, "COM4")
        assert command[-5:] == ["write_flash", "--flash_mode", "dio", "0x20000", str(folder / "mika.bin")]
        assert command[0] == sys.executable and not any("erase" in part for part in command)


def test_one_session_at_a_time_has_the_board():
    result = subprocess.run([sys.executable, runner.HERE / "lock_test.py"], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr


def failed(test):
    title = test.__name__[5:].replace("_", " ")
    try:
        test()
        print(f"ok    {title}")
        return False
    except Exception as e:
        line = e.__traceback__
        while line.tb_next:
            line = line.tb_next
        print(f"FAIL  {title}: {type(e).__name__} in line {line.tb_lineno}: {e}")
        return True


def main():
    device.SETTLE, device.PATIENCE, device.SAVED_AFTER = 0.05, 0.1, 0.1
    tests = [test for name, test in globals().items() if name.startswith("test_")]
    with ThreadPoolExecutor(8) as pool:  # They mostly wait
        failures = sum(pool.map(failed, tests))
    print(f"{failures} failed" if failures else "All passed")
    return bool(failures)
