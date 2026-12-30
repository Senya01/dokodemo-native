"""Bound the actor states reachable using only the autonomous rows of one scene."""

import argparse
import hashlib
import mmap
import os
import re
from pathlib import Path
import struct
import subprocess
import sys

from extract_bpar import BparArchive
from iso_reader import Region, require
from model_formats import parse_asc
from package_room_activity_selector import project_activity_rows


ACTORS = ("NEKO", "ROBO", "USAGI", "INU", "KAERU")
WIDTH = {0x8000: 1, 0x8001: 2, 0x8010: 3, 0x8020: 2, 0x8021: 1, 0x8030: 3,
         0x8031: 1, 0x8040: 2, 0x8041: 1, 0x8042: 1, 0x8043: 1}


def packed_commands(data, blocks, ids):
    """Require the original control words for each packed command."""
    require(data[:4] == b"CSA5" and len(data) % 4 == 0, "Invalid companion command header")
    words = struct.unpack_from(f"<{len(data) // 4 - 1}I", data, 4)
    start = 3 + words[2]
    count = words[start]
    cursor = start + 1
    packed = set()
    for _ in range(count):
        command, length = words[cursor:cursor + 2]
        cursor += 2
        require(command in blocks and command not in packed and
                words[cursor:cursor + length] == tuple(blocks[command]), "Different ASC command in package")
        cursor += length
        packed.add(command)
    require(words[cursor] == len(ids) and words[cursor + 1:cursor + 1 + len(ids)] == tuple(sorted(ids))
            and ids <= packed, "Changed activity command set")
    return packed


def effects(blocks):
    """Find every possible assignment, even one in a path the actor never completes."""
    links, assignments = {}, {}
    for command, words in blocks.items():
        links[command] = set()
        assignments[command] = set()
        cursor = 0
        while cursor < len(words):
            op = words[cursor]
            require(op in WIDTH and cursor + WIDTH[op] <= len(words), "Unrecognized ASC layout")
            if op == 0x8030:
                field, value = words[cursor + 1:cursor + 3]
                require(field <= 11, "Unrecognized actor parameter")
                if field in (0, 5):
                    require(field != 0 or value < 16, "Unknown posture mask")
                    assignments[command].add((field, value))
            elif op == 0x8001:
                child = words[cursor + 1]
                require(child in blocks, "Missing ASC continuation")
                links[command].add(child)
            cursor += WIDTH[op]
            if op == 0x8000:
                break
        require(cursor > 0 and op == 0x8000, "Missing ASC stop")
    # Include assignments on either side of a jump, in any loop iteration.
    changed = True
    while changed:
        changed = False
        for command, children in links.items():
            previous = len(assignments[command])
            for child in children:
                assignments[command].update(assignments[child])
            changed |= previous != len(assignments[command])
    return links, assignments


def classify(rows, assignments):
    """Compute an upper bound, ignoring weights, time, mood, TV and correlations."""
    labels = ["?"] * len(rows)
    for scene in range(20):
        # The idle test actor starts at (+50, +58) = (1, 0). Travel can
        # also supply posture 0 or 1. The selector may ignore +58 and use 0.
        poses, previous = 0b11, {0}
        local = [(i, row[1], row[2], row[3]) for i, row in enumerate(rows) if row[0] == scene]
        changed = True
        while changed:
            changed = False
            for index, command, need, mask in local:
                if labels[index] == "R" or need not in previous or not (poses & mask):
                    continue
                labels[index] = "R"
                changed = True
                for field, value in assignments[command]:
                    if field == 0:
                        poses |= 1 << value
                    else:
                        previous.add(value)
        for index, _, need, _ in local:
            if labels[index] != "R":
                labels[index] = "V" if need not in previous else "P"
    require("?" not in labels, "Unexpected scene ID")
    return "".join(labels)


def check_absent_producer(blocks, value):
    """Check all control words, including padding and words after a stop."""
    for words in blocks.values():
        for i, word in enumerate(words):
            require(word != 0x8030 or tuple(words[i+1:i+3]) != (5, value),
                    "A command writes the missing previous activity")


