"""Project the category and follow-up questions for free word lessons."""
from bisect import bisect_left

from iso_reader import require
from ksc_format import parse_code, parse_header


# Each actor has its own category selector, subtype dispatcher, personal
# details dialogue, display-name reader, keyboard, menu labels and follow-up.
_CATEGORIES = {
    "NEKO":  (0x77f8, 0x7b32, 0x49de, 0x497a, 0x4929, 0x3cb7, 0x8161),
    "ROBO":  (0x7845, 0x7b7d, 0x49e0, 0x497c, 0x492b, 0x3ca1, 0x81ac),
    "USAGI": (0x7845, 0x7b7d, 0x4a2b, 0x49c7, 0x4976, 0x3cdc, 0x81ac),
    "INU":   (0x77d6, 0x7b14, 0x493c, 0x48d8, 0x4887, 0x3cd0, 0x814b),
    "KAERU": (0x7763, 0x7a9f, 0x48fe, 0x489a, 0x4849, 0x3ba6, 0x80d4),
}


def prompted_lesson_entries(species, instructions, data):
    code = data[28:parse_header(data).pool_start]
    # A prompted lesson can supply a mask covering several subtypes. Its
    # dispatch is distinct from the 19-choice free lesson.
    subtypes = {"NEKO": 0x7e75, "ROBO": 0x7ec0, "USAGI": 0x7ec0, "INU": 0x7e5f, "KAERU": 0x7de8}[species]
    caller = subtypes+0x1db
    require(code[caller:caller+5] == b"\x20\x02"+subtypes.to_bytes(3, "little"),
            "Invalid prompted lesson selector for " + species)
    targets = {op["references"][0]["target"] for op in instructions
               if subtypes < op["code_offset"] < subtypes+0xb3 and op["opcode"] in (0x20, 0x21)}
    require(len(targets) == 9, "Unexpected prompted subtype count")
    return targets | {subtypes}


def category_entries(species, rows, script):
    """Include the actor's complete category call graph, including redo paths."""
    root, subtype, person, display, keyboard, menu, follow = _CATEGORIES[species]
    starts = [i for i, row in enumerate(rows) if row["opcode"] == 0x30]
    bounds = {rows[i]["code_offset"]: (i, end) for i, end in zip(starts, starts[1:])}
    pending = [root, subtype, person, follow]
    result = set()
    while pending:
        pc = pending.pop()
        # Text input and the display name have native owners. The shared
        # begin/end helpers already belong to each actor's room module.
        if pc in result or pc in (display, keyboard, 0x46, 0x4e):
            continue
        require(pc in bounds and 0x3800 <= pc < 0x9000, f"{species} unknown lesson call {pc:x}")
        i, end = bounds[pc]
        require(rows[end-1]["opcode"] == 0x31, "Incomplete category procedure")
        result.add(pc)
        for row in rows[i:end]:
            if row["opcode"] in (0x20, 0x21):
                target, = row["references"]
                require(target["kind"] == "code", "Invalid category target")
                pending.append(target["target"])
    require(len(result) == 61 and menu in result, f"{species} category graph changed")
    first, end = bounds[menu]
    require(end > first+20 and all(r["opcode"] == 0x88 for r in rows[first+1:first+20])
            and script[rows[first+20]["offset"]:rows[first+20]["end"]] == b"\x8b\x21\x13",
            f"{species} expected a 19-item category menu")
    return result


def guest_lesson_credit(species, script):
    """Follow field 16 on an existing word that a visitor taught."""
    code = script[28:parse_header(script).pool_start]
    lesson = {"NEKO": 0x8dba, "ROBO": 0x8e05, "USAGI": 0x8e05, "INU": 0x8da4, "KAERU": 0x8d2d}[species]
    display = _CATEGORIES[species][3]

    def call(pc):
        target = int.from_bytes(code[pc+2:pc+5], "little")
        require(code[pc:pc+2] == b"\x20\x01" and code[target:target+1] == b"\x30",
                f"{species} expected a one-argument teacher call")
        return target

    owner = call(lesson + (0x66 if species == "USAGI" else 0x69))
    require(code[owner+9:owner+15] == bytes.fromhex("85f48040d4b8")
            and code[owner+0x20:owner+0x24] == bytes.fromhex("8010f451")
            and call(owner+0x32) == display
            and code[owner+0x39:owner+0x3f] == bytes.fromhex("803c44900100"),
            f"{species} unexpected visitor word or teacher lookup")
    reply = call(owner+0x3f)
    speaker = int.from_bytes(code[reply+7:reply+10], "little")
    require(code[reply:reply+5] == bytes.fromhex("3002900000")
            and code[reply+5:reply+7] == b"\xb3\x11"
            and code[reply+0x15] == 0x8e
            and code[speaker:speaker+7] == bytes.fromhex("8029848b220248"),
            f"{species} missing teacher fallback or reply")
    return {owner, reply}


