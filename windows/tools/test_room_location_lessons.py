"""Exercise the actual location prompt, its two answers and a post-travel home lesson."""

import argparse
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_slot_recovery import SLOT, require, snapshot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("room", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    parser.add_argument("--toro", type=Path)
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    if (args.actor == 0) != bool(args.toro):
        parser.error("--toro applies exactly to actor 0")
    room, package = (p.resolve(strict=True) for p in (args.room, args.package))
    with TemporaryDirectory(prefix="location-lesson-", dir=package.parent) as directory:
        root = Path(directory)
        initial, story, repeat, cold = (root / phase for phase in ("initial", "trip", "repeat", "cold"))
        for game in (initial, story, repeat, cold):
            shutil.copytree(package / "assets", game / "assets", copy_function=os.link)
        if args.toro:
            run(args.toro.resolve(strict=True), initial, "lesson", "before")
        else:
            name = ("", "robo-initial", "usagi", "inu", "kaeru")[args.actor]
            run(room, initial, f"--{name}-save")
        before = copy_slot(initial, root / "input" / SLOT)
        run(room, story, "--session-location-lesson", before[1])
        after = copy_slot(story, root / "saved" / SLOT)
        run(room, repeat, "--session-location-repeat", after[1])
        final = copy_slot(repeat, root / "updated" / SLOT)
        run(room, cold, "--session-location-cold", final[1])
        for source, copy, receipt in (before, after, final):
            require(receipt == snapshot(source) == snapshot(copy), "An input save changed")
    print(f"Actor {args.actor} location lessons verified in four processes with three six-file transfers")


if __name__ == "__main__":
    main()
