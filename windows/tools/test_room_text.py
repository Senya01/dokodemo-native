"""Run native conversation checks using the font in this build's shipped DATA.BP."""
import argparse
import mmap
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from extract_bpar import BparArchive
from iso_reader import Region


def repeat_lesson_roles():
    """Distinct (category, subtype, role) triples from the free lesson answers."""
    details = (
        (3, 18, 20, 24, 34, 66, 130, 258, 514), (2,), (3, 6, 14, 18, 34), (4, 11, 26, 42),
        (17, 33, 34, 36, 40, 65), (17, 18, 20, 24, 33, 34, 36, 40, 50, 80, 96),
        (1, 6, 10, 18, 32, 1024, 2048, 12288, 20480, 36864, 69632), (1, 2, 4), (0,),
        (1, 2, 4), (1, 2, 4), (1, 2, 4, 8, 20, 36, 68), (9, 10, 12), (2, 3, 6, 8),
        (0,), (1, 2, 4, 24, 40, 72, 136), (0,), (0,),
    )
    people = (41, 73, 137, 262, 265)
    named = {(1, 18): people, (1, 20): (256,), (1, 24): (256,),
             (2, 2): (6, 9, 16), (4, 6): people, (8, 4): people + (272,), (8, 26): people + (272,)}
    return [(1 << n, detail, role) for n, options in enumerate(details) for detail in options
            for role in named.get((1 << n, detail), (265,) if n < 4 else (0,))]


def lesson_label_site(kind, detail, role, flags):
    """Match the first applicable mask in the BFE word-class helpers."""
    def first(bits, *arms):
        for mask, label in arms:
            if bits & mask:
                return label
        raise ValueError("No matching subtype in the free lesson")

    gender = 0 if role & 1 else 1 if role & 2 else 2
    if kind == 1:
        plain, combined = first(detail, (16, (0x2d2, 0x2d8)), (32, (0x305, 0x30b)), (64, (0x334, 0x33a)),
                                (128, (0x368, 0x36e)), (256, (0x398, 0x39e)), (0xffff, (0x3ba, 0x3c0)))
        return (combined, (0x297, 0x2b4)[gender]) if gender < 2 else (plain,)
    if kind == 2:
        return ((0x3fd, 0x414, 0x41a)[gender],)
    if kind == 4:
        if flags & 0x300:
            raise ValueError("Marked entry outside a first free lesson")
        plain, combined = first(detail, (8, (0x4df, 0x4e5)), (4, (0x512, 0x518)),
                                (32, (0x541, 0x547)), (16, (0x570, 0x576)), (0xffff, (0x592, None)))
        if gender == 2:
            return (plain,)
        suffix = (0x436, 0x453)[gender]
        return (combined, suffix) if combined else (suffix,)
    if kind == 8:
        labels = first(detail, (4, (0x5d5, 0x5ec, 0x5f2)), (16, (0x61a, 0x631, 0x637)),
                       (32, (0x65f, 0x676, 0x67c)), (0xffff, (0x682,) * 3))
        return (labels[gender],)
    # The editor supplies combinations of bits. For example, 34 is an
    # individual action even though bit 2 is also present.
    fixed = {256: 0xd1c, 16384: 0xd83, 65536: 0xda2, 131072: 0xdaf}
    if kind in fixed:
        return (fixed[kind],)
    tests = {
        16: ((32, 0x6af), (64, 0x6c6), (16, 0x6dd), (8, 0x6f4), (2, 0x70b), (4, 0x722)),
        32: ((64, 0x755), (48, 0x76c), (16, 0x783), (32, 0x79a), (2, 0x7b1), (4, 0x7c8)),
        64: ((4, 0x818), (8, 0x82f), (16, 0x846), (2, 0x85d), (32, 0x874), (1024, 0x88c),
             (2048, 0x8a4), (8192, 0x8bc), (16384, 0x8d4), (32768, 0x8ed), (4096, 0x905), (1, 0x90b)),
        128: ((2, 0x938), (4, 0x94f), (1, 0x955)),
        512: ((2, 0x982), (4, 0x999), (1, 0x99f)),
        1024: ((2, 0x9cc), (4, 0x9e3), (1, 0x9e9)),
        2048: ((2, 0xa16), (8, 0xa2d), (16, 0xa44), (32, 0xa5b), (64, 0xa72), (4, 0xa89), (1, 0xa8f)),
        4096: ((2, 0xabc), (4, 0xad3), (8, 0xaea), (1, 0xaf0)),
        8192: ((8, 0xb1d), (4, 0xb34), (2, 0xb3a)),
        32768: ((16, 0xb67), (32, 0xb7e), (64, 0xb95), (128, 0xbad), (8, 0xbc4), (2, 0xbdb), (4, 0xbf2), (1, 0xbf8)),
    }
    return (first(detail, *tests[kind]),)


def repeat_label(script, actor, kind, detail, role, flags):
    from ksc_format import inline_end, parse_header
    header = parse_header(script)
    code = script[28:header.pool_start]

    def text(index):
        start = header.pool_start + index
        return script[start:script.index(0, start)]

    def pool(pc):
        if code[pc] != 0x88:
            raise ValueError("Missing KSC name constant")
        return text(int.from_bytes(code[pc + 1:pc + 4], "little"))

    def expand(pc, op, slot, value):
        if code[pc] != op:
            raise ValueError("Missing expression formatting a learned name")
        end, refs = inline_end(code, pc + 1, len(code))
        raw = code[pc + 1:end - 1]
        if [r["index"] for r in refs if r["opcode"] == 0x14] != [slot]:
            raise ValueError("Wrong learned name insertion")
        for r in reversed(refs):
            index, pos = r["index"], r["offset"] - pc - 1
            if r["opcode"] == 0x14:
                field = value
            elif r["opcode"] == 0x17:
                start = header.global_start + 4 * index
                ref = int.from_bytes(script[start:start + 4], "little")
                if ref >> 28 != 5:
                    raise ValueError("Invalid default speech ending")
                field = text(ref & 0x0fffffff)
            else:
                raise ValueError("Unknown learned name control")
            raw = raw[:pos] + field + raw[pos + 3:]
        return raw

    target = lesson_label_site(kind, detail, role, flags)
    name = pool(target[0]) if len(target) == 1 else expand(target[0], 0x8e, 1, pool(target[1]))
    pc = (0x3fee, 0x3ff1, 0x402d, 0x4038, 0x3f1c)[actor]
    return pc, expand(pc, 0x48, 2, name)


def check_lesson_labels(script, actor, logs):
    """Compare the complete formatted message before the second lesson reply."""
    expected = set()
    outcomes = set()
    for kind, detail, role in repeat_lesson_roles():
        pc, message = repeat_label(script, actor, kind, detail, role, 0x7024)
        outcomes.add(message)
        for positive in (0, 1):
            expected.add((f"Learned label actor {actor} class {kind} detail {detail} role {role} flags {0x7024} "
                          f"positive {positive} message {pc} bytes {message.hex()}").encode("ascii"))
    if len(expected) != 202 or len(outcomes) != 73 or len(logs) != len(expected) or set(logs) != expected:
        raise ValueError("Repeated word responses disagree with the original script")
    return f"Label check actor {actor} roles 101 texts {len(outcomes)} responses {len(logs)}"


def check_opening_gifts(data, output):
    """Compare every draw against the five scripts in the installation."""
    from package_room_inventory import first_gift_records

    results = [s for s in output.splitlines() if s.startswith(b"Opening gift ")]
    expected = []
    with data.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        disc = BparArchive(Region(mapped), alignment=2048)
        for actor, name in enumerate(("NEKO", "ROBO", "USAGI", "INU", "KAERU")):
            ids = [item for _, _, item, _ in first_gift_records(disc, name)]
            for letter in range(2):
                for draw, item in enumerate(ids):
                    for discard in range(2):
                        lines = discard * (3 if actor == 3 else 2)
                        expected.append((f"Opening gift actor {actor} letter {letter} draw {draw} item {item} "
                                         f"discard {discard} lines {lines} kept {1-discard} diary 1").encode("ascii"))
    if len(expected) != 100 or results != expected:
        raise ValueError("Opening gift draws disagree with the resident scripts")
    print("Opening gifts verified against 5 resident scripts")


def original_script(data: Path, actor: int):
    name = ("NEKO", "ROBO", "USAGI", "INU", "KAERU")[actor]
    with data.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        disc = BparArchive(Region(mapped), alignment=2048)
        package = BparArchive(disc.payload(disc.by_name("KS" + name + ".BPM")))
        resource = package.payload(package.by_name(name + ".KSC"))
        script = resource.read(0, resource.size)
    return name, script


