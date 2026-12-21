"""Select a companion, enter a room contact and restart from only six saved files."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from test_slot_recovery import FILES, SLOT, require, snapshot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("action", choices=("talk", "lesson"))
    parser.add_argument("--actor", type=int, choices=range(5), default=0)
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    test, package = (p.resolve(strict=True) for p in (args.test, args.package))
    with TemporaryDirectory(prefix="room-resume-", dir=package.parent) as temp:
        original = Path(temp) / "before" / "savedata" / SLOT
        errors = []
        for phase in ("before", "reload", "due"):
            install = Path(temp) / phase
            slot = install / "savedata" / SLOT
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
            if phase == "reload":
                saved = snapshot(original)
                require(saved.keys() == set(FILES), "Missing System save")
                shutil.copytree(original, slot)
                require(snapshot(slot) == saved, "Transferred slot does not match")
            run = subprocess.run([test, install, args.action, phase, str(args.actor)], stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW,
                                 timeout=360)
            sys.stdout.buffer.write(run.stdout)
            sys.stdout.buffer.flush()
            if run.returncode:
                errors.append(f"{phase} exited with 0x{run.returncode:08X}")
            if phase == "reload":
                require(snapshot(slot) == saved == snapshot(original), "Reload changed the save")
        require(not errors, ", ".join(errors))


if __name__ == "__main__":
    main()
