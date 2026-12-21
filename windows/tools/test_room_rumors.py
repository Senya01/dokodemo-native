"""Check both the scripted responses and a cold room with the selected pair removed."""

import argparse
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_room_text import check
from test_slot_recovery import SLOT, require, snapshot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("room", type=Path)
    parser.add_argument("talk", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    parser.add_argument("--toro", type=Path)
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    if (args.actor == 0) != bool(args.toro):
        parser.error("--toro applies exactly to actor 0")
    room, talk, package = (p.resolve(strict=True) for p in (args.room, args.talk, args.package))
    check(package, talk, False, rumors=args.actor)
    with TemporaryDirectory(prefix="rumors-", dir=package.parent) as directory:
        root = Path(directory)
        initial, story, cold = (root / phase for phase in ("initial", "story", "cold"))
        for game in (initial, story, cold):
            shutil.copytree(package / "assets", game / "assets", copy_function=os.link)
        if args.toro:
            run(args.toro.resolve(strict=True), initial, "lesson", "before")
        else:
            run(room, initial, "--contact-save-write", args.actor)
        before = copy_slot(initial, root / "input" / SLOT)
        run(room, story, "--session-rumor", before[1])
        after = copy_slot(story, root / "saved" / SLOT)
        run(room, cold, "--session-rumor-cold", after[1])
        for source, copy, receipt in (before, after):
            require(receipt == snapshot(source) == snapshot(copy), "An input rumor slot changed")
    print(f"Actor {args.actor} rumor and cold fallback in separate processes with two six-file transfers")


if __name__ == "__main__":
    main()
