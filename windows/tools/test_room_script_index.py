"""Verify the public script index against the player's five full local KSC files."""
import argparse
import hashlib
import mmap
import struct
from pathlib import Path

from extract_bpar import BparArchive
from iso_reader import Region
from ksc_format import HEADER_SIZE, validate
from native_code_inventory import ACTORS, read_script_index
from room_game_inventory import game_bindings, inventory


def verify_layout(data):
    # Independently recount the original command boundaries and switch payloads.
    header, rows, references = validate(data)
    at = HEADER_SIZE
    for row in rows:
        if row["offset"] != at or row["code_offset"] != at - HEADER_SIZE or row["end"] <= at:
            raise ValueError("Noncontiguous actor script")
        at = row["end"]
    if at != header.pool_start or at - HEADER_SIZE != header.code_size:
        raise ValueError("Actor code range mismatch")

    targets = {ref["target"] for ref in references if ref["kind"].startswith("code")}
    for op, locals_count, following in ((0x08, 3, 0x90), (0x03, 1, 0x85)):
        sites = [i for i, row in enumerate(rows) if row["opcode"] == op]
        if len(sites) != 1 or not 0 < sites[0] < len(rows) - 1:
            raise ValueError("Unexpected number or position of default bytes")
        i = sites[0]
        before, slot, after = rows[i-1:i+2]
        if (before["opcode"] != 0x30 or data[before["offset"] + 1] != locals_count or
                before["code_offset"] not in targets or slot["code_offset"] in targets or
                slot["end"] != slot["offset"] + 1 or after["opcode"] != following):
            raise ValueError("Default byte no longer follows the referenced prologue")
    padding = [i for i, row in enumerate(rows) if row["opcode"] == 0]
    if (len(padding) not in (1, 2) or padding != list(range(len(rows) - len(padding), len(rows))) or
            rows[padding[0] - 1]["opcode"] != 0x38 or header.pool_start % 4 or
            any(rows[i]["code_offset"] in targets or rows[i]["end"] != rows[i]["offset"] + 1 for i in padding)):
        raise ValueError("Expected unreferenced zero alignment after the final stop")
    return header, rows


def verify_destination_lookup(data, header, rows, key):
    """Check the shared 1113 collection rule and its 11B0 callers."""
    # The five actors have different table slots. Preserve both the opcode
    # and reuse of a slot when comparing the two procedure bodies.
    start, stop = 0x1113, 0x123d
    code = bytearray(data[HEADER_SIZE+start:HEADER_SIZE+stop])
    slots = {}
    for row in rows:
        pc, op = row["code_offset"], row["opcode"]
        if start <= pc < stop and op in (0x99, 0x95):
            offset = pc-start+1
            index = struct.unpack_from("<H", code, offset)[0]
            role = slots.setdefault((op, index), len(slots))
            struct.pack_into("<H", code, offset, role)
    # 1113 tests descriptor[0] before reading descriptor[2], then copies
    # field 10. Only an empty group continues to the usage and mark scans.
    # 11B0 tries the combined mask first and retries with the primary mask.
    if hashlib.sha256(code).hexdigest() != "9eb9b81411c77be7ed4d9a08b69af4d612da5babb789d157314b449069ccab1b":
        raise ValueError(f"{key} changed its destination word selection")
    location, related, words, result, low, marked, reset = slots
    expected = {"NEKO": (0x243f, 0x3dd2), "ROBO": (0x2498, 0x3dd2), "USAGI": (0x2130, 0x3dd3),
                "INU": (0x2012, 0x3dd3), "KAERU": (0x20b4, 0x3dd6)}
    if (location[1], words[1]) != expected[key]:
        raise ValueError(f"{key} changed its destination or dictionary")

    def check(ref, values):
        at = header.constant_start + 4*ref[1]
        stored = struct.unpack_from(f"<{1+len(values)}I", data, at)
        if ref[0] != 0x99 or stored != (0x90000000 | len(values), *values):
            raise ValueError(f"{key} has a different word selection table at {ref[1]:x}")

    check(location, (0,)*6)
    check(result, (0,)*700)
    for ref, terms in ((related, (10, 0, 0, 17, 6, 1)), (low, (4, 4, 5, 17, 6, 1)),
                       (marked, (17, 6, 1)), (reset, (17, 0, 0))):
        check(ref, tuple(0x20000000 | v for v in terms))


def verify_menu_setup(data, bindings):
    # All five programs close the room menu on entry. Only the two GAME6
    # continuations, with a companion or after departure, enable it.
    sites = [pc for pc, service in bindings.items() if service == 78]
    if len(sites) != 3:
        raise ValueError("Unexpected GAME78 site count")
    for pc, before in zip(sites, ("8006848bf002", "8006848bf002", "3001038541"), strict=True):
        prefix = bytes.fromhex(before)
        start = HEADER_SIZE + pc - 3
        flag = 0x86 if pc == sites[2] else 0x87
        if data[start-len(prefix):start+6] != prefix + bytes((0x80, 78, flag, 0x8B, 0xF0, 2)):
            raise ValueError(f"Unexpected GAME78 argument or predecessor at {pc:x}")


def verify_profile_reads(data, bindings):
    # The table loop and the later gender query use separate GAME20 calls.
    table, gender = [HEADER_SIZE + pc for pc, service in bindings.items() if service == 20]
    if (data[table-22:table-15] != bytes.fromhex("900000800bc211") or
            data[table-12:table+5] != bytes.fromhex("950900900000f580149000008bf0028951") or
            data[gender-4:gender+4] != bytes.fromhex("801480048bf00289")):
        raise ValueError("Unexpected GAME20 loop, profile destination or gender call")


