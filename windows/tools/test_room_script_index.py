"""Verify the public script index against the player's five full local KSC files."""
import argparse
import mmap
from pathlib import Path

from extract_bpar import BparArchive
from iso_reader import Region
from ksc_format import HEADER_SIZE, validate
from native_code_inventory import ACTORS, read_script_index
from room_game_inventory import inventory


def verify_layout(data):
    # Independently recount the original command boundaries and switch payloads.
    header, rows, _ = validate(data)
    at = HEADER_SIZE
    for row in rows:
        if row["offset"] != at or row["code_offset"] != at - HEADER_SIZE or row["end"] <= at:
            raise ValueError("Noncontiguous actor script")
        at = row["end"]
    if at != header.pool_start or at - HEADER_SIZE != header.code_size:
        raise ValueError("Actor code range mismatch")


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