def filter_summary(rows):
    """Expand each source mask directly, independent of the native selector."""
    from collections import Counter
    from itertools import product

    for scene in range(20):
        counts = Counter()
        previous = {0, None}  # None represents a value without any matching row.
        for place, _, need, *masks in rows:
            if place != scene:
                continue
            previous.add(need)
            enabled = [[i for i in range(size) if mask & (1 << i)]
                       for mask, size in zip(masks, (8, 6, 6, 2), strict=True)]
            require(all(enabled), "Activity never matches its input domain")
            counts.update((need, bits) for bits in product(*enabled))
        # Lists keyed by different previous commands share no rows.
        # Dropping the previous value changes the list if either has any row.
        reset = {bits for prev, bits in counts if not prev}
        changed = len(reset) * (len(previous) - 1) + sum(
            1 for prev, bits in counts if prev and bits not in reset)
        inputs = len(previous) * 8 * 6 * 6 * 2
        yield scene, len(previous), inputs, len(counts), sum(counts.values()), max(counts.values()), changed


def original(game, actor):
    species = ACTORS[actor]
    name = "toro" if actor == 0 else species.lower()
    directory = game / "assets/game/post-profile"
    path = game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP"
    with path.open("rb") as src, mmap.mmap(src.fileno(), 0, access=mmap.ACCESS_READ) as media:
        root = BparArchive(Region(media), alignment=2048)
        shared = BparArchive(root.payload(root.by_name("DATA.BPM")))
        points = shared.payload(shared.by_name("SEQ/SEQUENCE_COORD.BIN"))
        coordinates = points.read(0, points.size)
        pack = BparArchive(root.payload(root.by_name(f"KS{species}.BPM")))
        script = pack.payload(pack.by_name(f"{species}.KSC"))
        table = project_activity_rows(script.read(0, script.size), species)
        pack = BparArchive(root.payload(root.by_name(f"{species}.BPM")))
        asc = pack.payload(pack.by_name(f"{species}/{species}.ASC"))
        source = parse_asc(asc.read(0, asc.size))["blocks"]
    require(table == (directory / f"{name}-room-activities.bin").read_bytes(), "Different activity table")
    rows = list(struct.iter_unpack("<7H", table[8:]))
    ids = {row[1] for row in rows}
    blocks = {i: block["words"] for i, block in enumerate(source, 1)}
    packed = packed_commands((directory / f"actor-{actor}.ascbin").read_bytes(), blocks, ids)
    links, assignments = effects(blocks)
    require(all(children <= packed for i, children in links.items() if i in packed),
            "An ASC transfer leaves the command bank")
    labels = classify(rows, assignments)
    require(306 in packed and (0, 3) in assignments[306], "Missing seated setup")
    check_absent_producer(blocks, 62)
    separate, setups = [], []
    # Walk in scene order, preserving the original row indices within a scene.
    for i, row in sorted(enumerate(rows), key=lambda x: x[1][0]):
        scene, command, need, mask = row[:4]
        if labels[i] == "P":
            require(scene != 0 and command == 309 and not need and mask == 8, "Unexpected seated row")
            setups.append(f"Activity setup {i} {scene} 306 0 3 {command}".encode())
        elif need == 62:
            require(scene == 7 and labels[i] == "V", "Unexpected row without a producer")
            separate.append(f"Activity separate {i} {scene} {need} {command}".encode())
        elif labels[i] == "V":
            producers = [code for code, changes in assignments.items() if (5, need) in changes]
            require(len(producers) == 1 and producers[0] in packed, "Missing or ambiguous predecessor")
            code = producers[0]
            words = blocks[code]
            require(len(words) >= 14, "Truncated predecessor")
            point = words[8]
            expected = (0x8030, 5, 0, 0x8030, 0, 1, 0x8030, 4, point, 0x8030, 5, need, 0x8031, 0x8000)
            require(tuple(words[:14]) == expected and mask == 2, "Unexpected walk to previous activity")
            x, y = struct.unpack_from("<ii", coordinates, point * 8)
            setups.append(f"Activity setup {i} {scene} {code} {need} 1 {command} {x} {y}".encode())
    require(len(separate) == 4, "Changed activity rows without a producer")
    links = [f"{scene}.{command}" for scene, command, *_ in rows]
    return labels, len(blocks), len(packed), setups, separate, list(filter_summary(rows)), links, rows


