"""Read each actor's dated picture diary descriptors and dictionary references."""
import hashlib
import struct

from iso_reader import require
from ksc_format import parse_header


# G408F, count, A366, the A496 call from contact cleanup, and the contiguous
# A083 through A519 helpers (including the actor-specific key and string operands).
DIARIES = {
    "NEKO": (0x408f, 135, 0xa366, 0x89a5f, "233ff2a115d79380ed87c217c4ddd935cc6109581767afccc3154067df9bcb94"),
    "ROBO": (0x408f, 136, 0xae44, 0x67976, "156b75640eb6d4405b34430ad32d4a1ac99a5a03fcc7a96b55e3006005d79fa1"),
    "USAGI": (0x4090, 136, 0xa2a2, 0x6389f, "c6915278e0c03fd4699f11a929614777e0dd3607f63a28f5dc801ff0eec0dc38"),
    "INU": (0x4090, 138, 0xaf9d, 0x67aaf, "2b701345d60afd3a9ff097dcd258ba02437b3a230cbe73a221c9015a869e5809"),
    "KAERU": (0x4093, 135, 0xac6e, 0x678a8, "4492abc0ca4f90cf06712017a16843a41ee6aff203b5a212cfe496420b261903"),
}


def project_diary(script, species):
    base, count, select, contact, digest = DIARIES[species]
    actor = tuple(DIARIES).index(species)
    header = parse_header(script)
    code = script[28:header.pool_start]
    # A356 emits the short zero opcode only for NEKO.
    formatter = select - 0x164 - int(actor != 0)
    require(hashlib.sha256(code[formatter - 0x17f:select + 0x1da]).hexdigest() == digest and
            code[contact:contact+5] == b"\x20\x01" + (select+0x130).to_bytes(3, "little"),
            f"Unknown {species} diary selector or contact cleanup")

    def array(region, index, length=None):
        pos = region + 4*index
        size, = struct.unpack_from("<I", script, pos)
        require(size >> 16 == 0x9000 and (length is None or size & 65535 == length),
                f"Invalid {species} diary table")
        return struct.unpack_from(f"<{size & 65535}I", script, pos+4)

    def text(offset):
        start = header.pool_start + offset
        require(start < header.pool_end, "Invalid diary string reference")
        return script[start:script.index(0, start, header.pool_end)]

    def constant(pc):
        require(code[pc] == 0x99, "Expected diary constant reference")
        return struct.unpack_from("<H", code, pc+1)[0]

    # BI60 is an exact equality on the whole key. The 700-entry result array
    # holds every match, including birthdays coinciding with fixed holidays.
    require(array(header.constant_start, constant(select+2), 3) == (0x20000000, 0x20000000, 0),
            "Unexpected diary comparison")
    array(header.constant_start, constant(select+0x12), 700)
    secondary = tuple(constant(formatter+p) for p in (0x49, 0x82))
    for selector in secondary:
        group, = array(header.constant_start, selector, 1)
        require(group >> 16 == 0xb003 and array(header.constant_start, group & 65535, 3) ==
                (0x20000000, 0x20000006, 0x20000020), "Unexpected diary preferred word filter")
    for p, token in zip((0x62, 0x9b, 0xad, 0xc0, 0xec, 0x101, 0x122, 0x137),
                        (b"$_W1", b"$_W2", b"$_ME", b"$_YOU", b"$_OME", b"$_OYOU", b"$_FME", b"$_FYOU")):
        at = formatter+p
        require(code[at] == 0x88 and text(int.from_bytes(code[at+1:at+4], "little")) == token,
                "Unexpected diary substitution")

    filters = set(secondary)
    out = bytearray(struct.pack("<4s4H", b"RDM1", actor, count, *secondary))
    for index, ref in enumerate(array(header.global_start, base, count)):
        require(ref >> 16 == 0xb004, "Invalid diary row reference")
        key, first, fallback1, second, fallback2, template = array(header.global_start, ref & 65535, 6)
        require(key >> 24 == 0x20 and 1 <= (key >> 20 & 15) <= 10 and
                (index != 6 or key == 0x20400000), "Invalid diary descriptor key")
        for word in (first, second):
            if not word:
                continue
            require(word >> 16 == 0xb003 and word & 65535, "Invalid diary word filter")
            filters.add(word & 65535)
        out.extend(struct.pack("<I2H", key & 0x0fffffff, first & 65535, second & 65535))
        for value, present in ((fallback1, first), (fallback2, second), (template, True)):
            require(value >> 28 == 5, "Invalid diary text tag")
            raw = text(value & 0x0fffffff)
            require(bool(raw) == bool(present) and len(raw) < 200, "Invalid diary text length")
            out.extend(struct.pack("<H", len(raw)))
            out.extend(raw)
    return bytes(out), filters
