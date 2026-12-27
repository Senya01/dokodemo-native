"""Index the destination AREAMARKERs, SBOARD templates and local glyph banks."""
from pathlib import Path
import struct

from extract_bpar import BparArchive
from graphics_gim import _block, raster_header
from iso_reader import Region, require
from model_formats import parse_dvs


def glyph_side(raw):
    require(raw[:16] == b"MIG.00.1PSP\0\0\0\0\0", "Invalid sign glyph GIM")
    top = _block(raw, 16, len(raw))
    require(top.type == 2 and len(top.children) == 1 and top.children[0].type == 3,
            "Unexpected sign glyph picture count")
    blocks = top.children[0].children
    require(sorted(b.type for b in blocks) == [4, 5], "Unexpected sign glyph block layout")
    tex, pal = [raster_header(raw, b) for b in sorted(blocks, key=lambda b: b.type)]
    require((pal.format, pal.width, pal.height, pal.level_type) == (3, 16, 1, 2)
            and tex.width == tex.height and tex.width in (16, 32)
            and (tex.format, tex.level_type, tex.pitch_alignment) == (4, 1, 16)
            and all(h.frames == h.levels == 1 and h.order == 0 for h in (pal, tex)),
            "Unsupported sign glyph raster")
    p, t = [h.offset + h.offsets[0] for h in (pal, tex)]
    require((p, t) in ((128, 272), (208 + 16 * tex.height, 128))
            and p + 64 == pal.offset + pal.raster_end
            and t + 16 * tex.height == tex.offset + tex.raster_end
            and len(raw) == 272 + 16 * tex.height, "Unexpected sign glyph spacing")
    return tex.width, t == 128


def font_index(root, fmt, styles):
    # All selected fonts store the same code-to-slot permutation. Keep one
    # compact index and read each GIM from the already packaged DATA.BP.
    shared = None
    faces = bytearray()
    for style in sorted(styles):
        mount = (fmt % (style, style, 0)).split("/")[0]
        archive = BparArchive(root.payload(root.by_name(mount + ".BPM")))
        entries = sorted(archive.members, key=lambda member: member.offset)
        first = entries[0]
        raw = archive.payload(first).read(0, first.size)
        side, reverse = glyph_side(raw)
        require(not reverse, "Unexpected first sign glyph")
        codes = {}
        for slot, entry in enumerate(entries):
            code = int(entry.name.rsplit("/F", 1)[1].split(".")[0])
            require(mount + "/" + entry.name == fmt % (style, style, code)
                    and code not in codes and 0 <= code <= 65535, "Invalid destination glyph name")
            require(entry.offset == first.offset + slot * first.size and entry.size == first.size,
                    "Unexpected spacing in a destination font")
            region = archive.payload(entry)
            # Some glyphs store the pixel block before the palette. Keep
            # that distinction in the high bit of the shared slot index.
            ordinary = region.read(0, 128) == raw[:128] and region.read(192, 80) == raw[192:272]
            if not ordinary:
                require(glyph_side(region.read(0, region.size)) == (side, True),
                        "Inconsistent glyph layout in a destination font")
            codes[code] = slot if ordinary else (slot | 0x8000)
        require(shared is None or shared == codes, "Inconsistent destination character map")
        shared = codes
        first_at = archive.region.start - root.region.start + first.offset
        faces += struct.pack("<3I", style, first_at, side)
    require(shared and len(shared) <= 32768, "Missing destination character map")
    index = struct.pack("<4s3I", b"SGF1", root.region.size, len(shared), len(styles))
    return index + b"".join(struct.pack("<HH", c, i) for c, i in sorted(shared.items())) + faces


def destination_sign_media(root, boot):
    directory = Path("assets/game/post-profile")
    files = {}
    def emit(name, data):
        region = Region(bytes(data))
        files[directory / name] = (region, region.sha256())
    def member(archive, name):
        region = archive.payload(archive.by_name(name))
        return region.read(0, region.size)

    ph, = struct.unpack("<I", boot.read(28, 4))
    text, data = [struct.unpack("<I", boot.read(ph+i*32+4, 4))[0] for i in range(2)]
    def cstring(at):
        raw = boot.read(at, 64)
        require(b"\0" in raw, "Unterminated roof text or path")
        return raw.split(b"\0", 1)[0]
    def pointed(at):
        offset, = struct.unpack("<I", boot.read(data+at, 4))
        return cstring(text+offset)
    def field(raw):
        require(len(raw) < 256, "Roof text field too long")
        return bytes([len(raw)]) + raw

    # 1B8F4 converts each cell through the BOOT single-byte expansion map.
    metadata = bytearray(b"SBD2") + field(cstring(text+0xe0760))
    keys = boot.read(data+0x4b14, 96)
    for i, key in enumerate(keys):
        metadata += bytes([key]) + field(pointed(0x4b74+4*i))

    styles = set()
    for reg in range(33, 90):
        name = cstring(data+0x43c4+reg*20).decode("ascii")
        archive = BparArchive(root.payload(root.by_name(name+".BPM")))
        raw = member(archive, name+"/MODEL01.DVS")
        model = parse_dvs(raw)
        markers = [n for n in model["nodes"] if n["type"] == 13]
        metadata += struct.pack("<II", reg, len(markers))
        for n in markers:
            cell, mode, style, material, _ = struct.unpack("<3HhI", raw[n["payload_offset"]:n["end"]])
            require(1 <= cell <= 8 and 1 <= mode <= 10 and 0 <= material < len(model["materials"]),
                    "Unsupported destination sign attachment")
            require(n["common"]["flags"] in (1, 3), "Destination sign transform changed")
            parent = n["common"]["short_fields"][1]
            while parent >= 0:
                common = model["nodes"][parent]["common"]
                require(common["flags"] in (0, 1) or
                        (common["flags"] == 3 and model["nodes"][parent]["type"] == 13),
                        "Unsupported scaled sign ancestor")
                parent = common["short_fields"][1]
            desc = bytes.fromhex(model["materials"][material]["raw_common_hex"])
            ambient, diffuse, _, emission = struct.unpack_from("<4I", desc, 4)
            require(ambient == diffuse and diffuse >> 24 == 128 and not any(desc[20:22]),
                    "Unsupported destination sign lighting")
            # 292FC: 1 and 2 use the entire string. Modes 3 through 10
            # select a single horizontal glyph by its position in that string.
            style += 499 if mode == 2 else -1
            styles.add(style)
            metadata += struct.pack("<6I", n["index"], cell-1, mode, style, diffuse & 0xffffff, emission & 0xffffff)
    emit("destination-signs.bin", metadata)

    mount = cstring(data+0x43c4+29*20).decode("ascii")
    sboard = BparArchive(root.payload(root.by_name(mount+".BPM")))
    model_dir = cstring(text+0xd9c68).decode("ascii").upper()
    for i in range(18):
        raw = member(sboard, model_dir+"/"+pointed(0x4acc+4*i).decode("ascii").upper())
        nodes = parse_dvs(raw)["nodes"]
        require(len(nodes) == (1 if i < 2 else 1+(i-2)%8) and all(n["type"] == 1 and n["geometry"]["vertex_count"]
                and n["geometry"]["material_index"] is not None for n in nodes), "Invalid sign template geometry")
        # Every material is rebound to an authored glyph before this template can draw.
        emit(f"roof-sign-panel-{i}.mesh", struct.pack("<4sII", b"RSM1", 0, len(raw))+raw+bytes(4))

    fmt = cstring(text+0xd9c50).decode("ascii").replace("\\", "/")
    emit("destination-fonts.bin", font_index(root, fmt, styles))
    return files
