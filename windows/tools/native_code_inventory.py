"""Inventory BOOT dispatch slots and native Windows compilation units."""
from hashlib import sha256
import json
from pathlib import Path
import re
import struct


ROOM = "src/gameplay/room_talk_state.cpp"
BOOT_SHA256 = "2b361beb4c55e08af2828713861429e768a1140f284a11f606fba5f580cd483c"
# Original BOOT v1.01 dispatch tables. The offsets, hashes and default
# targets are recorded in research/code/ksc_dispatch.json and ksc_builtins.json.
TABLES = (
    ("KSC opcodes", 918072, 254, 0x6B9B8,
     "90ec2f37500d83a9429e0f04d733fc2ef89064d7cd57226e30b3e043f10008ec"),
    ("KSC built-ins", 916952, 241, 0x685C4,
     "e1ac97815745b2860ff91e4d88bc992a9d730a4d90583e8fa305afbb87d8d931"),
)
CPP_TEXT = re.compile(r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'""", re.DOTALL)
NUMBER = r"(0[xX][0-9a-fA-F]+|[0-9]+)"


ACTORS = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")
SCRIPT_INDEX = "376181014e44c5d7386b95679077806733bdabc64947ff216ce5cbdc19f2755c"


def read_script_index(root):
    data = json.loads((root / "docs/native-actor-scripts.json").read_bytes())
    encoded = json.dumps(data, sort_keys=True, separators=(",", ":")).encode("ascii")
    if set(data) != set(ACTORS) or sha256(encoded).hexdigest() != SCRIPT_INDEX:
        raise ValueError("Actor script index has changed. Check all five original KSC files.")
    return data


# Cross-links describe measured routes. They do not count as direct comparisons.
SERVICE_NOTES = {
    41: ("post_profile", "This branch checks the gift slot. The room controller opens the inventory.",
         ["game-toro-outing-gifts"]),
    49: ("room_record_exchange", "An approved peer is required for the card exchange. These sessions use loopback.",
         ["game-peer-card", "game-seam-links"]),
    50: ("room_messages", "The card route reads the received owner and nickname for the diary.",
         ["game-card-diary", "game-peer-card"]),
    71: ("room_notebook_diary", "The daily entry is committed by the room controller and diary bank.",
         ["game-calendar-diary", "game-toro-diary-evening"]),
    75: ("room_credits", "The last-day caller selects credits, an extended stay or the closing illustration.",
         ["game-toro-ending", "game-end-card"]),
}


def room_handlers(root):
    source = (root / ROOM).read_text(encoding="utf-8")
    source = CPP_TEXT.sub(lambda m: re.sub(r"[^\n]", " ", m[0]), source)
    start = source.index("void RoomTalkState::Execute(")
    source = source[:source.index("void RoomTalkState::FinishWordEntry(", start)]
    switch = re.search(r"\bswitch\s*\(op\)\s*(?=\{)", source[start:])
    if switch is None:
        raise ValueError("Room opcode dispatcher not found")
    begin = start + switch.end()
    depth = 0
    cases = {}
    builtin_chunk = None
    previous = None
    for match in re.finditer(r"[{}]|\bcase\s+" + NUMBER + r"\s*:|\bdefault\s*:", source[begin:]):
        token = match[0]
        if token == "{":
            depth += 1
        elif token == "}":
            depth -= 1
            if depth == 0:
                break
        elif depth == 1:
            if previous == 0x8B:
                builtin_chunk = (cases[previous][1], begin + match.start())
            previous = int(match[1], 0) if match[1] else None
            if previous is not None:
                if previous in cases:
                    raise ValueError(f"Duplicate room opcode {previous:#x}")
                cases[previous] = (source.count("\n", 0, begin + match.start()) + 1, begin + match.end())
    if depth != 0 or not builtin_chunk:
        raise ValueError("Room dispatcher or builtin case lacks a closing boundary")

    lo, hi = builtin_chunk
    builtin_lines = {}
    game_lines = {}
    for pattern, index in (
        (r"\bif\s*\(\s*id\s*==\s*" + NUMBER, builtin_lines),
        (r"\bservice\.data\s*==\s*" + NUMBER, game_lines),
    ):
        for match in re.finditer(pattern, source[lo:hi]):
            index.setdefault(int(match[1], 0), set()).add(1 + source.count("\n", 0, lo + match.start()))
    return (
        {index: [line] for index, (line, _) in cases.items()},
        {index: sorted(lines) for index, lines in builtin_lines.items()},
        {index: sorted(lines) for index, lines in game_lines.items()},
    )


def dispatch_group(boot, spec, native):
    title, offset, count, default, digest = spec
    raw = boot[offset:offset + count * 4]
    if sha256(raw).hexdigest() != digest:
        raise ValueError(f"Unexpected BOOT table at file offset {offset:#x}")
    entries = dict(enumerate(struct.unpack(f"<{count}I", raw)))
    active = {key: dest for key, dest in entries.items() if dest != default}
    if native.keys() - active.keys():
        raise ValueError(f"Native IDs outside original active slots: {sorted(native.keys() - active.keys())}")
    items = [
        {"label": f"0x{key:02X}", "target": f"0x{dest:08X}", "source": ROOM, "lines": native.get(key, [])}
        for key, dest in active.items()
    ]
    return {"title": title, "kind": "dispatch", "items": items, "slots": count, "fallback": count - len(active)}


def compilation_groups(root):
    manifests = (("dokodemo-core", "src/core-sources.txt"), ("dokodemo-win32", "src/windows-sources.txt"),
                 ("dokodemo-game", "src/game-sources.txt"))
    groups = []
    seen = set()
    for name, path in manifests:
        paths = (root / path).read_text(encoding="utf-8").splitlines()
        if not paths:
            raise ValueError(f"{path}: empty source list")
        families = {}
        for entry in paths:
            source = Path(entry)
            if (not source.is_relative_to("src") or source.suffix != ".cpp" or
                    source.as_posix() != entry or ".." in source.parts or not (root / source).is_file()):
                raise ValueError(f"{path}: invalid source {entry}")
            if entry.casefold() in seen:
                raise ValueError(f"Source appears twice in game targets: {entry}")
            seen.add(entry.casefold())
            family = source.parts[1] if len(source.parts) > 2 else "src"
            families.setdefault(family, []).append({"label": source.name, "source": entry})
        groups.extend({"title": name if name=="dokodemo-game" else f"{name} / {family}",
                       "target": name, "kind": "files", "items": items}
                      for family, items in sorted(families.items()))
    return groups


# These bytes occupy the default BOOT target. Keep the active jump-table
# census separate from bytes decoded by the five actor scripts.
DEFAULT_BYTES = {
    0x08: "One byte after the three-local prologue in each script. BOOT continues at the first local load. The native test checks the next byte, parent frame and spawned script.",
    0x03: "One byte after the single-local prologue in each script. BOOT continues at the integer literal. The test verifies both isolated and spawned execution.",
    0x00: "Alignment after the terminating instruction in all five scripts. The dispatcher has a one-byte default path. The native test deliberately feeds this byte. There is no evidence that normal play executes the padding.",
}


def collect_code(root: Path, boot_path: Path | None = None):
    opcodes, builtins, game = room_handlers(root)
    defaults = {k: opcodes.pop(k) for k in DEFAULT_BYTES if k in opcodes}
    groups = []
    boot_path = boot_path or root / "assets/iso/PSP_GAME/SYSDIR/BOOT.BIN"
    if boot_path.is_file():
        boot = boot_path.read_bytes()
        if sha256(boot).hexdigest() != BOOT_SHA256:
            raise ValueError("Code coverage expects original BOOT.BIN v1.01")
        groups.extend(dispatch_group(boot, spec, native) for spec, native in zip(TABLES, (opcodes, builtins)))
    else:
        saved = json.loads((root / "docs/native-dispatch-ids.json").read_bytes())["groups"]
        for snapshot, spec, native in zip(saved, TABLES, (opcodes, builtins), strict=True):
            title, _, slots, _, _ = spec
            ids = [int(label, 16) for label in snapshot["ids"]]
            if snapshot["title"] != title or snapshot["slots"] != slots or ids != sorted(set(ids)):
                raise ValueError(f"Invalid recorded dispatch inventory for {title}")
            if any(not 0 <= key < slots for key in ids) or native.keys() - set(ids):
                raise ValueError(f"Room dispatcher IDs differ from the recorded {title} table")
            items = [{"label": f"0x{key:02X}", "source": ROOM, "lines": native.get(key, [])} for key in ids]
            groups.append({"title": title, "kind": "dispatch", "items": items,
                           "slots": slots, "fallback": slots - len(ids)})
    scripts = read_script_index(root)
    for index, field in enumerate(("opcodes", "builtins")):
        items = groups[index]["items"]
        present = {item["label"] for item in items}
        observed = set().union(*(row[field] for row in scripts.values()))
        # The default BOOT handler also occurs in the decoded stream. These
        # bytes include alignment at the end and are not extra active handlers.
        if field == "opcodes" and observed - present != {f"0x{k:02X}" for k in DEFAULT_BYTES}:
            raise ValueError("Unexpected default byte or active dispatch collision")
        for key in sorted(observed - present):
            row = {"label": key, "source": ROOM, "lines": [], "fallback": True}
            if field == "opcodes":
                slot = int(key, 16)
                if slot in defaults:
                    row.update(lines=defaults[slot], checks=["game-room-talk-state"], scope=DEFAULT_BYTES[slot])
                else:
                    row["scope"] = DEFAULT_BYTES[slot].partition(". ")[0] + ". No native handler yet."
            items.append(row)
        for item in items:
            item["sites"] = {name: scripts[name][field].get(item["label"], 0) for name in ACTORS}
    services = {int(k) for row in scripts.values() for k in row["game_services"]}
    selectors = []
    for key in sorted(services | set(game)):
        counts = {name: scripts[name]["game_services"].get(str(key), 0) for name in ACTORS}
        record = {"label": f"GAME{key}", "source": ROOM, "lines": game.get(key, []), "sites": counts}
        if key in SERVICE_NOTES:
            owner, note, checks = SERVICE_NOTES[key]
            record.update(owner=f"src/gameplay/{owner}.cpp", scope=note, checks=checks)
        selectors.append(record)
    groups.append({"title": "GAME selectors", "kind": "selectors", "items": selectors})
    return {"groups": groups + compilation_groups(root)}
