"""Makes this laptop the router that the board joins. Needs Windows 11 24H2 or newer.

    with Hotspot() as router:
        router.on()
        ...            # Join router.name with router.password
        router.off()   # As if somebody pulled its plug
"""
import queue
import secrets
import subprocess
import threading
from pathlib import Path

from device import CouldNotRun

SCRIPT = Path(__file__).resolve().parent / "hotspot.ps1"


class Hotspot:
    def __init__(self, command=("powershell", "-NoProfile", "-File", str(SCRIPT))):
        self.name = f"bench-{secrets.token_hex(3)}"
        self.password = secrets.token_hex(8)  # Only exists while the check runs
        self.command = command

    def __enter__(self):
        self.process = subprocess.Popen(self.command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                        stderr=subprocess.DEVNULL, bufsize=1)
        self.answers = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()
        try:
            self._say(self.name)  # Not as arguments, which every program can see
            self._say(self.password)
            self._answer(30, "ready")
        except BaseException:
            self.__exit__()
            raise
        return self

    def __exit__(self, *_):
        try:
            self.process.communicate("quit\n", timeout=40)  # Turns it off
        except (OSError, ValueError, subprocess.TimeoutExpired):
            self.process.kill()

    def _read(self):
        for line in self.process.stdout:
            self.answers.put(line.strip())
        self.answers.put("error the hotspot script ended")

    def _say(self, line):
        try:
            self.process.stdin.write(line + "\n")
            self.process.stdin.flush()
        except OSError:
            pass  # _answer says why

    def _answer(self, timeout, expected="ok"):
        try:
            answer = self.answers.get(timeout=timeout)
        except queue.Empty:
            raise CouldNotRun("Windows did not answer about the hotspot")
        if not answer.startswith(expected):
            raise CouldNotRun(f"This laptop's hotspot does not work: {answer.removeprefix('error ')}")
        return answer.removeprefix(expected).strip()

    def _command(self, command):
        self._say(command)
        return self._answer(40)

    def on(self):
        self._command("on")

    def off(self):
        self._command("off")

    def clients(self):
        return int(self._command("clients"))
