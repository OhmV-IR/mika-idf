"""Gives the board to one session at a time. All worktrees share it, because it lives in git's common folder.

    with lock.board("1204 button check"):
        ...  # Flash and test

Sessions get the board in the order they asked. Each keeps an operating system lock on a file while it waits and while it
has the board, so a session that crashes gives up its place by itself. A reservation is the user's: it lasts until
release(), also after a restart of the PC, and a check that is already running finishes first.
"""
import json
import os
import subprocess
import time
import uuid
from contextlib import contextmanager
from pathlib import Path

if os.name == "nt":
    import msvcrt
else:
    import fcntl  # The board is used from Windows only. This is for CI, which tests this file on Linux

LOCKED_BYTE = 1 << 20  # Far behind the contents, which others must be able to read


class Busy(Exception):
    """The board did not become free in time."""


def folder():
    git = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=Path(__file__).parent,
                         capture_output=True, text=True, check=True)
    return Path(git.stdout.strip()) / "bench"


def _try_lock(file):
    try:
        if os.name == "nt":
            file.seek(LOCKED_BYTE)
            msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)  # Not lockf, which never refuses its own process
        return True
    except OSError:
        return False


def _unlock(file):
    if os.name == "nt":
        file.seek(LOCKED_BYTE)
        msvcrt.locking(file.fileno(), msvcrt.LK_UNLCK, 1)
    else:
        fcntl.flock(file, fcntl.LOCK_UN)


def _is_alive(ticket):
    """Whether the session that made this ticket still runs. Removes the ticket if not."""
    try:
        with open(ticket, "r+b") as file:
            if not _try_lock(file):
                return True
            _unlock(file)
        ticket.unlink()
    except FileNotFoundError:
        return False
    except PermissionError:
        return True  # Its owner has it open, and is about to lock it
    return False


def _read(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def queue(where=None):
    """The sessions that have or want the board, in order. The first one has it, unless it is reserved."""
    tickets = sorted(((where or folder()) / "queue").glob("*.json"))
    return [_read(t) or {"who": "unknown"} for t in tickets if _is_alive(t)]


def reservation(where=None):
    return _read((where or folder()) / "reserved.json")


def reserve(note="", where=None):
    where = where or folder()
    where.mkdir(parents=True, exist_ok=True)
    (where / "reserved.json").write_text(json.dumps({"note": note, "since": time.time()}), encoding="utf-8")


def release(where=None):
    ((where or folder()) / "reserved.json").unlink(missing_ok=True)


@contextmanager
def board(who, timeout=3600, where=None, waiting=print):
    where = where or folder()
    (where / "queue").mkdir(parents=True, exist_ok=True)
    ticket = where / "queue" / f"{time.time_ns():020d}-{uuid.uuid4().hex[:8]}.json"
    with open(ticket, "x+b") as mine, open(where / "board.lock", "a+b") as lock:
        try:
            mine.write(json.dumps({"who": who, "pid": os.getpid(), "since": time.time()}).encode())
            mine.flush()
            while not _try_lock(mine):  # Another session is just looking whether this one is alive
                time.sleep(0.01)
            deadline, told = time.monotonic() + timeout, None
            while True:
                ahead = [t for t in sorted((where / "queue").glob("*.json")) if t.name < ticket.name and _is_alive(t)]
                # An unreadable reservation still counts, so look for the file
                if (where / "reserved.json").exists():
                    reason = "the user has reserved the board"
                elif ahead:
                    reason = f"{len(ahead)} ahead, first: {(_read(ahead[0]) or {}).get('who', 'unknown')}"
                elif _try_lock(lock):
                    break
                else:
                    reason = "another session has the board"
                if time.monotonic() > deadline:
                    raise Busy(reason)
                if reason != told:
                    waiting(f"Waiting for the board: {reason}")
                    told = reason
                time.sleep(0.2)
            try:
                yield
            finally:
                _unlock(lock)
        finally:
            mine.close()
            try:
                ticket.unlink(missing_ok=True)
            except PermissionError:
                pass  # Another session is just looking at it, and then removes it itself, as nobody holds it any more
