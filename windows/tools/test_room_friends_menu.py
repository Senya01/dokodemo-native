"""Exercise local friends actions in an actor's script and in a resumed room."""

import argparse
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_room_text import check
from test_slot_recovery import FILES, SLOT, require, snapshot


def questions(room, package, root, previous, actor):
    for stage, mode in enumerate(("question", "question-keep", "question-cleared")):
        current = root/mode
        shutil.copytree(package/"assets", current/"assets", copy_function=os.link)
        source, slot, before = copy_slot(previous, current/"input"/SLOT)
        result = run(room, current, "--session-"+mode, slot)
        line = (f"Question slot actor {actor} stage {stage} prepared {int(stage == 0)} "
                "fields 140 unchanged cards 100")
        require(result.splitlines().count(line.encode()) == 1, "Missing saved introduction result")
        require(before == snapshot(slot) == snapshot(source), "Question changed its input slot")
        require(snapshot(current/"savedata"/SLOT).keys() == set(FILES), "Missing saved question slot")
        previous = current
    print(f"Verified actor {actor} birthday question across three saves and two restarts", flush=True)
    # A separate component fixture adds one visitor in memory. Keep its input
    # and output outside the three-slot chain measured above.
    retry = root / "duplicate"
    shutil.copytree(package/"assets", retry/"assets", copy_function=os.link)
    source, slot, before = copy_slot(previous, retry/"input"/SLOT)
    result = run(room, retry, "--session-question-duplicate", slot)
    require(result.splitlines().count(f"Visitor fixture actor {actor} unchanged cards 100".encode()) == 1,
            "Missing duplicate name result")
    require(before == snapshot(slot) == snapshot(source), "Name retry changed its input save")
    require(snapshot(retry/"savedata"/SLOT).keys() == set(FILES), "Missing name retry save")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("room", type=Path)
    parser.add_argument("talk", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    parser.add_argument("--toro", type=Path)
    parser.add_argument("--questions", action="store_true", help="Prepare, keep, withdraw and check a question")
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
        for game in ((first,) if args.questions else (first, second)):
            shutil.copytree(package/"assets", game/"assets", copy_function=os.link)
        if args.toro:
            run(args.toro.resolve(strict=True), first, "lesson", "before")
        else:
            run(room, first, "--contact-save-write", args.actor)
        if args.questions:
            return questions(room, package, root, first, args.actor)
        source, slot, before = copy_slot(first, root/"input"/SLOT)
        run(room, second, "--session-meetings", slot)
        require(before == snapshot(slot) == snapshot(source), "Friends test changed its input save")
        require(snapshot(second/"savedata"/SLOT).keys() == set(FILES), "Missing post-meeting save")
        print(f"Verified actor {args.actor} friends menus with six saved files", flush=True)


if __name__ == "__main__":
    main()