def verify_card_participants(data, bindings, key):
    # The five actors relocate the matching globals. Derive their addresses
    # from the ID variable and inspect the operands at each decoded call.
    def site(number):
        (pc,) = (at for at, op in bindings.items() if op == number)
        return HEADER_SIZE + pc

    submit, select, read, identity = (site(i) for i in (50, 51, 52, 69))
    if data[identity-5:identity-2] != bytes((0x80, 69, 0x95)):
        raise ValueError("Missing card ID reference")
    first = int.from_bytes(data[identity-2:identity], "little")
    if (read != select + 8 or
            data[select-17:select-14] != bytes((0x91, 0, 0)) or
            data[select-14:select-11] != bytes((0x95,)) + (first+2).to_bytes(2, "little") or
            data[select-11:read+10] != bytes.fromhex("900100f4510b80339000008bf00280349001008bf0020c90000085f4b3")):
        raise ValueError("Missing ordered participant read into the current row")

    # Three assignments into a temporary five-element table, then GAME50.
    cards = {"NEKO": 0x3151, "ROBO": 0x3151, "USAGI": 0x3152, "INU": 0x3152, "KAERU": 0x3155}[key]
    start = submit - 54
    if data[start:start+5] != bytes((0x4e, 1, 0, 5, 0)):
        raise ValueError("Unexpected participant descriptor size")
    cursor = start+5
    for slot, field in enumerate((1, 21, 22)):
        index = bytes((0x80, slot)) if slot else bytes((0x85,))
        assignment = (bytes((0x91, 1, 0)) + index + bytes((0xf5, 0x95)) +
                      cards.to_bytes(2, "little") + bytes((0x85, 0xf4, 0x80, field, 0xf4, 0x51)))
        if data[cursor:cursor+len(assignment)] != assignment:
            raise ValueError("Unexpected matching profile field")
        cursor += len(assignment)
    if data[cursor:submit] != bytes((0x80, 50, 0x91, 1, 0)):
        raise ValueError("Matching did not receive the temporary table")


def word_layout(rows, actor, entries):
    """One flag per conditional, one group per ordinary topic in code order."""
    from room_game_inventory import word_checks

    checks = word_checks(rows, actor, entries)
    words = []
    ordinary = False
    for row in rows:
        pc, op = row["code_offset"], row["opcode"]
        if op == 0x30:
            ordinary = pc in checks
            if ordinary:
                active = checks[pc]
                words.append("")
        elif ordinary and op in (0x11, 0x12):
            words[-1] += "1" if pc in active else "0"
    if len(words) != len(entries) or sum(s.count("1") for s in words) != sum(map(len, checks.values())):
        raise ValueError("Missing or repeated word request branch")
    return ".".join(words)


def program_layout(rows, size, spans, topics):
    """Align the executable's actual byte ranges with whole 0x30 procedures.

    Two Toro ranges each contain consecutive procedures. Count them separately
    and leave switch records out of the command counts.
    """
    starts, counts = [], []
    for row in rows:
        if row["opcode"] == 0x30:
            starts.append(row["code_offset"])
            counts.append(0)
        if not counts:
            raise ValueError("Script does not start with a procedure")
        counts[-1] += row["opcode"] != -1
    offsets = {start: i for i, start in enumerate(starts)}
    offsets[size] = len(starts)
    live = set()
    end = 0
    for lo, hi in spans:
        if lo not in offsets or hi not in offsets or not end <= lo < hi:
            raise ValueError("Overlapping, split or out-of-order room programs")
        live.update(starts[offsets[lo]:offsets[hi]])
        end = hi
    if not topics or not set(topics) <= live or len(set(topics)) != len(topics):
        raise ValueError("Missing or repeated ordinary entry")
    if any(not 0 < n < 1024 for n in counts):
        raise ValueError("Unexpected command count in a procedure")
    ordinary = set(topics)
    return [n | ((pc in live) << 10) | ((pc in ordinary) << 11)
            for pc, n in zip(starts, counts, strict=True)]


def condition_entries(entrypoint, refs):
    """Match incoming references by source as well as destination, including switch links."""
    inbound = {entrypoint: [-1]}
    for ref in refs:
        if ref["kind"].startswith("code"):
            # A stored code address has no issuing instruction.
            src = ref.get("command_offset", 0) - HEADER_SIZE
            inbound.setdefault(ref["target"], []).append(src)

    def verify(first, last, links=()):
        actual = ((src, dst) for dst in range(first, last+1) for src in inbound.get(dst, ()))
        if first > last or sorted(actual) != sorted(links):
            raise ValueError(f"Changed incoming edges at {first:#x} through {last:#x}")

    return verify


