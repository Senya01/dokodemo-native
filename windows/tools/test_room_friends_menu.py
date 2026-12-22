"""Exercise local friends actions in an actor's script and in a resumed room."""

import argparse
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_room_text import check
from test_slot_recovery import FILES, SLOT, require, snapshot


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
    check(package, talk, False, meetings=args.actor)
    with TemporaryDirectory(prefix="friends-menu-", dir=package.parent) as directory:
        root = Path(directory)
        first, second = root/"first", root/"second"
        for game in (first, second):
            shutil.copytree(package/"assets", game/"assets", copy_function=os.link)
        if args.toro:
            run(args.toro.resolve(strict=True), first, "lesson", "before")
        else:
            run(room, first, "--contact-save-write", args.actor)
        source, slot, before = copy_slot(first, root/"input"/SLOT)
        run(room, second, "--session-meetings", slot)
        require(before == snapshot(slot) == snapshot(source), "Friends test changed its input save")
        require(snapshot(second/"savedata"/SLOT).keys() == set(FILES), "Missing post-meeting save")
        print(f"Verified actor {args.actor} friends menus with six saved files", flush=True)


if __name__ == "__main__":
    main()
