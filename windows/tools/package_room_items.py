"""Pack the room models and placements used by the five inventories."""
import math
import struct
from pathlib import Path

from extract_bpar import BparArchive
from iso_reader import Region, require
from model_formats import parse_dak, parse_dvs
from package_post_profile import mesh_blob
from package_room_common_topic import GIFT_SOURCES, outing_gifts
from package_room_inventory import first_gift_records


def gift_placements(root, actor):
    opening = list(first_gift_records(root, actor))
    script, header, _, _ = opening[0]

    def array(index, size):
        require(0 <= index and index + size < header.global_count, "Gift array out of range")
        tag, *values = struct.unpack_from(f"<{size+1}I", script, header.global_start + 4*index)
        require(tag == (0x90000000 | size), "Invalid gift array extent")
        return values

    # Match the constructor's five candidates against the same catalogue
    # scanned by the outing predicates. Entries 170..207 have no gift group.
    refs = array(GIFT_SOURCES[actor].records, 208)
    require(len(set(refs)) == 208 and all(r >> 16 == 0xb004 and
            (r & 0xffff) + 10 < header.global_count for r in refs), "Invalid gift catalogue")
    first = {item for _, _, item, _ in opening}
    require(len(first) == 5 and all(item < 170 and refs[item] == (0xb0040000 | definition)
            for _, _, item, definition in opening), "First gift and outing definitions differ")

    # 3768 stores layouts[candidate][0] into inventory row[8].
    prefix = bytes.fromhex("9001008008f595")
    suffix = bytes.fromhex("901a00f485f451910500")
    commands = script[28:header.pool_start]
    pos = commands.find(prefix)
    matches = []
    while pos != -1:
        word = pos + len(prefix)
        if commands.startswith(suffix, word + 2):
            matches.append(int.from_bytes(commands[word:word+2], "little"))
        pos = commands.find(prefix, pos + 1)
    require(len(matches) == 1, "Missing unique room layout lookup")
    locations = []
    for entry in array(matches[0], 20):
        require(entry >> 16 == 0xb004, "Invalid room layout pointer")
        selector, half_span = array(entry & 0xffff, 2)
        require(selector == 0 or 0x20000000 <= selector <= 0x20000009,
                "Invalid room layout selector")
        require(0x20000000 <= half_span < 0x20010000, "Invalid room layout interval")
        locations.append((selector & 0xffff, half_span & 0xffff))

    placements = []
    for row in outing_gifts(script, header, actor):
        mask, width, prop = row[7:]
        require(0x20000000 < mask < 0x20100000 and 0x20000000 < width < 0x20010000,
                "Invalid gift layout fields")
        bits, width = mask & 0xfffff, width & 0xffff
        # 3569 visits mask bits in ascending order, including unparented
        # locations with the same selector and span. Each consumes a draw.
        slots = [slot for bit, slot in enumerate(locations) if bits & (1 << bit)]
        require(slots and all(width <= 2*half for _, half in slots), "Gift exceeds its room span")
        placements.append((bits, width, slots, prop & 3))
    require(len(placements) == 170, "Incomplete gift catalogue")
    return first, placements