def check_condition_inputs(data, header, rows, actor, review, layout):
    """Check the input of each annotated test against the local script.

    This is a structural check on the pinned version, not execution evidence.
    Offsets are relative to the code section. Negative opcodes are switch keys.
    """
    if not review and actor != "Inu":
        return
    from ksc_format import references
    entries = condition_entries(header.entrypoint, references(data, rows))
    positions = {row["code_offset"]: i for i, row in enumerate(rows)}

    def need(ok, at):
        if not ok:
            raise ValueError(f"{actor} condition input changed at {at:#x}")

    def value(i):
        row = rows[i]
        start, op = row["offset"], row["opcode"]
        if op in (0x20, 0x21):
            return row["references"][0]["target"]
        if op in (-1, 0x13):
            return struct.unpack_from("<I", data, start + (op == 0x13))[0]
        return int.from_bytes(data[start+1:row["end"]], "little")

    def check(i, *items, end=None):
        if end is not None:
            need(i+len(items) == positions[end], end)
        for j, spec in enumerate(items, i):
            r = rows[j]
            if isinstance(spec, tuple):
                need(r["opcode"] == spec[0] and value(j) == spec[1], r["code_offset"])
                if len(spec) == 3:
                    need(spec[0] == 0x20 and data[r["offset"]+1] == spec[2], r["code_offset"])
            else:
                need(r["opcode"] == spec, r["code_offset"])

    def before(at, *items):
        check(positions[at]-len(items), *items)

    def trait_guard(pc):
        before(pc, 0x90, (0x20, 0xad2a if actor == "Toro" else 0xb80c, 1), 0x89)
        check(positions[pc], 0x11)
        entries(pc-6, pc)

    # The same direct call and result test also occur outside the roster.
    # Check them separately without adding rows to the ordinary inventory.
    if actor in ("Toro", "Robo"):
        for pc in ((0x12e6d, 0x1304b) if actor == "Toro" else (0x138b3, 0x13a95)):
            trait_guard(pc)

    for _, _, pc, kind in review:
        need(rows[positions[pc]]["opcode"] == (0x12 if kind == "flag" else 0x11), pc)
        if kind == "H":
            bank, local, read = {"Inu": (0x59c8, 0, 0x187f), "Toro": (0x59b6, 0, 0x186a),
                                 "Robo": (0x59b7, 1, 0x186a)}[actor]
            before(pc, (0x95, bank), (0x90, local), (0x20, read), 0x89)
        elif kind == "W":
            before(pc, (0x90, int(pc == 0x254f2)), (0x80, 255), 0xc0)
        elif kind == "trait":
            trait_guard(pc)
    if actor == "Robo":
        # Rank 2, fireworks. BI 9 reads the clock and BI 11 packs HHMM.
        # The helper writes 10*tens + units into element 0, minutes into 1.
        check(positions[0x2290], (0x30, 2), (0x91, 1), (0x8b, 9), 0x89, (0x8b, 0x10b), 0x89, 0x51,
              (0x90, 0), 0x85, 0xf5, (0x90, 1), (0x80, 12), 0xe2, (0x80, 15), 0xd4, (0x80, 10), 0xd0,
              (0x90, 1), (0x80, 8), 0xe2, (0x80, 15), 0xd4, 0xe0, 0x51, (0x90, 0), (0x80, 1), 0xf5,
              (0x90, 1), (0x80, 4), 0xe2, (0x80, 15), 0xd4, (0x80, 10), 0xd0,
              (0x90, 1), 0x85, 0xe2, (0x80, 15), 0xd4, 0xe0, 0x51, 0x31)
        entries(0x2292, 0x22d6)
        check(positions[0x57bc7], (0x4e, 0x20001), (0x91, 1), (0x20, 0x2290, 1),
              (0x91, 1), (0x20, 0x56db6, 1), 0x80, 0x84, (0x8b, 0x222), 0x48, end=0x57c04)
        # The time prompt only reads the two elements.
        check(positions[0x56db6], (0x30, 3), 0x80, 0x84, (0x8b, 0x222),
              (0x91, 1), (0x90, 0), 0x85, 0xf4, 0x51, 0x48, 0x88,
              (0x91, 1), (0x90, 0), 0x85, 0xf4, 0x51, (0x91, 2), (0x90, 0), (0x80, 1), 0xf4,
              0x51, 0x8e, (0x8b, 0x221), 0x31)
        # Each <=20 arm skips the >20 test. No other entry can bypass the guard.
        hour = ((0x91, 1), 0x85, 0xf4, (0x80, 20))
        ask = ((0x91, 4), 0x88, 0x88, 0x88, (0x8b, 0x321), 0x89, 0x51)
        check(positions[0x57c04], *hour, 0xc3, (0x11, 0x57c1f), 0x48, (0x10, 0x57c3a),
              *hour, 0xc4, (0x11, 0x57c3a), 0x48, end=0x57c3a)
        check(positions[0x57c3a], 0x80, 0x84, (0x8b, 0x222), (0x91, 5), (0x94, 0x16),
              0xf0, 0x51, 0x48, *hour, 0xc3, (0x11, 0x57c87), 0x48, *ask, (0x10, 0x57cbc),
              *hour, 0xc4, (0x11, 0x57cbc), 0x48, *ask, end=0x57cbc)
        entries(0x57bc7, 0x57cbb, ((0x57c0c, 0x57c1f), (0x57c1b, 0x57c3a),
                                    (0x57c27, 0x57c3a), (0x57c5a, 0x57c87)))
    if actor == "Toro":
        # The recorder reads this one procedure from profile 32 before
        # joining the rest of the routes. Pin its switch-free offsets.
        start = positions[0x254d0]
        check(start, (0x30, 3))
        need(positions[0x254f2] == start+16 and positions[0x255ba] == start+52, 0x254f2)
        check(start+16, (0x11, 0x254f9), 0x86, 0x70, 0x31, end=0x254f9)
        check(start+50, 0x87, 0x70, 0x31)

        # Eight switch arms join at 19189. The default returns before the range test.
        i = positions[0x190a7]
        before(0x190a7, (0x8b, 0xa21), 0x89, 0x51, (0x90, 5))
        for answer in range(1, 9):
            check(i, (0x13 if answer == 1 else -1, 0x20000000 | answer),
                  (0x91, 3), 0x88, 0x51, (0x10, 0x19189))
            need(rows[i]["references"][0]["target"] == rows[i+5]["code_offset"], 0x190a7)
            i += 5
        check(i, (-1, 0))
        before(0x19189, 0x87, 0x70, 0x31)
        before(0x191d2, (0x90, 5), (0x80, 1), 0xc5, (0x90, 5), (0x80, 8), 0xc3, 0xc8)
        # Rank 973. No other entry may bypass the first read and set,
        # or enter the question that ends at the earlier success return.
        flag = ((0x95, 0x59af), (0x90, 0))
        read = (*flag, (0x20, 0x186a, 2), 0x89)
        check(positions[0x1e581], (0x30, 6), (0x91, 0), (0x80, 83), 0x51,
              (0x90, 0), (0x20, 0x138aa, 1), *read, end=0x1e59d)
        check(positions[0x138aa], (0x30, 1), (0x21, 0x29b7), *read, end=0x138bc)
        check(positions[0x138bc], (0x12, 0x138d0), *flag, 0x87, (0x20, 0x181a, 3),
              (0x10, 0x138d4), (0x21, 0x9bfe), 0x31)
        entries(0x138ac, 0x138d4, ((0x138bc, 0x138d0), (0x138cc, 0x138d4)))
        check(positions[0x1e59d], (0x12, 0x1e6bc))
        before(0x1e5e7, (0x8b, 0x221), 0x89, (0x80, 1), 0xc0)
        check(positions[0x1e6b9], 0x87, 0x70, 0x31, end=0x1e6bc)
        entries(0x1e583, 0x1e6bb, ((0x1e5e7, 0x1e60b), (0x1e607, 0x1e627)))

        # Bit 83 uses word 2, bit 27. In both helpers the bounds check
        # must admit this word. The writer ORs the mask into a reference
        # and the reader tests for nonzero even at the signed payload bit.
        bank = struct.unpack_from("<7I", data, header.global_start+4*0x59af)
        need(bank == (0x90000006,) + (0,)*6, 0x59af)
        yes, no = (0x87, 0x70, 0x31), (0x86, 0x70, 0x31)
        for start, slot, valid in ((0x181a, 3, 0x1839), (0x186a, 2, 0x1889)):
            check(positions[start], (0x30, slot+1), (0x91, slot), (0x90, 1), (0x80, 28),
                  0xd1, 0x51, (0x90, slot), (0x90, 0), 0xf0, (0x8b, 0x104),
                  0x89, 0xc5, (0x11, valid), *no, end=valid)
        mask = ((0x80, 1), (0x90, 1), (0x80, 28), 0xd2, 0xe3)
        check(positions[0x1839], (0x90, 2), (0x11, 0x1855), (0x90, 0), (0x90, 3),
              0xf5, *mask, 0x67, (0x10, 0x1867), end=0x1855)
        check(positions[0x1867], *yes, end=0x186a)
        check(positions[0x1889], (0x90, 0), (0x90, 2), 0xf4, *mask, 0xd4, 0xb9,
              (0x11, 0x18a2), *yes, *no)
        entries(0x181c, 0x1869, ((0x1832, 0x1839), (0x183c, 0x1855), (0x1851, 0x1867)))
        entries(0x186c, 0x18a4, ((0x1882, 0x1889), (0x189b, 0x18a2)))

        # Both randomized greetings have only speech arms and a common
        # wait. In particular no repeat variant can clear the seen flag.
        for start, count, join in ((0x29b7, 5, 0x2a61), (0x9bfe, 3, 0x9c86)):
            i = positions[start]
            check(i, (0x30, 0), 0x80, 0x84, (0x8b, 0x222), (0x80, count), (0x8b, 0x111), 0x89)
            i += 7
            for key in range(count):
                check(i, (0x13 if key == 0 else -1, 0x20000000 | key), 0x48, (0x10, join))
                need(rows[i]["references"][0]["target"] == rows[i+3]["code_offset"], start)
                i += 3
            check(i, (-1, 0), end=join)
            check(positions[join], 0x80, 0x44, 0x31)
    if actor == "Inu":
        # A loaded 94/95 can yield a reference even across an indirect call.
        # Account for every source of this address, then follow it through
        # the stack until the callee and the caller have both consumed it.
        from collections import Counter
        from ksc_format import references
        from native_verification import INU_HISTORY_RANKS
        from package_room_common_topic import table

        bank, reader = 0x59c8, 0x187f
        need(table(data, header.global_start, bank)[1] == (0,)*6, bank)
        incoming = Counter(ref["target"] for ref in references(data, rows)
                           if ref["kind"].startswith("code"))
        incoming[header.entrypoint] += 1
        marks, declines = set(), {0x18081, 0x3246c}
        for rank, _, pc, kind in review:
            need(kind == "H" and rank in INU_HISTORY_RANKS, pc)
            bit = INU_HISTORY_RANKS.index(rank)
            before(pc, 0x30, (0x91, 0), (0x80, bit) if bit else 0x85, 0x51,
                   (0x95, bank), (0x90, 0), (0x20, reader), 0x89)
            check(positions[pc], (0x11, pc+7), 0x86, 0x70, 0x31)
            i = positions[pc]
            need(data[rows[i-2]["offset"]+1] == 2, pc)  # Pop both arguments.
            need(all(not incoming[r["code_offset"]] for r in rows[i-7:i+4]), pc)
            marks.add(rows[i-4]["code_offset"])
            declines.add(pc+6)
        need(len(marks) == len(INU_HISTORY_RANKS) == 8 and
             {r for r, *_ in review} == set(INU_HISTORY_RANKS), reader)

        # The only assignment is local 2 = bit // 28. Local 0 is consumed
        # once as a copy for BI 4 (length), then by F4 (scalar value).
        # Each exit leaves exactly a Boolean in the result register.
        check(positions[reader], (0x30, 3), (0x91, 2), (0x90, 1), (0x80, 28), 0xd1, 0x51)
        before(0x189b, (0x90, 2), (0x90, 0), 0xf0, (0x8b, 0x104), 0x89, 0xc5, (0x11, 0x189e))
        before(0x18b4, (0x90, 0), (0x90, 2), 0xf4, (0x80, 1), (0x90, 1),
               (0x80, 28), 0xd2, 0xe3, 0xd4, 0xb9, (0x11, 0x18b7))
        for pc in (0x189b, 0x18b4, 0x18b7):
            check(positions[pc], 0x87 if pc == 0x18b4 else 0x86, 0x70, 0x31)
        need(positions[0x18ba] - positions[reader] == 33, reader)
        for row in rows[positions[reader]+1:positions[0x18ba]]:
            pc = row["code_offset"]
            need(incoming[pc] == int(pc in (0x189e, 0x18b7)), pc)

        # Scan the executable's mounted procedures, including event and
        # callback targets. Recheck ownership if child contexts or
        # dynamically loaded scripts ever join this actor's room code.
        group, mounted_reader = -1, False
        for i, row in enumerate(rows):
            op, pc, at = row["opcode"], row["code_offset"], row["offset"]
            group += op == 0x30
            if not layout[group] & 1024:
                continue
            mounted_reader |= pc == reader
            need(op not in (0x28, 0x29) and
                 not (op == 0x8b and data[at+1] in (0x80, 0x90, 0x91, 0xa0)), pc)
            if op in (0x73, 0x94, 0x95) and value(i) == bank:
                need(op == 0x95 and pc in marks, pc)
                marks.remove(pc)
            if 0x2c <= op <= 0x2f and data[at+(4 if op == 0x2c else 1)] == 3:
                need(struct.unpack_from("<H", data, at+2)[0] != bank, pc)
            if op in (0x24, 0x25, 0xf6, 0xf7):
                mode = at + {0x24: 4, 0x25: 3}.get(op, 1)
                need(data[mode] != 3 or struct.unpack_from("<H", data, mode+1)[0] != bank, pc)
            if layout[group] & 2048 and op == 0x31 and rows[i-2]["opcode"] == 0x86:
                need(pc in declines, pc)
                declines.remove(pc)
        need(mounted_reader and not marks and not declines, reader)
        before(0x2683, (0x90, 1), (0x80, 3), 0xc2)
        check(positions[0x2683], (0x11, 0x26af), (0x99, 0x2472), (0x90, 0), (0xf6, 0x603103))
        # The map identifies two helpers by their positions among loaded
        # procedures, even when the caller view includes unmounted code.
        starts = (r["code_offset"] for r in rows if r["opcode"] == 0x30)
        live = [pc for pc, flags in zip(starts, layout, strict=True) if flags & 1024]
        need(live[54:56] == [0x263c, 0x2676], 0x263c)
        from package_room_common_topic import retry_question
        retry_question(data, header, data[HEADER_SIZE:header.pool_start], "INU", 0x2676, 0x29cd)
        # Only the exhausted loop enters the backup. Its one internal
        # branch skips the player substitution when a word was found.
        entries(0x263c, 0x2675, ((0x26af, 0x263c), (0x2655, 0x2660)))
        entries(0x2678, 0x26ba, ((0x26ab, 0x267d), (0x2683, 0x26af), (0x2697, 0x26a3)))
        check(positions[0x2676], (0x30, 2), (0x91, 1), 0x85, 0x51, end=0x267d)
        check(positions[0x2695], 0x23, 0x89, (0x11, 0x26a3), (0x99, 0x2472), 0x84, 0x51,
              0x87, 0x70, 0x31, (0x21, 0xfd1), (0x91, 1), 0x53, (0x10, 0x267d), end=0x26af)
        check(positions[0x26af], (0x21, 0x263c))
    if actor == "Usagi":
        # The lookup is overwritten by a string assignment. Both paths set
        # local 0 before the three-way prompt. Its second arm alone reads it.
        label = (0x88, value(positions[0x3253e]))
        check(positions[0x32526], (0x30, 5), (0x80, 2), (0x8b, 0x111), 0x89, (0x11, 0x32561),
              (0x91, 0), 0x86, 0x51, (0x91, 1), 0x99, 0x84, label, 0x84, 0x87, 0x86,
              (0x20, 0x128c, 6), 0x89, 0x51, (0x91, 1), label, 0x50, end=0x32554)
        check(positions[0x32554], (0x11, 0x3255d), (0x91, 0), 0x87, 0x51,
              (0x10, 0x3257c), (0x91, 0), 0x87, 0x51, (0x91, 1), 0x8e, 0x51, end=0x3257c)
        motion = (0x80, 0x84, (0x8b, 0x222))
        check(positions[0x3257c], *motion, (0x21, 0x9553), *motion, 0x48, (0x91, 2),
              0x88, 0x88, 0x88, (0x8b, 0x321), 0x89, 0x51, (0x90, 2), end=0x325cb)
        check(positions[0x325cb], (0x13, 0x20000001))
        check(positions[0x32684], (0x10, 0x32722), (-1, 0x20000002),
              *motion, 0x48, (0x8b, 0x23), *motion, (0x90, 0), end=0x326ae)
        entries(0x32528, 0x325cb, [(0x3252e, 0x32561), (0x32554, 0x3255d), (0x3255d, 0x3257c)])
        entries(0x32688, 0x326ae, [(0x325cb, 0x32688)])
    if actor in ("Toro", "Robo"):
        robo = int(actor == "Robo")
        table, first = (0x609a, 0x32f5f) if robo else (0x6092, 0x32bdb)
        # (month % 12) / 3 indexes one of four labels. First three matches
        # jump past the fourth test. Require all four labels in table order.
        check(positions[0x2262+robo], 0x30, (0x95, table), (0x21, 0x2246+robo), 0x89,
              (0x80, 12), 0xd2, (0x80, 3), 0xd1, 0xf4, 0x70, 0x31)
        n, *labels = struct.unpack_from("<5I", data, header.global_start+4*table)
        need(n == 0x90000004 and len(set(labels)) == 4 and all(k >> 28 == 5 for k in labels), first)
        before(first, (0x91, 1), (0x21, 0x2262+robo), 0x89, 0x51,
               (0x90, 1), (0x88, labels[1] & 0xfffffff), 0xc0)
        for j, offset in enumerate(labels[1:]+labels[:1]):
            pc = first+32*j
            before(pc, (0x90, 1), (0x88, offset & 0xfffffff), 0xc0)
            if j < 3:
                check(positions[pc], (0x11, pc+24))
                before(pc+24, (0x10, first+116))
        check(positions[first+96], (0x11, first+116))
        check_trait_results(data, rows, positions, check, before, need, robo, entries)


