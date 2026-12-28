"""Exercise the selected actor's ending in a new private Windows installation."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from test_slot_recovery import FILES, SLOT, require, snapshot


def run_case(test, root, *arguments, milestones=(), ending_actor=None, opening_actor=None):
    run = subprocess.run([test, root, *arguments], creationflags=subprocess.CREATE_NO_WINDOW,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=1500)
    traces = []
    for line in run.stdout.splitlines(keepends=True):
        if line.startswith(b"room_trace "):
            traces.append(line.rstrip(b"\r\n"))
        else:
            sys.stdout.buffer.write(line)
    sys.stdout.buffer.flush()
    if run.returncode:
        print(f"{arguments[0]} exited with 0x{run.returncode:08X}", flush=True)
    else:
        remaining = run.stdout
        for marker in milestones:
            _, found, remaining = remaining.partition(marker)
            require(found, f"Missing or out-of-order ending milestone {marker!r}")
        if ending_actor is not None or opening_actor is not None:
            require(ending_actor is None or opening_actor is None, "Overlapping room traces")
            actor = opening_actor if ending_actor is None else ending_actor
            from test_room_text import original_questions, trace_masks
            data = root / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP"
            _, code = original_questions(data, actor)
            print(trace_masks(actor, code, traces, route=39 if ending_actor is None else 38), flush=True)
        else:
            require(not traces, "Unexpected stay trace")
    return run.returncode


def run_calendar(test, root):
    slot = root / "savedata" / SLOT
    partial = b"incomplete staging, never eligible for recovery"
    status = run_case(test, root, "--calendar-seam", "seed")
    if status:
        return status
    seeded = snapshot(slot)
    require(seeded.keys() == set(FILES), "The fresh game must write all slot members")
    slot.rename(slot.with_suffix(".previous"))
    staged = slot.with_suffix(".pending")
    staged.mkdir()
    (staged / "DATA.BIN").write_bytes(partial)
    for phase in ("midnight", "finish", "continue"):
        print(f"Calendar seam: starting {phase} in an independent process", flush=True)
        status = run_case(test, root, "--calendar-seam", phase)
        if status:
            return status
        require(snapshot(slot).keys() == set(FILES), f"Missing slot members after {phase}")
        require(not slot.with_suffix(".previous").exists(), f"Backup remained after {phase}")
        require(snapshot(staged) == {"DATA.BIN": partial}, f"Interrupted stage changed after {phase}")
        if phase == "midnight":
            require(snapshot(root / "recovered-before-midnight") == seeded,
                    "Cold-start recovery changed the preceding generation")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path, help="locally prepared game media")
    route = parser.add_mutually_exclusive_group()
    route.add_argument("--calendar", action="store_true")
    route.add_argument("--actor", choices=("robo", "usagi", "inu", "kaeru"))
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    test, package = (path.resolve(strict=True) for path in (args.test, args.package))
    with TemporaryDirectory(prefix=f"{args.actor or 'toro'}-stay-", dir=package.parent) as directory:
        root = Path(directory)
        shutil.copytree(package / "assets", root / "assets", copy_function=os.link)
        if args.calendar:
            return run_calendar(test, root)
        if args.actor:
            day13 = b"Robo penultimate cold Circle" if args.actor == "robo" else b" day 13 updates="
            milestones = [day13, b"Verified day 13 -> 14,",
                          b"Continue opened the departed room and word memo, then returned to the title"]
            milestones.extend([b"GAME75 mode 1 wrote day 14", b"Extended day 23 ran event 4",
                               b"Event 5 ended the extended stay", b"Continue opened the departed room"])
            actor = ("toro", "robo", "usagi", "inu", "kaeru").index(args.actor)
            status = run_case(test, root, f"--{args.actor}-final-day", milestones=milestones,
                              ending_actor=actor)
            if not status:
                require(snapshot(root / "savedata" / SLOT).keys() == set(FILES),
                        "The farewell did not leave a complete save")
            return status
        return run_case(test, root, "--toro-ending-linked", ending_actor=0)


if __name__ == "__main__":
    raise SystemExit(main())
