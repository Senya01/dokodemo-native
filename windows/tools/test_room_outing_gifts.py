"""Exercise the travelling gift, its cancellation and cold inventory from separate rooms."""
import argparse
import hashlib
import struct
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from test_room_reading_slots import copy_slot, run
from test_room_text import check
from test_slot_recovery import SLOT, require, snapshot


def check_effects(package):
    # A separate rational interpolation of the two source notes gives this
    # mono digest before the live SE setting or Windows channel conversion.
    raw = (package / "assets" / "audio" / "room-effects.bin").read_bytes()
    require(raw[:4] == b"RSE2" and hashlib.sha256(raw[:-32]).digest() == raw[-32:],
            "Unverified effect bank")
    expected = {(1, 5): (44100, 3274, 50416), (2, 8): (22050, 1814, 7308),
                (4, 9): (22050, 2519, 23632), (4, 10): (22050, 2519, 22372)}
    pos = 8
    for _ in range(struct.unpack_from("<I", raw, 4)[0]):
        bank, group, seq, hz, gain, frames = struct.unpack_from("<6I", raw, pos)
        pos += 24
        end = pos + 2 * frames
        require(end <= len(raw) - 36, "Truncated effect samples")
        if bank == 5 and (group, seq) in expected:
            require((hz, gain, frames) == expected.pop((group, seq)) and any(raw[pos:end]),
                    "Unexpected outing note or level")
            if (group, seq) == (1, 5):
                require(hashlib.sha256(raw[pos:end]).hexdigest() ==
                        "2d429998454d953687a95afb04e016414e25865d5fee3d41fcad7b27b7ecae78",
                        "Two-note outing mix changed")
        pos = end
    require(not expected, "The room bank is missing outing effects")
    print("Room effects 4 present, dual note 50416 frames matched before SE gain", flush=True)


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
    check_effects(package)
    if args.actor:
        check(package, talk, False, actor_gifts=args.actor)
    else:
        check(package, talk, False, outing_gifts=True)
    with TemporaryDirectory(prefix="outing-gift-", dir=package.parent) as directory:
        root = Path(directory)

        def install(phase):
            path = root / phase
            shutil.copytree(package / "assets", path / "assets", copy_function=os.link)
            return path

        initial = install("initial")
        if args.toro:
            run(args.toro.resolve(strict=True), initial, "lesson", "before")
        else:
            name = ("", "robo-initial", "usagi", "inu", "kaeru")[args.actor]
            run(room, initial, f"--{name}-save")
        source, donor, before = copy_slot(initial, root / "input" / SLOT)
        for choice in range(3):
            story = install(f"answer-{choice}")
            run(room, story, "--session-away-threshold", donor, choice)
            require(before == snapshot(source) == snapshot(donor), "An input save changed")
            saved, copy, receipt = copy_slot(story, root / f"slot-{choice}" / SLOT)
            if choice:
                cold = install(f"cold-{choice}")
                run(room, cold, "--session-away-cold", copy, choice)
                require(not (cold / "savedata").exists(), "Viewing the inventory wrote a new slot")
                placed = install(f"placed-{choice}")
                run(room, placed, "--session-away-place", copy, choice)
                active, donor2, attached = copy_slot(placed, root / f"model-{choice}" / SLOT)
                require(attached != receipt, "Placing the souvenir did not save its model")
                stored = install(f"stored-{choice}")
                run(room, stored, "--session-away-store", donor2, choice)
                require(attached == snapshot(active) == snapshot(donor2), "Storing changed the mounted source")
                restored = snapshot(stored / "savedata" / SLOT)
                require(restored.keys() == receipt.keys() and restored != attached,
                        "Storing the souvenir did not update a complete slot")
                if args.actor == 0:
                    for command in (0, 15, 16):
                        trip = install(f"roof-{choice}-{command}")
                        run(room, trip, "--session-trip-inventory", donor2, command)
                        require(snapshot(trip / "savedata" / SLOT).keys() == attached.keys(),
                                "The outing action did not write the whole slot")
                        require(attached == snapshot(active) == snapshot(donor2),
                                "Opening the bag on the roof changed the source slot")
            require(receipt == snapshot(saved) == snapshot(copy), "An outing save changed on reload")
    who = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")[args.actor]
    print(f"{who} outing gift completed both answers, two cold inventory visits and one declined lesson")


if __name__ == "__main__":
    main()