def gift_motions(room, item, name, count, prop, first):
    # Only the three fixed-width items on spot 18 use nonzero property
    # codes. Keep their individual clips and flags in BOOT order.
    if prop:
        require((item, prop, count) in ((44, 2, 3), (49, 1, 3), (106, 1, 2)),
                "Unexpected special gift controller")
    else:
        require(0 <= count <= 2, "Invalid gift motion count")
    if not count:
        return []
    model = room.payload(room.by_name(name + "/MODEL01.DVS"))
    mesh = parse_dvs(model.read(0, model.size))
    motions = []
    for number in range(1, count + 1):
        path = f"{name}/MODEL{number:02}.DAK"
        clip = room.payload(room.by_name(path))
        tracks = parse_dak(clip.read(0, clip.size))
        objects = tracks["objects"]
        require(objects and objects[0]["target_node_index"] == -1 and not objects[0]["sections"]
                and all(0 <= obj["target_node_index"] < len(mesh["nodes"]) for obj in objects[1:])
                and tracks["duration_word"] and tracks["flags"] == int(not prop or (item, number) == (49, 3)),
                "Invalid gift motion binding")
        sections = [section for obj in objects for section in obj["sections"]]
        kinds = {(s["type"], s["subtype"]) for s in sections}
        if number == 2 and not prop:
            # Keep the separate procedural rotation after the keyed clip.
            require(len(sections) == 1 and kinds == {(2, 11)}, "Invalid secondary gift motion")
        elif (item, number) == (44, 3):
            require(kinds == {(2, 2), (1, 15)}, "Invalid special gift motion")
        elif first or prop or count == 2:
            require(kinds == {(2, 2)}, "Expected keyed gift rotation")
        elif item == 84:
            require(len(objects) == 1, "Unexpected tracks in the timing-only gift motion")
        else:
            require(kinds in ({(2, 2)}, {(2, 11)}, {(1, 15)}, {(0x30, 0)},
                              {(1, 1), (2, 1), (2, 2)}, {(1, 1), (2, 1), (0x30, 0)}),
                    "Unexpected gift motion controller")
        for section in sections:
            require(section["status"] == "bounded_numeric_words", "Unsupported gift motion data")
            keys = section["key_words"]
            if section["subtype"] == 11:
                trailer = bytes.fromhex(section["procedural_trailer_hex"])
                _, spacing, *amplitude = struct.unpack("<I4f", trailer)
                require(not keys and 1 <= spacing*80 < 2**32 and all(map(math.isfinite, amplitude)),
                        "Invalid procedural gift rotation")
            else:
                times = [k[0] for k in keys]
                require(times and times == sorted(set(times)) and times[-1] <= tracks["duration_word"],
                        "Invalid gift motion key times")
                if section["type"] == 0x30:
                    require(all(k[1] == 255 or k[1] < len(mesh["materials"]) for k in keys),
                            "Invalid gift material key")
        motions.append(path)
    return motions


def room_item_media(root, boot):
    first, placements = gift_placements(root, "NEKO")
    for actor in ("ROBO", "USAGI", "INU", "KAERU"):
        opening, other = gift_placements(root, actor)
        require(other == placements, "Actor-specific gift needs a separate placement table")
        first.update(opening)
    require(len(first) == 25, "Unexpected first gift coverage")

    room = BparArchive(root.payload(root.by_name("BG_ROOM.BPM")))
    ph, = struct.unpack("<I", boot.read(28, 4))
    code, data = [struct.unpack("<I", boot.read(ph + 32*i + 4, 4))[0] for i in range(2)]
    files = {}
    masks = [0]*208
    directory = Path("assets/game/post-profile")
    for item, (bits, width, slots, prop) in enumerate(placements):
        masks[item] = bits
        layout = struct.pack("<3H", item, width, len(slots))
        layout += b"".join(struct.pack("<2H", *slot) for slot in slots)
        region = Region(layout)
        files[directory / f"gift-{item}.layout"] = region, region.sha256()

        # BOOT resource name pointers 636C and signed motion counts 66AC.
        ptr, = struct.unpack("<I", boot.read(data + 0x636c + 4*item, 4))
        name, nul, _ = boot.read(code + ptr, 32).partition(b"\0")
        name = name.decode("ascii").upper()
        count, = struct.unpack("<b", boot.read(data + 0x66ac + item, 1))
        require(nul and name.isalnum() and bool(prop) == (bits == 1 << 18), "Invalid room model binding")
        motions = gift_motions(room, item, name, count, prop, item in first)
        model = Region(mesh_blob(room, name + "/MODEL01.DVS", motions, name + "/GIM"))
        files[directory / f"gift-{item}.bin"] = model, model.sha256()
    mask_table = Region(struct.pack("<208I", *masks))
    files[directory / "gift-placement-masks.bin"] = mask_table, mask_table.sha256()
    return files
