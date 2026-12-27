"""Earn the ten-day extension with one companion in 25 independent processes."""

import argparse
import os
from pathlib import Path
from tempfile import TemporaryDirectory

from test_companion_stay import ACTORS, milestones as ordinary_milestones
from test_slot_recovery import require
from test_toro_earned_stay import launch


# First-answer paths through each script's five calendar callbacks.
# The extension decision itself is made by event 3 from the real save.
# Event order is 2 (day 13), 3 and 6 (day 14), 4 (day 23), 5 (day 24).
ANSWERS = {
    ACTORS["robo"]: (5, 2, 2, 2, 1),
    ACTORS["usagi"]: (12, 1, 6, 6, 2),
    ACTORS["inu"]: (5, 1, 1, 3, 5),
    ACTORS["kaeru"]: (2, 0, 2, 5, 1),
}


def snapshot_marker(actor, day):
    flags = 63 if day == 24 else 31 if day == 23 else 15 if day >= 14 else 3 if day == 13 else 1
    limit = 0 if day == 24 else 24 if day >= 14 else 14
    pages = 6 if day == 24 else 5 if day >= 14 else 4
    contacts = 435 if day >= 23 else 434 if day >= 14 else 433 if day == 13 else 432
    return (f"Earned snapshot actor {actor} day {day} flags {flags} contacts {contacts} "
            f"pages {pages} limit {limit}").encode()


def credits(actor, mode, answers):
    stamp = " at update " if mode == 1 else " update "
    for event in ("farewell-cover-closed", "farewell-save-written", "farewell-save-acknowledged",
                  "scheduled-farewell-complete"):
        yield (event + stamp).encode()
    if mode == 1:
        yield f"Farewell choices {answers}, ".encode()
    else:
        yield f"Extended final choices={answers} farewell motions=2".encode()
    yield (f"Staff actor {actor} mode {mode} music 4 rows 166 ticks 6690 samples 6 "
           "last 165 hold 6597 wipe 36 title 0 ").encode()


def milestones(actor, day, revisit):
    if revisit:
        yield snapshot_marker(actor, 24)
        yield b"Continue opened the departed room and word memo, then returned to the title"
        yield snapshot_marker(actor, 24)
        yield f"After Continue actor {actor} farewell day 24 active -1 elapsed 0".encode()
        return
    if day == 1:
        yield from ordinary_milestones(actor, day, False)
        return
    if day <= 12:
        lessons = 41 if day == 12 else 39
        words = (day - 2) * 39 + lessons
        yield (f"Earned stay actor {actor} day {day} lessons {lessons} contacts {words + 1} "
               f"words {words} pages {min(day, 4)} frames ").encode()
        yield b" saves 1"
        return

    visit, farewell, reunion, eve, final = ANSWERS[actor]
    yield snapshot_marker(actor, day - 1)
    if day == 13:
        yield (f"Companion visit actor {actor} day 13 event 2 callbacks 1 choices {visit} "
               "returns 1 cues 1 confirms 1 frames ").encode()
    elif day == 14:
        yield from credits(actor, 1, farewell)
        yield f"Extended actor {actor} day 14 limit 24 restores 2 event 6 answers {reunion} diary 1 ".encode()
        yield f"Live save actor {actor} day 14 limit 24 flags 15 diary 7 manual 1 cold 1 replay 0 pending 1".encode()
        yield b"GAME75 mode 1 wrote day 14 with a 24-day limit and cold room continuation"
    elif day <= 22:
        yield f"Linked stay day {day} resumed, started ASC ".encode()
    elif day == 23:
        yield f"Extended day 23 ran event 4 with {eve} answers, then saved".encode()
    else:
        yield from credits(actor, 2, final)
        yield f"Endcard actor {actor} cues 13 14 reveal 36 held 48 cross 50 confirm 52 closed 87 images 4 title 1".encode()
        yield b"Event 5 ended the extended stay, wrote a protected slot and selected the cold title"
    yield snapshot_marker(actor, day)
    yield f"Earned story actor {actor} day {day} words 431 previous {day - 1} complete 1".encode()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("--actor", choices=ACTORS, required=True)
    args = parser.parse_args()
    require(os.name == "nt" and os.environ.get("DOKODEMO_TEST_AUDIO") == "null",
            "The Windows companion stay needs the silent audio backend")
    package = args.package.resolve(strict=True)
    with TemporaryDirectory(prefix=f"{args.actor}-earned-", dir=package.parent) as tmp:
        launch(args.test.resolve(strict=True), package, Path(tmp),
               actor=ACTORS[args.actor], milestones=milestones)


if __name__ == "__main__":
    main()
