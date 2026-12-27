"""Independently derive the Windows effect-bank checksums from a local game ISO.

Read the original banks directly. Nothing is played or exported. The binary
layout and sequence reader are shared with packaging, but the ADPCM decoder,
pitch calculation, interpolation, quantization and gain calculations are not.
"""

import argparse
import hashlib
from pathlib import Path
import struct

from audio_prepare import inspect_sgd
from iso_reader import Iso9660, open_iso, require
from room_away_audio_reference import read_port, reference


BANKS = ("SE_CHA_N", "SE_CHA_R", "SE_CHA_U", "SE_CHA_I", "SE_CHA_K", "SE_SYS")
DISC = "c78d0974f660cd92c1b10a1466ac278625d38e4dd93bfb48f66f090ff7a4c119"
GAIN = 3 * (127 // 4)


def sequence_pcm(data, info, bank):
    """Yield the 282 single notes and the two-port delivery mix in key order."""
    def quiet(line):
        pass

    seen = set()
    for seq in sorted(info["sequences"], key=lambda s: (s["group"], s["index"])):
        key = bank, seq["group"], seq["index"]
        require(key not in seen, "Duplicate sequence")
        seen.add(key)
        commands = seq["disassembly"]["commands"]
        ops = [cmd["operation"] for cmd in commands]
        if ops == ["stop", "end"]:
            require((bank < 5 and key[1:] == (4, 24)) or
                    (bank == 5 and key[1] == 4 and key[2] < 9), "Unrecognized stop command")
            continue
        if key in ((5, 1, 1), (5, 1, 3)):
            # These cues have their own port timings and separate queue tests.
            continue
        if key == (5, 1, 5):
            dry, hz, level = reference(data, emit=quiet)
        else:
            require(ops == ["play_region_note", "control", "control", "end"],
                    "Expected one shot with two controls")
            _, level, hz, dry = read_port(data, info, commands[:3], catalogue=True, emit=quiet)
        yield key, hz, level, dry


def bank_hash(data, bank):
    result = hashlib.sha256()
    count = frames = muted = 0
    for key, hz, level, dry in sequence_pcm(data, inspect_sgd(data), bank):
        # Match the checked native little-endian record. Store original samples
        # even when the region gain silences the entire output.
        result.update(struct.pack("<6I", *key, hz, level, len(dry)))
        result.update(struct.pack(f"<{len(dry)}h", *dry))
        scale = (level * GAIN // 128) * 2896 // 4096
        mono = (sample * scale // 4096 for sample in dry)
        stereo = [v for sample in mono for v in (sample, sample)]
        result.update(struct.pack(f"<{len(stereo)}h", *stereo))
        count += 1
        frames += len(dry)
        muted += level == 0
    return count, frames, muted, result.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    with open_iso(parser.parse_args().iso) as source:
        require(source.size == 422805504 and source.sha256() == DISC, "Unexpected game image")
        iso = Iso9660(source)
        for bank, name in enumerate(BANKS):
            region = iso.read_file(f"PSP_GAME/USRDIR/data/sound/se/{name}.sgd")
            result = bank_hash(region.read(0, region.size), bank)
            print(name, *result, flush=True)


if __name__ == "__main__":
    main()
