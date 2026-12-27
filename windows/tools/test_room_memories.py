"""Exercise the local diary archive in two silent, independent installations."""

import os
from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_slot_recovery import FILES, SLOT, require, snapshot


def main():
    require(len(sys.argv) == 4 and os.environ.get("DOKODEMO_TEST_AUDIO") == "null" and os.name == "nt",
            "The archive needs a silent Windows test, media and a private completed slot")
    program, package, source = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
    original = snapshot(source)
    require(source.name == SLOT and original.keys() == set(FILES), "Expected six slot files")
    with TemporaryDirectory(prefix="diary-archive-", dir=package.parent) as temporary:
        first, second = [Path(temporary) / label for label in ("write", "read")]
        for install in (first, second):
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
        shutil.copytree(source, first / "savedata" / SLOT)
        require(snapshot(first / "savedata" / SLOT) == original, "Initial slot differs")
        run(program, first, "--archive-write")
        saved, copied, result = copy_slot(first, second / "savedata" / SLOT)
        require(result != original, "No new archive was saved")
        run(program, second, "--archive-cold")
        require(snapshot(saved) == result == snapshot(copied) and snapshot(source) == original,
                "Archive changed during a read or a declined overwrite")
        # The existing replacement test adds its controlled friend and
        # options to a separate copy before adopting the new character.
        third = Path(temporary) / "replace"
        shutil.copytree(package / "assets", third / "assets", copy_function=os.link)
        run(program, third, copied)
        require(snapshot(saved) == result == snapshot(copied) and snapshot(source) == original,
                "Replacement changed a source profile")
    print("Archive installations 3 transferred 6 preserved 6")


if __name__ == "__main__":
    main()
