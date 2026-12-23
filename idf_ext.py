"""Adds this project's own commands to idf.py, which loads this file by its name."""
import os
import subprocess
import sys

from idf_py_actions.errors import FatalError
from idf_py_actions.serial_ext import BAUD_RATE
from idf_py_actions.serial_ext import PORT


def erase_user_data(action, ctx, args):
    parttool = os.path.join(os.environ["IDF_PATH"], "components", "partition_table", "parttool.py")
    command = [sys.executable, parttool, "--baud", str(args.baud)]
    if args.port:
        command += ["--port", args.port]
    # Finds the partition with the partition table on the device, so nothing has to be built first
    if subprocess.call(command + ["erase_partition", "--partition-name", "storage"]) != 0:
        raise FatalError("User data was not erased")
    print("User data erased")


def action_extensions(base_actions, project_path):
    return {
        "actions": {
            "erase-user-data": {
                "callback": erase_user_data,
                "help": "Erase the to-dos, alarms, radio stations and similar saved on the device.",
                "options": [BAUD_RATE, PORT],
            },
        },
    }
