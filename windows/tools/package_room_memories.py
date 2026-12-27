"""Index BOOT's saved diary pictures and prepare the CGuiOmoide controls."""
import hashlib
from pathlib import Path
import struct

from extract_bpar import BparArchive
from iso_reader import Region, require
from package_room_talk import line_break_sets
from package_ui_scene import scene_media


def _picture(root, name, layout):
    child = BparArchive(root.payload(root.by_name(name + ".BPM")))
    gim = child.payload(child.by_name(name + ".GIM"))
    raw = gim.read(0, gim.size)
    # 38374 uses each image's actual dimensions. Five portraits have a
    # one-byte pad per row and E09_K is five pixels taller than its peers.
    require(len(raw) >= 128 and raw[:12] == b"MIG.00.1PSP\0", "Invalid memory picture")
    fmt, order, width, height, bpp, pitch, align = struct.unpack_from("<7H", raw, 68)
    shapes = {1: ((192, 144), (192, 149)), 2: ((144, 192), (143, 192)), 3: ((272, 204),)}
    palette = 128 + ((width + 15) & ~15) * height + 80
    require((fmt, order, bpp, pitch, align) == (5, 0, 8, 16, 1)
            and (width, height) in shapes.get(layout, ())
            and palette + 1024 == len(raw)
            and struct.unpack_from("<5H", raw, palette - 60) == (3, 0, 256, 1, 32),
            f"Unexpected memory picture layout for {name}")
    return struct.pack("<IHH", gim.start - root.region.start, gim.size, layout) + hashlib.sha256(raw).digest()


def room_memories_media(root, boot):
    destination = Path("assets/game/notebook")
    ph, = struct.unpack("<I", boot.read(28, 4))
    code, data = (struct.unpack("<I", boot.read(ph + 32*i + 4, 4))[0] for i in range(2))

    def text(at):
        raw = boot.read(code + at, 64)
        require(b"\0" in raw, "Unterminated CGuiOmoide label")
        return raw[:raw.index(b"\0")]

    resource = text(0xdbbe8)
    require(resource.startswith(text(0xdbbcc)) and resource.split(b"\\", 1)[0] == b"enikki_o",
            "Unexpected CGuiOmoide resource")
    path = resource.split(b"\\", 1)[1].decode("ascii").replace("\\", "/").upper()
    archive = root.payload(root.by_name("ENIKKI_O.BPM"))
    require(archive.size == 90944 and archive.sha256() ==
            "edd0890fac4e46bebfdad6c3f0742a117dd6bfc70dd639343d2e8800359de037",
            "Unexpected ENIKKI_O archive")
    files = scene_media(BparArchive(archive), path, "memories-textures.bin",
                        "5d2e8e38b68a807c2353055c939c277dc822ceb64dcc0b083c45f84ac9c730e4",
                        "cd7f5cfd8ed232ace831ebcd38abe61bf25149ad30f81f9567a216229be85430", destination)

    # 3840C indexes an actor-specific array of (image name, layout) pairs.
    # 3CF74 indexes a separate table of seal animation frames.
    starts = struct.unpack("<5I", boot.read(data + 0x62d8, 20)) + (0x62d8,)
    counts = tuple((b-a)//8 for a, b in zip(starts, starts[1:]))
    seals = struct.unpack("<5I", boot.read(data + 0x6334, 20))
    require(counts == (135, 136, 136, 138, 135) and sorted(seals) == [1, 2, 3, 4, 5],
            "Invalid memory tables")
    index = bytearray(struct.pack("<4s5H5B", b"OMD1", *counts, *seals))
    labels = [text(at) for at in (0xdbc30, 0xdbc44, 0xdbc4c, 0xdbc58, 0xdbc64, 0xdbc68)]
    for label in labels + line_break_sets(boot):
        index.extend(struct.pack("<H", len(label)))
        index.extend(label)
    for start, count in zip(starts, counts):
        for address, layout in struct.iter_unpack("<II", boot.read(data + start, count * 8)):
            index.extend(_picture(root, text(address).decode("ascii").upper(), layout))

    table = Region(bytes(index))
    expected = "df32c21388581b9f37dd9c6d925d3124b7102da1d6a0edf4c29b7e6098f4eea7"
    require(table.sha256() == expected, "Unexpected memory picture index")
    files[destination / "memories.bin"] = table, expected
    return files