def check_trait_results(data, rows, positions, check, before, need, robo, entries):
    """Trace the return chain back to the two text choices on a successful answer."""
    from package_room_trait_topic import trait_forms
    start, table = (0xb5fd, 0x2b9a) if robo else (0xab1b, 0x2a9e)
    # The third table is populated only for indices 6 through 12.
    trait_forms(data, (table, table+23, table+46))
    shift = start - 0xab1b
    before(0xab82+shift, (0x90, 1), (0x80, 6), 0xc5, (0x90, 1), (0x80, 12), 0xc3, 0xc8)
    check(positions[0xab82+shift], (0x11, 0xabc6+shift), (0x90, 8), (0x11, 0xaba7+shift))
    check(positions[0xaba3+shift], (0x10, 0xabc2+shift), (0x91, 7), 0x87, 0x51)
    check(positions[0xabc2+shift], (0x10, 0xabe9+shift))
    for entry, a, b in ((0xab8d, table, table+46), (0xabac, table+46, table)):
        check(positions[entry+shift], (0x91, 5), (0x99, a), (0x90, 1), 0xf4, 0x51,
              (0x91, 6), (0x99, b), (0x90, 1), 0xf4, 0x51)
    check(positions[0xabc6+shift], (0x91, 5), (0x99, table), (0x90, 1), 0xf4, 0x51,
          (0x91, 6), (0x91, 9), (0x99, table+23), (0x90, 1), 0xf4, 0x51, 0x8e, 0x51, end=0xabe9+shift)

    # Both ASK instructions consume locals 5 and 6 as string labels. A
    # clarification loops. Neither answer may enter past the prompt or
    # replace the returned label with another value.
    check(positions[0xabe9+shift], 0x48, (0x90, 3), 0xb8, (0x11, 0xac1a+shift),
          (0x91, 4), (0x90, 5), (0x90, 6), 0x88, (0x8b, 0x321), 0x89, 0x51,
          (0x10, 0xac28+shift), (0x91, 4), (0x90, 5), (0x90, 6), (0x8b, 0x221), 0x89, 0x51,
          (0x90, 4), (0x80, 3), 0xc0, (0x11, 0xac41+shift), (0x91, 3), 0x53,
          (0x21, 0x420b if robo else 0x41cd), 0x80, 0x44, (0x10, 0xab75+shift), (0x90, 4),
          (0x13, 0x20000001), end=0xac4c+shift)
    setter = (0x20, 0xa8a2+shift, 3)
    for pc, branch, label, reply in ((0xac4c, 0x12, 5, 0xb340 if robo else 0xa862),
                                    (0xac83, 0x11, 6, 0xb361 if robo else 0xa883)):
        at = pc + shift
        check(positions[at], (0x90, 7), (branch, at+23), (0x90, 0), (0x90, 1), 0x87, setter,
              (0x10, at+35), (0x90, 0), (0x90, 1), 0x86, setter, (0x90, label),
              (0x20, reply, 1), (0x90, label), 0x70, 0x31)
    check(positions[0xac7c+shift], (-1, 0x20000002))
    check(positions[0xacb3+shift], (-1, 0), (0x10, 0xab75+shift), end=0xacbb+shift)
    links = [(0xab82, 0xabc6), (0xab89, 0xaba7), (0xaba3, 0xabc2), (0xabc2, 0xabe9),
             (0xac00, 0xac1a), (0xac16, 0xac28), (0xac2e, 0xac41), (0xac44, 0xac7c),
             (0xac4f, 0xac63), (0xac5f, 0xac6f), (0xac7c, 0xacb3), (0xac86, 0xac9a),
             (0xac96, 0xaca6)]
    entries(0xab78+shift, 0xacb7+shift, ((a+shift, b+shift) for a, b in links))

    def returns(entry):
        i = positions[entry]+1
        sites = []
        while i < len(rows) and rows[i]["opcode"] != 0x30:
            if rows[i]["opcode"] == 0x31:
                sites.append(rows[i]["code_offset"])
            i += 1
        return sites

    exits = returns(start)
    need(exits == [0xac7b+shift, 0xacb2+shift], start)
    for entry in (0xacbb+shift, 0xad13+shift, 0xad2a+shift):
        sites = returns(entry)
        need(len(sites) == 1, entry)
        args = ((0x90, 0), (0x90, 1), (0x20, start, 2), 0x89)
        tail = (*args, 0x70) if entry == 0xad2a+shift else (
            (0x91, 2), *args, 0x51, (0x90, 2), 0x70)
        before(sites[0], *tail)
        # A branch may start the sequence, never skip a load or the call.
        entries(rows[positions[sites[0]]-len(tail)+1]["code_offset"], sites[0])
        start = entry


