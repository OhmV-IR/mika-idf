"""Runs the checks of a ticket and writes the report."""
import importlib.util
import subprocess
import time
import traceback
from dataclasses import dataclass, field
from pathlib import Path

from device import Board, CouldNotRun, Failed

HERE = Path(__file__).resolve().parent
PASSED, TRY_LATER, NEEDS_HANDS, COULD_NOT_RUN, FAILED = \
    "passed", "passed, try later", "needs hands", "could not run", "failed"
WORST_LAST = [PASSED, TRY_LATER, NEEDS_HANDS, COULD_NOT_RUN, FAILED]
EXIT_CODES = {PASSED: 0, TRY_LATER: 0, FAILED: 1, COULD_NOT_RUN: 2, NEEDS_HANDS: 3}


@dataclass
class Check:
    title: str
    run: object
    must_fail: object
    try_later: str
    fresh: bool = False


@dataclass
class Result:
    title: str
    outcome: str
    reason: str = ""
    measured: list = field(default_factory=list)
    try_later: str = ""


def check(title, must_fail, try_later="", fresh=False):
    """Marks a function in tools/bench/checks as a check. It gets a Board, and raises Failed if something is wrong.

    must_fail: does the same with a deliberate mistake. It has to raise Failed, or the check proves nothing.
    try_later: what the check can't prove, for a person to try some time. It does not hold up the ticket.
    fresh: starts with a board that has nothing stored: no settings, Wi-Fi networks or user data. What the board had is kept
    on this PC, and put back after the last check."""
    def mark(run):
        run.check = Check(title, run, must_fail, try_later, fresh)
        return run
    return mark


def crash(board):
    board.command("crash")
    board.watch(10)


@check("Starts, and runs for a minute without a fault", must_fail=crash)
def runs(board):
    before = board.memory()
    board.watch(60)
    after = board.memory()
    board.note(f"Free internal memory: {before['internal'] // 1024} KB after startup, {after['internal'] // 1024} KB a minute "
               f"later, lowest {after['lowest'] // 1024} KB")
    name, unused = min(board.stacks().items(), key=lambda stack: stack[1])
    board.note(f"The fullest stack is that of {name}, with {unused} bytes never used")


def load(ticket, name=None, folder=HERE / "checks"):
    """The checks of a ticket, and what only a person can do. Every ticket also gets the check above."""
    checks, hands = [runs.check], []
    for path in sorted(folder.glob(f"{ticket}_*.py")):
        spec = importlib.util.spec_from_file_location(path.stem, path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        found = [f.check for f in vars(module).values() if callable(f) and hasattr(f, "check")]
        checks += [c for c in found if c not in checks]
        hands += getattr(module, "NEEDS_HANDS", [])
    if name:
        checks = [c for c in checks if name.lower() in f"{c.run.__name__} {c.title}".lower()]
        if not checks:
            raise CouldNotRun(f"Ticket {ticket} has no check called '{name}'")
    return checks, hands


def _attempt(run, device, folder, user_data, fresh):
    """Runs one function on a board that has just started. Returns what went wrong, if anything, and the Board."""
    board, error = Board(device, folder, user_data), None
    try:
        if fresh:
            with device.lend_port():
                user_data.keep()
                user_data.erase()
        device.start()
        run(board)
        board.finish()
    except (Failed, CouldNotRun) as e:
        error = e
    except Exception:  # A mistake in the check itself
        error = CouldNotRun(traceback.format_exc(limit=-2))
    if board.settings or board.files:
        try:
            if error:
                device.start()  # It may have crashed
            board.clean_up()
        except (Failed, CouldNotRun) as e:
            error = error or e
    return error, board


def run_check(check, device, folder, user_data=None):
    error, board = _attempt(check.run, device, folder, user_data, check.fresh)
    if error:
        return Result(check.title, FAILED if isinstance(error, Failed) else COULD_NOT_RUN, str(error), board.measured)
    mistake, _ = _attempt(check.must_fail, device, folder, user_data, check.fresh)
    if isinstance(mistake, Failed):
        return Result(check.title, TRY_LATER if check.try_later else PASSED, "", board.measured, check.try_later)
    reason = f"The deliberate mistake could not be made: {mistake}" if mistake else \
        "The check did not notice a deliberate mistake, so its pass proves nothing"
    return Result(check.title, COULD_NOT_RUN, reason, board.measured)


def overall(results, hands):
    outcomes = [r.outcome for r in results] + [NEEDS_HANDS] * bool(hands)
    return max(outcomes, key=WORST_LAST.index)


def git(*args):
    return subprocess.run(["git", *args], cwd=HERE, capture_output=True, text=True, check=True).stdout.strip()


def describe_commit():
    changed = git("status", "--porcelain")
    return f"{git('rev-parse', '--short', 'HEAD')} on {git('branch', '--show-current') or 'no branch'}" \
        + (", **with changes that are not committed**" if changed else "")


def report(ticket, commit, results, hands, folder):
    """In Markdown, to paste into the ticket"""
    lines = [f"## Board check of {ticket}: {overall(results, hands)}", "",
             f"Commit {commit}, {time.strftime('%Y-%m-%d %H:%M')}, by `tools/bench/bench.py run {ticket}`", ""]
    for result in results:
        lines.append(f"- **{result.title}: {result.outcome}**")
        if result.reason:
            lines += ["", "  ```", *(f"  {line}" for line in result.reason.splitlines()), "  ```", ""]
        lines += [f"  - {text}" for text in result.measured]
    later = [r.try_later for r in results if r.try_later]
    if later:
        lines += ["", "To try by hand some time:", "", *(f"- {text}" for text in later)]
    if hands:
        lines += ["", "Only a person can do this:", "", *(f"- {text}" for text in hands)]
    text = "\n".join(lines) + "\n"
    (folder / "report.md").write_text(text, encoding="utf-8")
    return text
