"""Follow Toro's extended stay without editing the slot or seeding the extension."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from stay_installations import stay_installations
from test_slot_recovery import FILES, SLOT, require, snapshot
from test_toro_ending import run_case


def launch(test, package, root, *, actor=0, milestones=None):
    with stay_installations(root, package) as fresh:
        _advance(test, fresh, actor, milestones)


def _advance(test, fresh, actor, milestones):
    image = sha256(test.read_bytes()).digest()
    source = None
    data = {}
    for number in range(1, 26):
        revisit = number == 25
        day = min(number, 24)
        install = fresh(day, revisit)
        slot = install / "savedata" / SLOT
        incoming = install / "previous" / SLOT if day >= 23 and not revisit else slot
        if source:
            require(snapshot(source) == data, "The preceding save changed between days")
            shutil.copytree(source, incoming)
            require(snapshot(incoming) == data, "The new installation did not receive all six files")
        else:
            require(not slot.parent.exists(), "A first adoption requires an empty save directory")
        require(sha256(test.read_bytes()).digest() == image, "The test build changed during the stay")
        stage = "continue" if revisit else "day"
        print(f"Stay start {number} {stage} {day} files {len(data)}", flush=True)
        if actor:
            args = (("--companion-earned-continue", str(actor)) if revisit else
                    ("--companion-earned-day", str(actor), str(day)))
        else:
            args = ("--earned-stay-continue",) if revisit else ("--earned-stay-day", str(day))
        markers = milestones(actor, day, revisit) if milestones else ()
        result = run_case(test, install, *args, milestones=markers, opening_actor=actor if number == 1 else None)
        require(result == 0, f"Failed during {stage} {day}")
        if source:
            require(snapshot(source) == data, "An isolated process wrote to an earlier installation")
        current = snapshot(slot)
        require(current.keys() == set(FILES) and current != data, "Missing or unchanged System save")
        require(sha256(test.read_bytes()).digest() == image, "The test build changed while running")
        source, data = slot, current
        print(f"Stay close {number} {stage} {day} files {len(current)}", flush=True)
    print(f"Earned stay finished actor {actor} days 24 processes 25 transfers 24 files 144", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path)
    args = parser.parse_args()
    require(os.name == "nt" and os.environ.get("DOKODEMO_TEST_AUDIO") == "null",
            "The Windows stay needs the silent audio backend")
    package = args.package.resolve(strict=True)
    with TemporaryDirectory(prefix="earned-", dir=package.parent) as tmp:
        launch(args.test.resolve(strict=True), package, Path(tmp))


if __name__ == "__main__":
    main()