def topic_conditions(data, header, rows, topics, actor, layout):
    """Bind the roster order, procedure, instruction, opcode and both successors."""
    from native_verification import TOPIC_CONDITIONS
    rank_for = {pc: n for n, pc in enumerate(topics)}
    if not rank_for or len(rank_for) != len(topics):
        raise ValueError("Invalid topic condition roster")
    groups, sites = set(), [[] for _ in topics]
    group, rank = -1, None
    for cmd in rows:
        at, op = cmd["code_offset"], cmd["opcode"]
        if op == 0x30:
            group += 1
            index = 0
            rank = rank_for.get(at)
            if rank is not None:
                if rank in groups:
                    raise ValueError("Duplicate ordinary condition owner")
                groups.add(rank)
        if rank is None or op < 0:
            continue
        if op in (0x11, 0x12):
            refs = [ref["target"] for ref in cmd["references"] if ref["kind"] == "code"]
            if len(refs) != 1 or cmd["end"]-cmd["offset"] != 4 or refs[0] == at+4:
                raise ValueError("Missing or repeated conditional successor")
            sites[rank].append((group, index, at, op, at+4, refs[0]))
        index += 1
    if len(groups) != len(topics):
        raise ValueError("Incomplete topic condition roster")
    review = TOPIC_CONDITIONS[actor]
    if len({(n, k) for n, k, _, _ in review}) != len(review):
        raise ValueError("Repeated topic condition review")
    for n, k, pc, _ in review:
        if not (0 <= n < len(sites) and 0 <= k < len(sites[n]) and sites[n][k][2] == pc):
            raise ValueError("Misplaced topic condition")
    check_condition_inputs(data, header, rows, actor, review, layout)
    encoded = "".join(f"{n}/{k}/{g}/{i}/{pc}/{op}/{a}/{b} " for n, group in enumerate(sites)
                      for k, (g, i, pc, op, a, b) in enumerate(group))
    return hashlib.sha256(encoded.encode("ascii")).hexdigest()


