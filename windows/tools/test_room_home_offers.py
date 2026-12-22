"""Answer a home invitation, save, then manually revisit the newly unlocked place."""

import argparse
import os
from pathlib import Path
import re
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
    check(package, talk, False, home_offers=args.actor)
    with TemporaryDirectory(prefix="home-offers-", dir=package.parent) as directory:
        root = Path(directory)
        initial, cancel, accept, cold = (root / phase for phase in ("initial", "cancel", "accept", "cold"))
        for game in (initial, cancel, accept, cold):
            shutil.copytree(package / "assets", game / "assets", copy_function=os.link)
        if args.toro:
            run(args.toro.resolve(strict=True), initial, "lesson", "before")
        else:
            name = ("", "robo-initial", "usagi", "inu", "kaeru")[args.actor]
            run(room, initial, f"--{name}-save")
        before = copy_slot(initial, root / "input" / SLOT)
        run(room, cancel, "--session-home-visit", before[1], 0)
        cancelled = copy_slot(cancel, root / "declined" / SLOT)
        output = run(room, accept, "--session-home-visit", before[1], 1)
        offered = re.findall(rb"^Descriptor \d+ scene (\d+) row 163 label ([0-9a-f]+)\r?$", output, re.M)
        require(len(offered) == 1, "The accepted invitation must select one named place")
        scene, label = (item.decode("ascii") for item in offered[0])
        saved = copy_slot(accept, root / "saved" / SLOT)
        run(room, cold, "--session-home-cold", saved[1], scene, label)
        for source, copy, receipt in (before, cancelled, saved):
            require(receipt == snapshot(source) == snapshot(copy), "An input save changed")
    print(f"Actor {args.actor} home offers verified with cancellation, acceptance and a cold return visit")


if __name__ == "__main__":
    main()
