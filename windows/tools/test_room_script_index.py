"""Verify the public script index against the player's five full local KSC files."""
import argparse
import mmap
from pathlib import Path

from extract_bpar import BparArchive
from iso_reader import Region
from ksc_format import HEADER_SIZE, validate
from native_code_inventory import ACTORS, read_script_index
from room_game_inventory import game_bindings, inventory


def verify_layout(data):
    # Independently recount the original command boundaries and switch payloads.
    header, rows, references = validate(data)
    at = HEADER_SIZE
    for row in rows:
        if row["offset"] != at or row["code_offset"] != at - HEADER_SIZE or row["end"] <= at:
            raise ValueError("Noncontiguous actor script")
        at = row["end"]
    if at != header.pool_start or at - HEADER_SIZE != header.code_size:
        raise ValueError("Actor code range mismatch")

    targets = {ref["target"] for ref in references if ref["kind"].startswith("code")}
    for op, locals_count, following in ((0x08, 3, 0x90), (0x03, 1, 0x85)):
        sites = [i for i, row in enumerate(rows) if row["opcode"] == op]
        if len(sites) != 1 or not 0 < sites[0] < len(rows) - 1:
            raise ValueError("Unexpected number or position of default bytes")
        i = sites[0]
        before, slot, after = rows[i-1:i+2]
        if (before["opcode"] != 0x30 or data[before["offset"] + 1] != locals_count or
                before["code_offset"] not in targets or slot["code_offset"] in targets or
                slot["end"] != slot["offset"] + 1 or after["opcode"] != following):
            raise ValueError("Default byte no longer follows the referenced prologue")
    padding = [i for i, row in enumerate(rows) if row["opcode"] == 0]
    if (len(padding) not in (1, 2) or padding != list(range(len(rows) - len(padding), len(rows))) or
            rows[padding[0] - 1]["opcode"] != 0x38 or header.pool_start % 4 or
            any(rows[i]["code_offset"] in targets or rows[i]["end"] != rows[i]["offset"] + 1 for i in padding)):
        raise ValueError("Expected unreferenced zero alignment after the final stop")


def verify_menu_setup(data, bindings):
    # All five programs close the room menu on entry. Only the two GAME6
    # continuations, with a companion or after departure, enable it.
    sites = [pc for pc, service in bindings.items() if service == 78]
    if len(sites) != 3:
        raise ValueError("Unexpected GAME78 site count")
    for pc, before in zip(sites, ("8006848bf002", "8006848bf002", "3001038541"), strict=True):
        prefix = bytes.fromhex(before)
        start = HEADER_SIZE + pc - 3
        flag = 0x86 if pc == sites[2] else 0x87
        if data[start-len(prefix):start+6] != prefix + bytes((0x80, 78, flag, 0x8B, 0xF0, 2)):
            raise ValueError(f"Unexpected GAME78 argument or predecessor at {pc:x}")


def verify_profile_reads(data, bindings):
    # The table loop and the later gender query use separate GAME20 calls.
    table, gender = [HEADER_SIZE + pc for pc, service in bindings.items() if service == 20]
    if (data[table-22:table-15] != bytes.fromhex("900000800bc211") or
            data[table-12:table+5] != bytes.fromhex("950900900000f580149000008bf0028951") or
            data[gender-4:gender+4] != bytes.fromhex("801480048bf00289")):
        raise ValueError("Unexpected GAME20 loop, profile destination or gender call")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    args = parser.parse_args()
    pinned = read_script_index(Path(__file__).resolve().parents[1])
    path = args.game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP"
    with path.open("rb") as src, mmap.mmap(src.fileno(), 0, access=mmap.ACCESS_READ) as media:
        root = BparArchive(Region(media), alignment=2048)
        for actor, key in zip(ACTORS, ("NEKO", "ROBO", "USAGI", "INU", "KAERU"), strict=True):
            pack = BparArchive(root.payload(root.by_name(f"KS{key}.BPM")))
            script = pack.payload(pack.by_name(f"{key}.KSC"))
            data = script.read(0, script.size)
            verify_layout(data)
            bindings = game_bindings(data)
            verify_menu_setup(data, bindings)
            verify_profile_reads(data, bindings)
            row = inventory(data)
            if row != pinned[actor]:
                raise ValueError(f"{actor} script layout or service bindings differ from the index")
            if sum(row["opcodes"].values()) != row["instructions"] or row["builtins"]["0xF0"] != row["game_calls"]:
                raise ValueError("Unaccounted instructions or GAME calls")
            print(f"Script {actor} rows {row['instructions']} cases {row['switch_cases']} "
                  f"builtins {sum(row['builtins'].values())} calls {row['game_calls']} "
                  f"services {len(row['game_services'])} unresolved {row['game_unresolved']} "
                  f"other {row['game_other_arity']} bindings {row['game_bindings_sha256']}")


if __name__ == "__main__":
    main()
