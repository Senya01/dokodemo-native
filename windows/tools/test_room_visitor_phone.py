"""Prepare one guest question and check its saved replies after a restart."""

import argparse
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_slot_recovery import FILES, SLOT, require, snapshot
from test_room_text import original_questions, trace_masks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("room", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    parser.add_argument("--toro", type=Path)
    parser.add_argument("--revise", action="store_true", help="Correct an entry or cancel before or during confirmation")
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    if (args.actor == 0) != bool(args.toro):
        parser.error("--toro applies exactly to actor 0")
    room, package = args.room.resolve(strict=True), args.package.resolve(strict=True)
    actor = args.actor
    traces = []
    with TemporaryDirectory(prefix="guest-phone-", dir=package.parent) as directory:
        def install(label):
            target = Path(directory) / label
            shutil.copytree(package / "assets", target / "assets", copy_function=os.link)
            return target

        def session(label, parent, mode, *options):
            target = install(label)
            source, slot, before = copy_slot(parent, target / "input" / SLOT)
            log = run(room, target, "--session-" + mode, slot, *options,
                      visitor_traces=traces if mode == "first-visitor" else None).splitlines()
            require(before == snapshot(slot) == snapshot(source), f"{label} changed its input slot")
            output = snapshot(target / "savedata" / SLOT)
            require(output.keys() == set(FILES), f"Incomplete save after {label}")
            return target, log

        initial = install("initial")
        if args.toro:
            run(args.toro.resolve(strict=True), initial, "lesson", "before")
        else:
            run(room, initial, "--contact-save-write", actor)
        pending, log = session("pending", initial, "phone-question")
        request = f"Phone request actor {actor} choices 4 fields 140 unchanged cards 100"
        require(log.count(request.encode()) == 1, "Missing prepared phone question")
        # Each branch starts from the same real pending question. The review
        # menu is skipped entirely when the guest cancels on the keypad.
        cases = (("phone", 1, 1, 0), ("phone-private", 0, 0, 1))
        if args.revise:
            cases = (("phone-revise", 2, 2, 0), ("phone-cancel", 1, 0, 0), ("phone-withdraw", 1, 1, 0))
        for reply, editors, reviews, refusals in cases:
            visit, log = session(reply, pending, "first-visitor", reply)
            marker = (f"Phone visit actor {actor} reply {reply} row 601 mask 2 editors {editors} "
                      f"reviews {reviews} refusals {refusals} fields 140")
            if args.revise:
                status = "corrected" if reply == "phone-revise" else "empty-string"
                marker += f" acknowledgements 1 saved {status}"
            require(log.count(marker.encode()) == 1, f"Missing card or phone response for {reply}")
            first = f"First visitor actor {actor} reply {reply} choices {7 + reviews} ".encode()
            require(sum(line.startswith(first) for line in log) == 1, f"Missing first visit for {reply}")
            _, restored = session("restore-" + reply, visit, "visitor-return", reply)
            receipt = f"Restored guest actor {actor} unchanged cards 100"
            require(restored.count(receipt.encode()) == 1, f"Lost saved guest after {reply}")
            print(f"Verified actor {actor} visitor reply {reply} across three six-file saves", flush=True)
        _, code = original_questions(package / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP", actor)
        print(trace_masks(actor, code, traces, route=65 if args.revise else 64), flush=True)


if __name__ == "__main__":
    main()
