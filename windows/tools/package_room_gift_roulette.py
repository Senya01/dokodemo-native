"""Project the two-party CGuiPresent screen and its BOOT display tables."""
from pathlib import Path
import struct

from extract_bpar import BparArchive
from iso_reader import Region, require
from model_formats import parse_asc
from package_ui_scene import scene_media


def room_gift_roulette_media(root, boot):
    destination = Path("assets/game/inventory")
    ph, = struct.unpack("<I", boot.read(28, 4))
    code, = struct.unpack("<I", boot.read(ph+4, 4))

    def string(address):
        raw = boot.read(code+address, 64)
        require(b"\0" in raw, "Unterminated CGuiPresent resource name")
        return raw[:raw.index(b"\0")]

    # 430DC registers the directory, then 434B4 resolves the original clip.
    resource = string(0xdc080)
    require(resource.startswith(string(0xdc068)) and resource.split(b"\\", 1)[0] == b"present",
            "Unexpected CGuiPresent resource")
    path = resource.split(b"\\", 1)[1].decode("ascii").replace("\\", "/").upper()
    archive = root.payload(root.by_name("PRESENT.BPM"))
    require(archive.size == 543472 and archive.sha256() ==
            "f085953f56fb532ab35dc98120edbd0a4af8cc79c49d673413b716a9b6802309",
            "Unexpected PRESENT archive")
    files = scene_media(BparArchive(archive), path, "present-textures.bin",
                        "952bbcd9d9e8561a41e400a91047b0a643f798e5c3930230e8cc9282e120ab90",
                        "c52c0d0e41badf63546eb54309967caac6d186aafd093c9dae4a3401955799c2", destination)

    # 43ECC indexes by participants minus two. 1466C and 146D8 select
    # the actor seal and the ink for each participant independently.
    sectors, = struct.unpack("<I", boot.read(code+0xdc0a4, 4))
    seals = struct.unpack("<5H", boot.read(code+0xd84f4, 10))
    require(sectors == 8 and sorted(seals) == [1, 2, 3, 4, 5], "Invalid PRESENT setup")
    # 43DF0 selects camera preset 3 at 14738, followed by 8374's FOV.
    # ASC 272 positions the speaker with parameters 3 (point) and 2 (turn).
    cameras = struct.unpack("<15h", boot.read(code+0xd8520+3*30, 30))
    fov, = struct.unpack("<f", boot.read(code+0xdc138, 4))
    shared = BparArchive(root.payload(root.by_name("DATA.BPM")))
    points = shared.payload(shared.by_name("SEQ/SEQUENCE_COORD.BIN"))
    poses = set()
    for actor in ("NEKO", "ROBO", "USAGI", "INU", "KAERU"):
        assets = BparArchive(root.payload(root.by_name(actor+".BPM")))
        script = assets.payload(assets.by_name(f"{actor}/{actor}.ASC"))
        start = parse_asc(script.read(0, script.size))["blocks"][272-1]["words"]
        require(start[6:8] == [0x8030, 3] and start[9:11] == [0x8030, 2],
                f"Unknown {actor} PRESENT placement")
        x, y = struct.unpack("<2i", points.read(8*start[8], 8))
        heading, = struct.unpack("<i", struct.pack("<I", start[11]))
        poses.add((x, y, heading))
    require(len(poses) == 1, "Inconsistent PRESENT speaker placement")
    controls = Region(bytes(seals) + boot.read(code+0xd8500, 8)
                      + struct.pack("<19f", *cameras, fov, *poses.pop()))
    expected = "81c7fdbe297e7d9b9c0f44a83339f6772761985f6ec944be5d0b152156f9dde2"
    require(controls.sha256() == expected, "Unexpected PRESENT controls")
    files[destination / "present-controls.bin"] = controls, expected
    return files
