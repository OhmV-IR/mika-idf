"""Keeps what the board has stored, while a check starts with an empty board or erases everything.

It holds passwords, so it stays on this PC, in git's own folder which can't be committed, and is deleted once it is back on
the board. If the tool is stopped halfway, the next run finds it there and puts it back first.
"""
import struct
import subprocess

import firmware
from device import CouldNotRun

PARTITIONS = ("nvs", "storage")  # The settings with the Wi-Fi networks, and the user's files


def partitions(built):
    """{name: (offset, size)} from the table that was built into the firmware"""
    table = (built / "partition_table/partition-table.bin").read_bytes()
    found = {}
    for start in range(0, len(table), 32):
        magic, _, _, offset, size, name = struct.unpack_from("<HBBII16s", table, start)
        if magic == 0x50AA:
            found[name.rstrip(b"\0").decode()] = (offset, size)
    return found


class UserData:
    def __init__(self, folder, built, port, log):
        """folder: where to keep it. port: a function that returns the port, which nothing may have open."""
        self.folder, self.built, self.port, self.log = folder, built, port, log
        self.places = partitions(built)

    def _esptool(self, *args):
        result = subprocess.run(firmware.esptool(self.built, self.port()) + [str(arg) for arg in args],
                                env=firmware.environment(), capture_output=True, text=True, errors="replace", timeout=300)
        with open(self.log, "a", encoding="utf-8") as log:
            log.write(result.stdout + result.stderr)
        if result.returncode:
            raise CouldNotRun(f"esptool could not {args[0]}: {(result.stdout + result.stderr).strip()[-300:]}")

    def read(self, partition, file):
        offset, size = self.places[partition]
        self._esptool("read_flash", hex(offset), hex(size), file)
        if file.stat().st_size != size:
            raise CouldNotRun(f"Only a part of {partition} was read")

    def kept(self):
        return all((self.folder / f"{partition}.bin").exists() for partition in PARTITIONS)

    def keep(self):
        """Does nothing if it was already kept, because the board may hold a check's data by now."""
        if self.kept():
            return
        self.folder.mkdir(parents=True, exist_ok=True)
        for partition in PARTITIONS:
            self.read(partition, self.folder / f"{partition}.new")
        for partition in PARTITIONS:
            (self.folder / f"{partition}.new").replace(self.folder / f"{partition}.bin")

    def erase(self):
        """Only after keep()."""
        if not self.kept():
            raise CouldNotRun("The board's data was not kept, so it is not erased")
        for partition in PARTITIONS:
            self._esptool("erase_region", *map(hex, self.places[partition]))

    def put_back(self):
        """Does nothing if there is nothing to put back."""
        if not self.kept():
            return
        for partition in PARTITIONS:
            if (self.folder / f"{partition}.bin").stat().st_size != self.places[partition][1]:
                raise CouldNotRun(f"The size of the {partition} partition changed, so the board's data in {self.folder} was not put back")
        files = [part for partition in PARTITIONS for part in (hex(self.places[partition][0]), self.folder / f"{partition}.bin")]
        self._esptool("write_flash", *files)
        for partition in PARTITIONS:
            (self.folder / f"{partition}.bin").unlink()
