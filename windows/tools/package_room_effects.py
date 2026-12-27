"""Package the dry single-note SE catalogue and the two-note outing cue."""
from array import array
from pathlib import Path
import hashlib
import struct
import sys

from audio_prepare import inspect_sgd
from iso_reader import Region, require
from model_formats import parse_dak
from package_title_effects import decode_note, one_note


def outing_cue(data, info, sequence):
    # 12A8E calls 1ED8(1,5,96). Both ports begin on the same tick, with no
    # wait or loop. Keep the two pitches and mix before live user gain.
    commands = sequence["disassembly"]["commands"]
    require(len(commands) == 7 and commands[-1]["operation"] == "end",
            "Unexpected outing sound timeline")
    notes = [decode_note(data, info, commands[i:i+3], 3200, sequence["index"]) for i in (0, 3)]
    rate = max(hz for _, hz, _ in notes)
    level = sum(volume for _, _, volume in notes)
    require(rate == 44100 and 0 < level <= 4096, "Invalid outing sound mix")
    frames = max((len(pcm)*rate + hz - 1)//hz for pcm, hz, _ in notes)
    mixed = [0] * frames
    for pcm, hz, volume in notes:
        for frame in range(frames):
            source, fraction = divmod(frame * hz, rate)
            if source >= len(pcm):
                break
            following = pcm[source+1] if source+1 < len(pcm) else 0
            mixed[frame] += volume * ((rate-fraction)*pcm[source] + fraction*following)
    return array("h", (sample // (rate*level) for sample in mixed)), rate, level


def motion_sounds(mesh):
    # RSM1 carries the original DVS followed by the selected original DAKs.
    magic, count, model_size = struct.unpack("<4sII", mesh.read(0, 12))
    require(magic == b"RSM1", "Expected room actor motion bundle")
    pos = 12 + model_size
    sounds = set()
    for _ in range(count):
        size, = struct.unpack("<I", mesh.read(pos, 4))
        motion = parse_dak(mesh.read(pos + 4, size))
        pos += 4 + size
        for obj in motion["objects"]:
            for track in obj["sections"]:
                if track["type"] == 0x40:
                    for tick, word in track["key_words"]:
                        if tick <= motion["duration_word"] and word >> 24 == 6:
                            sounds.add(((word >> 16) & 255, word & 255))
    return sounds


def room_sequence(data, info, bank, seq):
    """Keep dry notes independent of which actor motions are currently loaded."""
    key = bank, seq["group"], seq["index"]
    timeline = seq["disassembly"]
    require(timeline["status"] == "parsed" and seq["format"] == 0 and
            seq["resolution"] == 1000 and seq["volume_l"] == seq["volume_r"] == 4096,
            f"Unsupported room sound sequence {key}")
    commands = timeline["commands"]
    ops = [cmd["operation"] for cmd in commands]
    if ops == ["stop", "end"]:
        return None  # A port command has no dry sample.
    if key == (5, 1, 5):
        return outing_cue(data, info, seq)
    if key in ((5, 1, 1), (5, 1, 3)):
        # A timed pair of loops and a simultaneous pair exceeding the dry level limit.
        require(ops.count("play_region_note") == 2, f"Unexpected multi-note sequence {key}")
        return None
    require(ops == ["play_region_note", "control", "control", "end"],
            f"Unexpected room sound timeline {key}")
    port, program, note, velocity = [op.get("value") for op in commands[0]["operands"]]
    level = commands[1]["operands"][2].get("value")
    require(port == note and program == 0 and velocity == 4096 and level in (3200, 3520, 3840),
            f"Unexpected room note or controller level {key}")
    # one_note checks both controls, the region, pitch and non-looping wave.
    # A zero region gain still has an original sample and a finite duration.
    return one_note(data, info, seq, level)


def room_effects(iso, files):
    entries = []
    absent = []
    secondary = files.get(Path("assets/game/post-profile/actor-5.bin"))
    secondary_sounds = motion_sounds(secondary[0]) if secondary else set()
    # Slot order is the BOOT loader's NEKO, ROBO, USAGI, INU, KAERU, SYS.
    banks = (
        ("SE_CHA_N", "7e54b7aa6ef75ef1907f793f7e672b0231ca651c665b2f1210c9f0d1735d1b82"),
        ("SE_CHA_R", "81f5f040915cfe135ed94c010da260153c86bc0fe20d1f939fdb8e46fc0cb616"),
        ("SE_CHA_U", "711ec561014993926da2bf089e05fa10b1a1debc75271c7763449568c685a90d"),
        ("SE_CHA_I", "6cab9a40d33aec91c7415511683d54dd3ac360c89bacc37c63338688c3b52b73"),
        ("SE_CHA_K", "5ee5ddb3fc743d845325a6ccddf1b98909f753055640c8327c0bafc52f6ad644"),
        ("SE_SYS", "06b0f1fd832a7ab28ed4ffec722f7174734ed8be5a15363e5f4478c3a2ebf020"),
    )
    for bank, (name, digest) in enumerate(banks):
        if bank == 5:
            # 88F8 sends actor 5's motion requests to SE_SYS as well.
            motions = secondary_sounds
        else:
            mesh, _ = files[Path(f"assets/game/post-profile/actor-{bank}.bin")]
            motions = motion_sounds(mesh)
        region = iso.read_file(f"PSP_GAME/USRDIR/data/sound/se/{name}.sgd")
        data = region.read(0, region.size)
        require(hashlib.sha256(data).hexdigest() == digest, f"Unexpected source sound bank {name}")
        info = inspect_sgd(data)
        source, packed = set(), set()
        # inspect_sgd walks SEQD in the original group and index order.
        for seq in info["sequences"]:
            group, index = seq["group"], seq["index"]
            source.add((group, index))
            entry = room_sequence(data, info, bank, seq)
            if entry is None:
                continue
            pcm, rate, level = entry
            packed.add((group, index))
            if sys.byteorder == "big":
                pcm.byteswap()
            entries.append(struct.pack("<6I", bank, group, index, rate, level, len(pcm)) + pcm.tobytes())
        require(len(packed) == (57, 44, 48, 47, 51, 36)[bank] and (motions & source) <= packed,
                f"Incomplete room sound catalogue {name}")
        if bank == 5:
            # Menu, away delivery, CComCard preview and scheduled GAME73.
            required = {(0, index) for index in range(15)} | {(1, 5), (1, 6), (1, 8)}
            require(required <= packed, "Missing system sound")
        # Only a missing SEQD entry can take the silent lookup path at
        # BOOT 558E4 and 587F4. Never turn an unsupported event into silence.
        for group, index in sorted(motions - source):
            absent.append(struct.pack("<3I", bank, group, index))
    body = (struct.pack("<4sI", b"RSE2", len(entries)) + b"".join(entries)
            + struct.pack("<I", len(absent)) + b"".join(absent))
    payload = Region(body + hashlib.sha256(body).digest())
    return {Path("assets/audio/room-effects.bin"): (payload, payload.sha256())}
