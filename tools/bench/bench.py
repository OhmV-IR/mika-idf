#!/usr/bin/env python3
"""Does the checks of a ticket on the real board, without anybody touching it.

  bench.py run 1204                Build, flash, run the ticket's checks and put the normal firmware back
  bench.py run 1204 --check wake   Only the checks with this in their name
  bench.py selftest                Test this tool, without the board

To try something while writing a check:
  bench.py flash bench             Build and flash the firmware that takes commands. "flash normal" puts the usual one back
  bench.py cmd "tap MainButton"    Send a command. main/impl/Bench.cpp lists them
  bench.py shot picture.png        Save what is on the screen
  bench.py log 20                  Show the log for 20 seconds

One session at a time has the board, and the others wait for it:
  bench.py status                  Who has it, and who waits
  bench.py reserve "my note"       Keep it for yourself, until bench.py release

The checks are in checks/<ticket>_<name>.py. Each run leaves its log and report in out/<ticket>/<time>/.
Exit code: 0 passed, 1 failed, 2 could not run, 3 something is left that only a person can do.
"""
import argparse
import os
import re
import subprocess
import sys
import time
import traceback
import venv
from pathlib import Path

HERE = Path(__file__).resolve().parent
VENV, OUT = HERE / ".venv", HERE / "out"


def use_venv():
    """Re-run inside the tool's own venv, creating it the first time."""
    if Path(sys.prefix).resolve() == VENV.resolve():
        return
    python = VENV / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    stamp = VENV / "requirements.txt"
    wanted = (HERE / "requirements.txt").read_text()
    if not stamp.exists() or stamp.read_text() != wanted:
        print("Setting up tools/bench/.venv ...", flush=True)
        venv.create(VENV, with_pip=True)
        subprocess.run([python, "-m", "pip", "install", "-q", "--disable-pip-version-check",
                        "-r", HERE / "requirements.txt"], check=True)
        stamp.write_text(wanted)
    sys.exit(subprocess.run([python, *sys.argv]).returncode)


def new_folder(name):
    folder = OUT / name / time.strftime("%Y%m%d-%H%M%S")
    folder.mkdir(parents=True)
    return folder


def say(text):
    print(f"{time.strftime('%H:%M:%S')} {text}", flush=True)


def port():
    return device.find_port(lock.folder() / "board.json")


def connect(folder):
    return device.Device(lambda: device.open_port(port()), folder / "serial.log")


def build(kind, folder):
    say(f"Building the {kind} firmware ...")
    return firmware.build(kind, folder / f"build-{kind}.txt")


def flash(built, folder):
    say(f"Flashing {built.name} ...")
    firmware.flash(built, port(), folder / f"flash-{built.name}.txt")


def check_hash(reported, built):
    if firmware.app_hash(firmware.app_image(built)) != reported:
        raise device.CouldNotRun("The board runs other firmware than the one that was just built")


def try_normal(built, folder):
    """Puts the normal firmware back, and checks that it starts too."""
    title = "The normal firmware starts"
    try:
        flash(built, folder)
        with connect(folder) as link:
            memory = link.start()
            link.watch(10)
            # It prints the first few digits
            printed = link.wait_line(r"ELF file SHA256:\s+([0-9a-f]+)", 0)
            whole = firmware.app_hash(firmware.app_image(built))
            if not printed or not whole.startswith(printed[1]):
                raise device.CouldNotRun("The board does not run the firmware that was just flashed")
        return runner.Result(title, runner.PASSED, "", [memory])
    except device.Failed as e:
        return runner.Result(title, runner.FAILED, str(e))
    except (device.CouldNotRun, firmware.BuildError, subprocess.TimeoutExpired) as e:
        return runner.Result(title, runner.COULD_NOT_RUN, str(e))


