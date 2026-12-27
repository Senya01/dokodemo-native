"""CComCard's exchange screen and the four text callbacks in BOOT."""
from pathlib import Path
import struct

from extract_bpar import BparArchive
from iso_reader import Region, require
from model_formats import parse_asc
from package_ui_scene import scene_media


def room_card_media(root, boot):
    directory = Path("assets/game/room-talk")
    ph, = struct.unpack("<I", boot.read(28, 4))
    code, = struct.unpack("<I", boot.read(ph + 4, 4))
    data, = struct.unpack("<I", boot.read(ph + 36, 4))
    resource = boot.read(code + 0xdbfc4, 32).split(b"\0", 1)[0]
    prefix = boot.read(code + 0xdbfb0, 20).split(b"\0", 1)[0]
    require(resource.startswith(prefix) and prefix.startswith(b"meishi\\"), "Invalid CComCard directory")
    path = resource.split(b"\\", 1)[1].decode("ascii").replace("\\", "/").upper()
    archive = BparArchive(root.payload(root.by_name("MEISHI.BPM")))
    files = scene_media(archive, path, "meishi-textures.bin",
                        "ca66d34d6dfc328333f32f9dc63c3a7c80501f1921a8aff89982608d1f818363",
                        "3ebde9ed17d22a421e008ec3f1e7bfe2102622002dc0f1aeaefd5ccfabb1ce36", directory)

    # 41ED8 selects camera preset 1. ASC 266 starts at the same point
    # that ASC 271 returns to after the two participants exchange cards.
    eyes = struct.unpack("<15h", boot.read(code + 0xd8520 + 30, 30))
    fov, = struct.unpack("<f", boot.read(code + 0xdc010, 4))
    shared = BparArchive(root.payload(root.by_name("DATA.BPM")))
    points = shared.payload(shared.by_name("SEQ/SEQUENCE_COORD.BIN"))
    poses = set()
    for actor in ("NEKO", "ROBO", "USAGI", "INU", "KAERU"):
        assets = BparArchive(root.payload(root.by_name(actor + ".BPM")))
        script = assets.payload(assets.by_name(f"{actor}/{actor}.ASC"))
        blocks = parse_asc(script.read(0, script.size))["blocks"]
        start, end = (blocks[index-1]["words"] for index in (266, 271))
        require(start[6:8] == [0x8030, 3] and end[6:8] == [0x8030, 4] and
                start[8:12] == end[8:12] and start[9:11] == [0x8030, 2],
                f"Unknown {actor} CComCard placement")
        x, y = struct.unpack("<2i", points.read(8 * start[8], 8))
        heading, = struct.unpack("<i", struct.pack("<I", start[11]))
        poses.add((x, y, heading))
    require(len(poses) == 1, "Inconsistent CComCard speaker placement")

    # 1466C maps the actor to a seal. 42834 formats two space-padded
    # decimal pairs. 4295C uses 144E8's five pointers into the text segment.
    seals = struct.unpack("<5H", boot.read(code + 0xd84f4, 10))
    date = boot.read(code + 0xdbfe4, 11)
    labels = b"".join(boot.read(code + at, 4) for at in struct.unpack("<5I", boot.read(data + 0x42e4, 20)))
    require(sorted(seals) == [1, 2, 3, 4, 5] and date[:3] == date[5:8] == b"%2d" and
            not date[10] and labels.endswith(b"\0\0"), "Unexpected CComCard labels")
    controls = Region(bytes(seals) + struct.pack("<19f", *eyes, fov, *poses.pop()) +
                      date[3:5] + date[8:10] + labels)
    expected = "d0bef419cfe4fd5679280fa6d4e1123791353e9c1dbbc12f0d00633f583213ea"
    require(controls.sha256() == expected, "Unexpected CComCard controls")
    files[directory / "meishi-controls.bin"] = controls, expected
    return files
