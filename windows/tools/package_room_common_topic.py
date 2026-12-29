"""Toro's ordinary fallback list and directly executable, single-conversation topics."""
from bisect import bisect_left
from pathlib import Path
import struct
from typing import NamedTuple

from extract_bpar import BparArchive
from iso_reader import Region, require
from ksc_format import parse_code, parse_header
from package_room_activity_event import event_targets
from package_room_secondary_topics import check_rumor_owner
from package_room_word_reuse import faces_word_lookup, ordinary_question_filters, project_word_reuse


def table(data, base, index):
    at = base + 4 * index
    header, = struct.unpack_from("<I", data, at)
    require(header >> 28 == 9, "Invalid KSC array header")
    count = header & 0x3fff
    return header, struct.unpack_from(f"<{count}I", data, at + 4)


def phrase_entries(data, h, index):
    """Plain nonempty CT array of script-pool text, in source order."""
    at = h.constant_start + 4 * index
    if index >= h.constant_count:
        return ()
    header, = struct.unpack_from("<I", data, at)
    count = header & 0xfff
    if not count or header != 0x90000000 | count or index + count >= h.constant_count:
        return ()
    entries = struct.unpack_from(f"<{count}I", data, at + 4)
    for entry in entries:
        start = h.pool_start + (entry & 0x0fffffff)
        if entry >> 28 != 5 or start >= h.pool_end or data.find(b"\0", start, h.pool_end) < 0:
            return ()
    return entries


def contact_predicate_terms(terms):
    return bool(terms) and len(terms) <= 96 and len(terms) % 3 == 0 and all(
        field >> 28 == 2 and field & 0xfffffff < 30 and op >> 28 == 2 and op & 0xfffffff <= 8
        and (arg >> 28 == 2 or (arg == 0 and op & 0xfffffff <= 1))
        for field, op, arg in zip(terms[0::3], terms[1::3], terms[2::3])
    )


def contact_word_filter(data, h, ct, flat=False):
    if ct>=h.constant_count or struct.unpack_from("<I",data,h.constant_start+4*ct)[0]>>28!=9:
        return False
    _, groups = table(data,h.constant_start,ct)
    if flat:
        return contact_predicate_terms(groups)
    return bool(groups) and len(groups) <= 16 and all(
        ref >> 16 == 0xb003 and contact_predicate_terms(table(data,h.constant_start,ref&0xffff)[1])
        for ref in groups
    )


NAMED_CONTACTS = {
    "ROBO": (0xbab1,0x5bdb8,0x2661,0x29b8,0x26a6,0x291a,0x2152,0x2926,0x6b2a7),
    "USAGI": (0x989d,0x6206e,0x2676,0x29cd,0x26bb,0x292f,0x2167,0x2586,0x67188),
    "INU": (0x92b1,0x654e7,0x2676,0x29cd,0x26bb,0x292f,0x2167,0x246c,0x6b35f),
    "KAERU": (0x9723,0x66058,0x2676,0x29cd,0x26bb,0x292f,0x2167,0x2502,0x6b170),
}


# Calls for the prompted-word family. These bodies keep their original
# character-specific addresses and use the current actor's vocabulary.
NAMED_PROMPTS = {
    "ROBO": (0x249f,(0x8269,0x9453,0x94b9,0x9344,0x8fcf,0x90f9,0x915e,0x91a4,0x924a,
                     0x3dc2,0x3e90,0x4001,0x2990,0x8295,0x8321,0x8427,0x856c,0x2911),(0x497c,0x492b,0x24a0)),
    "USAGI": (0x2137,(0x8269,0x9450,0x94b6,0x9341,0x8fcc,0x90f6,0x915b,0x91a1,0x9247,
                      0x3dfd,0x3ed4,0x403d,0x29a5,0x8295,0x8321,0x8427,0x856c,0x8622,0x86a3,0x87c6,
                      0x8843,0x88e0,0x8992,0x8a01,0x8aa2,0x8b44,0x8f6a,0x2926,0x96e5),(0x49c7,0x24b5)),
    "INU": (0x2019,(0x8208,0x93f2,0x9458,0x92e3,0x8f6e,0x9098,0x90fd,0x9143,0x91e9,
                    0x3df1,0x3ed2,0x4047,0x29a5,0x8234,0x82c0,0x83c6,0x850b,0x85c1,0x8642,0x8765,
                    0x87e2,0x887f,0x8931,0x89a0,0x8a41,0x8ae3,0x8f0c,0x2926,0x96c8,0x983d),(0x48d8,0x24b5)),
    "KAERU": (0x20bb,(0x8191,0x937b,0x93e1,0x926c,0x8ef7,0x9021,0x9086,0x90cc,0x9172,
                      0x3cc7,0x3d9b,0x3f2c,0x29a5,0x81bd,0x8249,0x834f,0x8494,0x854a,0x85cb,0x86ee,
                      0x876b,0x8808,0x88ba,0x8929,0x89ca,0x8a6c,0x8e95,0x2926,0x4a3b8),(0x489a,0x24b5)),
}


def room_invitation(data, h, species, instructions):
    """Dependencies of the row-zero room event, including its indirect choices."""
    roots = {
        "NEKO": (0x88aaf,0x88d1e,0x88ae8,0x88bf1),
        "ROBO": (0x6666a,0x66fb2,0x666e0,0x66e02,0x66f47),
        "USAGI": (0x62630,0x62d2a,0x62670,0x629c1,0x62a26,0x62807,0x62b44,0x62835),
        "INU": (0x659c1,0x66d8f,0x659fb,0x98b6,0x9f5a),
        "KAERU": (0x66537,0x66da5,0x6656d,0x66cdd,0x66cbc,0x666ce,0x66710,0x66904,
                  0xa773,0x66896,0x667bb,0x669f4,0x66b02,0x66be6),
    }
    entries = set(roots[species])
    if species == "NEKO":
        # In a local word chain the helper selects a reply by the last kana
        # of the player's reading. It patches and clears the last CT operand.
        code = data[28:h.pool_start]
        require(code[0x89148:0x8914d] == bytes((0x20,2,0x32,0x13,0)) and
                table(data,h.constant_start,0x2813)[1] == (0xb00327c9,) and
                table(data,h.constant_start,0x27c9)[1] ==
                tuple(0x20000000 | k for k in (0,6,4, 11,7,2, 0,6,0x1000, 18,0)) + (0,),
                "Invalid local word chain filter")
        entries.add(0x1332)
    lists = {}
    if species=="ROBO":
        # The local bulletin only dispatches a story after finding a
        # visiting Robo card. Opcode 24 passes the owner and companion.
        code = data[28:h.pool_start]
        at = 0x66fb2 + 0x10c
        require(code[at:at+5] == bytes((0x24,2,0xd8,0xca,0)), "Invalid Robo bulletin selector")
        ct = int.from_bytes(code[at+2:at+4], "little")
        _, targets = table(data,h.constant_start,ct)
        starts = {row["code_offset"] for row in instructions if row["opcode"] == 0x30}
        require(len(targets) == len(set(targets)) == 6 and
                all(pc >> 28 == 7 and (pc & 0x0fffffff) in starts for pc in targets),
                "Invalid Robo bulletin procedures")
        lists[ct] = targets
        entries.update(pc & 0x0fffffff for pc in targets)
    if species=="INU":
        # A draw selects the same column from the two seven-entry tables.
        for ct in (0x95f7,0x95ff):
            _, targets = table(data,h.constant_start,ct)
            require(len(targets)==7 and all(pc>>28==7 for pc in targets),
                    "Invalid dog invitation procedures")
            lists[ct] = targets
            entries.update(pc & 0x0fffffff for pc in targets)
    filters = set()
    include = False
    for row in instructions:
        if row["opcode"]==0x30:
            include = row["code_offset"] in entries
        if not include or row["opcode"]!=0x99:
            continue
        ct, = struct.unpack_from("<H",data,row["offset"]+1)
        if contact_word_filter(data,h,ct):
            filters.add(ct)
        elif phrases:=phrase_entries(data,h,ct):
            lists[ct] = phrases
    return entries, filters, lists


WAKE_CHECKS = {
    # Sleep check, current action global, choice counts for waking, dreaming, sleeping.
    "NEKO":  (0x8d524, 0x9a77, (22,20,28)),
    "ROBO":  (0x6b3e5, 0x95e0, (10,10,13)),
    "USAGI": (0x672c8, 0x9875, (58,36,50)),
    "INU":   (0x6b49d, 0x9902, (21,20,28)),
    "KAERU": (0x6b2b0, 0x96c6, (21,20,28)),
}


def room_sleep_check(data, h, species, instructions):
    """Project the three response tables selected by the pre-contact sleep check."""
    entry, action, counts = WAKE_CHECKS[species]
    code = data[28:h.pool_start]

    def callee(offset, argc):
        site = entry + offset
        prefix = bytes((0x20, argc)) if argc else bytes((0x21,))
        require(code.startswith(prefix, site), "Unknown wake call")
        site += len(prefix)
        return int.from_bytes(code[site:site+3], "little")

    require(code.startswith(bytes.fromhex("30 02 91 00 00 80 16 84 8b f0 02"), entry) and
            code.startswith(struct.pack("<BHB", 0x94, action, 0xb9), entry+0x23) and
            code[entry+0x34] == code[entry+0x38] == 0x88 and
            code.startswith(bytes.fromhex("8b 21 02 89 80 01 c0"), entry+0x3c) and
            code.startswith(bytes.fromhex("90 01 00 70 31 87 70 31"), entry+0x88),
            "Unknown sleep question or return")
    camera = callee(0x4e, 1)
    actor = callee(0x64, 1)
    require(camera == callee(0x83, 1) and callee(0x5c, 1) == entry+0xac and
            code.startswith(bytes.fromhex("80 03"), entry+0x5a) and
            code.startswith(bytes.fromhex("81 b2 00"), entry+0x61) and
            code.startswith(bytes.fromhex("8b 23 00"), entry+0x69) and
            code.startswith(bytes.fromhex("80 2c 90 00 00 8b f0 02"), camera+0x15) and
            code.startswith(bytes.fromhex("90 00 00 84 8b 22 02"), actor+10),
            "Unknown camera, posture or actor control during wake-up")
    wake, leave = callee(0x6c, 0), callee(0x7d, 1)
    entries = {entry, wake, leave, callee(0x71, 1)}
    if species == "ROBO":
        # The date in one dream comes from the current KSC calendar.
        entries.update((0x2239, 0x2206, 0x21ac))
    lists = {}
    for site, count in zip((wake+0x1d, leave+0xf, leave+0x17), counts):
        op, ct, mode = struct.unpack_from("<BHB", code, site)
        head, targets = table(data, h.constant_start, ct)
        require(op == 0x25 and mode == 0 and ct not in lists and head == 0x90000000 | count
                and all(v >> 28 == 7 for v in targets), "Unexpected sleep response list")
        lists[ct] = targets
        entries.update(v & 0x0fffffff for v in targets)
    filters = set()
    include = False
    for row in instructions:
        op = row["opcode"]
        if op == 0x30:
            include = row["code_offset"] in entries
        if include and op == 0x99:
            ct, = struct.unpack_from("<H", data, row["offset"]+1)
            if contact_word_filter(data, h, ct):
                filters.add(ct)
            elif phrases := phrase_entries(data, h, ct):
                lists[ct] = phrases
    return entries, filters, lists


def named_contact_labels(data, header, species):
    source_tables = {
        "ROBO": {0x609a: 4, 0x609f: 7},
        "USAGI": {0x609b: 4, 0x60a0: 7},
        "INU": {0x60ab: 4},
        "KAERU": {0x6096: 4},
    }
    labels = {}
    for index, count in source_tables[species].items():
        raw, cells = table(data, header.global_start, index)
        require(raw == (0x90000000 | count) and all(word >> 28 == 5 for word in cells),
                "Invalid calendar label array")
        labels[index] = [word & 0xfffffff for word in cells]
    return labels


def robo_hour_callbacks(data, h):
    choices = table(data, h.constant_start, 0xbf2e)[1]
    require(len(choices)==13 and all(entry >> 28 == 7 for entry in choices),
            "Invalid ROBO hour callbacks")
    return [entry & 0xfffffff for entry in choices]


# Entrypoint, two alternatives in the first word lookup, reading check.
_SELECTORS = {
    "ROBO":  (0x67d3a, 0x2bec, 0x2bfb, 0x29e5),
    "USAGI": (0x63c63, 0x2886, 0x2895, 0x2645),
    "INU":   (0x67e73, 0x2815, 0x2824, 0x2522),
    "KAERU": (0x67c6c, 0x29fb, 0x2a0a, 0x25c1),
}

# Circle dispatcher, pending absolute card row, callback table, history and size.
_PARTNER_TOPICS = {
    "NEKO":  (0x89a8a, 0x2876, 0xe1f3, 0x607d, 48),
    "ROBO":  (0x679a1, 0x292a, 0xcae0, 0x6085, 40),
    "USAGI": (0x638ca, 0x258a, 0x9d5d, 0x6086, 33),
    "INU":   (0x67ada, 0x2470, 0x9608, 0x6096, 31),
    "KAERU": (0x678d3, 0x2506, 0x9a2b, 0x6081, 30),
}


def partner_table(data, h, species):
    entry, cell, ct, history, size = _PARTNER_TOPICS[species]
    head, callbacks = table(data, h.constant_start, ct)
    require(head == 0x90000000 | size and len(set(callbacks)) == size
            and all(v >> 28 == 7 for v in callbacks)
            and struct.unpack_from("<I", data, h.constant_start+4*cell)[0] == 0
            and struct.unpack_from("<BHBH", data, 28+entry+0x25) == (0x25, ct, 3, history),
            f"{species} unexpected previous-partner selector")
    return head, callbacks


# Reader, question, correction dialog and the actor's type-2 keyboard.
_READINGS = {
    "ROBO":  (0x4e20, 0x4cf9, 0x4c89, 0x492b),
    "USAGI": (0x4e74, 0x4d44, 0x4cd4, 0x4976),
    "INU":   (0x4d85, 0x4c55, 0x4be5, 0x4887),
    "KAERU": (0x4d47, 0x4c17, 0x4ba7, 0x4849),
}


# Zero-argument entry, conversation, indirect reaction site and script table.
_RUMORS = {
    "ROBO":  (0x679e3, 0x5c190, 0x5c1ff, 0xbccf),
    "USAGI": (0x6390c, 0x6248e, 0x62504, 0x9a97),
    "INU":   (0x67b1c, 0x65823, 0x65898, 0x94b2),
    "KAERU": (0x67915, 0x66399, 0x6640e, 0x9947),
}


def rumor_callbacks(data, h, species):
    _, _, site, ct = _RUMORS[species]
    head, items = table(data, h.constant_start, ct)
    require(struct.unpack_from("<BHB", data, 28+site) == (0x25, ct, 0)
            and head == 0x90000006 and len(set(items)) == 6 and all(v >> 28 == 7 for v in items),
            f"{species} unexpected rumor reactions")
    return tuple(v & 0x0fffffff for v in items)


def selector_filters(data, species):
    """Check the common draw order and resolve the actor's three filters."""
    code = data[28:parse_header(data).pool_start]
    root, primary, secondary, reading = _SELECTORS[species]

    def target(site, argc):
        size = 1 if not argc else 2
        require(code[site:site+size] == (b"\x21" if not argc else bytes((0x20, argc))),
                f"{species} unexpected selector call at {site:x}")
        return int.from_bytes(code[site+size:site+size+3], "little")

    def lookup(site, expected, mark):
        require(code[site:site+3] == b"\x99" + expected.to_bytes(2, "little")
                and code[site+3:site+5] == bytes((0x84, 0x87 if mark else 0x86))
                and target(site+5, 3) == 0x11b0, f"{species} unexpected contact filter {expected:x}")

    first = target(root+0x46, 0)
    helper = target(first+0x14, 1)
    pair = target(helper+0x0f, 0)
    require(code[first+2:first+11] == bytes.fromhex("80648b1101898028c4"),
            f"{species} unexpected contact draw")
    lookup(pair+5, primary, False)
    lookup(pair+0x1e, secondary, False)
    reader, question, repair, keyboard = _READINGS[species]
    require(target(root+0x139, 0) == reader and target(reader+0x21, 1) == question and
            target(question+0x42, 1) == target(question+0xae, 1) == 0x1488 and
            target(question+0x79, 1) == repair and target(repair+0x2b, 3) == keyboard and
            code[repair+0x23:repair+0x2b] == bytes.fromhex("9103009002008002"),
            f"{species} unexpected reading check or keyboard owner")
    lookup(reader+5, reading, True)
    rumor, body, _, _ = _RUMORS[species]
    take = check_rumor_owner(data, parse_header(data), species)
    require(target(root+0x150, 0) == rumor and target(rumor+8, 2) == take
            and code[rumor+2:rumor+8] == bytes.fromhex("910000910100")
            and target(rumor+0x20, 2) == body,
            f"{species} unexpected rumor selector or pair references")
    day = target(root+0xc0, 1)
    require(day == target(root+0xdf, 1)
            and target(day+0x24, 2) == target(target(root+0x54, 1)+0x16, 2)
            and target(root+0x15e, 0) == NAMED_CONTACTS[species][1],
            f"{species} unexpected calendar or fallback selector")
    for offset, threshold in ((0xb6, 50), (0xd5, 10), (0xf7, 10), (0x113, 20), (0x12f, 23), (0x146, 58)):
        require(code[root+offset:root+offset+3] == bytes((0x80, threshold, 0xc2)),
                f"{species} unexpected selection threshold at {root+offset:x}")
    return {primary, secondary, reading}


# After three unsuccessful draws each dispatcher calls the procedure
# immediately before it. This asks about a word using the existing lesson
# routine. If the filters are empty, that routine accepts the sentinel 600.
def retry_question(data, h, code, species, dispatcher, greeting):
    trait, reply = {"ROBO": (0xb80c,0x4001), "USAGI": (0xac5d,0x403d),
                    "INU": (0xb956,0x4047), "KAERU": (0xb632,0x3f2c)}[species]
    retry = dispatcher+0x39
    require(code[dispatcher+10:dispatcher+14]==bytes((0x80,3,0xc2,0x11)) and
            int.from_bytes(code[dispatcher+14:dispatcher+17],"little")==retry and code[retry]==0x21,
            f"{species} ordinary retry limit changed")
    entry = int.from_bytes(code[retry+1:retry+4],"little")
    body = code[entry:dispatcher]
    require(len(body)==58 and body[:2]==bytes((0x30,1)) and body[5]==body[8]==0x99 and
            body[11:14]==bytes((0x87,0x20,3)) and int.from_bytes(body[14:17],"little")==0x11b0 and
            body[22:26]==bytes((0x80,0xff,0xc0,0x11)) and
            int.from_bytes(body[26:29],"little")==entry+36 and body[32]==0x81 and
            int.from_bytes(body[33:35],"little")==600 and body[36]==0x21 and
            int.from_bytes(body[37:40],"little")==greeting and body[43:45]==bytes((0x20,1)) and
            int.from_bytes(body[45:48],"little")==trait and body[48:52]==bytes((0x80,60,0x44,0x21)) and
            int.from_bytes(body[52:55],"little")==reply and body[57]==0x31,
            f"{species} unknown question after three failed draws")
    filters = struct.unpack_from("<HxH",body,6)
    require(filters[1]==filters[0]+6 and all(contact_word_filter(data,h,index) for index in filters),
            f"{species} invalid retry question filters")
    return entry, filters