def catalog_outcomes(actor, entries, procedures, returns):
    """Mark cold returns, refusals or both. Every trained callback must return."""
    if (len(returns) != 4 or not entries or not set(entries) <= set(procedures)
            or len(procedures) != len(set(procedures))):
        raise ValueError("Invalid calendar procedure list")
    result = {}
    for profile, row in zip((22, 23, 24, 62), returns, strict=True):
        prefix = f"room_callbacks {actor} {profile} ".encode()
        if not row.startswith(prefix):
            raise ValueError("Wrong callback manifest")
        for pc, field in zip(entries, row[len(prefix):].split(b" "), strict=True):
            flags = int(field)
            outcome = flags & 3
            if flags >> 2 != pc or not outcome or str(flags).encode() != field:
                raise ValueError("Callback order or outcome changed")
            if profile == 24:
                if outcome != 1:
                    raise ValueError("Missing calendar return after lessons")
            else:
                result[pc] = result.get(pc, 0) | outcome
    return "".join(str(result.get(pc, 0)) for pc in procedures)


def check_calendar_decisions(actor, entries, output):
    """Match both replays to their original positions, including repeated callbacks."""
    for kind in ("decisions", "initial"):
        label = f"Calendar {kind} ".encode("ascii")
        records = [line for line in output.splitlines() if line.startswith(label)]
        if not entries or len(entries) != len(records):
            raise ValueError(f"Wrong {kind} calendar length for actor {actor}")
        for index, (entry, line) in enumerate(zip(entries, records)):
            prefix = label + f"{actor} index {index} entry {entry} paths ".encode("ascii")
            if not line.startswith(prefix):
                raise ValueError(f"Wrong {kind} calendar callback for actor {actor}, index {index}")


def calendar_keys():
    """A leap year, the stay groups, both departures, eight periods and twelve month bits."""
    def bcd(n):
        return n // 10 * 16 + n % 10

    for month, end in enumerate((31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31), 1):
        for day in range(1, end + 1):
            yield bcd(month) * 256 + bcd(day), False
    for key in (*range(1, 10), 200, 201, *range(100, 108)):
        yield key, False
    for bit in range(16, 28):
        yield 1 << bit, True


