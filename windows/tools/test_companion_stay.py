"""Play one companion's ordinary stay, with a new process and installation per visit."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from stay_installations import stay_installations
from test_slot_recovery import FILES, SLOT, require, snapshot
from test_toro_ending import run_case


ACTORS = {"robo": 1, "usagi": 2, "inu": 3, "kaeru": 4}


def milestones(actor, day, revisit):
    if revisit:
        yield b"Continue opened the departed room and word memo, then returned to the title"
    elif day == 1:
        yield f"verified_profile actor={actor} ".encode()
        yield b"verified_first_room_activity serial=1 "
        yield f"Linked stay adopted actor {actor} introduction 1 gift 1 diary 1 saves 1".encode()
    elif day <= 12:
        yield f"Linked stay day {day} resumed, started ASC ".encode()
    elif day == 13:
        yield f"Companion visit actor {actor} day 13 event 2 callbacks 1 ".encode()
    else:
        yield b"farewell-cover-closed at update "
        yield b"farewell-save-written at update "
        yield b"farewell-save-acknowledged at update "
        yield b"scheduled-farewell-complete at update "
        yield f"Staff actor {actor} mode 0 music 4 rows 166 ticks 6690 samples 6 ".encode()
        yield b"Verified day 13 -> 14, "
    save = "title" if revisit else "farewell" if day == 14 else "system"
    yield (f"Companion stay actor {actor} day {day} active {-1 if revisit else day} "
           f"save {save} gift 1 diary {2 if day == 14 else 1}").encode()


def launch(test, package, root, actor):
    with stay_installations(root, package) as fresh:
        _advance(test, fresh, actor)


def _advance(test, fresh, actor):
    image = sha256(test.read_bytes()).digest()
    source = None
    data = {}
    transfers = files = 0
    for number in range(1, 16):
        revisit = number == 15
        day = min(number, 14)
        stage = "continue" if revisit else "day"
        install = fresh(day, revisit)
        slot = install / "savedata" / SLOT
        require(not slot.parent.exists(), "Expected an installation without savedata")
        if source:
            require(snapshot(source) == data, "The preceding save changed between visits")
            # Link only immutable media. Each process owns separate, byte-identical save files.
            slot.mkdir(parents=True)
            for name in FILES:
                shutil.copyfile(source / name, slot / name)
            require(snapshot(slot) == data, "The new installation did not receive exactly six files")
            transfers += 1
            files += len(data)
        require(sha256(test.read_bytes()).digest() == image, "The test build changed between visits")
        print(f"Companion start actor {actor} process {number} {stage} {day} files {len(data)}", flush=True)
        args = (("--companion-stay-continue", str(actor)) if revisit else
                ("--companion-stay-day", str(actor), str(day)))
        require(run_case(test, install, *args, milestones=milestones(actor, day, revisit)) == 0,
                f"Actor {actor} failed during {stage} {day}")
        if source:
            require(snapshot(source) == data, "An isolated process wrote to an earlier installation")
        current = snapshot(slot)
        require(current.keys() == set(FILES) and all(current.values()), "Missing or empty save file")
        require(current["DATA.BIN"] != data.get("DATA.BIN"), "Unchanged protected save")
        require(sha256(test.read_bytes()).digest() == image, "The test build changed while running")
        source, data = slot, current
        print(f"Companion close actor {actor} process {number} {stage} {day} files {len(data)}", flush=True)
    require((transfers, files) == (14, 84), "Incomplete companion stay")
    print(f"Companion stay finished actor {actor} days 14 processes 15 transfers {transfers} files {files}",
          flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("--actor", choices=ACTORS, required=True)
    args = parser.parse_args()
    require(os.name == "nt" and os.environ.get("DOKODEMO_TEST_AUDIO") == "null",
            "The Windows companion stay needs the silent audio backend")
    package = args.package.resolve(strict=True)
    with TemporaryDirectory(prefix=f"{args.actor}-ordinary-", dir=package.parent) as tmp:
        launch(args.test.resolve(strict=True), package, Path(tmp), ACTORS[args.actor])


if __name__ == "__main__":
    main()