def lesson_callbacks(code, rows, scratch):
    """Indirect calls from field 11 on a player name, companion or marked word."""
    # The lesson stores a code value in its table. Ordinary CALL references
    # alone cannot discover it. Only follow the store to this specific field.
    field = b"\x99" + struct.pack("<H", scratch) + b"\x80\x0b\xf5"
    starts = {r["code_offset"] for r in rows if r["opcode"] == 0x30}
    handlers = set()
    for i, row in enumerate(rows):
        if row["opcode"] != 0x8a:
            continue
        at = row["code_offset"]
        if i < 3 or code[at-6:at] != field or rows[i-3]["code_offset"] != at-6:
            continue
        target = row["references"][0]["target"]
        require(code[at+4:at+5] == b"\x51" and target in starts,
                f"Invalid lesson callback at {at:X}")
        handlers.add(target)
    return handlers


def collect_named_contacts(data, species, rows):
    h = parse_header(data)
    code = data[28:h.pool_start]
    roster, entry, dispatcher, greeting, limit, random_range, mood, mood_tick, attention = NAMED_CONTACTS[species]
    pcs = [r["code_offset"] for r in rows]
    starts = [r["code_offset"] for r in rows if r["opcode"]==0x30] + [len(code)]
    entries = set(starts[:-1])
    _, topics = table(data,h.constant_start,roster)
    partner_cell = _PARTNER_TOPICS[species][1]
    _, partner_words = partner_table(data, h, species)
    partners = {v & 0x0fffffff for v in partner_words}
    ops = {0x10,0x11,0x12,0x13,-1,0x20,0x21,0x25,0x30,0x31,0x44,0x48,0x4e,0x50,0x51,0x53,0x5d,
           0x55,0x65,0x67,0x70,0x80,0x81,0x82,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8a,0x8b,0x8e,
           0x90,0x91,0x94,0x95,0x99,0xb2,0xb3,0xb4,0xb8,0xb9,0xbb,0xbc,0xbd,0xc0,0xc1,0xc2,0xc3,0xc4,0xc5,0xc8,0xc9,
           0xd0,0xd1,0xd2,0xd4,0xe0,0xe1,0xe2,0xe3,0xf0,0xf4,0xf5,0xf6}
    flags,dictionary={"ROBO":(0x59aa,0x3dd2),"USAGI":(0x59ab,0x3dd3),
                      "INU":(0x59bb,0x3dd3),"KAERU":(0x59a6,0x3dd6)}[species]
    live_arrays = {dictionary,*(index+flags-0x59a2 for index in (0x59a8,0x59af,0x59b6))}
    live_arrays.update(named_contact_labels(data,h,species))
    for index,count in zip((0x59a8,0x59af,0x59b6),(5,6,6)):
        require(table(data,h.global_start,index+flags-0x59a2)[1]==(0,)*count,
                "Invalid actor contact history array")
    scratch, prompt_helpers, native_prompt_helpers = NAMED_PROMPTS[species]
    helpers = {0x128c,0x123d,greeting,limit,random_range,mood,*prompt_helpers}
    native = {0x11b0,0x1011,0x0fdd,*native_prompt_helpers}
    if species=="ROBO":
        # This shared trait procedure is already part of the verified ROBO bundle.
        native.update((0xb5fd,0x1ea7))
    if species=="INU":
        native.add(0x1ebc)
    require(table(data,h.constant_start,scratch)[1]==(0,)*12,"Invalid prompted-word array")
    def instructions(pc):
        i=bisect_left(starts,pc)
        require(starts[i]==pc,"Missing named actor procedure")
        return rows[bisect_left(pcs,pc):bisect_left(pcs,starts[i+1])]
    retry, retry_filters = retry_question(data, h, code, species, dispatcher, greeting)
    admitted = {entry,dispatcher,attention,retry,*helpers}
    filters, phrases = selector_filters(data,species), {}
    filters.update(retry_filters)
    analyses = {}
    analyzing = set()
    supported_calls = helpers | native

    def analyze(pc):
        if pc in supported_calls:
            return set(), set(), {}
        if pc in analyses:
            return analyses[pc]
        if pc in analyzing or pc not in entries:
            return None
        analyzing.add(pc)
        result = analyze_body(pc)
        analyzing.remove(pc)
        analyses[pc] = result
        return result

    first, travel = PLACE_VISITS[species]
    # The ordinary F30 handler accepts one filter reference at these sites.
    # Outings have separate ownership and may use F30 in other procedures.
    ordered_lookups = {"ROBO": (0x126e7,), "USAGI": (0x122c3,), "INU": (0x12cfa,),
                       "KAERU": (0x12836,0x1c2dc)}[species]
    reader, question, repair, _ = _READINGS[species]
    rumor, story, reaction, _ = _RUMORS[species]

    def analyze_body(pc):
        commands=instructions(pc)
        local_filters, local_phrases = set(), {}
        bodies={pc}
        for i,row in enumerate(commands):
            op, at = row["opcode"],row["code_offset"]
            if op==0x98 and pc in partners and struct.unpack_from("<H",code,at+1)[0]==partner_cell:
                continue
            if op not in ops:
                return None
            # The outing projection includes the shared departure and
            # announcement. Do not copy them into the catalog a second time.
            if (pc in (first,first+0xa3) and op==0x20 and
                    row["references"][0]["target"]==travel):
                continue
            if op in (0x20,0x21) or (species=="ROBO" and op==0x8a):
                # Only the native calls validated by selector_filters.
                if ((pc==question and at in (question+0x42,question+0xae)) or
                        (pc==repair and at==repair+0x2b) or (pc==rumor and at==rumor+8)):
                    continue
                if row["references"][0]["target"]==0xf30:
                    if op!=0x20 or at not in ordered_lookups or code[at+1]!=1 or code[at-3]!=0x99:
                        return None
                    continue
                dependency=analyze(row["references"][0]["target"])
                if dependency is None:
                    return None
                children, word_filters, phrase_lists = dependency
                bodies.update(children)
                local_filters.update(word_filters)
                local_phrases.update(phrase_lists)
            if op==0x25 and pc==story and at==reaction:
                continue
            if op==0x25 and (species!="ROBO" or (code[at+1:at+4]!=bytes.fromhex("982a00") and
                    (at!=0x5e7d5 or code[at+1:at+4]!=bytes.fromhex("2ebf00")))):
                return None
            if op==0x8b:
                service,argc=code[at+1:at+3]
                if species=="ROBO" and pc==0x35023 and at==0x350f3:
                    require((service,argc)==(0xf0,2),"Unknown room period query")
                    continue
                if species=="KAERU" and pc==0x5822b and at==0x583dc:
                    require((service,argc)==(0xf0,2) and code[at-3:at]==bytes.fromhex("801784"),
                            "Unknown actor state query")
                    continue
                if (service,argc) not in ((0x22,2),(0x23,0),(0x11,1),(0x53,1),(0x52,3),(0x63,2),
                                         (4,1),(9,0),(10,1),(11,1),(12,1)) and not (
                    service==0x21 and 1<=argc<=10
                ):
                    return None
            if op==0x94 and struct.unpack_from("<H",code,at+1)[0] not in (0x15,0x16,0x17,flags+1):
                return None
            if op==0x95:
                slot,=struct.unpack_from("<H",code,at+1)
                if species=="ROBO" and (slot,pc) in ((9,0x37865),(0x17,0x56ae5),
                                                      (0x17,0x56a31),(0x17,0x569fe)):
                    continue
                if species=="INU" and (slot,pc,at)==(9,0x51083,0x510b1):
                    continue
                if slot not in live_arrays:
                    return None
            if op==0xf6:
                if species=="ROBO" and pc==0x2900 and at==0x2908:
                    require(code[at-3:at+2]==bytes.fromhex("900000f600"),"Unknown ROBO phrase helper")
                elif (code[at+1]!=0 or i==0 or commands[i-1]["opcode"]!=0x99
                      or not phrase_entries(data,h,struct.unpack_from("<H",code,at-2)[0])):
                    return None
            if op!=0x99:
                continue
            ct,=struct.unpack_from("<H",code,at+1)
            if ct in (scratch,mood_tick+1) or ct==scratch-7:
                continue
            values=phrase_entries(data,h,ct)
            if values and len(values)<=16:
                local_phrases[ct]=[value&0xfffffff for value in values]
            elif contact_word_filter(data,h,ct) or (
                    i+1<len(commands) and commands[i+1]["opcode"]==0x8b
                    and code[at+4:at+6]==bytes.fromhex("6302") and contact_word_filter(data,h,ct,flat=True)):
                local_filters.add(ct)
            else:
                return None
        if commands[-1]["opcode"]!=0x31:
            return None
        return bodies, local_filters, local_phrases

    def merge(projection):
        if projection is not None:
            bodies, word_filters, phrase_lists = projection
            admitted.update(bodies)
            filters.update(word_filters)
            phrases.update(phrase_lists)

    for ref in topics:
        require(ref>>28==7,"Invalid named contact entry")
        merge(analyze(ref&0xfffffff))

    for pc in sorted(partners):
        body = analyze(pc)
        require(body is not None, f"Unresolved {species} partner function {pc:X}")
        merge(body)

    reading_body = analyze(reader)
    require(reading_body is not None, f"Unresolved {species} reading question")
    merge(reading_body)
    for pc in (rumor, *rumor_callbacks(data, h, species)):
        body = analyze(pc)
        require(body is not None, f"Unresolved {species} rumor call at {pc:x}")
        merge(body)
    # Calendar callbacks and the fallback list are distinct. A ROBO hour
    # callback can also register a later response in the lesson frame.
    catalog = event_targets(data,species)
    if species=="ROBO":
        catalog.update(robo_hour_callbacks(data,h))
    for pc in sorted(catalog):
        body=analyze(pc)
        require(body is not None, f"Unresolved {species} catalog function {pc:X}")
        merge(body)

    for helper in prompt_helpers:
        for row in instructions(helper):
            if row["opcode"] in (0x20,0x21):
                merge(analyze(row["references"][0]["target"]))
    for pc in sorted(lesson_callbacks(code, rows, scratch)):
        callback = analyze(pc)
        require(callback is not None, f"Unresolved {species} lesson callback {pc:X}")
        merge(callback)
    # The listed mood routine writes the same native clock owner used by
    # the actor's contact controller. The addresses differ by script.
    require(code[mood:mood+12]==b"\x30\x01\x80\x15\x90\0\0\x8b\xf0\x02\x99"+bytes((mood_tick&255,)),
            "Named contact mood binding changed")
    return admitted, filters, phrases


def project_list(data, actor="NEKO"):
    h = parse_header(data)
    ct, g, count = {
        "NEKO": (0xd090, 0x6018, 1057),
        "ROBO": (0xbab1, 0x6020, 512),
        "USAGI": (0x989d, 0x6021, 490),
        "INU": (0x92b1, 0x6031, 512),
        "KAERU": (0x9723, 0x601c, 547),
    }[actor]
    if actor == "ROBO":
        code = data[28:h.pool_start]
        require(code[0x5bdb8:0x5bdc3] == bytes.fromhex("300099b1ba200161260031") and
                code[0x2672:0x2681] == bytes.fromhex("992c29900000f603206051982c2923"),
                "ROBO fallback selector changed")
    elif actor != "NEKO":
        ordinary = NAMED_CONTACTS[actor][1]
        code = data[28:h.pool_start]
        require(code[ordinary:ordinary+7] == b"\x30\x00\x99"+struct.pack("<H", ct)+b"\x20\x01",
                f"{actor} fallback selector changed")
    header, procedures = table(data, h.constant_start, ct)
    require(header == 0x90000000 | count and all(v >> 28 == 7 for v in procedures), f"{actor} fallback changed")
    history, initial = table(data, h.global_start, g)
    require(history == 0x90000064 and not any(initial), f"{actor} cold F6 history changed")
    partner_g = _PARTNER_TOPICS[actor][3]
    partner_header, targets = partner_table(data, h, actor)
    second, recent = table(data, h.global_start, partner_g)
    require(second == 0x90000014 and not any(recent), "Invalid partner callback history")
    words = (header, *procedures, history, *initial, partner_header, *targets, second, *recent)
    return b"RFL2" + struct.pack(f"<{len(words)}I", *words)


def room_fallback_list_media(root):
    files = {}
    for actor in ("NEKO", "ROBO", "USAGI", "INU", "KAERU"):
        name = "toro" if actor == "NEKO" else actor.lower()
        pack = BparArchive(root.payload(root.by_name(f"KS{actor}.BPM")))
        script = pack.payload(pack.by_name(f"{actor}.KSC"))
        resource = Region(project_list(script.read(0, script.size), actor))
        files[Path(f"assets/game/post-profile/{name}-fallback-list.bin")] = (resource, resource.sha256())
    return files


def outing_rows(data, h, roster=0x59da):
    _, refs = table(data, h.global_start, roster)
    require(len(refs) == 133 and all(ref >> 16 == 0xb004 for ref in refs), "Invalid outing roster")
    for ref in refs:
        header, row = table(data, h.global_start, ref & 0xffff)
        require(header == 0x90000009, "Invalid outing descriptor")
        yield row


def outing_details(data, h, species="NEKO"):
    # 1246F indexes CT2DF7 by the selected scene kind minus one. Its seven
    # slots each hold a fallback phrase list followed by optional word rules.
    def values(ct):
        return table(data, h.constant_start, ct)[1]
    def reference(tag):
        require(tag >> 16 == 0xb003, "Invalid outing group reference")
        return tag & 0xffff
    move = GIFT_SOURCES[species].transfer
    pc = 28 + move - 0x1df
    require(data[pc:pc+6] == bytes.fromhex("300691030099"), "Missing destination detail reference")
    root_index = struct.unpack_from("<H", data, pc+6)[0]
    roots = tuple(reference(tag) for tag in values(root_index))
    require(len(roots) == 19, "Unexpected destination detail roster")
    tables, filters = {}, set()
    for root in roots:
        tables[root] = values(root)
        for tag in tables[root]:
            if not tag:
                continue
            group = reference(tag)
            tables[group] = values(group)
            for index, entry in enumerate(tables[group]):
                item = reference(entry)
                tables[item] = values(item)
                if index:
                    require(len(tables[item]) == 2, "Invalid outing conditional text")
                    filters.add(reference(tables[item][1]))
    return roots, tables, filters


OUTING_ACTORS = (
    # Script, progress global, initial kind, menu call, departure, return, roster, periods, indices.
    ("NEKO", 0x59ae, 12, 0x8df88, 0x13219, 0x1320e, 0x59da, 0x28f6, 0x5f92),
    ("ROBO", 0x59b6, 19, 0x6be49, 0x13c81, 0x13c76, 0x59e2, 0x29aa, 0x5f9a),
    ("USAGI", 0x59b7, 3, 0x67d2c, 0x13820, 0x13815, 0x59e3, 0x260a, 0x5f9b),
    ("INU", 0x59c7, 16, 0x6bf01, 0x142ab, 0x142a0, 0x59f3, 0x24e7, 0x5fab),
    ("KAERU", 0x59b2, 11, 0x6bd14, 0x13d9c, 0x13d91, 0x59de, 0x2586, 0x5f96),
)


# Two calendar questions can lead straight from a new school or employer
# to a visit. Both use a five-argument call and the ordinary transfer mode.
PLACE_VISITS = {
    "NEKO": (0x11b96, 0x13412), "ROBO": (0x1258d, 0x13e7a),
    "USAGI": (0x12169, 0x13a19), "INU": (0x12ba0, 0x144a4), "KAERU": (0x126dc, 0x13f95),
}


def place_visit_entries(species, code, departure):
    first, visit = PLACE_VISITS[species]
    for root, offset, descriptor, scene in ((first, 0x58, 50, 9), (first+0xa3, 0x66, 19, 4)):
        site = root+offset
        require(code[site:site+7] == bytes((0x90, 0, 0, 0x80, descriptor, 0x80, scene))
                and code[site+0x30:site+0x35] == b"\x20\x05"+visit.to_bytes(3, "little"),
                f"{species} changed place visit arguments")
    transfer = GIFT_SOURCES[species].transfer
    announcement = int.from_bytes(code[visit+7:visit+10], "little")
    roster = next(spec[6] for spec in OUTING_ACTORS if spec[0] == species)
    require(code[visit:visit+7] == b"\x30\x05\x90\x03\0\x20\x01"
            and code[announcement:announcement+2] == b"\x30\x01"
            and code[visit+10:visit+17] == b"\x80\x3c\x44\x21"+departure.to_bytes(3, "little")
            and code[visit+23:visit+26] == struct.pack("<BH", 0x95, roster)
            and code[visit+0x52:visit+0x5d] == b"\x90\x02\0\x80\x01\x20\x02"+transfer.to_bytes(3, "little")+b"\x31",
            f"{species} changed place visit departure or transfer")
    return visit, announcement


