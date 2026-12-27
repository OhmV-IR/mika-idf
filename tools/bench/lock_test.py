"""Tests lock.py with real processes, in a temporary folder: python tools/bench/lock_test.py"""
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import lock

HOLD = """
import sys, time
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import lock
with lock.board(sys.argv[3], 30, Path(sys.argv[2]), waiting=lambda text: None):
    with open(Path(sys.argv[2]) / "log.txt", "a") as log: log.write(f"+{sys.argv[3]} ")
    time.sleep(float(sys.argv[4]))
    with open(Path(sys.argv[2]) / "log.txt", "a") as log: log.write(f"-{sys.argv[3]} ")
"""
failures = 0


def check(what, ok):
    global failures
    failures += not ok
    print(f"{'ok  ' if ok else 'FAIL'}  {what}")


def session(where, who, seconds):
    return subprocess.Popen([sys.executable, "-c", HOLD, str(Path(__file__).parent), str(where), who, str(seconds)])


def until(condition, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end and not condition():
        time.sleep(0.02)
    return condition()


def names(where):
    return [q["who"] for q in lock.queue(where)]


with tempfile.TemporaryDirectory() as temporary:
    where, log = Path(temporary), Path(temporary) / "log.txt"
    running = []
    for who in "abcd":
        running.append(session(where, who, 0.3))
        until(lambda: who in names(where) or f"-{who}" in (log.read_text() if log.exists() else ""))
    codes = [p.wait(30) for p in running]
    check("one at a time, in the order they asked", codes == [0] * 4 and log.read_text() == "+a -a +b -b +c -c +d -d ")

    log.write_text("")
    holder = session(where, "crash", 60)
    until(lambda: "+crash" in log.read_text())
    try:
        with lock.board("late", 0.5, where, waiting=lambda text: None):
            got = True
    except lock.Busy as e:
        got = str(e)
    check("a held board is refused, and says who has it", got == "1 ahead, first: crash")
    holder.kill()
    holder.wait()
    with lock.board("next", 5, where):
        check("a crashed session gives up the board", names(where) == ["next"])

    lock.reserve("playing", where)
    try:
        with lock.board("agent", 0.5, where, waiting=lambda text: None):
            got = True
    except lock.Busy as e:
        got = str(e)
    check("a reserved board is refused", got == "the user has reserved the board")
    lock.release(where)
    with lock.board("agent", 5, where):
        check("a released board is free again", True)
    check("nobody is left in the queue", not names(where))

sys.exit(bool(failures))
