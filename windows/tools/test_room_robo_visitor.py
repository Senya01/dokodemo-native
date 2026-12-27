"""Reach ROBO 35023 by ordinary contacts after a saved local phone visit."""

import argparse
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_slot_recovery import FILES, SLOT, require, snapshot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("room", type=Path)
    parser.add_argument("package", type=Path)
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    room, package = args.room.resolve(strict=True), args.package.resolve(strict=True)
    with TemporaryDirectory(prefix="robo-visitor-", dir=package.parent) as directory:
        def install(label):
            target = Path(directory) / label
            shutil.copytree(package / "assets", target / "assets", copy_function=os.link)
            return target

        def session(label, parent, mode, marker, *options):
            target = install(label)
            source, slot, before = copy_slot(parent, target / "input" / SLOT)
            lines = run(room, target, "--session-" + mode, slot, *options).splitlines()
            require(lines.count(marker.encode()) == 1, f"Missing ROBO receipt for {label}")
            require(snapshot(slot) == before == snapshot(source), f"{label} changed its input slot")
            after = snapshot(target / "savedata" / SLOT)
            require(after.keys() == set(FILES), f"Incomplete System save for {label}")
            return target

        initial = install("initial")
        run(room, initial, "--contact-save-write", 1)
        pending = session("pending", initial, "phone-question",
                          "Phone request actor 1 choices 4 fields 140 unchanged cards 100")
        for reply, shared in (("phone", 1), ("phone-private", 0)):
            visit = session("visit-" + reply, pending, "first-visitor",
                            f"Phone visit actor 1 reply {reply} row 601 mask 2 editors {shared} "
                            f"reviews {shared} refusals {1 - shared} fields 140", reply)
            message = "350de" if shared else "3a21e"
            report = session("call-" + reply, visit, "robo-visitor",
                             f"Robo visitor reply {reply} row 601 eligible {shared} report 1168f "
                             f"dispatcher 5bdb8 topic 35023 message {message} answers {2 * shared} "
                             f"attempts {2 - shared} usage {1 + shared} contacts 2 save 1", reply)
            session("cold-" + reply, report, "robo-visitor-cold",
                    f"Robo visitor reload reply {reply} cards 100 questions 20 contacts 0 save 1", reply)
    print("Verified ROBO 35023 after shared and withheld local phone replies in eight processes")


if __name__ == "__main__":
    main()
