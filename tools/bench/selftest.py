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

import device
import firmware
import runner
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
        self.held = False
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
        self.touch = "reads=10 failed=0 real=0"
        self.booted = time.monotonic()
        self.lock = threading.Lock()

    # ---- What pyserial has ----
    dtr = False

    @property
    def rts(self):
        return self.held

    @rts.setter
    def rts(self, on):
        if self.held and not on:
            self.start()
        self.held = on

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


# ---- The firmware ----

def test_a_build_leaves_no_changes():
    with tempfile.TemporaryDirectory() as folder:
        lock = Path(folder) / "dependencies.lock"
        before = b"    source:\r\n      path: C:\\Users\\x\\mika\\components\\cbor\r\n      type: local\r\n"
        lock.write_bytes(before)
        with contextlib.suppress(KeyError), firmware.unchanged(lock):
            firmware.point_lock_here(lock, Path(r"D:\here"))
            assert lock.read_bytes() == before.replace(rb"C:\Users\x\mika", rb"D:\here")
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
