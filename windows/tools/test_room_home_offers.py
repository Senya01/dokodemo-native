"""Answer a home invitation, save, then manually revisit the newly unlocked place."""

import argparse
import os
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory

from room_outing_cases import EXTRA_OUTINGS
from test_room_reading_slots import copy_slot, run
from test_room_text import check
from test_slot_recovery import SLOT, require, snapshot


def check_install(source, target, receipt):
    require(receipt == snapshot(source) == snapshot(target), "A six-file input save changed")


def play_pair(room, package, root, start, place=0):
    accept, cold = root / "accept", root / "cold"
    for game in (accept, cold):
        shutil.copytree(package / "assets", game / "assets", copy_function=os.link)
    if place:
        output = run(room, accept, "--session-place-offer", start, place)
    else:
        output = run(room, accept, "--session-home-visit", start, 1)
    offered = re.findall(rb"^Descriptor \d+ scene (\d+) row 163 label ([0-9a-f]+)\r?$", output, re.M)
    require(len(offered) == 1, "The accepted invitation must select one named place")
    scene, label = (item.decode("ascii") for item in offered[0])
    require(not place or int(scene) == place, "Different destination than requested")
    saved = copy_slot(accept, root / "saved" / SLOT)
    run(room, cold, "--session-place-cold" if place else "--session-home-cold", saved[1], scene, label)
    check_install(*saved)
    require(not (cold / "savedata").exists(), "The cold return visit wrote a new save")
    if place == 2:
        # Reuse the same six immutable files in a third process. This visit
        # straddles the interval that hides this place in a new outing menu.
        late = root / "afternoon"
        shutil.copytree(package / "assets", late / "assets", copy_function=os.link)
        run(room, late, "--session-place-change", saved[1], scene, label)
        check_install(*saved)
        require(not (late / "savedata").exists(), "The late return visit wrote a new save")


def revisit_places(room, package, before, actor):
    if not actor:
        places = (*range(1, 12), 13, 17, 18)
    else:
        places = (*EXTRA_OUTINGS[("robo", "usagi", "inu", "kaeru")[actor-1]][1], 12)
    require(len(set(places)) == len(places) == 14, "Incomplete destination roster")
    for scene in sorted(places):
        with TemporaryDirectory(prefix="revisit-", dir=package.parent) as folder:
            root = Path(folder)
            # Each independent case starts from the same pre-lesson state.
            source, _, receipt = before
            start = root / "input" / SLOT
            shutil.copytree(source, start)
            check_install(source, start, receipt)
            play_pair(room, package, root, start, scene)
            check_install(source, start, receipt)
            print(f"Verified actor {actor} earned scene {scene} through a six-file restart", flush=True)
    print(f"Actor {actor} returned from {len(places)} earned places after a restart", flush=True)


def visit_lesson(room, package, parent, before, job):
    with TemporaryDirectory(prefix="lesson-", dir=parent) as folder:
        root = Path(folder)
        visit = root / ("school" if not job else "workplace")
        shutil.copytree(package / "assets", visit / "assets", copy_function=os.link)
        output = run(room, visit, "--session-day-lesson", before[1], job)
        offered = re.findall(rb"^Descriptor \d+ scene (\d+) row 163 label ([0-9a-f]+)\r?$", output, re.M)
        require(len(offered) == 1, "Missing first-day trip")
        scene, label = (item.decode("ascii") for item in offered[0])
        require(scene == ("4" if job else "9"), "Incorrect first-day trip")
        saved = copy_slot(visit, root / f"after-{job}" / SLOT)
        cold = root / f"revisit-{job}"
        shutil.copytree(package / "assets", cold / "assets", copy_function=os.link)
        run(room, cold, "--session-place-cold", saved[1], scene, label)
        check_install(*saved)
        require(not (cold / "savedata").exists(), "A second save followed the lesson")
        check_install(*before)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("room", type=Path)
    parser.add_argument("talk", type=Path, nargs="?", help="component runner for the combined checks")
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    routes = parser.add_mutually_exclusive_group()
    routes.add_argument("--revisit", action="store_true", help="earn and reload every additional destination")
    routes.add_argument("--day-places", action="store_true", help="learn a school and employer on day one")
    parser.add_argument("--toro", type=Path)
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    if (args.actor == 0) != bool(args.toro):
        parser.error("--toro applies exactly to actor 0")
    room, package = args.room.resolve(strict=True), args.package.resolve(strict=True)
    if not args.revisit and not args.day_places:
        if args.talk is None:
            parser.error("The combined check requires the component runner")
        check(package, args.talk.resolve(strict=True), False, home_offers=args.actor)
    with TemporaryDirectory(prefix="home-offers-", dir=package.parent) as directory:
        root = Path(directory)
        initial = root / "initial"
        shutil.copytree(package / "assets", initial / "assets", copy_function=os.link)
        if args.toro:
            run(args.toro.resolve(strict=True), initial, "lesson", "before")
        else:
            name = ("", "robo-initial", "usagi", "inu", "kaeru")[args.actor]
            run(room, initial, f"--{name}-save")
        before = copy_slot(initial, root / "input" / SLOT)
        if args.revisit:
            revisit_places(room, package, before, args.actor)
            check_install(*before)
            return
        if args.day_places:
            for job in (0, 1):
                visit_lesson(room, package, root, before, job)
            return
        cancel = root / "cancel"
        shutil.copytree(package / "assets", cancel / "assets", copy_function=os.link)
        run(room, cancel, "--session-home-visit", before[1], 0)
        cancelled = copy_slot(cancel, root / "declined" / SLOT)
        play_pair(room, package, root, before[1])
        check_install(*cancelled)
        check_install(*before)
    print(f"Actor {args.actor} home offers verified with cancellation, acceptance and a cold return visit")


if __name__ == "__main__":
    main()
