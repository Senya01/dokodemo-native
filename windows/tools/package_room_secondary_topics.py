"""Validate the room rumor owner and pack the two NEKO fallback calls."""
from hashlib import sha256
import struct

from iso_reader import require
from ksc_format import parse_code, parse_header


# Saved global, routine selecting and clearing a complete pair, routine digest.
RUMOR_OWNERS = {
    "NEKO":  (0x5995, 0x27ee, "6ab5435cfc07b5ce1fac19a41abed845c5c1cbcf9118140cf46641ea3599c799"),
    "ROBO":  (0x599d, 0x27ef, "9b6eb988df371decef92067bc98bb59e6d60e3c739c4b842a2598c6526df9aa2"),
    "USAGI": (0x599e, 0x2804, "6e433ea0d9196eb6c95e552f334328740b1641affaedb0aae3a2c862e5824f5d"),
    "INU":   (0x59ae, 0x2804, "18a9e549066894f8993ccfbb4f6b962e3b2786a6add55861beebc7cc3e34eb72"),
    "KAERU": (0x5999, 0x2804, "b076612daffca2e999906a668350d7cc33bc2b47ad69bfa1fd84dab667f1c301"),
}


def check_rumor_owner(data, header, species):
    base, take, digest = RUMOR_OWNERS[species]

    def global_word(index):
        return struct.unpack_from("<I", data, header.global_start + index * 4)[0]

    require(global_word(base) == 0x90000003, f"{species} rumor slot count changed")
    for slot in range(3):
        row = base + 4 + 3 * slot
        require(global_word(base + 1 + slot) == 0xb0040000 + row and
                [global_word(row + i) for i in range(3)] == [0x90000002, 0, 0],
                f"{species} new-game rumor pair changed")
    require(sha256(data[28+take:28+take+164]).hexdigest() == digest,
            f"{species} rumor selection or slot consumption changed")
    return take


def project_secondary_topics(data, rows=None):
    header = parse_header(data)
    code = data[28:header.pool_start]
    check_rumor_owner(data, header, "NEKO")

    ranges = ((0x4e27, 0x4e50), (0x89acc, 0x89af7),
              (0x7d629, 0x7d747), (0x7d747, 0x7d779), (0x7d779, 0x7d7ab),
              (0x7d7ab, 0x7d7d4), (0x7d7d4, 0x7d801), (0x7d801, 0x7d848),
              (0x7d848, 0x7d880), (0x7d880, 0x7d8f9))
    blocks = {}
    strings = {}
    if rows is None:
        rows = parse_code(data)
    for start, end in ranges:
        require(code[start] == 0x30 and code[end-1:end+1] == b"\x31\x30",
                "NEKO secondary topic bounds changed")
        blocks[start] = code[start:end]
        for row in rows:
            if start <= row["code_offset"] < end:
                for ref in row["references"]:
                    if ref["kind"] == "pool":
                        at = ref["target"]
                        begin = header.pool_start + at
                        strings[at] = data[begin:data.index(0, begin, header.pool_end)]
    return blocks, strings