def actor_outing_source(root, spec):
    name, flag, kind, call, depart, back, roster, clock, order = spec
    pack = BparArchive(root.payload(root.by_name("KS" + name + ".BPM")))
    script = pack.payload(pack.by_name(name + ".KSC"))
    data = script.read(0, script.size)
    h = parse_header(data)
    code = data[28:h.pool_start]
    # The startup owner enables the actor's default kind by OR-ing its bit
    # into a cold tagged integer. Verify the actual call and assignment.
    require(h.entrypoint >= 62, f"{name} missing actor startup")
    initializer = h.entrypoint - 62
    start = int.from_bytes(code[initializer+1:initializer+4], "little")
    setter = int.from_bytes(code[start+6:start+9], "little")
    initial, = struct.unpack_from("<I", data, h.global_start + 4*flag)
    require(initial == 0x20000000 and code[initializer] == 0x21
            and code[start:start+6] == bytes((0x30, 0, 0x80, kind, 0x20, 1))
            and code[start+9:start+10] == b"\x31"
            and code[setter+13:setter+24] == b"\x95" + struct.pack("<H", flag)
                + bytes.fromhex("8001900000e36731"), f"{name} outing enable path changed")
    require(code[call-7:call-3] == b"\x03\0\0\x20"
            and code[call:call+4] == b"\x21" + depart.to_bytes(3, "little")
            and code[call+8:call+12] == b"\x04\0\0\x20"
            and code[call+15:call+19] == b"\x21" + back.to_bytes(3, "little"),
            f"{name} outing menu dispatch changed")
    # Both menu return and departure use the same transfer procedure. Its
    # first call arms the deadline from BI 09 and an inclusive 5..10 roll.
    transfer = int.from_bytes(code[back+7:back+10], "little")
    arm = int.from_bytes(code[transfer+3:transfer+6], "little")
    timer = code[arm+3:arm+5]
    expired = code[arm+22:arm+42]
    require(code[back+5:back+7] == b"\x20\x02"
            and code[depart+0x1f3:depart+0x1f8] == b"\x20\x02" + code[back+7:back+10]
            and code[transfer:transfer+3] == b"\x30\x02\x21"
            and code[arm:arm+3] == b"\x30\0\x99"
            and code[arm+5:arm+15] == bytes.fromhex("8b0900898005800a2002")
            and code[arm+18:arm+22] == bytes.fromhex("89e05131"),
            f"{name} outing deadline calculation changed")
    require(expired[:3] == b"\x30\0\x99"
            and expired[5:] == bytes.fromhex("85f4b8b18b09008998") + timer + bytes.fromhex("c4c87031"),
            f"{name} outing deadline comparison changed")
    _, periods = table(data, h.constant_start, clock)
    _, indices = table(data, h.global_start, order)
    require(len(periods) == 20 and all(v >> 28 == 2 and (v & 0x0fffffff) < 64 for v in periods),
            f"{name} invalid outing time table")
    menu = int.from_bytes(code[depart+0x1c:depart+0x1f], "little")
    shuffle = int.from_bytes(code[menu+12:menu+15], "little")
    require(code[depart+0x18:depart+0x1c] == b"\x80\x03\x20\x02"
            and code[menu+7:menu+12] == b"\x95" + order.to_bytes(2,"little") + b"\x20\x01"
            and indices == tuple(range(0x20000001,0x20000085)),
            f"{name} outing menu no longer scans the source order with a three-place limit")
    require(code[shuffle+0xe:shuffle+0x17] == bytes.fromhex("9102009001008002d1")
            and code[shuffle+0x28:shuffle+0x3f] == bytes.fromhex("9000009001008b110189f5")*2 + b"\x78",
            f"{name} outing menu shuffle changed")
    rows = tuple(outing_rows(data, h, roster))
    # Menu choices borrow the player from global 22 through local 12.
    # Both suffixes end with the ordinary name of the same place.
    for offset, index in ((0x4e, 19), (0x7d, 50)):
        pc = depart + offset
        ref = rows[index][4]
        label = h.pool_start + (ref & 0x0fffffff)
        require(ref >> 28 == 5 and label < h.pool_end, f"{name} missing personal destination")
        end = data.index(0, label, h.pool_end)
        require(code[pc:pc+11] == bytes.fromhex("910000900b00f480") + bytes((index, 0xc0, 0x11))
                and int.from_bytes(code[pc+11:pc+14], "little") == pc+0x2f
                and code[pc+14:pc+29] == bytes.fromhex("910500900b00f5910c00941600f051")
                and code[pc+29:pc+37] == bytes.fromhex("8e16140c0016") + "\u306e".encode("cp932")
                and code[pc+37:pc+42] == data[label:end+1],
                f"{name} unexpected personal place option {index}")
    require(len({row[0] & 0x0fffffff for row in rows if row[0] & 0x0fffffff}) == 15,
            f"{name} expected 15 destination kinds")
    require(any(row[0] == (0x20000000 | kind) for row in rows)
            and periods[kind] & 0x3f, f"{name} starting destination absent from roster")
    return data, h, 1 << kind, periods, indices, rows


class GiftSource(NamedTuple):
    selector: int
    start: int
    transfer: int
    vacancy: int
    inventory: int
    records: int
    empty: int
    relation: int
    lesson: int


# The five scripts have different global arrays, constant pools and procedures.
# Fields are checked against the calls and data below before emitting a bank.
GIFT_SOURCES = {
    "NEKO":  GiftSource(0x89b85, 0x12c61, 0x1264e, 0x2ffd, 0x12780, 0x44ed, 0x290b, 0x27b5, 0x3def),
    "ROBO":  GiftSource(0x67a9c, 0x136a7, 0x13095, 0x2fe7, 0x131c7, 0x44f5, 0x29bf, 0x286c, 0x3ec1),
    "USAGI": GiftSource(0x639c5, 0x13281, 0x12c6d, 0x3022, 0x12d9f, 0x44f6, 0x261f, 0x24ba, 0x3b89),
    "INU":   GiftSource(0x67bd5, 0x13ced, 0x136d5, 0x3016, 0x13807, 0x4506, 0x24fc, 0x2398, 0x3aea),
    "KAERU": GiftSource(0x679ce, 0x137f4, 0x131e0, 0x2eec, 0x13312, 0x44f1, 0x259b, 0x2436, 0x3d01),
}


def gift_procedures(species, script, rows):
    """Follow the delivery calls, leaving the actor and word services at their existing boundaries."""
    layout = GIFT_SOURCES[species]
    code = script[28:parse_header(script).pool_start]
    by_pc = {row["code_offset"]: i for i, row in enumerate(rows)}
    emitted = {layout.start}

    def follow(pc, count, *take):
        require(pc in by_pc and rows[by_pc[pc]]["opcode"] == 0x30, f"Missing {species} gift function {pc:X}")
        i = by_pc[pc]+1
        calls = {}
        while i < len(rows) and rows[i]["opcode"] != 0x30:
            row = rows[i]
            if row["opcode"] in (0x20, 0x21):
                calls[row["references"][0]["target"]] = None
            i += 1
        require(len(calls) == count, f"Unexpected {species} gift calls at {pc:X}")
        ordered = tuple(calls)
        emitted.update(ordered[j] for j in take)
        return ordered

    # Keep the timed caller, three distinct returns and the real home request.
    require(code[layout.selector+0x3a:layout.selector+0x3f] == b"\x20\x01"+layout.start.to_bytes(3, "little")
            and all(code[layout.start+k] == 0x31 for k in (0x1b, 0x28, 0x3b)),
            "Unexpected timed outing return for "+species)
    scene, transfer, receipt = follow(layout.start, 3, 0, 2)
    require(transfer == layout.transfer and receipt == layout.inventory+0x50, "Unexpected return scene")
    # 129FE calls one prelude, picks the two alternatives and runs the
    # actor switches. Services 46/4E, camera, posture and effects are shared.
    body = follow(scene, 21, 0, 1, 2, 3, 4, 5, 7, 11, 12, 13, 14, 15, 18, 19, 20)
    require(body[0] == layout.vacancy and body[18] == layout.vacancy+0x51, "Wrong gift slot handlers")
    follow(body[3], 1, 0)
    prompt, = follow(body[4], 1, 0)
    lookup = follow(prompt, 6, 0, 2, 3)
    follow(lookup[2], 1, 0)
    follow(body[5], 3, 0, 2)
    before = follow(body[1], 5, 0, 1, 2, 3)
    follow(before[1], 7, 1, 4, 5)
    follow(before[2], 6, 0, 2, 3, 4, 5)
    follow(before[3], 3, 1)
    if species == "KAERU":
        follow(body[20], 1, 0)
    _, _, _, window = follow(receipt, 4, 2, 3)
    require(window == layout.inventory, "Wrong gift window owner")
    follow(window, 6, 2, 3, 4, 5)
    require(len(emitted) == 44 + int(species == "KAERU"), "Inconsistent outing gift graph")
    return emitted, scene, body


def gift_entries(species, script, rows):
    return gift_procedures(species, script, rows)[0]


def outing_gifts(data, h, species="NEKO"):
    layout = GIFT_SOURCES[species]
    shift = layout.records - 0x44ed
    initial, = struct.unpack_from("<I", data, h.global_start + 4*(0x6104+shift))
    require(initial == 0x10000001, f"{species} unexpected gift return pose flag")
    # 308E and 3271 scan the same two triples. Only the former remaps
    # evening locations, so keep the full 22-bit masks and source order.
    require(table(data, h.global_start, 0x609f+shift)[1] ==
            (0x20000005, 0x20000006, 0, 0x20000006, 0x20000000, 0),
            "Unexpected location and item group filters")
    require(table(data, h.constant_start, layout.empty)[1] == (0x20000000, 0x20000000, 0),
            "Unexpected vacant slot test")
    require(table(data, h.constant_start, layout.relation+0x5c)[1] == (0xb0030000 | layout.relation,) and
            table(data, h.constant_start, layout.relation)[1] ==
            tuple(0x20000000 | n for n in (0, 6, 4, 11, 7, 2, 10, 0, 0)),
            "Unexpected location word relation predicate")
    _, refs = table(data, h.global_start, layout.records)
    require(len(refs) == 208, "Invalid gift table")
    for item, ref in enumerate(refs):
        require(ref >> 16 == 0xb004, "Invalid gift record reference")
        header, row = table(data, h.global_start, ref & 0xffff)
        require(header == 0x9000000a, "Invalid inventory record size")
        if item >= 170:
            require(not row[6] and row[5] in (0x20000000, 0x20000001),
                    "Unaccounted outing gift")
            continue
        require(row[2] >> 16 == 0xb003 and (not row[3] or row[3] >> 16 == 0xb003) and
                0x20000000 < row[5] < 0x20400000 and row[6] in (0x20000001, 0x20000002) and
                0x20000000 <= row[9] <= 0x20000002, "Invalid outing gift condition")
        yield row


def append_outing_gifts(result, data, h, species="NEKO"):
    shift = GIFT_SOURCES[species].records - 0x44ed
    # 12A9E, 12AC1 and 12AD0 index the actual three actor command tables.
    for index in (0x60c5, 0x60da, 0x60ef):
        _, commands = table(data, h.global_start, index+shift)
        require(len(commands) == 20 and all(v >> 16 == 0x2000 for v in commands),
                "Invalid destination command table")
        result.extend(struct.pack("<20H", *(v & 0xffff for v in commands)))
    for row in outing_gifts(data, h, species):
        result.extend(struct.pack("<IHHBB", row[5] & 0x3fffff, row[2] & 0xffff,
                                  row[3] & 0xffff, row[6] & 3, row[9] & 3))
        for field in (0, 1, 4):
            ref = row[field]
            if not ref and field == 4:
                result.extend(struct.pack("<H", 0xffff))
                continue
            require(ref >> 28 == 5, "Invalid gift text reference")
            begin = h.pool_start + (ref & 0x0fffffff)
            text = data[begin:data.index(0, begin, h.pool_end)]
            require(len(text) <= 512, "Oversized gift text")
            result.extend(struct.pack("<H", len(text)) + text)


def script_text_fallback(boot):
    # BOOT 75778 also converts the input template when BI51 sees a NIL.
    fallback = boot.read(0x80+0xe0760,5)
    require(fallback[-1:]==b"\0" and b"\0" not in fallback[:-1], "Invalid inline text fallback")
    return fallback[:-1]


def append_outing_details(result, data, h, species):
    details, tables, _ = outing_details(data, h, species)
    result.extend(struct.pack("<20H", *details, len(tables)))
    for ct, entries in sorted(tables.items()):
        result.extend(struct.pack("<HH", ct, len(entries)))
        for tag in entries:
            result.extend(struct.pack("<I", tag))
            if tag >> 28 == 5:
                begin = h.pool_start + (tag & 0x0fffffff)
                text = data[begin:data.index(0, begin, h.pool_end)]
                result.extend(struct.pack("<H", len(text)) + text)
            else:
                require(not tag or tag >> 16 == 0xb003, "Invalid destination display rule")


def room_outing_media(root, boot):
    data, h, mask, periods, indices, rows = actor_outing_source(root, OUTING_ACTORS[0])
    result = bytearray(b"ROT7" + struct.pack("<I20B132B", mask, *(v&255 for v in periods+indices)))
    for row in rows:
        kind, primary, secondary = row[:3]
        if not kind:
            require(not any(row), "Unexpected empty outing descriptor")
        else:
            require(kind >> 28 == 2 and 0 < (kind & 0xffff) < len(periods)
                    and primary >> 16 == 0xb003 and (not secondary or secondary >> 16 == 0xb003)
                    and row[4] >> 28 == 5, "Invalid outing fields")
        require(row[6] in ((0x10000000, 0x10000001) if kind else (0,)), "Invalid outing offer flag")
        result.extend(struct.pack("<BHHB", kind & 0xff, primary & 0xffff, secondary & 0xffff, row[6] & 1))
        for ref in (*row[3:6], *row[7:9]):
            if not ref:
                result.extend(struct.pack("<H", 0xffff))
                continue
            require(ref >> 28 == 5, "Invalid outing text reference")
            at = h.pool_start + (ref & 0x0fffffff)
            text = data[at:data.index(0, at, h.pool_end)]
            result.extend(struct.pack("<H", len(text)) + text)
    append_outing_details(result, data, h, "NEKO")
    append_outing_gifts(result, data, h)
    result.extend(script_text_fallback(boot))
    resource = Region(bytes(result))
    files = {Path("assets/game/post-profile/toro-outings.bin"): (resource, resource.sha256())}
    for spec in OUTING_ACTORS[1:]:
        resource = Region(named_outing_media(root, spec))
        files[Path(f"assets/game/post-profile/{spec[0].lower()}-outings.bin")] = (resource, resource.sha256())
    return files


def outing_prompts(bits, species, instructions):
    # The empty-list and destination prompts are adjacent procedures. The
    # latter runs before SELECT. Both issue motion requests to actor zero.
    departure = next(spec[4] for spec in OUTING_ACTORS[1:] if spec[0] == species)
    script = bits[28:parse_header(bits).pool_start]
    def target(offset):
        pc = departure + offset
        require(script[pc] == 0x21, "Unknown outing prompt call")
        return int.from_bytes(script[pc+1:pc+4], "little")

    empty, offered = target(0x29), target(0x3a)
    require(0 < empty < offered < departure and script[offered-1] == 0x31 and
            script[empty:empty+2] == script[offered:offered+2] == b"\x30\x00",
            "Changed outing prompts")
    actions = []
    for row in instructions:
        pc = row["code_offset"]
        if pc < empty:
            continue
        if pc > offered and row["opcode"] == 0x30:
            break
        if row["opcode"] == 0x80 and script[pc+2:pc+6] == b"\x84\x8b\x22\x02":
            actions.append((pc >= offered, script[pc+1]))
    require(actions == [(False, 48), (False, 52), (False, 36), (True, 41)],
            "Changed outing prompt motions")
    return (empty, offered), {action for _, action in actions}


def named_outing_media(root, spec):
    data, h, _, periods, _indices, rows = actor_outing_source(root, spec)
    depart, back = spec[4:6]
    instructions = parse_code(data)
    indices = {row["code_offset"]: i for i, row in enumerate(instructions)}

    def pool(ref):
        if not ref:
            return b""
        require(ref >> 28 == 5, "Invalid outing string reference")
        start = h.pool_start + (ref & 0x0fffffff)
        return data[start:data.index(0, start, h.pool_end)]

    def speech(call, last=False):
        target, = instructions[indices[call]]["references"]
        start = indices[target["target"]]
        messages = []
        for index in range(start, len(instructions) - 1):
            item = instructions[index]
            if index != start and item["opcode"] == 0x30:
                break
            if item["opcode"] == 0x48:
                end = instructions[index + 1]["offset"]
                require(data[end - 1] == 0, "Unterminated outing message")
                messages.append((item["code_offset"], data[item["offset"] + 1:end - 1]))
        require(messages, "Missing outing message")
        return messages[-1 if last else 0]

    def pool_at(pc):
        ref, = instructions[indices[pc]]["references"]
        require(ref["kind"] == "pool", "Invalid outing menu string")
        return pool(0x50000000 | ref["target"])

    out = bytearray(struct.pack("<4sIIB20B", b"NOU4", depart, back, spec[2], *(v & 255 for v in periods)))

    def text(value):
        require(len(value) <= 512, "Oversized outing display string")
        out.extend(struct.pack("<H", len(value)) + value)

    for site, raw in (speech(depart + 0x29, last=True), speech(depart + 0x3a), speech(depart + 0x1d7, last=True)):
        out.extend(struct.pack("<I", site))
        text(raw)
    for pc in (depart + 0xe6, depart + 0x1bc, depart + 0x1c8):
        text(pool_at(pc))
    for row in rows:
        kind, primary, secondary = row[:3]
        require(kind == 0 and not any(row) or kind >> 28 == 2 and 0 < (kind & 255) < len(periods) and
                primary >> 16 == 0xb003 and (not secondary or secondary >> 16 == 0xb003) and row[4] >> 28 == 5,
                "Invalid alternate outing descriptor")
        out.extend(struct.pack("<BHH", kind & 255, primary & 65535, secondary & 65535))
        require(not row[5] or pool(row[5]), "Empty alternate description must be NIL")
        for ref in (row[3], row[4], row[5]):
            text(pool(ref))
        require(row[6] in ((0x10000000, 0x10000001) if kind else (0,)), "Invalid actor outing flag")
        out.append(row[6] & 1)
        text(pool(row[7]))
        text(pool(row[8]))
    append_outing_gifts(out, data, h, spec[0])
    append_outing_details(out, data, h, spec[0])
    return bytes(out)


# The visitor asks for one of nine closing remarks if the room has no
# previously stored message. Keep the table in the current actor's script.
_VISITOR_REPLIES = {
    "NEKO": (0xe95e, 0x2cfd), "ROBO": (0xf4b0, 0x2df5), "USAGI": (0xe8a6, 0x2a8f),
    "INU": (0xf723, 0x2a1e), "KAERU": (0xf314, 0x2c04),
}

# First-contact helper, call offset after the actor's category labels,
# and the dictionary predicate in the question about a recorded answer.
_VISITOR_REPORTS = {
    "NEKO":  (0x10b3d, 0xc8, 0x28f4),
    "ROBO":  (0x1168f, 0xca, 0x29a8),
    "USAGI": (0x10a85, 0xc8, 0x2608),
    "INU":   (0x11902, 0xce, 0x24e5),
    "KAERU": (0x114f3, 0xce, 0x2584),
}


def visitor_replies(data, h, species):
    site, index = _VISITOR_REPLIES[species]
    head, words = table(data, h.constant_start, index)
    require(struct.unpack_from("<BHB", data, 28+site) == (0x25, index, 0)
            and head == 0x90000009 and len(set(words)) == 9 and all(v >> 28 == 7 for v in words),
            f"{species} unexpected visitor remarks")
    return index, tuple(v & 0x0fffffff for v in words)


def visitor_lesson_filter(data, h, species):
    # The helper shared by a first and later visit supplies one group of
    # dictionary conditions. Keep the table local to the current companion.
    key = _VISITOR_REPLIES[species][1] - 0xdd
    head, groups = table(data, h.constant_start, key)
    require(head == 0x90000001 and groups == (0xb0030000 | (key-7),)
            and table(data, h.constant_start, key-7)[1] ==
            (0x20000000, 0x20000006, 0x20000004, 0x2000000b, 0x20000007, 0x20000002),
            f"{species} unexpected visitor lesson criteria")
    return key


def visitor_quiz_data(data, h, species):
    # The switch immediately before the two quizzes writes the category
    # name through an argument and returns the matching dictionary filter.
    code = data[28:h.pool_start]
    start = _VISITOR_REPLIES[species][0] - 0x987
    require(code[start:start+6] == b"\x30\x02\x90\x00\x00\x13",
            f"{species} missing quiz category switch")
    filters = set()
    for category in range(17):
        arm = start+6+category*20
        require(int.from_bytes(code[arm:arm+4], "little") == (0x20000000 | category)
                and int.from_bytes(code[arm+4:arm+7], "little") == arm+20
                and code[arm+7:arm+11] == b"\x90\x01\x00\x88"
                and code[arm+14:arm+16] == b"\x51\x99"
                and code[arm+18:arm+20] == b"\x70\x31",
                f"{species} unexpected guest quiz category {category}")
        filters.add(struct.unpack_from("<H", code, arm+16)[0])
    require(len(filters) == 17, f"{species} incomplete guest quiz categories")
    return start, filters


