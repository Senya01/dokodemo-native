"""CComCap's authored board, participant colors and counter labels."""
from pathlib import Path
import struct

from extract_bpar import BparArchive
from iso_reader import Region, require
from package_ui_scene import scene_media


def room_shiritori_media(root, boot):
    directory = Path("assets/game/room-talk")
    archive = BparArchive(root.payload(root.by_name("SHIRITORI.BPM")))
    files = scene_media(archive, "GUI/SHIRITORI/SHIRITORI.CB2A", "shiritori-textures.bin",
                        "347914b6773d4697aa7bc4d47d5ebc153e429e094b2948d5f03cef0aaf458c76",
                        "14850f5c945ca16a8deae9419ded3223442a5a42013968ff227f099477427afb", directory)
    # 1466C maps the five local actors to seal frames. 146D8 indexes
    # the ink by seat. The Windows meeting has two seats.
    frames = boot.read(0x80 + 0xD84F4, 10)
    inks = boot.read(0x80 + 0xD8500, 8)
    labels = boot.read(0x80 + 0xDC220, 32)
    require(sorted(struct.unpack("<5H", frames)) == list(range(1, 6)) and
            inks[3::4] == b"\x80\x80", "Unexpected Shiritori seal or ink table")
    for pos in (0, 16):
        require(labels[pos + 6:pos + 10] == b"\0\0%d" and labels[pos + 12:pos + 16] == bytes(4),
                "Unexpected Shiritori counter labels")
    # 45F4C indexes the ring length by participant count minus two.
    require(boot.read(0x80 + 0xDC204, 4) == struct.pack("<I", 8) and
            boot.read(0x80 + 0xDC2A8, 4) == struct.pack("<f", .125),
            "Unexpected Shiritori seat motion")
    files[directory / "shiritori-seats.bin"] = (
        Region(frames + inks + labels), "f66bd5596a0529f8b87f3042f2fa9100312ba993c9bb32ab8020583a054afd99")
    return files