def schedule_results(actor, original, capacity, output):
    """Check selected rows, their child ordinals and every save word in source order."""
    if capacity != 8 or original[0][0] != 0:
        raise ValueError("Unexpected calendar selector or birthday slot")
    records = iter(line for line in output.splitlines() if line.startswith(b"room_schedule "))
    for birthday in (0x19900101, 0x19800229):
        entries = [(birthday & 65535, original[0][1]), *original[1:]]
        removed = set()
        history = [0] * 5
        choices = [[0] * len(targets) for _, targets in entries]
        calls = misses = full = 0
        for key, masked in calendar_keys():
            repeats = 0
            while repeats < 256:
                candidates = [i for i, (k, _) in enumerate(entries)
                              if i not in removed and ((k & key) == key if masked else k == key)]
                full += len(candidates) > capacity
                eligible = candidates[:capacity]
                line = next(records, b"")
                prefix = f"room_schedule {actor} {birthday} {key} {int(masked)} ".encode()
                if not line.startswith(prefix):
                    raise ValueError(f"Missing calendar selection {actor}/{key}")
                fields = [int(x) for x in line[len(prefix):].split(b" ")]
                picked, pc, draw, second = fields[:4]
                if (fields[9:] != eligible or max(draw, second) >= 1 << 32 or min(draw, second) < 0):
                    raise ValueError(f"Wrong calendar candidates {actor}/{key}")
                calls += 1
                if not eligible:
                    if (picked, pc, draw, second) != (999, 0, 0, 0) or fields[4:9] != history:
                        raise ValueError("Empty selection changed the calendar")
                    misses += 1
                    break
                index = eligible[draw % len(eligible)]
                targets = entries[index][1]
                pos = second % len(targets)
                if picked != index or pc != targets[pos]:
                    raise ValueError(f"Calendar callback mismatch at {actor}/{index}")
                choices[index][pos] += 1
                if len(targets) == 1:
                    if second:
                        raise ValueError("Direct selection had a second draw")
                    removed.add(index)
                    history[index // 28] |= 0x20000000 | (1 << (index % 28))
                    repeats = 0
                else:
                    repeats += 1
                if fields[4:9] != history:
                    raise ValueError(f"Calendar history mismatch at {actor}/{index}")
        for i, counts in enumerate(choices):
            if not all(counts) or (len(counts) == 1 and counts != [1]):
                raise ValueError(f"Missing calendar choices for actor {actor}, row {i}: {counts}")
        yield birthday, calls, misses, full, len(removed), choices
    if next(records, None) is not None:
        raise ValueError("Repeated calendar results")


def measured_catalog(data, actor, traces, returns, output):
    from ksc_format import parse_code
    from package_room_activity_event import ACTORS, event_rows

    name, script = original_script(data, actor)
    spec = next(spec for spec in ACTORS if spec[0] == name)
    catalog = event_rows(script, name, *spec[2:])
    entries = [pc for _, choices in catalog for pc in choices]
    code = parse_code(script)
    procedures = [row["code_offset"] for row in code if row["opcode"] == 0x30]
    check_calendar_decisions(actor, entries, output)
    # Derive the addresses for the household comparisons from the early
    # refusals, so an input matrix cannot be credited to a different script.
    initial = [s for s in output.splitlines() if s.startswith(b"Calendar initial ")]
    refused = [(i, entries[i]) for i, s in enumerate(initial) if b" declines 1 " in s]
    pairs = [s for s in output.splitlines() if s.startswith(b"Calendar requirement ")]
    expected = [f"Calendar requirement {actor} index {i} entry {entry} mask {mask} paths ".encode("ascii")
                for mask in range(16) for i, entry in refused]
    if any(not got.startswith(prefix) for got, prefix in zip(pairs, expected, strict=True)):
        raise ValueError(f"Wrong calendar prerequisites for actor {actor}")
    cells = catalog_outcomes(actor, entries, procedures, returns)
    print(trace_masks(actor, code, traces, catalog=True))
    print(f"callback_outcomes actor={actor} rows={len(entries)} cells={cells}")
    for birthday, calls, misses, full, retired, choices in schedule_results(actor, catalog, script[28 + spec[2] + 5], output):
        report = " ".join(",".join(map(str, row)) for row in choices)
        print(f"Calendar selector {actor} birthday {birthday} calls {calls} empty {misses} capped {full} "
              f"removed {retired} choices {report}")


def partner_prompts(name, script, code):
    """Read the selected callback table, including questions reached through helpers."""
    from ksc_format import parse_header
    from package_room_common_topic import partner_table, table

    header = parse_header(script)
    _, entries = partner_table(script, header, name)
    starts = [i for i, op in enumerate(code) if op["opcode"] == 0x30] + [len(code)]
    bodies = {code[i]["code_offset"]: code[i:end] for i, end in zip(starts, starts[1:])}

    def prompts(entry):
        for op in bodies[entry]:
            offset = op["offset"] + 1
            if op["opcode"] == 0x8b and script[offset] == 0x21:
                yield op["code_offset"] + 3
            elif op["opcode"] in (0x20, 0x21):
                child = op["references"][0]["target"]
                # Two Robo callbacks share a question about the previous partner.
                # Toro's third callback in the selected reply table calls 2B74.
                if (name, child) in (("ROBO", 0x9741), ("NEKO", 0x2b74)):
                    yield from prompts(child)
            elif name == "NEKO" and op["opcode"] == 0x25:
                index = int.from_bytes(script[offset:offset+2], "little")
                if index == 0x75f6:
                    # The fixed post-interview stream takes the third of these three callbacks.
                    _, children = table(script, header.constant_start, index)
                    if len(children) != 3 or children[2] >> 28 != 7:
                        raise ValueError("Invalid nested partner question")
                    yield from prompts(children[2] & 0x0fffffff)

    return [(v & 0x0fffffff, list(prompts(v & 0x0fffffff))) for v in entries]


def check_comparison_recovery(name, code, endings):
    """Follow the local dispatcher and the six active calls at the comparison picker."""
    from package_room_talk import EXCHANGE_ROUTES

    def expect(pc, data):
        if pc < 0 or code[pc:pc+len(data)] != data:
            raise ValueError(f"{name} comparison dispatch mismatch at {pc:x}")

    def call(pc, argc=0):
        op = bytes((0x20, argc)) if argc else b"\x21"
        expect(pc, op)
        start = pc+len(op)
        target = int.from_bytes(code[start:start+3], "little")
        if not 0 < target < len(code) or start+3 > len(code):
            raise ValueError(f"{name} invalid comparison call at {pc:x}")
        return target

    # A protected block encloses the argument switch. Its handler dispatches
    # the same argument again. Argument zero belongs to the visiting friend.
    root = 0x8ddb5 if name == "NEKO" else EXCHANGE_ROUTES[name][0]
    expect(root, b"\x30\x00\x18" + (root+0x2b2).to_bytes(3, "little"))
    expect(root+0x2b2, b"\x1a\x10" + (root+2).to_bytes(3, "little"))
    expect(root+0x16c, b"\x13\0\0\0\x20" + (root+0x17c).to_bytes(3, "little"))
    call(root+0x174)
    expect(root+0x18f, b"\x02\0\0\x20" + (root+0x1cc).to_bytes(3, "little"))
    expect(root+0x196, bytes.fromhex("802a80018bf00299"))
    expect(root+0x1a0, bytes.fromhex("800151"))
    entry = call(root+0x1a3)
    ask = call(entry+0x80)
    known = call(ask+0x6d)
    requests = call(known+0x58, 1)
    thread = call(requests+0x109, 2)
    form = call(thread+0x76, 2)
    editor = form-0x63a
    resumes = (ask+0x71, known+0x5d, requests+0x10e, thread+0x7b)
    if resumes != (entry-0x31b, entry-0x3d8, entry-0x5da, editor+0x921):
        raise ValueError(f"{name} invalid addressed question return")
    picker = call(form+0x1ab)
    expect(picker+0x82, bytes.fromhex("8b2106898001e17031"))
    expect(form+0x211, b"\x02\xf5\x99" + endings.to_bytes(2, "little") + b"\x90\x0a\0\xf4\x51")


def directed_question_reports(actor, name, script):
    """Check text saved after both forms against their separate tables."""
    from hashlib import sha256
    from ksc_format import parse_header
    from package_room_common_topic import visitor_question_lists
    from package_room_talk import exchange_entries

    header = parse_header(script)
    if name == "NEKO":
        banks = visitor_question_lists(script, header, 0x2b0c)
    else:
        _, _, banks = exchange_entries(script, header, name)
    ordinary, comparison = sorted(banks)
    check_comparison_recovery(name, script[28:header.pool_start], comparison)
    questions, comparisons = banks[ordinary], banks[comparison]

    def digest(reference):
        at = header.pool_start + (reference & 0x0fffffff)
        return sha256(script[at:script.index(0, at)]).hexdigest()

    if len(questions) != 14 or len(comparisons) != 3:
        raise ValueError(f"Unknown preset counts for {name}")
    endings = [digest(first) for first in questions[:4]] + [sha256(b"B").hexdigest()]
    pairings = [digest(second) for second in comparisons] + [sha256(b"C").hexdigest()]
    for contact in (601, 602):
        for preset, first in enumerate(endings):
            for pair, second in enumerate(pairings):
                typed = int(preset == 4) + int(pair == 3)
                yield (f"Directed pair {actor} {contact} {preset} {pair} {first} {second} "
                       f"2 {3+typed} 21").encode()


def partner_paths(actor, topics):
    """Generate the required card routes in script rank and menu order."""
    from itertools import product

    paths = questions = alternate = depth = 0
    for rank, (entry, sites) in enumerate(topics):
        if len(sites) > 2:
            raise ValueError("Unexpected post-interview menu depth")
        depth = max(depth, len(sites))
        for answers in product(range(2), repeat=len(sites)):
            paths += 1
            questions += len(answers)
            alternate += sum(answers)
            choices = "".join(f" {site}/2/{pick}" for site, pick in zip(sites, answers, strict=True))
            yield f"Partner path actor {actor} rank {rank} body {entry} choices{choices} done".encode()
    yield (f"Partner replies actor {actor} paths {paths} questions {questions} "
           f"alternate {alternate} depth {depth}").encode()


def outing_prompts(name, script, code):
    """Match the subtype switch to the first question in each of its handlers."""
    import hashlib
    from ksc_format import parse_header
    from package_room_teaching_category import prompted_lesson_entries

    header = parse_header(script)

    family = prompted_lesson_entries(name, code, script)
    starts = [i for i, op in enumerate(code) if op["opcode"] == 0x30] + [len(code)]
    bodies = {code[i]["code_offset"]: code[i:end] for i, end in zip(starts, starts[1:])
              if code[i]["code_offset"] in family}
    # A switch record stores its first key after the opcode. The remaining
    # keys occupy separate records at the start of their respective arms.
    roots = [body for body in bodies.values()
             if sum(op["opcode"] in (0x20, 0x21) and op["references"][0]["target"] in family
                    for op in body) == len(family)-1]
    from room_outing_cases import SUBTYPE_INDEX
    if (len(roots) != 1 or len(bodies) != 10 or SUBTYPE_INDEX >= len(starts) - 1
            or roots[0][0] != code[starts[SUBTYPE_INDEX]]):
        raise ValueError(f"Unknown invitation category dispatcher for {name}")
    def pool_label(item):
        offset = item["offset"] + 1
        start = header.pool_start + int.from_bytes(script[offset:offset+2], "little")
        return script[start:script.index(0, start)+1]

    menus, key = {}, None
    for op in roots[0]:
        if op["opcode"] in (0x13, -1):
            start = op["offset"] + (op["opcode"] == 0x13)
            key = int.from_bytes(script[start:start+4], "little")
        elif op["opcode"] in (0x20, 0x21):
            if key is None or key >> 28 != 2 or (key & 0x0fffffff) in menus:
                raise ValueError(f"Repeated or missing invitation class in {name}")
            target = op["references"][0]["target"]
            intro, labels = [], []
            for item in bodies[target]:
                if item["opcode"] == 0x48:
                    intro.append(item["code_offset"])
                if item["opcode"] == 0x88:
                    labels.append(pool_label(item))
                if item["opcode"] == 0x8b and script[item["offset"]+1] == 0x21:
                    size = script[item["offset"]+2]
                    if len(intro) != 1 or len(labels) != size or not 2 <= size <= 19:
                        raise ValueError(f"Unexpected word prompt in {name}")
                    menus[key & 0x0fffffff] = (intro[0], size, hashlib.sha256(b"".join(labels)).hexdigest())
                    break
            key = None
    if key != 0 or len(menus) != 9 or len(set(menus.values())) != 9:
        raise ValueError(f"Incomplete invitation question table for {name}")
    # No class constraint uses the same 19 rows as an unprompted lesson.
    # The invitation message is in its caller, before the call that draws
    # the list. Do not treat the previous procedure's message as the prompt.
    selectors = [i for i, op in enumerate(code) if op["opcode"] == 0x8b
                 and script[op["offset"]+1:op["offset"]+3] == b"\x21\x13"]
    if len(selectors) != 1:
        raise ValueError(f"Unknown free lesson menu for {name}")
    index = selectors[0]
    start = max(i for i in starts if i < index)
    owner = code[start]["code_offset"]
    callers = [i for i, op in enumerate(code)
               if op["opcode"] in (0x20, 0x21) and op["references"][0]["target"] == owner]
    if len(callers) != 1:
        raise ValueError(f"Unknown free lesson caller for {name}")
    intro = next(op for op in reversed(code[:callers[0]]) if op["opcode"] in (0x30, 0x48))
    labels = [pool_label(item) for item in code[start:index] if item["opcode"] == 0x88]
    if intro["opcode"] != 0x48 or len(labels) != 19 or not all(len(s) > 1 for s in labels):
        raise ValueError(f"Incomplete free lesson menu for {name}")
    menus[0] = (intro["code_offset"], 19, hashlib.sha256(b"".join(labels)).hexdigest())
    return roots[0][0]["code_offset"], menus


def subtype_expectations(actor, selector, menus):
    """Program order, raw labels and results for a direct selector test.

    The caller in this test supplies a reserved dictionary row and a mask.
    These lines deliberately do not enter the ordinary program traces.
    """
    from room_outing_cases import SUBTYPE_RESULTS

    if tuple(menus) != (*SUBTYPE_RESULTS, 0):
        raise ValueError(f"Unknown lesson dispatch order for actor {actor}")
    for arm, (key, rows) in enumerate(SUBTYPE_RESULTS.items(), 1):
        completed = back = 0
        for first, target in enumerate(rows):
            food = target == "food"
            answers = SUBTYPE_RESULTS[384] if food else (target,)
            for second, value in enumerate(answers):
                fields = f"{actor} {key} {first} {second}"
                for menu in ((key, 384) if food else (key,)):
                    pc, count, signature = menus[menu]
                    if count != len(SUBTYPE_RESULTS[menu]):
                        raise ValueError(f"Unknown lesson subtype menu {menu} for actor {actor}")
                    yield f"Subtype prompt {fields} {pc} {count} {signature}".encode()
                if value is None:
                    result = "-2 0 0"
                    back += 1
                else:
                    result = f"163 {value[0]} {value[1]}"
                yield f"Subtype return {fields} {result}".encode()
                completed += 1
        yield f"Lesson dispatch {actor} {selector} {arm} {key} {len(rows)} {completed} {back}".encode()


def check_address_editor(script, code, pool, menu):
    """Match the two correction paths and the saved default to the name menu."""
    def raw(i):
        return script[code[i]["offset"]:code[i]["end"]]

    def target(i, opcode):
        if code[i]["opcode"] != opcode or len(code[i]["references"]) != 1:
            raise ValueError("Missing address editor branch")
        return code[i]["references"][0]["target"]

    def label(i):
        if code[i]["opcode"] != 0x88:
            raise ValueError("Missing address confirmation label")
        start = pool + int.from_bytes(raw(i)[1:], "little")
        return script[start:script.index(0, start)]

    ask = next((i for i in range(menu+1, len(code)) if code[i]["opcode"] in (0x30, 0x31)
                or (code[i]["opcode"] == 0x8b and raw(i) == b"\x8b\x21\x02")), None)
    if ask is None or code[ask]["opcode"] != 0x8b or ask < menu+17 or ask+15 >= len(code):
        raise ValueError("Missing address confirmation")
    if (label(ask-2), label(ask-1)) != ("そう".encode("cp932"), "まちがい".encode("cp932")):
        raise ValueError("Unexpected address confirmation choices")
    # Answer 2 must reopen local pair 3. Empty text jumps past this
    # confirmation and assigns word + the ordinary honorific to field 13.
    if (raw(ask+2) != b"\x80\x02" or code[ask+3]["opcode"] != 0xc0
            or target(ask+4, 0x11) != code[ask+6]["code_offset"]
            or target(ask+5, 0x10) != code[ask-17]["code_offset"]
            or raw(ask-17) != b"\x91\x03\0" or code[ask-14]["opcode"] not in (0x20, 0x21)
            or label(ask-10) or code[ask-9]["opcode"] != 0xc0
            or target(ask-8, 0x12) != code[ask+7]["code_offset"]
            or raw(ask+12) != b"\x80\x0d" or code[ask+13]["opcode"] != 0xf5
            or raw(ask+14) != b"\x8e\x14\x06\0" + "さん".encode("cp932") + b"\0"
            or code[ask+15]["opcode"] != 0x51):
        raise ValueError("Unexpected correction or default in the address editor")


def fixed_prompts(actor, script, code):
    """Match the first question after a fixed class to its original labels."""
    import hashlib
    from ksc_format import parse_header

    # Address form, direction, shop, place, food, object, confirmation.
    # Inu has no open invitation for an unqualified object.
    messages = (
        (0x42e7, 0x5978, 0x5d90, 0x5f89, 0x608f, 0x6831, 0x7d7c),
        (0x4334, 0x598f, 0x5daf, 0x5faa, 0x60b2, 0x6864, 0x7dc7),
        (0x430b, 0x59c5, 0x5ddd, 0x5fd6, 0x60dc, 0x687e, 0x7dc7),
        (0x4202, 0x58df, 0x5cfd, 0x5ef6, 0x5ffc, None,   0x7d65),
        (0x41c3, 0x58a7, 0x5cc5, 0x5ec4, 0x5fd0, 0x678d, 0x7cec),
    )[actor]
    pc = {op["code_offset"]: i for i, op in enumerate(code)}
    header = parse_header(script)
    menus = {}
    for family, (message, count) in enumerate(zip(messages, (8, 4, 4, 7, 4, 4, 2))):
        if message is None:
            continue
        i = pc[message]
        if code[i]["opcode"] != 0x48:
            raise ValueError(f"Expected introduction at {message:x}")
        if family == 0:
            # One helper asks about the name. The eight labels are in its caller.
            owner = next(op["code_offset"] for op in reversed(code[:i]) if op["opcode"] == 0x30)
            calls = [j for j, op in enumerate(code)
                     if op["opcode"] in (0x20, 0x21) and op["references"][0]["target"] == owner]
            if len(calls) != 1:
                raise ValueError("Ambiguous name menu")
            i = calls[0]
        ask = next(j for j in range(i+1, len(code)) if code[j]["opcode"] == 0x31 or
                   (code[j]["opcode"] == 0x8b and script[code[j]["offset"]+1] == 0x21))
        if code[ask]["opcode"] == 0x31 or script[code[ask]["offset"]+2] != count:
            raise ValueError(f"Unexpected invitation list at {message:x}")
        labels = []
        if family == 0:
            check_address_editor(script, code, header.pool_start, ask)
        for n, op in enumerate(code[ask-count:ask]):
            offset = op["offset"]
            if family == 0 and 1 <= n <= 5:
                if script[offset:offset+4] != b"\x8e\x14\x06\0":
                    raise ValueError("Missing word before the suffix")
                start = offset+4
            elif op["opcode"] == 0x88:
                start = header.pool_start + int.from_bytes(script[offset+1:offset+3], "little")
            else:
                raise ValueError("Unexpected invitation label")
            labels.append(script[start:script.index(0, start)+1])
        menus[family] = (message, count, hashlib.sha256(b"".join(labels)).hexdigest())
    return menus


def fixed_family(mask, terms):
    if mask in (1, 8):
        return 0
    if mask == 32:
        return 1
    qualifiers = {n & 0x0fffffff for field, op, n in zip(terms[::3], terms[1::3], terms[2::3])
                  if field == 0x20000008 and op == 0x20000006}
    if mask == 64 and 2 in qualifiers:
        return 2
    if mask == 64 and not qualifiers:
        return 3
    if mask == 128:
        return 4
    if mask == 8192 and not qualifiers:
        return 5
    return 6


def check_outing_lessons(data, actor, code, output):
    """Check all choices of each invitation against this installation."""
    from ksc_format import parse_header
    from package_room_common_topic import OUTING_ACTORS, outing_rows, table

    name, script = original_script(data, actor)
    header = parse_header(script)
    _, menus = outing_prompts(name, script, code)
    fixed = fixed_prompts(actor, script, code)
    roster = next(spec[6] for spec in OUTING_ACTORS if spec[0] == name)
    rows = list(outing_rows(script, header, roster))
    starts = f"Starting familiar actor {actor} descriptor ".encode()
    log = iter(line for line in output.splitlines()
               if line.startswith((b"Starting familiar ", b"Lesson route ", b"Lesson labels ", b"Lesson retry ",
                                   b"Follow route ", b"Follow labels ", b"Follow retry ", b"Address actor ")))
    seen = set()
    questions = choices = retries = 0
    for line in log:
        if not line.startswith(starts):
            raise ValueError("Unexpected category reply outside an invitation")
        descriptor = int(line[len(starts):])
        if not 0 < descriptor < len(rows) or descriptor in seen:
            raise ValueError(f"Invalid invitation index for {name}")
        seen.add(descriptor)
        scene, primary, extra = rows[descriptor][:3]
        if scene >> 28 != 2 or primary >> 16 != 0xb003 or (extra and extra >> 16 != 0xb003):
            raise ValueError(f"Invalid invitation filters for {name} row {descriptor}")
        _, groups = table(script, header.constant_start, primary & 65535)
        _, terms = table(script, header.constant_start, groups[0] & 65535)
        if len(terms) % 3:
            raise ValueError(f"Truncated invitation filter for {name}")
        mask = 0
        for field, op, value in zip(terms[::3], terms[1::3], terms[2::3]):
            if field == 0x20000007 and op in (0x20000000, 0x20000008):
                mask = value & 0x0fffffff
                break
            if field == 0x20000009:
                mask = 15
                break
        if mask and not (mask & (mask-1)):
            tag = "Follow"
            intro, count, labels = fixed[fixed_family(mask, terms)]
        else:
            tag = "Lesson"
            if mask not in menus:
                raise ValueError(f"Unknown invitation category {mask} for {name}")
            intro, count, labels = menus[mask]
        questions += 1
        for pick in range(count):
            prefix = (f"{tag} route actor {actor} descriptor {descriptor} filter {primary & 65535} "
                      f"extra {extra & 65535} scene {scene & 0x0fffffff} mask {mask} "
                      f"intro {intro} count {count} pick {pick} editors ")
            if not next(log, b"").startswith(prefix.encode("ascii")):
                raise ValueError(f"Missing or misplaced {name} invitation reply {descriptor}/{pick}")
            choices += 1
            if pick < count-1:
                edits = 3 if tag == "Follow" and count == 8 and pick == 6 else 2
                retry = prefix.replace(" route ", " retry ") + f"{edits} "
                if not next(log, b"").startswith(retry.encode("ascii")):
                    raise ValueError(f"Missing replacement word for {name} row {descriptor}/{pick}")
                retries += 1
                if edits == 3:
                    for again in (0, 1):
                        for change, clear in ((0, 1), (1, 0), (1, 1)):
                            entry = (f"Address actor {actor} descriptor {descriptor} retry {again} "
                                     f"change {change} clear {clear} editors {2+again+change} "
                                     f"confirm {1+change-clear} answers ")
                            if not next(log, b"").startswith(entry.encode("ascii")):
                                raise ValueError(f"Missing address correction for {name} row {descriptor}")
        expected = f"{tag} labels actor {actor} descriptor {descriptor} count {count} sha256 {labels}"
        if next(log, b"") != expected.encode("ascii"):
            raise ValueError(f"Incorrect invitation choices for {name} row {descriptor}")
    if len(seen) != (77, 76, 77, 76, 77)[actor]:
        raise ValueError(f"Incomplete invitation roster for {name}")
    print(f"Lesson catalog actor {actor} offers {len(seen)} prompts {questions} replies {choices} "
          f"retries {retries}", flush=True)


def original_questions(data: Path, actor: int, *, include_roster=False):
    """Count each ASK once, in the resident's own fallback entry order."""
    import struct
    from ksc_format import parse_code
    from package_room_common_topic import project_list

    name, script = original_script(data, actor)
    roster = project_list(script, name)
    count = struct.unpack_from("<I", roster, 4)[0] & 0x3fff
    entries = [v & 0x0fffffff for v in struct.unpack_from(f"<{count}I", roster, 8)]
    if not count or len(set(entries)) != count:
        raise ValueError("Invalid fallback entry list")
    code = parse_code(script)
    starts = [i for i, row in enumerate(code) if row["opcode"] == 0x30] + [len(code)]
    groups = {code[i]["code_offset"]: (i, end) for i, end in zip(starts, starts[1:])}
    questions = {}
    for rank, entry in enumerate(entries):
        if entry not in groups:
            raise ValueError(f"No procedure for fallback entry {rank}")
        first, end = groups[entry]
        for op in code[first:end]:
            if op["opcode"] != 0x8b or script[op["offset"] + 1] != 0x21:
                continue
            pc = op["code_offset"] + 3
            length = script[op["offset"] + 2]
            if op["end"] != op["offset"] + 3 or pc in questions or not 1 <= length <= 31:
                raise ValueError(f"Bad question at fallback entry {rank}")
            questions[pc] = (rank, length)
    if include_roster:
        return questions, code, entries
    return questions, code


def original_stock_word(data, name):
    """The first of the 162 dictionary entries is the only one with bit 8."""
    from ksc_format import parse_dic

    with data.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        disc = BparArchive(Region(mapped), alignment=2048)
        package = BparArchive(disc.payload(disc.by_name("KS" + name + ".BPM")))
        dic = package.payload(package.by_name(name + ".DIC"))
        rows = parse_dic(dic.read(0, dic.size))
    if [n for n, row in enumerate(rows, 1) if row["words"][1]["raw_u32"] & 8] != [1]:
        raise ValueError(f"Unexpected marked stock words in {name}")
    return next(f["raw_hex"] for f in rows[0]["fields"] if f["name"] == "written").lower()


def check_lesson_callbacks(data, actor, code, entries, output):
    """Match both inputs to every writer of the lesson's response field."""
    import re
    from collections import Counter
    from package_room_activity_event import ACTORS, event_rows

    name, script = original_script(data, actor)
    slot = (0x2446, 0x249F, 0x2137, 0x2019, 0x20BB)[actor]
    operand = b"\x99" + slot.to_bytes(2, "little") + b"\x80\x0b\xf5"
    starts = {op["code_offset"] for op in code if op["opcode"] == 0x30}
    spelling = original_stock_word(data, name)
    stock = [line for line in output.splitlines() if line.startswith(b"Stock word ")]
    if stock != [f"Stock word actor {actor} row 1 bytes {spelling}".encode("ascii")]:
        raise ValueError(f"Incorrect species word in {name}")
    expected = Counter()
    owner = None
    for i, op in enumerate(code):
        if op["opcode"] == 0x30:
            owner = op["code_offset"]
        if op["opcode"] != 0x8a:
            continue
        pc = op["offset"]
        if script[pc - 6:pc] != operand:
            continue
        target = int.from_bytes(script[pc + 1:pc + 4], "little")
        if (owner is None or i < 3 or code[i - 3]["offset"] != pc - 6
                or script[pc + 4] != 0x51 or target not in starts):
            raise ValueError(f"Bad lesson response in {name} at {op['code_offset']:x}")
        for row in (0, 1, 600):
            expected[owner, op["code_offset"], target, row] += 1

    spec = next(spec for spec in ACTORS if spec[0] == name)
    calendar = [pc for _, choices in event_rows(script, name, *spec[2:]) for pc in choices]
    # Each callback starts by testing row zero, with or without a second
    # condition on field zero of the matched word. Stop at its first branch.
    lookup = {op["code_offset"]: i for i, op in enumerate(code)}
    marked = set()
    for target in {t for _, _, t, _ in expected}:
        start = lookup[target]
        end = next(op["offset"] for op in code[start+1:] if op["opcode"] in (0x11, 0x30, 0x31))
        guard = script[code[start]["offset"]:end]
        if guard.endswith(b"\x85\xf4\x80\x08\xd4\xc9"):
            marked.add(target)
        elif not guard.endswith(b"\x90\x00\x00\xb8"):
            raise ValueError(f"Unexpected species test at {target:x} in {name}")
    actual = Counter()
    for line in output.splitlines():
        if not line.startswith((b"Name callback", b"Lesson callback", b"Species prompt", b"Species writer")):
            continue
        match = re.match(rb"(Name callback|Lesson callback|Species prompt|Species writer) actor (\d+) rank (\d+) topic (\d+) "
                         rb"(?:store (\d+) )?target (\d+) row (\d+) ", line)
        if not match or int(match[2]) != actor:
            raise ValueError(f"Misplaced lesson callback in {name}")
        rank, topic, target, row = (int(match[k]) for k in (3, 4, 6, 7))
        source = entries if topic in entries else calendar
        if rank >= len(source) or source[rank] != topic:
            raise ValueError(f"Wrong conversation for name response in {name}")
        if (row == 1) != match[1].startswith(b"Species"):
            raise ValueError("Wrong species row")
        if row == 1:
            lines = re.search(rb" lines (\d+) editors ", line)
            if not lines or bool(int(lines[1])) != (target in marked):
                raise ValueError(f"Incorrect reaction to the species word at {target:x}")
        if match[1] in (b"Name callback", b"Species prompt") and match[5] is None:
            # The older profile-name traces have one writer per topic.
            sites = [at for owner, at, handler, r in expected if (owner, handler, r) == (topic, target, row)]
            if len(sites) != 1:
                raise ValueError("Ambiguous name response")
            site = sites[0]
        elif match[1] in (b"Lesson callback", b"Species writer") and match[5]:
            site = int(match[5])
        else:
            raise ValueError("Invalid name response trace")
        actual[topic, site, target, row] += 1
    if actual != expected:
        raise ValueError(f"Incorrect name response coverage in {name}: {actual - expected}, {expected - actual}")
    replies = sum(t in marked for _, _, t, row in actual if row == 1)
    print(f"Species verified actor {actor} inputs {len(actual)//3} responses {replies}")
    print(f"Lesson writers actor {actor} assignments {len(expected)//3} "
          f"targets {len({item[2] for item in expected})} inputs {len(actual)//3*2}")


def prompt_pairs(actor, profile, prompts, checks):
    """Bind the paired exits to the actual topics and consecutive lookups.

    An earlier visit can move the selected topic in the fallback list. Retain
    both ranks and the previous answer. The script can skip the first filter.
    """
    import hashlib
    import json
    from collections import Counter

    ranks = {pc: i for i, pc in enumerate(checks)}
    cases = {}
    evidence = {}
    for raw in prompts:
        who, live, topic, known, declined, previous, *sites = map(int, raw.split()[1:])
        if (who != actor or live < 0 or live >= len(checks) or topic not in ranks
                or known not in (0, 1, 2) or len(sites) != known + 1
                or declined not in (0, 1) or previous not in (0, 1, 2)):
            raise ValueError("Malformed word request")
        expected = checks[topic]
        pos = expected.index(sites[0])
        if expected[pos:pos + len(sites)] != sites:
            raise ValueError("Word requests come from different procedures or are out of order")
        case = (ranks[topic], live, known, previous, pos + known)
        if cases.get(case, 0) & (1 << declined):
            raise ValueError("Repeated word request outcome")
        cases[case] = cases.get(case, 0) | (1 << declined)
        for pc in sites:
            evidence[pc] = evidence.get(pc, 0) | (1 if pc == sites[-1] else 2)
    if any(v != 3 for v in cases.values()):
        raise ValueError("Missing refusal or editor cancellation")
    # Bind the original rank, active rank, number of earlier lookups, prior
    # choice and final filter index without exporting positions or game text.
    fingerprint = hashlib.sha256(json.dumps(sorted(cases), separators=(",", ":")).encode()).hexdigest()
    distribution = Counter(key[2] for key in cases)
    label = (f"word_requests actor={actor} profile={profile} pairs={len(cases)} "
             f"first={distribution[0]} second={distribution[1]} third={distribution[2]} "
             f"sites={len({(key[0], key[-1]) for key in cases})} sha256={fingerprint}")
    return evidence, label


# Second selection, third selection and backup after three declines.
# Usagi returns after a full pass. Inu has a partner name and cannot exhaust this test.
RETRIES = ((46, 47, 48), (46, 47, 48), (46, 47, 48), (46, 47), (46, 47, 48))


def check_selection_ends(actor, profile, by_pc, result, branches, edges, calls, frames):
    """Match the two outcome bits at each dispatcher site to this set of contacts."""
    base = (0x2660, 0x2661, 0x2676, 0x2676, 0x2676)[actor]
    backup = profile == 48
    retry = profile != 21
    for offset, op, expected in (
            (13, 0x11, 3 if backup else 1), (23, 0xf6, 1),
            (31, 0x23, 1), (33, 0x11, 2 if backup else 3 if retry else 1),
            (44, 0x31, int(not backup)), (45, 0x21, 2*retry),
            (57, 0x21, int(backup)), (68, 0x31, int(backup))):
        location = by_pc.get(base+offset)
        if location is None or location[1] != op:
            raise ValueError("Unexpected conversation dispatcher layout")
        pos = location[0]
        if op == 0x11:
            values, index = edges, branches[pos]
        elif op in (0x21, 0x23):
            values, index = frames, calls[pos]
        else:
            values, index = None, 0
        present = (result[pos//8] >> (pos % 8)) & 1
        actual = present if values is None else (values[index//4] >> (2*(index % 4))) & 3
        if actual != expected or bool(present) != bool(expected):
            raise ValueError("Missing or unexpected selection path")


def trace_masks(actor, code, traces, *, revisit=False, conditions=False, catalog=False, route=None,
                word_evidence=None, retry=None, check_returns=False, replacement=None):
    """Match the native dispatch PCs to decoded commands. Exclude switch data."""
    expected = (21,) if conditions else revisit_profiles(actor) if revisit else range(6)
    if replacement is not None:
        if (actor == 2 or conditions or catalog or word_evidence is not None or route is not None
                or retry is not None or check_returns or replacement not in (0, 1, 2, 3, 4, 5, 6)
                or revisit != (replacement == 6)):
            raise ValueError("Invalid vocabulary group for a replacement trace")
        expected = (49 + replacement,)
    if retry is not None:
        if (not conditions or revisit or catalog or word_evidence is not None or route is not None
                or retry not in RETRIES[actor]):
            raise ValueError("Invalid replacement conversation")
        expected = (retry,)
    if catalog:
        expected = (22, 23, 24, 62) + ((63,) if actor in (0, 2) else ())
    if route is not None:
        if revisit or catalog or conditions or not (25 <= route <= 45 or 56 <= route <= 61 or 64 <= route <= 69):
            raise ValueError("Invalid route program trace")
        # First visit, repeat visits and answers run in fresh processes.
        expected = (route,) * {44: 19, 45: 7, 61: 20, 64: 2, 65: 3}.get(route, 1)
    if len(traces) != len(expected):
        raise ValueError("Missing or repeated program trace")
    instructions = [r for r in code if r["opcode"] >= 0]
    by_pc = {r["code_offset"]: (i, r["opcode"]) for i, r in enumerate(instructions)}
    result = bytearray((len(instructions)+7)//8)
    # Keep one pair of bits per conditional in decoded command order. A bit
    # records an evaluated edge, even when both successors have the same PC.
    conditionals = [i for i, r in enumerate(instructions) if r["opcode"] in (0x11, 0x12)]
    branches = {site: n for n, site in enumerate(conditionals)}
    edges = bytearray((len(branches)+3)//4)
    calls = {site: n for n, site in enumerate(i for i, row in enumerate(instructions)
                                             if 0x20 <= row["opcode"] <= 0x23)}
    frames = bytearray((len(calls)+3)//4)
    switches = {}
    choices = 0
    for i, op in enumerate(instructions):
        if op["opcode"] == 0x13:
            width = op["switch_arms"]
            if not 1 <= width <= 64:
                raise ValueError("Invalid switch width")
            switches[i] = (choices, width)
            choices += width
    selected = 0
    for row, profile in zip(traces, expected, strict=True):
        prefix = f"room_trace {actor} {profile} ".encode()
        if not row.startswith(prefix) or len(row[len(prefix):]) % 8 or (route is not None and row == prefix):
            raise ValueError("Wrong program trace header or extent")
        previous = -1
        offset = len(prefix)
        while offset < len(row):
            item = row[offset:offset+8]
            offset += 8
            value = int(item, 16)
            outcome, pc, op = value >> 30, (value >> 8) & 0x3fffff, value & 255
            if pc <= previous or item != f"{value:08x}".encode() or pc not in by_pc or by_pc[pc][1] != op:
                raise ValueError(f"Unknown, repeated or mismatched command {pc} for actor {actor}")
            index, _ = by_pc[pc]
            if bool(outcome) != (index in branches or index in calls):
                raise ValueError(f"Missing or misplaced instruction outcome at {pc} for actor {actor}")
            if outcome:
                n, target = (branches[index], edges) if index in branches else (calls[index], frames)
                target[n // 4] |= outcome << (2 * (n % 4))
            if index in switches:
                first, width = switches[index]
                field = row[offset:offset+16]
                if len(field) != 16:
                    raise ValueError("Truncated switch mask")
                bits = int(field, 16)
                if field != f"{bits:016x}".encode() or not 0 < bits < (1 << width):
                    raise ValueError("Invalid switch mask for the original table")
                selected |= bits << first
                offset += 16
            result[index // 8] |= 1 << (index % 8)
            previous = pc
    if check_returns or retry is not None or replacement is not None:
        if replacement is None and (not conditions or catalog or revisit or route is not None):
            raise ValueError("Wrong selection trace owner")
        check_selection_ends(actor, expected[0], by_pc, result, branches, edges, calls, frames)
    if word_evidence:
        # The independent ordered cases must also occur in this exact
        # run's resident command trace, including the actual call frame.
        def outcome(values, n):
            return (values[n // 4] >> (2 * (n % 4))) & 3

        for pc, bits in word_evidence.items():
            pos, op = by_pc[pc]
            if (op != 0x11 or bits not in (1, 2, 3) or outcome(edges, branches[pos]) & bits != bits
                    or by_pc.get(pc-6) != (pos-2, 0x20) or by_pc.get(pc-1) != (pos-1, 0x89)
                    or not (outcome(frames, calls[pos-2]) & 1)
                    or not (result[(pos-1)//8] & (1 << ((pos-1)%8)))):
                raise ValueError("Missing word request call, read or branch in this trace")
    total = sum(v.bit_count() for v in result)
    if not total:
        raise ValueError("Empty program trace")
    label = f"route_commands actor={actor} profile={route}" if route is not None else (
        f"direct_commands actor={actor} reports={len(traces)}")
    if retry is not None:
        label = f"retry_commands actor={actor} profile={retry}"
    if replacement is not None:
        label = f"roster_commands actor={actor} profile={replacement}"
    outcomes = f" edges={edges.hex()}" if edges else ""
    if choices:
        outcomes += " switches=" + selected.to_bytes((choices+7)//8, "little").hex()
    if calls:
        outcomes += " calls=" + frames.hex()
    return f"{label} total={len(instructions)} seen={total} mask={result.hex()}{outcomes}"


def revisit_profiles(actor):
    shared = tuple(range(6, 13))
    personal = (13, 14, 15) if actor == 1 else ()
    lessons = (16, 17) if actor != 4 else ()
    early = {0: (20,), 1: (19,)}.get(actor, ())
    return early + shared + personal + lessons + ((18,) if actor == 0 else ())


def roster_traces(actor, code, traces, revisit):
    """Keep the original direct visits separate from a decline and its replacement."""
    order = revisit_profiles(actor) if revisit else range(6)
    requests = [] if actor == 2 else [p for p in order if p <= 6]
    if len(traces) != len(order) + len(requests):
        raise ValueError("Unexpected number of ordinary conversation traces")
    direct, replaced = [], []
    stream = iter(traces)
    for profile in order:
        direct.append(next(stream))
        if profile in requests:
            replaced.append(trace_masks(actor, code, [next(stream)], revisit=revisit, replacement=profile))
    return [trace_masks(actor, code, direct, revisit=revisit), *replaced]


def guard_decisions(code, reports):
    """Match both live entries to the two branches of Toro's flag-83 helper."""
    if len(reports) != 2:
        raise ValueError("Expected first and repeat dispatch")
    operations = {row["code_offset"]: row for row in code if row["opcode"] >= 0}
    for repeat, report in enumerate(reports):
        kind, step, *program = report.split()
        if kind != b"guard_path" or step != str(repeat).encode() or not program:
            raise ValueError("Wrong order of flag observations")
        path = []
        for value in program:
            word = int(value)
            pc, opcode = divmod(word, 256)
            if value != str(word).encode() or pc not in operations or operations[pc]["opcode"] != opcode:
                raise ValueError("Guard trace is not an original command")
            path.append(pc)

        def edge(at, target, *, taken=True):
            if path.count(at) != 1:
                raise ValueError(f"Missing or repeated conditional site {at}")
            index = path.index(at)
            row = operations[at]
            destination = (row["references"][0]["target"] if taken else
                           at + row["end"] - row["offset"])
            if index + 1 == len(path) or destination != target or path[index + 1] != target:
                raise ValueError(f"Incorrect branch outcome at {at}")
            return index

        # On the first visit execution falls through and writes the bit. On
        # the second visit it takes the already-seen response instead.
        entry = edge(0x1e58c, 0x138aa)
        first = edge(0x138b6, 0x186a)
        select = edge(0x138bc, 0x138d0 if repeat else 0x138c0, taken=bool(repeat))
        change = edge(0x138d0, 0x9bfe) if repeat else edge(0x138c7, 0x181a)
        second = edge(0x1e597, 0x186a)
        skip = edge(0x1e59d, 0x1e6bc)
        if not entry < first < select < change < second < skip:
            raise ValueError("Wrong order of flag checks")
        if (path.count(0x1850) != 1 - repeat or (0x138c7 in path) == bool(repeat)
                or (0x138d0 in path) != bool(repeat)
                or (not repeat and not change < path.index(0x1850) < second)):
            raise ValueError("Missing or repeated flag write")
        if any(0x1e5a1 <= pc < 0x1e6bc for pc in path) or path[-1] != 0x1e762:
            raise ValueError("Unexpected question after the flag check")


def report_guard(sites, code, reports):
    guard_decisions(code, reports)
    if sites.get(0x1e5e3) != (973, 2) or sites[0x1e765][0] != 973:
        raise ValueError("Wrong owner of the guarded question")
    return f"question_guard actor=0 ordinal={list(sites).index(0x1e5e3)+1} labels=2 entries=2 writes=1 skips=2"


def question_profiles(actor, questions, output, *, revisit=False):
    """Join choices by script PC. A retry or a timeout is never a direct answer."""
    reports = [line.split() for line in output.splitlines() if line.startswith("room_questions")]
    expected = revisit_profiles(actor) if revisit else range(6)
    count = len(expected)
    if len(reports) != count:
        raise ValueError(f"Expected exactly {count} answer lists")
    profiles, direct = {}, {}
    for index, parts in enumerate(reports):
        if (parts[:3] != ["room_questions", f"actor={actor}", f"profile={expected[index]}"]
                or (len(parts) < 4 and not revisit)):
            raise ValueError("Wrong question report header")
        previous = -1
        for item in parts[3:]:
            fields = item.split(",")
            if len(fields) != 3 or not all(v.isascii() and v.isdecimal() and str(int(v)) == v for v in fields):
                raise ValueError("Invalid question report")
            pc, length, mask = map(int, fields)
            if not (pc > previous and pc in questions and length == questions[pc][1] and 0 <= mask < 1 << length):
                raise ValueError(f"Wrong question or label count at {pc}")
            profiles[pc] = profiles.get(pc, 0) | 1 << (expected[index] - (6 if revisit else 0))
            direct[pc] = direct.get(pc, 0) | mask
            previous = pc
    return [(rank, n, profiles.get(pc, 0), direct.get(pc, 0).bit_count()) for pc, (rank, n) in questions.items()]


def report_questions(actor, rows, *, revisit=False):
    """Emit observed profile flags per ordinal, without dialogue text or script offsets."""
    if revisit:
        # Store label counts too, including unseen questions. The two suites
        # can then be joined by ordinal without publishing script locations.
        if any(not 1 <= n <= 31 or not 0 <= f < 1 << 18 for _, n, f, _ in rows):
            raise ValueError("Question exceeds the revisit format")
        masks = b"".join((flags | n << 18 | (0x800000 if d == n else 0)).to_bytes(3, "little")
                         for _, n, flags, d in rows)
    else:
        masks = bytes(flags | (64 if direct == n else 0) for _, n, flags, direct in rows)
    sites = sum(bool(f) for _, _, f, _ in rows)
    labels = sum(n for _, n, _, _ in rows)
    seen = sum(n for _, n, flags, _ in rows if flags)
    direct = sum(answers for _, _, _, answers in rows)
    full = sum(d == n for _, n, _, d in rows)
    title = "revisit_map" if revisit else "question_map"
    return (f"{title} actor={actor} sites={sites}/{len(rows)} answers={seen}/{labels} "
            f"direct_sites={full} direct_answers={direct} flags={masks.hex()}")


def check(game: Path, executable: Path, inventory: bool, title=False, fallback_all=False, answers=None, quiz=None,
          catalog=None, invitation=None, sleep=None, categories=None, readings=None, rumors=None,
          outing_gifts=False, home_offers=None, actor_gifts=None, earned_trips=None, trip_series=None,
          familiar_trips=None, meetings=None, guest_topics=None, travel_periods=None, capacity=None, vm_branches=None,
          vm_situations=None, roster_sweep=None, roster_history=False, roster_revisit=None, conditions=False,
          questions=False):
    data = game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP"
    assets = game / "assets/game"
    with TemporaryDirectory(prefix="dokodemo-xft-") as temporary:
        font = Path(temporary) / "FONT.XFT"
        with data.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
            disc = BparArchive(Region(mapped), alignment=2048)
            package = BparArchive(disc.payload(disc.by_name("DATA.BPM")))
            resource = package.payload(package.by_name("FONT/FONT.XFT"))
            font.write_bytes(resource.read(0, resource.size))
        args = [assets, font, temporary] if inventory else [assets / ("title" if title else "post-profile"), font]
        if conditions:
            args.append("--topic-conditions")
        if fallback_all:
            args.append("--fallback-all")
        if outing_gifts:
            args.append("--outing-gifts")
        if answers is not None:
            args.extend(["--fallback-answers", str(answers)])
        if quiz:
            args.extend(["--quiz-answers", quiz])
        if roster_revisit is not None:
            args.extend(["--roster-revisit", str(roster_revisit)])
        if roster_history:
            args.append("--roster-history")
        if roster_sweep is not None:
            args.extend(["--roster-sweep", roster_sweep])
        if vm_situations is not None:
            args.extend(["--vm-situations", str(vm_situations)])
        if vm_branches is not None:
            args.extend(["--vm-branches", str(vm_branches)])
        if catalog is not None:
            args.extend(["--catalog", str(catalog)])
        if invitation is not None:
            args.extend(["--invitation", str(invitation)])
        if sleep is not None:
            args.extend(["--sleep", str(sleep)])
        if categories is not None:
            args.extend(["--categories", str(categories)])
        if capacity is not None:
            args.extend(["--capacity", str(capacity)])
        if readings is not None:
            args.extend(["--readings", str(readings)])
        if rumors is not None:
            args.extend(["--rumors", str(rumors)])
        if actor_gifts is not None:
            args.extend(["--actor-gifts", str(actor_gifts)])
        if home_offers is not None:
            args.extend(["--home-offers", str(home_offers)])
        if earned_trips is not None:
            args.extend(["--earned-trips", str(earned_trips)])
        if trip_series is not None:
            args.extend(["--trip-series", str(trip_series)])
        if familiar_trips is not None:
            args.extend(["--familiar-trips", str(familiar_trips)])
        if meetings is not None:
            args.extend(["--meetings", str(meetings)])
        if guest_topics is not None:
            args.extend(["--guest-topics", str(guest_topics)])
        if travel_periods is not None:
            args.extend(["--travel-periods", str(travel_periods)])
        flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        result = subprocess.run([executable, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                creationflags=flags)
        traces, returns, guard, prompts, labels = [], [], [], [], []
        for line in result.stdout.splitlines(keepends=True):
            if line.startswith(b"Learned label actor "):
                labels.append(line.rstrip(b"\r\n"))
            elif line.startswith(b"room_prompt "):
                prompts.append(line.rstrip(b"\r\n"))
            elif line.startswith(b"guard_path "):
                guard.append(line.rstrip(b"\r\n"))
            elif line.startswith(b"room_schedule "):
                if catalog is None:
                    raise ValueError("Calendar trace outside a catalog test")
            elif line.startswith(b"room_callbacks "):
                returns.append(line.rstrip(b"\r\n"))
            elif line.startswith(b"room_trace "):
                traces.append(line.rstrip(b"\r\n"))
            else:
                sys.stdout.buffer.write(line)
        sys.stdout.buffer.flush()
        result.check_returncode()
        if categories is not None:
            _, script = original_script(data, categories)
            print(check_lesson_labels(script, categories, labels))
        elif labels:
            raise ValueError("Unexpected repeated word messages")
        if prompts and categories is None and invitation != 2:
            raise ValueError("Word request in an unrelated room test")
        if catalog is not None:
            measured_catalog(data, catalog, traces, returns, result.stdout)
        elif returns:
            raise ValueError("Unrequested callback traces")
        if len(args) == 2 and not title:
            check_opening_gifts(data, result.stdout)
            # The partners in each exchange own different scripts. Assign
            # by the runner's pair order, then check each raw owner and role
            # against that actor's decoded program before printing its mask.
            pairs = [((host + 1) % 5, host) for host in range(5)]
            order = [(owner, 69) for owner in range(5)]
            order += [(owner, role) for peer, host in pairs for owner, role in ((peer, 56), (host, 57))]
            order += [(owner, role) for peer, host in pairs for owner, role in ((host, 66), (peer, 67))]
            order += [(owner, role) for peer, host in pairs
                      for owner, role in ((host, 37), (peer, 58), (host, 59))]
            # The opening gift follows all five exchanges. Each resident
            # owns one trace covering all five draws with and without a letter.
            order += [(owner, 60) for owner in range(5)]
            order += [(owner, 68) for owner in range(5)]
            by_role = dict(zip(order, traces, strict=True))
            partner_log = [s for s in result.stdout.splitlines()
                           if s.startswith((b"Partner path ", b"Partner replies "))]
            required_paths = []
            required_subtypes = []
            required_presets = []
            for actor in range(5):
                _, code = original_questions(data, actor)
                name, script = original_script(data, actor)
                required_paths.extend(partner_paths(actor, partner_prompts(name, script, code)))
                selector, menus = outing_prompts(name, script, code)
                required_subtypes.extend(subtype_expectations(actor, selector, menus))
                required_presets.extend(directed_question_reports(actor, name, script))
                for role in (37, 56, 57, 58, 59, 60, 66, 67, 68, 69):
                    print(trace_masks(actor, code, [by_role[actor, role]], route=role))
            subtype_log = [s for s in result.stdout.splitlines()
                           if s.startswith((b"Subtype ", b"Lesson dispatch "))]
            preset_log = [s for s in result.stdout.splitlines() if s.startswith(b"Directed pair ")]
            if preset_log != required_presets:
                raise ValueError("Directed question preset or restored wording differs from the script")
            if subtype_log != required_subtypes:
                raise ValueError("Lesson selector, labels, dictionary fields or return differ from the script")
            if partner_log != required_paths:
                raise ValueError("Partner topic rank, question position or answer order differs from the script")
        if conditions:
            if len(traces) != sum(1+len(batch) for batch in RETRIES):
                raise ValueError("Incomplete topic condition traces")
            stream = iter(traces)
            for actor, retries in enumerate(RETRIES):
                _, code = original_questions(data, actor)
                print(trace_masks(actor, code, [next(stream)], conditions=True, check_returns=True))
                for profile in retries:
                    print(trace_masks(actor, code, [next(stream)], conditions=True, retry=profile))
        if answers is not None:
            _, code = original_questions(data, answers)
            print(trace_masks(answers, code, traces, route=40))
        if meetings is not None:
            _, code = original_questions(data, meetings)
            # Both cases check the complete component. Attribute only the
            # matching part to each of the two independent room scenarios.
            masks = [trace_masks(meetings, code, [line], route=profile)
                     for line, profile in zip(traces, (42, 43), strict=True)]
            print(masks[int(questions)], flush=True)
        if outing_gifts or actor_gifts is not None:
            actor = 0 if outing_gifts else actor_gifts
            _, code = original_questions(data, actor)
            print(trace_masks(actor, code, traces, route=41), flush=True)
        # The order after catalog_resident follows roster_sweep::Profile.
        routes = (guest_topics, earned_trips, trip_series, familiar_trips, travel_periods, invitation,
                  sleep, categories, readings, capacity, home_offers, rumors)
        for profile, actor in enumerate(routes, 25):
            if actor is not None:
                _, code, entries = original_questions(data, actor, include_roster=True)
                evidence = None
                if profile == 28:
                    check_outing_lessons(data, actor, code, result.stdout)
                if profile == 32:
                    check_lesson_callbacks(data, actor, code, entries, result.stdout)
                if profile == 32 or (actor, profile) == (2, 30):
                    from room_game_inventory import word_checks
                    checks = word_checks(code, actor, entries)
                    evidence, label = prompt_pairs(actor, profile, prompts, checks)
                    print(label)
                # Some callers continue with a child writing to the same output stream.
                print(trace_masks(actor, code, traces, route=profile, word_evidence=evidence), flush=True)
        revisit = roster_revisit is not None
        if revisit or (roster_sweep is not None and ":" not in roster_sweep):
            actor = roster_revisit if revisit else int(roster_sweep)
            if not 0 <= actor < 5:
                raise ValueError("Unexpected companion")
            sites, code = original_questions(data, actor)
            if revisit and actor == 0:
                print(report_guard(sites, code, guard))
            elif guard:
                raise ValueError("Guard observed on the wrong resident")
            for mask in roster_traces(actor, code, traces, revisit):
                print(mask)
            rows = question_profiles(actor, sites, result.stdout.decode("utf-8", errors="replace"), revisit=revisit)
            print(report_questions(actor, rows, revisit=revisit))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--inventory", action="store_true")
    parser.add_argument("--title", action="store_true")
    roster = parser.add_mutually_exclusive_group()
    roster.add_argument("--vm-situations", type=int, choices=(1, 4))
    roster.add_argument("--vm-branches", type=int, choices=range(5))
    roster.add_argument("--roster-revisit", type=int, choices=range(5))
    roster.add_argument("--roster-history", action="store_true")
    roster.add_argument("--topic-conditions", action="store_true")
    roster.add_argument("--roster-sweep", metavar="ACTOR[:RANK]")
    roster.add_argument("--fallback-all", action="store_true")
    roster.add_argument("--outing-gifts", action="store_true")
    roster.add_argument("--fallback-answers", type=int, choices=range(5))
    roster.add_argument("--quiz-answers", choices=("zero", "seeded"))
    roster.add_argument("--catalog", type=int, choices=range(5))
    roster.add_argument("--invitation", type=int, choices=range(5))
    roster.add_argument("--sleep", type=int, choices=range(5))
    roster.add_argument("--categories", type=int, choices=range(5))
    roster.add_argument("--capacity", type=int, choices=range(5))
    roster.add_argument("--readings", type=int, choices=range(5))
    roster.add_argument("--rumors", type=int, choices=range(5))
    roster.add_argument("--actor-gifts", type=int, choices=range(1,5))
    roster.add_argument("--home-offers", type=int, choices=range(5))
    roster.add_argument("--earned-trips", type=int, choices=range(5))
    roster.add_argument("--trip-series", type=int, choices=range(5))
    roster.add_argument("--familiar-trips", type=int, choices=range(5))
    roster.add_argument("--meetings", type=int, choices=range(5))
    roster.add_argument("--guest-topics", type=int, choices=range(5))
    roster.add_argument("--travel-periods", type=int, choices=range(5))
    args = parser.parse_args()
    check(args.game.resolve(), args.executable.resolve(), args.inventory, args.title, args.fallback_all,
          args.fallback_answers, args.quiz_answers, args.catalog, args.invitation, args.sleep, args.categories,
          args.readings, args.rumors, args.outing_gifts, args.home_offers, args.actor_gifts,
          args.earned_trips, args.trip_series, args.familiar_trips, args.meetings, args.guest_topics,
          args.travel_periods, args.capacity, args.vm_branches, args.vm_situations, args.roster_sweep, args.roster_history,
          args.roster_revisit, args.topic_conditions)
