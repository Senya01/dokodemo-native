"""Reconcile the six actor banks and their timed effects with the local DATA.BP."""
import argparse
import hashlib
from collections import Counter
import mmap
from pathlib import Path
import struct

from extract_bpar import BparArchive
from graphics_gim import decode_gim
from iso_reader import Region, require
from model_formats import parse_asc, parse_dak, parse_dvs

ACTORS = ("NEKO", "ROBO", "USAGI", "INU", "KAERU", "KURO")
DESCRIPTORS = {1, 2, 3, 4, 9}


def member(archive, name):
    region = archive.payload(archive.by_name(name))
    return region.read(0, region.size)


def mesh(path, archive, model, clips, directory):
    # Read the file as a consumer. Do not call the writer or use its file list.
    with path.open("rb") as src:
        def word():
            return struct.unpack("<I", src.read(4))[0]

        def block(expected):
            require(word() == len(expected) and src.read(len(expected)) == expected,
                    f"Unexpected model, motion or texture data in {path.name}")

        require(src.read(4) == b"RSM1" and word() == len(clips), "Wrong model clip count")
        dvs = member(archive, model)
        block(dvs)
        for clip in clips:
            block(member(archive, clip))
        names = {t["name"].upper() for item in parse_dvs(dvs)["materials"]
                 for t in item["textures"] if t["role_bit"] in (1, 2)}
        require(word() == len(names), "Wrong number of material textures")
        for name in sorted(names):
            block(name.encode("ascii"))
            image = decode_gim(member(archive, f"{directory}/{name}.GIM"))[0]
            require((word(), word()) == (image.width, image.height), "Texture dimensions changed")
            block(image.rgba)
        require(not src.read(1), "Unexpected trailing model data")
    return len(names)


def packed_controls(path, source):
    data = path.read_bytes()
    require(data[:4] in (b"CSA4", b"CSA5"), "Unexpected actor control header")
    words = struct.unpack(f"<{len(data)//4}I", data)
    at = 4+words[3]
    clips = words[4:at]
    require(tuple(sorted(set(clips))) == clips, "Ambiguous actor motion index")
    count = words[at]
    at += 1
    commands = {}
    for _ in range(count):
        cmd, size = words[at:at+2]
        at += 2
        require(0 < cmd <= len(source) and cmd not in commands, "Invalid command number")
        row = words[at:at+size]
        require(len(row) == size and row == tuple(source[cmd-1]["words"]), "Command differs from ASC")
        commands[cmd] = row
        at += size
    return clips, commands


def instructions(words):
    widths = {0x8000: 1, 0x8001: 2, 0x8010: 3, 0x8020: 2, 0x8021: 1, 0x8030: 3,
              0x8031: 1, 0x8040: 2, 0x8041: 1, 0x8042: 1, 0x8043: 1}
    at = 0
    while at < len(words):
        op = words[at]
        require(op in widths and at+widths[op] <= len(words), "Malformed ASC command")
        yield words[at:at+widths[op]]
        if op == 0x8000:
            return
        at += widths[op]
    raise ValueError("Missing ASC end")


def effect_commands(commands, effects):
    found = {}
    for cmd, words in commands.items():
        for inst in instructions(words):
            if inst[0] == 0x8010 and inst[1] in effects:
                found.setdefault(cmd, set()).add(inst[1])
    require(set().union(*found.values()) == effects, "Missing a command for a timed motion")
    return found


def normal_release(commands, number):
    """Classify the uninterrupted path from ASC control words only."""
    chain = set()
    while number not in chain:
        chain.add(number)
        ops = instructions(commands[number])
        for inst in ops:
            if inst[0] in (0x8000, 0x8043):
                return "D" if len(chain) == 1 else "T"
            if inst[0] == 0x8020 and inst[1] == 0:
                require(len(chain) == 1, "Unexpected transfer to an unlimited loop")
                # 8021 with no intervening instruction cannot yield a frame.
                # This is an explicit refusal in the port.
                return "G" if next(ops)[0] == 0x8021 else "R"
            if inst[0] == 0x8001:
                number = inst[1]
                break
    raise ValueError("Cyclic ASC transfer")


def cue_order(tracks, labels, clips, actor, timeline):
    # Preserve the loader's clip, object, section and key order. Append
    # unmounted ASC labels in source order, then files with no ASC label.
    mounted = [labels[i] for i in clips]
    outside = [name for name in labels if name not in mounted]
    unnamed = [name for name in tracks if name not in labels]
    require(len(mounted) + len(outside) + len(unnamed) == len(tracks), "Ambiguous motion bank")
    states = []
    for slot, name in enumerate(mounted + outside + unnamed):
        for duration, tick, word, node in tracks[name]:
            if slot < len(mounted):
                timeline["hash"].update(struct.pack("<6I", actor, slot, duration, tick, word, node))
                timeline["past_end" if tick > duration else "commands"] += 1
                states.append("X" if tick > duration else str(word >> 24))
            else:
                states.append("U" if name in unnamed else "S")
    print(f"Sound plan {actor} mounted={len(mounted)} other={len(outside)} unnamed={len(unnamed)} "
          "states=" + "".join(states))