def topic_exit_layout(rows, topics):
    """Roster rank -> procedure number, then each return in command order.

    Each additional group of three hex digits holds a command index within
    that procedure and two low bits. Bit 1 means a decline. Bit 0 is reserved
    for later evidence that the game executed the return.
    """
    incoming = {ref["target"] for row in rows for ref in row["references"]
                if ref["kind"].startswith("code")}
    entries = {}
    ordinary = set(topics)
    if not ordinary or len(ordinary) != len(topics):
        raise ValueError("Missing or repeated ordinary topic")
    group = -1
    entry = None
    local = []
    for row in rows:
        pc, op = row["code_offset"], row["opcode"]
        if op == 0x30:
            group += 1
            entry = pc
            local = []
            if entry in ordinary:
                if entry in entries or group >= 4096:
                    raise ValueError("Invalid ordinary procedure index")
                entries[entry] = [f"{group:03x}"]
        if op < 0 or entry not in ordinary:
            continue
        if op == 0x31:
            if (not 3 <= len(local) < 1024 or local[-1] != (pc-1, 0x70)
                    or local[-2] not in ((pc-2, 0x86), (pc-2, 0x87))
                    or pc-1 in incoming or pc in incoming):
                raise ValueError("Ordinary return is not bound to a single literal")
            decline = local[-2][1] == 0x86
            entries[entry].append(f"{(len(local) << 2) | (decline << 1):03x}")
        local.append((pc, op))
    if entries.keys() != ordinary or any(len(parts) == 1 for parts in entries.values()):
        raise ValueError("Missing ordinary return")
    return ".".join("".join(entries[t]) for t in topics)


def call_layout(rows, groups):
    """Bind direct calls to whole procedures. Indirect targets come from the stack."""
    entries = [r["code_offset"] for r in rows if r["opcode"] == 0x30]
    mounted = {pc: bool(n & 1024) for pc, n in zip(entries, groups, strict=True)}
    calls = []
    for i, row in enumerate(r for r in rows if r["opcode"] >= 0):
        op = row["opcode"]
        if not 0x20 <= op <= 0x23:
            continue
        direct = op < 0x22
        references = [r["target"] for r in row["references"] if r["kind"] == "code"]
        if len(references) != int(direct) or (direct and references[0] not in mounted) or i >= 1 << 18:
            raise ValueError("Invalid companion call layout")
        live = direct and mounted[references[0]]
        calls.append(f"{(i<<3) | (live<<2) | (op-0x20):06x}")
    return "".join(calls)


