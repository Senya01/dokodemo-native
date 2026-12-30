"""Drive ordinary outings from the native room menus and back home."""

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from room_outing_cases import EXTRA_OUTINGS
from test_slot_recovery import FILES, require, snapshot


def run_named(test, package, jobs, roofs):
    actors = (("robo", 19), ("usagi", 3), ("inu", 16), ("kaeru", 11))
    slot = Path("savedata/UCJS10002000")
    with TemporaryDirectory(prefix="named-outings-", dir=package.parent) as directory:
        root = Path(directory)

        def launch(install, *operation):
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
            return subprocess.run([test, install, *operation], creationflags=subprocess.CREATE_NO_WINDOW,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=350)

        def run(case):
            actor, scene = case
            start = root / actor / "start"
            created = launch(start, f"--{actor}-save")
            if created.returncode:
                return created
            route = ("--additional-roof-slot", start / slot) if roofs else (
                "--destination-slot", start / slot, str(scene))
            return launch(root / actor / "route", *route)

        label = "additional roof" if roofs else "initial outing"
        passed = 0
        with ThreadPoolExecutor(max_workers=jobs) as workers:
            for (actor, _), result in zip(actors, workers.map(run, actors)):
                state = f"failed with 0x{result.returncode:08X}" if result.returncode else "passed"
                print(f"{actor} {label}: {state}", flush=True)
                sys.stdout.buffer.write(result.stdout)
                sys.stdout.buffer.flush()
                passed += result.returncode == 0
    print(f"{passed}/{len(actors)} alternate actors passed the {label} route")
    return int(passed != len(actors))


