"""Builds the firmware and flashes it."""
import json
import os
import re
import shutil
import subprocess
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
IDF_VERSION = "v5.5.6"
OPTIONS = {
    "normal": ("build", ""),
    "bench": ("build-bench", " -D SDKCONFIG=build-bench/sdkconfig -D 'SDKCONFIG_DEFAULTS=sdkconfig;sdkconfig.bench'"),
}
DESCRIPTION_AT = 0x20  # Where a firmware image has its esp_app_desc_t
HASH_AT = DESCRIPTION_AT + 144


class BuildError(Exception):
    """The firmware could not be built or flashed."""


class unchanged:
    """Puts files back as they were, byte for byte. A build rewrites some that are in git."""

    def __init__(self, *paths):
        self.paths = paths

    def __enter__(self):
        self.before = {path: path.read_bytes() for path in self.paths}

    def __exit__(self, *_):
        for path, contents in self.before.items():
            if not path.exists() or path.read_bytes() != contents:
                path.write_bytes(contents)


def point_lock_here(lock, repo):
    """The lock file has the absolute path of the PC folder that wrote it. If that is another one, the component manager
    ignores the whole file, and takes the newest version of everything."""
    text = lock.read_bytes().decode()
    here = re.sub(r"(path: ).*[\\/]components[\\/]([^\\/\r\n]+)", lambda m: f"{m[1]}{repo}{os.sep}components{os.sep}{m[2]}", text)
    if here != text:
        lock.write_bytes(here.encode())


def environment():
    # ESP-IDF refuses to work in Git Bash, which it recognises by this. In some cases it does so without an error
    return {name: value for name, value in os.environ.items() if name != "MSYSTEM"}


def build(kind, log):
    """Builds the "normal" or "bench" firmware. Returns its build folder."""
    folder, options = OPTIONS[kind]
    folder = REPO / folder
    if kind == "bench":
        (folder / "sdkconfig").unlink(missing_ok=True)  # Or changes to the two files it is made of would be ignored
    command = f'eim run "idf.py -B {folder.name}{options} reconfigure build" {IDF_VERSION}'
    log.parent.mkdir(parents=True, exist_ok=True)
    lock = REPO / "dependencies.lock"
    with unchanged(REPO / "sdkconfig", lock), open(log, "wb") as output:
        point_lock_here(lock, REPO)
        code = subprocess.run(["powershell", "-NoProfile", "-Command", command], cwd=REPO, env=environment(),
                              stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT).returncode
    text = log.read_text("utf-8", "replace")
    if code or "Project build complete" not in text:
        errors = re.findall(r"^.*(?:error:|Error:|FAILED:).*$", text, re.M)[:5]
        raise BuildError("\n".join([f"The {kind} firmware did not build, see {log}", *errors]))
    return folder


def app_image(folder):
    return folder / json.loads((folder / "flasher_args.json").read_text())["app"]["file"]


def app_hash(image):
    """The hash of the firmware's ELF file, which the device can report too."""
    contents = image.read_bytes()
    if contents[DESCRIPTION_AT:DESCRIPTION_AT + 4] != bytes.fromhex("3254cdab"):
        raise BuildError(f"{image} is not a firmware image")
    return contents[HASH_AT:HASH_AT + 32].hex()


def esptool(folder, port):
    """The start of an esptool command, with the version that built this firmware."""
    python = re.search(r"^PYTHON:\w+=(.*)$", (folder / "CMakeCache.txt").read_text(), re.M)
    if not python or not shutil.which(python[1]):
        raise BuildError(f"{folder / 'CMakeCache.txt'} does not name ESP-IDF's Python")
    return [python[1], "-m", "esptool", "--chip", "esp32s3", "--port", port, "--baud", "460800",
            "--before", "default_reset", "--after", "hard_reset"]


def flash_command(folder, port):
    """From the build's own list, so that nothing outside it is written. The settings and user data stay."""
    args = json.loads((folder / "flasher_args.json").read_text())
    files = [part for offset, file in args["flash_files"].items() for part in (offset, str(folder / file))]
    return [*esptool(folder, port), "write_flash", *args["write_flash_args"], *files]


def flash(folder, port, log):
    result = subprocess.run(flash_command(folder, port), env=environment(), capture_output=True, text=True,
                            errors="replace", timeout=300)
    log.write_text(result.stdout + result.stderr, encoding="utf-8")
    if result.returncode or "Hash of data verified" not in result.stdout:
        raise BuildError(f"Flashing failed, see {log}\n{(result.stdout + result.stderr).strip()[-500:]}")