def covers_draw(data, row, bound):
    """The linked case list must end just after all integers in [0, bound)."""
    if not bound or row["switch_arms"] != bound+1:
        return False
    at = row["offset"]+1
    tags = set()
    for _ in range(bound):
        tags.add(struct.unpack_from("<I", data, at)[0])
        at = HEADER_SIZE+int.from_bytes(data[at+4:at+7], "little")
    return not struct.unpack_from("<I", data, at)[0] and tags == set(range(0x20000000, 0x20000000+bound))


def stored_draw_pair(data, rows, pos, incoming):
    """Recognize the two straight-line question shapes with a shared local.

    The first dispatch either sets a different local or displays a message.
    All named arms jump to the same question. The answer can change the
    result register, but the next dispatch reads the original local again.
    Reject a different write, call, join or alternate entry into this span.
    """
    if pos < 6 or rows[pos-1]["opcode"] != 0x90:
        return None

    def raw(i):
        return data[rows[i]["offset"]:rows[i]["end"]]

    def ops(i, j):
        return tuple(r["opcode"] for r in rows[i:j])

    if ops(pos-6, pos) != (0x91, 0x80, 0x8B, 0x89, 0x51, 0x90) or raw(pos-4) != b"\x8b\x11\x01":
        return None
    local = raw(pos-6)[1:]
    bound = raw(pos-5)[1]
    if bound not in (2, 6) or raw(pos-1)[1:] != local or not covers_draw(data, rows[pos], bound):
        return None

    # A linked tag follows each jump. Validate both the physical layout and
    # every link before trusting any incoming edge at an internal boundary.
    arm = (0x91, 0x8E, 0x51, 0x10, -1) if bound == 6 else (0x48, 0x10, -1)
    join = pos+1+bound*len(arm)
    panel = (0x80, 0x84, 0x8B, 0x48, 0x88, 0x88, 0x8B, 0x80, 0x84, 0x8B)
    bridge = ((0x48, 0x80, 0x44) + panel + (0x48, 0x80, 0x44) if bound == 6 else
              (0x48,) + panel + (0x91, 0x94, 0xF0, 0x51, 0x48))
    second = join+len(bridge)+1
    if (second >= len(rows) or ops(join, second+1) != bridge + (0x90, 0x13)
            or raw(second-1)[1:] != local or not covers_draw(data, rows[second], bound)):
        return None
    builtins = [raw(i) for i in range(join, second) if rows[i]["opcode"] == 0x8B]
    if builtins != [b"\x8b\x22\x02", b"\x8b\x21\x02", b"\x8b\x22\x02"]:
        return None
    expected = {join: bound}
    for i in range(pos+1, join, len(arm)):
        tag = i+len(arm)-1
        if (ops(i, tag+1) != arm or raw(i-1)[-3:] != rows[tag]["code_offset"].to_bytes(3, "little")
                or raw(tag-1)[1:] != rows[join]["code_offset"].to_bytes(3, "little")):
            return None
        expected[tag] = 1
    for i in range(pos-5, second+1):
        if (incoming[rows[i]["code_offset"]] != expected.get(i, 0)
                or (rows[i]["opcode"] == 0x91 and raw(i)[1:] == local)):
            return None
    return second


def draw_defaults(data, rows):
    """Exclude defaults by a bounded draw without adding executed arms."""
    from collections import Counter
    from ksc_format import parse_header, references

    incoming = Counter(ref["target"] for ref in references(data, rows) if ref["kind"].startswith("code"))
    incoming[parse_header(data).entrypoint] += 1
    excluded = set()
    switches = []
    for pos, row in enumerate(rows):
        if row["opcode"] != 0x13:
            continue
        switches.append(pos)
        if pos < 3 or row["switch_arms"] < 2:
            continue
        if rows[pos-1]["opcode"] == 0x90:
            second = stored_draw_pair(data, rows, pos, incoming)
            if second is not None:
                excluded.update((pos, second))
            continue
        bound, draw, result = rows[pos-3:pos]
        if (bound["opcode"] not in (0x80, 0x81) or draw["opcode"] != 0x8B or result["opcode"] != 0x89
                or any(step["code_offset"] in incoming for step in (draw, result, row))
                or data[draw["offset"]:result["offset"]] != bytes((0x8B, 0x11, 1))):
            continue
        n = int.from_bytes(data[bound["offset"]+1:draw["offset"]], "little")
        if covers_draw(data, row, n):
            excluded.add(pos)
    return "".join("1" if pos in excluded else "0" for pos in switches)


