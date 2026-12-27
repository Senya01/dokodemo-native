"""Reproduce the two-port delivery reference from an original ISO, without exporting audio."""
import argparse
from decimal import Decimal
from fractions import Fraction
import hashlib
import math
from pathlib import Path
import struct

from audio_prepare import inspect_sgd
from iso_reader import Iso9660, open_iso, require


RATE = 44100
SOURCE = "06b0f1fd832a7ab28ed4ffec722f7174734ed8be5a15363e5f4478c3a2ebf020"


def decode_blocks(data):
    """Unpack each mono ADPCM block as 28 little-endian signed nibbles."""
    prediction = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))
    require(len(data) % 16 == 0, "Partial delivery sample block")
    history = [0, 0]
    samples = []
    for header, flag, packed in struct.iter_unpack("<BB14s", data):
        predictor, shift = divmod(header, 16)
        require(predictor < len(prediction) and shift <= 12 and flag in (0, 1, 4),
                "Unexpected delivery sample format")
        residue = int.from_bytes(packed, "little")
        for _ in range(28):
            residue, delta = divmod(residue, 16)
            predicted = sum(a * b for a, b in zip(prediction[predictor], history))
            value = (predicted + 32) // 64 + (delta if delta < 8 else delta - 16) * 2 ** (12 - shift)
            history = [min(32767, max(-32768, value)), history[0]]
            samples.append(history[0])
        if flag == 1:
            return samples
    raise ValueError("Missing end of delivery sample")


def read_port(data, bank, commands, *, catalogue=False, emit=print):
    play, gain, pan = ([field.get("value") for field in op["operands"]] for op in commands)
    port, program, key, velocity = play
    levels = (3200, 3520, 3840) if catalogue else (3200,)
    require(velocity == 4096 and gain[2] in levels and gain == [port, 0, gain[2], None, None, None] and
            pan == [port, 1, 0, None, None, None], "Unexpected delivery port controls")
    region, = (r for r in bank["regions"] if r["group"] == program and r["note_min"] <= key <= r["note_max"])
    wave = bank["waves"][region["wave_index"]]
    require(region["pitch"] == 4096 and wave["channels"] == 1 and wave["codec"] == 3 and
            wave["loop_start"] == -1, "Expected one mono delivery note")
    offset = wave["data_offset"]
    pcm = decode_blocks(data[offset:offset + wave["data_size"]])
    pitch = Decimal(128 * (key - region["base_note"]) - region["fine_tuning"]) / (12 * 128)
    hz = round(wave["sample_rate"] * Decimal(2) ** pitch)
    left, right = region["volume_l"], region["volume_r"]
    level = left * gain[2] // 4096
    require(0 < hz <= RATE and (level >= 0 if catalogue else level > 0) and any(pcm),
            "Empty or invalid effect note")
    emit(f"port {port} program {program} key {key} wave {wave['index']} Hz {hz} frames {len(pcm)} "
         f"levels {left} {right} gain {level}")
    return port, level, hz, pcm


def resample(hz, pcm):
    # Independent rational-time interpolation with silence after the last sample.
    step = Fraction(hz, RATE)
    size = math.ceil(len(pcm) / step)
    padded = pcm + [0]
    for frame in range(size):
        position = frame * step
        i = math.floor(position)
        yield pcm[i] + (padded[i + 1] - pcm[i]) * (position - i)


def reference(data, *, emit=print):
    require(hashlib.sha256(data).hexdigest() == SOURCE, "Unexpected SE_SYS bank")
    # Only the ISO reader and structural SGXD disassembler are shared with packaging.
    bank = inspect_sgd(data)
    sequence, = (s for s in bank["sequences"] if (s["group"], s["index"]) == (1, 5))
    commands = sequence["disassembly"]["commands"]
    require([c["operation"] for c in commands] == ["play_region_note", "control", "control"] * 2 + ["end"],
            "Expected simultaneous delivery notes without waits or loops")
    ports = [read_port(data, bank, commands[i:i+3], emit=emit) for i in (0, 3)]
    require(ports[0][0] != ports[1][0] and ports[0][2] != ports[1][2], "Missing distinct delivery ports or pitches")
    level = sum(p[1] for p in ports)
    require(max(p[2] for p in ports) == RATE and 0 < level <= 4096, "Unexpected delivery mix format")
    a, b = ([sample * gain for sample in resample(hz, pcm)] for _, gain, hz, pcm in ports)
    frames = max(len(a), len(b))
    a.extend([0] * (frames - len(a)))
    b.extend([0] * (frames - len(b)))
    # The Windows bank quantizes the weighted mono signal before live SE gain.
    dry = [(x + y) // level for x, y in zip(a, b)]
    digest = hashlib.sha256(struct.pack(f"<{frames}h", *dry)).hexdigest()
    emit(f"dry Hz {RATE} frames {frames} level {level} sha256 {digest}")
    stereo = struct.Struct("<hh")
    for setting in range(5):
        gain = (96 // 4) * setting
        scale = (level * gain // 128) * 2896 // 4096
        digest = hashlib.sha256()
        different = [0, 0]
        for sample, x, y in zip(dry, a, b):
            v = sample * scale // 4096
            digest.update(stereo.pack(v, v))
            different[0] += v != (y // level) * scale // 4096
            different[1] += v != (x // level) * scale // 4096
        require(all(bool(n) == bool(setting) for n in different), "A delivery port made no audible PCM contribution")
        emit(f"SE {setting} gain {gain} changed_without_port {different[0]} {different[1]} sha256 {digest.hexdigest()}")
    return dry, RATE, level


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    with open_iso(parser.parse_args().iso) as source:
        region = Iso9660(source).read_file("PSP_GAME/USRDIR/data/sound/se/SE_SYS.sgd")
        reference(region.read(0, region.size))