def run(args):
    checks, hands = runner.load(args.ticket, args.check)
    folder, commit, results = new_folder(args.ticket), runner.describe_commit(), []
    say(f"The log and report go to {folder}")
    bench, normal = build("bench", folder), build("normal", folder)
    if len(checks) == 1 and not args.check:
        say(f"There is no checks/{args.ticket}_<name>.py, so this only checks that the firmware starts and keeps running")
    with lock.board(f"{args.ticket} in {runner.git('branch', '--show-current') or firmware.REPO.name}", waiting=say):
        data = user_data.UserData(lock.folder() / "user-data", bench, port, folder / "user-data.txt")
        try:
            data.put_back()  # If the last run was stopped halfway
            flash(bench, folder)
            with connect(folder) as link:
                link.start()
                check_hash(device.fields(link.request("info")[1])["hash"], bench)
                for check in checks:
                    say(f"{check.title} ...")
                    results.append(runner.run_check(check, link, folder, data))
                    say(f"  {results[-1].outcome}")
        except device.Failed as e:
            results.append(runner.Result("The firmware for the checks starts", runner.FAILED, str(e)))
        except (device.CouldNotRun, firmware.BuildError, subprocess.TimeoutExpired) as e:
            results.append(runner.Result("The firmware for the checks starts", runner.COULD_NOT_RUN, str(e)))
        finally:
            try:
                data.put_back()
            except (device.CouldNotRun, firmware.BuildError, subprocess.TimeoutExpired) as e:
                results.append(runner.Result("What the board had stored is put back", runner.COULD_NOT_RUN,
                                             f"{e}\nIt is still in {data.folder}, and the next run tries again"))
            results.append(try_normal(normal, folder))
    print("\n" + runner.report(args.ticket, commit, results, hands, folder))
    return runner.EXIT_CODES[runner.overall(results, hands)]


def flash_command(args):
    folder = new_folder("flash")
    built = build(args.kind, folder)
    with lock.board(f"flashing {args.kind}", waiting=say):
        flash(built, folder)
        with connect(folder) as link:
            print(link.start())
    return 0


def cmd(args):
    with lock.board("trying commands", waiting=say), connect(new_folder("cmd")) as link:
        try:
            worked, answer = link.request(args.command, args.timeout)
        except device.Failed as e:
            raise device.CouldNotRun(f"{e}. Does it run the right firmware? See 'bench.py flash bench'")
    print(answer if worked else f"Error: {answer}")
    return 0 if worked else 1


def shot(args):
    folder = new_folder("shot")
    with lock.board("taking a screenshot", waiting=say), connect(folder) as link:
        device.Board(link, folder).shot("shot").save(args.file)
    return 0


def log(args):
    seen, end = 0, time.monotonic() + args.seconds
    with lock.board("reading the log", waiting=say), connect(new_folder("log")) as link:
        while time.monotonic() < end:
            time.sleep(0.1)
            lines = link.lines[seen:]
            seen += len(lines)
            for _, line in lines:
                print(line, flush=True)
    return 0


def status(_):
    reservation, waiting = lock.reservation(), lock.queue()
    if reservation:
        print(f"Reserved for the user. {reservation['note']}".strip())
    for i, session in enumerate(waiting):
        has_it = i == 0 and not reservation
        print(f"{'Has the board' if has_it else 'Waits'}: {session['who']}, since "
              f"{time.strftime('%H:%M', time.localtime(session.get('since', 0)))}")
    if not reservation and not waiting:
        print("The board is free")
    return 0


def reserve(args):
    lock.reserve(args.note)
    print("Reserved, until 'bench.py release'. " + ("A check is still running and finishes first" if lock.queue() else ""))
    return 0


def release(_):
    lock.release()
    print("Released")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = ap.add_subparsers(required=True, metavar="COMMAND")

    def add(name, run, *arguments):
        parser = commands.add_parser(name)
        parser.set_defaults(run=run)
        for argument, options in arguments:
            parser.add_argument(argument, **options)

    add("run", run, ("ticket", {}), ("--check", {}))
    add("selftest", lambda _: selftest.main())
    add("flash", flash_command, ("kind", {"choices": list(firmware.OPTIONS)}))
    add("cmd", cmd, ("command", {}), ("--timeout", {"type": float, "default": 10}))
    add("shot", shot, ("file", {}))
    add("log", log, ("seconds", {"type": float}))
    add("status", status)
    add("reserve", reserve, ("note", {"nargs": "?", "default": ""}))
    add("release", release)
    args = ap.parse_args()
    if getattr(args, "ticket", "1") and not re.fullmatch(r"\w+", getattr(args, "ticket", "1")):
        ap.error("The ticket is a number, such as 1204")
    try:
        return args.run(args)
    except (device.CouldNotRun, device.Failed, firmware.BuildError, lock.Busy) as e:
        print(f"Could not run: {e}", file=sys.stderr)
        return 2
    except Exception:  # Python would exit with 1, which means that a check failed
        traceback.print_exc()
        return 2


if __name__ == "__main__":
    use_venv()
    import device
    import firmware
    import lock
    import runner
    import selftest
    import user_data
    sys.exit(main())