def run_additional(test, package, jobs, actor):
    """Reuse fresh lessons. Only the unlocked destination is set by the component."""
    number, scenes, food = EXTRA_OUTINGS[actor]
    slot = Path("savedata/UCJS10002000")
    with TemporaryDirectory(prefix=f"extra-{actor}-", dir=package.parent) as directory:
        root = Path(directory)

        def launch(folder, *operation):
            install = root / folder
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
            return subprocess.run([test, install, *operation], creationflags=subprocess.CREATE_NO_WINDOW,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=1200)

        def show(label, result):
            sys.stdout.buffer.write(result.stdout)
            sys.stdout.buffer.flush()
            if result.returncode:
                print(f"{actor} {label} exited with 0x{result.returncode:08X}", flush=True)
            return result.returncode == 0

        lessons = {}
        for category in ("occupation", "food"):
            if not show(category, launch(category, "--outing-lesson-save", str(number), category)):
                return 1
            lessons[category] = snapshot(root / category / slot)
            require(lessons[category].keys() == set(FILES), "Incomplete outing lesson")

        def play(case):
            scene, blocked = case
            lesson = "food" if scene in food and not blocked else "occupation"
            option = "--ineligible-outing-slot" if blocked else "--additional-outing-slot"
            # Slot reads also hold the parent directory's exclusive lock.
            # Keep each worker's input separate from its System save.
            folder = f"scene-{scene}-{lesson}"
            source = root / folder / "input" / slot.name
            shutil.copytree(root / lesson / slot, source)
            require(snapshot(source) == lessons[lesson], "Outing slot copy changed the lesson")
            result = launch(folder, option, source, str(scene))
            require(snapshot(source) == lessons[lesson], "Outing test changed its input slot")
            return result

        cases = [(scene, False) for scene in scenes] + [(scene, True) for scene in food]
        with ThreadPoolExecutor(max_workers=jobs) as workers:
            passed = sum(show(f"destination {scene} {'refusal' if blocked else 'trip'}", result)
                         for (scene, blocked), result in zip(cases, workers.map(play, cases)))
        for lesson, expected in lessons.items():
            require(snapshot(root / lesson / slot) == expected, "Original outing lesson changed")
        print(f"{actor} completed {passed}/{len(cases)} additional outing checks")
        return int(passed != len(cases))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path, help="freshly built post-profile-tests")
    parser.add_argument("package", type=Path, help="locally prepared Windows game package")
    parser.add_argument("slot", nargs="?", type=Path, help="Toro save directory with a learned word in row 163")
    parser.add_argument("--named", action="store_true", help="Create new saves and use the other four characters")
    parser.add_argument("--roofs", action="store_true", help="Test an additional unlocked roof for each named actor")
    parser.add_argument("--extra", choices=EXTRA_OUTINGS, help="Test all other destinations with live lessons")
    parser.add_argument("--jobs", type=int, default=3)
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null" or args.jobs < 1:
        parser.error("Windows, DOKODEMO_TEST_AUDIO=null and a positive job count are required")
    test = args.test.resolve(strict=True)
    package = args.package.resolve(strict=True)
    if args.extra:
        if args.named or args.roofs or args.slot:
            parser.error("--extra creates its own lessons and saves.")
        return run_additional(test, package, args.jobs, args.extra)
    if args.roofs and not args.named:
        parser.error("--roofs requires --named.")
    if args.named:
        if args.slot is not None:
            parser.error("Named outing tests use new System saves.")
        return run_named(test, package, args.jobs, args.roofs)
    if args.slot is None:
        parser.error("Pass a Toro slot or use --named.")
    slot = args.slot.resolve(strict=True)
    if not (slot / "PARAM.SFO").is_file() or not (slot / "DATA.BIN").is_file():
        parser.error("The input must be a protected slot directory")
    scenes = (*range(1, 14), 17, 18)

    passed = 0
    with TemporaryDirectory(prefix="out-and-back-", dir=package.parent) as directory:
        snapshot = Path(directory) / slot.name
        shutil.copytree(slot, snapshot)

        def run(scene, mode="--destination-slot", prefix=""):
            install = Path(directory) / (prefix + str(scene))
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
            source = install / "input" / slot.name
            shutil.copytree(snapshot, source)
            return subprocess.run(
                [test, install, mode, source, str(scene)],
                creationflags=subprocess.CREATE_NO_WINDOW, timeout=240,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            )

        with ThreadPoolExecutor(max_workers=args.jobs) as workers:
            checks = {workers.submit(run, scene): scene for scene in scenes}
            edges = ("west", "east")
            walks = ("walk-4", "walk-10")
            for key in walks:
                checks[workers.submit(run, int(key[5:]), "--walk-camera-slot", "walk-")] = key
            greetings = {(scene, lens) for scene in (13, 18) for lens in ("wide", "follow")}
            for scene, lens in sorted(greetings):
                check = workers.submit(run, scene, f"--greet-{lens}-slot", f"greet-{lens}-")
                checks[check] = scene, lens
            greeted = 0
            walk_passes = 0
            edge_passes = 0
            store_passed = False
            greeting_passed = False
            checks[workers.submit(run, "greeting", "--store-greeting-slot")] = "greeting"
            checks[workers.submit(run, "store", "--store-camera-slot")] = "store"
            checks.update({workers.submit(run, edge, "--roof-contact-slot"): edge for edge in edges})
            for check in as_completed(checks):
                result = check.result()
                sys.stdout.buffer.write(result.stdout)
                sys.stdout.buffer.flush()
                if result.returncode:
                    print(f"Destination {checks[check]} exited with 0x{result.returncode:08X}", flush=True)
                elif checks[check] == "greeting":
                    greeting_passed = True
                elif checks[check] == "store":
                    store_passed = True
                elif checks[check] in greetings:
                    greeted += 1
                elif checks[check] in walks:
                    walk_passes += 1
                elif checks[check] in edges:
                    edge_passes += 1
                else:
                    passed += 1
    print(f"{edge_passes}/{len(edges)} roof conversations returned home")
    print(f"{passed}/{len(scenes)} destinations returned home")
    print(f"{walk_passes}/{len(walks)} near walks returned home")
    print(f"{greeted}/{len(greetings)} outing greetings returned home")
    return int(greeted != len(greetings) or passed != len(scenes) or edge_passes != len(edges) or
               not store_passed or not greeting_passed or walk_passes != len(walks))


if __name__ == "__main__":
    raise SystemExit(main())
