"""Static call sites in one complete actor KSC. No reachability or handler claims."""
from collections import Counter
from hashlib import sha256
import json

if __package__:
    from .ksc_format import validate
else:
    from ksc_format import validate


# Known straight-line argument forms in the five retail actor scripts.
# A value produced by any other expression stays unresolved.
_ARGUMENT = {0x80, 0x84, 0x85, 0x86, 0x87, 0x90, 0x91, 0x95}


# Each resident uses a different word lookup helper. Its return value
# decides whether this ordinary topic continues or asks for a lesson.
WORD_STATUS = (0x9408, 0x9453, 0x9450, 0x93f2, 0x937b)


def word_checks(rows, actor, entries):
    """Return original topic checks in roster order, including empty groups."""
    if type(actor) is not int or not 0 <= actor < len(WORD_STATUS):
        raise ValueError("Invalid resident number")
    checks = {pc: [] for pc in entries}
    if not checks or len(checks) != len(entries):
        raise ValueError("Empty or repeated ordinary entry")
    seen = set()
    topic = None
    for i, row in enumerate(rows):
        if row["opcode"] == 0x30:
            topic = row["code_offset"]
            if topic in checks:
                seen.add(topic)
        if topic not in checks or row["opcode"] not in (0x20, 0x21):
            continue
        if not any(r["kind"] == "code" and r["target"] == WORD_STATUS[actor] for r in row["references"]):
            continue
        pc = row["code_offset"]
        if (row["opcode"] != 0x20 or i + 2 >= len(rows)
                or rows[i+1]["opcode"] != 0x89 or rows[i+1]["code_offset"] != pc + 5
                or rows[i+2]["opcode"] != 0x11 or rows[i+2]["code_offset"] != pc + 6):
            raise ValueError("Unexpected word lookup continuation")
        checks[topic].append(pc + 6)
    if len(seen) != len(entries):
        raise ValueError("Ordinary entry missing in script")
    return checks


def _literal_service(tail):
    if not tail:
        return None
    if tail[-1][0] in _ARGUMENT:
        width = 2
    elif len(tail) >= 3 and tail[-1][0] == 0xB8 and tail[-2][0] == 0x90:
        width = 3  # transformed local
    elif (len(tail) >= 4 and tail[-1][0] == 0xF4 and tail[-2][0] == 0x80
          and tail[-3][0] in (0x90, 0x95)):
        width = 4  # indexed local or global
    else:
        return None
    if len(tail) < width:
        return None
    op, value = tail[-width]
    if op == 0x85:
        return 0
    return value if op == 0x80 and value < 128 else None


def _scan(data):
    header, rows, refs = validate(data)
    entries = {header.entrypoint}
    entries.update(ref["target"] for ref in refs if ref["kind"].startswith("code"))
    opcodes, builtins = Counter(), Counter()
    sites, tail = [], []
    for row in rows:
        pc, op = row["code_offset"], row["opcode"]
        if pc in entries:
            tail.clear()  # No inference across a possible control-flow join.
        if op == -1:
            tail.clear()  # Switch metadata is not an instruction.
            continue
        opcodes[op] += 1
        arg = row["offset"] + 1
        if op == 0x8B:
            builtin, argc = data[arg:arg + 2]
            builtins[builtin] += 1
            if builtin == 0xF0:
                sites.append((pc, argc, _literal_service(tail) if argc == 2 else None))
        if op in _ARGUMENT or op in (0xB8, 0xF4):
            tail.append((op, data[arg] if op == 0x80 else None))
            if len(tail) > 4:
                tail.pop(0)
        else:
            tail.clear()
    return header.code_size, len(rows), opcodes, builtins, sites


def game_bindings(data: bytes) -> dict[int, int | None]:
    """Map each F0 built-in's code-relative PC to its literal service or None."""
    return {pc: service for pc, _, service in _scan(data)[-1]}


def inventory(data: bytes) -> dict:
    """Summarize one actor. Unresolved counts only calls with the expected arity."""
    size, rows, opcodes, builtins, sites = _scan(data)
    instructions = sum(opcodes.values())
    arity = Counter(argc for _, argc, _ in sites)
    services = Counter(service for _, _, service in sites if service is not None)
    # Canonical compact JSON of sorted [PC, argument count, service or null] rows.
    bindings = json.dumps(sorted(sites), separators=(",", ":")).encode("ascii")
    return {
        "sha256": sha256(data).hexdigest(),
        "code_size": size,
        "instructions": instructions,
        "switch_cases": rows - instructions,
        "opcodes": {f"0x{k:02X}": n for k, n in sorted(opcodes.items())},
        "builtins": {f"0x{k:02X}": n for k, n in sorted(builtins.items())},
        "game_calls": len(sites),
        "game_arity": {str(k): n for k, n in sorted(arity.items())},
        "game_services": {str(k): n for k, n in sorted(services.items())},
        "game_unresolved": arity[2] - sum(services.values()),
        "game_other_arity": len(sites) - arity[2],
        "game_bindings_sha256": sha256(bindings).hexdigest(),
    }