def location_lesson_entries(species, rows, script):
    """Follow the location question, both replies and the shared category labels."""
    location, call, question = {
        "NEKO":  (0x243f, 0x8ee8, 0x81a0),
        "ROBO":  (0x2498, 0x8f33, 0x81eb),
        "USAGI": (0x2130, 0x8f30, 0x81eb),
        "INU":   (0x2012, 0x8ed2, 0x818a),
        "KAERU": (0x20b4, 0x8e5b, 0x8113),
    }[species]
    code = script[28:parse_header(script).pool_start]
    require(code[call-6:call+5] == b"\x99" + location.to_bytes(2, "little") +
            b"\x80\x02\xf4\x20\x02" + question.to_bytes(3, "little"),
            f"{species} expected a location word and a two-argument question")
    starts = [i for i, row in enumerate(rows) if row["opcode"] == 0x30]
    blocks = {rows[i]["code_offset"]: (i, end) for i, end in zip(starts, starts[1:])}
    display = _CATEGORIES[species][3]
    pending, result = [question], set()
    while pending:
        pc = pending.pop()
        if pc in result or pc in (display, 0x12e7):
            continue
        begin, end = blocks[pc]
        result.add(pc)
        require(rows[end-1]["opcode"] == 0x31, "Incomplete location lesson procedure")
        for row in rows[begin:end]:
            if row["opcode"] in (0x20, 0x21):
                target, = row["references"]
                require(target["kind"] == "code", "Invalid location lesson call")
                pending.append(target["target"])
    require(len(result) == 19 and 0xbfe in result and
            code[question+0x54:question+0x57] == b"\x8b\x21\x02" and
            code[question+0x65:question+0x6a] == b"\x20\x02\xe7\x12\x00",
            f"{species} unexpected question or word group assignment")
    return result


def category_predicates(species, script, rows):
    """BI63 tests a single row against a flat list of field comparisons."""
    entries = category_entries(species, rows, script)
    # The prompted place lesson has a second pair of tests on fields 8 and 7.
    # Either subtype can reuse the existing word without a new classification.
    entries.update(prompted_lesson_entries(species, rows, script))
    predicates = set()
    selected = False
    for i, op in enumerate(rows):
        if op["opcode"] == 0x30:
            selected = op["code_offset"] in entries
        if not selected or op["opcode"] != 0x8b or script[op["offset"]+1:op["end"]] != b"\x63\x02":
            continue
        previous = rows[i-1]
        require(previous["opcode"] == 0x99, f"{species} missing category condition")
        predicates.add(int.from_bytes(script[previous["offset"]+1:previous["end"]], "little"))
    require(len(predicates) == 12, f"{species} unexpected BI63 category conditions")
    return predicates


# Additional NEKO entry, reaction and registration helpers.
_QUESTIONS = (0x46, 0x4e, 0x3e19, 0x7237, 0x733a, 0x746b, 0x8108)
_REACTIONS = (
    0x0BFE, 0x0281, 0x03D6, 0x0420, 0x0B40,  # category names used by 3FAD
    0x8CC7, 0x8D7B, 0x8BFD, 0x4818, 0x4860, 0x48A4,
    0x48DB, 0x4902, 0x41A2, 0x8BB0, 0x204C, 0x454F, 0x468C,
)


def project_teaching_category(data, rows=None):
    header = parse_header(data)
    code = data[28:header.pool_start]
    if rows is None:
        rows = parse_code(data)
    addresses = [row["code_offset"] for row in rows]
    entries = [row["code_offset"] for row in rows if row["opcode"] == 0x30]
    # 3CB7 pushes all 19 original pool strings before the list GUI. 77F8
    # tests the redo selection before switching on the category, while
    # 7B32's robot arm sets bit 1 of field 8 and returns the word row.
    require(code[0x3D05:0x3D08] == bytes.fromhex("8b2113") and
            code[0x7835:0x783B] == bytes.fromhex("9001008013c0") and
            code[0x7B86:0x7B98] == bytes.fromhex("95d23d900000f48008f58002679000007031"),
            "Unexpected teaching category ASK or robot subcategory")
    blocks, strings = {}, {}
    entries_needed = category_entries('NEKO', rows, data) | set(_QUESTIONS + _REACTIONS)
    entries_needed.update(prompted_lesson_entries("NEKO", rows, data))
    entries_needed.update(guest_lesson_credit("NEKO", data))
    for start in sorted(entries_needed | location_lesson_entries('NEKO', rows, data)):
        i = bisect_left(entries, start)
        require(i + 1 < len(entries) and entries[i] == start, "Missing NEKO teaching function")
        end = entries[i + 1]
        blocks[start] = code[start:end]
        for row in rows[bisect_left(addresses, start):bisect_left(addresses, end)]:
            for ref in row["references"]:
                if ref["kind"] in ("pool", "pool_tagged28"):
                    at = ref["target"]
                    begin = header.pool_start + at
                    strings[at] = data[begin:data.index(0, begin, header.pool_end)]
    return blocks, strings