def visitor_filters(data, h, species):
    _, entries = visitor_replies(data, h, species)
    code = data[28:h.pool_start]
    filters = {_VISITOR_REPORTS[species][2]}
    for entry in entries:
        require(code[entry+5] == code[entry+8] == 0x99 and
                code[entry+11:entry+20] == b"\x84\x84\x87\x86\x20\x06\x8c\x12\x00",
                f"{species} unexpected visitor remark lookup")
        filters.update(struct.unpack_from("<H", code, entry+i)[0] for i in (6, 9))
    _, base = _VISITOR_REPLIES[species]
    filters.update(base+offset for offset in (0x17, 0x1d, 0x2c, 0x32, 0x41, 0x47))
    filters.add(visitor_lesson_filter(data, h, species))
    filters.update(visitor_quiz_data(data, h, species)[1])
    # Toro reads flat BI63 predicates from his topic data.
    return filters if species == "NEKO" else filters | {base+0x49, base+0x50}


def visitor_question_phrases(data, h, key):
    """Keep the editor's four endings followed by the two replies for each of five rows."""
    _, groups = table(data, h.constant_start, key)
    require(len(groups) == 5 and all(ref >> 16 == 0xb003 for ref in groups),
            "Invalid question ending groups")
    rows = [table(data, h.constant_start, ref & 0xffff)[1] for ref in groups]
    require(all(len(row) == 3 for row in rows) and rows[4][0] == 0,
            "Invalid visitor question layout")
    words = tuple(row[0] for row in rows[:4]) + tuple(reply for row in rows for reply in row[1:])
    require(all(word >> 28 == 5 for word in words), "Invalid visitor question text reference")
    return words


def visitor_question_lists(data, h, key):
    """Keep the original question endings and the comparison labels in separate lists."""
    comparison = key + 0x1a
    labels = phrase_entries(data, h, comparison)
    require(len(labels) == len(set(labels)) == 3, "Invalid visitor comparison labels")
    return {key: visitor_question_phrases(data, h, key), comparison: labels}


