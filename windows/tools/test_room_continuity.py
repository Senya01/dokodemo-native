"""Follow one actor through sustained room use, two saves, a new day and a cold boot."""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from test_room_contact_save import check
from test_slot_recovery import FILES, SLOT, require, snapshot


def session(test, install, previous, next_day, minutes):
    source = previous / "savedata" / SLOT
    saved = snapshot(source)
    require(saved.keys() == set(FILES), "Missing a file in the source slot")
    donor = install / "input" / SLOT
    shutil.copytree(source, donor)
    number = 1 if next_day else 12
    mode = "--session-next-day" if next_day else "--session-repeat"
    result = subprocess.run([test, install, mode, donor, str(number), "-1", str(minutes)],
                            creationflags=subprocess.CREATE_NO_WINDOW, timeout=1800,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    sys.stdout.buffer.write(result.stdout)
    sys.stdout.buffer.flush()
    require(result.returncode == 0, f"{mode} exited 0x{result.returncode:08X}")
    require(snapshot(donor) == snapshot(source) == saved, f"{mode} changed its source slot")
    activity = re.findall(rb"^After contact (\d+) activity \d+ command \d+\r?$", result.stdout, re.M)
    require(list(map(int, activity)) == list(range(1, number + 2)), "Missing activity after contact or cancelled lesson")
    require(b"After save day %d " % (2 if next_day else 1) in result.stdout, "Missing saved day")
    require(snapshot(install / "savedata" / SLOT).keys() == set(FILES), "Incomplete destination slot")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(1, 5))
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    test, package = (p.resolve(strict=True) for p in (args.test, args.package))
    with TemporaryDirectory(prefix="room-continuity-", dir=package.parent) as temp:
        start, same, later, boot = [Path(temp) / phase for phase in ("start", "same", "later", "boot")]
        for install in (start, same, later, boot):
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
        word = check(test, start, "--contact-save-write", b"saved_contact_word", args.actor)
        session(test, same, start, False, 12 if args.actor == 1 else 0)
        session(test, later, same, True, 0)
        source = later / "savedata" / SLOT
        before = snapshot(source)
        restored = boot / "savedata" / SLOT
        shutil.copytree(source, restored)
        require(check(test, boot, "--contact-save-read", b"loaded_contact_word", args.actor) == word,
                "The word did not survive both sessions")
        require(snapshot(restored) == snapshot(source) == before, "Cold memo verification changed the slot")
        print("Verified 12 room contacts, diary timer, next-day contact, System saves and cold lesson")


if __name__ == "__main__":
    main()
