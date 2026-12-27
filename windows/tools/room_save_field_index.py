"""Verify the native field test's slot annotations against each complete local KSC."""
import argparse
from hashlib import sha256
from pathlib import Path
import re

from extract_bpar import BparArchive
from iso_reader import open_iso, require
from ksc_format import parse_code
from native_code_inventory import ACTORS, read_script_index
from room_game_inventory import game_bindings


def field_layout(data):
    sites = game_bindings(data)
    rows = {r["code_offset"]: r for r in parse_code(data)}

    def operand(pc, opcode, expected=None):
        row = rows.get(pc)
        require(row is not None and row["opcode"] == opcode, f"Unexpected command at {pc:X}")
        value = int.from_bytes(data[row["offset"] + 1:row["end"]], "little")
        require(expected is None or value == expected, f"Unexpected operand at {pc:X}")
        return value

    def wrapper(service):
        calls = [pc for pc, selector in sites.items() if selector == service]
        require(len(calls) == 1, f"Expected a single GAME{service} call")
        pc = calls[0]
        operand(pc - 18, 0x4E, 27 << 16)  # local array 0, 27 cells
        operand(pc - 13, 0x91, 0)
        call = operand(pc - 10, 0x20)
        require(call & 255 == 1, "The field builder must take one argument")
        operand(pc - 5, 0x80, service)
        operand(pc - 3, 0x91, 0)
        return pc, call >> 8

    save, start = wrapper(46)
    load, other = wrapper(47)
    require(start == other, "Save and load use different field builders")
    operand(start, 0x30, 2)
    operand(start + 2, 0x91, 1)
    operand(start + 5, 0x85)
    operand(start + 6, 0x51)

    # Each store takes array 0 and the post-incremented index in local 1.
    def destination(pc):
        operand(pc, 0x90, 0)
        operand(pc + 3, 0x91, 1)
        operand(pc + 6, 0x52)
        operand(pc + 7, 0xF5)

    destination(start + 15)
    operand(start + 23, 0x81, 2004)
    operand(start + 26, 0x80, 11)
    operand(start + 28, 0x80, 16)
    operand(start + 30, 0x85)
    operand(start + 31, 0x85)
    operand(start + 32, 0x8B, (5 << 8) | 9)
    operand(start + 35, 0x89)
    operand(start + 36, 0x51)
    globals_ = []
    pc = start + 37
    for _ in range(26):
        destination(pc)
        globals_.append(operand(pc + 8, 0x95))
        operand(pc + 11, 0x51)
        pc += 12
    operand(pc, 0x31)
    require(len(set(globals_)) == 26, "Duplicate global in actor graph")
    return save, load, start, globals_


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    pinned = read_script_index(here.parent)
    source = (here / "room_save_field_test.inc").read_text(encoding="utf-8")
    fields = re.findall(r'^\s*field\((\d+),(0x[0-9a-f]+),"([^"]+)",', source, re.MULTILINE)
    require([int(i) for i, _, _ in fields] == list(range(1, 27)) and len({role for _, _, role in fields}) == 26,
            "Expected one distinct native test role per global")
    # The dictionary is laid out before the second block of actor-specific globals.
    layouts = (("NEKO", 0, 0), ("ROBO", 0, 8), ("USAGI", 1, 9), ("INU", 1, 25), ("KAERU", 4, 4))
    with open_iso(args.game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP") as media:
        root = BparArchive(media, alignment=2048)
        for actor, (key, dictionary_delta, other_delta) in zip(ACTORS, layouts, strict=True):
            pack = BparArchive(root.payload(root.by_name(f"KS{key}.BPM")))
            script = pack.payload(pack.by_name(f"{key}.KSC"))
            data = script.read(0, script.size)
            require(sha256(data).hexdigest() == pinned[actor]["sha256"], f"Wrong script for {actor}")
            save, load, builder, globals_ = field_layout(data)
            for (slot, address, role), actual in zip(fields, globals_, strict=True):
                delta = dictionary_delta if slot == "1" else other_delta
                require(int(address, 16) + delta == actual, f"{actor} root[{slot}] differs for {role}")
            print(f"Save layout {actor} builder={builder:X} GAME46={save:X} GAME47={load:X} "
                  f"fields={len(globals_)} version=2004-11-16")


if __name__ == "__main__":
    main()
