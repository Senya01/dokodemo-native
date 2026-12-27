"""Build model bundles for the original scene-zero room from ISO members."""
import struct
from pathlib import Path

from extract_bpar import BparArchive
from graphics_gim import decode_gim
from iso_reader import Region, require
from model_formats import parse_dvs


def mesh_blob(archive, model_path, motion_paths, texture_directory):
    def read(path):
        region = archive.payload(archive.by_name(path))
        return region.read(0, region.size)

    model = read(model_path)
    data = bytearray(struct.pack("<4sI", b"RSM1", len(motion_paths)))

    def blob(bits):
        data.extend(struct.pack("<I", len(bits)))
        data.extend(bits)

    blob(model)
    for path in motion_paths:
        blob(read(path))
    # Each model owns its GIM directory. Two environment maps can share
    # a filename across models and still have different pixels.
    names = sorted({t["name"].upper() for m in parse_dvs(model)["materials"]
                    for t in m["textures"] if t["role_bit"] in (1, 2)})
    data.extend(struct.pack("<I", len(names)))
    for name in names:
        texture = decode_gim(read(texture_directory.rstrip("/") + "/" + name + ".GIM"))[0]
        require(texture.metadata["level"] == 0, "Expected base texture")
        blob(name.encode("ascii"))
        data.extend(struct.pack("<II", texture.width, texture.height))
        blob(texture.rgba)
    return bytes(data)


def room_motion_effect_media(root):
    # BOOT 4EF30 uses the entries other than -1 at DATA+691C.
    effects = BparArchive(root.payload(root.by_name("EFFECTMODEL.BPM")))
    files = {}
    for resource in (1, 2, 3, 4, 9):
        name = f"EF{resource}"
        effect = Region(mesh_blob(effects, f"{name}.DVS", [f"{name}.DAK"], "GIM"))
        files[Path(f"assets/game/post-profile/motion-ef{resource}.bin")] = effect, effect.sha256()
    return files


def post_profile_media(root, boot):
    room = BparArchive(root.payload(root.by_name("BG_ROOM.BPM")))
    # ASC parameter 10 indexes pairs of pointers at DATA+198. Keep the
    # original clip numbers for the existing TV, doorway and light controls.
    ph, = struct.unpack("<I", boot.read(28, 4))
    code, data = [struct.unpack("<I", boot.read(ph + i*32 + 4, 4))[0] for i in range(2)]
    pairs = []
    for i, expected in enumerate(("TV", "FUSUMA", "REIZOKO", "TOILET")):
        pointers = struct.unpack("<4I", boot.read(data + 0x198 + i*16, 16))
        names = [boot.read(code + ptr, 24).split(b"\0")[0].decode("ascii").upper() for ptr in pointers]
        require(names == [f"{expected}_{key}.DAK" for key in ("ON", "OFF", "OFF", "ON")],
                "Unexpected scene motion pair")
        pairs.append([name[:-4] for name in names[:2]])
    clips = (["TUZURA_BIG_OPEN", "TUZURA_SMALL_OPEN", *pairs[1]] +
             [f"LIGHT{i:02}" for i in range(1, 8)] + ["LIGHT_ON", *pairs[0], *pairs[2], *pairs[3]])
    # 5D0C selects the first pointer of each 8-byte control entry.
    # 68E8 runs the scene's default commands through the same table.
    table, = struct.unpack("<I", boot.read(data + 0x2a8, 4))
    home, = struct.unpack("<I", boot.read(data + 0x354, 4))
    require(table == 0x198 and home == 0x2f8 and
            struct.unpack("<3i", boot.read(data + home, 12)) == (10, 13, -1),
            "Unexpected home control table or initial chest commands")
    for i, size in enumerate(("BIG", "SMALL")):
        refs = struct.unpack("<6I", boot.read(data + 0x1d8 + i*24, 24))
        names = [boot.read(code + ptr, 24).split(b"\0")[0].decode("ascii").upper() for ptr in refs]
        require(names[::2] == [f"TUZURA_{size}_{action}.DAK" for action in ("ON", "OPEN", "OFF")] and
                names[1::2] == [f"TUZURA_{size}_{action}.DAK" for action in ("OFF", "ON", "OPEN")],
                "Unexpected home chest motions")
        clips.extend(name[:-4] for name in names[:2])
    files = room_motion_effect_media(root)
    # The five shipped character scripts use the same date-ranged scene0
    # registration table. Singleton resource AA (wall), AB (carpet) lead
    # its typed arrays. Record 196 with null endpoints terminates the list.
    prefix = struct.pack("<8I", 0x90000003, 0x200000aa, 0x20000101, 0x20001231,
                         0x90000003, 0x200000ab, 0x20000101, 0x20001231)
    rows = None
    for name in ("NEKO", "ROBO", "USAGI", "INU", "KAERU"):
        package = BparArchive(root.payload(root.by_name("KS" + name + ".BPM")))
        script = package.payload(package.by_name(name + ".KSC"))
        bits = script.read(0, script.size)
        require(bits.count(prefix) == 1, "Missing scene0 resource table")
        pos = bits.index(prefix)
        selected = []
        while True:
            tag, resource, lower, upper = struct.unpack_from("<4I", bits, pos)
            pos += 16
            require(tag == 0x90000003, "Malformed scene0 resource record")
            if (resource, lower, upper) == (0x200000c4, 0, 0):
                break
            require(0x200000aa <= resource <= 0x200000c3 and
                    0x20000101 <= lower <= upper <= 0x20001231, "Invalid room date range")
            selected.append((resource & 255, lower & 0xffff, upper & 0xffff))
        require(rows is None or rows == selected, "Unexpected actor-specific room decorations")
        rows = selected
    table = Region(b"".join(struct.pack("<3H", *row) for row in rows))
    files[Path("assets/game/post-profile/season-dates.bin")] = table, table.sha256()
    models = [("BG_ROOM", clips), ("CARPET0", []), ("WALLPAPER0", [])]
    models.extend((f"SEASON{i:02}", []) for i in range(1, 26))
    models.extend((f"SHIRITORI{i:02}", []) for i in range(1, 7))
    models.extend((f"GARBAGE{i:02}", []) for i in range(1, 6))
    for name, motions in models:
        data = mesh_blob(room, name + "/MODEL01.DVS", [name + "/" + m + ".DAK" for m in motions],
                         name + "/GIM")
        region = Region(data)
        files[Path("assets/game/post-profile") / (name.lower() + ".bin")] = region, region.sha256()
    return files