def check_actor(root, main, isolated, actor, species, timeline):
    group = BparArchive(root.payload(root.by_name(species+".BPM")))
    script = member(group, f"{species}/{species}.ASC")
    asc = parse_asc(script)
    # BA60 scans 64 words, including any intervening ASQ headers.
    for i, block in enumerate(asc["blocks"][:17]):
        source = struct.unpack_from("<65I", script, block["offset"]+16)
        actual = next((source[k+1] for k, op in enumerate(source[:64]) if op == 0x8010), None)
        expected = (0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,4,4)[i] if actor == 5 else i
        require(actual == expected, f"Selector {species} {i+1} changed")
    labels = [f"{species}/{item['name'].upper()}.DAK" for item in asc["names"]]
    require(len(set(labels)) == len(labels), "Duplicate motion name")
    files = [m.name for m in group.members if m.name.endswith(".DAK")]
    require(set(labels) <= set(files), "Unbound motion label")
    require(len(set(files)) == len(files), "Duplicate motion file")
    tracks = {}
    effects = set()
    keys = 0
    for name in files:  # Includes motions with no ASC entry.
        motion = parse_dak(member(group, name))
        sounds = tracks[name] = []
        for obj in motion["objects"]:
            for section in obj["sections"]:
                if section["type"] == 0x40:
                    for tick, word in section["key_words"]:
                        require(word >> 24 in (6, 7), "Unknown motion sound type")
                        sounds.append((motion["duration_word"], tick, word, obj["target_node_index"]))
                if section["type"] == 0x41:
                    for tick, control, _ in section["key_words"]:
                        require(control >> 24 == 128 and (control & 255) in DESCRIPTORS,
                                "Unknown timed DAK descriptor")
                        effects.add(labels.index(name))
                        keys += 1
    base = f"actor-{actor}"
    model, = (m.name for m in group.members if m.name.endswith(".DVS"))
    clips, commands = packed_controls(main/(base+".ascbin"), asc["blocks"])
    require(len(asc["blocks"]) == len(commands) == 1294, "Incomplete actor command table")
    require(clips == tuple(range(len(labels))), "An ASC label is missing from the actor")
    # The separate fixture selects the scripted requests plus timed-effect
    # aliases only. Keep checking speaker roles on that smaller set.
    extra, tests = packed_controls(isolated/(base+".ascbin"), asc["blocks"])
    guest_actions = set(range(253, 261))
    require(tests.keys() & guest_actions == (guest_actions if actor == 5 else set()),
            "Gift motion assigned to the wrong actor")
    require(actor != 0 or 28 in tests, "Missing Toro reaction at C5AE")
    require((272 in tests) == (actor < 5), "Wrong gift exchange speaker")
    for command in range(266,272):
        require((command in tests) == (actor < 5), "Wrong card speaker or seat")
    require(effects <= set(clips), "Shipping model omitted a timed key")
    textures = mesh(main/(base+".bin"), group, model, [labels[i] for i in clips], species+"/GIM")
    cue_order(tracks, labels, clips, actor, timeline)
    states = ["N" if commands[i][0] == 0x8000 else normal_release(commands, i)
              for i in range(1, len(commands)+1)]
    print(f"Command plan {actor} states=" + "".join(states))

    # Direct one-clip commands and their sequences are now in both banks.
    require(effects <= set(extra), "Test model omitted a timed key")
    mesh(isolated/(base+".bin"), group, model, [labels[i] for i in extra], species+"/GIM")
    timed = effect_commands(commands, effects)
    require(timed == effect_commands(tests, effects), "Fixture disagrees on timed commands")
    aliases = effect_commands({i: row for i, row in commands.items()
                               if len(row) == 4 and row[0] == 0x8010 and row[3] == 0x8000}, effects)
    require(len(aliases) == len(effects), "Expected one direct entry per effect motion")
    normal = timed.keys() - aliases.keys()
    print(f"Motion bank {actor} commands " + ",".join(map(str, sorted(normal))) +
          " isolated " + ",".join(map(str, sorted(aliases))))
    return Counter(files=len(files), clips=len(clips), keys=keys, effects=len(effects),
                   commands=len(commands), direct=len(normal), textures=textures)


def verify(game, fixture):
    folder = Path("assets/game/post-profile")
    main, isolated = game/folder, fixture/folder
    require(main.resolve() != isolated.resolve(), "Use a separate test bank")
    total = Counter()
    timeline = dict(hash=hashlib.sha256(), commands=0, past_end=0)
    archive = game/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP"
    with archive.open("rb") as src, mmap.mmap(src.fileno(), 0, access=mmap.ACCESS_READ) as media:
        root = BparArchive(Region(media), alignment=2048)
        for actor, name in enumerate(ACTORS):
            total.update(check_actor(root, main, isolated, actor, name, timeline))
        pack = BparArchive(root.payload(root.by_name("EFFECTMODEL.BPM")))
        require({m.name for m in pack.members if m.name.endswith(".DAK")} ==
                {f"EF{i}.DAK" for i in DESCRIPTORS}, "Effect model set changed")
        for res in sorted(DESCRIPTORS):
            total["textures"] += mesh(main/f"motion-ef{res}.bin", pack, f"EF{res}.DVS",
                                      [f"EF{res}.DAK"], "GIM")
    print("Motion cue timeline", timeline["commands"], "past_end", timeline["past_end"],
          "sha256", timeline["hash"].hexdigest())
    print("Motion inventory " + " ".join(f"{key}={total[key]}" for key in sorted(total)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("fixture", type=Path)
    args = parser.parse_args()
    verify(args.game, args.fixture)