def scene_inventory(data, header, number):
    """Private input to the loaded-code check. No script text or route claims."""
    from room_outing_cases import SCENE_START, earned_places

    # Read the original tables independently of the two outing pack formats.
    roster, clock, order, initial = (
        (0x59da, 0x28f6, 0x5f92, 12), (0x59e2, 0x29aa, 0x5f9a, 19),
        (0x59e3, 0x260a, 0x5f9b, 3), (0x59f3, 0x24e7, 0x5fab, 16),
        (0x59de, 0x2586, 0x5f96, 11),
    )[number]

    def array(index, size, constant=False):
        base, length = ((header.constant_start, header.constant_count) if constant else
                        (header.global_start, header.global_count))
        if index + size >= length:
            raise ValueError(f"Outing table outside actor {number} at {index:x}")
        tag, *items = struct.unpack_from(f"<{size+1}I", data, base + 4*index)
        if tag >> 28 != 9 or tag & 0x3fff != size:
            raise ValueError(f"Unexpected outing table at {index:x}")
        return items

    periods = [v - 0x20000000 for v in array(clock, 20, True)]
    if not all(0 <= n < 64 for n in periods):
        raise ValueError("Invalid six-period destination mask")
    if array(order, 132) != list(range(0x20000001, 0x20000085)):
        raise ValueError("Unexpected destination order before shuffle")
    kinds = earned_places(number) | {initial}
    expected = {i: k for k in kinds for i in range(SCENE_START[k], SCENE_START[k+1])}
    # These two promptless rows precede the matching manual groups.
    # Each maps to the next scene even when the previous one is absent.
    for i, scene in ((19, 4), (50, 9)):
        if scene not in kinds:
            raise ValueError(f"Missing destination for descriptor {i}")
        expected[i] = scene
    # The last 15 slots include three extra descriptors for this actor's starting place.
    expected.update({118 + 3*number + i: initial for i in range(3)})
    result = bytearray([initial, *periods])
    for i, ref in enumerate(array(roster, 133)):
        if ref >> 16 != 0xb004:
            raise ValueError(f"Bad outing reference for actor {number} row {i}")
        row = array(ref & 0xffff, 9)
        kind = expected.get(i, 0)
        if not kind:
            if any(row):
                raise ValueError(f"Expected empty outing row for actor {number} at {i}")
            result.extend(bytes(6))
            continue
        if row[0] != 0x20000000 + kind or not periods[kind]:
            raise ValueError(f"Unmapped outing for actor {number} row {i}, expected scene {kind}")
        if (row[1] >> 16 != 0xb003 or (row[2] and row[2] >> 16 != 0xb003) or
                row[6] not in (0x10000000, 0x10000001)):
            raise ValueError(f"Invalid outing operands for actor {number} row {i}")
        # A flagged entry can still lack a usable invitation prompt.
        flags = row[6] & 1
        if i in (19, 50) and (not flags or row[8]):
            raise ValueError(f"Expected a promptless offer at {i}")
        if row[8]:
            at = header.pool_start + (row[8] & 0x0fffffff)
            if row[8] >> 28 != 5 or at >= header.pool_end:
                raise ValueError("Bad outing prompt reference")
            # Named actors store an empty prompt as NIL.
            if (not number or data[at]) and not data.startswith(b"DEFAULT\0", at, header.pool_end):
                flags |= 2
        result.extend(struct.pack("<BBHH", kind, flags, row[1] & 0xffff, row[2] & 0xffff))
    return result


def check_program(game, executable, key, number, data, header, rows, *, scenes=True):
    # Feed this actor's code directly to the loaded native reader. It checks
    # every byte before returning its ranges. No game files go into the report.
    import struct
    import subprocess
    from package_room_common_topic import project_list

    args = [executable, "--loaded-code", game / "assets/game/post-profile", str(number), str(header.code_size)]
    payload = data[HEADER_SIZE:header.pool_start]
    if scenes:
        args.append("--scene-index")
        payload += scene_inventory(data, header, number)
    result = subprocess.run(args, input=payload, stdout=subprocess.PIPE,
                            check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    spans = []
    for line in result.stdout.decode("ascii").splitlines():
        p, who, start, end = line.split()
        if p != "Program" or who != str(number):
            raise ValueError(f"{key} returned a range for another companion")
        spans.append((int(start), int(end)))

    roster = project_list(data, key)
    count = struct.unpack_from("<I", roster, 4)[0] & 0x3fff
    entries = struct.unpack_from(f"<{count}I", roster, 8)
    if any(v >> 28 != 7 for v in entries):
        raise ValueError("Missing roster procedure reference")
    roots = [v & 0xfffffff for v in entries]
    groups = program_layout(rows, header.code_size, spans, roots)
    fields = "".join(f"{n:03x}" for n in groups)
    code = []
    switches = []
    for row in rows:
        if row["opcode"] < 0:
            continue
        if row["opcode"] == 0x13:
            width = row["switch_arms"]
            if len(code) >= (1 << 18) or not 1 <= width <= 64:
                raise ValueError("Invalid switch layout")
            switches.append(f"{(len(code)<<6) | (width-1):06x}")
        code.append(row["opcode"])
    conditions = bytearray((len(code)+7)//8)
    for site, op in enumerate(code):
        if op in (0x11, 0x12):
            conditions[site//8] |= 1 << (site%8)
    print(f"program_layout actor={number} ranges={len(spans)} bytes={sum(hi-lo for lo, hi in spans)} "
          f"groups={len(groups)} cells={fields} conditions={conditions.hex()} switches={''.join(switches)} "
          f"calls={call_layout(rows, groups)} draw_defaults={draw_defaults(data, rows)} "
          f"word_checks={word_layout(rows, number, roots)} exits={topic_exit_layout(rows, roots)} "
          f"choices={topic_conditions(data, header, rows, roots, ACTORS[number], groups)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--loaded", type=Path)
    args = parser.parse_args()
    pinned = read_script_index(Path(__file__).resolve().parents[1])
    path = args.game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP"
    with path.open("rb") as src, mmap.mmap(src.fileno(), 0, access=mmap.ACCESS_READ) as media:
        root = BparArchive(Region(media), alignment=2048)
        for actor, key in zip(ACTORS, ("NEKO", "ROBO", "USAGI", "INU", "KAERU"), strict=True):
            pack = BparArchive(root.payload(root.by_name(f"KS{key}.BPM")))
            script = pack.payload(pack.by_name(f"{key}.KSC"))
            data = script.read(0, script.size)
            header, rows = verify_layout(data)
            bindings = game_bindings(data)
            if args.loaded:
                if sum(code == 12 for code in bindings.values()) != 3:
                    raise ValueError(f"{actor} changed its GAME12 call sites")
                check_program(args.game, args.loaded, key, ACTORS.index(actor), data, header, rows)
                print(f"{actor} scene inventory compared 133 positions. Player reachability is separate.")
            verify_menu_setup(data, bindings)
            verify_destination_lookup(data, header, rows, key)
            verify_profile_reads(data, bindings)
            verify_card_participants(data, bindings, key)
            row = inventory(data)
            if row != pinned[actor]:
                raise ValueError(f"{actor} script layout or service bindings differ from the index")
            if sum(row["opcodes"].values()) != row["instructions"] or row["builtins"]["0xF0"] != row["game_calls"]:
                raise ValueError("Unaccounted instructions or GAME calls")
            print(f"Script {actor} rows {row['instructions']} cases {row['switch_cases']} "
                  f"builtins {sum(row['builtins'].values())} calls {row['game_calls']} "
                  f"services {len(row['game_services'])} unresolved {row['game_unresolved']} "
                  f"other {row['game_other_arity']} bindings {row['game_bindings_sha256']}")


if __name__ == "__main__":
    main()