def introduction_wait(data, h, root):
    """Resolve the timed local introduction from the selected actor's dispatcher."""
    code = data[28:h.pool_start]

    def call(pc, argc=0):
        prefix = b"\x21" if not argc else bytes((0x20, argc))
        require(code[pc:pc+len(prefix)] == prefix, "Missing introduction call")
        return int.from_bytes(code[pc+len(prefix):pc+len(prefix)+3], "little")

    def variable(pc, opcode):
        require(code[pc] == opcode, "Missing introduction operand")
        return struct.unpack_from("<H", code, pc+1)[0]

    def builtin(pc, function, argc):
        require(struct.unpack_from("<3B", code, pc) == (0x8b, function, argc),
                "Unexpected introduction built-in or argument count")

    def jumps_to(pc, target, opcode=0x11):
        return code[pc] == opcode and int.from_bytes(code[pc+1:pc+4], "little") == target

    entry, resume = call(root+0x1a3), call(root+0x26f, 1)
    idle, finish = call(root+0x290), call(resume+0x2e)
    require(code[idle+2:idle+7] == b"\x4e\0\0\x11\0" and
            code[idle+0x44:idle+0x49] == b"\x91\0\0\xf6\0",
            "Expected the local 17-action introduction array")
    clear = call(finish+2)
    require(call(root+0x2a1, 1) == resume and call(resume+0x4d, 2) == call(resume+0x68, 2)
            and finish + 0x11 == entry, "Inconsistent introduction return")
    require(variable(root+0x295, 0x98) == variable(resume+0x6d, 0x99)
            and code[resume+0x70:resume+0x76] == b"\x8d\x81\x10\x0e\xe0\x51"
            and code[root+0x29d:root+0x2a1] == b"\x80\x1e\x44\x87",
            "Inconsistent introduction deadline")
    conditions = table(data, h.constant_start, variable(clear+5, 0x99))[1]
    actions = table(data, h.constant_start, variable(clear+8, 0x99))[1]
    require(conditions == (0x20000000, 0x20000006, 0x20000001) and
            actions == tuple(v for i in range(7) for v in (0x20000000+i, 0x20000000, 0)),
            "Unexpected temporary question cleanup")
    # Event (12,5) returns to the player branch of the same room dispatcher.
    # Follow the actor-specific addresses for the identity question and reply.
    visit = call(root+0x174)
    greeting, identity = call(visit+2), call(visit+0x14)
    choices, owner = call(identity+0x11, 1), call(identity+0x26)
    name = call(identity+0x5d)
    require(call(choices+5) == call(entry+0x15) and choices == call(entry+0x15)+0x11
            and call(identity+0x30, 2) == call(root+0x1bd, 2)
            and call(identity+0x8b) == owner, "Inconsistent local introduction route")
    # A nonempty name different from the player is checked against
    # every friend card. A duplicate explains the conflict and reopens
    # the editor with the same introduction owner.
    lookup = call(name+0x46, 1)
    conflict = call(name+0x60, 1)
    require(call(name+0x5a, 1) == call(identity+0xda, 1)
            and code[name+0x65:name+0x69] == b"\x10" + (name+11).to_bytes(3, "little"),
            "Unexpected visitor retry path")
    # Resolve first introductions from the current actor's dispatcher. The
    # birthday question uses the same table as the prepared question menu.
    create, tell = call(identity+0xa3, 1), call(identity+0x108, 2)
    record, follow = call(identity+0x122, 2), call(identity+0x12a, 1)
    gender, question = call(tell+0x3b, 2), call(tell+0x8b, 3)
    copy, ask = call(question+0x7b, 2), call(question+0x8c, 3)
    category, goodbye = call(ask+0x165, 3), call(tell+0x100, 3)
    birthday = call(category+0x1c, 3)
    save_answer = call(birthday+0x154, 6)
    book, vacant = variable(0x1367, 0x95), variable(0x136d, 0x99)
    require(create+0x6a == name and call(create+5) == 0x1360 and call(create+0x60, 2) == 0x154b
            and book == variable(call(choices+5)+2, 0x95)
            and table(data, h.constant_start, vacant)[1] == (0x20000000, 0x20000000, 0),
            "Unexpected visitor card allocation")
    set_flag, clear_flag = call(identity+0xb0, 3), call(record+0xb1, 3)
    require(call(tell+0x51, 2) == gender and clear_flag == set_flag+0x12
            and call(record+9, 3) == call(record+0x20, 3) == set_flag
            and variable(call(question+0xe, 1)+0x14, 0x95) == variable(copy+0x19, 0x95),
            "Unexpected visitor card update")
    first = {tell, record, follow, gender, question, copy, ask, category, birthday, goodbye, save_answer,
             call(gender+0x15, 1), call(tell+0xf), call(tell+0x16, 1), call(tell+0x7b, 2),
             call(tell+0xaa, 1), call(tell+0xd9), call(ask+0x119, 2),
             call(birthday+0x3e, 2), call(birthday+0xed), call(birthday+0x117),
             call(goodbye+0x61, 2), set_flag, clear_flag}
    # E9BE asks for the month and day and checks them together. 1CE0
    # stores month and day from the year-2000 calendar before the reply.
    select_date, encode_date = call(birthday+0x63, 1), call(birthday+0x9b, 3)
    first.update({select_date, call(select_date+0x319, 2), encode_date, call(encode_date+0x36, 1),
                  call(birthday+0xba, 1), call(goodbye+0x1c, 2), call(goodbye+0x2e, 3),
                  call(goodbye+0x48, 1)})
    # B01A's returning-guest choice hides the title around GAME38. Its
    # result is a friend-table index, not the position in a sorted list.
    pick = call(choices+0xbc)
    notebook = call(pick+0x11)
    require(pick == notebook+0x16 and
            variable(notebook+2, 0x95) == variable(notebook+0x11, 0x94) == variable(copy+0x19, 0x95)+0x7e5
            and code[notebook+5:notebook+0xd] == b"\x84\x51\x80\x26\x84\x8b\xf0\x02"
            and code[pick+8:pick+0xd] == b"\x80\x2a\x85\x8b\xf0"
            and code[pick+0x17:pick+0x20] == b"\x80\x2a\x80\x01\x8b\xf0\x02\x80\x1e",
            "Unexpected visitor notebook handoff")
    first.update({pick, notebook})
    # The second branch of the identity question returns a real row.
    # Keep both the prepared-answer selector and the live closing call.
    returning = call(identity+0x117, 2)
    repeat = call(returning+0xb3, 1)
    search = call(repeat+0xc, 2)
    note = call(returning+0x2d1)
    draw, fresh, pending = call(note+5), call(note+0x13), call(note+0x21, 2)
    species = next((name for name, (pc, _) in _VISITOR_REPLIES.items() if pc == fresh+5), None)
    require(species and call(returning+0xd6, 3) == question == call(returning+0x1e1, 3)
            and call(question+0x23, 2) == search == call(question+0x57, 2)
            and search+0xc0 == call(question+0xe, 1)
            and variable(search+7, 0x99)+0x22 == variable(search+0xc7, 0x99)
            and table(data, h.constant_start, variable(search+7, 0x99))[1] ==
                (0x20000000, 0x20000006, 0, 0x20000001, 0x20000000, 0),
            "Invalid returning visitor search")
    _, remarks = visitor_replies(data, h, species)
    # A guest without a pending question gets a topic from the live card.
    # Returning guests can explicitly ask the companion to pick one too.
    automatic = call(tell+0x9f, 1)
    eligible = call(automatic+0x13, 3)
    require(automatic == call(returning+0x1f5, 1) and eligible == clear_flag+0x13
            and all(call(automatic+at, 3) == eligible for at in (0x40,0x6d,0x9a,0xcb,0xea,0x109))
            and call(automatic+0x1e7, 3) == birthday,
            "Unexpected visitor question dispatcher")
    for at, displacement in ((0xab, 0x49), (0x11a, 0x50)):
        predicate = variable(automatic+at, 0x99)
        require(predicate == _VISITOR_REPLIES[species][1]+displacement
                and code[automatic+at+3:automatic+at+6] == b"\x8b\x63\x02"
                and table(data,h.constant_start,predicate)[1] ==
                (0x20000008,0x20000006,0x20000020,0x20000007,0x20000000,0x20000004),
                "Unexpected visitor category predicate")
    # The first choice for a returning visitor plays two lines, then
    # looks for a reply on the card before choosing another question.
    invitation = call(returning+0x1d2)
    require(code[invitation:invitation+5] == b"\x30\x00\x80\x33\x84"
            and invitation < call(returning+0x63, 2)
            and code[returning+0x1d6:returning+0x1d9] == b"\x80\x3c\x44",
            f"{species} unexpected visitor request to pick a question")
    builtin(invitation+5, 0x22, 2)
    first.update({automatic,eligible,invitation,call(automatic+0x1c4,1)})
    # After two earlier visits the automatic dispatcher can propose either
    # a category for a word or the odd word out. Each needs three lookups.
    quiz, odd = call(automatic+0x2cd, 1), call(automatic+0x2e8, 1)
    quiz_group, _ = visitor_quiz_data(data, h, species)
    announce = call(quiz+0xe3, 1)
    require(announce == call(odd+0xd8, 1) and call(quiz+8, 1) == call(odd+8, 1)
            and code[quiz+0x12:quiz+0x14] == code[odd+0x12:odd+0x14] == b"\x80\x11",
            f"{species} unexpected guest quiz dispatch")
    first.update({quiz_group, announce})
    for quiz_start, quiz_offset, quiz_ask, quiz_reveal, quiz_choices in (
            (quiz, 0x6c, call(quiz+0xee, 1), call(quiz+0x189, 4), 0x10d),
            (odd, 0x47, call(odd+0xe0), call(odd+0x17a, 4), 0xfe)):
        builtin(quiz_start+0x14, 0x11, 1)
        for i in range(3):
            quiz_site = quiz_start+quiz_offset+i*0x25
            require(call(quiz_site, 2) == quiz_group and call(quiz_site+8, 3) == 0x11b0,
                    f"{species} unexpected quiz word lookup")
            builtin(quiz_start+quiz_choices+i*0x22, 0x21, 3)
        first.update({quiz_start, quiz_ask, quiz_reveal})
    # The third prepared question shares its phone prompt with the automatic
    # visitor topic. The script owns confirmation, re-entry and the choice
    # between updating the number, clearing it and keeping the previous value.
    preparation = call(entry+0x80)
    prepare = call(call(preparation+0x5e)+0x1c)
    phone = call(category+0x3e, 3)
    phone_input = call(phone+0x5e)
    require(variable(prepare+0x6d, 0x81) == 0x80a
            and variable(category+0x2d, 0x81) == variable(phone+0xe3, 0x81) == 0x800
            and call(automatic+0x202, 3) == phone
            and code[prepare+0x65:prepare+0x69] == code[phone+0x3a:phone+0x3e] == code[phone+0xe6:phone+0xea]
            and call(phone+0x3e, 2) == call(birthday+0x3e, 2)
            and call(phone+0x7c, 1) == call(birthday+0xba, 1)
            and call(phone+0x8c) == call(birthday+0xed) and call(phone+0xb6) == call(birthday+0x117),
            f"{species} unexpected visitor phone question")
    require(variable(phone+0x6b, 0x95) == variable(phone+0x9f, 0x95) == variable(birthday+0xa9, 0x95)
            and code[phone+0x72:phone+0x75] == code[phone+0xa6:phone+0xa9] == b"\x80\x19\xf5"
            and code[phone+0xa9] == 0x84 and code[phone+0xd4:phone+0xd8] == b"\x80\x1d\x80\x02"
            and call(phone+0xd8, 3) == set_flag and call(phone+0xf0, 6) == save_answer,
            f"{species} unexpected visitor phone update")
    require(phone_input == entry-0x1d50 and phone == phone_input+0x82
            and code[phone_input+0x1d:phone_input+0x1f] == b"\x80\x03"
            and call(phone_input+0x1f, 3) == call(name+0x14, 3)
            and code[phone_input+0x7e:phone] == b"\x10" + (phone_input+7).to_bytes(3, "little"),
            f"{species} unexpected visitor phone keyboard")
    builtin(phone+0x4f, 0x21, 3)
    builtin(phone_input+0x58, 0x21, 3)
    first.update({phone, phone_input, call(phone_input+0x44, 1)})

    # A received card can already contain the visitor's blood type. Both
    # routes share the six answers. The fifth clears the field, the sixth
    # leaves it alone. The room script records the reply in either case.
    blood = call(automatic+0x21d, 3)
    require(call(category+0x60, 3) == blood
            and variable(category+0x4f, 0x81) == variable(blood+0x14c, 0x81) == 0x1000
            and call(blood+0x29, 2) == call(phone+0x3e, 2)
            and call(blood+0x114) == call(phone+0x8c) and call(blood+0x12f) == call(phone+0xb6),
            f"{species} unexpected visitor blood type prompt")
    builtin(blood+0x49, 0x21, 6)
    require(variable(blood+0xf8, 0x95) == variable(blood+0x11f, 0x95) == variable(phone+0x6b, 0x95)
            and code[blood+0xff:blood+0x105] == b"\x80\x18\xf5\x90\x04\x00"
            and code[blood+0x126:blood+0x12b] == b"\x80\x18\xf5\x84\x51"
            and code[blood+0x13d:blood+0x141] == b"\x80\x1d\x80\x04"
            and call(blood+0x141, 3) == set_flag and call(blood+0x159, 6) == save_answer,
            f"{species} unexpected visitor blood type update")
    first.add(blood)

    relation, opinion = call(automatic+0x237, 2), call(automatic+0x251, 2)
    select_relation = call(relation+0x1d, 1)
    require(call(blood+0xec, 1) == call(relation+0x60, 1)
            and call(relation+0x6c, 3) == call(opinion+0x54, 3) == set_flag
            and call(relation+0x9d, 6) == call(opinion+0x87, 6) == save_answer,
            "Unexpected visitor answers")
    first.update({relation, opinion, call(relation+0x12, 1), select_relation, call(select_relation+0x28, 2),
                  call(relation+0x60, 1), call(opinion+0xf), call(opinion+0x16),
                  call(opinion+0x30, 1), call(opinion+0x49)})
    rank = call(automatic+0x26b, 2)
    require(call(rank+0x15a, 3) == set_flag and call(rank+0x192, 6) == save_answer,
            "Unexpected visitor rank answer")
    first.update({rank, call(rank+0x12, 1), call(rank+0x14e, 1)})
    partner, trait = call(automatic+0x286, 3), call(automatic+0x29f, 2)
    ask_trait, label = call(trait+0x7a, 2), call(trait+0x90, 2)
    choose_again = call(ask_trait+0xb, 2)
    require(call(partner+0x144, 3) == set_flag and call(partner+0x169, 6) == save_answer
            and call(automatic+0x30e, 2) == trait and call(trait+0xbc, 6) == save_answer
            and call(trait+0x62, 1) == call(choose_again+0x12, 1),
            "Unexpected relationship or player trait question")
    first.update({partner, call(partner+0x3f, 1), call(partner+0x119, 1), trait, label})
    first.update({returning, call(returning+0x63, 2), repeat, search, call(returning+0xfa, 1),
                  note, draw, fresh, pending, call(fresh+0x2d, 2), call(fresh+0x35),
                  call(pending+0x18, 2), call(returning+0x2e0, 1), *remarks})

    # A guest can teach a word, then leave a question containing it. The
    # ordinary lesson uses the live visitor row to record the teacher.
    offer = call(tell+0xce, 1)
    lesson, replace = call(returning+0x213, 1), call(returning+0x231, 2)
    choose = call(lesson+0x2a, 5)
    register = call(call(choose+0x17, 3)+0x3b, 1)
    credit = call(register+0x86, 2)
    compose = call(offer+0x5c, 2)
    ending = call(compose+0x3f, 2)
    require(offer == entry-0xe24 and replace == entry-0x2655
            and call(offer+0xc, 1) == lesson and call(offer+0x19, 1) == call(lesson+8, 1)
            and variable(lesson+0xf, 0x99) == visitor_lesson_filter(data, h, species)
            and variable(register+0x78, 0x98) == variable(register+0x83, 0x98) ==
                variable(identity+0xe7, 0x99)
            and call(credit+0x16, 3) == call(credit+0x21, 3) == set_flag
            and variable(credit+2, 0x95) == variable(offer+0x37, 0x95) == variable(replace+0x1f, 0x95)
            and code[credit+9:credit+12] == b"\x80\x10\xf5",
            f"{species} unexpected visitor or teacher record")
    require(variable(ending+0x43, 0x99) == _VISITOR_REPLIES[species][1]-0x1f1
            and code[offer+0x3e:offer+0x41] == b"\x80\x1c\xf5"
            and code[offer+0x4c:offer+0x4f] == b"\x80\x1a\xf5",
            f"{species} unexpected guest question or saying")
    first.update({offer, lesson, replace, credit, compose, ending, call(offer+2),
                  call(offer+0x7b, 2), call(offer+0x83), call(offer+0x8b),
                  call(compose+0x16, 2), call(compose+0x21, 1), call(ending+0x14, 1),
                  call(replace+0x7c, 3), call(replace+0x92), call(replace+0xa8)})

    # Ordinary talk can report a visit after the introduction has closed.
    # The selector owns the threshold draw. Its one-argument helper receives
    # -1 and looks up a first visit, then a later visit, before scanning answers.
    helper, category_offset, reply_filter = _VISITOR_REPORTS[species]
    selector, primary, secondary, _ = _SELECTORS.get(species, (0x89e23, 0x2af0, 0x2aff, 0x4e27))
    threshold = call(selector+0x46)
    pair, guest, report = call(helper+0xf), call(helper+0x22, 1), call(helper+0x2c, 1)
    require(code[threshold+0x12:threshold+0x14] == b"\x80\xff" and call(threshold+0x14, 1) == helper
            and call(helper+0x48, 1) == guest and call(helper+0x53, 1) == report
            and call(guest+0xb4, 1) == call(guest+0xea, 1) == report
            and call(guest+0xa0, 3) == call(guest+0xac, 3) == call(guest+0x11f, 3) == clear_flag,
            f"{species} unexpected visitor report dispatcher")
    for offset, predicate in ((5, primary), (0x1e, secondary)):
        require(variable(pair+offset, 0x99) == predicate and code[pair+offset+3:pair+offset+5] == b"\x84\x86"
                and call(pair+offset+5, 3) == 0x11b0, f"{species} unexpected visitor card lookup")

    # The first visit asks how the player knows the guest and what to
    # call them. The last name option opens the same native keyboard.
    display = call(name+0x5a, 1)
    interview = call(guest+0x8f, 1)
    reaction, person = call(interview+0x22), call(interview+0x2a, 2)
    classify = call(person+category_offset, 2)
    alias_prompt, alias = call(interview+0x6b, 1), call(interview+0x74, 2)
    require(call(guest+0x4f, 1) == call(interview+8, 1) == call(person+0x24, 1) == display
            and call(guest+0x77, 2) == call(guest+0xcf, 2)
            and call(person+0x2b) == call(call(alias+0x68, 1)+2) == reaction
            and call(classify+0x28, 2) == call(classify+0x53, 2)
            and call(alias+0x15) == 0x4e and call(alias+0xb0) == 0x46
            and call(alias+0x158, 3) == call(name+0x14, 3),
            f"{species} unexpected first-visit interview")
    first.update({helper, pair, guest, call(guest+0x2a, 2), call(guest+0x77, 2), call(guest+0xf8),
                  interview, reaction, person, classify, call(classify+0x28, 2), call(interview+0x51, 1),
                  alias_prompt, call(alias_prompt+2), alias, call(alias+0x68, 1), call(alias+0x14c),
                  call(alias+0x173, 2), call(alias+0x196, 1), call(alias+0x1f0, 1)})

    # Returning control to the player before the invitation times out
    # reports the new visitor count and then the number of words taught.
    # The second routine has different opening lines after a count report.
    people, lessons = call(owner+0x7a, 1), call(owner+0xb6, 2)
    require(owner+0x103 == entry and call(owner+0x4e, 1) == guest
            and call(owner+0x56) == call(choices+5)
            and variable(owner+0x62, 0x98) == variable(entry+0x12, 0x99)
            and variable(owner+0x9d, 0x98) == variable(owner+0xb0, 0x98)
            == variable(entry+0xd, 0x99)
            and jumps_to(owner+0x70, owner+0x9d) and jumps_to(owner+0xa1, owner+0xd4)
            and code[owner+0x83] == code[owner+0xbf] == 0x8e
            and variable(owner+0x84, 0x14) == 4
            and variable(owner+0xc0, 0x1b) == variable(entry+0xd, 0x99)
            and code[people:people+5] == bytes((0x30, 1, 0x80, 40, 0x84))
            and code[lessons:lessons+6] == bytes((0x30, 2, 0x90, 1, 0, 0x11)),
            f"{species} unexpected visitor summary")
    builtin(people+5, 0x22, 2)
    builtin(lessons+12, 0x22, 2)
    first.update({people, lessons})

    # A report with a guest index uses the per-guest search. A report
    # without one uses the global search over the same saved question rows.
    select, answer = call(report+0xd, 1), call(report+0x2c, 3)
    general = call(answer+0xec, 2)
    confirm = call(general+0xbd)
    require(all(call(select+at, 2) == search for at in (0x1c, 0x37, 0x50))
            and all(call(select+at, 1) == search+0xc0 for at in (0x62, 0x7a, 0x90))
            and variable(report+0x1e, 0x95) == variable(copy+0x19, 0x95)
            and call(answer+0x20, 1) == call(answer+0x36, 1) == call(general+0x18, 1) == display
            and call(answer+0xdc, 1) == call(general+0x159, 1)
            and variable(confirm+5, 0x99) == reply_filter and code[confirm+8:confirm+10] == b"\x84\x86"
            and call(confirm+10, 3) == 0x11b0, f"{species} unexpected saved visitor answer")
    first.update({report, select, answer, call(answer+0x5a), general, call(general+0xb8, 3),
                  confirm, call(confirm+0x47), call(confirm+0x4e), call(general+0xc6),
                  call(general+0xce), call(general+0xd3, 1), call(general+0x159, 1)})

    # After the card transfer, the meeting mode 7 handler calls a local
    # interview with the peer key, the sharing decision and an optional
    # message. Resolve the real wrapper without importing the transport.
    meeting = call(root+0x216, 1)
    # Gift mode resumes after the two validated offers. Keep the actual
    # label call, both actor messages, the wheel and the event-36 wait.
    swap = call(meeting+0x10e)
    show = swap+0x1fe
    labels = variable(show+2, 0x95)
    result = variable(show+14, 0x95)
    wait = call(show+0x1d)
    signal = variable(wait+2, 0x95)
    state = variable(meeting+0x2b, 0x95)
    position_speaker = call(swap+0x4d, 1)
    require(variable(meeting+0x83, 0x95) == variable(swap+0x3a, 0x95) == variable(root-0x8c, 0x95)
            and code[swap+0x3f:swap+0x43] == b"\x80\x3d\x80\x02"
            and variable(swap+0x4a, 0x81) == 272 and variable(position_speaker+10, 0x90) == 0
            and code[position_speaker+13] == 0x84
            and int.from_bytes(code[root-0x93:root-0x8f], "little") == 0x20000020
            and code[root-0x89:root-0x87] == b"\x86\x51", f"{species} unexpected gift opening event")
    builtin(swap+0x43, 0xf0, 2)
    builtin(position_speaker+14, 0x22, 2)
    # GAME67 runs the same one-argument wait for the offer (-1) and the
    # incoming storage slot (L8). Keep the real event dispatcher so case
    # 35 assigns its second argument before the suspended loop resumes.
    viewer = call(swap+0x33, 1)
    selection = variable(viewer+2, 0x95)
    participants = call(viewer+0x25)
    handler = root-0x38d
    require(viewer == meeting-0x91b and call(swap+0x2b1, 1) == viewer
            and code[swap+0x2e:swap+0x33] == bytes.fromhex("91010080ff")
            and code[swap+0x38:swap+0x3a] == b"\x89\x51"
            and variable(swap+0x261, 0x91) == variable(swap+0x2ae, 0x90) == 8
            and code[swap+0x26c:swap+0x26e] == b"\x89\x51"
            and variable(swap+0x2b6, 0x95) == state and code[swap+0x2b9:swap+0x2bc] == b"\x80\x03\x51"
            and code[viewer:viewer+2] == b"\x30\x01"
            and code[viewer+5:viewer+12] == bytes.fromhex("84518043900000")
            and variable(viewer+15, 0x95) == state and code[viewer+18:viewer+21] == b"\x80\x02\x51"
            and selection == state+0x1b1
            and all(variable(viewer+at, 0x94) == selection for at in (0x15, 0x3a, 0x46))
            and code[viewer+0x18] == code[viewer+0x3d] == 0xb3
            and jumps_to(viewer+0x19, viewer+0x3a)
            and code[viewer+0x33:viewer+0x36] == b"\x80\x01\x44"
            and jumps_to(viewer+0x36, viewer+0x15, 0x10)
            and jumps_to(viewer+0x3e, viewer+0x46)
            and code[viewer+0x49:viewer+0x4b] == b"\x70\x31"
            and participants == call(swap+0x2bc)+0x19 and variable(participants+10, 0x94) == state+2
            and code[participants+0x2d:participants+0x31] == b"\x80\xff\x70\x31",
            f"{species} unexpected gift inventory or wait")
    builtin(viewer+12, 0xf0, 2)
    require(code[handler:handler+6] == bytes.fromhex("300390000013")
            and int.from_bytes(code[root-0x50:root-0x4c], "little") == 0x20000023
            and variable(root-0x49, 0x95) == selection and variable(root-0x46, 0x90) == 1
            and code[root-0x43] == 0x51 and jumps_to(root-0x42, root-0x2a, 0x10)
            and code[root-0x2a] == 0x32, f"{species} unexpected gift event 35")
    first.update({viewer, participants, handler})

    # One displacement is shared by the leader and all recipients. An
    # inclusive single-element interval takes the early return before RNG.
    displacement = call(swap+0xe2, 2)
    require(variable(swap+0xd7, 0x91) == 6 and code[swap+0xda:swap+0xdc] == b"\x80\x01"
            and variable(swap+0xdc, 0x94) == variable(swap+0x10a, 0x94) == state+2
            and code[swap+0xdf:swap+0xe2] == b"\x80\x01\xe1"
            and variable(displacement+0x10, 0x90) == 2
            and code[displacement+0x13:displacement+0x16] == b"\x80\x01\xc3"
            and jumps_to(displacement+0x16, displacement+0x1f)
            and variable(displacement+0x1a, 0x90) == 0 and code[displacement+0x1d] == 0x70
            and variable(swap+0x100, 0x91) == 7 and variable(swap+0x103, 0x90) == 5
            and variable(swap+0x106, 0x90) == 6 and code[swap+0x109] == 0xe0
            and code[swap+0x10d] == 0xd2, f"{species} unexpected gift assignment")
    builtin(displacement+0x22, 0x11, 1)
    vacancy = GIFT_SOURCES[species].vacancy
    require(call(swap+0x22c, 1) == vacancy+0x8dd and call(swap+0x234, 1) == vacancy-0xf
            and call(swap+0x267, 1) == vacancy+0x51 and call(vacancy+0x56) == vacancy,
            f"{species} unexpected gift storage order")
    require(swap == meeting-0x85d and wait == swap-0x18 and code[swap:swap+2] == b"\x30\x09"
            and labels == state+0x99 and result == state+0xa2 and signal == state+0x1b2
            and len(table(data, h.global_start, labels)[1]) == 8
            and len(table(data, h.global_start, result)[1]) == 4
            and variable(swap+0xbd, 0x95) == labels
            and variable(swap+0x16d, 0x95) == result
            and code[swap+0x170:swap+0x177] == b"\x80\x02\xf5\x90\x06\x00\x51"
            and code[show:show+2] == b"\x80\x38" and code[show+12:show+14] == b"\x80\x39"
            and code[show+17:show+20] == b"\x80\x02\xf4"
            and code[show+23:show+26] == b"\x80\x37\x86"
            and code[show+0x21:show+0x24] == b"\x80\x3c\x44"
            and code[show+0x28:show+0x2b] == b"\x80\x1e\x44"
            and variable(wait+7, 0x94) == signal and code[wait+5:wait+7] == b"\x86\x51"
            and code[wait+16:wait+19] == b"\x80\x01\x44" and jumps_to(wait+19, wait+7, 0x10)
            and int.from_bytes(code[root-0x3e:root-0x3a], "little") == 0x20000024
            and variable(root-0x37, 0x95) == signal and code[root-0x34:root-0x32] == b"\x87\x51",
            f"{species} unexpected gift roulette or event owner")
    for site in (show+5, show+20, show+26):
        builtin(site, 0xf0, 2)
    before, after = call(show+8), call(show+0x24)
    first.update({swap, before, wait, after})
    if species == "KAERU":
        first.add(call(after+8))
    if species == "USAGI":
        require(code[after+8:after+10] == b"\xf6\0" and
                len(phrase_entries(data, h, variable(after+5, 0x99))) == 3,
                "Unexpected USAGI roulette response")

    transfer = call(meeting+0xf0)
    card = call(transfer+0x15b, 3)
    # Enter the original preview at GAME61. The native consent and link
    # supply the approved row and seats. Keep the two walks, handoff,
    # greeting, receipt, event waits and return to the room.
    opened, closed = call(transfer+0x2f), call(transfer+0x13e)
    require(variable(meeting+0x9c, 0x81)==266 and call(meeting+0x9f, 1)==position_speaker,
            f"{species} unexpected card speaker entry")
    builtin(meeting+0xa4, 0x23, 0)
    require(call(swap+0x46)==opened,
            f"{species} unexpected PRESENT wait before the speaker action")
    question, received = call(transfer+0x36), call(transfer+0x12c)
    restore = call(transfer+0x148)
    require(transfer == meeting-0xa7c and code[transfer:transfer+2] == b"\x30\x04" and
            variable(transfer+2, 0x95) == variable(opened+2, 0x94) == variable(root-0x8c, 0x95) and
            code[transfer+5:transfer+10] == b"\x87\x51\x80\x3d\x85" and
            variable(transfer+13, 0x95) == state and code[transfer+16:transfer+19] == b"\x80\x02\x51" and
            code[transfer+0x33:transfer+0x36] == code[transfer+0x130:transfer+0x133] == b"\x80\x3c\x44" and
            code[transfer+0x118:transfer+0x11a] == b"\x80\x35" and variable(transfer+0x11a, 0x95) == state+0x5d and
            variable(transfer+0x133, 0x95) == variable(closed+2, 0x94) == variable(root-0x7c, 0x95) and
            int.from_bytes(code[root-0x83:root-0x7f], "little") == 0x20000021 and
            code[root-0x79:root-0x77] == b"\x86\x51" and
            code[transfer+0x136:transfer+0x13b] == b"\x87\x51\x80\x3e\x85" and
            closed == opened+0x11 == call(meeting+0x1b8) and restore == call(meeting+0x1bc) and
            variable(transfer+0x142, 0x95) == state and code[transfer+0x145:transfer+0x148] == b"\x80\x03\x51" and
            code[transfer+0x14c:transfer+0x14f] == b"\x80\x1e\x44" and
            variable(restore+2, 0x81) == 186 and variable(restore+13, 0x81) == 178 and
            call(restore+5, 1) == call(restore+16, 1) == position_speaker and
            code[restore+21:restore+24] == b"\x80\x3c\x44", f"{species} unexpected card presentation")
    for offset in (10, 0x11d, 0x13b):
        builtin(transfer+offset, 0xf0, 2)
    builtin(transfer+0x129, 0x35, 5)
    builtin(restore+10, 0x23, 0)
    for message in (question, received):
        builtin(message+5, 0x22, 2)
    # The peer record is already committed when the two local seats are
    # known. Bind both halves of the exchange to the same script and actor.
    handoff = call(transfer+0xf8)
    require(variable(transfer+0x54, 0x95) == variable(transfer+0xc5, 0x95) == state+0x1a8 and
            code[transfer+0x57:transfer+0x5d] == bytes.fromhex("85 f4 90 00 00 f4") and
            code[transfer+0xc8:transfer+0xcf] == bytes.fromhex("80 01 f4 90 00 00 f4") and
            variable(transfer+0x65, 0x81) == variable(transfer+0x110, 0x81) == 273 and
            variable(transfer+0x105, 0x81) == 271 and
            all(call(transfer+at, 1) == position_speaker for at in (0x5d, 0x68, 0xcf, 0x108, 0x113)) and
            variable(transfer+0xd4, 0x90) == 0 and jumps_to(transfer+0xd7, transfer+0xeb) and
            jumps_to(transfer+0xe7, transfer+0xf8, 0x10) and code[transfer+0xdb] == 0x85 and
            code[transfer+0xeb:transfer+0xed] == bytes((0x80, 3)) and
            code[transfer+0xdc:transfer+0xe4] == code[transfer+0xed:transfer+0xf5] ==
                bytes.fromhex("80 09 80 04 80 64 80 64") and
            code[transfer+0xff:transfer+0x102] == bytes((0x80, 55, 0x86)) and
            code[handoff:handoff+3] == bytes((0x30, 2, 0x48)), f"{species} unexpected card exchange")
    for offset in (0x62, 0xfc, 0x10d):
        builtin(transfer+offset, 0x23, 0)
    for offset in (0xe4, 0xf5):
        builtin(transfer+offset, 0x35, 5)
    builtin(transfer+0x102, 0xf0, 2)
    first.update({transfer, opened, closed, question, received, restore, position_speaker, handoff})
    locate = call(card+8, 1)
    # A successful card interview writes the absolute local row. Circle tries
    # the row-specific report first, then one mode-3 callback. Both successes
    # clear this cell, whereas a false callback leaves it for a later contact.
    recent, partner_cell = _PARTNER_TOPICS[species][:2]
    require(call(selector+0x3c) == recent and jumps_to(selector+0x41, selector+0x46)
            and variable(card+0x1a, 0x99) == partner_cell
            and variable(recent+2, 0x98) == variable(recent+0xd, 0x98) == partner_cell
            and code[recent+5] == 0xb3 and jumps_to(recent+6, recent+0xd)
            and call(recent+0x10, 1) == report and jumps_to(recent+0x16, recent+0x22)
            and jumps_to(recent+0x30, recent+0x3d)
            and all(variable(recent+at, 0x99) == partner_cell and
                    code[recent+at+3:recent+at+5] == b"\x84\x51" for at in (0x1a, 0x34)),
            f"{species} unexpected card-to-contact handoff")
    first.add(recent)
    key_filter = variable(locate+2, 0x99)
    require(code[root+0x214:root+0x216] == b"\x80\x07"
            and code[transfer+0x14f:transfer+0x155] == bytes.fromhex("900300900200")
            and len(table(data, h.global_start, variable(transfer+0x155, 0x95))[1]) == 4
            and code[transfer+0x158:transfer+0x15b] == b"\x80\x02\xf4"
            and code[card:card+8] == bytes.fromhex("3008910300900000")
            and variable(locate+0x11, 0x95) == book
            and variable(locate+0x17, 0x99) == variable(locate+0x3a, 0x99) == key_filter
            and table(data, h.constant_start, key_filter)[1] == (0x20000013, 0x20000000, 0)
            and code[locate+0x2b:locate+0x2f] == b"\x81\x58\x02\xe0",
            f"{species} unexpected exchanged card lookup")
    builtin(locate+0x1a, 0x60, 3)

    # After the receipt, the same swap frame owns the question. The
    # inventory row, participant ID and displayed name are separate locals.
    receipt = swap+0x2ae
    sender = call(receipt-0x19, 2)
    visits = call(receipt-4)
    leave = call(receipt+0xe)
    reply = call(receipt+0x1b, 3)
    announcement, yes, no = call(reply+0x16, 2), call(reply+0x2e), call(reply+0x36)
    require(reply == meeting-0x13a9 and leave == meeting-0x108d
            and call(leave+5, 1) == call(leave+0x10, 1) == position_speaker
            and variable(leave+2, 0x81) == 186 and variable(leave+0xd, 0x81) == 178
            and code[leave+0x15:leave+0x19] == bytes((0x80, 60, 0x44, 0x31))
            and code[receipt+0x12:receipt+0x1b] == bytes.fromhex("900400900300900800")
            and code[receipt+0x20] == 0x31 and variable(reply+5, 0x95) == variable(vacancy+10, 0x95)
            and code[reply+8:reply+0x16] == bytes.fromhex("900200f48001f451900100900300")
            and jumps_to(reply+0x2a, reply+0x36)
            and call(reply+0x40, 1) == locate and variable(reply+0x51, 0x99) == partner_cell
            and code[reply+0x58] == 0x31, f"{species} unexpected gift report or partner selection")
    builtin(leave+0xa, 0x23, 0)
    builtin(reply+0x23, 0x21, 2)
    require(locate == call(visits+0x31, 1) == call(sender+8, 1) and visits == locate+0x47 and sender == locate+0xd0
            and variable(visits+0xa, 0x94) == state+2 and variable(visits+0x12, 0x95) == state+3
            and variable(visits+0x1c, 0x94) == state+1 and variable(visits+0x27, 0x95) == state+3
            and variable(receipt-0x3d, 0x95) == result and variable(receipt-0x33, 0x95) == state+3
            and code[sender+0x36] == 0x8e, f"{species} unexpected lookup of gift sender")
    for at in (0x64, 0x77):
        builtin(visits+at, 9, 0)
        builtin(visits+at+4, 4, 1)
    first.update({locate, sender, visits, leave, reply, announcement, yes, no})

    # Both transfer orders run the same sender. Its third envelope slot
    # holds a separate message. The fourth aliases a saved question until
    # the native transport takes a snapshot, including the in-flight bit.
    send, receive = call(transfer+0x99, 4), call(transfer+0xc0, 1)
    outgoing, incoming = variable(send+2, 0x95), variable(receive+2, 0x95)
    questions = variable(copy+0x19, 0x95)
    blank, received = variable(send+0x77, 0x95), variable(receive+0x3c, 0x95)
    slots = table(data, h.global_start, questions)[1]
    require(len(slots) == len(set(slots)) == 20 and all(
        ref >> 16 == 0xb004 and table(data, h.global_start, ref & 0xffff)[1] == (0,)*7 for ref in slots),
        f"{species} unexpected saved question table")
    require(send == call(transfer+0xae, 4) == card+0xa1a and receive == card+0xac8
            and code[transfer+0x7b:transfer+0x7f] == b"\x90\0\0\xb8"
            and jumps_to(transfer+0x7f, transfer+0xa2) and jumps_to(transfer+0x9e, transfer+0xbd, 0x10)
            and call(transfer+0x83) == call(transfer+0xb3)
            and code[transfer+0x8d:transfer+0x99] == code[transfer+0xa2:transfer+0xae]
            == bytes.fromhex("900000900100900200900300")
            and variable(transfer+0xbd, 0x90) == 1
            and outgoing == variable(meeting+0x2b, 0x95)+0x58
            and variable(send+0x17, 0x95) == outgoing and code[send+0x1a:send+0x1e] == b"\x80\x02\xf5\x21"
            and incoming == variable(transfer+0x155, 0x95) == outgoing+0x2c
            and blank == outgoing-8 and received == incoming-8
            and table(data, h.global_start, outgoing)[1] == (0,)*4
            and table(data, h.global_start, incoming)[1] ==
                (0xb0040000 | variable(receive+0xc, 0x95), 0, 0, 0xb0040000 | received)
            and table(data, h.global_start, blank)[1] == table(data, h.global_start, received)[1] == (0,)*7,
            f"{species} unexpected card question envelopes")
    require(code[send+0x23:send+0x29] == bytes.fromhex("910400900300") and call(send+0x29, 1) == locate
            and code[send+0x30:send+0x36] == bytes.fromhex("90040080ffc1")
            and jumps_to(send+0x36, send+0x71)
            and code[send+0x3a:send+0x42] == bytes.fromhex("9105008002900400") and call(send+0x42, 2) == search
            and code[send+0x49:send+0x4f] == bytes.fromhex("90050080ffc1")
            and jumps_to(send+0x4f, send+0x6d) and jumps_to(send+0x6d, send+0x7b, 0x10)
            and variable(send+0x53, 0x95) == variable(send+0x71, 0x95) == variable(send+0x83, 0x95) == outgoing
            and code[send+0x56:send+0x59] == code[send+0x74:send+0x77] == b"\x80\x03\xf5"
            and variable(send+0x59, 0x95) == variable(send+0x61, 0x95) == questions
            and code[send+0x5c:send+0x61] == bytes.fromhex("900500f451")
            and code[send+0x64:send+0x6d] == bytes.fromhex("900500f485f5800167")
            and call(send+0x86, 4) == call(send+0x8b)+0x12,
            f"{species} unexpected outgoing card question")
    builtin(search+0x41, 0x11, 1)
    builtin(search+0x51, 9, 0)

    # ROBO 6A42C registers the peer before handing its local absolute row
    # and the seven received fields to 68FFC. Keep the allocator's own
    # timestamp. Never import the sender's dictionary index or clock.
    import_question = call(receive+0x3f, 2)
    allocate, finalize = call(returning+0x24a, 1), call(returning+0x279, 1)
    require(variable(receive+0x2f, 0x95) == variable(receive+0xc, 0x95)
            and call(call(receive+0x32, 1)+0x17, 1) == locate
            and code[receive+0x37:receive+0x3c] == bytes.fromhex("8951900200")
            and import_question+0xb1 == locate and import_question == call(root+0x20b)+0x7e
            and code[import_question+2:import_question+9] == bytes.fromhex("9001008001f4b3")
            and jumps_to(import_question+9, import_question+0x11)
            and code[import_question+0xd:import_question+0x16] == bytes.fromhex("80ff70319102008004")
            and call(import_question+0x16, 1) == allocate == search-0xba
            and call(import_question+0xa7, 1) == finalize == allocate-0xf
            and code[finalize+0xb:finalize+0xf] == bytes.fromhex("80fe6531"),
            f"{species} unexpected card question import")
    builtin(allocate+0x90, 9, 0)
    require(all(variable(import_question+at, 0x95) == questions for at in (0x2b, 0x3a, 0x46, 0x52))
            and code[import_question+0x2e:import_question+0x3a] == bytes.fromhex("900200f485f590010085f451")
            and code[import_question+0x3d:import_question+0x46] == bytes.fromhex("900200f485f580fd65")
            and code[import_question+0x49:import_question+0x52] == bytes.fromhex("900200f485f5800467")
            and code[import_question+0x55:import_question+0x60] == bytes.fromhex("900200f48001f590000051"),
            f"{species} unexpected imported question routing")
    for field in range(3, 7):
        at = import_question+0x60+(field-3)*0x11
        require(variable(at, 0x95) == questions and variable(at+3, 0x90) == 2
                and code[at+6:at+10] == bytes((0xf4, 0x80, field, 0xf5))
                and variable(at+10, 0x90) == 1 and code[at+13:at+17] == bytes((0x80, field, 0xf4, 0x51)),
                f"{species} unexpected imported question field {field}")
    first.update({send, receive, import_question, allocate, finalize})

    # The lookup returns an absolute dictionary row in L3. A first
    # meeting reads the original name into L5. It asks for recognition,
    # then calls the same relationship and alias scripts as a guest report.
    dictionary = variable(interview+0xf, 0x95)
    present, acknowledge = call(card+0x6e, 1), call(card+0x83)
    require(call(card+0x29, 2) == search and call(card+0x3d, 1) == call(general+0x159, 1)
            and all(variable(card+at, 0x95) == dictionary for at in (0x42, 0x56, 0x98))
            and code[card+0x45:card+0x50] == bytes.fromhex("900300f48014f48001c011")
            and int.from_bytes(code[card+0x50:card+0x53], "little") == card+0x121
            and code[card+0x59:card+0x61] == bytes.fromhex("900300f48001f451")
            and code[card+0x8a:card+0x8e] == b"\x90\x03\0\x86" and call(card+0x8e, 2) == person
            and code[card+0x9b:card+0xa5] == bytes.fromhex("900300f4800cf48018d4")
            and call(card+0xba, 1) == call(interview+0x51, 1)
            and call(card+0xc5, 1) == alias_prompt and code[card+0xca:card+0xce] == b"\x90\x03\0\x86"
            and call(card+0xce, 2) == alias and call(card+0xd9, 1) == display,
            f"{species} unexpected first card interview")
    builtin(card+0x80, 0x21, 2)
    builtin(person+category_offset-0x76, 0x21, 5)
    builtin(alias+0x5c, 0x21, 7)
    first.update({card, locate, present, acknowledge})
    if species == "USAGI":
        # project_named_intro reads the F6 operand and exports its strings.
        require(code[acknowledge+8:acknowledge+10] == b"\xf6\0"
                and len(phrase_entries(data, h, variable(acknowledge+5, 0x99))) == 3,
                "Unexpected USAGI meeting acknowledgment")
    if species == "KAERU":
        response = call(acknowledge+8)
        builtin(response+4, 0x11, 1)
        first.add(response)

    # A first card interview calls the notebook milestone check before
    # forwarding an optional message. It needs both an item and a free slot.
    # The occupied-slot filter differs from the one used by the outing.
    gift = GIFT_SOURCES[species]
    reward = call(card+0xe6, 1)
    empty_bag = call(reward+0xf)
    occupied = variable(empty_bag+0x10, 0x99)
    require(variable(card+0xe3, 0x90) == 3 and empty_bag == gift.vacancy+0x2b
            and call(reward+0x1b) == gift.vacancy and call(reward+0x2d) == call(entry+0x15)
            and variable(empty_bag+0xa, 0x95) == variable(gift.vacancy+0xa, 0x95)
            == variable(reward+0x147, 0x95)
            and occupied == gift.empty+8
            and table(data, h.constant_start, occupied)[1] == (0x20000000, 0x20000001, 0)
            and code[empty_bag+0x1b:empty_bag+0x1d] == b"\xb8\x11",
            f"{species} unexpected notebook gift eligibility")
    builtin(empty_bag+0x13, 0x60, 3)

    # The current count selects one tier. The script tests and sets its
    # bit in the player's column 29 before attempting to create the gift.
    claimed, mark = call(reward+0x103, 3), call(reward+0x118, 3)
    tiers = ((10, 0x36, 0x43, 0x54), (30, 0x49, 0x6a, 0x7b),
             (50, 0x70, 0x91, 0xa2), (99, 0x97, 0xb8, 0xc2))
    for i, (count, below, reached, mask) in enumerate(tiers):
        width = 2 if i < 3 else 3
        require(code[reward+below:reward+below+3] == bytes((0x80, count, 0xc2))
                and code[reward+reached:reward+reached+3] == bytes((0x80, count, 0xc5))
                and code[reward+mask:reward+mask+1+width] == bytes((0x7f+width,)) + (0x1000 << i).to_bytes(width, "little"),
                f"{species} unexpected notebook gift tier")
    require(all(code[reward+at:reward+at+8] == bytes.fromhex("815802801d900300") for at in (0xfb, 0x110))
            and variable(claimed+2, 0x95) == variable(mark+2, 0x95) == dictionary
            and code[claimed+0x10:claimed+0x12] == b"\xd4\xb9" and code[mark+0x10] == 0x67,
            f"{species} unexpected notebook gift marker")

    # The chooser visits every group of each primary predicate in source
    # order. The outing catalogue already provides these 170 records and
    # their full predicate lists. The next record ends the scan at field 2.
    award = call(reward+0x123, 1)
    chooser = call(award+8, 1)
    catalogue = table(data, h.global_start, gift.records)[1]
    require(award == gift.vacancy+0x387 and chooser == gift.vacancy+0x2bc
            and code[chooser+2:chooser+7] == bytes.fromhex("4e0100aa00")
            and variable(chooser+0x13, 0x81) == len(catalogue) == 208
            and not table(data, h.global_start, catalogue[170] & 0xffff)[1][2]
            and variable(chooser+0x1b, 0x95) == variable(chooser+0x31, 0x95) == gift.records
            and code[chooser+0x38:chooser+0x3c] == b"\x80\x02\xf4\x14"
            and variable(chooser+0x3c, 0x95) == variable(award+0x33, 0x95) == dictionary
            and code[chooser+0x5d:chooser+0x61] == b"\x15"+(chooser+0x3c).to_bytes(3, "little"),
            f"{species} unexpected notebook gift selection")
    builtin(chooser+0x46, 0x63, 2)
    builtin(chooser+0x7b, 0x11, 1)

    # Delivery uses the existing outing helpers. The announcement addresses
    # the friend by alias, but the item template takes the original name.
    announce = call(reward+0x15f, 3)
    require(call(award+0x28, 2) == gift.vacancy+0x164 and call(award+0x3d, 3) == gift.vacancy+0x1b8
            and code[award+0x39:award+0x3d] == b"\xf4\x80\x01\xf4"
            and call(award+0x45, 1) == gift.vacancy+0x51 and call(reward+0x13d, 1) == display
            and call(reward+0x152) == 0x4e and call(reward+0x164) == 0x46
            and call(reward+0x175) == call(call(gift.start+8, 1)+0x24b)
            and code[reward+0x179:reward+0x17c] == b"\x85\x80\x03"
            and call(reward+0x17c, 2) == gift.transfer
            and call(reward+0x184, 1) == gift.inventory+0x50
            and call(reward+0x190, 1) == gift.inventory,
            f"{species} unexpected notebook gift delivery")
    first.update({reward, empty_bag, claimed, mark, award, chooser, announce})

    # On a repeat, L5 is the displayed form of the same card and L6 is
    # its visit count. Above ten, only multiples of ten show the count.
    require(variable(card+0x121, 0x91) == 5 and variable(card+0x124, 0x90) == 3
            and call(card+0x127, 1) == display and code[card+0x12c:card+0x12e] == b"\x89\x51"
            and variable(card+0x12e, 0x91) == 6 and variable(card+0x131, 0x95) == dictionary
            and variable(card+0x134, 0x90) == 3 and code[card+0x137:card+0x13c] == bytes((0xf4, 0x80, 20, 0xf4, 0x51))
            and variable(card+0x13c, 0x90) == 5 and call(card+0x13f, 1) == present
            and call(card+0x144) == 0x4e and call(card+0x193) == 0x46,
            f"{species} unexpected returning card name or visit count")
    require(variable(card+0x148, 0x90) == variable(card+0x14e, 0x90) == 6
            and code[card+0x14b:card+0x14e] == bytes((0x80, 10, 0xc4))
            and code[card+0x151:card+0x156] == bytes((0x80, 10, 0xd2, 0xb9, 0xc8))
            and jumps_to(card+0x156, card+0x175) and jumps_to(card+0x171, card+0x193, 0x10)
            and code[card+0x15a] == code[card+0x175] == 0x8e
            and 0x14 not in code[card+0x15b:card+0x16a] and variable(card+0x17f, 0x14) == 6
            and code[card+0x16a] == 0x88 and code[card+0x16a:card+0x16e] == code[card+0x18c:card+0x190],
            f"{species} unexpected returning card greeting")
    builtin(card+0x16e, 0x21, 2)
    builtin(card+0x190, 0x21, 2)

    # The optional third field is independent of the fourth (question).
    # All five actors can tell the story or save it for a later conversation.
    take = check_rumor_owner(data, h, species)
    remember, draw = take - 0x8d, take - 0xfa
    tell = 0x7d880 if species == "NEKO" else _RUMORS[species][1]
    require(call(send+0x1d) == draw and code[send+0x21:send+0x23] == b"\x89\x51"
            and code[transfer+0x158:transfer+0x15b] == b"\x80\x02\xf4"
            and call(card+0x101, 2) == call(card+0x1cf, 2) == tell
            and call(card+0x118, 2) == call(card+0x1b5, 2) == remember
            and jumps_to(card+0xec, card+0x10a, 0x12)
            and jumps_to(card+0xf4, card+0x106) and jumps_to(card+0x10e, card+0x11d)
            and jumps_to(card+0x1ab, card+0x1ba) and jumps_to(card+0x1c2, card+0x1d8)
            and all(variable(card+at, 0x90) == 2 and code[card+at+3] == 0xb2
                    for at in (0xf0, 0x10a, 0x1a7, 0x1be))
            and all(variable(card+at-6, 0x90) == 5 and variable(card+at-3, 0x90) == 2
                    for at in (0x101, 0x118, 0x1b5, 0x1cf)),
            f"{species} unexpected card story field or interview path")

    # ROBO 69882 delegates to the existing guest selector EA29. It tries
    # the three masks in order, falling through only on a -1 result.
    card_reply = call(card+0x19d, 2)
    require(variable(card+0x197, 0x90) == 3 and variable(card+0x19a, 0x90) == 1
            and card_reply+0xe2 == card and variable(card_reply+7, 0x91) == 2
            and variable(card_reply+0xa, 0x90) == 0 and call(card_reply+0xd, 1) == select
            and code[card_reply+0x12:card_reply+0x14] == b"\x89\x51" and variable(card_reply+0x14, 0x90) == 2
            and code[card_reply+0x17:card_reply+0x1a] == b"\x80\xff\xc0"
            and jumps_to(card_reply+0x1a, card_reply+0x21)
            and code[card_reply+0x1e:card_reply+0x21] == b"\x86\x70\x31",
            f"{species} unexpected returning card question dispatch")
    for at, mask in ((0x1c, 0x200014), (0x37, 0x200004), (0x50, 4)):
        width = 3 if mask > 255 else 1
        require(variable(select+at-7-width, 0x91) == 1
                and code[select+at-4-width:select+at-3] == bytes((0x7f+width,)) + mask.to_bytes(width, "little")
                and variable(select+at-3, 0x90) == 0 and code[select+at+5:select+at+7] == b"\x89\x51",
                f"{species} unexpected per-guest selection mask")
    require(variable(select+8, 0x90) == 0 and code[select+0xb:select+0xe] == b"\x80\xff\xc1"
            and jumps_to(select+0xe, select+0x5b) and jumps_to(select+0x57, select+0x97, 0x10)
            and all(variable(select+at, 0x90) == 1 and code[select+at+3:select+at+6] == b"\x80\xff\xc0"
                    and jumps_to(select+at+6, select+target) for at, target in ((0x23, 0x57), (0x3e, 0x57), (0x97, 0xa5)))
            and code[select+0xa1:select+0xa5] == b"\x80\xff\x70\x31",
            f"{species} unexpected per-guest selection order")

    # With no selected question and a NIL peer message the script plays
    # the guest report's existing closing line and waits 30 ticks.
    require(code[card+0x1a2] == 0x89 and jumps_to(card+0x1a3, card+0x1be)
            and variable(card+0x1be, 0x90) == 2 and code[card+0x1c1] == 0xb2
            and jumps_to(card+0x1c2, card+0x1d8) and call(card+0x1d8) == call(guest+0xf8)
            and code[card+0x1dc:card+0x1e0] == bytes((0x80, 30, 0x44, 0x31)),
            f"{species} unexpected returning card close")
    first.add(card_reply)

    # A returning visitor can leave a question for the player. D479 matches
    # the saved ending, D384 asks for the reply, and D568 delivers it on a
    # later visit before the script releases the question row.
    compose = call(returning+0x25a, 2)
    editor = call(compose+0x6c, 3)
    custom, deliver = call(answer+0x135, 2), call(answer+0x75, 2)
    prompt = call(custom+0xd7, 6)
    presets = variable(editor+0x18f, 0x99)
    require(answer == ask == call(repeat+0x28, 3) and prompt == editor+0x36d
            and custom+0xdc == editor+0x53e and variable(prompt+0x4a, 0x91) == 6
            and code[prompt+0x51] == 0x85
            and variable(custom+0x89, 0x99) == variable(prompt+0xa, 0x99)
            == variable(prompt+0x18, 0x99) == presets
            and call(prompt+0x52, 3) == call(name+0x14, 3)
            and call(prompt+0x81, 3) == call(prompt+0xe3, 3)
            and call(custom+0x35, 1) == call(custom+0x73, 1) == call(deliver+0x42, 1) == display
            and call(deliver+0x9c, 1) == call(general+0x159, 1),
            f"{species} unexpected visitor question or reply")
    first.update({custom, prompt, deliver, call(prompt+0x29, 2), call(prompt+0x81, 3),
                  call(prompt+0xba), call(prompt+0xc1, 1), call(prompt+0xca), call(prompt+0xd1, 1),
                  call(deliver+0x5e, 3), call(deliver+0x72), call(deliver+0x86), call(deliver+0x94, 2)})

    # The fourth action on visit three and later asks the player to choose
    # between two subjects. Both subjects use the existing word editor.
    comparison = call(returning+0x2a2, 2)
    edit = call(comparison+0x76, 2)
    duplicate = call(comparison+0xa6, 5)
    labels, preview = call(edit+0x1ab), call(edit+0x243, 5)
    clear_row = call(deliver+0x9c, 1)
    require(variable(returning+0x28f, 0x81) == variable(comparison+0x54, 0x81) == 0x204
            and variable(comparison+0x6c, 0x81) == 0x202
            and call(returning+0x292, 1) == call(returning+0x24a, 1)
            and call(returning+0x2c1, 1) == call(returning+0x279, 1)
            and call(comparison+0x62, 1) == display
            and call(comparison+0x83, 1) == call(comparison+0x10a, 1) == clear_row
            and edit == editor+0x63a and call(edit+0x16b) == call(editor+0xff)
            and call(edit+0x1de, 3) == call(editor+0x15a, 3)
            and all(variable(labels+at, 0x99) == presets+0x1a for at in (5, 0x22, 0x40))
            and variable(edit+0x213, 0x99) == presets+0x1a,
            f"{species} unexpected visitor comparison editor")
    builtin(returning+0x1c2, 0x21, 4)
    builtin(edit+0xdf, 0x21, 5)
    builtin(edit+0x120, 0x21, 4)
    builtin(labels+0x82, 0x21, 6)
    builtin(preview+0x1f, 0x21, 3)

    # A7BC excludes answered rows and matches the guest, both subjects and
    # the comparison label. Five arguments replace the NIL predicate values.
    active = search+0xc0
    predicate = variable(duplicate+7, 0x99)
    terms = ((0, 6, None), (0, 7, 16), (1, 0, None), (3, 0, None), (4, 0, None), (5, 0, None))
    expected = tuple(0 if v is None else 0x20000000 | v for term in terms for v in term)
    require(duplicate == active+0xa4 and predicate == variable(active+7, 0x99)+0x28
            and table(data, h.constant_start, predicate) == (0x90000012, expected)
            and variable(duplicate+0x3c, 0x95) == variable(copy+0x19, 0x95)
            and variable(duplicate+0x42, 0x99) == predicate,
            f"{species} unexpected visitor comparison predicate")
    for local, slot in enumerate((2, 8, 11, 14, 17)):
        at = duplicate+7+10*local
        require(variable(at, 0x99) == predicate and struct.unpack_from("<3B", code, at+3) == (0x80, slot, 0xf5)
                and variable(at+6, 0x90) == local and code[at+9] == 0x51,
                f"{species} unexpected visitor comparison argument")
    builtin(duplicate+0x45, 0x60, 3)

    # DD6A dispatches an unanswered comparison to DA45 and a saved reply
    # to DAD2. The two reply labels come from the live question row.
    respond, report_choice = call(answer+0x154, 2), call(answer+0x94, 2)
    choose = call(respond+0x75, 2)
    require(variable(answer+0x146, 0x81) == variable(answer+0x86, 0x81) == 0x200
            and call(respond+0x59, 1) == call(report_choice+0x50, 1) == display
            and call(report_choice+0x77) == confirm
            and call(report_choice+0x94, 1) == call(general+0xd3, 1)
            and call(report_choice+0x9c, 1) == clear_row,
            f"{species} unexpected visitor comparison reply")
    builtin(choose+0x40, 0x21, 2)
    first.update({comparison, edit, duplicate, labels, preview, call(preview+0xe, 4),
                  respond, choose, call(choose+0x35, 3), call(choose+0x63, 2),
                  report_choice, call(report_choice+0x72, 5), call(report_choice+0x86, 2),
                  call(report_choice+0x8f)})

    # With a nonempty notebook the second preparation choice opens the
    # actual card picker. A pending report runs before the card is checked
    # again. The unaddressed choice still enters its separate editor.
    directed = call(preparation+0x6d)
    menu = call(directed+0x58, 1)
    require(preparation == entry-0x38c and directed == entry-0x435 and menu == entry-0x6e8
            and call(preparation+0xb) == call(entry+0x15)
            and code[preparation+0x66:preparation+0x6d] == b"\x02\0\0\x20"+(preparation+0x75).to_bytes(3, "little")
            and call(directed+5) == pick and code[directed+0xb:directed+0x11] == bytes.fromhex("90000080ffc0")
            and jumps_to(directed+0x11, directed+0x19) and code[directed+0x15:directed+0x19] == b"\x80\xff\x70\x31"
            and call(directed+0x1f, 1) == display and call(directed+0x29, 1) == helper
            and code[directed+0x33:directed+0x36] == b"\x80\x3c\x44" and variable(directed+0x3a, 0x95) == dictionary
            and code[directed+0x3d:directed+0x45] == bytes.fromhex("900000f48001f4b3")
            and variable(directed+0x55, 0x90) == 0,
            f"{species} unexpected addressed question notebook")
    builtin(preparation+0x4e, 0x21, 3)
    builtin(menu+0x34, 0x21, 6)
    require(all(code[menu+at] == 0x88 for at in range(0x1c, 0x34, 4))
            and code[menu+0x3c:menu+0x41] == b"\x13\x01\0\0\x20" and code[menu+0x44] == 0x31
            and variable(compose+0x47, 0x81) == 0x10a and call(compose+0x55, 1) == display
            and call(compose+0x79, 1) == call(compose+0xc4, 1) == clear_row,
            f"{species} unexpected addressed question options")
    # Items 2..4 use the same three keys for the menu, previous answer
    # lookup and card column 29. The outgoing mask adds direction flag 2.
    previous, reuse = call(menu+0x143, 2), call(menu+0x158, 3)
    for item, at, branch, mask, key in ((2, 0x4c, 0xd, 0x400, 1),
                                        (3, 0x6c, 0x27, 0x800, 2),
                                        (4, 0x8c, 0x41, 0x20000, 0x40)):
        base, prior = menu+at, previous+branch
        width = 3 if mask > 0xffff else 2
        require(code[base-7:base-3] == bytes((item, 0, 0, 0x20))
                and code[prior-7:prior-3] == bytes((key, 0, 0, 0x20))
                and code[base+3:base+7] == code[prior+3:prior+7] and code[base+3] == 0x88
                and variable(base+8, 0x91) == 6 and code[base+11:base+13] == bytes((0x80, key))
                and variable(base+14, 0x91) == 7
                and code[base+17:base+18+width] == bytes((0x7f+width,))+(mask | 2).to_bytes(width, "little")
                and code[prior+11:prior+12+width] == bytes((0x7f+width,))+mask.to_bytes(width, "little")
                and jumps_to(base+19+width, menu+0x12c, 0x10) and jumps_to(prior+13+width, previous+0x59, 0x10),
                f"{species} unexpected addressed question item {item}")
    # ROBO 10ED2 shows the saved answer, clears it and only then asks
    # whether to ask again. A missing answer bypasses this confirmation.
    require(previous == menu-0x233 and code[menu+0x13d:menu+0x143] == bytes.fromhex("900000900600")
            and code[previous+0x5c:previous+0x65] == bytes.fromhex("8014900300d5900000")
            and call(previous+0x65, 2) == search and jumps_to(previous+0x72, previous+0x79)
            and code[previous+0x76:previous+0x79] == b"\x87\x70\x31"
            and variable(previous+0x7c, 0x95) == questions
            and code[previous+0x7f:previous+0x87] == bytes.fromhex("900400f48004f451")
            and call(previous+0x9f, 1) == clear_row
            and code[previous+0xaf:previous+0xb3] == b"\x89\x80\x01\xc0"
            and jumps_to(previous+0xb3, previous+0xba)
            and code[previous+0xb7:previous+0xbd] == bytes.fromhex("867031877031")
            and jumps_to(menu+0x149, menu+0x187) and jumps_to(menu+0x187, menu+0x19, 0x10),
            f"{species} unexpected prior card answer prompt")
    builtin(previous+0xac, 0x21, 2)

    # B191 reuses an unanswered outgoing row for this recipient. It uses
    # a distinct nine-word predicate and refreshes the selected timestamp.
    reuse_filter = variable(reuse+7, 0x99)
    require(reuse == search+0x5b and reuse_filter == variable(search+7, 0x99)+0xe
            and table(data, h.constant_start, reuse_filter)[1] ==
                (0x20000000, 0x20000006, 0, 0x20000001, 0x20000000, 0, 0x20000000, 0x20000007, 0)
            and variable(reuse+0x28, 0x95) == variable(reuse+0x51, 0x95) == questions
            and variable(reuse+0x2e, 0x99) == reuse_filter
            and code[menu+0x150:menu+0x158] == bytes.fromhex("9007008010900000")
            and code[menu+0x15f:menu+0x167] == bytes.fromhex("900000801d900600")
            and call(menu+0x167, 3) == set_flag and code[menu+0x16c:menu+0x172] == bytes.fromhex("90010080ffc0")
            and jumps_to(menu+0x172, menu+0x183) and variable(menu+0x179, 0x90) == 7
            and call(menu+0x17c, 1) == allocate and jumps_to(menu+0x183, menu+0x18b, 0x10),
            f"{species} unexpected outgoing question reuse")
    for at, slot, arg in ((7, 2, 0), (0x11, 5, 2), (0x1b, 8, 1)):
        require(variable(reuse+at, 0x99) == reuse_filter
                and code[reuse+at+3:reuse+at+6] == bytes((0x80, slot, 0xf5))
                and variable(reuse+at+6, 0x90) == arg and code[reuse+at+9] == 0x51,
                f"{species} unexpected outgoing question search argument")
    builtin(reuse+0x31, 0x60, 3)
    builtin(reuse+0x4b, 0x11, 1)
    builtin(reuse+0x5b, 9, 0)
    first.update({previous, call(previous+0x8d, 2), reuse})

    # Items 5 and 6 pass the absolute partner and a new row to the two
    # existing editors. Cancellation and duplicate detection are scripted.
    for item, at, flags, editor_pc, operand in ((5, 0xa6, 0x102, compose, 0x5f),
                                                (6, 0xe7, 0x202, comparison, 0x6c)):
        base = menu+at
        require(code[base:base+7] == bytes((item, 0, 0, 0x20))+(base+0x41).to_bytes(3, "little")
                and variable(base+0xf, 0x81) == variable(editor_pc+operand, 0x81) == flags
                and call(base+0x12, 1) == allocate
                and code[base+0x19:base+0x22] == bytes.fromhex("910100900000900100")
                and call(base+0x22, 2) == editor_pc
                and code[base+0x29:base+0x2f] == bytes.fromhex("90010080ffc0")
                and jumps_to(base+0x2f, base+0x3d) and jumps_to(base+0x39, menu+0x19, 0x10)
                and jumps_to(base+0x3d, menu+0x12c, 0x10),
                f"{species} unexpected addressed question action {item}")
    require(jumps_to(menu+0x139, menu+0x18b) and call(menu+0x198, 1) == call(prepare+0xd8, 1)
            and variable(menu+0x19d, 0x95) == questions
            and code[menu+0x1a0:menu+0x1ae] == bytes.fromhex("900100f48001f590000051900100")
            and call(menu+0x1ae, 1) == finalize and jumps_to(menu+0x1b3, menu+0x19, 0x10)
            and menu+0x1b7 == prepare,
            f"{species} unexpected addressed question commit or retry")
    first.update({directed, menu, call(directed+0x36), call(directed+0x50, 1)})

    # On a repeat the card lookup clears the in-flight row first. The
    # generic dispatcher then sees the local question owner and false for
    # the visitor-only prompt. A reply reverses direction and sets 0x10.
    require(code[card+0x24:card+0x29] == bytes.fromhex("8001900300")
            and call(card_reply+0x27, 1) == display and variable(card_reply+0xbd, 0x95) == questions
            and code[card_reply+0xc0:card_reply+0xcb] == bytes.fromhex("900200f48001f490020086")
            and call(card_reply+0xcb, 3) == answer and jumps_to(answer+0xf7, answer+0x113)
            and variable(answer+0x67, 0x81) == variable(answer+0x127, 0x81) == 0x100
            and jumps_to(card+0x1ab, card+0x1ba) and jumps_to(card+0x1ba, card+0x1dc, 0x10),
            f"{species} unexpected repeat card question handoff")
    for handler, store, answered in ((custom, 0xad, 0xde), (respond, 0x65, 0x7c)):
        require(all(variable(handler+at, 0x95) == questions for at in (0x12, 0x1e, store, answered))
                and code[handler+0x15:handler+0x1e] == bytes.fromhex("900100f485f580fb65")
                and code[handler+0x21:handler+0x2a] == bytes.fromhex("900100f485f5800267")
                and code[handler+store+3:handler+store+10] == bytes.fromhex("900100f48006f5")
                and code[handler+answered+3:handler+answered+12] == bytes.fromhex("900100f485f5801067"),
                f"{species} unexpected card reply direction or value")

    # The card dispatcher passes false to the category handlers. The
    # shared answer routine switches an existing row back to outgoing,
    # stores the prompt and answer in columns 3 and 4 and clears 5 and 6.
    require(call(answer+0x165, 3) == category and variable(answer+0x15c, 0x90) == 0
            and variable(answer+0x15f, 0x90) == 1 and variable(answer+0x162, 0x90) == 5
            and code[answer+0x27:answer+0x2c] == b"\x91\x05\0\x86\x51"
            and jumps_to(save_answer+0x3e, save_answer+0x5e)
            and code[save_answer+0x67:save_answer+0x6a] == b"\x80\xfb\x65"
            and code[save_answer+0x73:save_answer+0x76] == b"\x80\x02\x67"
            and code[save_answer+0x7f:save_answer+0x82] == b"\x80\x10\x67"
            and call(save_answer+0xd1, 1) == finalize,
            f"{species} unexpected addressed profile answer")
    for at, field in ((0x8c, 1), (0x9a, 3), (0xa8, 4), (0xb6, 5), (0xc2, 6)):
        require(variable(save_answer+at, 0x95) == questions and variable(save_answer+at+3, 0x90) == 0
                and code[save_answer+at+6:save_answer+at+10] == bytes((0xf4, 0x80, field, 0xf5))
                and (variable(save_answer+at+10, 0x90) == field if field < 5
                     else code[save_answer+at+10:save_answer+at+12] == b"\x84\x51"),
                f"{species} unexpected addressed answer field {field}")

    # A card birthday uses the local profile's packed year. Only the
    # month and day come from the date picker. The two other replies have
    # distinct pool strings and cause different updates during the report.
    year = call(birthday+0x83, 1)
    year_digits = call(year+5, 1)
    require(birthday+0x1fa == phone and select_date+0x415 == birthday,
            f"{species} unexpected addressed birthday picker")
    for offset, days in ((0x179, 30), (0x241, 29), (0x309, 31)):
        builtin(select_date+offset, 0x21, days)
    require(variable(category+0xb, 0x81) == variable(birthday+0x147, 0x81) == 0x400
            and jumps_to(birthday+0x6b, birthday+0x7a)
            and code[birthday+0x7d:birthday+0x83] == bytes.fromhex("9509008002f4")
            and code[year+0xa:year+0x11] == bytes.fromhex("89816c07e07031")
            and code[birthday+0x14a:birthday+0x14e] == code[menu+0x4f:menu+0x53]
            and code[birthday+0xf4:birthday+0xf8] == code[general+0x106:general+0x10a]
            and code[birthday+0x11e:birthday+0x122] == code[general+0x129:general+0x12d]
            and variable(birthday+0x165, 0x95) == questions
            and code[birthday+0x168:birthday+0x173] == bytes.fromhex("900100f48005f590060051"),
            f"{species} unexpected addressed birthday input")
    require(variable(general+0xf4, 0x81) == 0x400 and jumps_to(general+0x10b, general+0x11f)
            and variable(general+0x10f, 0x95) == variable(general+0x141, 0x95) == dictionary
            and code[general+0x112:general+0x11b] == bytes.fromhex("900000f48017f58451")
            and code[general+0x12d] == 0xc1 and jumps_to(general+0x12e, general+0x156)
            and code[general+0x13c] == 0xb2 and jumps_to(general+0x13d, general+0x156)
            and code[general+0x144:general+0x14b] == bytes.fromhex("900000f48017f5")
            and variable(general+0x14b, 0x95) == questions
            and code[general+0x14e:general+0x156] == bytes.fromhex("900100f48005f451"),
            f"{species} unexpected addressed birthday report")
    first.update({year, year_digits})

    # The phone question receives the local sharing decision already
    # made before the card transfer. Its own two choices are dialogue.
    # The acknowledgment is a distinct 0x400000 topic with no phone data.
    phone_notice = call(card_reply+0x45, 2)
    phone_report = call(card_reply+0xa7, 1)
    notice_choice = {"NEKO": 0x60, "ROBO": 0x60, "USAGI": 0x63, "INU": 0x5f, "KAERU": 0x65}[species]
    builtin(transfer+0x45, 0x21, 2)
    builtin(phone_notice+notice_choice, 0x21, 2)
    require(code[transfer+0x4a:transfer+0x54] == bytes.fromhex("9102009002008001c051")
            and variable(send+0xd, 0x95) == outgoing and code[send+0x10:send+0x17] == bytes.fromhex("8001f590020051")
            and code[receive+5:receive+8] == b"\x80\x01\xf4" and jumps_to(receive+8, receive+0x14, 0x12)
            and code[receive+0xf:receive+0x14] == bytes.fromhex("8019f58451")
            and variable(card_reply+0x37, 0x81) == 0x800 and jumps_to(card_reply+0x3b, card_reply+0x92)
            and code[card_reply+0x3f:card_reply+0x45] == bytes.fromhex("900400900100")
            and variable(phone_notice+notice_choice+3, 0x90) == 1 and code[phone_notice+notice_choice+6] == 0x11,
            f"{species} unexpected card phone permission")
    require(code[card_reply+0x53:card_reply+0x57] == bytes.fromhex("81fff765")
            and code[card_reply+0x60:card_reply+0x64] == code[card_reply+0x9b:card_reply+0x9f]
            == bytes.fromhex("82000040") and code[card_reply+0x64] == 0x67
            and code[card_reply+0x6e:card_reply+0x71] == b"\x80\xfb\x65"
            and code[card_reply+0x7a:card_reply+0x7d] == b"\x80\x02\x67"
            and code[card_reply+0x86:card_reply+0x89] == b"\x80\x10\x67"
            and jumps_to(card_reply+0xa0, card_reply+0xbd) and call(card_reply+0xaf, 1) == clear_row
            and call(answer+0xc7, 1) == call(answer+0xd4, 1) == phone_report,
            f"{species} unexpected card phone acknowledgment")
    first.update({phone_notice, phone_report})

    # The relationship question reuses the visitor's three literal answers
    # and a fourth using the displayed partner. The card branch skips trait
    # writes and stores the original rendered answer.
    relationship = call(category+0x83, 3)
    reaction_text = call(relationship+0x131, 1)
    require(code[category+0x71:category+0x75] == code[relationship+0x14f:relationship+0x153]
            == bytes.fromhex("82000002") and relationship == partner and reaction_text == call(rank+0x14e, 1)
            and call(relationship+0xf, 1) == call(relationship+0x30, 1) == display
            and all(code[relationship+choice:relationship+choice+4] == code[relationship+reply:relationship+reply+4]
                    and code[relationship+choice] == 0x88 for choice, reply in ((0x47, 0x77), (0x4b, 0x92), (0x4f, 0xad)))
            and all(code[relationship+at] == 0x8e for at in (0x53, 0xc8, 0xda, 0x153))
            and jumps_to(relationship+0xec, relationship+0xfd) and jumps_to(relationship+0x112, relationship+0x122)
            and call(relationship+0x119, 1) == call(relationship+0x125, 1)
            and jumps_to(relationship+0x139, relationship+0x149)
            and call(relationship+0x144, 3) == set_flag and call(relationship+0x169, 6) == save_answer,
            f"{species} unexpected addressed relationship question")
    builtin(relationship+0x64, 0x21, 4)
    if species == "ROBO":
        # This phrase table is already present in ROBO_PHRASES.
        require(variable(phone_report+5, 0x99) == variable(reaction_text+0x20, 0x99) == 0x24e6
                and code[phone_report+8:phone_report+10] == code[reaction_text+0x23:reaction_text+0x25] == b"\xf6\0"
                and len(phrase_entries(data, h, 0x24e6)) == 9, "Unexpected ROBO card answer phrases")

    # After the fourth visit the guest may leave another question. The
    # script chooses a trait or a preference, checks whether this combination
    # is already pending, and stores the result in the twenty live rows.
    regular = call(guest+0x113, 1)
    preference = call(regular+0x4e, 2)
    same_question = call(preference+0x1a1, 3)
    predicate = variable(same_question+7, 0x99)
    require(call(regular+0x35, 2) == trait and call(preference+0x216, 6) == save_answer
            and same_question == search+0x1c1 and predicate == variable(search+0xc7, 0x99)+0x4e
            and table(data, h.constant_start, predicate)[1] ==
            (0x20000000, 0x20000006, 0, 0x20000001, 0x20000000, 0, 0x20000003, 0x20000000, 0)
            and all(variable(same_question+at, 0x99) == predicate for at in (0x11, 0x1b, 0x2e))
            and code[same_question+0x31:same_question+0x34] == b"\x8b\x60\x03",
            f"{species} unexpected visitor question history check")
    for lookup_site, displacement in ((0x22, 0x17), (0x49, 0x2c), (0x70, 0x41)):
        index = _VISITOR_REPLIES[species][1]+displacement
        require(variable(preference+lookup_site, 0x99) == index
                and variable(preference+lookup_site+3, 0x99) == index+6
                and call(preference+lookup_site+10, 6) == 0x128c,
                f"{species} unexpected visitor preference filters")
    first.update({regular, call(regular+0x78, 1), preference, same_question,
                  call(preference+0x1be), call(preference+0x1f0, 1), call(preference+0x201)})

    return first | {lookup, conflict, call(entry+0x9a), resume, idle, finish, clear, visit, greeting, call(greeting+0xb, 1),
            identity, choices, owner, name, call(identity+2), call(owner+7), call(owner+0x1a),
            call(identity+0x6b), call(name+7), call(identity+0x42)}


