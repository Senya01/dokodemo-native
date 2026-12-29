"""The authored full-room MMENU tree and its fifty original indexed GIM sprites."""
from pathlib import Path
import struct

from iso_reader import require

def menu_tables():
    """BOOT row layouts and the primary and deferred handler addresses."""
    full = ((0, -1, -1, -1), (2, -1, -1, -1), (1, -1, -1, -1),
            (3, 4, 6, 7), (8, 9, 10, 11), (5, -1, -1, -1), (13, 14, 15, -1))
    restricted = ((16, -1, -1, -1), full[3], full[5], full[6])
    # D9818 indexes all 17 result codes. Only seven pass through the second
    # table at 239BC. Neither menu offers the no-op at result 12.
    primary = (0x23834, 0x237C0, 0x237C0, 0x237D0, 0x237E8, 0x237F0, 0x2380C, 0x23814,
               0x23834, 0x23834, 0x23834, 0x23834, 0x237C8, 0x23844, 0x2384C, 0x2388C, 0x2389C)
    secondary = (0x23A00, 0x23A18, 0x23A24, *([0x23978] * 5), 0x23A30, 0x23A3C, 0x23A48, 0x23A54)
    return (full, restricted), primary, secondary


def verify_menu_tables(boot):
    # The loader reads relative addresses from the first program segment.
    (full, restricted), primary, secondary = menu_tables()
    for address, rows in ((0xD8410, full), (0xD8480, restricted)):
        source = boot.read(0x80 + address, 16 * len(rows))
        require(tuple(struct.iter_unpack("<4i", source)) == rows, "Unexpected room menu layout")
    for address, handlers in ((0xD9818, primary), (0xD9874, secondary)):
        source = boot.read(0x80 + address, 4 * len(handlers))
        require(struct.unpack(f"<{len(handlers)}I", source) == handlers, "Unexpected room menu dispatch")


def room_menu_media(root, boot):
    from extract_bpar import BparArchive
    from package_ui_scene import scene_media

    verify_menu_tables(boot)
    pack = BparArchive(root.payload(root.by_name("DATA.BPM")))
    return scene_media(pack, "GUI/MAIN_MENU/MMENU.CB2A", "menu-textures.bin",
                       "5a8c8df5cfc2011850fa8c9403ef2cb8a071ed8d715e38cd50df5d4bc2ba896b",
                       "016761963e0de150c7604b7b0909b87c48ce8cd5a9dda4784e32400a28944d5c",
                       Path("assets/game/post-profile"))
