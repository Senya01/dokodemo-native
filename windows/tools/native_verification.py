"""Bind the feature and Windows requirement inventories to one Release run."""
from __future__ import annotations

from collections import Counter
from graphlib import TopologicalSorter
import hashlib
import json
from pathlib import Path
import re

from native_code_inventory import compilation_groups

ROOT = Path(__file__).resolve().parents[1]
# These report readers do not build, package, launch or test the game.
REPORT_TOOLS = {
    "native_verification.py", "record_native_run.py", "test_native_verification.py",
    "render_native_coverage.py", "render_native_status_images.py",
}
TEST_ID = re.compile(r"[a-z0-9][a-z0-9_-]*")
SHA256 = re.compile(r"[0-9a-f]{64}")
REVISION = re.compile(r"[0-9a-f]{40}")
MEDIA_INPUTS = ("media", "tables", "effects", "departed", "meeting", "outing", "recovery")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(value):
    canonical = json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False)
    return hashlib.sha256(canonical.encode()).hexdigest()


def file_hash(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()


def load_json(path):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            require(key not in result, f"Duplicate key {key} in {path.name}")
            result[key] = value
        return result

    return json.loads(path.read_bytes(), object_pairs_hook=unique)


def source_stamp(root):
    """Fingerprint tracked kinds of inputs, including future files, but no user data."""
    paths = [root / "CMakeLists.txt"]
    for folder in ("src", "scripts", "tools"):
        for path in (root / folder).rglob("*"):
            if not path.is_file() or "__pycache__" in path.parts:
                continue
            if folder == "tools":
                if path.name in REPORT_TOOLS or path.suffix not in (".cpp", ".inc", ".h", ".hpp", ".py"):
                    continue
            paths.append(path)
    entries = {p.relative_to(root).as_posix(): hashlib.sha256(
        p.read_bytes().replace(b"\r\n", b"\n")).hexdigest() for p in paths}
    return {"files": len(entries), "sha256": digest(entries)}


def parts(plan):
    return [p for module in plan["modules"] for p in module["parts"]]


def plan_tests(plan):
    return set(plan["prerequisites"]).union(*(p.get("tests", []) for p in parts(plan)))


def plan_stamp(plan, features):
    return digest({"plan": plan, "features": features})


def check_plan(root, plan, features):
    require(plan["schema"] == 2, "Unsupported acceptance plan")
    units = {item["source"] for g in compilation_groups(root) for item in g["items"]}
    tiles = [f for group in features["groups"] for f in group["items"]]
    ids = {f["id"] for f in tiles}
    require(ids and len(ids) == len(tiles), "Empty or duplicate feature ID")
    for f in tiles:
        files = f["sources"]
        require(files and len(files) == len(set(files)) and set(files) <= units, f"Invalid native sources for {f['id']}")
    mapped = {src for f in tiles for src in f["sources"]}
    require(units == mapped, f"Unmapped game sources: {sorted(units - mapped)}")
    checks = parts(plan)
    require(checks and len(checks) == len({p["id"] for p in checks}), "Empty or duplicate requirement ID")
    require(plan["prerequisites"] == ["native-map-targets"], "The game target comparison is required")
    by_id = {p["id"]: p for p in checks}
    requirements = TopologicalSorter()
    linked = set()
    for p in checks:
        key, tests = p["id"], p.get("tests", [])
        require(TEST_ID.fullmatch(key) and p["expect"].strip() and p["title"].strip(), f"Invalid requirement {key}")
        require(bool(tests) != bool(p.get("gap", "").strip()), f"{key} needs either tests or an open gap")
        require(isinstance(tests, list) and len(tests) == len(set(tests)), f"Invalid tests for {key}")
        require(p["tiles"] and set(p["tiles"]) <= ids, f"Unknown feature for {key}")
        needs = p.get("requires", [])
        require(isinstance(needs, list) and all(isinstance(dep, str) and dep in by_id for dep in needs)
                and len(set(needs)) == len(needs), f"Invalid prerequisites for {key}")
        requirements.add(key, *needs)
        if tests:
            linked.update(p["tiles"])
    require(ids == linked, f"Features without an active check: {sorted(ids - linked)}")
    require(all(TEST_ID.fullmatch(t) for t in plan_tests(plan)), "Invalid CTest name")
    # The display order is independent of evaluation order. static_order
    # raises CycleError (a ValueError) even when no run is available.
    return [by_id[key] for key in requirements.static_order()]


def requirement_states(ordered, tests, verified_targets):
    states = {}
    for part in ordered:
        if part.get("gap"):
            state = "blocked"
        elif not verified_targets:
            state = "unverified"
        else:
            outcomes = {tests[name] for name in part["tests"]}
            outcomes.update(states[key] for key in part.get("requires", []))
            if outcomes == {"passed"}:
                state = "passed"
            elif "failed" in outcomes:
                state = "failed"
            else:
                state = "blocked" if "blocked" in outcomes else "unverified"
        states[part["id"]] = state
    return states


def valid_stamp(stamp):
    return set(stamp) == {"files", "sha256"} and isinstance(stamp["files"], int) and stamp["files"] > 0 and \
        SHA256.fullmatch(stamp["sha256"])


# All five traces below belong to game-room-talk-state. The two sides
# of an exchange have distinct scripts, even when they take the same action.
PARTNER_PROGRAMS = {
    37: "partner",
    56: "form_sender",
    57: "form_recipient",
    58: "deferred_sender",
    59: "deferred_recipient",
}
ROOM_PROGRAMS = {**PARTNER_PROGRAMS, 60: "arrival_gift",
                 66: "gift_first", 67: "gift_second", 68: "attention", 69: "directed"}

# Profile numbers follow roster_sweep::Profile after the three calendar runs.
# Each group occupies one bit in the per-procedure command map.
ROUTE_PROFILES = (
    (("guest-topics", 25), ("friends-menu", 42), ("first-questions", 43),
     ("visitors", 44), ("guest-lessons", 45),
     ("visitor-phone", 64), ("visitor-phone-revise", 65)),
    (("earned-trips", 26), ("trip-series", 27), ("familiar-trips", 28),
     ("travel-periods", 29), ("home-offers", 35), ("outing-gifts", 41)),
    (("lesson-categories", 32), ("reading-confirmation", 33), ("vocabulary-capacity", 34)),
    (("invitation-answers", 30), ("sleep-replies", 31), ("rumors", 36), ("room-letters", 61)),
    (("ending", 38),),
    (("earned-stay", 39),),
    (("answers", 40),),
)


def route_tests(actor):
    for group, routes in enumerate(ROUTE_PROFILES):
        for suffix, profile in routes:
            programs = ["room-talk-state-tests.exe"]
            script = "test_room_text.py"
            if suffix == "earned-stay":
                programs = ["post-profile-tests.exe"]
                script = "test_toro_earned_stay.py" if actor == "toro" else "test_companion_earned.py"
            elif suffix == "ending":
                programs = ["post-profile-tests.exe"]
                script = "test_toro_ending.py"
            elif suffix in ("visitors", "guest-lessons", "room-letters", "visitor-phone", "visitor-phone-revise"):
                programs = ["post-profile-tests.exe"]
                if actor == "toro":
                    programs.append("room-contact-tests.exe")
                if suffix.startswith("visitor-phone"):
                    script = "test_room_visitor_phone.py"
                else:
                    script = "test_room_continuity.py" if suffix == "room-letters" else "test_room_friends_menu.py"
            elif suffix in ("home-offers", "rumors", "outing-gifts", "friends-menu", "first-questions"):
                programs.insert(0, "post-profile-tests.exe")
                if actor == "toro":
                    programs.append("room-contact-tests.exe")
                module = "friends_menu" if suffix == "first-questions" else suffix.replace("-", "_")
                script = "test_room_" + module + ".py"
            yield group, f"game-{actor}-{suffix}", profile, programs, script


def route_observations(tests, actor, *, decisions=True, endings=True, openings=True, replies=True, gifts=True,
                       friends=True, visitors=True, letters=True, phones=True):
    for group, name, profile, programs, script in route_tests(actor):
        # Archived eight-digit maps include four route groups at most.
        if ((profile >= 36 and not decisions) or (profile >= 38 and not endings)
                or (profile >= 39 and not openings) or (profile >= 40 and not replies)
                or (profile >= 41 and not gifts) or (profile >= 42 and not friends)
                or (profile >= 44 and not visitors) or (profile >= 61 and not letters)
                or (profile >= 64 and not phones)):
            continue
        t = tests.get(name, {})
        require(t.get("state") == "passed" and t.get("programs") == programs and t.get("scripts") == [script],
                f"Unexpected or missing route test {name}")
        yield group, name, profile, t["observations"]


# Hash the association between each roster rank, its procedure and every
# return position and literal. Hit bits are added only after the trace join.
# (zero-based roster rank, conditional within that topic, original PC, evidence)
# H/W have both directions in separate controls. The other entries identify
# source constraints to display beside the observed directions. They never
# set an execution bit. The script-index test checks every address and rank.
TOPIC_CONDITIONS = {
    "Toro": ((1015, 1, 0x191d2, "reply"), (973, 0, 0x1e59d, "flag"),
             (973, 1, 0x1e5e7, "skipped"), (973, 2, 0x1e6c8, "H"),
             (938, 0, 0x22f87, "W"), (930, 1, 0x23b7e, "trait"),
             (914, 0, 0x254f2, "W"), (791, 1, 0x31439, "trait"),
             (773, 3, 0x32c3b, "season")),
    "Robo": ((287, 3, 0x32fbf, "season"), (252, 1, 0x37b90, "H"),
             (205, 2, 0x3efc9, "trait"), (204, 2, 0x3f33b, "trait"),
             (203, 2, 0x3f74d, "trait"), (202, 1, 0x3f977, "trait"),
             (199, 1, 0x40156, "trait"), (186, 0, 0x41a63, "W"),
             (186, 1, 0x41b56, "trait"), (2, 1, 0x57c27, "hour"),
             (2, 3, 0x57c8f, "hour")),
    "Usagi": ((249, 1, 0x32554, "assign"), (249, 2, 0x326ae, "join")),
    "Inu": ((374, 0, 0x22584, "H"), (371, 0, 0x22c13, "H"),
            (368, 0, 0x23303, "H"), (367, 0, 0x2361d, "H"),
            (366, 0, 0x23a1f, "H"), (354, 0, 0x25b9b, "H"),
            (253, 0, 0x3379b, "H"), (249, 0, 0x34042, "H")),
    "Kaeru": (),
}

TOPIC_CONDITION_LAYOUTS = {
    "Toro": "647bba666e2cd568d7fe8eaf40ce8a31affb14435eb59b9b8caf5549757dad22",
    "Robo": "5df374ba51a3c6e3fc175dde6de6ed90d94f824fb58bfdf7b2002207caa6bb2e",
    "Usagi": "4eb5e5b7da9f9d8062dc8c2479e9bb105178769b321ee8745fbb98574bedb3b6",
    "Inu": "260076f0aa45ec9e0c9aa5dd6f9ec78e6cbfea73aa97acbf3e762dcca5f2d386",
    "Kaeru": "659dc2d404d1b5fa2a8bd3b21d5344e30819e1692f64cc3d6952032be458b1f6",
}

EXIT_LAYOUTS = {
    "Toro":  "8e1a2bcdbd12f9e30d9e9513b3f9d82065124cd8b9b5fd8f5737e1228893e73c",
    "Robo":  "f56462831af1a79ba55600f3df6546c26737fb303b20bdfdfd2476962cc5c092",
    "Usagi": "c1b2c8392517c5c22ec9fc981076108f00a34ba77d6a8f6f9d96755569779119",
    "Inu":   "2dfa6e56eec5d4c97ce7b5c5716c4ab997b97aabfb3db223eb52048520344010",
    "Kaeru": "32a0f42d69f6afc889fd2fd6e1a0edce5cf0ccfdcb242231eccb009feb071be7",
}


def checked_draw_defaults(switches, flags, expected):
    """Check one bit per switch, including switches outside the current image."""
    groups = [part for row in switches if row for part in row.split(".")]
    require(isinstance(flags, str) and len(flags) == len(groups) and re.fullmatch("[01]*", flags)
            and type(expected) is int and flags.count("1") == expected, "Wrong bounded draw layout")
    for group, bit in zip(groups, flags):
        if bit == "1":
            require(len(group) >= 2 and group.endswith("0"), "Selected default after a bounded draw")
    return expected


# Every sixteenth rank starts a new 48-bit word. Each three-bit cell
# records a direct return, selection of another subject, or protected exit.
TOPIC_STATES = ("", "after_lessons_", "subtype_", "traits_", "ratings_", "rated_traits_", "roles_")


def checked_topic_states(actor, state, row, cells):
    name = TOPIC_STATES[state]
    paths, direct, retry, guarded = [row.get(name + k) for k in ("paths", "direct", "retry", "recovered")]
    require(all(type(n) is int and n >= 0 for n in (paths, direct, retry, guarded))
            and paths == direct + retry + guarded, f"Bad topic totals for {actor}")
    require(cells and all(type(n) is int and 1 <= n <= 7 for n in cells), f"Unobserved topic for {actor}")
    for bit, count in zip((1, 2, 4), (direct, retry, guarded)):
        entries = sum(bool(n & bit) for n in cells)
        require(0 < entries <= count if count else entries == 0, f"Wrong topic outcomes for {actor}")
    expected = [153] if actor == "Usagi" else []
    require(guarded == 2*len(expected) and [i for i,n in enumerate(cells) if n & 4] == expected,
            f"Wrong protected topic for {actor}")


def topic_states(actor, size, early, later):
    """Check all ranks against seven independent sweeps before showing results."""
    cols = []
    for stats, states in ((early, range(6)), (later, (6,))):
        keys = set()
        for state in states:
            cells = []
            for offset in range(0, size, 16):
                key = f"topic_grid_{state}_{offset//16}"
                keys.add(key)
                value = stats.get(key)
                length = min(16, size-offset)
                require(type(value) is int and 0 <= value < 1 << (3*length), f"Invalid topic grid for {actor}")
                cells.extend((value >> (3*i)) & 7 for i in range(length))
            checked_topic_states(actor, state, stats, cells)
            cols.append(cells)
        require(keys == {k for k in stats if k.startswith("topic_grid_")}, f"Unexpected topic cells for {actor}")
    return cols


# Hash the ordered flags with an explicit boundary for every ordinary
# topic, even when it contains no conditional or no word lookup.
WORD_LAYOUTS = {
    "Toro": (1057, 614, 687, "68d97303ada018f89eca49fc73ef4b81419f3082ff3a2bd28238ade9233e1a87"),
    "Robo": (512, 207, 248, "9c9e0a772137e38e18647f44722ffb3698ae211c17dc19ae1fe9f5110aebfbaa"),
    "Usagi": (490, 167, 205, "96d2f39058a808b55a837f85daabe8ec7d03c29f12bdbf12951850d85a4f8db0"),
    "Inu": (512, 102, 102, "3eabef74998864371fea9a0ccb23662faf9a61f121c6eb8db4dcd3e4f502336c"),
    "Kaeru": (547, 107, 119, "612f02af7375d88cacba9973c1790d245ab2ef45f59902add0db7590f5b61873"),
}


def word_counts(actor, layout, patterns, mask):
    require(isinstance(mask, str) and re.fullmatch(r"[01.]+", mask)
            and actor in WORD_LAYOUTS, f"Invalid word request layout for {actor}")
    topics = mask.split(".")
    marked = sum("1" in row for row in topics)
    sites = mask.count("1")
    expected = (len(topics), marked, sites, hashlib.sha256(mask.encode()).hexdigest())
    require(expected == WORD_LAYOUTS[actor], f"Unexpected word request positions for {actor}")
    ordinary = [outcomes for tag, outcomes in zip(layout, patterns, strict=True) if tag & 2048]
    require(len(ordinary) == len(topics), f"Invalid ordinary topic count for {actor}")
    counts = Counter()
    for keys, values in zip(topics, ordinary, strict=True):
        require(len(keys) == len(values), f"Word checks moved between {actor} topics")
        counts.update(v for flag, v in zip(keys, values, strict=True) if flag == "1")
    require(set(counts) <= set("0123") and sum(counts.values()) == sites,
            f"Missing or invalid word checks for {actor}")
    return dict(word_sites=sites, word_topics=marked, word_known=counts["2"] + counts["3"],
                word_missing=counts["1"] + counts["3"], word_both=counts["3"])


# One ordered hex digit per original procedure. Bits indicate participation
# in complete contacts resolved on choice one, two, three or the backup.
# Until the next full run is attached, a previous source tree can still
# have the original Kaeru-only third choice. Read that exact layout solely
# to validate a stale record. Never use it to certify the current build.
PREVIOUS_DRAW_LAYOUTS = {
    'Toro': 'd03dff7c1df14d796d9a71c65507c67c0fd3780e013882c83d76e3bdcbb288a5',
    'Robo': '5ba386f8c6db00c60b872c16dafc403cd18299c3d86df7d5c44219c4e84a98c0',
    'Usagi': '8df8d2f8c3573ffc705e5002825c9376f46659a3803dc58eceb5a16ade63e849',
    'Inu': '577c4bbc6c81bb60edcc1c8552f521d78e075ad6273ec8af3c9f9912c023644d',
    'Kaeru': '9dc51511d503c29f1aa133c1e0fc1302d965a6c8fadc7145ad52a23355133529',
}


SELECTION_LAYOUTS = {
    "Toro": "7f1b599824189f5517a74e853892e4323084d699acc1d2f4714470d2d539b50a",
    "Robo": "b4650f6e8cfe2f4881a4bad9204caf0151dcc9d56583cac1da4ea45adc0cd06b",
    "Usagi": "a0b7bbfc58e7412a34516061b258ac35c3c032808c63ba67146ae536657813a3",
    "Inu": "e4799c0ac6fbd4de2cc765f1fe5052be1ded706fb9fd6de6d77fa7390d4aac6c",
    "Kaeru": "9dc51511d503c29f1aa133c1e0fc1302d965a6c8fadc7145ad52a23355133529",
}


# Two first-attempt masks and seven replacement masks per procedure,
# in the same actor order as the full contact sweep.
ROSTER_LAYOUTS = {
    "Toro": "4f1bd6bcb78829344fbf165eb4497ab537bb822f4773e2f136397cf331828048",
    "Robo": "7b197dbf9a6febb7de246819cee9eca4333b17f3d1c9dd6c9dfedfe1ec42bccf",
    "Usagi": "a2d95e292c4e188c63caa6da3d31c0de8a2bea2d9b82df0128f3af78b06b9ee3",
    "Inu": "1e25289ebaefd56d2d223b7419a65dfe9d3ef91e70189880dfbfbac60746df5e",
    "Kaeru": "c1c5077dd2fc9b319b1e065aaccc936f562ad1f5e5e2cc517dbe79f6fe31c35e"
}


def check_roster_commands(actor, early, later, packed, digits, paths):
    """Match the two direct reports and seven replacement groups to procedure visits."""
    require(isinstance(paths, str) and len(paths)*digits == 3*len(packed) and paths
            and all(c in "0123456789abcdef" for c in paths), f"Invalid roster sources for {actor}")
    spans = {}
    for i in range(len(paths)//3):
        flags = int(paths[i*3:i*3+3], 16)
        word = int(packed[i*digits:(i+1)*digits], 16)
        # 0 and 1 are first-attempt sources, 2..7 are the first six sets
        # of replacements and bit 8 belongs to the last vocabulary profile.
        require(flags <= 511 and bool(flags & 0xfd) == bool(word & (1 << 22))
                and bool(flags & 0x102) == bool(word & (1 << 23)), f"Wrong roster owner for {actor}")
        visits, commands = spans.get(flags, (0, 0))
        spans[flags] = visits+1, commands+((word >> 12) & 1023)

    def checked(obs, name, mask):
        value = obs.get(name)
        lower = sum(count for flags, (count, _) in spans.items() if flags & mask)
        upper = sum(width for flags, (_, width) in spans.items() if flags & mask)
        require(type(value) is int and lower <= value <= upper, f"Bad {name} in the {actor} roster")
        return value

    totals = []
    for obs, bit, states in ((early, 1, range(6)), (later, 2, (6,))):
        direct = checked(obs, "direct_commands", bit)
        groups = [checked(obs, TOPIC_STATES[p]+"replacement_commands", 4 << p) for p in states]
        retries = [obs.get(TOPIC_STATES[p]+"retry") for p in states]
        require(all(type(total) is int and total >= 0 and bool(n) == bool(total)
                    for n, total in zip(groups, retries)),
                f"Missing or unexpected replacement commands for {actor}")
        mask = sum(4 << p for p in states)
        retry = checked(obs, "replaced_commands", mask)
        total = checked(obs, "roster_commands", bit | mask)
        shared = obs.get("overlap_commands")
        possible = sum(width for flags, (_, width) in spans.items() if flags & bit and flags & mask)
        require(direct and max(groups) <= retry <= sum(groups) and type(shared) is int
                and 0 <= shared <= min(direct, retry, possible) and direct + retry - shared == total,
                f"Bad roster command union for {actor}")
        totals.append(total)
    return tuple(totals)


def check_selection_commands(actor, scenarios, packed, digits, choices, *, previous=False):
    layouts = PREVIOUS_DRAW_LAYOUTS if previous else SELECTION_LAYOUTS
    name = actor.lower()
    require(isinstance(choices, str) and len(choices)*digits == len(packed)
            and hashlib.sha256(choices.encode()).hexdigest() == layouts[actor],
            f"Wrong selection visits for {actor}")
    spans = [0]*16
    for i, val in enumerate(choices):
        flags = int(val, 16)
        word = int(packed[i*digits:(i+1)*digits], 16)
        require(bool(flags) == bool(word & (1 << 24)), f"Selection source mismatch for {actor}")
        spans[flags] += (word >> 12) & 1023

    def checked_count(field, mask):
        value = scenarios.get(name + "_" + field + "_commands")
        lower = sum(bool(int(c, 16) & mask) for c in choices)
        upper = sum(count for flags, count in enumerate(spans) if flags & mask)
        require(type(value) is int and lower <= value <= upper, f"Bad {field} command count for {actor}")
        return value

    direct = checked_count("direct", 1)
    retries = [checked_count(k, 2 << n) for n, k in enumerate(("second", "third", "backup"))]
    later = checked_count("retry", 14)
    common = scenarios.get(name+"_shared_commands")
    total = checked_count("condition", 15)
    overlap = sum(spans[k] for k in range(3, 16, 2))
    require(type(common) is int and 0 <= common <= min(direct, later, overlap)
            and max(retries) <= later <= sum(retries) and total == direct + later - common,
            f"Selection command union mismatch for {actor}")
    return total


def contact_lessons(actor):
    # History and word suitability depend on which companion owns the table.
    history, interval = ((3, 297), (5, 500), (21, 2100), (0, 0), (7, 693))[actor]
    traits = (
        ((1, 0), (1, 0), (2, 0)),
        ((1, 1),) + ((1, 0),)*3 + ((2, 2),) + ((2, 0),)*3,
        ((2, 0),), (), ((1, 0),),
    )[actor]
    forms = (5, 1, 8, 16, 1)[actor]
    return traits, dict(snack_visits=88 if actor in (0, 4) else 0,
                        snack_retries=2 if actor in (0, 4) else 0,
                        elapsed_visits=12 if actor == 0 else 0, elapsed_retries=2 if actor == 0 else 0,
                        hourly_visits=46 if actor == 0 else 0, hourly_retries=1 if actor == 0 else 0,
                        form_cases=2*forms, partner_visits=6 if actor == 0 else 0,
                        heartbreak_returns=6 if actor == 0 else 0, birthday_chats=8 if actor == 1 else 0,
                        occupation_contacts=24 if actor == 1 else 0, age_cutoffs=4 if actor == 1 else 0,
                        history_topics=history, history_intervals=interval, redraws=2*history,
                        restored_topics=history, repeat_greetings=7 if actor == 1 else 0,
                        follow_up_answers=6 if actor == 1 else 0, word_profiles=len(traits))


def ordinary_counts(layout, decisions):
    """Count conditional instructions owned by an ordinary topic exactly once."""
    require(len(layout) == len(decisions), "Misaligned ordinary procedures")
    require(all(isinstance(row, str) and set(row) <= set("0123") for row in decisions),
            "Invalid ordinary decision")
    groups = [row for tag, row in zip(layout, decisions) if tag & 2048 and row]
    counts = Counter("".join(groups))
    return dict(topic_conditions=sum(counts.values()), topic_both=counts["3"],
                topic_unseen=counts["0"], topic_outcomes=counts["1"]+counts["2"]+2*counts["3"],
                branching_topics=len(groups), paired_topics=sum(set(row) == {"3"} for row in groups))


# The older history and selection reports do not contain these scenarios.
# Keep the relationships and the time checks local to the owning companion.
def follow_up_lessons(actor):
    return (
        dict(recipe_returns=4, recipe_retries=1, missed_shows=288, previous_evening=36,
             interview_profiles=4, interview_callbacks=72, interview_returns=16, bonus_visits=8,
             romance_declines=1, romance_replies=2),
        dict(contest_visits=8, contest_traits=38),
        dict(interview_profiles=2, interview_callbacks=40, interview_returns=8,
             party_named=2, party_fallback=2),
        dict(memories_younger=9, memories_older=9, interview_profiles=4, interview_callbacks=76,
             interview_returns=20, pastime_visits=4, pastime_callbacks=38, age_replies=12,
             age_clamps=2, partner_asked=4, partner_reselected=2, thread_traits=19,
             thread_with_name=2, thread_without_name=2),
        dict(family_named=2, family_fallback=2, family_traits=19),
    )[actor]


def check_contact_lessons(actor, obs, has_retries, has_ordinary=False):
    from native_code_inventory import ACTORS

    _, expected = contact_lessons(list(ACTORS).index(actor))
    extra = follow_up_lessons(list(ACTORS).index(actor))
    if has_ordinary:
        require(has_retries, "Missing selection reports before ordinary decisions")
        expected.update(extra)
    else:
        require(extra.keys().isdisjoint(obs), f"New lesson fields without ordinary decisions for {actor}")
    if not has_retries:
        # The first word-check report predates both selection paths and
        # profile transcripts. Its history fields are still mandatory.
        history = {"history_topics", "history_intervals", "redraws", "restored_topics",
                   "repeat_greetings", "follow_up_answers", "word_profiles"}
        require(not (expected.keys() - history).intersection(obs),
                f"Profile outcomes without selection traces for {actor}")
        expected = {key: expected[key] for key in history}
    require(all(type(obs.get(k)) is int and obs[k] == v for k, v in expected.items()),
            f"Missing repeat visit outcomes for {actor}")


def checked_condition_order(actor, record, layout):
    """Match the source inventory and hash the observed direction at every site."""
    require(layout == TOPIC_CONDITION_LAYOUTS[actor], f"Wrong topic condition layout for {actor}")
    groups = [record["decisions"][int(row[:3], 16)] for row in record["returns"]]
    for rank, offset, _, _ in TOPIC_CONDITIONS[actor]:
        require(rank < len(groups) and offset < len(groups[rank]), "Missing reviewed condition")
    ordered = ".".join(groups)
    return dict(layout=int(layout[:12], 16), review=len(TOPIC_CONDITIONS[actor]),
                traces=int(hashlib.sha256(ordered.encode("ascii")).hexdigest()[:12], 16))


def topic_exit_counts(actor, packed, digits, exits):
    """Check the original positions independently of the measured visit bits."""
    procedures = [int(packed[i:i+digits], 16) for i in range(0, len(packed), digits)]
    remaining = {i for i, v in enumerate(procedures) if v & 2048}
    require(isinstance(exits, list) and len(exits) == len(remaining), "Incomplete return map")
    clean, totals = [], [0]*4
    for row in exits:
        require(isinstance(row, str) and len(row) % 3 == 0 and len(row) >= 6
                and re.fullmatch("[0-9a-f]+", row), "Invalid return encoding")
        index = int(row[:3], 16)
        require(index in remaining, f"Wrong or repeated topic for {actor}")
        remaining.remove(index)
        word = procedures[index]
        width, seen = word & 1023, (word >> 12) & 1023
        last, hits = 0, 0
        fields = [row[:3]]
        for k in range(3, len(row), 3):
            site = int(row[k:k+3], 16)
            require(last+3 <= site >> 2 < width, "Invalid or overlapping return")
            last = site >> 2
            fields.append(f"{site & ~1:03x}")
            hits += site & 1
            totals[site & 3] += 1
        require(3*hits+bool(seen) <= seen and 3*(len(fields)-1-hits) <= width-seen,
                "Return sites disagree with the commands in this topic")
        clean.append("".join(fields))
    require(hashlib.sha256(".".join(clean).encode("ascii")).hexdigest() == EXIT_LAYOUTS[actor],
            f"Return roster changed for {actor}")
    missed, accepts, declined_missed, declines = totals
    # Keep the fingerprint exactly representable in the browser's integer range.
    stamp = hashlib.sha256(".".join(exits).encode("ascii")).digest()[:6]
    return {"sites": sum(totals), "success": accepts, "declines": declines,
            "missing_success": missed, "missing_declines": declined_missed,
            "order": int.from_bytes(stamp, "big")}


def check_exit_counts(actor, packed, digits, exits, index):
    measured = topic_exit_counts(actor, packed, digits, exits)
    prefix = actor.lower()+"_topic_exit_"
    fields = {k[len(prefix):]: n for k, n in index.items() if k.startswith(prefix)}
    require(measured == fields and all(type(n) is int for n in fields.values()),
            f"Wrong ordinary return counters for {actor}")
    return measured


def program_summary(tests, maps, *, archived=False):
    """Check the contributing runs and their union before drawing the procedure map."""
    check_rating_map(tests, maps)
    if not maps:
        return {}
    from native_code_inventory import ACTORS, read_script_index

    require(isinstance(maps, dict) and set(maps) == set(ACTORS), "Expected all companion programs")
    scripts = read_script_index(ROOT)
    # Seven digits for the original map, eight with visits and trips and
    # a ninth for the routes starting with the ending scenes.
    profiles = [t["observations"]["route_profile"] for t in tests.values()
                if "route_profile" in t.get("observations", {})]
    endings = 38 in profiles
    openings = 39 in profiles
    replies = 40 in profiles
    gifts = 41 in profiles
    friends = 42 in profiles
    visitors = 44 in profiles
    letters = 61 in profiles
    phones = 64 in profiles
    require(phones == (65 in profiles) and (not phones or letters), "Incomplete visitor phone routes")
    require(not letters or visitors, "Missing visitor routes before letter delivery")
    require(visitors == (45 in profiles) and (not visitors or friends), "Incomplete visitor routes")
    require(friends == (43 in profiles) and (not friends or gifts), "Incomplete friends menu routes")
    require(not gifts or replies, "Missing answer routes before outing gifts")
    require(not replies or openings, "Missing first-day routes before the answer sweep")
    require(not openings or endings, "Missing earlier ending routes")
    digits = 9 if endings else 8 if profiles else 7

    def counters(name, script):
        record = tests.get(name, {})
        require(record.get("state") == "passed" and record.get("programs") == ["room-talk-state-tests.exe"]
                and record.get("scripts") == [script], f"Missing program measurements for {name}")
        return record["observations"]

    index = counters("game-actor-script-index", "test_room_script_index.py")
    scenarios = counters("game-topic-conditions", "test_room_text.py")
    has_selections = "returned_contacts" in scenarios
    has_retries = any(key.endswith(("_retry_commands", "_second_commands", "_third_commands",
                                    "_backup_commands", "_condition_commands", "_shared_commands"))
                      for key in scenarios)
    previous = archived and scenarios.get("returned_contacts") == 2351
    if previous:
        required = dict(direct=705, controls=1644, second_choices=1644, third_choices=1,
                        backup_returns=1, retry_draws=1648, declined_topics=1649, returned_contacts=2351)
        require(has_retries and all(type(scenarios.get(k)) is int and scenarios[k] == n
                                    for k, n in required.items()), "Incomplete archived topic controls")
    elif has_selections:
        require(all(type(scenarios.get(k)) is int and scenarios[k] == n for k,n in {
            "direct": 705, "controls": 1644, "second_choices": 1645, "third_choices": 6,
            "backup_returns": 4, "retry_draws": 1665, "declined_topics": 1669,
            "returned_contacts": 2360}.items()), "Incomplete topic return controls")
    has_decisions = any(key.endswith("_conditionals") for key in index)
    has_switches = any(key.endswith("_switches") for key in index)
    has_calls = any(key.endswith("_call_sites") for key in index)
    has_bounds = any(key.endswith("_bounded_draws") for key in index)
    has_words = any(key.endswith(("_word_sites", "_word_topics", "_word_known", "_word_missing", "_word_both"))
                    for key in index)
    has_ordinary = any(key.endswith(("_topic_conditions", "_topic_both", "_topic_outcomes",
                                       "_topic_unseen", "_branching_topics", "_paired_topics"))
                       for key in index)
    has_roster = (any(isinstance(data, dict) and "roster_paths" in data for data in maps.values())
                  or any(k in ("roster_commands", "overlap_commands", "replaced_commands")
                         or k.endswith("replacement_commands")
                         for actor in ACTORS for mode in ("sweep", "revisit")
                         for k in tests.get(f"game-{actor.lower()}-roster-{mode}", {}).get("observations", {})))
    has_exits = (any(isinstance(data, dict) and "returns" in data for data in maps.values())
                 or any("_topic_exit_" in key for key in index))
    require(not has_exits or has_roster, "Unbound ordinary return map")
    if has_roster and not archived and lookup_controls(tests, current=False):
        require(has_exits, "Missing current ordinary return map")
    reviewed = any("_choice_" in key for key in index)
    require(not reviewed or has_exits, "Conditional inputs without an ordered roster")
    if has_exits and not archived:
        require(reviewed, "Missing the current condition inventory")
    require(not has_roster or has_ordinary, "Roster visits without ordinary decisions")
    require(not has_ordinary or has_retries, "Ordinary decisions without selection traces")
    require(not has_retries or (has_selections and has_words), "Unbound selection traces")
    require(not has_words or has_bounds, "Missing switch layout before word checks")
    require(not has_bounds or has_calls, "Missing call counts in bounded draw record")
    require(not has_calls or has_switches, "Missing switch counts in call record")
    require(not has_switches or has_decisions, "Missing branch counts in switch record")
    require(not has_decisions or digits >= 8, "Missing route profiles in conditional map")
    require(not endings or has_switches, "Missing switch counts in the ending map")
    # Older reports can predate the opening gift, the two-sided cards or the partner pool.
    room = tests.get("game-room-talk-state", {}).get("observations", {})
    roles = tuple(ROOM_PROGRAMS.values())
    def has_role(role):
        return any(key.endswith((f"_{role}_commands", f"_{role}_additional")) for key in room)
    if has_role("directed"):
        require(has_role("attention"), "Missing earlier room traces for directed questions")
    else:
        roles = tuple(role for profile, role in ROOM_PROGRAMS.items() if profile <= 68)
    if not has_role("attention"):
        roles = tuple(role for profile, role in ROOM_PROGRAMS.items() if profile <= 67)
        if not has_role("gift_first") and not has_role("gift_second"):
            roles = tuple(role for profile, role in ROOM_PROGRAMS.items() if profile <= 60)
            if not has_role("arrival_gift"):
                roles = tuple(PARTNER_PROGRAMS.values())
                if not any(map(has_role, roles[1:])):
                    roles = roles[:1]
    partners = any(map(has_role, roles))
    if partners:
        require(has_decisions and counters("game-room-talk-state", "test_room_text.py") == room
                and room.get("partner_topics") == 182, "Incomplete partner transcript")
    summary = {}
    for actor in ACTORS:
        name = actor.lower()
        info = scripts[actor]
        entries = info["opcodes"]["0x30"]
        packed = maps[actor]
        if has_decisions:
            fields = {"procedures", "decisions", "switches"} if has_switches else {"procedures", "decisions"}
            if has_calls:
                fields.add("calls")
            if has_bounds:
                fields.add("draw_defaults")
            if has_words:
                fields.add("word_checks")
            if has_retries:
                fields.add("selection_paths")
            if has_roster:
                fields.add("roster_paths")
            if has_exits:
                fields.add("returns")
            require(isinstance(packed, dict) and set(packed) == fields and
                    isinstance(packed["decisions"], list) and len(packed["decisions"]) == entries,
                    f"Incomplete conditional map for {actor}")
            if has_switches:
                switches = packed["switches"]
                require(isinstance(switches, list) and len(switches) == entries, f"Bad switch groups for {actor}")
                switch_count = loaded_switches = arms = loaded_arms = taken = whole = touched = defaults = 0
            if has_calls:
                calls = packed["calls"]
                require(isinstance(calls, list) and len(calls) == entries, f"Bad call groups for {actor}")
                call_sites = loaded_calls = call_targets = call_other = call_mixed = indirect = unmounted = 0
            patterns, packed = packed["decisions"], packed["procedures"]
        require(isinstance(packed, str) and len(packed) == digits*entries and re.fullmatch("[0-9a-f]+", packed),
                f"Incomplete procedures for {actor}")
        original = counters(f"game-{name}-roster-sweep", "test_room_text.py")
        later = counters(f"game-{name}-roster-revisit", "test_room_text.py")
        calendar = counters(f"game-{name}-catalog", "test_room_text.py")
        callbacks = trained = mixed = 0
        conditions = loaded_conditions = fall_only = jump_only = both = rows_with_both = 0
        total = loaded = live = ordinary = seen = reached = full = roots = 0
        route_sizes = [0] * len(ROUTE_PROFILES)
        route_rows = [0] * len(ROUTE_PROFILES)
        for start in range(0, len(packed), digits):
            # Ordered, switch-free command count, membership flags,
            # unique dispatch count and the contributing groups and cold calendar outcome.
            word = int(packed[start:start+digits], 16)
            size, count = word & 1023, (word >> 12) & 1023
            present, topic = bool(word & 1024), bool(word & 2048)
            origin, event = (word >> 22) & 15, (word >> 26) & 3
            routes = word >> 28
            require(routes < 1 << len(ROUTE_PROFILES), f"Unknown route bits for {actor}")
            if has_decisions:
                pattern = patterns[start//digits]
                require(isinstance(pattern, str) and re.fullmatch("[0-3]*", pattern),
                        f"Invalid conditional outcome for {actor}")
                sites, fall, jump, pair = len(pattern), pattern.count("1"), pattern.count("2"), pattern.count("3")
                tested = fall + jump + pair
                require(sites < size and tested <= min(sites, count) and
                        sites-tested <= size-count, f"Bad conditional counts for {actor}")
                conditions += sites
                loaded_conditions += sites * present
                fall_only += fall
                jump_only += jump
                both += pair
                rows_with_both += bool(sites) and pair == sites
                if has_switches:
                    row = switches[start//digits]
                    require(isinstance(row, str), f"Invalid switch sequence for {actor}")
                    blocks = row.split(".") if row else []
                    require(all(re.fullmatch("[01]{1,64}", b) for b in blocks), f"Invalid arms for {actor}")
                    reached_sites = sum("1" in b for b in blocks)
                    require(sites+len(blocks) < size and tested+reached_sites <= count
                            and sites+len(blocks)-tested-reached_sites <= size-count,
                            f"Switch and conditional counts disagree for {actor}")
                    width = sum(map(len, blocks))
                    switch_count += len(blocks)
                    loaded_switches += len(blocks)*present
                    arms += width
                    loaded_arms += width*present
                    taken += row.count("1")
                    whole += sum("0" not in b for b in blocks)
                    touched += reached_sites
                    defaults += sum(b.endswith("1") for b in blocks)
                    if has_calls:
                        encoded = calls[start//digits]
                        # Values 5 and 7 would enter a direct target outside this program.
                        require(isinstance(encoded, str) and re.fullmatch("[0-4689ab]*", encoded),
                                f"Invalid call results for {actor}")
                        covered = len(encoded)-sum(encoded.count(c) for c in "048")
                        marked = sites + len(blocks) + len(encoded)
                        hit = tested + reached_sites + covered
                        require(marked < size and hit <= count and marked-hit <= size-count,
                                f"Calls disagree with command coverage for {actor}")
                        call_sites += len(encoded)
                        loaded_calls += present*len(encoded)
                        indirect += sum(encoded.count(c) for c in "89ab")
                        unmounted += sum(encoded.count(c) for c in "46")
                        call_targets += sum(encoded.count(c) for c in "19")
                        call_other += sum(encoded.count(c) for c in "26a")
                        call_mixed += sum(encoded.count(c) for c in "3b")
            for n in range(len(ROUTE_PROFILES)):
                if routes & (1 << n):
                    route_sizes[n] += count
                    route_rows[n] += 1
            require(not event or (not topic and origin & 8), f"Invalid calendar callback for {actor}")
            callbacks += bool(event)
            trained += event == 2
            mixed += event == 3
            require(size and count <= size and bool(count) == bool(origin or routes)
                    and (present or not (count or topic)), f"Invalid procedure for {actor}")
            total += size
            loaded += size * present
            live += present
            ordinary += topic
            seen += count
            reached += bool(count)
            full += count == size
            roots += topic and bool(count)
        if has_roster:
            sources = maps[actor]["roster_paths"]
            initial, repeat = check_roster_commands(actor, original, later, packed, digits, sources)
            require(hashlib.sha256(sources.encode()).hexdigest() == ROSTER_LAYOUTS[actor],
                    f"Roster procedure sources changed for {actor}")
        else:
            initial = original.get("direct_commands")
            repeat = later.get("direct_commands")
        second = later.get("additional_commands")
        third = (check_selection_commands(actor, scenarios, packed, digits, maps[actor]["selection_paths"],
                                          previous=previous)
                 if has_retries else scenarios.get(name+"_direct_commands"))
        extra = scenarios.get(name+"_additional_commands")
        fourth = calendar.get("direct_commands")
        new_commands = calendar.get("additional_commands")
        route_gain = 0
        if digits >= 8:
            combined = [0] * len(ROUTE_PROFILES)
            added = [0] * len(ROUTE_PROFILES)
            for n, label, profile, obs in route_observations(
                    tests, name, decisions=has_decisions, endings=endings, openings=openings,
                    replies=replies, gifts=gifts, friends=friends, visitors=visitors, letters=letters, phones=phones):
                hits, gain = obs.get("route_commands"), obs.get("additional_commands")
                require(obs.get("route_profile") == profile and type(hits) is int and type(gain) is int
                        and 0 <= gain <= hits <= route_sizes[n] and hits > 0, f"Bad route counts for {label}")
                if profile == 32 and has_words:
                    check_contact_lessons(actor, obs, has_retries, has_ordinary)
                if profile == 30 and has_ordinary:
                    invite = {}
                    if actor in ("Toro", "Robo"):
                        invite = dict(calendar_months=12, calendar_answers=168, calendar_returns=96)
                    if actor == "Inu":
                        invite = dict(market_named=3, market_anonymous=3)
                    require(all(type(obs.get(k)) is int and obs[k] == v for k, v in invite.items()),
                            f"Missing related invitation outcomes for {actor}")
                if profile == 38:
                    scenes = ("before", "ordinary", "extension", "resume", "eve", "last")
                    counts = [obs.get(key+"_dispatches") for key in scenes]
                    require(all(type(total) is int and total > 0 for total in counts)
                            and hits <= sum(counts), f"Invalid ending totals for {actor}")
                if profile == 39:
                    count = obs.get("opening_dispatches")
                    require(type(count) is int and count >= hits and obs.get("days") == 24
                            and obs.get("processes") == 25 and obs.get("slot_files") == 144,
                            f"Incomplete first day or extended stay for {actor}")
                if profile == 40:
                    fields = ("paths", "direct", "retries", "declined", "answers", "non_first")
                    require(all(type(obs.get(k)) is int and obs[k] >= 0 for k in fields)
                            and 0 < obs["non_first"] <= obs["answers"] and obs["direct"] > 0
                            and obs["direct"] + obs["retries"] + obs["declined"] == obs["paths"],
                            f"Incomplete conversation replies for {actor}")
                if profile == 41:
                    if "bag_limit_slot" in obs:
                        cases, _, _ = gift_trial_counts(name, obs, current=False)
                    else:
                        cases = 10 if name == "toro" else 6
                    require(obs.get("script_cases") == cases
                            and obs.get("deliveries") == obs.get("cold_visits") == 2,
                            f"Incomplete outing gift checks for {actor}")
                if profile == 42:
                    require(obs.get("script_cases") == 20 and obs.get("withdrawn_requests") == 12
                            and obs.get("repeat_returns") == 8 and obs.get("card_interviews") == 1,
                            f"Incomplete friends menu checks for {actor}")
                if profile == 43:
                    require(obs.get("custom_questions") == 1 and obs.get("scripted_motions") == 17
                            and obs.get("system_saves") == 3 and obs.get("cold_restarts") == 2,
                            f"Incomplete first question checks for {actor}")
                if profile == 44:
                    require(obs.get("registrations") == 4 and obs.get("system_saves") == 23
                            and obs.get("comparison_deliveries") == 2 and obs.get("template_deliveries") == 1,
                            f"Incomplete visitor answers for {actor}")
                if profile == 45:
                    require(obs.get("lesson_contacts") == 3 and obs.get("followup_visits") == 2
                            and obs.get("repeat_lessons") == 1 and obs.get("cold_reads") == 3,
                            f"Incomplete guest lessons for {actor}")
                combined[n] += hits
                added[n] += gain
            if partners:
                for role in roles:
                    hits = room.get(f"{name}_{role}_commands")
                    gain = room.get(f"{name}_{role}_additional")
                    require(type(hits) is int and type(gain) is int and 0 < hits <= route_sizes[0]
                            and 0 <= gain <= hits, f"Bad {role} counts for {actor}")
                    combined[0] += hits
                    added[0] += gain
            for n, union in enumerate(route_sizes):
                require(route_rows[n] <= combined[n] and added[n] <= union, f"Bad route union for {actor}")
            route_gain = sum(added)
        require(callbacks == calendar.get("callbacks") and trained == calendar.get("trained_only")
                and mixed == calendar.get("mixed"), f"Wrong calendar totals for {actor}")
        require(total == info["instructions"] and live == index.get(name+"_loaded_procedures")
                and loaded == index.get(name+"_loaded_commands") and ordinary == index.get(name+"_ordinary_entries")
                and all(type(n) is int for n in (initial, repeat, second, third, extra, fourth, new_commands))
                and 0 <= second <= repeat <= initial+second and 0 <= extra <= third <= initial+second+extra
                and 0 <= new_commands <= fourth <= seen and initial >= 0
                and initial+second+extra+new_commands+route_gain == seen, f"Different totals for {actor}")
        summary[actor] = dict(total=total, loaded=loaded, seen=seen, entries=entries, live=live, topics=ordinary,
                              reached=reached, full=full, reached_topics=roots, initial=initial,
                              digits=digits, gain=second+extra+new_commands+route_gain, route_gain=route_gain,
                              conditions=extra, calendar=callbacks,
                              trained=trained, mixed=mixed, calendar_gain=new_commands)
        require(has_selections == any(k.startswith("topic_grid_") for r in (original, later) for k in r),
                f"Incomplete selection results for {actor}")
        if has_selections:
            cells = topic_states(actor, ordinary, original, later)
            summary[actor].update(first_direct=sum(bool(n & 1) for n in cells[0]),
                                  ever_direct=sum(any(n & 1 for n in group) for group in zip(*cells)),
                                  ever_retry=sum(any(n & 2 for n in group) for group in zip(*cells)),
                                  ever_guarded=sum(any(n & 4 for n in group) for group in zip(*cells)))
        if has_decisions:
            expected = info["opcodes"]["0x11"] + info["opcodes"]["0x12"]
            observed = dict(conditionals=conditions, fall_only=fall_only, jump_only=jump_only, both=both)
            require(conditions == expected and all(type(index.get(name+"_"+key)) is int
                    and index[name+"_"+key] == value for key, value in observed.items()),
                    f"Conditional totals disagree for {actor}")
            summary[actor].update(observed, loaded_conditions=loaded_conditions,
                                  rows_with_both=rows_with_both)
        if has_switches:
            observed = dict(switches=switch_count, arms=arms, selected_arms=taken)
            require(switch_count == info["opcodes"]["0x13"] and arms == switch_count+info["switch_cases"]
                    and all(type(index.get(name+"_"+key)) is int and index[name+"_"+key] == value
                            for key, value in observed.items()), f"Switch totals disagree for {actor}")
            summary[actor].update(observed, loaded_switches=loaded_switches, loaded_arms=loaded_arms,
                                  complete_switches=whole, used_switches=touched, default_arms=defaults)
            if has_bounds:
                summary[actor]["bounded_draws"] = checked_draw_defaults(
                    switches, maps[actor]["draw_defaults"], index.get(name+"_bounded_draws"))
        if has_calls:
            opcodes = info["opcodes"]
            observed = dict(call_sites=call_sites, call_targets=call_targets, call_other=call_other,
                            call_mixed=call_mixed, call_unmounted=unmounted)
            require(indirect == opcodes.get("0x22", 0) + opcodes.get("0x23", 0)
                    and call_sites-indirect == opcodes["0x20"] + opcodes["0x21"]
                    and all(type(index.get(name+"_"+key)) is int and index[name+"_"+key] == value
                            for key, value in observed.items()), f"Call totals disagree for {actor}")
            summary[actor].update(observed, loaded_calls=loaded_calls, indirect_calls=indirect)
        if has_words:
            layout = [int(packed[i:i+digits], 16) for i in range(0, len(packed), digits)]
            expected = word_counts(actor, layout, patterns, maps[actor]["word_checks"])
            if has_ordinary:
                expected.update(ordinary_counts(layout, patterns))
            require(all(type(index.get(name+"_"+key)) is int and index[name+"_"+key] == value
                        for key, value in expected.items()), f"Ordinary conversation totals disagree for {actor}")
            summary[actor].update(expected)
        if has_exits:
            exits = check_exit_counts(actor, packed, digits, maps[actor]["returns"], index)
            summary[actor].update({"exit_"+k: n for k, n in exits.items()})
        if reviewed:
            verify_condition_order(actor, maps[actor], index)
    return summary


# ASC numbers are one-based. Store 16 positions per 48-bit word so that
# the browser can read a journal without rounding a long command mask.
ASC_ENTRIES = 1294
ASC_ALPHABET = ".ELNDRTG"
ASC_EXECUTION = ".DRTG"
ASC_PLAN = "8a28673820d34158dde7e10dfac9f77951d4f245ccc525859083f8dda2939095"


def actor_cells(data, actor, observed):
    alphabet = ASC_EXECUTION if observed else ASC_ALPHABET
    cells = []
    for i in range(0, ASC_ENTRIES, 16):
        value = data.get(f"asc_grid_{actor}_{i//16}")
        width = min(16, ASC_ENTRIES-i)
        require(type(value) is int and 0 <= value < (1 << (3*width)), "Bad ASC command word")
        for bit in range(width):
            choice = (value >> (3*bit)) & 7
            require(choice < len(alphabet), "Unknown ASC result")
            cells.append(alphabet[choice])
    return "".join(cells)


def actor_command_summary(tests):
    ref = tests.get("game-motion-source")
    run = tests.get("game-actor-commands")
    if run is None:
        require(not ref or not any(k.startswith("asc_grid_") for k in ref["observations"]), "Missing actor run")
        return []
    require(ref and
            ref["scripts"] == ["test_room_motion_source.py"] and not ref["programs"] and
            run["programs"] == ["cold-room-actor-tests.exe"] and not run["scripts"],
            "Expected both ASC source and actor checks")
    if ref["state"] != "passed" or run["state"] != "passed":
        return []
    source, actual = ref["observations"], run["observations"]
    expected = {f"asc_grid_{a}_{i//16}" for a in range(6) for i in range(0, ASC_ENTRIES, 16)}
    for data in (source, actual):
        require({k for k in data if k.startswith("asc_grid_")} == expected, "Unexpected ASC command extent")
    groups = []
    plans = []
    complete = source.get("commands") == 6*ASC_ENTRIES
    for actor in range(6):
        plan = actor_cells(source, actor, False)
        plans.append(plan)
        result = actor_cells(actual, actor, True)
        selectors = 0
        if complete:
            guards = [261, 262] if actor == 5 else [256, 259, 260]
            require(set(plan) <= set("NDRTG") and
                    [i for i, code in enumerate(plan, 1) if code == "G"] == guards,
                    "Unexpected incomplete bank or empty repeat")
        else:  # Older reports measured just the routed subset and logical selectors.
            selectors = 13 if actor < 5 else 12
            require(plan.startswith("L"*selectors) and plan.count("L") == selectors and
                    result[:19] == "."*19 and "G" not in plan, "Invalid logical actor selectors")
            require(all((mark != ".") == (actor == 5) for mark in result[252:260]),
                    "Wrong recipient for visiting actor commands")
        require(result == plan.translate(str.maketrans("ELN", "..D")),
                f"Command admission or release differs for actor {actor}")
        counts = Counter(plan)
        ticks, longest = (actual.get(f"asc_{k}_{actor}") for k in ("updates", "longest"))
        requests = ASC_ENTRIES-result.count(".")-result.count("G")
        require(type(ticks) is int and type(longest) is int and 0 < longest <= 20000 and
                longest+requests-1 <= ticks <= longest*requests, "Invalid ASC update counts")
        groups.append(dict(requests=requests, selectors=selectors, updates=ticks, longest=longest,
                           returns=counts["D"], transfers=counts["T"], loops=counts["R"],
                           empty=counts["N"], unmounted=counts["."], unused=counts["E"]))
        if complete:
            groups[-1]["guarded"] = counts["G"]
    if complete:
        require(hashlib.sha256("".join(plans).encode("ascii")).hexdigest() == ASC_PLAN,
                "Command positions differ from the original ASQ records")
        require(actual.get("guarded") == sum(row["guarded"] for row in groups), "Missing command refusals")
    require(sum(x["requests"]+x["selectors"]+x.get("guarded", 0) for x in groups) == source.get("commands"),
            "Shipping ASC entries do not match the source inventory")
    for k in ("loops", "transfers", "requests"):
        require(sum(x[k] for x in groups) == actual.get("commands" if k == "requests" else k),
                f"ASC {k} total disagrees with command cells")
    # The activity checker compares every packed command to its original
    # words. Cross-check each resident separately so swapping equal totals
    # between banks cannot pass.
    for name, row in zip(("toro", "robo", "usagi", "inu", "kaeru"), groups):
        jobs = tests.get(f"game-{name}-scene-jobs")
        if jobs and jobs["state"] == "passed":
            measured = jobs["observations"]
            require(measured.get("original_commands") == ASC_ENTRIES and
                    measured.get("matched_commands") == row["requests"] + row["selectors"] + row.get("guarded", 0),
                    f"Activity and motion bank disagree for {name}")
    return groups


# DAK section 0x40. Counts by bank are in clip, object, section and key
# order. Entries after the clip duration still occupy a source position.
# Mounted clips, other ASC names, unnamed files, types 6/7, past end,
# sound positions on the last two groups of unmounted files.
CUE_BANKS_V1 = ((195, 12, 3, 301, 3, 2, 21, 9), (197, 11, 2, 308, 3, 0, 8, 0),
             (194, 10, 2, 348, 3, 0, 20, 0), (189, 12, 2, 350, 4, 0, 23, 0),
             (221, 9, 1, 417, 7, 2, 13, 0), (15, 7, 1, 25, 0, 0, 6, 0))
CUE_BANKS = ((207, 0, 3, 322, 3, 2, 0, 9), (208, 0, 2, 316, 3, 0, 0, 0),
             (204, 0, 2, 368, 3, 0, 0, 0), (201, 0, 2, 373, 4, 0, 0, 0),
             (230, 0, 1, 430, 7, 2, 0, 0), (22, 0, 1, 31, 0, 0, 0, 0))
CUE_SOURCE = "67XSU"
CUE_HITS = ".1RX"
CUE_PLAN = "98e99e3398ba0401aecccb47a730accea2ecf952b29f53f819554fbca7b028d8"
CUE_PLAN_V1 = "6111b1787ddf194a278db7809cf184411dd923c962546974dcaf2b3e87b5ea03"


def cue_roles(actor):
    return ("base", "gait", "tail") if actor < 5 else ("base", "approach")


def cue_cells(data, actor, role):
    # The first measured release had 4,351 records and 4,274 requests.
    bank = (CUE_BANKS_V1 if data.get("commands") in (4351, 4274) else CUE_BANKS)[actor]
    width = sum(bank[3:] if role == "plan" else bank[3:6])
    alphabet = CUE_SOURCE if role == "plan" else CUE_HITS
    states = []
    for offset in range(0, width, 16):
        value = data.get(f"cue_grid_{role}_{actor}_{offset//16}")
        n = min(16, width-offset)
        require(type(value) is int and 0 <= value < 1 << (3*n), "Invalid motion sound word")
        for bit in range(n):
            index = (value >> (3*bit)) & 7
            require(index < len(alphabet), "Unknown motion sound state")
            states.append(alphabet[index])
    return "".join(states)


def cue_plan_line(actor, states, banks=CUE_BANKS):
    mounted, other, unnamed, *counts = banks[actor]
    require(tuple(states.count(k) for k in CUE_SOURCE) == tuple(counts) and
            len(states) == sum(counts) and states.endswith("S"*counts[3]+"U"*counts[4]),
            "Motion sound population differs from the original bank")
    return f"Sound plan {actor} mounted={mounted} other={other} unnamed={unnamed} states={states}"


def cue_plan_digest(lines, signature=CUE_PLAN):
    require(hashlib.sha256("\n".join(lines).encode("ascii")).hexdigest() == signature,
            "Motion sound order differs from the six source banks")


def cue_key_counts(plan, hits):
    """Credit each position to the first exercise reaching it. Keep overlaps."""
    marks = list(plan)
    seen = [0]*len(plan)
    for role, track in hits.items():
        require(len(track) == len(plan.rstrip("SU")), "Wrong length for actor sound track")
        for i, state in enumerate(track):
            require((state == "X") == (plan[i] == "X"), "Sound after the clip ended or missing live key")
            if state in "1R":
                if not seen[i]:
                    marks[i] = role[0].upper()
                seen[i] += 1 if state == "1" else 2
    return "".join(marks), sum(n > 1 for n in seen)


def cue_summary(tests):
    names = ("game-motion-source", "game-actor-commands", "game-effect-voices", "game-room-actor")
    rows = [tests.get(name) for name in names]
    # Historical records predate the separate per-position evidence.
    if not any(row and any(k.startswith("cue_grid_") or k in ("cue_runs", "cue_poses")
                           for k in row["observations"]) for row in rows):
        return []
    require(all(rows), "Incomplete motion sound test set")
    if any(row["state"] != "passed" for row in rows):
        return []
    for row, program in zip(rows, ("", "cold-room-actor-tests.exe", "title-transition-tests.exe",
                                   "cold-room-actor-tests.exe")):
        require(row["programs"] == ([program] if program else []) and
                row["scripts"] == ([] if program else ["test_room_motion_source.py"]), "Wrong sound test runner")
    source, actual, audio, poses = (row["observations"] for row in rows)
    historical = source.get("commands") == 4351
    banks = CUE_BANKS_V1 if historical else CUE_BANKS
    require((source.get("commands"), actual.get("commands")) ==
            ((4351, 4274) if historical else (7764, 7747)), "Wrong motion sound bank generation")
    for row, expected in ((source, True), (actual, False)):
        keys = {f"cue_grid_{role}_{actor}_{i//16}" for actor, bank in enumerate(banks)
                for role in (("plan",) if expected else cue_roles(actor))
                for i in range(0, sum(bank[3:] if expected else bank[3:6]), 16)}
        require({k for k in row if k.startswith("cue_grid_")} == keys, "Wrong motion sound grid extent")
    groups, lines = [], []
    for actor, bank in enumerate(banks):
        plan = cue_cells(source, actor, "plan")
        lines.append(cue_plan_line(actor, plan, banks))
        hits = {role: cue_cells(actual, actor, role) for role in cue_roles(actor)}
        marks, repeated = cue_key_counts(plan, hits)
        events = 0
        for role, track in hits.items():
            n = actual.get(f"cue_events_{role}_{actor}")
            require(type(n) is int and n >= track.count("1") + 2*track.count("R") and
                    (track.count("R") > 0 or n == track.count("1")), "Invalid sound event total")
            events += n
        groups.append(dict(source=len(plan), playable=bank[3]+bank[4], late=bank[5], conditional=bank[4],
                           base=marks.count("B"), gait=marks.count("G"), tail=marks.count("T"),
                           approach=marks.count("A"), repeated=repeated, events=events,
                           other=bank[6], unnamed=bank[7], missed=marks.count("6")+marks.count("7")))
    cue_plan_digest(lines, CUE_PLAN_V1 if historical else CUE_PLAN)
    require(source.get("files") == sum(sum(bank[:3]) for bank in banks) and
            source.get("clips") == sum(bank[0] for bank in banks) and
            source.get("dak_commands") == sum(row["playable"] for row in groups) and
            source.get("dak_past_end") == sum(row["late"] for row in groups), "Motion inventory mismatch")
    keys = ["cue_runs", "cue_updates", "cue_events", *(f"cue_hash_{i}" for i in range(8))]
    require(all(type(actual.get(k)) is int and actual[k] == audio.get(k) for k in keys) and
            all(0 <= actual[k] < 2**32 for k in keys[3:]), "Actor and playback timelines differ")
    require(actual["cue_runs"] == actual["commands"] + 60 + 20 + 1 and
            actual["cue_updates"] > sum(actual[f"asc_updates_{i}"] for i in range(6)) and
            actual["cue_events"] == sum(row["events"] for row in groups) ==
            audio.get("cue_started", -1) + audio.get("cue_missing", -1), "Incomplete actor sound traversal")
    require(audio.get("cue_peak", 0) > 1 and audio.get("cue_reused", 0) + audio["cue_peak"] == audio["cue_started"] and
            0 < audio.get("cue_overlaps", 0) < audio["cue_started"] < audio.get("cue_frames", 0),
            "Wrong actor playback accounting")
    require((poses.get("cue_poses"), poses.get("cue_pose_events")) == (30, 38), "Missing first-pass cases")
    return groups


# (entry, field-15 bit, matching words, answers per word, contacts between visits).
# Some contacts take two or three draws before another subject accepts.
TORO_TRAIT_QUESTIONS = ((903, 8, 8, 1, 792), (951, 9, 48, 2, 4752), (806, 21, 62, 1, 6138))


def trait_expiry(tests, *, current=True):
    """Check all independent trait histories, including each final refusal."""
    record = tests.get("game-toro-lesson-categories")
    if not record or record["state"] != "passed":
        return {}
    counts = {k: v for k, v in record["observations"].items() if k.startswith("repeat_trait_")}
    if not current and not counts:
        return {}  # Earlier records did not include full histories.
    expected = {}
    for entry, bit, words, replies, contacts in TORO_TRAIT_QUESTIONS:
        for key, n in (("bit", bit), ("words", words), ("answers", replies*words),
                       ("draws", words*100), ("contacts", contacts), ("retry", 1)):
            expected[f"repeat_trait_{entry}_{key}"] = n
    require(counts == expected and all(type(n) is int for n in counts.values()),
            "Incomplete trait histories for Toro")
    return counts


def phone_visits(tests, *, current=True):
    """Only visits with actual dialogue commands can add phone coverage."""
    from native_code_inventory import ACTORS
    if not current and not any(t.get("observations", {}).get("route_profile") in (64, 65)
                               for t in tests.values()):
        return {}
    result = {}
    for actor in ACTORS:
        records = []
        for revised in (False, True):
            name = f"game-{actor.lower()}-visitor-phone" + ("-revise" if revised else "")
            case = tests.get(name)
            if not case or case.get("state") != "passed":
                continue
            programs = ["post-profile-tests.exe"] + (["room-contact-tests.exe"] if actor == "Toro" else [])
            require(case.get("programs") == programs and case.get("scripts") == ["test_room_visitor_phone.py"],
                    f"Unexpected phone test runner for {name}")
            fields = case["observations"]
            paths = 3 if revised else 2
            fixed = {"phone_visits": paths, "phone_reloads": paths, "route_profile": 65 if revised else 64}
            if revised:
                fixed.update(phone_corrections=1, phone_empty=2)
            else:
                fixed.update(phone_shared=1, phone_withheld=1)
            require(all(type(fields.get(k)) is int and fields[k] == n for k, n in fixed.items()),
                    f"Incomplete saved guest phone choices for {name}")
            require({k for k in fields if k.startswith("phone_")} == {k for k in fixed if k.startswith("phone_")} | {"phone_lines"},
                    f"Unexpected phone outcome for {name}")
            lines = fields.get("phone_lines")
            hits, extra = fields.get("route_commands"), fields.get("additional_commands")
            require(all(type(n) is int for n in (hits, extra, lines))
                    and 0 <= extra <= hits and hits > 0 and lines >= paths,
                    f"Invalid phone command counts for {name}")
            records.append((paths, hits, extra))
        if len(records) == 2:
            result[actor] = records
    return result


STORE_CAMERA_FIELDS = ("model", "serial", "frame", "wide", "follow", "back", "rgb", "home", "update")


def store_camera(tests, *, current=True):
    """Match two controlled store visits to the original destination and visible frames."""
    entry = tests.get("game-out-and-back")
    if not entry or entry["state"] != "passed":
        return {}
    obs = entry["observations"]
    data = {field.removeprefix("store_camera_"): n for field, n in obs.items()
            if field.startswith("store_camera_")}
    if not current and not data:
        return {}
    require(set(data) == set(STORE_CAMERA_FIELDS) and all(type(n) is int for n in data.values()),
            "Missing store camera counter")
    require(data["model"] == obs.get("travel_0_17_1_model")
            and 81 <= data["model"] <= 83 and data["serial"] > 1
            and 0 < data["frame"] < data["update"]-12 and 0 < data["home"] <= 1294,
            "Missing store camera route or home activity")
    require(data["wide"] == data["back"] == 2658 and data["follow"] == 3406
            and 100000 < data["rgb"] <= 480*272,
            "Store camera did not leave and restore the wide view")
    return data


STORE_GREETING_FIELDS = ("call", "shown", "ink", "wide", "follow", "messages", "answers", "editors",
                         "reset", "finish", "activity", "resumed", "home", "update")


def store_greeting(tests, *, current=True):
    """Match two conversations to the visits with the same starting activity."""
    entry = tests.get("game-out-and-back")
    if not entry or entry["state"] != "passed":
        return {}
    obs = entry["observations"]
    data = {field.removeprefix("store_greeting_"): n for field, n in obs.items()
            if field.startswith("store_greeting_")}
    if not current and not data:
        return {}
    require(set(data) == set(STORE_GREETING_FIELDS) and all(type(n) is int for n in data.values()),
            "Missing store greeting counters")
    trip = store_camera(tests)
    require(data["call"] == trip["frame"]+4 and
            data["call"] < data["shown"] < data["reset"] == data["finish"] < data["resumed"] < data["update"],
            "Unexpected store contact order")
    require((data["ink"], data["wide"], data["follow"]) == (156, 345, 275),
            "Changed store greeting or camera position")
    require((data["messages"], data["answers"], data["editors"]) == (5, 1, 1)
            and (data["activity"], data["home"]) == (953, 444),
            "Incomplete store conversation or return")
    return data


NEAR_WALK_FIELDS = ("model", "command", "serial", "frame", "follow_height",
                    "wide_height", "home", "home_serial", "home_frame")


def near_walks(tests, *, current=True):
    """Two separate visits, each with a return to the original room."""
    row = tests.get("game-out-and-back")
    if not row or row.get("state") != "passed":
        return {}
    values = {k: v for k, v in row["observations"].items() if k.startswith("near_walk_")}
    if not current and not values:
        return {}
    require(all(type(v) is int for v in values.values()), "Invalid close walk counter")
    visits = {}
    for scene, command, heights in ((4, 547, (535, 858)), (10, 732, (563, 942))):
        data = {k: values.pop(f"near_walk_{scene}_{k}", -1) for k in NEAR_WALK_FIELDS}
        require(data["model"] == 31+3*scene and data["command"] == command and
                1 < data["serial"] < data["home_serial"] and 0 < data["home"] <= 1294 and
                0 < data["frame"] < data["home_frame"]-12,
                "Invalid near walk or missing home activity")
        require((data["follow_height"], data["wide_height"]) == heights,
                "Unexpected close walk camera heights")
        visits[scene] = data
    require(not values, "Unexpected close walk measurement")
    return visits


OUTING_GREETING_FIELDS = ("model", "command", "serial", "stop", "spoken", "visible", "ink", "right",
                          "lines", "replies", "editors", "finished", "resumed", "next", "last", "home")


def outing_greetings(tests, *, current=True):
    """Compare two view modes on each of two independent outing routes."""
    row = tests.get("game-out-and-back")
    if not row or row.get("state") != "passed":
        return {}
    values = {k: v for k, v in row["observations"].items() if k.startswith("outing_greet_")}
    if not current and not values:
        return {}
    require(all(type(v) is int for v in values.values()), "Invalid outing greeting")
    result = {}
    for scene, command, answers, edits in ((13, 838, 2, 0), (18, 986, 1, 1)):
        visits = result[scene] = {}
        for lens in ("wide", "follow"):
            data = {k: values.pop(f"outing_greet_{scene}_{lens}_{k}", -1) for k in OUTING_GREETING_FIELDS}
            require(data["model"] == 31+3*scene and data["command"] == command and
                    data["serial"] > 1 and data["ink"] == 156 and 200 < data["right"] < 369 and
                    data["visible"] >= 2 and data["lines"] > data["replies"] == answers and
                    data["editors"] == edits, "Missing conversation or wrong greeting")
            require(0 < data["stop"] < data["spoken"] < data["finished"] < data["resumed"] < data["last"] and
                    0 < data["next"] <= 1294 and 0 < data["home"] <= 1294, "Missing activity after greeting")
            visits[lens] = data
        wide, follow = visits["wide"], visits["follow"]
        require(wide["stop"] == follow["stop"] and wide["serial"] == follow["serial"] and
                wide["right"] > follow["right"] and wide["spoken"]+2 == follow["spoken"],
                "Mismatched outing cameras")
    require(not values, "Unexpected outing greeting")
    return result


def roof_conversations(tests, *, current=True):
    """Two independent trips check framing between the approach and the next roof activity."""
    row = tests.get("game-out-and-back")
    if not row or row.get("state") != "passed":
        return {}
    fields = {k: v for k, v in row["observations"].items() if k.startswith("roof_contact_")}
    if not current and not fields:
        return {}
    require(all(type(v) is int for v in fields.values()), "Invalid roof camera counter")
    results = {}
    for side, answers, editors in (("west", 1, 1), ("east", 2, 0)):
        values = {k: fields.pop(f"roof_contact_{side}_{k}", -1) for k in
                  ("messages", "answers", "editors", "end", "away", "zoom", "wide", "distance", "home")}
        require(values["messages"] >= answers and values["answers"] == answers and
                values["editors"] == editors and values["distance"] == 1800 and
                25 < values["zoom"] < values["end"] and values["wide"] > 0 and
                1 <= values["away"] <= 1294 and 1 <= values["home"] <= 1294,
                f"Missing or invalid {side} roof conversation")
        results[side] = values
    require(not fields, "Extra roof contact fields")
    return results


def outing_routes():
    """Routes exercised by CheckDestinationSlot, keyed by the test that owns the visit."""
    from room_outing_cases import EXTRA_OUTINGS, earned_places
    start = (12, 19, 3, 16, 11)
    return {
        "game-out-and-back": [(0, place) for place in sorted(earned_places(0) | {12})],
        "game-named-outings": [(i, start[i]) for i in range(1, 5)],
        "game-named-outing-roofs": [(i, 12) for i in range(1, 5)],
        **{f"game-{name}-additional-outings": [(i, place) for place in places]
           for name, (i, places, _) in EXTRA_OUTINGS.items()},
    }


OUTING_FIELDS = ("model", "pixels", "away", "home", "before", "arrival", "after", "updates", "minutes")


def outing_returns(tests, *, current=True):
    """Match scene transfers with both activities, keeping manual and timer returns separate."""
    routes = outing_routes()
    if not current and not any(k.startswith("travel_") for name in routes
                               for k in tests.get(name, {}).get("observations", {})):
        return {}
    result = {}
    for name, visits in routes.items():
        row = tests.get(name)
        if not row or row.get("state") != "passed":
            continue
        data = {k: v for k, v in row["observations"].items() if k.startswith("travel_")}
        require(all(type(v) is int for v in data.values()), f"Invalid outing counter for {name}")
        for actor, scene in visits:
            pair = result.setdefault((actor, scene), [])
            timed = actor != 0 or scene == 12
            for trip in range(1, 3 if timed else 2):
                prefix = f"travel_{actor}_{scene}_{trip}_"
                visit = {k: data.pop(prefix+k, -1) for k in OUTING_FIELDS}
                require(visit["model"] == (51 if scene == 7 else 31+3*scene) and
                        1000 < visit["pixels"] <= 480*272 and
                        0 < visit["away"] <= 1294 and 0 < visit["home"] <= 1294 and
                        0 <= visit["before"] < visit["arrival"] < visit["after"] <= visit["updates"] and
                        (5 <= visit["minutes"] <= 10 if timed else visit["minutes"] == 0),
                        f"Invalid trip {trip} to scene {scene} in {name}")
                if trip == 2:
                    require(pair[0]["after"] == visit["before"] and pair[0]["updates"] < visit["updates"],
                            f"Missing activity between the two visits to scene {scene} in {name}")
                pair.append(visit)
        if name == "game-out-and-back":
            left, right, west, east = [data.pop("travel_roof_"+k, -1)
                                      for k in ("left", "right", "west", "east")]
            require(0 < left and 0 < right and left+right <= 1650 and
                    1700 <= west <= 2500 and 1700 <= east <= 2500, "Missing wide roof movement")
        require(not data, f"Extra outing fields in {name}")
    return result


def return_letters(tests, *, current=True):
    """Each visit saves a sender-specific page and reopens without replay."""
    from native_code_inventory import ACTORS
    camera_fields = {"letter_camera_paths": (1 << 20)-1, "letter_camera_changes": 40,
                     "letter_camera_writes": 0}
    has_trip = current or any(any(k.startswith("letter_trip_") for k in t.get("observations", {}))
                              for t in tests.values())
    has_camera = has_trip or any(camera_fields.keys() & t.get("observations", {}).keys() for t in tests.values())
    if not has_camera and not any("letter_paths" in t.get("observations", {}) or
                               t.get("observations", {}).get("route_profile") == 61 for t in tests.values()):
        return {}
    summary = {}
    for reader, actor in enumerate(ACTORS):
        name = f"game-{actor.lower()}-room-letters"
        r = tests.get(name)
        if not r or r["state"] != "passed":
            continue
        programs = ["post-profile-tests.exe"] + (["room-contact-tests.exe"] if actor == "Toro" else [])
        require(r["programs"] == programs and r["scripts"] == ["test_room_continuity.py"],
                f"Unexpected return-letter runner for {actor}")
        obs = r["observations"]
        expected = {"route_profile": 61, "letter_paths": (1 << 20)-1, "letter_senders": 5,
                    "letter_saves": 20, "letter_restarts": 20}
        if has_camera:
            expected.update(camera_fields)
        if has_trip:
            expected.update(letter_trip_sender=(reader+1) % 5, letter_trip_scene=(12, 19, 3, 16, 11)[reader])
            require(all(type(obs.get(k)) is int and 1 <= obs[k] <= 1294
                        for k in ("letter_trip_away", "letter_trip_home")),
                    f"Missing activity after {actor}'s letter")
        require(all(type(obs.get(k)) is int and obs[k] == n for k, n in expected.items()),
                f"Missing day-four letter outcomes for {actor}")
        dispatches = obs.get("letter_dispatches")
        hits, extra = obs.get("route_commands"), obs.get("additional_commands")
        require(all(type(k) is int for k in (hits, extra, dispatches)) and
                0 <= extra <= hits <= dispatches and hits > 0 and dispatches >= 20,
                f"Invalid day-four letter commands for {actor}")
        summary[actor] = {"paths": obs["letter_paths"], "commands": hits, "additional": extra}
        if has_camera:
            summary[actor]["camera"] = obs["letter_camera_paths"]
        if has_trip:
            summary[actor]["trip"] = {k: obs["letter_trip_"+k] for k in ("sender", "scene", "away", "home")}
    return summary


def attention_contacts(tests, *, current=True):
    """Match the two region samples for each room, action and companion."""
    from native_code_inventory import ACTORS
    case = tests.get("game-room-talk-state")
    if not case or case.get("state") != "passed":
        return {}
    fields = case["observations"]
    if not current and not any("_attention_" in key for key in fields):
        return {}
    require(case["programs"] == ["room-talk-state-tests.exe"] and case["scripts"] == ["test_room_text.py"],
            "Unexpected attention runner")
    result = {}
    for actor in ACTORS:
        prefix = actor.lower()+"_attention_"
        require(type(fields.get(prefix+"commands")) is int and fields[prefix+"commands"] == 3 and
                type(fields.get(prefix+"additional")) is int and 0 <= fields[prefix+"additional"] <= 3,
                f"Missing attention script for {actor}")
        result[actor] = {}
        for route in ("home_talk", "home_lesson", "roof_talk", "roof_lesson"):
            stem = prefix+route+"_"
            expected = {"shown": 0x7ffe, "walk": 0x3332, "turn": 0x4ccd, "returned": 14}
            require(all(type(fields.get(stem+k)) is int and fields[stem+k] == v
                        for k, v in expected.items()), f"Incomplete attention results for {actor} {route}")
            result[actor][route] = tuple(fields[stem+k] for k in ("shown", "walk", "turn"))
    return result


def posture_results(tests, *, current=True):
    """Match the two mood readings per target with the source GAME23 switch."""
    test = tests.get("game-room-timed-actions")
    if not test or test.get("state") != "passed":
        return {}
    values = test["observations"]
    if not current and not values:
        return {}
    require(test["programs"] == ["post-profile-tests.exe"] and test["scripts"] == [],
            "Unexpected room posture runner")
    return check_posture_fields(values)


def check_posture_fields(values):
    from native_code_inventory import ACTORS
    results = {}
    for position, row in enumerate(((1, 1, 0, 0), (1, 1, 144, 144), (0, 0, 0, 0), (1, 147, 1, 145),
                                    (1, 151, 1, 151), (1, 152, 1, 152), (0, 0, 0, 0), (146, 146, 146, 1))):
        for target, choice in zip((0, 1, 3, 7), row, strict=True):
            results[f"pose_{position}_{target}_0"] = choice
            results[f"pose_{position}_{target}_5"] = 150 if choice == 146 else choice
        results[f"pose_{position}_interrupt"] = 0 if position in (2, 6) else 255
    for actor, moving in zip(ACTORS, (28, 13, 18, 22, 28), strict=True):
        for target in (3, 7):
            results[f"{actor.lower()}_walk_to_{target}"] = moving
    require(all(type(values.get(k)) is int and values[k] == v for k, v in results.items()),
            "Missing room posture outcome or walk length")
    return {k: values[k] for k in results}


def gift_replies(tests, *, current=True):
    """Check both answers and the identity branch for each receipt."""
    from native_code_inventory import ACTORS
    case = tests.get("game-room-talk-state")
    if not case or case.get("state") != "passed":
        return {}
    fields = case["observations"]
    if not current and not any("_gift_reply_" in key for key in fields):
        return {}
    receipts = gift_exchanges(tests)
    summary = {}
    expected = {"new": (0, 0), "known": (601, 1), "alias": (602, 13), "renamed": (602, 0),
                "different": (0, 0), "absent": (0, 0)}
    for actor in ACTORS:
        summary[actor] = []
        for seat, receipt in enumerate(receipts[actor]):
            results = {}
            for history, (row, column) in {**expected, "single": ((601, 1) if seat else (0, 0))}.items():
                stem = f"{actor.lower()}_gift_reply_{seat}_{history}_"
                values = tuple(fields.get(stem+key) for key in ("row", "field", "visits", "answers"))
                require(all(type(value) is int for value in values) and
                        values == (row, column, 2 if row else 0, 3),
                        f"Wrong {actor} gift reply for seat {seat+1} and {history} card")
                results[history] = (*values, receipt[2])
            summary[actor].append(results)
    return summary


def gift_exchanges(tests, *, current=True):
    """Read the wheel stop, receipt and script counts for each local seat."""
    from native_code_inventory import ACTORS
    case = tests.get("game-room-talk-state")
    if not case or case.get("state") != "passed":
        return {}
    fields = case["observations"]
    if not current and not any("_gift_first_" in k or "_gift_second_" in k for k in fields):
        return {}
    require(case["programs"] == ["room-talk-state-tests.exe"] and case["scripts"] == ["test_room_text.py"],
            "Unexpected gift exchange runner")
    totals = {"gift_returns": 10, "gift_actors": 5, "moved_slots": 5, "gift_views": 12,
              "nonzero_receipts": 2, "view_events": 24}
    require(all(type(fields.get(k)) is int and fields[k] == n for k, n in totals.items()),
            "Missing gift announcements, swaps or viewer dismissals")
    summary = {}
    awards = ((113, 16), (100, 18), (114, 14), (111, 17), (98, 19))
    for actor, pair in zip(ACTORS, awards, strict=True):
        summary[actor] = []
        for seat, expected in zip(("first", "second"), pair, strict=True):
            prefix = f"{actor.lower()}_gift_{seat}_"
            hits, extra = fields.get(prefix+"commands"), fields.get(prefix+"additional")
            require(type(hits) is int and type(extra) is int and 0 <= extra <= hits and hits > 0,
                    f"Missing {actor} gift trace in the {seat} seat")
            item, ticks = fields.get(prefix+"item"), fields.get(prefix+"ticks")
            require(type(item) is int and item == expected and type(ticks) is int and
                    ticks == (232 if seat == "first" else 239),
                    f"Wrong {actor} gift or stop time in the {seat} seat")
            summary[actor].append((hits, extra, item, ticks))
    return summary


def opening_presents(tests, *, current=True):
    """Keep the first inventory visit separate from later outings and visitors."""
    from native_code_inventory import ACTORS
    record = tests.get("game-room-talk-state")
    if not record or record["state"] != "passed":
        return {}
    obs = record["observations"]
    if not current and not any("opening_" in k or "_arrival_gift_" in k for k in obs):
        return {}
    require(record["programs"] == ["room-talk-state-tests.exe"] and record["scripts"] == ["test_room_text.py"],
            "Unexpected opening gift runner")
    require(type(obs.get("opening_gift_choices")) is int and obs["opening_gift_choices"] == 25,
            "Incomplete first gift choices")
    summary = {}
    for actor in ACTORS:
        name = actor.lower()
        mask = obs.get(name+"_opening_paths")
        lines = obs.get(name+"_opening_lines")
        hits = obs.get(name+"_arrival_gift_commands")
        extra = obs.get(name+"_arrival_gift_additional")
        require(type(mask) is int and mask == (1 << 20)-1 and type(lines) is int and
                lines == (30 if actor == "Inu" else 20), f"Incomplete first gift outcomes for {actor}")
        require(type(hits) is int and type(extra) is int and 0 <= extra <= hits and hits > 0,
                f"Incomplete opening script trace for {actor}")
        summary[actor] = {"paths": mask, "lines": lines, "commands": hits, "additional": extra}
    return summary


# Completed paths per post-interview callback, in the installed table's order.
# 1 is a statement, 2 a single question and 4 two successive questions.
PARTNER_WIDTHS = {
    "Toro": "222222222222222222422222222222222222222222442224",
    "Robo": "2222222212122211222111111111111111112111",
    "Usagi": "224222212222222222222222222222222",
    "Inu": "1122111111111111111111111111124",
    "Kaeru": "111111111111111111211211111224",
}


# Additional inputs to the same partner topics. Preserve the native test
# order. Results are reaction addresses, except for Toro's dictionary rows.
# Zero means no group-specific reaction was due after a completed return.
GUEST_PROFILE_CASES = (
    (0, "birthday", 39, 0x78792, (0, 0, 0x78883, 0)),
    (0, "description", 43, 0x7827A, (64, 152, 91) * 2),
    (1, "birthday", 18, 0x59132, (0, 0x5930C, 0x59202, 0x5922C, 0x59202, 0x5922C)),
    (1, "gender", 0, 0x5A3C8, (0x5A4E8, 0x5A4C4)),
    (1, "gender", 1, 0x5A273, (0x5A397, 0x5A364)),
    (1, "robot", 36, 0x582E1, (0x583D7,) * 3),
    (1, "robot", 37, 0x581F0, (0x582BD,) * 4),
    (2, "blood", 0, 0x5DC1F, (0x5DCE0, 0x5DD36, 0x5DD5C, 0x5DD0C, 0)),
    (2, "birthday", 1, 0x5D9B3, (0, 0, 0x5DB6C, 0)),
    (3, "blood", 27, 0x616DB, (0x61796, 0x617F8, 0x61828, 0x617C6, 0)),
    (3, "birthday", 29, 0x612A1, (0, 0, 0x61388, 0)),
    (3, "score", 28, 0x6141B, (0x615B7, 0x615B7, 0x6160F, 0x6160F, 0x6165A, 0x6165A)),
    (3, "gender", 26, 0x61852, (0x618C3, 0x618D6)),
    (4, "blood", 27, 0x5FD68, (0x5FE3A, 0x5FEF4, 0x5FF35, 0x5FE92, 0)),
    (4, "birthday", 28, 0x5FB0D, (0, 0, 0x5FCB6, 0)),
    (4, "gender", 3, 0x615A0, (0x6161B,) * 2),
    (4, "gender", 9, 0x60ED0, (0x61006,) * 2),
    (4, "gender", 11, 0x60D02, (0x60DA7,) * 2),
    (4, "gender", 15, 0x609CD, (0x60A44,) * 2),
    (4, "gender", 25, 0x60010, (0x600CB,) * 2),
)


def guest_profile_cases():
    actors = list(PARTNER_WIDTHS)
    for actor, group, rank, body, results in GUEST_PROFILE_CASES:
        name = actors[actor]
        width = int(PARTNER_WIDTHS[name][rank])
        inputs = {"score": (20, 29, 30, 59, 60, 99), "gender": (1, 2)}.get(group, range(len(results)))
        key = f"guest_profile_{name.lower()}_{rank}"
        yield key, name, actor, group, rank, body, width, tuple(zip(inputs, results, strict=True))


def directed_questions(tests, *, current=True):
    """Each actor and recipient has 20 ending pairs, six discards and two recoveries."""
    record = tests.get("game-room-talk-state")
    if not record or record["state"] != "passed":
        return {}
    fields = {k: v for k, v in record["observations"].items() if k.startswith("directed_questions_")}
    if not fields and not current:
        return {}
    require(record["programs"] == ["room-talk-state-tests.exe"] and record["scripts"] == ["test_room_text.py"],
            "Unexpected directed question test")
    expected = {f"directed_questions_{actor}_{card}": (1 << 28) - 1
                for actor in range(5) for card in (601, 602)}
    require(fields == expected and all(type(n) is int for n in fields.values()),
            "Missing directed question results")
    return fields


def lesson_selectors(tests, *, current=True):
    """These bits describe the direct selector only, never ordinary reachability."""
    from room_outing_cases import subtype_cases

    record = tests.get("game-room-talk-state")
    if not record or record["state"] != "passed":
        return {}
    fields = {k: v for k, v in record["observations"].items() if k.startswith("lesson_selector_")}
    if not fields and not current:
        return {}
    require(record["programs"] == ["room-talk-state-tests.exe"] and record["scripts"] == ["test_room_text.py"],
            "Unexpected lesson selector test")
    expected = {key: (1 << len(cases)) - 1 for key, *_, cases in subtype_cases()}
    require(fields == expected and all(type(n) is int for n in fields.values()),
            "Missing lesson selector results")
    return fields


def guest_profile_replies(tests, *, current=True):
    """Match additional card cases only to a complete local partner sweep."""
    record = tests.get("game-room-talk-state")
    if not record or record["state"] != "passed":
        return {}
    obs = record["observations"]
    fields = {k: v for k, v in obs.items() if k.startswith("guest_profile_")}
    if not fields and not current:
        return {}
    require(record["programs"] == ["room-talk-state-tests.exe"] and record["scripts"] == ["test_room_text.py"],
            "Unexpected guest card test")
    partner_replies(tests)
    expected = {key: (1 << (width * len(cases))) - 1
                for key, _, _, _, _, _, width, cases in guest_profile_cases()}
    require(fields == expected and all(type(n) is int for n in fields.values()),
            "Missing guest card replies")
    return fields


def partner_replies(tests, *, current=True):
    """Keep local partner conversations separate from unanswered requests."""
    record = tests.get("game-room-talk-state")
    if not record or record["state"] != "passed":
        return {}
    obs = record["observations"]
    fields = {k: v for k, v in obs.items() if k.startswith("interview_")}
    if not current and not fields:
        return {}
    expected = {}
    for actor, widths in PARTNER_WIDTHS.items():
        key = "interview_" + actor.lower()
        for width in (1, 2, 4):
            expected[key + "_" + str(width)] = sum(1 << i for i, n in enumerate(widths) if n == str(width))
    require(fields == expected and all(type(n) is int for n in fields.values()) and obs.get("partner_topics") == 182,
            "Incomplete partner menu coverage")
    return {actor: [int(width) for width in widths] for actor, widths in PARTNER_WIDTHS.items()}


# Two exact JSON integers per calendar row. The path count includes
# the first run. Each further run takes one untried edge at a witnessed site.
CALENDAR_COUNTS = (
    ("path", (("entry", 20), ("paths", 12), ("sites", 10), ("arrived", 10))),
    ("edge", (("labels", 10), ("expired", 10), ("draws", 12), ("lookups", 12), ("edits", 8))),
)

# Actor, row count and digest of the ordered, unpacked counters. The runner
# separately compares each callback with the corresponding script table.
CALENDAR_SERIES = {
    "Toro": (141, "9d0eec37ff675d7be9658bf9f625d67eaaa5fdddb8d7238edda4ddca3af5b6ef"),
    "Robo": (113, "5f88f371b2894c4c0fc669b438fa2d532eba6b1efb3543262f418dbf2c676d90"),
    "Usagi": (124, "3bfe6cc645bd31e758abe3dbd5ac43c1235aeedc10a477ff42e92f8c636e4baa"),
    "Inu": (135, "a00e96b84d27276e39313ece0152088cc38ec3c3fa57e8970017c1c924562b0a"),
    "Kaeru": (113, "db9a5ec4652b481d38223b01974c065c417b03b50fd7271bef36b9e104bc2b9d"),
}


# The first visit has one extra bit to distinguish a refusal before any
# decision from a direct return. Both values fit in exact JSON numbers.
INITIAL_COUNTS = (("path", (("declined", 1),) + CALENDAR_COUNTS[0][1]), CALENDAR_COUNTS[1])
INITIAL_SERIES = {
    "Toro": (141, "2b87d62bf2d4dd1b95c4f937bb57dac8132775acaff05690654b3df1995d7f70"),
    "Robo": (113, "0da7dcbf8763474adee5fcdf1c33ebcaf7ba7f9671e06b2b8405b0357ae4d9da"),
    "Usagi": (124, "b22b15bacb10ec8578661d8d9d07bfc600e9287ebc9499633926b871e0f3fe80"),
    "Inu": (135, "580b88743dafcb68284d228116764bec339946f4861d309638b55994deb2c7b2"),
    "Kaeru": (113, "e283808e1204f8c09d09571cf20b9f415c3b7f4a9981ec04e2bca6be1b56589a"),
}


def calendar_words(index, *, initial=False, **counts):
    prefix = "first_visit" if initial else "visit"
    row = {}
    for kind, fields in (INITIAL_COUNTS if initial else CALENDAR_COUNTS):
        packed = 0
        for key, width in fields:
            value = counts[key]
            require(type(value) is int and 0 <= value < 1 << width, f"Bad calendar {key} at {index}")
            packed = (packed << width) | value
        row[f"{prefix}_{kind}_{index}"] = packed
    return row


def calendar_decisions(tests, *, current=True, initial=False):
    """Retain positions even if two rows call the same procedure."""
    prefix = "first_visit_" if initial else "visit_"
    layout = INITIAL_COUNTS if initial else CALENDAR_COUNTS
    series = INITIAL_SERIES if initial else CALENDAR_SERIES
    result = {}
    visits = {name: {k: v for k, v in test.get("observations", {}).items() if k.startswith(prefix)}
              for name, test in tests.items() if name.endswith("-catalog")}
    if not current and not any(visits.values()):
        return result
    for actor, (length, expected) in series.items():
        name = f"game-{actor.lower()}-catalog"
        if tests.get(name, {}).get("state") != "passed":
            continue
        records = visits[name]
        require(len(records) == len(layout) * length, f"Incomplete {actor} calendar")
        rows = []
        for i in range(length):
            row = {}
            for kind, fields in layout:
                value = records.get(f"{prefix}{kind}_{i}")
                require(type(value) is int and value >= 0, f"Invalid {actor} calendar at {i}")
                for key, width in reversed(fields):
                    value, row[key] = divmod(value, 1 << width)
                require(not value, f"Extra bits in {actor} calendar at {i}")
            rows.append(row)
        keys = [field for _, fields in layout for field, _ in fields]
        require(digest([[r[k] for k in keys] for r in rows]) == expected,
                f"Unexpected {actor} calendar outcomes")
        result[actor] = rows
    return result


# Low bits in the mask select two people and an activity. The high bit
# selects the first card interview. Entries use zero-based script positions.
CALENDAR_INPUTS = {
    0: {
        117: (0x86AAD, "4acc3d0f2dcb1f7aa3e3e012267b4d848e9a446f1c8ffac0b1fb6a218a8a3267"),
        118: (0x86CD6, "235d68faff6f8bd85d4f9561f8225bf4a7f8d54edca6021cc38cae6244d44ccb"),
        123: (0x8771A, "79b5af0b3be9dbf92d0aad04a02c93f197b53df3de06aab2ff8364d502e8bc2a"),
        127: (0x87E61, "e7eb72ff43351ea6088da92ed913127538333344b7ca4d344a0b60039b157adb"),
        128: (0x880E8, "9f34d79ab5465e3e8e47dc7911cb4068aeaaacb695359ff29237b0d2d7b6f7d1"),
        131: (0x8889E, "6ab15777ea28a4b4c113451d60c0160b2298f5ebe3e667dbed293ed167d9e9d2"),
    },
    2: {
        15: (0x506BB, "6129b14436fb445fd1fa34470c1d1c86a5e602b8425e900b7c7267213949375b"),
    },
}


def toro_calendar_words(tests, *, current=True):
    """Require the words from both replies before reporting either calendar event."""
    test = tests.get("game-toro-catalog", {})
    if test.get("state") != "passed":
        return {}
    fields = {k: v for k, v in test.get("observations", {}).items() if k.startswith(("layers_", "song_"))}
    if not fields and not current:
        return {}
    require(test["programs"] == ["room-talk-state-tests.exe"] and test["scripts"] == ["test_room_text.py"],
            "Unexpected calendar word tests")
    expected = {}
    for case in range(3):
        for answer in ((1,) if case == 0 else (1, 2)):
            key = f"layers_{case}_{answer}"
            expected[key + "_body"] = (0, 60, 164)[case]
            expected[key + "_garment"] = 163 if case else 0
    for case in range(5):
        for answer in ((1,) if case < 2 else (1, 2)):
            key = f"song_{case}_{answer}"
            expected[key + "_first"] = (0, 0, 77, 77, 164)[case]
            expected[key + "_second"] = (0, 0, 107, 107, 165)[case]
            expected[key + "_song"] = 163 if case >= 2 else 0
    require(fields == expected and all(type(value) is int for value in fields.values()),
            "Incorrect or incomplete calendar words")
    return fields


def calendar_inputs(tests, *, current=True):
    """Match the household choices, including the path counts on a refusal."""
    from native_code_inventory import ACTORS

    counters = {actor: {k: v for k, v in tests.get(f"game-{actor.lower()}-catalog", {})
                       .get("observations", {}).items() if k.startswith("calendar_input_")} for actor in ACTORS}
    if not current and not any(counters.values()):
        return {}
    results = {}
    for number, name in enumerate(ACTORS):
        test = tests.get(f"game-{name.lower()}-catalog", {})
        if test.get("state") != "passed":
            continue
        required = CALENDAR_INPUTS.get(number, {})
        source = counters[name]
        require(len(source) == 16 * len(required), f"Invalid {name} household coverage")
        if not required:
            continue
        results[name] = {}
        for index, (entry, expected) in required.items():
            ordered = []
            outcomes = []
            for mask in range(16):
                value = source.get(f"calendar_input_{index}_{mask}")
                require(type(value) is int and 0 <= value < 1 << 30,
                        f"Invalid {name} calendar counters at {index}/{mask}")
                labels, rest = divmod(value, 1024 * 1024)
                sites, direct = divmod(rest, 1024)
                paths = direct or 1
                ordered.append([mask, paths, direct, int(not direct), sites,
                                sites + paths - 1, labels, labels // 2])
                outcomes.append(direct)
            require(digest(ordered) == expected, f"Changed {name} calendar response at {index}")
            results[name][index] = dict(entry=entry, direct=outcomes)
    return results


# Rows, queries, empty results, eight-slot overflows, retired rows, and
# the fingerprint of child counts in original row order per test birthday.
CALENDAR_SELECTORS = (
    (118, 1277, 394, 15, 115, "f8e01e11b95a7cd97c254ae1733b533922a900ed8d2f3d73e98ef1a7d7c5eca3"),
    (72, 4034, 383, 16, 64, "eccd69b25232e101bc78f9d7e6dc3b6abea70f02f65013a2927b97ac22db3e5a"),
    (102, 1261, 394, 20, 99, "16241df722cc06446c3cb95af35ed42e8b687a16b262ddaf5c3ddafd793a7e6b"),
    (113, 1274, 394, 28, 110, "57bc1266b6fd31662861f36d3c2d09f2b7f25fd9bcd6743aa2cb8a8b89eee1a0"),
    (90, 1254, 394, 20, 87, "c1f5c5baa7218913bd7aa4670f7df12800e11f695385a505f9ae08364eb2ad0b"),
)


def selector_counters(actor, rows):
    """Use one small integer per entry for its row, child index, row width and pick count."""
    count, queries, empty, _, retired, fingerprint = CALENDAR_SELECTORS[actor]
    require(len(rows) == count and sum(len(r) == 1 for r in rows) == retired
            and all(1 <= len(r) <= 15 for r in rows), "Invalid calendar selector layout")
    result = {}
    for i, row in enumerate(rows):
        for j, picks in enumerate(row):
            require(type(picks) is int and 0 < picks < 256 and (len(row) > 1 or picks == 1),
                    "Missing calendar selection or repeated direct row")
            result[f"calendar_pick_{len(result)}"] = (i << 16) | (j << 12) | (len(row) << 8) | picks
    raw = " ".join(",".join(map(str, row)) for row in rows)
    require(sum(map(sum, rows)) == queries - empty
            and hashlib.sha256(raw.encode("ascii")).hexdigest() == fingerprint, "Calendar selection counts changed")
    return result


# Test calendar: January 1 with a January 1 birthday. Each row gives the
# introduction frame and both actual contacts in order. The fields are the
# zero-based calendar position, callback, revealed message, distinct sites,
# replies, next activity and first frame of that activity.
NEW_YEAR_CONTACTS = (
    (1572, (0, 0x7D9CF, 0x7DA19, 10, 1, 345, 2895), (1, 0x7DB60, 0x7DB81, 7, 1, 408, 3893)),
    (2178, (0, 0x5C2F6, 0x5C317, 6, 1, 373, 2982), (1, 0x5C3CE, 0x5C3DA, 9, 1, 345, 4831)),
    (1223, (37, 0x533D5, 0x5343C, 17, 3, 421, 2631), (0, 0x52BD2, 0x52BF3, 46, 2, 345, 6442)),
    (1437, (0, 0x5733B, 0x57367, 8, 0, 420, 2471), (1, 0x57477, 0x5747F, 14, 0, 408, 3459)),
    (1384, (39, 0x585E5, 0x585ED, 5, 0, 420, 2874), (0, 0x58561, 0x58582, 5, 0, 342, 3421)),
)


def new_year_counters(actor):
    intro, *contacts = NEW_YEAR_CONTACTS[actor]
    out = {"introduction": intro}
    for i, row in enumerate(contacts, 1):
        for tag, value in zip(("position", "topic", "message", "sites", "replies", "activity", "frame"), row):
            out[f"{tag}_{i}"] = value
    return out


# Names follow PostProfile's switch on the physical BOOT menu result.
MENU_RESULTS = (
    ("Teach a word", "teaching"), ("Return home", "return_home"), ("Go out", "outing"),
    ("Friends", "notebook"), ("Word memo", "notebook"), ("Items", "inventory"),
    ("Picture diary", "notebook"), ("Memories", "notebook"), ("Introductions", "friends_action"),
    ("Exchange cards", "friends_action"), ("Shiritori", "friends_action"), ("Exchange gifts", "friends_action"),
    ("Unused", "none"), ("Options", "options"), ("Save", "save_request"),
    ("Return to title", "save_request"), ("Previous resident", "departed_action"),
)


def menu_slots():
    """Enumerate physical entries, including rows hidden in the current room."""
    from package_room_menu import menu_tables

    layouts, primary, follow = menu_tables()
    for flags in range(16):
        away, archive, mounted, restricted = (bool(flags & bit) for bit in (1, 2, 4, 8))
        for row, columns in enumerate(layouts[restricted]):
            for column, code in enumerate(columns):
                if code < 0:
                    continue
                reason = ""
                if code == 1 and not away:
                    reason = "Already at home"
                elif code == 2 and away:
                    reason = "Already away"
                elif code == 7 and not (archive or restricted):
                    reason = "No previous profile"
                elif code == 14 and not mounted:
                    reason = "Storage unavailable"
                title, owner = MENU_RESULTS[code]
                later = follow[code] if primary[code] in (0x237C0, 0x23834) else 0
                yield dict(flags=flags, row=row, column=column, result=code, title=title, owner=owner, skip=reason,
                           primary=primary[code], secondary=later, step=2 if later else 1)


def menu_repeat_count(flags):
    # Three during the main opening, then three per submenu except for
    # System without storage. There the second downward repeat must stop.
    return 3 + (2 if flags & 8 else 3) * 3 - int(not flags & 4)


def menu_button_routes(layout):
    """All ready cursor positions. Target order is Up, Down, Left, Right, Cross, Circle."""
    contexts, submenus = {}, set()
    for slot in layout:
        flags, row = slot["flags"], slot["row"]
        if slot["column"]:
            submenus.add((flags, row))  # Physical layout, before applying eligibility.
        if not slot["skip"]:
            contexts.setdefault(flags, {}).setdefault(row, []).append(slot)
    # Keep physical row and column numbers when travel, archive or save is hidden.
    # 0..6 main rows, 7..34 submenu cells, 35..51 command results, 52 cancel.
    for flags, choices in contexts.items():
        rows = list(choices)
        for i, row in enumerate(rows):
            items = choices[row]
            cells = [7 + 4*row + item["column"] for item in items] if (flags, row) in submenus else []
            right = cells[0] if cells else row
            confirm = cells[0] if cells else 35 + items[0]["result"]
            yield flags, row, (rows[i-1], rows[(i+1) % len(rows)], 52, right, 52, confirm)
            for j, cell in enumerate(cells):
                yield flags, cell, (cells[j-1], cells[(j+1) % len(cells)], row, cell, row, 35 + items[j]["result"])


def menu_button_counts(routes):
    counters = Counter()
    for flags, start, ends in routes:
        key = f"buttons_{flags}_{start}"
        require(key not in counters and len(ends) == 6 and all(0 <= n <= 52 for n in ends),
                "Invalid or duplicate room menu position")
        # Six six-bit targets fit exactly in a JavaScript number.
        counters[key] = sum(target << (6*i) for i, target in enumerate(ends))
        counters["cursor_positions"] += 1
        for target in ends:
            counters["button_checks"] += 1
            if target == 52:
                counters["menu_cancellations"] += 1
            elif target >= 35:
                counters["sent_commands"] += 1
            elif start == target:
                counters["unchanged_positions"] += 1
            elif start < 7 <= target:
                counters["submenu_opens"] += 1
            elif target < 7 <= start:
                counters["parent_returns"] += 1
            else:
                counters["cursor_moves"] += 1
    return dict(counters)


def menu_counts(*, buttons=True):
    counters = dict(contexts=16, selections=172, full=104, restricted=68, results=16)
    if buttons:
        counters.update(menu_button_counts(menu_button_routes(menu_slots())))
    for flags in range(16):
        counters[f"repeats_{flags}"] = menu_repeat_count(flags)
    for slot in menu_slots():
        if not slot["skip"]:
            key = "pick_{flags}_{row}_{column}_{result}_{owner}".format(**slot)
            counters[key] = slot["step"]
    return counters


# Game bit order. The middle column is the Windows button word, the
# last column the raw word consumed by the controller poll at 52DE4.
CONTROLLER_BUTTONS = (
    ("D-pad up", 0x0001, 0x0010), ("D-pad down", 0x0002, 0x0040),
    ("D-pad left", 0x0004, 0x0080), ("D-pad right", 0x0008, 0x0020),
    ("B / Circle", 0x2000, 0x2000), ("A / Cross", 0x1000, 0x4000),
    ("Y / Triangle", 0x8000, 0x1000), ("X / Square", 0x4000, 0x8000),
    ("Left shoulder", 0x0100, 0x0100), ("Right shoulder", 0x0200, 0x0200),
    ("Back / Select", 0x0020, 0x0001), ("Start", 0x0010, 0x0008),
)


# Names and virtual keys in the same game bit order as CONTROLLER_BUTTONS.
KEYBOARD_KEYS = (
    ("Up", 0x26), ("Down", 0x28), ("Left", 0x25), ("Right", 0x27),
    ("Enter", 0x0D), ("Esc", 0x1B), ("T", 0x54), ("Tab", 0x09),
    ("L", 0x4C), ("R", 0x52), ("F2", 0x71), ("Space", 0x20),
)


def controller_counts(*, keyboard=True):
    """Expected software coverage, independent of any attached hardware."""
    masks = 1 << 16
    chords = 1 << len(CONTROLLER_BUTTONS)
    aliases = masks // chords
    expected = dict(poll_calls=masks + 6, source_masks=masks, disabled=1, initial=2, retained=4,
                    windows_masks=masks, chords=chords, aliases=aliases, axis_pairs=masks,
                    bins=256, x_first=256, x_last=256, y_first=255, y_last=257, equal_axes=256)
    for bit, (_, host, raw) in enumerate(CONTROLLER_BUTTONS):
        expected.update({f"host_{bit}": host, f"raw_{bit}": raw, f"delivered_{bit}": 1 << bit,
                         f"aliases_{bit}": aliases})
    for mode in ("reset", "missing"):
        expected.update({f"{mode}_held": chords - 1, f"{mode}_neutral": chords, f"{mode}_rearmed": chords})
    if keyboard:
        expected.update(key_orders=20, key_taps=10, key_reset_variants=512,
                        virtual_keys=256, key_bindings=len(KEYBOARD_KEYS), key_chords=chords)
        for bit, (_, key) in enumerate(KEYBOARD_KEYS):
            expected.update({f"key_{bit}": key, f"key_raw_{bit}": CONTROLLER_BUTTONS[bit][2],
                             f"key_game_{bit}": 1 << bit, f"key_chords_{bit}": chords // 2})
    return expected


def controller_input(tests, *, current=True):
    test = tests.get("controller-input")
    if not test or test["state"] != "passed":
        return {}
    counts = test.get("observations", {})
    if not current and not counts:
        return {}  # Earlier journals recorded no controller measurements.
    require(test.get("programs") == ["controller-input-tests.exe"] and test.get("scripts") == [],
            "Unexpected controller test runner")
    # A previous report can contain controller results without a keyboard.
    # Do not let a partial keyboard block enter either record format.
    expected = controller_counts(keyboard=current or "key_orders" in counts)
    require(counts == expected and all(type(n) is int for n in counts.values()),
            "Controller evidence is missing or differs from the checked input mapping")
    return counts


# Ordered reports of the first cursor change after a screen handoff.
# The archive regression also runs the replacement test on the copied slot.
FIRST_MOVES = {
    "game-room-menu-matrix": ("post-profile-tests.exe", [], [("menu", i) for i in range(16)]),
    "game-inventory-actions": ("room-inventory-routes-tests.exe", ["test_room_text.py"],
                               [("bag", i) for i in range(4)]),
    "game-readoption": ("room-readoption-tests.exe", ["test_room_readoption.py"],
                        [("options", 0), ("options", 1)]),
    "game-diary-pages": ("post-profile-tests.exe", [], [("diary", i) for i in range(5)]),
    "game-room-memories": ("room-readoption-tests.exe", ["test_room_memories.py"],
                           [("archive", 1), ("archive", 0), ("options", 0), ("options", 1)]),
    "game-room-talk-state": ("room-talk-state-tests.exe", ["test_room_text.py"],
                             [("memo", i) for i in range(3)]),
}


def first_move_ticks(screen, case):
    # The first repeat is due on sample 11 and then every other sample.
    # A reading edit hands back control immediately. All other cases
    # consume ten more direction samples while opening their screen.
    opening = 0 if screen == "memo" and case in (1, 2) else 10
    return tuple(11 - age if age < 11 else 1 + age % 2 for age in range(opening+1, opening+38))


def pack_moves(screen, case, ticks):
    # At most thirteen nibbles per value, exact even in JavaScript.
    require(len(ticks) == 37 and all(type(n) is int and 1 <= n <= 10 for n in ticks),
            "Invalid first-move timings")
    return {f"first_move_{screen}_{case}_{i//13}": int("".join(f"{n:x}" for n in ticks[i:i+13]), 16)
            for i in range(0, 37, 13)}


def first_moves(tests, *, current=True):
    measured = {name: {k: v for k, v in test.get("observations", {}).items() if k.startswith("first_move_")}
                for name, test in tests.items() if test.get("state") == "passed"}
    if not current and not any(measured.values()):
        return []
    require(all(not row or name in FIRST_MOVES for name, row in measured.items()),
            "Unexpected first-move test")
    rows = []
    for name, (program, scripts, cases) in FIRST_MOVES.items():
        if name not in measured:
            continue
        test = tests[name]
        require(test.get("programs") == [program] and test.get("scripts") == scripts,
                f"Wrong runner for {name} input timing")
        expected = {}
        for screen, slot in cases:
            ticks = first_move_ticks(screen, slot)
            expected.update(pack_moves(screen, slot, ticks))
            if screen == "options" and name == "game-room-memories":
                continue  # Verify the repeated test without counting it twice.
            rows.append(dict(test=name, screen=screen, slot=slot, ticks=ticks))
        counts = measured[name]
        require(counts == expected and all(type(n) is int for n in counts.values()),
                f"Missing or incorrect first-move samples in {name}")
    return rows if FIRST_MOVES.keys() <= measured.keys() else []


# Ordered free byte readings on an empty installation. The two owners
# query the same volume at different times. A menu return reuses its result.
TITLE_CAPACITIES = (
    (819200, 819199), (819200, 819200), (819200, 819201), (819200, 0),
    (819200, 4294967296), (819199, 819200), (0, 819199),
)
TITLE_CAPACITY_FIELDS = ("boot_bytes", "menu_bytes", "queries", "boot_warning",
                         "menu_warning", "repeat_warning", "last_panel")


# Rows alternate release and a fresh Circle for each starting menu entry.
# In each row Down is the outer loop, Up is the inner loop. Counter states
# are released, new press, repeat. A changed row consumes Circle.
TITLE_MENU_ACTIONS = (".........", "NNNNNNNNN", ".M.MMMMMM", "CMCMMMMMM",
                      ".MMMMM...", "PMMMMMPPP")
# Index bits from low to high are Right, Left, Circle, Cross.
TITLE_CAROUSEL_ACTIONS = (".RLRARLRBRLRARLR",) * 5
TITLE_ACTION_KEYS = ".MNCPRLAB"


def title_button_rows(counts):
    """Decode measured actions after checking each input combination."""
    rows = {}
    seen = set()
    for where, labels in (("menu", TITLE_MENU_ACTIONS), ("carousel", TITLE_CAROUSEL_ACTIONS)):
        rows[where] = []
        for i, expected in enumerate(labels):
            codes = []
            for j, action in enumerate(expected):
                key = f"button_{where}_{i}_{j}"
                value = counts.get(key)
                require(type(value) is int and value == TITLE_ACTION_KEYS.index(action),
                        f"Unexpected title action for {key}")
                seen.add(key)
                codes.append(TITLE_ACTION_KEYS[value])
            rows[where].append("".join(codes))
    require(seen == counts.keys(), "Extra title button events")
    return rows


def title_buttons(tests, *, current=True):
    test = tests.get("game-title-transition")
    if not test or test["state"] != "passed":
        return {}
    counts = {k: v for k, v in test.get("observations", {}).items() if k.startswith("button_")}
    if not counts and not current:
        return {}
    require(test["programs"] == ["title-transition-tests.exe"] and test["scripts"] == [],
            "Unexpected title input runner")
    return title_button_rows(counts)


# Replacement uses a completed Toro slot in game-readoption and controlled
# profiles in game-title-transition. Keep the two observation sets distinct.
REPLACEMENT_DATES = ((1980, 2, 29, 11), (1999, 12, 31, 9), (2000, 2, 29, 11),
                     (2001, 3, 21, 0), (2024, 9, 22, 5))
REPLACEMENT_KEYS = ("targets", "year", "month", "day", "sign")
NICKNAME_CHANGES = ((0, 4), (1, 3), (0, 2), (0, 4))
PROFILE_FIELDS = dict(mask=127, cursor=0, gender=2, year=1980, month=2, day=29, sign=11, blood=0,
                      actor=1, nickname_bytes=6, player_bytes=3, phone_bytes=3, review=5, slot_intact=1)


def check_returning_players(counts):
    expected = {f"replace_{i}_{key}": value for i, date in enumerate(REPLACEMENT_DATES)
                for key, value in zip(REPLACEMENT_KEYS, (31, *date), strict=True)}
    require(counts == expected and all(type(n) is int for n in counts.values()),
            "Missing saved companion, carousel target or birthday")
    return [{key: counts[f"replace_{i}_{key}"] for key in REPLACEMENT_KEYS}
            for i in range(len(REPLACEMENT_DATES))]


def check_replacement_form(counts):
    expected = {f"replace_{k}": value for k, value in PROFILE_FIELDS.items()}
    for i, (actor, length) in enumerate(NICKNAME_CHANGES):
        expected.update({f"replace_{i}_actor": actor, f"replace_{i}_length": length})
    require(counts == expected and all(type(n) is int for n in counts.values()),
            "Invalid nickname order or incomplete replacement form")
    return {"draft": [[counts[f"replace_{i}_actor"], counts[f"replace_{i}_length"]]
                      for i in range(len(NICKNAME_CHANGES))],
            "fields": {k: counts[f"replace_{k}"] for k in PROFILE_FIELDS}}


# The entrance finishes in a fixed pose for each character. These are
# update counts on the controlled ASC 162 request, not elapsed times.
HALL_FIELDS = ("samples", "commands", "doors", "entry", "held", "release", "requests")
HALL_PATHS = (
    (1485, 63, 204, 182, 934, 1192, 1),
    (1226, 63, 204, 138, 790, 979, 1),
    (1397, 63, 204, 159, 876, 1105, 1),
    (1366, 63, 204, 164, 872, 1101, 1),
    (1485, 63, 204, 182, 934, 1192, 1),
)


# Program, launcher and expected labels for the real input path in each test.
# The shared archive runner opens another profile draft during its read check.
FOCUS_ROUTES = {
    "game-room-talk-state": ("room-talk-state-tests", "test_room_text",
                             ("lesson rows 19 probes 48 cursor 18",)),
    "game-word-long-history": ("room-conversion-history-tests", "test_room_text",
                               ("keyboard boards 2 bytes 2",)),
    "game-inventory-actions": ("room-inventory-routes-tests", "test_room_text",
                               ("gift rows 5 selected 9 retained 1",)),
    "game-room-memories": ("room-readoption-tests", "test_room_memories",
                           ("archive slot 10 copies 2", "draft mask 127 down 1")),
    "game-readoption": ("room-readoption-tests", "test_room_readoption",
                        ("draft mask 127 down 1",)),
    "room_input_gate": ("room_input_gate-tests", None,
                        ("options held 2 restored 1", "options held 3 restored 1")),
    **{f"game-{actor}-vocabulary-capacity": (
        "room-talk-state-tests", "test_room_text",
        (f"memo actor {index} rows 437 probes 1783 row 165",))
       for index, actor in enumerate(("toro", "robo", "usagi", "inu", "kaeru"))},
}


def focus_fields(rows):
    result = {}
    for i, line in enumerate(rows):
        section, *pairs = line.split()
        for label, value in zip(pairs[::2], pairs[1::2], strict=True):
            result[f"focus_{section}_{i}_{label}"] = int(value)
    return result


# Owner-specific probes are validated even when their traces add no new
# direction. Actual branch and return totals come only from the VM masks.
RATING_TEST = "game-toro-lesson-categories"
RATING_PROBES = {
    RATING_TEST: (
        ("Starting preference actor 0 opinions 12 final 1 fallback 17",
         {"choice_opinions": 12, "choice_fallback": 17}),
        ("Toro starting ratings 30 rank 914 last 1 retry 1",
         {"choice_starting": 30, "choice_rank": 914, "choice_retry": 1}),
    ),
    "game-robo-lesson-categories": (
        ("Starting preference actor 1 opinions 3 final 1 fallback 3",
         {"choice_opinions": 3, "choice_fallback": 3}),
        ("Robo partner rank 3 confirmed reading picks 0 3 remaining 1 0 next rank 186 direct 2",
         {"choice_partner_rank": 3, "choice_partner_lo": 0, "choice_partner_hi": 3,
          "choice_partner_before": 1, "choice_partner_after": 0, "choice_partner_reused": 2}),
        ("Robo inherited reading rank 186 during draw 0 after rejection 1 direct 1",
         {"choice_inherited_during": 0, "choice_inherited_after": 1, "choice_inherited_direct": 1}),
    ),
    "game-toro-invitation-answers": (
        ("Toro title replies 10 notes 8 early 2 cancelled 1 declined 1",
         {"choice_title": 10, "choice_notes": 8, "choice_early": 2,
          "choice_cancel": 1, "choice_decline": 1}),
    ),
}


# The registration checks run after the original ordered list comparison.
# They are paired positive and negative probes, outside the reference corpus.
CONNECTION_COUNTS = dict(queries=13399, candidates=80244, joins=6326, pairs=506, negative=410)
GRADED_COUNTS = dict(graded_endings=2, graded_live_pairs=1, graded_restored_pairs=1)


def checked_grammar(tests, *, current=True):
    for name, row in tests.items():
        values = row.get("observations", {})
        graded = any(key.startswith("graded_") for key in values)
        if name != "game-word-connections" or row.get("state") != "passed":
            require(not graded, f"Unexpected graded endings in {name}")
            continue
        if not current and not graded:
            continue
        require(row.get("programs") == ["room-conversion-history-tests.exe"] and row.get("scripts") == [],
                "Unexpected word connection runner")
        require(values == CONNECTION_COUNTS | GRADED_COUNTS and all(type(n) is int for n in values.values()),
                "Missing or inconsistent graded ending checks")


def rating_fields(name):
    return {k: v for _, counts in RATING_PROBES.get(name, ()) for k, v in counts.items()}


def rating_topic(row, *, visited):
    # The original index pins rank 914 to 254D0. Command 16 (254F2)
    # falls through to the decline at 19 or jumps to the success at 52.
    decline, success = (19 << 2) | 2 | visited, (52 << 2) | visited
    require(isinstance(row, str) and re.fullmatch(r"[0-9a-f]{9}", row)
            and row[3:] == f"{decline:03x}{success:03x}", "Wrong starting word returns")
    return int(row[:3], 16)


def check_rating_map(tests, maps):
    """The published union must still contain the lesson's own measured paths."""
    test = tests.get(RATING_TEST, {})
    counts = test.get("observations", {})
    if test.get("state") != "passed" or "choice_starting" not in counts:
        return
    if not maps and "route_profile" not in counts and any(t.get("state") == "failed" for t in tests.values()):
        return  # Failed suites do not build a map.
    record = maps.get("Toro", {}) if isinstance(maps, dict) else {}
    require(isinstance(record, dict), "Missing Toro program")
    returns = record.get("returns", [])
    require(counts.get("route_profile") == 32 and type(counts.get("route_commands")) is int
            and counts["route_commands"] >= 53 and isinstance(returns, list) and len(returns) > 914,
            "Missing lesson trace for rank 914")
    group = rating_topic(returns[914], visited=True)
    branches = record.get("decisions", [])
    packed = record.get("procedures", "")
    require(isinstance(branches, list) and group < len(branches) and branches[group] == "3"
            and isinstance(packed, str) and len(packed) == 9*len(branches),
            "Missing paired starting word decision")
    word = int(packed[9*group:9*group+9], 16)
    route = next(n for n, name, *_ in route_tests("toro") if name == RATING_TEST)
    require((word & 4095) == (3072 | 53) and ((word >> 12) & 1023) == 53 and word & (1 << (28+route)),
            "Incomplete lesson procedure for rank 914")


def checked_ratings(tests, *, current=True):
    verified = {}
    for name, row in tests.items():
        fields = {k: v for k, v in row.get("observations", {}).items() if k.startswith("choice_")}
        if name not in RATING_PROBES:
            require(not fields, f"Unexpected rating measurements for {name}")
            continue
        if row.get("state") != "passed" or (not current and not fields):
            continue
        require(row.get("programs") == ["room-talk-state-tests.exe"] and
                row.get("scripts") == ["test_room_text.py"], f"Wrong rating test for {name}")
        require(fields == rating_fields(name) and all(type(v) is int for v in fields.values()),
                f"Incorrect rating results for {name}")
        verified[name] = fields
    return verified


def selection_focus(tests, *, current=True):
    paths = []
    for name, (program, script, expected) in FOCUS_ROUTES.items():
        test = tests.get(name)
        if not test or test["state"] != "passed":
            continue
        data = {k: v for k, v in test.get("observations", {}).items() if k.startswith("focus_")}
        if not current and not data:
            continue
        require(test["programs"] == [program + ".exe"] and
                test["scripts"] == ([script + ".py"] if script else []),
                f"Unexpected input test owner for {name}")
        require(data == focus_fields(expected) and all(type(v) is int for v in data.values()),
                f"Incorrect input measurements for {name}")
        # The primary row identifies the component. Preserve the two
        # starting ages for Apply and the independent archive read check.
        path = {"name": name, "kind": expected[0].split()[0], "rows": []}
        for i, line in enumerate(expected):
            section, *pairs = line.split()
            path["rows"].append({key: data[f"focus_{section}_{i}_{key}"] for key in pairs[::2]})
        paths.append(path)
    return paths


TITLE_LIGHT_POSES = tuple((actor, tick) for actor in (0, 1) for tick in (160, 4800, 12160))


def check_reflections(observations):
    expected = {"models": 3, "views": 6, "pixels": 384}
    for actor, tick in TITLE_LIGHT_POSES:
        key = f"dance_{actor}_{tick}"
        visible = observations.get(key + "_visible")
        require(type(visible) is int and 500 < visible <= 480*272,
                f"Missing or invalid title pose for actor {actor} at {tick}")
        expected[key + "_visible"] = visible
        expected[key + "_rgb_differences"] = 0
    require(observations == expected and all(type(n) is int for n in observations.values()),
            "Incomplete reflections or unequal title lighting")


def name_key_inventory():
    """BOOT type 1, in keypad order. Each field reuses the same 165 choices."""
    groups = ((5, 5, 21), (5, 4, 20), (5, 4, 20), (5, 6, 22), (5, 2, 10),
              (5, 6, 30), (5, 2, 10), (3, 4, 12), (5, 2, 10), (2, 1, 2), (4, 2, 8))
    rows, counts = [], {}
    for owner in ("player", "toro"):
        for index, (width, height, accepted) in enumerate(groups):
            blanks = width*height - accepted
            rows.append(f"Name keys {owner} group {index} columns {width} rows {height} "
                        f"accepted {accepted} blanks {blanks}")
            counts[f"name_{owner}_{index}_accepted"] = accepted
            counts[f"name_{owner}_{index}_blanks"] = blanks
        rows.append(f"Name keys {owner} disabled_group 11")
        counts[f"name_{owner}_disabled_index"] = 11
    return rows, counts


def check_name_keys(tests, *, current=True):
    test = tests.get("game-reading-editor")
    if not test or test["state"] != "passed":
        return
    found = test.get("observations", {})
    if not current and not found:
        return
    require(test["programs"] == ["reading-editor-tests.exe"] and test["scripts"] == ["test_room_text.py"]
            and found == name_key_inventory()[1] and all(type(n) is int for n in found.values()),
            "Missing name keyboard group or wrong editor runner")


def title_lighting(tests, *, current=True):
    test = tests.get("game-room-reflections")
    if not test or test["state"] != "passed":
        return
    found = test.get("observations", {})
    if not current and not any(k.startswith("dance_") for k in found):
        return
    require(test["programs"] == ["post-profile-tests.exe"] and test["scripts"] == [],
            "Unexpected title lighting runner")
    check_reflections(found)


def hall_camera(tests, *, current=True):
    test = tests.get("game-room-actor")
    if not test or test["state"] != "passed":
        return []
    found = {k: v for k, v in test.get("observations", {}).items() if k.startswith("hall_")}
    if not found and not current:
        return []
    require(test["programs"] == ["cold-room-actor-tests.exe"] and test["scripts"] == [],
            "Unexpected home camera runner")
    expected = {f"hall_{i}_{key}": value for i, row in enumerate(HALL_PATHS)
                for key, value in zip(HALL_FIELDS, row, strict=True)}
    require(found == expected and all(type(v) is int for v in found.values()),
            "Invalid home camera update counts")
    return [{key: found[f"hall_{i}_{key}"] for key in HALL_FIELDS} for i in range(len(HALL_PATHS))]


def title_replacement(tests, *, current=True):
    rows = {}
    for name, program, scripts, validate in (
            ("game-title-transition", "title-transition-tests.exe", [], check_returning_players),
            ("game-readoption", "room-readoption-tests.exe", ["test_room_readoption.py"], check_replacement_form)):
        test = tests.get(name)
        if not test or test["state"] != "passed":
            continue
        found = {k: v for k, v in test.get("observations", {}).items() if k.startswith("replace_")}
        if not found and not current:
            continue
        require(test["programs"] == [program] and test["scripts"] == scripts,
                "Unexpected replacement runner")
        rows[name] = validate(found)
    if len(rows) < 2:
        return {}
    return {"choices": rows["game-title-transition"], **rows["game-readoption"]}


def title_storage(tests, *, current=True):
    """Report each decision only after the actual transition and repeat."""
    test = tests.get("game-title-transition")
    if not test or test["state"] != "passed":
        return []
    found = test.get("observations", {})
    if not current and not found:
        return []
    require(test["programs"] == ["title-transition-tests.exe"] and test["scripts"] == [],
            "Unexpected title storage test runner")
    title_buttons(tests, current=current)
    title_replacement({"game-title-transition": test}, current=current)
    return check_title_storage({k: v for k, v in found.items() if not k.startswith(("button_", "replace_"))})


def check_title_storage(found):
    rows = []
    expected = {"boot_notices": 2, "opening_frames": 319, "menu_notices": 6,
                "notice_pixels": 2369, "carousel_entries": 14}
    for i, (first, second) in enumerate(TITLE_CAPACITIES):
        low = int(second < 800 * 1024)
        checks = first, second, 2, int(first < 800 * 1024), low, low, 3
        row = dict(zip(TITLE_CAPACITY_FIELDS, checks))
        expected.update({f"space_{i}_{key}": value for key, value in row.items()})
        rows.append(row)
    require(expected == found and all(type(value) is int for value in found.values()),
            "Missing title storage check or incorrect free space decision")
    return rows


# Verified states for game-title-clock. Mount rows capture presence at
# boot and just before confirming the menu, not a live check by Continue.
TITLE_MOUNT_FIELDS = ("initial", "variant", "present", "boot_warning", "menu_warning", "room")
TITLE_MOUNTS = (
    (0, 2, 1, 0, 0, 1),  # Arrives during the opening
    (1, 1, 0, 0, 1, 0),  # Disappears before the menu read
    (0, 2, 0, 1, 0, 1),  # Arrives during the warning, withdrawn after validation
)
TITLE_TIMES = ("earlier", "equal", "later")
TITLE_REACHED = ("menu", "carousel", "transition", "room")
TITLE_CLOCK_FIELDS = ("start", "finish", "notices", "reached")
TITLE_CLOCKS = (
    (0, 0, 2, 1), (1, 1, 1, 0), (2, 0, 1, 0), (0, 2, 0, 2), (2, 2, 0, 3),
)


def check_title_changes(counts):
    base = dict(clock_notices=4, changes_before_validation=2, text_pixels=2528,
                cancelled_replacements=1, carousel_entries=1, continues=2, empty_rooms=1)
    group = {}
    for kind, fields, cases in (("mount", TITLE_MOUNT_FIELDS, TITLE_MOUNTS),
                                ("clock", TITLE_CLOCK_FIELDS, TITLE_CLOCKS)):
        group[kind] = []
        for i, values in enumerate(cases):
            row = dict(zip(fields, values))
            base.update({f"{kind}_{i}_{key}": val for key, val in row.items()})
            group[kind].append(row)
    require(counts == base and all(type(value) is int for value in counts.values()),
            "Invalid title mount or clock sequence")
    return group


def title_changes(tests, *, current=True):
    test = tests.get("game-title-clock")
    if not test or test["state"] != "passed":
        return {}
    counts = test["observations"]
    if not current and not any(k.startswith(("mount_", "clock_0_")) for k in counts):
        return {}
    require(test["programs"] == ["post-profile-tests.exe"] and test["scripts"] == ["test_room_readoption.py"],
            "Unexpected title clock runner")
    return check_title_changes(counts)


def menu_dispatch(tests, *, current=True):
    """Admit only selections with both a result and a verified input recipient."""
    test = tests.get("game-room-menu-matrix")
    if not test or test["state"] != "passed":
        return []
    found = test.get("observations", {})
    if not current and not any(k.startswith(("pick_", "repeats_", "buttons_")) for k in found):
        return []
    found = {k: v for k, v in found.items() if not k.startswith("first_move_")}
    buttons = current or any(k.startswith("buttons_") for k in found)
    require(found == menu_counts(buttons=buttons) and all(type(n) is int for n in found.values()),
            "Room menu entries, recipients, button routes or repeat timings changed")
    return list(menu_slots())


# Ordered (scene, ASC, setup) and the independently expanded input counts.
# 0 means the idle walk reached the row. -1 keeps its filter and motion separate.
ACTIVITY_CHECKS = (
    (1523, "f1bb4947b3a2d33a3e2c9567cb9e3258bfb80660f299e589bf5b1342e2779403"),
    (1412, "f99ad83ba899bbff03100b1096ac8d5f9cc7e8bc1f0e31182e5fd3f5212a3bec"),
    (1472, "40c7093e47ac92e23b876f2b84044cba3b2c29e2f6702fe8e521747943083df4"),
    (1481, "ad84eaf343f2bd4bc169072a0828e3fc7e2e852ccfe88aa25ef60443c46e52a2"),
    (1430, "f8815cfa170d4b5d52652a449d7c7231cb7785e8834057ac84a02957eca4832f"),
)
ACTIVITY_APPROACHES = {
    "Toro": (2571, 1631), "Robo": (2296, 1583), "Usagi": (2458, 1589),
    "Inu": (2451, 1619), "Kaeru": (2337, 1587),
}
ACTIVITY_SETUP = (0, 306, 842, 871, 872, 900, 901, -1)
ACTIVITY_RADIX = 20 * 1024 * len(ACTIVITY_SETUP)
ACTIVITY_FILTERS = ("keys", "inputs", "nonempty", "candidates", "longest", "changes")


def pack_activities(entries, filters):
    # Three rows per counter keep all bits exact in a JavaScript number.
    counts = {}
    for i, (scene, command, setup) in enumerate(entries):
        require(0 <= scene < 20 and 1 <= command <= 1024 and setup in ACTIVITY_SETUP,
                "Invalid activity scene, command or setup")
        code = (scene * 1024 + command - 1) * len(ACTIVITY_SETUP) + ACTIVITY_SETUP.index(setup)
        key = f"activity_cells_{i//3}"
        counts[key] = counts.get(key, 0) + code * ACTIVITY_RADIX ** (i % 3)
    for i, values in enumerate(filters):
        counts.update({f"filter_scene_{i}_{name}": n for name, n in zip(ACTIVITY_FILTERS, values, strict=True)})
    return counts


def unpack_activity(code):
    command, index = divmod(code, len(ACTIVITY_SETUP))
    scene, offset = divmod(command, 1024)
    return scene, offset + 1, ACTIVITY_SETUP[index]


# Walking from a prepared position can change a turn into a straight path.
# Keep the observed route for each model, even when all backgrounds agree.
APPROACH_TRACES = {
    "Toro": "3e2187248d32a41b9d8178a753681b4d2e5c531c49a36f630daea9e6ea8e94e6",
    "Robo": "2f374e7f702fa1c2bc79d2f003f6e850bf7493369a551d027de167dc945dfa81",
    "Usagi": "b0f1928f036bc0d721a2a4c20094a6e495e0ecdb4d8fb9fce98def97b517b260",
    "Inu": "c987d4cd4ef6ecff79e35ae4a7515f8c08acbab9be1f021bec66b21fe284a9ed",
    "Kaeru": "c6eff25fb7157b2e3633c7f80aa15fa56e21502e423fa7de6d60ec14ad583d20",
}
APPROACH_MODES = "TWD"  # Turn in place, walk directly, detour.


def pack_approaches(routes):
    # A base-three block of 32 observations fits in a JavaScript integer.
    marks = "".join(routes)
    require(set(marks) <= set(APPROACH_MODES), "Unknown conversation approach")
    return {f"approach_cells_{i//32}": sum(APPROACH_MODES.index(s)*3**pos
                                          for pos, s in enumerate(marks[i:i+32]))
            for i in range(0, len(marks), 32)}


def read_approaches(entries, fields):
    lengths = [1 if not scene else 6 if setup > 306 else 3 for scene, _, setup in entries]
    length = sum(lengths)
    marks = []
    for i in range(0, length, 32):
        block = fields.get(f"approach_cells_{i//32}")
        require(type(block) is int and block >= 0, "Invalid conversation path block")
        for _ in range(min(32, length-i)):
            block, code = divmod(block, 3)
            marks.append(APPROACH_MODES[code])
        require(not block, "Unexpected extra conversation paths")
    offset, result = 0, []
    for n in lengths:
        result.append("".join(marks[offset:offset+n]))
        offset += n
    return result


# Release ticks and approach ticks, in source row and ascending mood order.
# These are test observations. The first matching period and setup stay fixed.
MOOD_TRACES = {
    "Toro": "60a7d4082b0060184f269aa145c3734d42e9c533b409d26f301148e85396bfba",
    "Robo": "baabdb5a821c72e5c3050fef3bbdf2b3d3612645c67b0c720143b29dba65d20f",
    "Usagi": "0cfc08da08f0809c8becb19a1da20f0ad1ddb69e55facbc659dff1d5c54a0d16",
    "Inu": "bb9935f059b73123894faf408820ed2c800c2e94ebdcd836ba0c11845b4d406c",
    "Kaeru": "691fe3db2325197441c94648c477564c63cd9143a4e2c6a752d7c27237de6b22",
}


def pack_activity_moods(rows):
    # The receipt accepts integer counters. Eight six-bit masks or two
    # (13-bit release, 12-bit approach) pairs fit in one exact JS integer.
    counts = {}
    trial = 0
    for i, group in enumerate(rows):
        mask = 0
        for mood, ready, approach in group:
            require(type(mood) is type(ready) is type(approach) is int and
                    0 <= mood < 6 and (1 << mood) > mask and
                    1 <= ready <= 7970 and 0 <= approach <= 2500, "Invalid activity mood or timing")
            mask |= 1 << mood
            key = f"mood_time_{trial//2}"
            counts[key] = counts.get(key, 0) | (ready*4096 + approach) << (25*(trial%2))
            trial += 1
        require(mask, "Empty activity mood row")
        key = f"mood_mask_{i//8}"
        counts[key] = counts.get(key, 0) | mask << (6*(i%8))
    return counts


def read_activity_moods(length, found):
    fields = {k: v for k, v in found.items() if k.startswith(("mood_mask_", "mood_time_"))}
    require(all(type(v) is int and 0 <= v < 1 << 50 for v in fields.values()), "Invalid packed mood data")
    rows = []
    trial = 0
    for i in range(length):
        mask = fields.get(f"mood_mask_{i//8}", 0) >> (6*(i%8)) & 63
        group = []
        for mood in range(6):
            if mask & (1 << mood):
                word = fields.get(f"mood_time_{trial//2}", 0)
                ready, approach = divmod(word >> (25*(trial%2)) & ((1 << 25)-1), 4096)
                group.append([mood, ready, approach])
                trial += 1
        rows.append(group)
    require(pack_activity_moods(rows) == fields, "Missing or extra activity mood bits")
    return rows, fields


def activity_mood_summary(entries, rows):
    return dict(mood_plays=sum(map(len, rows)),
                mood_approaches=sum(len(group)*(3 if scene else 1)
                                    for (scene, _, _), group in zip(entries, rows, strict=True)),
                mood_separate=sum(len(group) for (_, _, setup), group in zip(entries, rows, strict=True)
                                  if setup == -1),
                mood_ready_changed=sum(len({r for _, r, _ in group}) > 1 for group in rows),
                mood_approach_changed=sum(len({a for _, _, a in group}) > 1 for group in rows))


# Ordered scene summaries for the five activity walks. The horizontal
# extents use whole units rounded outwards, not swatches from a screenshot.
ACTIVITY_CAMERA_FIELDS = ("plays", "updates", "left", "right", "west", "east", "follow_west", "follow_east")
ACTIVITY_CAMERA_TRACES = {
    "Toro": "4568b31fa2c40b3a30836354891ca1ccca7100a0e3fa14e7f5c740f460318bcf",
    "Robo": "b29f3a09fb36f70298dd93a839ab8b7049faafe85e7da42164fadc2158bb42db",
    "Usagi": "e6638d193a5750d9b27758981d34540b6b1e4aac3bc3f3dc5ef3457bfbdcf5ee",
    "Inu": "f455aecc392202fdcea65b465267c2a87c958321e85a50da533c4805755f9b30",
    "Kaeru": "6f38b37ba5df32876b699cf909384a6bf0396f777c35da6ce94f5a7cf0470a77",
}


def pack_activity_cameras(samples):
    require(len(samples) == 20, "Missing camera scenes")
    fields = {}
    for scene, sample in enumerate(samples):
        require(len(sample) == 9 and all(type(n) is int for n in sample) and sample[0] == scene,
                "Invalid activity camera scene")
        _, plays, updates, low, high, west, east, fw, fe = sample
        require(0 < plays <= 10000 and 31*plays <= updates <= 8000*plays
                and -10000 <= low <= 0 <= high <= 10000
                and 0 <= fw <= west and 0 <= fe <= east and west + east <= updates,
                "Invalid activity camera range")
        edge = 2500 if scene else 950
        for distance, broad, close in ((-low, west, fw), (high, east, fe)):
            require((distance > edge) == bool(broad) and
                    (distance > edge+507 if close else distance <= edge+508),
                    "Camera limit disagrees with actor positions")
        values = (plays, updates, -low, high, west, east, fw, fe)
        for key, n in zip(ACTIVITY_CAMERA_FIELDS, values, strict=True):
            fields[f"camera_scene_{scene}_{key}"] = n
    return fields


def activity_camera_summary(entries, moods, samples):
    """Match the positions to admission and timing checks without counting approaches."""
    totals = [[0, 0] for _ in range(20)]
    for (scene, _, _), trials in zip(entries, moods, strict=True):
        totals[scene][0] += len(trials)
        totals[scene][1] += sum(ticks+30 for _, ticks, _ in trials)
    require(totals == [list(row[1:3]) for row in samples], "Activity camera trials changed")
    return dict(camera_updates=sum(row[2] for row in samples),
                wide_limit_updates=sum(row[5]+row[6] for row in samples),
                follow_limit_updates=sum(row[7]+row[8] for row in samples))


def unpack_activity_cameras(found):
    rows = []
    for scene in range(20):
        values = [found.get(f"camera_scene_{scene}_{key}") for key in ACTIVITY_CAMERA_FIELDS]
        require(all(type(n) is int and n >= 0 for n in values), "Incomplete activity camera counters")
        values[2] = -values[2]
        rows.append((scene, *values))
    return rows


# The final code uses one world-space margin per angle. The origin may
# stay visible long after the foot nearest the camera crosses the edge.
FRAME_WALKS = ((13, 839), (17, 956))
FRAME_LIMITS = ("wide_moves", "follow_moves", "past_edge")
FRAME_BOUNDS = ("pixels", "left", "right", "top", "bottom")
FRAME_TRACES = {
    "Toro": "b01254b1e1390a6df686168e90f07760bdbd53b0b9d18da4f03e281b0d4346c0",
    "Robo": "bf96b012ff720f4f2d116759c4bf77e30f572fe4a837135581ec32e0a0696d4d",
    "Usagi": "752609bd63208c3cc4dc0e0aea8cb83e3c5794260c7a3c4d613a0231dfbd0e9a",
    "Inu": "e00884d6bc7ce0619baa06737cda1ab4b4e62184f031ae3821a20dd48c256dd4",
    "Kaeru": "1e536f4f1d8f79fe8948746146a99b8a53aa678ca89de8f2b0e568a3a123ce53",
}


def pack_activity_framing(samples, moves, extents):
    require(len(samples) == len(moves) == 20 and len(extents) == 4, "Missing framing samples")
    fields = {}
    for scene, row in enumerate(moves):
        require(len(row) == 4 and all(type(n) is int for n in row) and row[0] == scene,
                "Invalid framing scene")
        _, wide, follow, past = row
        require(0 <= wide <= samples[scene][2] and 0 <= past <= follow <= samples[scene][2],
                "Framing counts exceed camera updates")
        for key, n in zip(FRAME_LIMITS, row[1:], strict=True):
            fields[f"frame_{scene}_{key}"] = n
    keys = [(s, asc, mode) for s, asc in FRAME_WALKS for mode in ("wide", "follow")]
    for expected, row in zip(keys, extents, strict=True):
        require(len(row) == 8 and tuple(row[:3]) == expected
                and all(type(n) is int for n in (*row[:2], *row[3:])), "Invalid framing endpoint")
        scene, _, mode, pixels, left, right, top, bottom = row
        require(144 < left <= right < 479 and 0 < top <= bottom < 271
                and 1000 < pixels <= (right-left+1)*(bottom-top+1), "Actor clipped at endpoint")
        for key, n in zip(FRAME_BOUNDS, row[3:], strict=True):
            fields[f"frame_{scene}_{mode}_{key}"] = n
    return fields


def read_activity_framing(actor, found, samples, cameras):
    moves = [(s, *(found.get(f"frame_{s}_{key}") for key in FRAME_LIMITS)) for s in range(20)]
    extents = [(s, asc, mode, *(found.get(f"frame_{s}_{mode}_{key}") for key in FRAME_BOUNDS))
               for s, asc in FRAME_WALKS for mode in ("wide", "follow")]
    fields = pack_activity_framing(samples, moves, extents)
    require(digest([moves, extents]) == FRAME_TRACES[actor], f"Changed {actor} framing trace")
    for s, *values in moves:
        cameras[s]["framing"] = dict(zip(FRAME_LIMITS, values, strict=True))
    for s, asc, mode, *values in extents:
        cameras[s]["framing"][mode] = dict(zip(FRAME_BOUNDS, values, strict=True), command=asc)
    return fields


GREETING_FIELDS = ("old_pixels", "old_cover", "pixels", "cover", "left", "right", "top", "bottom")
GREETING_TRACES = {
    "Toro": "92750e280598d333b0c29358f9712a96b38697ee70fa201d294054c0d3af52be",
    "Robo": "0fe8346142d6303d5bfe54735e867283176d80acaa101bca7eb18f23da427ed0",
    "Usagi": "bca77e35bc74aebf09fd5d730f73bb9796d439b67e68f823d9a43bb9ab223528",
    "Inu": "72b681ea402195a4f4210a338b97d7f81051e0ed88e204cd3cd454b3e270d040",
    "Kaeru": "472e6f9cfb8814736560e4c47c0b9a51d379f7f04e6697356e409244b3a0fec7",
}


def pack_greetings(frame, rows):
    """Match the DIALOG panel and actor rendered at each walk endpoint."""
    keys = [(s, mode) for s, _ in FRAME_WALKS for mode in ("wide", "follow")]
    require(len(rows) == len(keys), "Incomplete greeting comparison")
    fields = {}
    for pair, row in zip(keys, rows, strict=True):
        require(len(row) == 10 and tuple(row[:2]) == pair and type(row[0]) is int
                and all(type(n) is int for n in row[2:]), "Unexpected greeting sample")
        s, mode, old_pixels, old_cover, pixels, cover, left, right, top, bottom = row
        prefix = f"{s}_{mode}_"
        x = frame.get("frame_" + prefix + "left")
        body = frame.get("frame_" + prefix + "pixels")
        require(type(x) is int and type(body) is int and 0 < left <= right < x < 479
                and 0 < top <= bottom < 271 and 5000 < pixels <= (right-left+1)*(bottom-top+1)
                and cover == 0 and 0 <= old_cover <= min(old_pixels, body) and old_pixels <= 480*272,
                "Invalid greeting or missing actor bounds")
        fields.update(("greeting_" + prefix + key, n) for key, n in zip(GREETING_FIELDS, row[2:], strict=True))
    return fields


def read_greetings(actor, found, cameras):
    rows = [(s, m, *(found.get(f"greeting_{s}_{m}_{key}") for key in GREETING_FIELDS))
            for s, _ in FRAME_WALKS for m in ("wide", "follow")]
    fields = pack_greetings(found, rows)
    require(digest(rows) == GREETING_TRACES[actor], f"Changed {actor} greeting frames")
    for s, m, *values in rows:
        cameras[s]["framing"][m]["greeting"] = dict(zip(GREETING_FIELDS, values, strict=True))
    return fields


POSE_FIELDS = ("command", "tick", "depth", "old_first", "old_last", "old_pixels", "outside",
               "first", "last", "pixels", "lost")
SEQUENCE_FIELDS = ("walks", "steps", "frames", "wide_pan", "wide_zoom", "follow_pan",
                   "follow_zoom", "rapid", "peak_tenths")
WALK_TRACES = {
    "Toro": "446d1ed896cfaac3f50e78627e5b9c643b51e74efb9c56bfab7ec56283081322",
    "Robo": "1c260b391e200df79473bae88a65794e0f14975914489b8c6485fb3ad9603a13",
    "Usagi": "555b1dcdd42c28af008b88ee24d0641ac83ed78fd10008b7bf1ae5905edc1c72",
    "Inu": "7358643698960a147dd32a41c841d6afee71dda332ca78c30a487f09582593af",
    "Kaeru": "c479e57daf7f1ca8a1ebc342aa882ca9130649f06ab7c372faed09e2fb4aa2e2"
}


def pack_pose_checks(samples, pairs, sequences):
    require(len(pairs) == 40 and len(sequences) == len(samples) == 20,
            "Incomplete walking views")
    fields = {}
    for i, row in enumerate(pairs):
        scene, mode, *values = row
        require(scene == i//2 and type(scene) is int and mode == ("wide", "follow")[i % 2] and
                len(values) == len(POSE_FIELDS) and all(type(v) is int for v in values),
                "Missing or unordered near pose")
        command, tick, depth, a, b, total, outside, top, bottom, pixels, lost = values
        require(0 < command <= 65535 and 0 <= tick < samples[scene][2] and
                -4300 < depth < 6000 and -136 <= a <= b < 408 and 0 < total <= 480*(b-a+1) and
                0 <= outside <= total and bool(outside) == (a < 0 or b >= 272) and
                0 <= top <= bottom < 272 and 0 < pixels <= 480*(bottom-top+1) and lost == 0,
                "Invalid actor extent")
        if i % 2:
            require(tuple(pairs[i-1][2:5]) == tuple(values[:3]), "The two views used different poses")
        # Store only nonnegative measurements, including the two extra half frames.
        values[2:5] = [4400 + depth, a + 136, b + 136]
        for name, value in zip(POSE_FIELDS, values, strict=True):
            fields[f"pose_{scene}_{mode}_{name}"] = value
    for scene, row in enumerate(sequences):
        require(len(row) == len(SEQUENCE_FIELDS)+1 and row[0] == scene and
                all(type(v) is int and v >= 0 for v in row), "Missing or unordered walk sequence")
        _, walks, steps, frames, *moves, rapid, peak = row
        require(0 < walks <= samples[scene][1] and walks <= steps <= samples[scene][2] and
                frames % 2 == 0 and 2*walks <= frames <= 2*steps and
                all(n <= steps for n in moves) and rapid <= steps-walks and
                bool(rapid) == (peak > 40), "Invalid walk sequence")
        for name, value in zip(SEQUENCE_FIELDS, row[1:], strict=True):
            fields[f"sequence_{scene}_{name}"] = value
    return fields


def read_pose_checks(actor, found, entries, samples, cameras):
    pairs, sequences = [], []
    for scene, camera in enumerate(cameras):
        commands = {command for place, command, _ in entries if place == scene}
        motion = {name: found.get(f"sequence_{scene}_{name}") for name in SEQUENCE_FIELDS}
        require(motion["walks"] == len(commands), "Motion check missed an activity")
        sequences.append((scene, *motion.values()))
        camera["sequence"] = motion
        camera["poses"] = {}
        for mode in ("wide", "follow"):
            data = {name: found.get(f"pose_{scene}_{mode}_{name}") for name in POSE_FIELDS}
            require(all(type(n) is int for n in data.values()) and data["command"] in commands,
                    "Unknown walking pose")
            data["depth"] -= 4400
            data["old_first"] -= 136
            data["old_last"] -= 136
            pairs.append((scene, mode, *data.values()))
            camera["poses"][mode] = data
    fields = pack_pose_checks(samples, pairs, sequences)
    require(digest([pairs, sequences]) == WALK_TRACES[actor], f"Changed {actor} vertical framing trace")
    return fields


SIDE_FIELDS = ("samples", "clipped", "lost", "first", "last", "adjusted", "peak_tenths")
SIDE_TRACES = {
    "Toro": "cc36a592c9f6dace502a29ead225e471375cd5559608ac2b0c664dfab50725ba",
    "Robo": "c4db120e1d4d9c4572d88f3e863625e4ce224d398210eca17ae670d31546526c",
    "Usagi": "3fc9e9defcd0c12ef2a66355ef34a8ff30f1d54eda3aef1ec2a8f8b0effc25fb",
    "Inu": "f75c7376df2f572e713edb9c5aa8d64154e375820e19dfa44b4c6a824559673a",
    "Kaeru": "d726c2d00e3f12b3c32a3041b656717112267b395155e5ebbd60cbec2595b84d",
}


def pack_walk_sides(walks, sides):
    require(len(sides) == 40 and len(walks) == 20, "Incomplete horizontal pose samples")
    fields = {}
    for i, row in enumerate(sides):
        scene, mode, *values = row
        require(type(scene) is int and scene == i//2 and mode == ("wide", "follow")[i % 2] and
                len(values) == len(SIDE_FIELDS) and all(type(n) is int and n >= 0 for n in values),
                "Missing or unordered horizontal pose")
        samples, clipped, lost, first, last, adjusted, peak = values
        motion = walks[scene]
        require(motion["frames"]//2 <= samples <= motion["steps"] and
                clipped <= adjusted <= samples and 0 < first < last < 479 and
                lost >= clipped and bool(lost) == bool(clipped) and (adjusted or not peak),
                "Invalid horizontal pose extent")
        for field, value in zip(SIDE_FIELDS, values, strict=True):
            fields[f"side_{scene}_{mode}_{field}"] = value
    return fields


def read_walk_sides(actor, found, cameras):
    pairs = []
    for scene, camera in enumerate(cameras):
        camera["sides"] = {}
        for lens in ("wide", "follow"):
            data = {field: found.get(f"side_{scene}_{lens}_{field}") for field in SIDE_FIELDS}
            pairs.append((scene, lens, *data.values()))
            camera["sides"][lens] = data
    fields = pack_walk_sides([c["sequence"] for c in cameras], pairs)
    require(digest(pairs) == SIDE_TRACES[actor], f"Changed {actor} horizontal framing trace")
    return fields


REPLAY_FIELDS = ("command", "tick", "old_pixels", "old_first", "old_last", "cut",
                 "pixels", "first", "last", "outside")
REPLAY_TRACES = {
    "Toro": "4f53cda18c2baa0c0354bb5f9a3ecbe5ed12ab4d8e11ba873c2f11161202b945",
    "Robo": "86c479b49bc41074d95ad00fe081f38afdda3ed21b1cf3401317ed3df28f4358",
    "Usagi": "a83db4d61ee83a117c09d2f79ea32b8b968651c3e80f051feafbafc4840eb664",
    "Inu": "4f53cda18c2baa0c0354bb5f9a3ecbe5ed12ab4d8e11ba873c2f11161202b945",
    "Kaeru": "4f53cda18c2baa0c0354bb5f9a3ecbe5ed12ab4d8e11ba873c2f11161202b945",
}


def pack_side_replays(found, replays):
    cases = [(scene, name) for scene in range(20) for name in ("wide", "follow")
             if found[f"side_{scene}_{name}_clipped"]]
    require(len(replays) == len(cases), "Incomplete actor and background checks")
    fields = {"side_replay_count": len(cases)}
    for (scene, name), row in zip(cases, replays, strict=True):
        require(row[:2] == (scene, name) and type(row[0]) is int and len(row) == 2+len(REPLAY_FIELDS)
                and all(type(n) is int for n in row[2:]), "Unexpected side replay")
        command, tick, old, a, b, cut, new, low, high, outside = row[2:]
        start = -144 if a < 0 else 144
        require(command > 0 and tick >= 0 and start < a < b < start+479 and (a < 0 or b >= 480) and
                0 < low < high < 479 and start < low and high < start+479 and
                0 < cut <= old and outside == 0 and 1000 < min(old, new) and max(old, new) <= 480*272,
                "Invalid scene replay columns")
        for field, value in zip(REPLAY_FIELDS, row[2:], strict=True):
            fields[f"side_replay_{scene}_{name}_{field}"] = value + (144 if field == "old_first" else 0)
    return fields


def read_side_replays(actor, found, entries, cameras):
    pairs = []
    for scene, camera in enumerate(cameras):
        commands = {c for i, c, _ in entries if i == scene}
        for lens in ("wide", "follow"):
            target = camera["sides"][lens]
            if not target["clipped"]:
                continue
            data = {field: found.get(f"side_replay_{scene}_{lens}_{field}") for field in REPLAY_FIELDS}
            require(all(type(v) is int for v in data.values()) and data["command"] in commands and
                    data["tick"] < camera["updates"], "Missing activity for scene replay")
            data["old_first"] -= 144
            pairs.append((scene, lens, *data.values()))
            target["replay"] = data
    fields = pack_side_replays(found, pairs)
    supplied = {k: v for k, v in found.items() if k.startswith("side_replay_")}
    require(fields == supplied and type(supplied.get("side_replay_count")) is int and
            digest(pairs) == REPLAY_TRACES[actor], f"Changed {actor} moving scene trace")
    return fields


SPEECH_FIELDS = ("walks", "frames", "overlap", "hidden", "adjusted", "switches", "lifted")
SPEECH_TRACES = {
    "Toro": "4119a9b3814c138c5a711969c779552f8734fa4d1f6b921e509af28adaa9b622",
    "Robo": "f843e4c02806edb4024c19e3a6b52f39a33a83834bd09681337292e331f162b9",
    "Usagi": "2da7cea9f339f3cd1568e0f1a4ef275a9a8e0b1848f56d0aa4a95f824ac19464",
    "Inu": "304d1468d866b92adc2b47bd54dd146403b4c1d936a89daa49d0733c9de72f1a",
    "Kaeru": "e6f7832e5b7661d1d5b8f1d6fa9b9b09ef6709b1f7a62718c0263a2a78674ba6",
}


def pack_walk_speech(motion, lines):
    views = [(i, mode) for i in range(20) for mode in ("wide", "follow")]
    require(len(motion) == 20 and len(lines) == len(views), "Incomplete moving speaker checks")
    fields = {}
    for (scene, mode), row in zip(views, lines, strict=True):
        require(row[:2] == (scene, mode) and len(row) == len(SPEECH_FIELDS)+2 and
                type(row[0]) is int and all(type(v) is int and v >= 0 for v in row[2:]),
                "Unexpected greeting view")
        walks, frames, overlap, hidden, adjusted, switches, lifted = row[2:]
        require(0 < walks == motion[scene]["walks"] and frames == 31 * walks and
                overlap <= adjusted <= frames and overlap <= hidden <= 480*272*overlap and
                switches <= frames - walks and lifted <= adjusted, "Inconsistent greeting measurements")
        for field, value in zip(SPEECH_FIELDS, row[2:], strict=True):
            fields[f"speech_{scene}_{mode}_{field}"] = value
    return fields


def read_walk_speech(actor, found, cameras):
    pairs = []
    for scene, camera in enumerate(cameras):
        camera["speech"] = {}
        for lens in ("wide", "follow"):
            data = {field: found.get(f"speech_{scene}_{lens}_{field}") for field in SPEECH_FIELDS}
            pairs.append((scene, lens, *data.values()))
            camera["speech"][lens] = data
    fields = pack_walk_speech([c["sequence"] for c in cameras], pairs)
    require(digest(pairs) == SPEECH_TRACES[actor], f"Changed {actor} moving speech trace")
    return fields


DIALOGUE_FIELDS = ("walks", "overlap", "hidden", "clipped", "edges", "pan", "lift")
DIALOGUE_TRACES = {
    "Toro": "f1111230019474b1ac036fa6907f23f636cbe862008724f53347069ddb8c5ea0",
    "Robo": "f1f61a0088997ed0ad3524e1250357365d27355ada031cb3c13a54a25f799a36",
    "Usagi": "42adcc416656f0e67674b51e1527a0e86cf66cb11dfc92f5c9c6303463e98528",
    "Inu": "a5b0d8338a4115cdb61179f9f0cb702004134cf916bf55eec4b462640d402b84",
    "Kaeru": "59d88bf3da29bdd56a4e0df520a901115e7c0f4e38bed96f85797f9f3668df5e",
}


def pack_dialogue(motion, lines):
    require(len(motion) == len(lines) == 20, "Incomplete dialogue views")
    fields = {}
    for scene, row in enumerate(lines):
        require(len(row) == len(DIALOGUE_FIELDS)+1 and row[0] == scene and
                all(type(v) is int and v >= 0 for v in row), "Unexpected dialogue view")
        _, walks, overlap, hidden, clipped, edges, pan, lift = row
        require(0 < walks == motion[scene]["walks"] and overlap <= walks and
                overlap <= hidden <= 480*272*overlap and clipped <= walks and
                clipped <= edges <= 2*(480+272-2)*clipped and pan <= walks and lift <= walks,
                "Invalid dialogue visibility measurements")
        for field, value in zip(DIALOGUE_FIELDS, row[1:], strict=True):
            fields[f"dialogue_{scene}_{field}"] = value
    return fields


def read_dialogue(actor, found, cameras):
    rows = []
    for scene, camera in enumerate(cameras):
        data = {field: found.get(f"dialogue_{scene}_{field}") for field in DIALOGUE_FIELDS}
        rows.append((scene, *data.values()))
        camera["dialogue"] = data
    fields = pack_dialogue([c["sequence"] for c in cameras], rows)
    require(digest(rows) == DIALOGUE_TRACES[actor], f"Changed {actor} dialogue pose measurements")
    return fields


def activity_tables(tests, *, current=True):
    """Check all rows before showing any scene detail for the given companion."""
    from native_code_inventory import ACTORS

    result = {}
    for actor, (length, expected) in zip(ACTORS, ACTIVITY_CHECKS, strict=True):
        test = tests.get(f"game-{actor.lower()}-scene-jobs")
        if not test or test["state"] != "passed":
            continue
        found = test.get("observations", {})
        fields = {k: v for k, v in found.items() if k.startswith(("activity_cells_", "filter_scene_"))}
        if not current and not fields:
            continue
        require(len(fields) == (length+2)//3 + 20*len(ACTIVITY_FILTERS) and
                all(type(n) is int and 0 <= n < 2**53 for n in fields.values()),
                f"Invalid {actor} activity report")
        entries = []
        for start in range(0, length, 3):
            block = fields.get(f"activity_cells_{start//3}", -1)
            for _ in range(min(3, length-start)):
                block, cell = divmod(block, ACTIVITY_RADIX)
                entries.append(unpack_activity(cell))
            require(block == 0, f"Extra or missing {actor} activity bits")
        filters = [[fields.get(f"filter_scene_{i}_{name}") for name in ACTIVITY_FILTERS] for i in range(20)]
        require(digest([entries, filters]) == expected, f"Changed {actor} activity rows or filters")
        kinds = Counter(r[2] for r in entries)
        inside, direct = ACTIVITY_APPROACHES[actor]
        approaches = sum(3 if scene else 1 for scene, _, _ in entries)
        totals = dict(scenes=len(filters), actor_ready=length, repeat_starts=length, classified_rows=length,
                      original_commands=ASC_ENTRIES, matched_commands=ASC_ENTRIES,
                      commands=len({cmd for _, cmd, _ in entries}),
                      scene_commands=len({(scene, cmd) for scene, cmd, _ in entries}),
                      in_range_turns=inside, direct_paths=direct, detours=approaches-inside-direct,
                      selected_rows=length, linked_rows=kinds[0], seated_setups=kinds[306],
                      isolated_commands_by_row=length-kinds[0]-kinds[306], separate_rows=kinds[-1],
                      walking_setups=length-kinds[0]-kinds[306]-kinds[-1],
                      filter_combinations=sum(r[1] for r in filters), nonempty_lists=sum(r[2] for r in filters))
        paths = read_approaches(entries, found)
        require(digest(paths) == APPROACH_TRACES[actor], f"Changed {actor} conversation paths")
        fields.update(pack_approaches(paths))
        timings = []
        if current or any(k.startswith("mood_") for k in found):
            timings, packed = read_activity_moods(length, found)
            require(digest(timings) == MOOD_TRACES[actor], f"Changed {actor} activity timings")
            fields.update(packed)
            totals.update(activity_mood_summary(entries, timings))
        cameras = []
        if current or any(k.startswith("camera_scene_") for k in found):
            samples = unpack_activity_cameras(found)
            fields.update(pack_activity_cameras(samples))
            require(digest(samples) == ACTIVITY_CAMERA_TRACES[actor], f"Changed {actor} activity camera samples")
            totals.update(activity_camera_summary(entries, timings, samples))
            cameras = [dict(zip(ACTIVITY_CAMERA_FIELDS, row[1:], strict=True)) for row in samples]
        if current or any(k.startswith("frame_") for k in found):
            require(bool(cameras), "Framing counters require camera samples")
            fields.update(read_activity_framing(actor, found, samples, cameras))
        if current or any(k.startswith("greeting_") for k in found):
            require(bool(cameras) and "framing" in cameras[0], "Greeting needs a framing record")
            fields.update(read_greetings(actor, found, cameras))
        if current or any(k.startswith(("pose_", "sequence_")) for k in found):
            require(bool(cameras), "Near views require camera samples")
            fields.update(read_pose_checks(actor, found, entries, samples, cameras))
        if current or any(k.startswith("side_") for k in found):
            require(cameras and all("sequence" in c for c in cameras), "Side checks require continuous walks")
            fields.update(read_walk_sides(actor, found, cameras))
            if current or any(k.startswith("side_replay_") for k in found):
                fields.update(read_side_replays(actor, found, entries, cameras))
        if current or any(k.startswith("speech_") for k in found):
            require(cameras and all("sequence" in c for c in cameras), "Speech needs continuous walks")
            fields.update(read_walk_speech(actor, found, cameras))
        if current or any(k.startswith("dialogue_") for k in found):
            require(cameras and all("sequence" in c for c in cameras), "Dialogue needs continuous walks")
            fields.update(read_dialogue(actor, found, cameras))
        require(found.keys() == fields.keys() | totals.keys() and
                all(found.get(k) == n and type(found[k]) is int for k, n in totals.items()),
                f"Invalid {actor} activity totals")
        result[actor] = dict(rows=entries, paths=paths, moods=timings, cameras=cameras,
                             filters=[dict(zip(ACTIVITY_FILTERS, x)) for x in filters])
    return result


def new_year_contacts(tests):
    """Relate a room conversation to its script entry, independently of the direct callback tests."""
    from native_code_inventory import ACTORS

    result = {}
    for actor, name in enumerate(ACTORS):
        record = tests.get(f"game-{name.lower()}-new-year-contact")
        if not record or record["state"] != "passed":
            continue
        observed = record.get("observations", {})
        require(observed == new_year_counters(actor) and all(type(n) is int for n in observed.values()),
                f"Unexpected January contacts with {name}")
        rows = {}
        for i in (1, 2):
            position = observed[f"position_{i}"]
            rows[position] = dict(order=i, entry=observed[f"topic_{i}"], line=observed[f"message_{i}"],
                                  sites=observed[f"sites_{i}"], replies=observed[f"replies_{i}"],
                                  activity=observed[f"activity_{i}"], frame=observed[f"frame_{i}"])
        result[name] = rows
    return result


def calendar_selections(tests, *, current=True):
    """Rebuild the callback order recorded for each of the two birthday overrides."""
    from native_code_inventory import ACTORS

    fields = {a: {k: v for k, v in tests.get(f"game-{a.lower()}-catalog", {}).get("observations", {}).items()
                  if k.startswith("calendar_pick_")} for a in ACTORS}
    if not current and not any(fields.values()):
        return {}
    result = {}
    for i, actor in enumerate(ACTORS):
        if tests.get(f"game-{actor.lower()}-catalog", {}).get("state") != "passed":
            continue
        row_count, calls, empty, capped, retired, _ = CALENDAR_SELECTORS[i]
        rows = [[] for _ in range(row_count)]
        for position in range(CALENDAR_SERIES[actor][0]):
            value = fields[actor].get(f"calendar_pick_{position}")
            require(type(value) is int and 0 <= value < row_count << 16,
                    f"Invalid calendar selection at {actor}/{position}")
            rows[value >> 16].append(value & 255)
        require(fields[actor] == selector_counters(i, rows), f"Invalid calendar order for {actor}")
        result[actor] = dict(rows=rows, calls=calls, empty=empty, capped=capped, retired=retired)
    return result


def outing_lessons(tests, *, current=True):
    """Reconstruct only category screens with all replies and the independent source check."""
    from native_code_inventory import ACTORS
    from room_outing_cases import familiar_offers, fixed_class, lesson_menu

    records = {actor: tests.get(f"game-{actor.lower()}-familiar-trips", {}) for actor in ACTORS}
    fields = {a: {k: v for k, v in record.get("observations", {}).items() if k.startswith("outing_lesson_")}
              for a, record in records.items()}
    retries = {a: {k: v for k, v in record.get("observations", {}).items() if k.startswith("outing_retry_")}
               for a, record in records.items()}
    address = {a: {k: v for k, v in record.get("observations", {}).items() if k.startswith("outing_address_")}
               for a, record in records.items()}
    with_address = current or any(address.values())
    with_retry = with_address or any(retries.values())
    has_fixed = with_address or any(2 in data.values() for data in fields.values())
    full_menu = current or any(19 in data.values() for data in fields.values())
    if not with_retry and not any(fields.values()):
        return {}
    result = {}
    for i, actor in enumerate(ACTORS):
        record = records[actor]
        if record.get("state") != "passed":
            continue
        offers = familiar_offers(i)
        menus = {}
        for key in sorted(offers):
            mask, rows = lesson_menu(key)
            if rows and (mask or full_menu) and (has_fixed or not fixed_class(key)):
                menus[key] = {"scene": offers[key], "mask": mask, "rows": rows, "fixed": fixed_class(key)}
        expected = {f"outing_lesson_{k}": len(menu["rows"]) for k, menu in menus.items()}
        require(fields[actor] == expected and all(type(n) is int for n in fields[actor].values())
                and record["observations"].get("offers") == len(offers),
                f"Incomplete outing lessons for {actor}")
        if with_retry:
            repeats = {f"outing_retry_{k}": len(menu["rows"])-1 for k, menu in menus.items()}
            require(retries[actor] == repeats and all(type(n) is int for n in retries[actor].values()),
                    f"Incomplete replacement words for {actor}")
            for k, menu in menus.items():
                menu["retries"] = retries[actor][f"outing_retry_{k}"]
        if with_address:
            expected = {f"outing_address_{k}": 8 for k, menu in menus.items()
                        if menu["fixed"] and len(menu["rows"]) == 8}
            require(address[actor] == expected and all(type(n) is int for n in address[actor].values()),
                    f"Incomplete custom addresses for {actor}")
            for k, menu in menus.items():
                if f"outing_address_{k}" in expected:
                    menu["address_paths"] = address[actor][f"outing_address_{k}"]
        result[actor] = menus
    return result


def imported_contact_results(tests, *, current=True):
    """Synthetic contact graphs are separate from general program coverage."""
    expected = {
        "toro": {"guards": 1, "cases": 6, "direct": 6, "reversed": 2},
        "robo": {"guards": 1, "cases": 6, "direct": 4, "retry": 2},
        "inu": {"guards": 8, "cases": 24, "direct": 16, "retry": 8},
    }
    values = {}
    for name, record in tests.items():
        if not name.endswith("-vm-branches"):
            continue
        fields = {k[9:]: v for k, v in record.get("observations", {}).items() if k.startswith("restored_")}
        if not fields:
            continue
        actor = name.split("-")[1]
        require(actor in expected and name == f"game-{actor}-vm-branches"
                and record.get("state") == "passed" and record.get("programs") == ["room-talk-state-tests.exe"]
                and record.get("scripts") == ["test_room_text.py"], "Unexpected imported history test")
        require(all(type(v) is int for v in fields.values()) and fields == expected[actor],
                "Incomplete restored history paths")
        values[actor] = fields
    if current or values:
        require(values.keys() == expected.keys(), "Missing imported contact use")
    return values


def card_review_results(tests, *, current=True):
    """A local transport test is distinct from the five scripted interview tests."""
    record = tests.get("game-peer-card", {})
    fields = {k: v for k, v in record.get("observations", {}).items() if k.startswith("story_")}
    if not current and not fields:
        return {}
    require(record.get("state") == "passed" and record.get("programs") == ["post-profile-tests.exe"]
            and record.get("scripts") == ["test_room_meetings.py"], "Unexpected story exchange test")
    require(all(type(v) is int for v in fields.values()) and fields == {
        "story_reviews": 3, "story_transfers": 1, "story_retained": 2, "story_receipts": 1,
        "story_sender_prompts": 3, "story_recipient_prompts": 5, "story_aborted": 1,
    }, "Missing local story review or receipt")
    return fields


def card_story_results(tests, *, current=True):
    """Keep earlier reports readable and require the complete set once a story is recorded."""
    from native_code_inventory import ACTORS
    if not current and not any(k.startswith("card_story_") for t in tests.values()
                               for k in t.get("observations", {})):
        return {}
    stories = {}
    for index, actor in enumerate(ACTORS):
        _, name, _, programs, script = next(row for row in route_tests(actor.lower()) if row[2] == 42)
        record = tests.get(name, {})
        require(record.get("state") == "passed" and record.get("programs") == programs
                and record.get("scripts") == [script], f"Missing local card interview for {actor}")
        values = {k[11:]: v for k, v in record["observations"].items() if k.startswith("card_story_")}
        require(all(type(value) is int for value in values.values()) and values == {
            "actor": index, "new": 15, "repeat": 15, "question": 602, "award": 610, "returns": 10,
        }, f"Missing immediate or deferred card stories for {actor}")
        stories[actor] = values
    return stories


def card_reports(tests, *, current=True):
    """Match both owners of direct and deferred replies on this build."""
    from native_code_inventory import ACTORS
    record = tests.get("game-room-talk-state")
    if not record or record["state"] != "passed":
        return {}
    obs = record["observations"]
    expected = {"question_reports": 55, "question_visits": 115, "mail_asks": 925, "mail_returns": 230,
                "partner_topics": 182, "partner_reports": 20, "forgotten_cards": 20,
                "card_unread_pairs": 20, "card_replies_changed": 40,
                "card_birthday_reversals": 20, "card_relationship_reversals": 20}
    if not current and not any(k.startswith("card_") for k in obs):
        return {}
    require(record["programs"] == ["room-talk-state-tests.exe"] and record["scripts"] == ["test_room_text.py"],
            "Unexpected two-sided card runner")
    require(all(type(obs.get(k)) is int and obs[k] == n for k, n in expected.items()),
            "Incomplete two-sided card exchanges")
    summary = {}
    for actor in ACTORS:
        summary[actor] = {}
        for role in PARTNER_PROGRAMS.values():
            key = f"{actor.lower()}_{role}"
            hits, extra = obs.get(key + "_commands"), obs.get(key + "_additional")
            require(type(hits) is int and type(extra) is int and 0 <= extra <= hits and hits > 0,
                    f"Incomplete {role} trace for {actor}")
            summary[actor][role] = (hits, extra)
    return summary


GUEST_REMARKS = {"Toro": 0x61F5E, "Robo": 0x1F007, "Usagi": 0x3E502, "Inu": 0x46089, "Kaeru": 0x1F795}

# Selector site and initial dictionary pools for the guest after one
# private remark. Each tuple lists the number of ranks, the first and
# last row numbers, and how many ranks use the alternate form.
_GUEST_POOLS = {
    "Toro": (0xE95E, (12, 146, 157, 0), (30, 77, 116, 0), (10, 60, 69, 0), (109, 1, 157, 0)),
    "Robo": (0xF4B0, (21, 142, 162, 0), (34, 74, 115, 0), (6, 60, 65, 0), (119, 1, 162, 0)),
    "Usagi": (0xE8A6, (14, 147, 162, 0), (32, 78, 127, 0), (8, 54, 61, 0), (120, 2, 162, 0)),
    "Inu": (0xF723, (11, 146, 156, 0), (30, 74, 113, 0), (10, 51, 60, 0), (107, 1, 156, 1)),
    "Kaeru": (0xF314, (17, 146, 162, 0), (45, 77, 130, 0), (10, 54, 63, 0), (134, 1, 162, 0)),
}


def guest_phrases(actor):
    """Return all nine phrase targets on both sides of the draw at 129E."""
    selector, purchase, activity, body, any_word = _GUEST_POOLS[actor]
    groups = (purchase, activity, body, body, any_word, any_word, any_word, activity, any_word)
    offsets = (74, 136, 211, 275, 341, 407, 471, 527, 596)
    for option, (pool, offset) in enumerate(zip(groups, offsets)):
        for roll in (24, 25):
            counts = (1, 1, 1, 0) if option == 8 and roll == 25 and actor != "Usagi" else pool
            yield option, roll, selector - offset, *counts


def guest_phrase_summary(actor):
    result = {}
    ranks = names = 0
    for option, roll, entry, pool, _, _, alternate in guest_phrases(actor):
        result[f"guest_phrase_{option}_entry"] = entry
        result[f"guest_phrase_{option}_{roll}"] = pool
        ranks += 4 * pool
        names += 4 * alternate
    return {**result, "guest_phrase_cases": 72, "guest_phrase_visits": ranks, "guest_phrase_names": names}


# First draw from each live subject list after five prior guest visits.
# The lists differ between residents. Check both replies against the same row.
GUEST_INVITATION_WORDS = {
    "Toro": (77, 125, 23), "Robo": (74, 121, 26), "Usagi": (78, 129, 26),
    "Inu": (74, 124, 21), "Kaeru": (77, 131, 27),
}


# (Other people in the notebook, guests and lessons in this invitation,
# player typed their own name, choices, earlier reward, current reward).
# A paired invitation keeps the first guest as the subject of the reward.
INVITATION_CASES = (
    (1, 1, 0, 0, 6, 0, 0), (1, 1, 0, 0, 6, 0, 0), (1, 1, 1, 0, 8, 0, 0),
    (9, 1, 0, 0, 6, 0, 0), (10, 1, 1, 0, 9, 0, 4096), (29, 1, 0, 0, 7, 0, 4096),
    (30, 1, 0, 0, 7, 0, 8192), (49, 1, 0, 0, 7, 0, 8192),
    (50, 1, 1, 0, 9, 0, 16384), (98, 1, 0, 0, 7, 0, 16384), (99, 1, 0, 0, 7, 0, 32768),
    (10, 1, 0, 0, 6, 4096, 4096), (30, 1, 0, 0, 6, 8192, 8192),
    (50, 1, 0, 0, 6, 16384, 16384), (99, 1, 0, 0, 6, 32768, 32768),
    (1, 0, 0, 0, 5, 0, 0), (1, 0, 0, 0, 6, 0, 0), (1, 0, 1, 0, 6, 0, 0),
    (1, 1, 0, 1, 6, 0, 0), (2, 2, 0, 0, 6, 0, 0), (10, 2, 0, 0, 7, 0, 4096),
    (2, 2, 2, 0, 7, 0, 0), (10, 2, 2, 0, 8, 0, 4096),
)


def invitation_case(number):
    friends, people, words, typed, answers, previous, marker = INVITATION_CASES[number]
    return dict(friends=friends, row=600+friends-int(people == 2), people=people, words=words,
                name=typed, answers=answers, previous=previous, marker=marker,
                alias=5 if people == 2 and marker else 1, inventory=1+int(marker != previous),
                **{"return": 1})


def invitation_results(tests, *, current=True):
    """Check independent component and room routes without backfilling old runs."""
    from native_code_inventory import ACTORS
    active = {}
    for actor in ACTORS:
        routes = {f"game-{actor.lower()}-guest-{kind}": kind for kind in ("topics", "lessons")}
        for _, name, _, programs, script in route_tests(actor.lower()):
            test = tests.get(name)
            if name in routes and test and test["state"] == "passed":
                active[actor, routes[name]] = (test, programs, script)
    if not current and not any(k.startswith("recap_") for test, _, _ in active.values() for k in test["observations"]):
        return {}
    cases = {f"recap_{n}_{key}": value for n in range(len(INVITATION_CASES))
             for key, value in invitation_case(n).items()}
    output = {}
    for (actor, route), (test, programs, script) in active.items():
        require(test["programs"] == programs and test["scripts"] == [script],
                f"Unexpected invitation runner for {actor} {route}")
        values = {k: v for k, v in test["observations"].items() if k.startswith("recap_")}
        expected = cases
        if route == "lessons":
            expected = dict(recap_guest=601, recap_choices=7, recap_contacts=2,
                            recap_word=163 if actor == "Toro" else 164, recap_mask=1 if actor == "Toro" else 3)
            for key in ("recap_after", "recap_readback"):
                command = values.get(key)
                require(type(command) is int and command > 0, f"Missing activity after {key} for {actor}")
                expected[key] = command
        require(values == expected and all(type(value) is int for value in values.values()),
                f"Invalid invitation report for {actor} {route}")
        output.setdefault(actor, {})[route] = values
    return output


def guest_responses(tests, *, current=True):
    """Count local reports independently of visiting sessions and peer connections."""
    from native_code_inventory import ACTORS
    names = {actor: f"game-{actor.lower()}-guest-topics" for actor in ACTORS}
    active = {actor: tests[name]["observations"] for actor, name in names.items()
              if tests.get(name, {}).get("state") == "passed"}
    result = {actor: {k: v for k, v in obs.items() if k.startswith("guest_reply_")}
              for actor, obs in active.items()}
    has_delivery = any(k.startswith("guest_delivery_") for obs in active.values() for k in obs)
    has_known = any(k.startswith("guest_known_") for obs in active.values() for k in obs)
    has_phrases = any(k.startswith("guest_phrase_") for obs in active.values() for k in obs)
    has_memory = has_phrases or has_known or any(k.startswith("guest_memory_") for obs in active.values() for k in obs)
    has_invitations = has_memory or any(k.startswith("guest_invite_") for obs in active.values() for k in obs)
    has_note = has_invitations or any(k.startswith("guest_note_") for obs in active.values() for k in obs)
    has_birthday = has_note or any(k.startswith("guest_birthday_") for obs in active.values() for k in obs)
    has_book = has_birthday or any(k.startswith("guest_book_") for obs in active.values() for k in obs)
    if not current and not any(result.values()) and not has_delivery and not has_book:
        return {}
    for actor, fields in result.items():
        deliveries = {k: v for k, v in active[actor].items() if k.startswith("guest_delivery_")}
        if current or has_delivery or has_book:
            require(deliveries == {"guest_delivery_returns": 4, "guest_delivery_lines": 23,
                                   "guest_delivery_reuses": 4, "guest_delivery_cancels": 4}
                    and all(type(n) is int for n in deliveries.values()),
                    f"Invalid delivery or slot reuse for {actor}")
        require(fields == {"guest_reply_actions": 2, "guest_reply_texts": 2, "guest_reply_retries": 1,
                           "guest_reply_choices": 21, "guest_reply_lines": 20 if actor == "Usagi" else 19,
                           "guest_reply_restores": 4} and all(type(n) is int for n in fields.values()),
                f"Invalid guest answers or returns for {actor}")
        fields.update(deliveries)
        if current or has_book:
            book = {k: v for k, v in active[actor].items() if k.startswith("guest_book_")}
            require(book == {"guest_book_friends": 99, "guest_book_full_cases": 2, "guest_book_full_contacts": 0,
                             "guest_book_refusal_lines": 4 if actor == "Usagi" else 5,
                             "guest_book_replacements": 3, "guest_book_neighbors": 294}
                    and all(type(n) is int for n in book.values()),
                    f"Invalid full notebook or replacement for {actor}")
            fields.update(book)
        if current or has_birthday:
            birthday = {k: v for k, v in active[actor].items() if k.startswith("guest_birthday_")}
            lines = {"Toro": 12, "Robo": 10, "Usagi": 18, "Inu": 8, "Kaeru": 14}
            require(birthday == {"guest_birthday_adjacent": 2, "guest_birthday_greetings": 2,
                                 "guest_birthday_lines": lines[actor], "guest_birthday_exits": 5,
                                 "guest_birthday_repeats": 1, "guest_birthday_duplicates": 0,
                                 "guest_birthday_restores": 5}
                    and all(type(n) is int for n in birthday.values()),
                    f"Invalid guest birthday or repeat for {actor}")
            fields.update(birthday)
        if current or has_note:
            note = {k: v for k, v in active[actor].items() if k.startswith("guest_note_")}
            require(note == {"guest_note_topic": GUEST_REMARKS[actor], "guest_note_pairs": 4,
                             "guest_note_first_lines": 16, "guest_note_next_lines": 16,
                             "guest_note_remaining": 0, "guest_note_repeats": 0}
                    and all(type(n) is int for n in note.values()),
                    f"Invalid private remark or third visit for {actor}")
            fields.update(note)
        if current or has_phrases:
            phrases = {k: v for k, v in active[actor].items() if k.startswith("guest_phrase_")}
            require(phrases == guest_phrase_summary(actor) and all(type(n) is int for n in phrases.values()),
                    f"Invalid guest phrase, vocabulary count or selection for {actor}")
            fields.update(phrases)
        if current or has_invitations:
            invite = {k: v for k, v in active[actor].items() if k.startswith("guest_invite_")}
            activity, place, meal = GUEST_INVITATION_WORDS[actor]
            require(invite == {"guest_invite_activity": activity, "guest_invite_place": place,
                               "guest_invite_meal": meal, "guest_invite_accept": 3, "guest_invite_decline": 3,
                               "guest_invite_alternatives": 6, "guest_invite_repeated": 0}
                    and all(type(n) is int for n in invite.values()),
                    f"Invalid sixth or seventh guest visit for {actor}")
            fields.update(invite)
        if current or has_memory:
            memory = {k: v for k, v in active[actor].items() if k.startswith("guest_memory_")}
            require(memory == {"guest_memory_replies": 4, "guest_memory_lines": 24, "guest_memory_dismiss": 4,
                               "guest_memory_ask": 4, "guest_memory_pending": 4}
                    and all(type(n) is int for n in memory.values()),
                    f"Invalid remembered relationship answer for {actor}")
            fields.update(memory)
        if current or has_known:
            known = {k: v for k, v in active[actor].items() if k.startswith("guest_known_")}
            require(known == {"guest_known_decline": 1, "guest_known_empty": 1, "guest_known_learn": 1}
                    and all(type(n) is int for n in known.values()),
                    f"Incomplete duplicate word lessons for {actor}")
            fields.update(known)
    return result


def gift_trial_counts(name, obs, *, current=True):
    """Return contact scripts, inventory transfers and word events in the gift test."""
    fields = {k: v for k, v in obs.items() if k.startswith("roof_lesson_")}
    trip = {k: v for k, v in obs.items() if k.startswith("trip_lesson_")}
    if current or trip:
        # (item, dictionary row) after accepting only the first editor or both.
        one, both = {
            "toro":  (((112, 163), (115, 164)), ((112, 163), (115, 164))),
            "robo":  (((155, 163), (156, 164)), ((155, 163), (156, 164))),
            "usagi": (((50, 163), (49, 163)), ((50, 163), (48, 164))),
            "inu":   (((133, 163), (130, 164)), ((133, 163), (130, 164))),
            "kaeru": (((107, 163), (110, 163)), ((107, 163), (108, 164))),
        }[name]
        expected = {"trip_lesson_declined": 1}
        for first, choices in enumerate((one, both), 1):
            for answer, (item, row) in enumerate(choices, 1):
                key = f"trip_lesson_{first}_{answer}_"
                expected.update({key+"item": item, key+"row": row,
                                 key+"visits": 2 if first == 1 and one == both else 1})
        require(trip == expected and all(type(n) is int for n in trip.values()),
                f"Invalid first word or follow-up gift for {name}")
    if name != "toro":
        require(not fields, f"Unexpected roof lessons for {name}")
        if not trip:
            return 9, 8, 0
        return (18, 12, 4) if name in ("usagi", "kaeru") else (20, 12, 6)
    if not fields and not current and not trip:
        return 13, 11, 1
    require(fields == {"roof_lesson_rounds": 6, "roof_lesson_prompts": 10, "roof_lesson_resumes": 2,
                       "roof_lesson_bridges": 4, "roof_lesson_112": 2, "roof_lesson_115": 2}
            and all(type(n) is int for n in fields.values()),
            "Invalid word lessons or follow-up souvenirs on the roof")
    return 23, 15, 7


def delivery_views(tests, *, current=True):
    """Match the two answer branches of each outing against their shared camera target."""
    from native_code_inventory import ACTORS
    sources = {actor: f"game-{actor.lower()}-outing-gifts" for actor in ACTORS}
    active = {actor: tests[name]["observations"] for actor, name in sources.items()
              if tests.get(name, {}).get("state") == "passed"}
    if not current and not any(k.startswith("delivery_camera_") for obs in active.values() for k in obs):
        return {}
    result = {}
    for actor, obs in active.items():
        fields = {k: v for k, v in obs.items() if k.startswith("delivery_camera_")}
        require(all(type(v) is int for v in fields.values()), "Invalid camera counter")
        views = []
        for choice in (1, 2):
            prefix = f"delivery_camera_{choice}_"
            # Store distance from the left limit so the journal counters stay nonnegative.
            start, centre, samples = (fields.pop(prefix+k, -1) for k in ("start", "centre", "samples"))
            item = obs.get("first_gift" if choice == 1 else "second_gift")
            require(centre == (1900 if actor == "Kaeru" else 2500) and
                    centre < start <= 5000 and samples == 26 and
                    type(item) is int and item > 0,
                    f"Missing or incomplete paired view for {actor}, answer {choice}")
            views.append({"start": start-2500, "centre": centre-2500, "samples": samples})
        require(not fields and views[0] == views[1] and obs.get("deliveries") == 2 and
                obs.get("speaker_panels") == 12, f"Camera and gift answer mismatch for {actor}")
        result[actor] = views
    return result


def gift_capacity(tests, *, current=True):
    """Distinguish a bag that starts full from one filled by this visit."""
    from native_code_inventory import ACTORS
    names = {actor: f"game-{actor.lower()}-outing-gifts" for actor in ACTORS}
    active = {actor: tests[name]["observations"] for actor, name in names.items()
              if tests.get(name, {}).get("state") == "passed"}
    if not current and not any(k.startswith("bag_limit_") for obs in active.values() for k in obs):
        for actor, obs in active.items():
            require(obs.get("script_cases") == (10 if actor == "Toro" else 6),
                    "Missing capacity details for a recent gift run")
        return {}
    result = {}
    removed = {"Toro": 117, "Robo": 157, "Usagi": 49, "Inu": 132, "Kaeru": 108}
    for actor, obs in active.items():
        fields = {k: v for k, v in obs.items() if k.startswith("bag_limit_")}
        require(fields == {"bag_limit_refused": 170, "bag_limit_retained": 169,
                           "bag_limit_slot": 169, "bag_limit_warnings": 1,
                           "bag_limit_declines": 1, "bag_limit_discard": removed[actor]}
                and all(type(n) is int for n in fields.values()),
                f"Invalid full bag or final vacancy for {actor}")
        cases, visits, words = gift_trial_counts(actor.lower(), obs, current=current)
        expected = {"script_cases": cases, "gift_game_22": cases, "gift_game_36": cases - 1}
        for service in (6, 23, 27, 37, 41, 44, 45, 73):
            expected[f"gift_game_{service}"] = visits
        if actor == "Toro":
            expected.update(gift_game_12=visits, gift_game_21=words, repeated_place=1)
        elif words:
            expected["gift_game_21"] = words
        actual = {k: v for k, v in obs.items()
                  if k.startswith("gift_game_") or k in ("script_cases", "repeated_place")}
        require(actual == expected and all(type(n) is int for n in actual.values()),
                f"Incorrect gift outcomes or service counts for {actor}")
        result[actor] = fields
    return result


def repeated_destination(tests, *, current=True):
    """Keep the original ten trials readable. A current run includes the repeated name."""
    row = tests.get("game-toro-outing-gifts", {})
    if row.get("state") != "passed":
        return False
    obs = row["observations"]
    if not current and "repeated_place" not in obs and "gift_game_21" not in obs:
        require(obs.get("script_cases") == 10, "Invalid historical gift trial count")
        return False
    cases, visits, words = gift_trial_counts("toro", obs, current=current)
    required = {"script_cases": cases, "repeated_place": 1, "gift_game_21": words,
                "gift_game_22": cases, "gift_game_36": cases - 1, "gift_game_37": visits}
    require(all(type(obs.get(k)) is int and obs[k] == n for k, n in required.items()),
            "Invalid repeated-place trial or gift dispatch counts")
    return True


# Rank, topic, procedure stored in lesson field 11, and number of
# speech commands in the nickname branch. Robo's last three ranks
# belong to the first-day catalog, not the fallback list.
NAME_PROMPTS = {
    "Toro": ((818, 0x2E929, 0x9CB4, 3), (436, 0x5090B, 0x9CB4, 3), (99, 0x6E801, 0x9CB4, 3)),
    "Robo": ((481, 0x185B0, 0xA5C8, 3), (511, 0x1433E, 0xA807, 3),
             (508, 0x14A00, 0xA8A1, 2), (507, 0x14C51, 0xA910, 2),
             (506, 0x14D8A, 0xA998, 3), (499, 0x15CF1, 0xAA35, 4),
             (302, 0x3119C, 0xAAEC, 3), (78, 0x62494, 0xA64C, 3),
             (79, 0x6260D, 0xA6D9, 2), (80, 0x62741, 0xA773, 2)),
}


# Additional field-11 writers in original script order by resident and rank.
# Rank, owning topic, writer, target, spoken nickname lines, accepted answers
# for nickname and player. Two ranks in Toro and one in Usagi have two writers.
LESSON_WRITERS = {
    "Toro": (
        (261, 0x60146, 0x60182, 0xA00A, 3, 1, 1),
        (274, 0x5F0D8, 0x5F172, 0xA00A, 3, 6, 6),
        (563, 0x45887, 0x458C9, 0xA00A, 3, 1, 1),
        (766, 0x33556, 0x33590, 0x9FA0, 2, 1, 1),
        (817, 0x2EC1E, 0x2EC6C, 0x9FA0, 2, 1, 1),
        (828, 0x2DBE3, 0x2DC19, 0x9D98, 3, 1, 1),
        (836, 0x2CFE4, 0x2D016, 0x9D2C, 3, 1, 1),
        (866, 0x2A24B, 0x2A292, 0x9FA0, 2, 1, 1),
        (910, 0x25B60, 0x25BA7, 0x9FA0, 2, 1, 1),
        (911, 0x25A13, 0x25A5A, 0x9FA0, 2, 1, 1),
        (912, 0x25763, 0x2580B, 0x9FA0, 2, 5, 5),
        (913, 0x255BB, 0x2565E, 0x9FA0, 2, 5, 5),
        (924, 0x244FF, 0x24537, 0x9FA0, 2, 1, 1),
        (942, 0x228E7, 0x22927, 0x9EB6, 3, 1, 1),
        (954, 0x2163A, 0x2167C, 0xA00A, 3, 1, 1),
        (985, 0x1C8E7, 0x1C9D7, 0x9FA0, 2, 4, 5),
        (987, 0x1C3E1, 0x1C46F, 0xA00A, 3, 1, 1),
        (996, 0x1B53A, 0x1B58B, 0x9E14, 4, 1, 1),
        (1044, 0x15AA9, 0x15B50, 0x9F22, 3, 1, 1),
        (1045, 0x158FE, 0x15953, 0x9F22, 3, 1, 1),
        (1046, 0x1574A, 0x157AA, 0x9FA0, 2, 1, 2),
        (1047, 0x1532B, 0x153B0, 0x9FA0, 2, 2, 3),
        (1047, 0x1532B, 0x155CD, 0x9FA0, 2, 3, 3),
        (1048, 0x14E59, 0x14F26, 0x9F22, 3, 2, 2),
        (1048, 0x14E59, 0x14FB4, 0x9F22, 3, 2, 2),
        (1050, 0x14539, 0x146A8, 0x9F22, 3, 2, 2),
        (1051, 0x143E9, 0x14433, 0x9F22, 3, 1, 1),
        (1052, 0x142C2, 0x14322, 0x9F22, 3, 1, 1),
        (1053, 0x14036, 0x14100, 0x9F22, 3, 2, 2),
        (1056, 0x138D5, 0x13943, 0x9E14, 4, 1, 1),
    ),
    "Usagi": (
        (1, 0x4EC9A, 0x4ED01, 0x4EB8F, 4, 1, 1),
        (4, 0x4F4CF, 0x4F529, 0x4F401, 3, 1, 1),
        (150, 0x3F221, 0x3F29C, 0x3F18C, 6, 1, 1),
        (153, 0x3EA2A, 0x3EAA3, 0x3E95E, 3, 1, 1),
        (159, 0x3D823, 0x3D889, 0x3D7A9, 3, 1, 1),
        (160, 0x3D61E, 0x3D6B8, 0x3D5A1, 3, 2, 2),
        (161, 0x3D45B, 0x3D4BA, 0x3D3A5, 4, 1, 1),
        (163, 0x3CFD0, 0x3D023, 0x3CF1E, 4, 1, 1),
        (170, 0x3C265, 0x3C2EC, 0x3C1B7, 3, 2, 3),
        (172, 0x3BCC5, 0x3BD1C, 0x3BC42, 3, 1, 1),
        (178, 0x3B331, 0x3B417, 0x3B295, 6, 2, 2),
        (184, 0x3AA1B, 0x3AA92, 0x3A965, 5, 1, 1),
        (185, 0x3A841, 0x3A891, 0x3A7D2, 3, 1, 1),
        (186, 0x3A651, 0x3A6BD, 0x3A5B9, 4, 1, 1),
        (187, 0x3A2E4, 0x3A3AE, 0x3A20F, 5, 1, 1),
        (188, 0x3A007, 0x3A159, 0x39F5A, 3, 3, 3),
        (189, 0x39C61, 0x39CC3, 0x39BCA, 6, 1, 1),
        (190, 0x39AA0, 0x39B03, 0x39A0E, 6, 1, 1),
        (192, 0x39591, 0x3961C, 0x393DC, 4, 2, 2),
        (192, 0x39591, 0x397C4, 0x394C4, 6, 2, 2),
        (193, 0x392B3, 0x392FD, 0x391A3, 5, 1, 1),
        (195, 0x38F8D, 0x38FDF, 0x38E4F, 6, 1, 1),
        (196, 0x38ABD, 0x38B85, 0x389D6, 4, 3, 2),
    ),
    "Inu": (
        (83, 0x51A20, 0x51B97, 0x5196A, 4, 2, 2),
    ),
}


def lesson_inputs(actor):
    """Expand each writer to its two independent input records."""
    for rank, topic, store, target, lines, nickname, player in LESSON_WRITERS.get(actor, ()):
        queued = actor == "Toro" and rank in (913, 912, 274)
        prior = queued or (actor, rank) in (("Toro", 985), ("Usagi", 188))
        continues = ((actor == "Toro" and rank in (261, 1047))
                     or (actor == "Usagi" and rank in (159, 161, 163)))
        for row in (0, 600):
            yield dict(rank=rank, topic=topic, store=store, target=target, row=row,
                       lines=0 if row else lines, editors=2 + prior - (row == 600 and continues),
                       answers=player if row else nickname, free=163 + prior, visits=1 + queued,
                       repeat=int(topic == 0x60146 and row == 600))


def lesson_writer_totals(actor):
    sites = [(topic, target) for _, topic, target, _ in NAME_PROMPTS.get(actor, ())]
    sites.extend((topic, target) for _, topic, _, target, *_ in LESSON_WRITERS.get(actor, ()))
    return len(sites), len({t for _, t in sites})


def lesson_reply_counts(actor):
    fields = {}
    for case in lesson_inputs(actor):
        key = f"lesson_reply_{case['store']}_"
        for field in ("rank", "topic", "target", "free", "visits"):
            fields[key + field] = case[field]
        for field in ("lines", "editors", "answers", "repeat"):
            fields[key + field + "_" + str(case["row"])] = case[field]
    return fields


def lesson_records(tests, prefix, counts, current):
    """Match one family of observations to the resident's own lesson test."""
    from native_code_inventory import ACTORS
    sources = {f"game-{actor.lower()}-lesson-categories": actor for actor in ACTORS}
    fields = {name: {k: v for k, v in test.get("observations", {}).items() if k.startswith(prefix)}
              for name, test in tests.items()}
    if not current and not any(fields.values()):
        return {}
    rows = {}
    for name, found in fields.items():
        actor = sources.get(name)
        if actor is None or tests[name].get("state") != "passed":
            require(not found, f"Unexpected {prefix}observation in {name}")
            continue
        require(found == counts(actor) and all(type(n) is int for n in found.values()),
                f"Invalid {prefix}observations for {actor}")
        if found:
            rows[actor] = found
    return rows


def lesson_replies(tests, *, current=True):
    """Keep the original 13 name prompts separate from the 54 other writers."""
    return lesson_records(tests, "lesson_reply_", lesson_reply_counts, current)


# Counts follow the independent transcript for each resident. The final
# address is the reply after the isolated 60-step backup prompt.
CONTACT_ENDINGS = {
    "Toro": ((51, 131, 1, 1), 16407),
    "Robo": ((33, 37, 1, 1), 16425),
    "Usagi": ((27, 1, 1, 1), 16467),
    "Inu": ((68, 31, 2, 0), 16463),
    "Kaeru": ((526, 1445, 1, 1), 16194),
}


# Coordinates in the original roster before the dispatcher removes a subject.
STOCK_LOOKUPS = ((0, 914, 30), (0, 938, 17), (1, 186, 3))
INU_HISTORY_RANKS = (253, 249, 374, 371, 368, 367, 366, 354)


def lookup_controls(tests, *, current=True):
    """These visits are deliberately separate from the ordinary VM masks."""
    expected = {f"lookup_repeat_{actor}_{rank}_{reset}": reset
                for actor, rank, _ in STOCK_LOOKUPS for reset in range(2)}
    expected.update({f"lookup_third_{partner}_{rank}_{mode}": int(mode == 1)
                     for partner in (14, 34) for rank in INU_HISTORY_RANKS for mode in range(3)})
    driver = "game-topic-conditions"
    found = {}
    for test, data in tests.items():
        fields = {k: v for k, v in data.get("observations", {}).items()
                  if k.startswith(("lookup_repeat_", "lookup_third_"))}
        if fields:
            require(test == driver and data.get("state") == "passed" and
                    data.get("programs") == ["room-talk-state-tests.exe"] and
                    data.get("scripts") == ["test_room_text.py"], "Invalid lookup control owner")
            require(fields == expected and all(type(n) is int for n in fields.values()),
                    "Incorrect lookup control results")
            found = fields
    if current and tests.get(driver, {}).get("state") == "passed":
        require(found, "No checks of lookup reuse and imported marks")
    return found


def verify_condition_order(actor, record, index):
    checks = checked_condition_order(actor, record, TOPIC_CONDITION_LAYOUTS[actor])
    prefix = actor.lower()+"_choice_"
    require(all(type(index.get(prefix+k)) is int and index[prefix+k] == n for k, n in checks.items()),
            f"Topic order or decisions disagree for {actor}")


def topic_condition_groups(tests, maps, *, current=True):
    """Use one tile per test. A source comment never counts as a second outcome."""
    index = tests.get("game-actor-script-index", {}).get("observations", {})
    if not maps or not any("_choice_" in k for k in index):
        return {}
    history = imported_contact_results(tests, current=current)
    stock = lookup_controls(tests, current=current)
    result = {}
    for actor, record in maps.items():
        verify_condition_order(actor, record, index)
        details = {(rank, n): kind for rank, n, _, kind in TOPIC_CONDITIONS[actor]}
        marks = []
        for rank, row in enumerate(record["returns"]):
            observed = record["decisions"][int(row[:3], 16)]
            require(set(observed) <= set("0123"), "Invalid observed direction")
            for n, bit in enumerate(observed):
                kind = details.get((rank, n))
                if bit != "3" and ((kind == "H" and history) or (kind == "W" and stock)):
                    marks.append(kind)
                else:
                    marks.append(bit)
        result[actor] = {"marks": "".join(marks), "review": TOPIC_CONDITIONS[actor]}
    return result


def topic_exit_groups(tests, maps, *, current=True):
    """Align the isolated controls to their own return, never the whole topic."""
    if not maps or not all("returns" in row for row in maps.values()):
        return {}
    history = imported_contact_results(tests, current=current)
    controls = lookup_controls(tests, current=current)
    isolated = {}
    if history:
        isolated["Robo", 252, 1] = "H"
        for rank in INU_HISTORY_RANKS:
            isolated["Inu", rank, 0] = "H"
    if controls:
        for actor, rank, _ in STOCK_LOOKUPS:
            isolated[("Toro", "Robo")[actor], rank, 0] = "W"
    groups = {}
    for actor, packed in maps.items():
        statuses = []
        for rank, row in enumerate(packed["returns"]):
            for i, start in enumerate(range(3, len(row), 3)):
                value = int(row[start:start+3], 16)
                control = isolated.pop((actor, rank, i), None)
                require(not control or value & 2, "A refusal test points to an acceptance")
                if value & 1:
                    status = "D" if value & 2 else "A"
                else:
                    status = control or "-"
                statuses.append(status)
        groups[actor] = "".join(statuses)
    require(not isolated, "An isolated lookup points outside the roster")
    return groups


def contact_endings(tests, *, current=True):
    """Keep the live selector separate from the three word controls."""
    main, control = "game-topic-conditions", "game-roster-history"
    expected = {
        main: {f"draw_exit_{actor.lower()}_{i}": n
               for actor, (counts, _) in CONTACT_ENDINGS.items() for i, n in enumerate(counts)},
        control: {f"probe_reply_{actor.lower()}_{row}": reply
                  for actor, (_, reply) in CONTACT_ENDINGS.items() for row in (1, 163, 600)},
    }
    recorded = {name: {k: v for k, v in data.get("observations", {}).items()
                       if k.startswith(("draw_exit_", "probe_reply_"))} for name, data in tests.items()}
    if not current and not any(recorded.values()):
        return {}
    complete = set()
    for name, values in recorded.items():
        data = tests[name]
        if name not in expected or data.get("state") != "passed":
            require(not values, f"Unexpected return fields in {name}")
            continue
        require(data.get("programs") == ["room-talk-state-tests.exe"] and
                data.get("scripts") == ["test_room_text.py"], f"Wrong return evidence owner for {name}")
        require(values == expected[name] and all(type(n) is int for n in values.values()),
                f"Invalid conversation return counts for {name}")
        counters = data["observations"]
        if name == main:
            for n, key in enumerate(("direct", "second_choices", "third_choices", "backup_returns")):
                total = sum(v[n] for v, _ in CONTACT_ENDINGS.values())
                require(type(counters.get(key)) is int and counters[key] == total,
                        f"Conversation totals disagree for {key}")
        else:
            require(type(counters.get("controlled_questions")) is int and
                    counters["controlled_questions"] == len(values), "Incomplete isolated backup prompts")
        complete.add(name)
    return CONTACT_ENDINGS if complete == expected.keys() else {}


def profile_farewell(actor, rank, row):
    if actor == "Toro":
        return 0x7D5FA
    if row == 0:
        return {508: 0x5BEC3, 506: 0x5BEC3, 499: 0x5BEA5}.get(rank, 0x5BEEC)
    return 0x5BEEC


def profile_name_counts(actor):
    counters = {}
    for rank, topic, callback, lines in NAME_PROMPTS.get(actor, ()):
        prefix = f"profile_name_{rank}_"
        counters.update({prefix + "topic": topic, prefix + "callback": callback, prefix + "lines": lines,
                         prefix + "nickname": profile_farewell(actor, rank, 0),
                         prefix + "player": profile_farewell(actor, rank, 600),
                         prefix + "editors": 3 if topic == 0x5090B else 4,
                         prefix + "answers": 3 if topic in (0x5090B, 0x3119C) else 2})
    return counters


# Only these Robo prompts use the dictionary entry in a later line.
ROBO_STOCK_LINES = {
    511: 0x1440A, 508: 0x14B8A, 507: 0x14D13, 506: 0x14E51,
    78: 0x6256D, 79: 0x626CE, 80: 0x627E9,
}


def species_entries(actor):
    """Row 1 is the species, distinct from both the nickname and the player."""
    for rank, topic, target, lines in NAME_PROMPTS.get(actor, ()):
        special = actor != "Robo" or rank in (499, 302)
        reused = ROBO_STOCK_LINES.get(rank, 0) if actor == "Robo" else 0
        yield dict(rank=rank, topic=topic, target=target, row=1, lines=lines if special else 0,
                   editors=1 if reused else 2, answers=2 if topic == 0x3119C else 1,
                   free=164 if topic == 0x6E801 else 163,
                   farewell=profile_farewell(actor, rank, 0 if special else 1), reused=reused)
    for entry in lesson_inputs(actor):
        if entry["row"] == 0:
            yield dict(entry, row=1)


def species_key(entry):
    return "species_" + (f"writer_{entry['store']}" if "store" in entry else f"prompt_{entry['rank']}")


def species_counts(actor):
    entries = list(species_entries(actor))
    counts = dict(species_stock_row=1, species_inputs=len(entries))
    for entry in entries:
        prefix = species_key(entry) + "_"
        for field in ("topic", "target", "lines", "editors", "answers", "free",
                      "farewell", "reused", "visits", "repeat"):
            if field in entry:
                counts[prefix + field] = entry[field]
    return counts


def repeat_word_counts(actor):
    from native_code_inventory import ACTORS
    from room_outing_cases import REPEAT_WORD_MESSAGES, repeat_word_groups
    return {"repeat_label_pc": REPEAT_WORD_MESSAGES[ACTORS.index(actor)], "repeat_label_texts": 73,
            **{f"repeat_label_class_{1 << arm}": (1 << (2 * len(values))) - 1
               for arm, values in enumerate(repeat_word_groups())}}


def repeat_word_results(tests, *, current=True):
    checked = lesson_records(tests, "repeat_label_", repeat_word_counts, current)
    for actor in checked:
        row = tests[f"game-{actor.lower()}-lesson-categories"]
        require(row.get("programs") == ["room-talk-state-tests.exe"] and
                row.get("scripts") == ["test_room_text.py"], "Unexpected repeated word check")
    return checked


def species_results(tests, *, current=True):
    return lesson_records(tests, "species_", species_counts, current)


def profile_name_results(tests, *, current=True):
    """Match both inputs to the resident's own word prompts."""
    return lesson_records(tests, "profile_name_", profile_name_counts, current)


def town_lessons(tests, *, current=True):
    """Check all the town replies and Kaeru's subsequent creature question."""
    from native_code_inventory import ACTORS
    names = {actor: f"game-{actor.lower()}-lesson-categories" for actor in ACTORS}
    fields = {actor: {k: v for k, v in tests.get(name, {}).get("observations", {}).items()
                      if k.startswith("town_")} for actor, name in names.items()}
    if not current and not any(fields.values()):
        return {}
    result = {}
    for actor, name in names.items():
        if tests.get(name, {}).get("state") != "passed":
            continue
        row = fields[actor]
        expected = {"town_lesson_answers": 2 if actor in ("Usagi", "Kaeru") else 1}
        if actor == "Kaeru":
            expected.update(town_creature_named=2, town_creature_skipped=1)
        require(row == expected and all(type(n) is int for n in row.values()),
                f"Invalid calendar town lesson for {actor}")
        result[actor] = row
    return result


def sender_lessons(tests, *, current=True):
    """Return each actor's lesson index for no letter and for all five senders."""
    from native_code_inventory import ACTORS
    result = {}
    indices = ("none", "0", "1", "2", "3", "4")
    names = {actor: f"game-{actor.lower()}-lesson-categories" for actor in ACTORS}
    if not current and not any(k.startswith("sender_memo_") for name in names.values()
                               for k in tests.get(name, {}).get("observations", {})):
        return result
    for actor, name in names.items():
        record = tests.get(name)
        if not record or record["state"] != "passed":
            continue
        row = {k: v for k, v in record["observations"].items() if k.startswith("sender_memo_")}
        expected = {f"sender_memo_{key}": 2 if key == "none" else 1 for key in indices}
        require(row == expected and all(type(n) is int for n in row.values()),
                f"Missing or invalid introductory memo for {actor}")
        result[actor] = [row[f"sender_memo_{k}"] for k in indices]
    return result


def kaeru_childhood(tests, *, current=True):
    record = tests.get("game-kaeru-lesson-categories")
    if not record or record["state"] != "passed":
        return {}
    counts = {k: v for k, v in record["observations"].items() if k.startswith("childhood_")}
    if not current and not counts:
        return {}
    require(counts == dict(childhood_named=6, childhood_fallback=9, childhood_restored=3, childhood_removed=3)
            and all(type(n) is int for n in counts.values()), "Incomplete card history in the childhood story")
    return counts


# (PCM frames, original loop start) for the nineteen room tracks in disc order.
ROOM_LOOPS = (
    (1368419, 2390), (1305549, 594), (1211886, 26133),
    (1372984, 778), (1304239, 21677), (1513704, 1647), (1295383, 2210), (1274440, 711), (1584603, 1558),
    (1392550, 4511), (1355904, 4612), (1314457, 1500),
    (1474305, 466), (1675076, 2925), (1360269, 273), (1710832, 1125), (1444075, 814),
    (1562103, 0), (1672083, 195),
)


def rotation_routes():
    """Expected draws and sample positions, independent of the C++ voice player."""
    index = 0
    for start, limit in ((6, 9), (9, 15), (15, 18), (18, 25)):
        for old in range(start, limit):
            end, begin = ROOM_LOOPS[old-6]
            offset = begin + (600*44100-begin) % (end-begin)
            for draw in range(limit-start-1):
                target = start+draw
                if target == old:
                    target += 1
                restart = max(ROOM_LOOPS[target-6][1], (44100*1001*27+29999)//30000)
                simultaneous = 1 + len(range(index, 283, 84))
                yield old, draw, target, offset, 77988, restart, simultaneous
                index += 1


def check_shiritori_audio(tests, *, current=True):
    """Three captured Toro batches, each at five levels on the null output."""
    test = tests.get("game-shiritori-cues")
    if not test or test["state"] != "passed":
        return
    found = {k: v for k, v in test.get("observations", {}).items() if k.startswith("loss_")}
    if not current and not found:
        return
    expected = dict(loss_room_words=5, loss_left_words=5, loss_right_words=5,
                    loss_seat_ends=30, loss_word_frames=76249, loss_seat_frames=22372)
    require(test["programs"] == ["post-profile-tests.exe"] and test["scripts"] == [] and
            found == expected and all(type(v) is int for v in found.values()),
            "Missing or misattributed Shiritori loss PCM")


def rotation_summary(tests, *, current=True):
    """Include actual timer transitions and the separate simultaneous queue test."""
    test = tests.get("game-music-rotation")
    if not test or test["state"] != "passed":
        return {}
    obs = test["observations"]
    if not current and not any(k.startswith("timed_") for k in obs):
        return {}  # Earlier records can still be displayed as stale.
    expected = {
        "music_groups": 4, "music_choices": 84, "deadline_seconds": 600, "retry_seconds": 180,
        "fade_out_ticks": 53, "fade_in_ticks": 27, "tail_frames": 77988, "music_queues": 11,
        "timed_banks": 19, "timed_draws": 84, "timed_pairs": 73, "timed_loops": 84,
        "timed_steady": 123016753, "timed_fades": 84*77988, "timed_arrivals": 124671556,
        "timed_effects": 283, "timed_effect_frames": 3716288, "timed_character": 84,
        "timed_character_frames": 84*67704, "timed_completed": 283+84,
        "timed_menu_switch": 1, "timed_invitation_hold": 1, "timed_invitation_bank": 9,
        "timed_invitation_argument": 6, "timed_invitation_activity": 344,
    }
    for old, draw, target, offset, _, restart, voices in rotation_routes():
        expected[f"timed_pick_{old}_{draw}"] = target
        expected[f"timed_offset_{old}"] = offset
        expected[f"timed_restart_{target}"] = restart
        expected[f"timed_voices_{old}_{draw}"] = voices
    names = ("room_bank", "next_bank", "rearmed_bank")
    outing = current or any(k.startswith("timed_trip_") for k in obs)
    if outing:
        names += ("timed_trip_scene", "timed_trip_rotation", "timed_trip_away", "timed_trip_home",
                  "timed_trip_away_activity", "timed_trip_home_activity", "timed_trip_away_quiet",
                  "timed_trip_home_quiet")
        expected.update(timed_trip_fades=3, timed_trip_preloads=2, timed_trip_starts=3, timed_trip_devices=0)
    if current or any(k.startswith(("timed_option_", "timed_expiry_")) for k in obs):
        expected.update(timed_option_se=4, timed_option_bgm=4, timed_expiry_music=10,
                        timed_expiry_repeats=0, timed_expiry_menu=13)
    if current or any(k.startswith("timed_diary_") for k in obs):
        expected.update(timed_diary_voices=6, timed_diary_silent_edges=2, timed_diary_delay=35)
    require(obs.keys() == expected.keys() | set(names) and
            all(type(value) is int for value in obs.values()) and
            all(obs[k] == value for k, value in expected.items()), "Incomplete timed music queues")
    first, second, third = (obs[k] for k in names[:3])
    require(9 <= first <= 13 and 9 <= second <= 14 and 9 <= third <= 14 and first != second != third,
            "Unexpected noon track sequence")
    if outing:
        require(obs["timed_trip_rotation"] == third and 1 <= obs["timed_trip_scene"] <= 19 and
                all(9 <= obs[key] <= 13 and 1 <= obs[key+"_activity"] <= 1294 and
                    1 <= obs[key+"_quiet"] <= 6400 for key in ("timed_trip_away", "timed_trip_home")),
                "Missing music on the first outing or back home")
    return obs


def validate_record(run, *, archived=False):
    """Reject malformed, edited or incomplete records before deriving any green cells."""
    require(run["schema"] == 1 and run["platform"] == "Windows x64" and run["configuration"] == "Release"
            and run["audio"] == "null" and run["windows"] is False, "Unknown verification mode")
    require(REVISION.fullmatch(run["source_revision"]) and
            re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\+00:00", run["completed_utc"]),
            "Missing revision or completion time")
    require(valid_stamp(run["source"]) and set(run["inputs"]) == set(MEDIA_INPUTS)
            and all(valid_stamp(v) for v in run["inputs"].values()), "Missing or invalid inputs")
    require(all(SHA256.fullmatch(run[key]) for key in
                ("plan_sha256", "junit_sha256", "log_sha256", "registration_sha256")), "Missing log or input hash")
    require(isinstance(run["duration_ms"], int) and run["duration_ms"] >= 0, "Invalid run duration")
    require(run["tests"] and "dokodemo-game.exe" in run["binaries"], "No run or game executable")
    for binary, sha in run["binaries"].items():
        require(re.fullmatch(r"[\w-]+\.exe", binary, re.ASCII) and SHA256.fullmatch(sha), "Invalid executable record")
    programs = set()
    for name, result in run["tests"].items():
        require(TEST_ID.fullmatch(name) and result["state"] in {"passed", "failed"} and
                type(result["cmake_line"]) is int and result["cmake_line"] > 0 and
                isinstance(result["duration_ms"], int) and result["duration_ms"] >= 0 and
                SHA256.fullmatch(result["output_sha256"]), f"Invalid result for {name}")
        require(all(re.fullmatch(r"[\w-]+\.py", path, re.ASCII) for path in result["scripts"]) and
                (result["programs"] or result["scripts"]), f"Unknown runner for {name}")
        programs.update(result["programs"])
        require(all(TEST_ID.fullmatch(k) and type(n) is int and n >= 0
                    for k, n in result["observations"].items()), f"Invalid counters for {name}")
    require(programs == run["binaries"].keys(), "Programs do not match test registrations")
    program_summary(run["tests"], run.get("script_coverage"), archived=archived)
    actor_command_summary(run["tests"])
    cue_summary(run["tests"])
    check_shiritori_audio(run["tests"], current=not archived)
    rotation_summary(run["tests"], current=False)
    trait_expiry(run["tests"], current=False)
    kaeru_childhood(run["tests"], current=False)
    sender_lessons(run["tests"], current=False)
    town_lessons(run["tests"], current=False)
    profile_name_results(run["tests"], current=False)
    lesson_replies(run["tests"], current=False)
    species_results(run["tests"], current=False)
    repeat_word_results(run["tests"], current=False)
    contact_endings(run["tests"], current=False)
    lookup_controls(run["tests"], current=False)
    repeated_destination(run["tests"], current=False)
    gift_capacity(run["tests"], current=False)
    delivery_views(run["tests"], current=False)
    guest_responses(run["tests"], current=False)
    invitation_results(run["tests"], current=False)
    partner_replies(run["tests"], current=False)
    guest_profile_replies(run["tests"], current=False)
    lesson_selectors(run["tests"], current=False)
    directed_questions(run["tests"], current=False)
    outing_lessons(run["tests"], current=False)
    calendar_decisions(run["tests"], current=False)
    calendar_decisions(run["tests"], current=False, initial=True)
    calendar_inputs(run["tests"], current=False)
    toro_calendar_words(run["tests"], current=False)
    calendar_selections(run["tests"], current=False)
    new_year_contacts(run["tests"])
    first_moves(run["tests"], current=False)
    controller_input(run["tests"], current=False)
    title_storage(run["tests"], current=False)
    title_changes(run["tests"], current=False)
    title_replacement(run["tests"], current=False)
    check_name_keys(run["tests"], current=not archived)
    title_lighting(run["tests"], current=not archived)
    hall_camera(run["tests"], current=False)
    selection_focus(run["tests"], current=False)
    checked_ratings(run["tests"], current=False)
    checked_grammar(run["tests"], current=not archived)
    menu_dispatch(run["tests"], current=not archived)
    activity_tables(run["tests"], current=False)
    card_reports(run["tests"], current=False)
    card_story_results(run["tests"], current=False)
    card_review_results(run["tests"], current=False)
    opening_presents(run["tests"], current=False)
    gift_exchanges(run["tests"], current=False)
    gift_replies(run["tests"], current=False)
    posture_results(run["tests"], current=False)
    attention_contacts(run["tests"], current=False)
    return_letters(run["tests"], current=False)
    outing_returns(run["tests"], current=False)
    roof_conversations(run["tests"], current=False)
    store_camera(run["tests"], current=False)
    store_greeting(run["tests"], current=False)
    near_walks(run["tests"], current=False)
    outing_greetings(run["tests"], current=False)
    phone_visits(run["tests"], current=False)
    require(run["record_sha256"] == digest({k: v for k, v in run.items() if k != "record_sha256"}),
            "The run record changed. Regenerate it from a complete test log.")


def verification(root, features, plan, run=None, local=None):
    """Compute every state anew. No passed flags from the requirements file."""
    ordered = check_plan(root, plan, features)
    stale = []
    if run is None:
        stale.append("No Release run has been recorded.")
    else:
        changed = run.get("source") != source_stamp(root)
        validate_record(run, archived=changed)
        if changed:
            stale.append("Build, package or test sources changed.")
        if run["plan_sha256"] != plan_stamp(plan, features):
            stale.append("Requirements or feature bindings changed.")
        if plan_tests(plan) != run["tests"].keys():
            stale.append("The registered tests differ from the plan.")
        if local is not None:
            for field in ("inputs", "binaries"):
                if local[field] != run[field]:
                    stale.append(f"Local {field} differ from the recorded run.")
            links = {name: {k: row[k] for k in ("programs", "scripts")} for name, row in run["tests"].items()}
            if local["commands"] != links:
                stale.append("Local test commands use different runners.")

    results = run["tests"] if run else {}
    if not stale:
        rotation_summary(results)
        trait_expiry(results)
        kaeru_childhood(results)
        sender_lessons(results)
        town_lessons(results)
        profile_name_results(results)
        lesson_replies(results)
        species_results(results)
        repeat_word_results(results)
        contact_endings(results)
        lookup_controls(results)
        repeated_destination(results)
        gift_capacity(results)
        delivery_views(results)
        guest_responses(results)
        invitation_results(results)
        partner_replies(results)
        guest_profile_replies(results)
        lesson_selectors(results)
        directed_questions(results)
        outing_lessons(results)
        calendar_decisions(results)
        calendar_decisions(results, initial=True)
        calendar_inputs(results)
        toro_calendar_words(results)
        calendar_selections(results)
        new_year_contacts(results)
        first_moves(results)
        controller_input(results)
        title_storage(results)
        title_changes(results)
        title_replacement(results)
        hall_camera(results)
        selection_focus(results)
        checked_ratings(results)
        menu_dispatch(results)
        activity_tables(results)
        card_reports(results)
        card_story_results(results)
        card_review_results(results)
        imported_contact_results(results)
        opening_presents(results)
        gift_exchanges(results)
        gift_replies(results)
        posture_results(results)
        attention_contacts(results)
        return_letters(results)
        outing_returns(results)
        roof_conversations(results)
        store_camera(results)
        store_greeting(results)
        near_walks(results)
        outing_greetings(results)
        phone_visits(results)
    tests = {name: "unverified" if stale else results[name]["state"] for name in sorted(plan_tests(plan))}
    verified_targets = all(tests[name] == "passed" for name in plan["prerequisites"])
    states = requirement_states(ordered, tests, verified_targets)
    counts = Counter(states.values())
    feature_status = {}
    for group in features["groups"]:
        for item in group["items"]:
            related = [p["id"] for p in parts(plan) if item["id"] in p["tiles"]]
            feature_status[item["id"]] = {"requirements": related,
                "passed": sum(states[k] == "passed" for k in related)}
    return {
        "modules": plan["modules"], "prerequisites": plan["prerequisites"],
        "states": states, "tests": tests, "features": feature_status, "stale": stale,
        "ready": counts["passed"] == len(states), "verified_targets": verified_targets,
        "source_revision": run["source_revision"] if run else None,
        "game_sha256": run["binaries"]["dokodemo-game.exe"] if run else None,
        "run": run,
    }
