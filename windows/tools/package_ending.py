"""Project the staff-roll records from the owner's BOOT, keeping the raw font codes."""
from collections import Counter
import hashlib
from pathlib import Path
import struct

from iso_reader import Region, require


def ending_credits(boot):
    # CEnding, 519A8. The row address is relative to load segment 1.
    header = boot.read(0, 0x80)
    phoff, = struct.unpack_from("<I", header, 28)
    stride, count = struct.unpack_from("<HH", header, 42)
    require((phoff, stride, count) == (0x34, 32, 2), "Unexpected BOOT segments")
    _, offset, base = struct.unpack_from("<III", header, phoff + stride)
    require((offset, base) == (0xE3C00, 0xE3B80), "Unexpected staff table segment")
    def read(address, size):
        return boot.read(0x80 + address, size)

    require(read(0xD8C40, 4) == struct.pack("<I", 0x1956C) and
            read(0xD9074, 4) == struct.pack("<I", 0x1D264), "Unexpected GAME75 dispatch")
    pointer, = struct.unpack("<I", read(0x51A40, 4))
    duration, = struct.unpack("<I", read(0x51A48, 4))
    require((pointer, duration) == (0x244269C4, 0x24031A22), "Unexpected CEnding setup")
    step, = struct.unpack("<f", read(0xDE63C, 4))
    require(0.53841 < step < 0.53842, "Unexpected staff scroll step")

    raw = boot.read(offset + (pointer & 0xFFFF), 167 * 12)
    require(hashlib.sha256(raw).hexdigest() ==
            "4add62b13a57bb799edcfadf4d874c87222fcc1d12bdbd24bfb8c888c1d5464e",
            "Unexpected staff table")
    output = bytearray(struct.pack("<4sHHf", b"ECR1", 166, duration & 0xFFFF, step))
    counts = Counter()
    for i, (kind, height, text) in enumerate(struct.iter_unpack("<ifI", raw)):
        if i == 166:
            require((kind, height, text) == (-1, 13, 0xDE528), "Missing staff terminator")
            break
        require(height.is_integer() and int(height) % 2 == 0 and (kind == 5) == (text == 0), "Invalid staff row")
        value = b""
        if text:
            require(0xDDDB4 <= text < 0xDE528, "Staff label outside the string table")
            value, zero, _ = read(text, min(0xDE528 - text, 128)).partition(b"\0")
            require(value and zero and (kind != 6 or value.count(b" ") == 1), "Invalid staff text")
        output.extend(struct.pack("<BBH", kind, int(height) // 2, len(value)))
        output.extend(value)
        counts[kind] += 1
    require(counts == {0: 4, 1: 24, 2: 18, 3: 6, 5: 33, 6: 81}, "Incomplete staff list")
    result = Region(bytes(output))
    expected = "16e0d8d74de43515854f9da2e0995e5063bc82163aab5e39cbbccecfbfdf5daa"
    require(result.sha256() == expected, "Unexpected staff data or movement")
    return {Path("assets/game/post-profile/staff.bin"): (result, expected)}