def collect(data):
    h = parse_header(data)
    code = data[28:h.pool_start]
    rows = parse_code(data)
    pcs = [r["code_offset"] for r in rows]
    procedures = [p for p, row in zip(pcs, rows) if row["opcode"] == 0x30] + [len(code)]
    _, candidates = table(data, h.constant_start, 0xd090)
    _, partner_words = partner_table(data, h, "NEKO")
    partners = {v & 0x0fffffff for v in partner_words}
    selected, strings, filters, excludes = {}, {}, {0x28dc, 0x28e2}, set()
    filters.update(ordinary_question_filters(data))
    filters.update(outing_details(data,h)[2])
    filters.update(ref & 0xffff for row in outing_rows(data, h) for ref in row[1:3] if ref)
    filters.update(ref & 0xffff for row in outing_gifts(data, h) for ref in row[2:4] if ref)
    filters.update((0x3def, 0x2811))  # 12EBB unrestricted lesson and 12DA link lookup
    display_filter, exclusion = faces_word_lookup(data)
    filters.add(display_filter)
    excludes.add(exclusion)

    def body(pc):
        i = bisect_left(procedures, pc)
        require(procedures[i] == pc, "Invalid Toro function")
        end = procedures[i+1]
        return code[pc:end], rows[bisect_left(pcs, pc):bisect_left(pcs, end)]

    def include(pc, block, commands):
        selected[pc] = block
        for r in commands:
            for ref in r["references"]:
                if ref["kind"] == "pool":
                    off = ref["target"]
                    start = h.pool_start + off
                    strings[off] = data[start:data.index(0, start, h.pool_end)]

    # Preserve the retry loop and its source fallback. The caller reports a
    # concrete frontier for a drawn child whose dependencies are still unported.
    for pc in (*place_visit_entries("NEKO", code, 0x1308e), 0x7d43a, 0x2660, 0x2626, 0x0fd1, 0x4001, 0x2092, 0x2151, 0x2c61, 0x2d8a,
               0x12f39, 0x2d21, 0x870f, 0x2d3b, 0x12233, 0x130f3, 0x13195, 0x131b4, 0x13219, 0x1308e, 0x1346f, 0x2962, 0x206d,
               0x2192, 0x2161, 0x217d, 0x8d868, 0x8d7da, 0x8d5d0, 0x8d5b4, 0x20da,
               0x1264e, 0x1258b, 0x2919, 0x12437, 0x12577, 0x12558, 0x1246f, 0x1245a,
               0x2bc9, 0x1c57, 0x1c5b, 0x125d3, 0x11d76, 0x11d9f, 0x11dbc, 0x11d5c, 0x1320e, 0x2105, 0x3a91,
               0x8ddb5, 0x10c9b, 0xb009, 0xbe0d, 0x899f9, 0x1090f, 0xcaae, 0x108c6,
               0xa718, 0xca33, 0x1076a, 0xa59e, 0xc9cd, 0xa58f, 0xca71, 0x1043d, 0xa540, 0xca07,
               0x8b0bd, 0x8b10b, 0x8b0e2, 0x178d, 0x8aa9f, 0x8abae, 0x8ab3c,
               0x8d028, 0x89fc4, 0x89ff1, 0x8d025, 0x8a0cb, 0x4e, 0x46,
               0xd1fe, 0xd017, 0xb22b, 0xcf71, 0xcf9d, 0xcf2e, 0xb13c, 0xa769, 0xce95,
               0x2275, 0x94af, 0x9c8a, 0x50659,
               0x97a3,0x96fb,0x9655,0x95af,0x9b4a,0x9ae4,0x9a71,0x99fb,
               0x1ea6,0x2445,0x233f,0x21ab,0xad2a,0xad13,0xacbb,0xab1b):
        include(pc, *body(pc))
    for pc in sorted(introduction_wait(data, h, 0x8ddb5)):
        include(pc, *body(pc))
    # 89BBF passes the current destination kind into a separate conversation.
    for pc in sorted(gift_entries("NEKO", data, rows)):
        include(pc, *body(pc))
    # All three follow-up handlers can ask Toro to react to the second answer.
    # Keep the actual ASC 70 request, random reply and delay in the script.
    reaction = 0x9544
    require(all(code[site:site+4] == b"\x21" + reaction.to_bytes(3, "little")
                for site in (0x9650, 0x96f6, 0x979e)), "Unexpected Toro answer handler")
    include(reaction, *body(reaction))
    require(table(data,h.constant_start,0x2a44)[1]==(
        0x20000000,0x20000006,0,0x20000000,0x20000007,0x20000010,
        0x20000001,0x20000000,0,0x20000003,0x20000000,0,0x20000005,0x20000000,0),
        "Prepared question match triples changed")

    require(table(data,h.constant_start,0x2b01)[1] ==
            (0x20000001,0x20000001,0,0x20000000,0x20000007,0x20000002),
            "Friends introduction notebook filter changed")
    require(table(data,h.constant_start,0xe25e)[1]==(0x20000000,0x20000006,0x20004000) and
            table(data,h.global_start,0x9a2a)[1]==(0x20000000,0x20000001,0),
            "Friends exchange eligibility filters changed")
    _, roster=table(data,h.global_start,0x9a35)
    require(len(roster)==10 and len(set(roster))==10 and all(
        ref>>16==0xb004 and table(data,h.global_start,ref&0xffff)[1]==(0,0) for ref in roster),
        "Invalid initial meeting roster")
    require(table(data, h.constant_start, 0x2a3c)[1] == (0x20000000, 0x20000006, 0),
            "Prepared question field mask filter changed")

    # This family invokes existing word-form/message services (128C, 29B7,
    # 2A65) with immediate filters/default words, followed by messages, actor
    # commands, optional ASK, and the source return. The RNG still draws from
    # every D090 entry in its original order.
    ops = {0x10,0x11,0x20,0x21,0x30,0x31,0x44,0x48,0x51,0x70,0x80,0x84,0x85,
           0x86,0x87,0x88,0x89,0x8b,0x8e,0x90,0x91,0x94,0x99,0xc0,0xc1,0xf0,0xf6}
    for raw in candidates:
        pc = raw & 0x0fffffff
        block, commands = body(pc)
        # Six entries first look up a matching real word and return false
        # immediately on -1. The direct trait questions use the already
        # recovered display-name, message and trait-write owners. The other
        # positive branches introduce additional teaching services; keep their
        # actual jump and the complete negative path through its early RET.
        reject_guard = (0x30,0x91,0x99,0x84,0x87,0x20,0x89,0x51,0x90,0x80,0xc0,0x11,0x86,0x70,0x31)
        if tuple(r["opcode"] for r in commands[:len(reject_guard)])==reject_guard:
            lookup, minus_one, branch = (commands[i]["code_offset"] for i in (5,9,11))
            end = commands[len(reject_guard)]["code_offset"]
            if (code[lookup:lookup+5]==bytes.fromhex("20 03 b0 11 00") and code[minus_one+1]==255 and
                    int.from_bytes(code[branch+1:branch+4],"little")==end and
                    code[commands[1]["code_offset"]+1:commands[1]["code_offset"]+3]==b"\0\0" and
                    code[commands[8]["code_offset"]+1:commands[8]["code_offset"]+3]==b"\0\0"):
                rest=commands[len(reject_guard):]
                calls={r["references"][0]["target"] for r in rest if r["opcode"] in (0x20,0x21)}
                if calls=={0x497a,0x29b7,0xa8a2}:
                    include(pc,block,commands)
                else:
                    include(pc,code[pc:end],commands[:len(reject_guard)])
                filters.add(struct.unpack_from("<H",code,commands[2]["code_offset"]+1)[0])
                continue
        if any(r["opcode"] not in ops for r in commands):
            continue
        local_filters, local_excludes = set(), set()
        for i, r in enumerate(commands):
            op, at = r["opcode"], r["code_offset"]
            # 94 16 00 / F0 reads the adopted player's name.
            if op == 0x94 and code[at:at+4] != bytes.fromhex("94 16 00 f0"):
                break
            if op == 0xf0 and (i == 0 or commands[i-1]["opcode"] != 0x94):
                break
            if op == 0xf6:
                if code[at+1] != 0 or i == 0 or commands[i-1]["opcode"] != 0x99:
                    break
                if not phrase_entries(data, h, struct.unpack_from("<H", code, at-2)[0]):
                    break
            if op == 0x8b and tuple(code[at+1:at+3]) not in ((0x22,2),(0x23,0),(0x21,2)):
                break
            if op == 0x21 and r["references"][0]["target"] not in (0x29b7, 0x2a65):
                break
            if op == 0x20:
                if code[at+1] != 6 or r["references"][0]["target"] != 0x128c or i < 6:
                    break
                args = commands[i-6:i]
                a,b,c,d,e,f = (q["opcode"] for q in args)
                if not (a==0x99 and b in (0x84,0x99) and c==0x88 and d in (0x84,0x99)
                        and e==0x87 and f==0x86):
                    break
                for n, dest in ((0,local_filters),(1,local_filters),(3,local_excludes)):
                    if args[n]["opcode"]==0x99:
                        dest.add(struct.unpack_from("<H",code,args[n]["code_offset"]+1)[0])
        else:
            include(pc, block, commands)
            filters.update(local_filters)
            excludes.update(local_excludes)
    # The recurring prompted-lesson and everyday-contact families call the
    # same native word, actor, answer, and clock owners. Preserve each actual
    # block and its data dependencies. Anything outside these operands keeps
    # its existing source boundary.
    calls = {0x128c,0x2151,0x2262,0x228f,0x26a5,0x2919,0x29b7,0x2a65,
             0x821e,0x92e2,0x93ba,0x9408,0x946e,0x94d1,0x138aa}
    carried, _ = project_word_reuse(data,rows)
    # Native substitutions for these two leaf addresses use the same live
    # dictionary and never need their original callback frames.
    calls.update(carried.keys() | {0x11b0,0x1ea6,0x2275,0x233f,0x2445,0x497a,0x94af,0x94e8,
                                   0x97a3,0x9b4a,0x9c8a,0xa8a2,0xad2a,0x50659})
    flow_ops = ops | {0x12,0x13,0x25,-1,0x4e,0x67,0x81,0x82,0x8a,0x91,0x95,0xc2,0xc3,0xc4,
                      0xbc,0xc5,0xc8,0xc9,0xd0,0xd2,0xd4,0xe0,0xe1,0xf4,0xf5}

    # Calendar, day class, month and clock entries can run alongside D090.
    # The first day and five hand-reviewed prompts are projected separately.
    catalog=event_targets(data,"NEKO")
    separate={0x846ab,0x848f9,0x84b63,0x84d7a,0x84e93,0x84f41,0x8506d,0x8528b,0x85439}
    helpers={0x11129,0x111d5,0x11222,0x112fd,0x114a8,0x114e6,0x1173e,0x11787,
             0x117f2,0x11810,0x11a79,0x11ab9,0x7476f,0x7479c,0x7d98f,0x7f71e}
    # 2892 reads the partner's companion species (card field 22).
    helpers.add(0x2892)
    # One handler also belongs to the hand-picked word reuse module.
    helpers.update(lesson_callbacks(code, rows, 0x2446) - carried.keys())
    additional=(catalog-separate-carried.keys()) | helpers | partners
    catalog_calls=calls | helpers | {0xf30,0x2246,0x2254,0x22f5,0x2945,0x2b74,0x4929,0x13412}
    for raw in (*candidates,*sorted(additional)):
        pc = raw & 0x0fffffff
        is_catalog=pc in additional
        block, commands = body(pc)
        if selected.get(pc)==block:
            continue
        local_filters, local_phrases = set(), set()
        for i, r in enumerate(commands):
            op, at = r["opcode"], r["code_offset"]
            if pc in partners:
                if op==0x98 and struct.unpack_from("<H",code,at+1)[0]==_PARTNER_TOPICS["NEKO"][1]:
                    continue
                if op==0x20 and r["references"][0]["target"] in (0x21d2,0x21ec):
                    continue  # The date helpers are also part of the room event projection.
            if op not in flow_ops and not (is_catalog and op in (0x83,0xb3,0xb8,0xb9,0xd1)):
                break
            if op in (0x20,0x21) and r["references"][0]["target"] not in (catalog_calls if is_catalog else calls):
                break
            if op == 0x25 and (code[at+3]!=0 or struct.unpack_from("<H",code,at+1)[0]
                               not in (0x29c6,0x29ca,0x75f6)):
                break
            if op == 0x8b:
                service, argc = code[at+1:at+3]
                if (service,argc) not in ((0x22,2),(0x23,0),(0x11,1),(0x63,2),(0x52,3)) and not (
                    service==0x21 and 1<=argc<=10 or pc==0x86cd6 and (service,argc) in ((0x53,1),(0x52,2))
                ):
                    break
            if op in (0x94,0x95) and pc in (0x7479c,0x74a19) and code[at+1:at+3]==b"\x17\0":
                continue
            if op == 0x94 and struct.unpack_from("<H",code,at+1)[0] not in (0x15,0x16,0x59a3):
                break
            if op == 0x95 and struct.unpack_from("<H",code,at+1)[0] not in (0x3dd2,0x59a8,0x59af,0x59b6):
                break
            if op == 0xf6 and (i==0 or commands[i-1]["opcode"]!=0x99 or code[at+1]!=0
                               or not phrase_entries(data,h,struct.unpack_from("<H",code,at-2)[0])):
                break
            if op != 0x99:
                continue
            ct, = struct.unpack_from("<H",code,at+1)
            if ct in (0x2446,0x2873) or (ct==0x243f and pc in (0x11b96,0x11c39)):
                continue
            if i+1<len(commands) and code[r["end"]-28:r["end"]-25]==bytes.fromhex("8b6302"):
                _, terms=table(data,h.constant_start,ct)
                if not terms or len(terms)%3 or any(
                    f>>28!=2 or f&0xfffffff>=19 or k not in (0x20000000,0x20000006,0x20000007,0x20000008)
                    for f,k in zip(terms[::3],terms[1::3])
                ):
                    break
            elif phrase_entries(data,h,ct):
                local_phrases.add(ct)
            elif contact_word_filter(data,h,ct):
                local_filters.add(ct)
            else:
                break
        else:
            include(pc,block,commands)
            filters.update(local_filters)
            for ct in local_phrases:
                for entry in phrase_entries(data,h,ct):
                    offset=entry&0xfffffff
                    start=h.pool_start+offset
                    strings[offset]=data[start:data.index(0,start,h.pool_end)]
                # A phrase array may also serve as 128C's spelling exclusions.
                excludes.add(ct)
    for pc in additional:
        require(selected.get(pc)==body(pc)[0], f"Unresolved NEKO catalog function {pc:X}")
    return selected, strings, tuple(sorted(filters)), tuple(sorted(excludes))


def project_common_topic(data):
    blocks, strings, _, _ = collect(data)
    return blocks, strings


def common_topic_filters(data):
    return collect(data)[2]


def common_topic_exclusions(data):
    return collect(data)[3]


def common_topic_vocabulary(data):
    return collect(data)[2:]
