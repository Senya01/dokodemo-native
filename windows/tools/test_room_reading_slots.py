"""Correct a learned word in a conversation and check it in another process."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from test_slot_recovery import FILES, SLOT, require, snapshot


def run(test, install, action, *args, visitor_traces=None):
    require(os.name == "nt" and os.environ.get("DOKODEMO_TEST_AUDIO") == "null",
            "Room tests require the silent Windows backend")
    if visitor_traces is not None:
        args = (*args, "--trace-guest")
    result = subprocess.run([test, install, action, *map(str, args)], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW,
                            timeout=600)
    output = result.stdout
    if visitor_traces is not None:
        lines = output.splitlines(keepends=True)
        traces = [line.rstrip(b"\r\n") for line in lines if line.startswith(b"room_trace ")]
        output = b"".join(line for line in lines if not line.startswith(b"room_trace "))
    sys.stdout.buffer.write(output)
    sys.stdout.buffer.flush()
    require(result.returncode == 0, f"{action} failed (0x{result.returncode:08X})")
    if visitor_traces is not None:
        require(len(traces) == 1, f"Expected one visitor script trace for {action}")
        visitor_traces.append(traces[0])
    return output


def copy_slot(install, target):
    slot = install / "savedata" / SLOT
    before = snapshot(slot)
    require(before.keys() == set(FILES), "The System menu must write all six files")
    shutil.copytree(slot, target)
    require(before == snapshot(target), "Incomplete slot copy")
    return slot, target, before


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    parser.add_argument("--toro", type=Path, help="title and initial room driver for Toro")
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    if (args.actor == 0) != bool(args.toro):
        parser.error("--toro applies exactly to actor 0")
    test = args.test.resolve(strict=True)
    package = args.package.resolve(strict=True)
    with TemporaryDirectory(prefix="reading-", dir=package.parent) as directory:
        root = Path(directory)
        lesson, edit, cold = (root / name for name in ("lesson", "edit", "cold"))
        for game in (lesson, edit, cold):
            shutil.copytree(package / "assets", game / "assets", copy_function=os.link)

        if args.toro:
            start = root / "start"
            shutil.copytree(package / "assets", start / "assets", copy_function=os.link)
            run(args.toro.resolve(strict=True), start, "lesson", "before")
            blank = copy_slot(start, root / "initial" / SLOT)
            run(test, lesson, "--session-toro-lesson", blank[1])
            require(blank[2] == snapshot(blank[0]) == snapshot(blank[1]), "Initial slot changed")
        else:
            run(test, lesson, "--reading-lesson-save", args.actor)
        first = copy_slot(lesson, root / "pending" / SLOT)
        run(test, edit, "--session-reading", first[1])
        second = copy_slot(edit, root / "corrected" / SLOT)
        run(test, cold, "--session-reading-cold", second[1])

        for source, copy, receipt in (first, second):
            require(receipt == snapshot(source) == snapshot(copy), "An input slot changed")
    print(f"Actor {args.actor} lesson, edit and cold memo in separate processes with two six-file transfers")


if __name__ == "__main__":
    main()