def check_mood_paths(rows, lines):
    """Match every controlled play to its own KSC mood mask and backgrounds."""
    starts = {}
    seen = set()
    for line in lines:
        if not line.startswith(b"Activity moods "):
            continue
        _, _, index, command, source, *played = line.split()
        i = int(index)
        require(0 <= i < len(rows) and i not in seen, "Unknown or repeated mood row")
        seen.add(i)
        scene, actor_command, previous, _, _, moods, _ = rows[i]
        require(command == str(actor_command).encode() and source == (b"S" if previous == 62 else b"L"),
                "Wrong mood command or setup")
        expected = [n for n in range(6) if moods & (1 << n)]
        require(len(expected) == len(played) and played, "Wrong number of mood trials")
        for mood, cell in zip(expected, played, strict=True):
            actual, release, journey = cell.split(b".")
            require(actual == str(mood).encode() and 1 <= int(release) <= 7970,
                    "Invalid mood or release time")
            plays, updates = starts.get(scene, (0, 0))
            starts[scene] = plays + 1, updates + int(release) + 30
            steps = re.findall(rb"([TWD])([0-9]+)", journey)
            require(len(steps) == (3 if scene else 1) and b"".join(k+n for k, n in steps) == journey,
                    "Wrong backgrounds for mood")
            for kind, ticks in steps:
                low, high = (0, 256) if kind == b"T" else (1, 2500)
                require(low <= int(ticks) <= high, "Invalid approach time")
    require(len(seen) == len(rows), "Incomplete activity moods")
    return starts


def check_camera_totals(starts, lines):
    """One position per gameplay update, including the fixed pause after readiness."""
    captured = []
    for line in lines:
        if line.startswith(b"Activity camera "):
            _, _, scene, plays, updates, *bounds = line.split()
            require(len(bounds) == 6, "Incomplete activity camera bounds")
            captured.append((int(scene), int(plays), int(updates)))
    require(captured == [(scene, *starts[scene]) for scene in sorted(starts)],
            "Camera samples do not cover the activity updates")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("game", type=Path)
    parser.add_argument("actor", type=int, choices=range(len(ACTORS)))
    args = parser.parse_args()
    require(os.name == "nt" and os.environ.get("DOKODEMO_TEST_AUDIO") == "null",
            "Windows and the null sound sink are required")
    labels, commands, packed, setups, separate, filters, links, rows = original(args.game, args.actor)
    run = subprocess.run([args.executable.resolve(), args.game, "--scene-jobs", str(args.actor)],
                         creationflags=subprocess.CREATE_NO_WINDOW, timeout=600,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    lines = run.stdout.splitlines(keepends=True)
    for line in lines:
        if not line.startswith(b"Activity classes "):
            sys.stdout.buffer.write(line)
    sys.stdout.buffer.flush()
    require(run.returncode == 0, "Actor walk failed")
    check_camera_totals(check_mood_paths(rows, lines), lines)
    expected = [("Activity filters " + " ".join(map(str, row))).encode() for row in filters]
    require([line for line in run.stdout.splitlines() if line.startswith(b"Activity filters ")] == expected,
            "Incomplete activity filters or different candidate distribution")
    require([line for line in run.stdout.splitlines() if line.startswith(b"Activity setup ")] == setups,
            "Missing activity selection from a prepared actor")
    require([line for line in run.stdout.splitlines() if line.startswith(b"Activity separate ")] == separate,
            "Missing isolated activity or predecessor check")
    actual = [line for line in run.stdout.splitlines() if line.startswith(b"Activity classes ")]
    require(actual == [f"Activity classes {args.actor} {labels}".encode()],
            "Observed activity paths differ from the source bound")
    for first in range(0, len(links), 32):
        print(f"Activity links {first}", *links[first:first+32])
    digest = hashlib.sha256(labels.encode("ascii")).hexdigest()
    print(f"Activity proof actor {args.actor} scripts {commands} packed {packed} rows {len(labels)} "
          f"linked {labels.count('R')} posture {labels.count('P')} prior {labels.count('V')} classes {digest}")


if __name__ == "__main__":
    main()
