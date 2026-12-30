"""Exercise the travelling gift, its cancellation and cold inventory from separate rooms."""
import argparse
import hashlib
import struct
import os
from pathlib import Path
from tempfile import TemporaryDirectory

from stay_installations import installation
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


def check_souvenir(root, package, room, donor, receipt, choice, toro):
    with installation(root, package, "cold-") as cold:
        run(room, cold, "--session-away-cold", donor, choice)
        require(not (cold / "savedata").exists(), "Viewing the inventory wrote a new slot")
    with installation(root, package, "placed-") as placed:
        run(room, placed, "--session-away-place", donor, choice)
        active, mounted, attached = copy_slot(placed, root / "model" / SLOT)
        require(attached != receipt, "Placing the souvenir did not save its model")
        with installation(root, package, "stored-") as stored:
            run(room, stored, "--session-away-store", mounted, choice)
            require(attached == snapshot(active) == snapshot(mounted), "Storing changed the mounted source")
            restored = snapshot(stored / "savedata" / SLOT)
            require(restored.keys() == receipt.keys() and restored != attached,
                    "Storing the souvenir did not update a complete slot")
        if toro:
            for command in (0, 15, 16):
                with installation(root, package, "roof-") as trip:
                    run(room, trip, "--session-trip-inventory", mounted, command)
                    require(snapshot(trip / "savedata" / SLOT).keys() == attached.keys(),
                            "The outing action did not write the whole slot")
                    require(attached == snapshot(active) == snapshot(mounted),
                            "Opening the bag on the roof changed the source slot")


def gift_visits(package, room, actor, toro):
    """Keep the original, answer and placed donors only while their copies are being used."""
    with TemporaryDirectory(prefix="outing-gift-", dir=package.parent) as directory:
        root = Path(directory)
        with installation(root, package, "initial-") as initial:
            if toro:
                run(toro, initial, "lesson", "before")
            else:
                name = ("", "robo-initial", "usagi", "inu", "kaeru")[actor]
                run(room, initial, f"--{name}-save")
            source, donor, before = copy_slot(initial, root / "input" / SLOT)
            if actor == 1:
                with installation(root, package, "moving-") as moving:
                    run(room, moving, "--robo-moving-contact", donor)
                    require(before == snapshot(source) == snapshot(donor) and not (moving / "savedata").exists(),
                            "Moving contact wrote a slot or modified the donor")
            for choice in range(3):
                with TemporaryDirectory(prefix=f"answer-{choice}-", dir=root) as branch:
                    folder = Path(branch)
                    with installation(folder, package, "story-") as story:
                        run(room, story, "--session-away-threshold", donor, choice)
                        require(before == snapshot(source) == snapshot(donor), "An input save changed")
                        saved, copy, receipt = copy_slot(story, folder / "slot" / SLOT)
                        if choice:
                            check_souvenir(folder, package, room, copy, receipt, choice, toro)
                        require(receipt == snapshot(saved) == snapshot(copy), "An outing save changed on reload")
                require(before == snapshot(source) == snapshot(donor), "A branch changed the input save")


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
    gift_visits(package, room, args.actor, args.toro.resolve(strict=True) if args.toro else None)
    who = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")[args.actor]
    print(f"{who} outing gift completed both answers, two cold inventory visits and one declined lesson")


if __name__ == "__main__":
    main()
