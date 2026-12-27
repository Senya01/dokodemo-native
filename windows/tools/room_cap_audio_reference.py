"""Reproduce the two CComCap PCM references from a local ISO without writing audio."""
import argparse
from decimal import Decimal
from fractions import Fraction
import hashlib
import math
from pathlib import Path
import struct

from audio_prepare import inspect_sgd
from iso_reader import Iso9660, open_iso, require
from room_away_audio_reference import SOURCE


RATE = 44100


def decode(data, wave):
    start = wave["data_offset"]
    blocks = data[start:start + wave["data_size"]]
    samples = [0, 0]
    loop = None
    for head, flag, bits in struct.iter_unpack("<BB14s", blocks):
        if flag == 6:
            loop = len(samples) - 2
        filt, shift = divmod(head, 16)
        a = (0, 60, 115, 98, 122)[filt]
        b = (0, 0, 52, 55, 60)[filt]
        packed = int.from_bytes(bits, "little")
        for _ in range(28):
            packed, nibble = divmod(packed, 16)
            delta = (nibble if nibble < 8 else nibble - 16) * 2 ** (12 - shift)
            sample = delta + (a * samples[-1] - b * samples[-2] + 32) // 64
            samples.append(min(32767, max(-32768, sample)))
        if flag in (1, 3):
            require((flag == 3) == (loop is not None), "Unexpected end flag")
            return samples[2:], loop
    raise ValueError("Missing end marker")


def track(samples, loop, hz, start, stop, extent):
    # Advance an independent fractional sample clock. Rewind at the end of
    # the flagged block, keeping the fractional position across every wrap.
    output = [0] * extent
    i = rest = 0
    for frame in range(start, stop):
        nxt = i + 1
        if nxt == len(samples) and loop is not None:
            nxt = loop
        after = samples[nxt] if nxt < len(samples) else 0
        output[frame] = samples[i] * RATE + (after - samples[i]) * rest
        step, rest = divmod(rest + hz, RATE)
        i += step
        if i >= len(samples) and loop is not None:
            i = loop + (i - len(samples))
    return output


def project(data, bank, seq):
    clock = Fraction()
    ports = {}
    for cmd in seq["disassembly"]["commands"]:
        args = [v.get("value") for v in cmd["operands"]]
        op = cmd["operation"]
        if op == "play_region_note":
            port, program, note, velocity = args
            region, = (r for r in bank["regions"] if r["group"] == program and
                       r["note_min"] <= note <= r["note_max"])
            wave = bank["waves"][region["wave_index"]]
            pcm, loop = decode(data, wave)
            pitch = Decimal((note - region["base_note"]) * 128 - region["fine_tuning"]) / 1536
            hz = round(wave["sample_rate"] * Decimal(2) ** pitch)
            first = math.ceil(clock * RATE)
            last = first + math.ceil(Fraction(len(pcm) * RATE, hz)) if loop is None else None
            ports[port] = [pcm, loop, hz, first, last, region["volume_l"] * velocity // 4096]
        elif op == "control":
            port, selector, value = args[:3]
            if not selector:
                ports[port][5] = ports[port][5] * value // 4096
            else:
                require(selector == 1 and not value, "Expected centre pan")
        elif op == "wait":
            clock += Fraction(args[0], seq["resolution"])
        elif op == "stop":
            ports[args[0]][4] = math.ceil(clock * RATE)
        elif op == "end":
            break
        else:
            raise ValueError("Unsupported sequence operation")
    require(len(ports) == 2, "Expected two independent ports")
    end = max(math.ceil(clock * RATE), *(p[4] for p in ports.values()))
    tracks = []
    for port, (pcm, loop, hz, first, last, level) in ports.items():
        digest = hashlib.sha256(struct.pack(f"<{len(pcm)}h", *pcm)).hexdigest()
        print(f"SYS 1/{seq['index']} port {port} rate {hz} level {level} first {first} last {last} "
              f"frames {len(pcm)} loop {loop} sha256 {digest}")
        tracks.append((track(pcm, loop, hz, first, last, end), level))
    for setting, gain in enumerate((0, 15, 45, 70, 105)):
        channels = [[sample * ((level * gain // 128) * 2896 // 4096) for sample in samples]
                    for samples, level in tracks]
        def quantize(x):
            return min(32767, max(-32768, x // (RATE * 4096)))
        mono = [quantize(a + b) for a, b in zip(*channels)]
        changed = [sum(x != quantize(y) for x, y in zip(mono, ch)) for ch in reversed(channels)]
        require(all(bool(n) == bool(gain) for n in changed), "Lost port or invalid mute")
        stereo = b"".join(struct.pack("<hh", x, x) for x in mono)
        print(f"SE {setting} frames {end} changed_without_port {changed[0]} {changed[1]} "
              f"sha256 {hashlib.sha256(stereo).hexdigest()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    with open_iso(parser.parse_args().iso) as source:
        region = Iso9660(source).read_file("PSP_GAME/USRDIR/data/sound/se/SE_SYS.sgd")
        data = region.read(0, region.size)
    require(hashlib.sha256(data).hexdigest() == SOURCE, "Unexpected SE_SYS bank")
    bank = inspect_sgd(data)
    for index in (1, 3):
        seq, = (s for s in bank["sequences"] if (s["group"], s["index"]) == (1, index))
        project(data, bank, seq)
