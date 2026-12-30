"""Build the coverage map from the feature inventory and a single Windows run."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import re

from native_code_inventory import ACTORS, CPP_TEXT, collect_code
from native_verification import (ROOT, activity_tables, actor_command_summary, calendar_decisions, calendar_inputs, calendar_selections,
                                 hall_camera, title_buttons, title_changes, title_replacement, title_storage,
                                 selection_focus,
                                 CONTROLLER_BUTTONS, KEYBOARD_KEYS, controller_input, cue_summary, first_moves, load_json, menu_dispatch, new_year_contacts,
                                 checked_ratings, contact_endings, lookup_controls, outing_lessons, near_walks, outing_greetings, program_summary, store_camera, store_greeting, topic_condition_groups, topic_exit_groups, verification)
from render_native_status_images import (
    acceptance_counts, badge_svg, code_badge_svg, format_progress_percent, map_badge_svg, map_svg,
)

STATUSES = {"missing", "basic", "exact"}
PLACEHOLDER = "__NATIVE_COVERAGE_DATA__"
RUN = ROOT / "docs/native-run.json"


def unpack_questions(stats, stem, count, bits):
    """Counters are chunks of 48 bits. The last chunk may include zero padding."""
    per_word = 48 // bits
    n = (count + per_word - 1) // per_word
    prefix = stem + "_cells_"
    keys = [prefix + str(i) for i in range(n)]
    if {k for k in stats if k.startswith(prefix)} != set(keys):
        raise ValueError(f"Incomplete {stem} identifiers")
    cells = []
    for key in keys:
        left = min(per_word, count - len(cells))
        value = stats[key]
        if type(value) is not int or not 0 <= value < 1 << (left * bits):
            raise ValueError(f"Bad {stem} padding")
        cells.extend((value >> (bits * i)) & ((1 << bits) - 1) for i in range(left))
    return cells


def question_union(first, later):
    """Count each question and each of its labels just once in a single run."""
    size = first["ask_sites_total"]
    if not 0 < size < 4096:
        raise ValueError("Invalid question denominator")
    cold = unpack_questions(first, "question", size, 8)
    repeat = unpack_questions(later, "revisit", size, 24)
    seen = []
    widths = []
    for base, extra in zip(cold, repeat):
        width = extra >> 18 & 31
        if not width or (base and not 64 < base < 128) or bool(extra & 0x3ffff) != bool(extra >> 23):
            raise ValueError("Incomplete direct question outcomes")
        seen.append((base & 63) | (extra & 0x3ffff) << 6)
        widths.append(width)
    total = sum(widths)
    if first["ask_edges_total"] != total:
        raise ValueError("Label counts disagree across passes")
    for record, mask in ((first, 63), (later, 0xffffc0)):
        rows = [n for n, value in zip(widths, seen) if value & mask]
        if (len(rows), sum(rows)) != (record["direct_questions"], record["direct_answers"]):
            raise ValueError("Question order disagrees with direct answer counts")
    active = [n for n, value in zip(widths, seen) if value]
    guard = later.get("guard_ordinal")
    if any(key.startswith("guard_") for key in later):
        outcomes = tuple(later.get("guard_"+name) for name in ("entries", "writes", "skips"))
        if (type(guard) is not int or not 1 <= guard <= size or seen[guard-1]
                or widths[guard-1] != 2 or outcomes != (2, 1, 2)):
            raise ValueError("Guard result conflicts with direct question outcomes")
    return {"size": size, "labels": total, "sites": len(active), "answers": sum(active),
            "initial": sum(bool(value & 1) for value in seen),
            "first_six": first["direct_questions"], "revisit": later["direct_questions"],
            "phases": "".join("A" if v & 1 else "B" if v & 63 else "C" if v else
                              "G" if i == guard else "-" for i, v in enumerate(seen, 1))}


def conversation_results(status):
    if status["stale"] or not status["run"]:
        return None
    tests = status["run"]["tests"]
    results = {}
    for actor in ("Toro", "Robo", "Usagi", "Inu", "Kaeru"):
        records = [tests.get(f"game-{actor.lower()}-roster-{mode}") for mode in ("sweep", "revisit")]
        if not all(r and r["state"] == "passed" and "room-talk-state-tests.exe" in r["programs"]
                   for r in records):
            return None
        results[actor] = question_union(*(r["observations"] for r in records))
    return results


def case_layout(tests):
    columns = [
        ("Talk", "resume-talk"), ("Lesson", "resume-lesson"), ("Types", "lesson-categories"),
        ("Full", "vocabulary-capacity"), ("Edit", "reading-confirmation"),
        ("Load", "reading-resume"), ("Place", "location-lesson"),
        ("Series", "room-continuity"), ("Diary", "diary-evening"), ("Dates", "catalog"), ("Rumor", "rumors"),
        ("Jan 1", "new-year-contact"), ("00:00", "midnight-contact"),
        ("Night", "room-night"), ("Wake", "room-wake"), ("Invites", "room-invitations"),
        ("Letters", "room-letters"), ("Ending", "ending"), ("Answers", "answers"), ("Sweep", "roster-sweep"),
        ("Revisit", "roster-revisit"), ("Replies", "invitation-answers"), ("Dreams", "sleep-replies"), ("Trip", "home-offers"), ("Places", "day-places"),
        ("Gift", "outing-gifts"), ("Unlock", "earned-trips"), ("Visit", "place-revisits"),
        ("Tour", "trip-series"), ("Known", "familiar-trips"), ("Hours", "travel-periods"),
        ("Jobs", "scene-jobs"),
        ("Meet", "friends-menu"), ("Long", "long-session"),
        ("Ask", "first-questions"), ("Guest", "visitors"), ("Topics", "guest-topics"),
        ("Teach", "guest-lessons"), ("24 days", "earned-stay"),
    ]
    actors = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")
    matrix, remaining = [], set(tests)
    for actor in actors:
        names = [f"game-{actor.lower()}-{key}" for _, key in columns]
        if not set(names) <= remaining:
            raise ValueError(f"Incomplete companion matrix for {actor}")
        remaining.difference_update(names)
        matrix.append({"title": actor, "tests": names})
    prefixes = tuple(f"game-{actor.lower()}-" for actor in actors)
    others = []
    for label, group in (
        ("Companions", {t for t in remaining if t.startswith(prefixes)}),
        ("Game and platform", {t for t in remaining if t.startswith("game-") and not t.startswith(prefixes)}),
        ("Build and components", {t for t in remaining if not t.startswith("game-")}),
    ):
        others.append({"title": label, "tests": sorted(group)})
    return {"columns": [c[0] for c in columns], "actors": matrix, "other": others}


def owner_line(source, function, expression):
    """Locate a reviewed expression inside one function, excluding comments and literals."""
    code = CPP_TEXT.sub(lambda match: re.sub(r"[^\n]", " ", match[0]), source)
    definition = re.compile(r"(?<![\w:])" + re.escape(function) +
                            r"\s*\((?:[^;{}()]|\([^;{}()]*\))*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:try\s*)?\{")
    matches = list(definition.finditer(code))
    if len(matches) != 1:
        raise ValueError(f"{function} needs a single definition")
    start = matches[0].end()
    depth = 1
    for brace in re.finditer(r"[{}]", code[start:]):
        depth += 1 if brace[0] == "{" else -1
        if not depth:
            break
    if depth or "\n" in expression or expression != expression.strip() or len(expression) < 8:
        raise ValueError(f"Invalid expression in {function}")
    body = code[start:start + brace.start()]
    if body.count(expression) != 1:
        raise ValueError(f"Expected one occurrence of {expression!r} in {function}")
    return 1 + code.count("\n", 0, start + body.index(expression))


def effect_reference(status):
    """The bank comparison can stand on its own without any actor traces."""
    name = "game-effect-voices"
    if (not status["run"] or status["stale"] or not status["verified_targets"]
            or status["tests"].get(name) != "passed"):
        return None
    row = status["run"]["tests"].get(name, {})
    if (row.get("state") != "passed" or row.get("programs") != ["title-transition-tests.exe"]
            or row.get("scripts") != []):
        return None
    obs = row.get("observations", {})
    fields = {k[10:]: n for k, n in obs.items() if k.startswith("reference_")}
    if (fields != dict(banks=6, clips=283, frames=3716288, gain=93)
            or any(type(n) is not int for n in fields.values())
            or (obs.get("banks"), obs.get("notes")) != (fields["banks"], fields["clips"])):
        return None
    return fields


def default_slots_verified(status):
    """The isolated default-slot checks are separate from ordinary dispatch."""
    from native_code_inventory import DEFAULT_BYTES

    name = "game-room-talk-state"
    if (not status["run"] or status["stale"] or not status["verified_targets"]
            or status["tests"].get(name) != "passed"):
        return False
    row = status["run"]["tests"].get(name, {})
    if (row.get("state") != "passed" or row.get("programs") != ["room-talk-state-tests.exe"]
            or row.get("scripts") != ["test_room_text.py"]):
        return False
    observed = {k: v for k, v in row["observations"].items() if k.startswith("ksc_default_slot_")}
    return (observed == {f"ksc_default_slot_{op}": 1 for op in DEFAULT_BYTES}
            and all(type(value) is int for value in observed.values()))


def direct_conversations(code, run, current):
    """Show direct dispatch separately from implementation and acceptance."""
    names = ("opcodes", "builtins", "game_services")
    groups = {name: group["items"] for name, group in zip(names, code["groups"])}
    for rows in groups.values():
        for item in rows:
            item.pop("conversations", None)
    if not current:
        return None
    tests = [f"game-{actor.lower()}-roster-sweep" for actor in ACTORS]
    visited = {}
    paths = 0
    for actor, test in zip(ACTORS, tests):
        row = run["tests"].get(test)
        if not (row and row["state"] == "passed" and "room-talk-state-tests.exe" in row["programs"]):
            return None
        stats = row["observations"]
        if type(stats.get("direct")) is not int or stats["direct"] <= 0:
            return None
        paths += stats["direct"]
        for name, items in groups.items():
            selected = []
            for item in items:
                value = int(item["label"].removeprefix("GAME"), 0)
                hit = stats.get(f"visited_{name}_{value}", 0)
                if type(hit) is not int or hit not in (0, 1):
                    return None
                if hit:
                    if not item["sites"].get(actor) or not item["lines"]:
                        return None
                    selected.append(item)
            expected = stats.get("distinct_" + name)
            keys = [key for key in stats if key.startswith("visited_" + name + "_")]
            if (not selected or type(expected) is not int or len(selected) != expected or len(keys) != expected):
                return None
            for item in selected:
                visited.setdefault((name, item["label"]), []).append(test)
    for name, items in groups.items():
        for item in items:
            item["conversations"] = visited.get((name, item["label"]), [])
    return {"visits": len(visited), "paths": paths}


def link_controllers(root, code, status, owners):
    """Count only declared GAME clients with a current measurement. Keep direct dispatch separate."""
    selectors = next(group["items"] for group in code["groups"] if group["kind"] == "selectors")
    by_id = {row["label"]: row for row in selectors}
    units = {row["source"] for g in code["groups"] if g["kind"] == "files" for row in g["items"]}
    for group in code["groups"]:
        if group["kind"] != "files":
            for item in group["items"]:
                item["state"] = "present" if item["lines"] else "absent"
    results = status["tests"]
    run = status["run"]
    index = "game-actor-script-index"
    sites = sum(sum(row["sites"].values()) for row in selectors)
    indexed = [row for row in selectors if sum(row["sites"].values())]
    current = not status["stale"] and status["verified_targets"] and results.get(index) == "passed"
    if current:
        metrics = run["tests"][index]["observations"]
        expected = {"actors": len(ACTORS), "service_sites": sites, "service_ids": len(indexed), "unresolved": 0}
        current = all(metrics.get(k) == v for k, v in expected.items())
    cache = {}
    for label, proof in owners.items():
        fields = {"title", "scope", "source", "function", "expression", "test", "program", "metric", "minimum"}
        if (label not in by_id or not sum(by_id[label]["sites"].values()) or set(proof) != fields
                or type(proof["minimum"]) is not int or proof["minimum"] <= 0
                or any(not isinstance(proof[k], str) or not proof[k].strip() for k in fields - {"minimum"})):
            raise ValueError(f"Invalid GAME controller record for {label}")
        row = by_id[label]
        path, name, key = proof["source"], proof["test"], proof["metric"]
        if path not in units or name not in results or name == index:
            raise ValueError(f"{label} needs a compiled source file and a registered behavior test")
        if path not in cache:
            cache[path] = (root / path).read_text(encoding="utf-8")
        line = owner_line(cache[path], proof["function"], proof["expression"])
        # A link documents the Windows equivalent. It does not imply execution of the BOOT call.
        record = run["tests"][name] if current and results[name] == "passed" else None
        value = record["observations"].get(key) if record and proof["program"] in record["programs"] else None
        measured = type(value) is int and value >= proof["minimum"]
        row.update(owner=path, owner_line=line, function=proof["function"], title=proof["title"],
                   scope=proof["scope"], checks=list(dict.fromkeys([name, *row.get("checks", [])])),
                   measurement={"test": name, "metric": key, "minimum": proof["minimum"], "value": value})
        if measured:
            row["state"] = "tested"
    entries = [item for group in code["groups"] if group["kind"] != "files" for item in group["items"]]
    return {
        "conversations": direct_conversations(code, run, current),
        "script_calls": sites, "selectors": len(indexed), "direct": sum(bool(r["lines"]) for r in indexed),
        "controllers": sum(r["state"] == "tested" for r in indexed),
        "indirect": sum(r["state"] == "tested" and not r["lines"] for r in indexed),
        "linked": sum(r["state"] != "absent" for r in entries), "commands": len(entries),
    }


def decision_reviews(ledger, script, ratings):
    """Distinguish a measured lesson from isolated checks and source comments."""
    positions = {}
    offset = 0
    for rank, row in enumerate(script["returns"]):
        owner = int(row[:3], 16)
        positions[rank] = owner, offset
        offset += len(script["decisions"][owner])
    notes = []
    for rank, n, pc, reason in ledger["review"]:
        owner, start = positions[rank]
        mark = ledger["marks"][start+n]
        control = mark if mark in ("H", "W") else None
        if control:
            evidence = "separate"
        elif reason == "W" and mark == "3" and ratings.get("choice_rank") == rank:
            evidence = "paired"
        elif reason in ("H", "W"):
            continue  # No verified note for this check.
        else:
            evidence = "source"
        lesson = evidence == "paired" or (control == "W" and bool(ratings.get("choice_fallback")))
        notes.append(dict(owner=owner, n=n, pc=pc, rank=rank, reason=reason,
                          control=control, evidence=evidence, lesson=lesson))
    return notes


def inu_backup_controls(tests):
    """Count only restored third draws that reached the backup in their own local trace."""
    fields = lookup_controls(tests, current=False)
    return sum(value for key, value in fields.items() if key.startswith("lookup_third_"))


def inu_backup_hints(status, run):
    """Match only unseen calls in the two procedures pinned by the source index."""
    if not run or status["stale"] or not status["verified_targets"]:
        return []
    info = status["programs"].get("Inu")
    endings = status["contact_endings"].get("Inu")
    flags = status["topic_conditions"].get("Inu", {}).get("marks", "")
    if not info or not endings or endings[0][3] or flags.count("H") != 8:
        return []
    script = run["script_coverage"]["Inu"]
    cells, width = script["procedures"], info["digits"]
    words = [int(cells[i:i+width], 16) for i in range(0, len(cells), width)]
    owners = [i for i, word in enumerate(words) if word & 1024][54:56]
    if [words[i] & 4095 for i in owners] != [1024+24, 1024+33]:
        return []
    backup, dispatcher = owners
    calls = script["calls"]
    if not (re.fullmatch("[46][0-3]{3}", calls[backup]) and re.fullmatch("[89ab][46][0-3]", calls[dispatcher])):
        return []
    labels = ("Backup word lookup", "Backup greeting", "Trait question", "Reply after 60 steps")
    sites = [(backup, n, label) for n, label in enumerate(labels)]
    sites.append((dispatcher, 2, "Start the backup question"))
    return [(owner, n, label) for owner, n, label in sites if calls[owner][n] in "04"]


def script_totals(programs):
    """Count instruction positions and outcomes independently, once per companion."""
    rows = list(programs.values())
    if not rows or not all("switches" in row and "conditionals" in row for row in rows):
        return {}
    return {
        "script_positions": sum(row["total"] for row in rows),
        "script_hits": sum(row["seen"] for row in rows),
        "branch_options": sum(2*row["conditionals"] + row["arms"] for row in rows),
        "branch_hits": sum(2*row["both"] + row["jump_only"] + row["fall_only"] + row["selected_arms"]
                           for row in rows),
    }


def first_move_layout(tests):
    """Describe each distinct receiver of a held direction."""
    entries = first_moves(tests)
    labels = {
        "options": ("Options row", "Text speed"),
        "diary": tuple(f"{actor} diary" for actor in ACTORS),
        "bag": ("Bag at home", "Bag away", "Gift received", "Gift offered"),
        "archive": ("Read archive", "Write archive"),
        "memo": ("Word list", "Cancel edit", "Accept edit"),
    }
    for entry in entries:
        group, i = entry["screen"], entry["slot"]
        if group == "menu":
            kind = "Short" if i & 8 else "Full"
            where = "away" if i & 1 else "home"
            entry["label"] = f"{kind} {i%8+1} · {where}"
            entry["context"] = " · ".join((f"{kind} menu {where}",
                "previous profile" if i & 2 else "no previous profile",
                "storage mounted" if i & 4 else "no storage"))
        else:
            entry["label"] = entry["context"] = labels[group][i]
        entry["direction"] = ("Left" if group == "diary" or (group == "memo" and i) else
                              "Right" if group in ("memo", "bag") or (group == "options" and i) else "Down")
        entry["opening"] = 0 if group == "memo" and i else 10
    return entries


def guest_profile_layout(tests):
    """Keep the map's topic numbers, addresses and results tied to the recorder."""
    from native_verification import guest_profile_cases, guest_profile_replies
    if not guest_profile_replies(tests, current=False):
        return []
    return [dict(actor=name, field=key, group=group, rank=rank, entry=body, width=width, cases=cases)
            for key, name, _, group, rank, body, width, cases in guest_profile_cases()]


def repeat_word_layout(run):
    from native_verification import repeat_word_results
    from room_outing_cases import REPEAT_WORD_CLASSES, repeat_word_groups

    if len(repeat_word_results(run["tests"], current=False)) != 5:
        return []
    entries = [(name, 1 << arm, variants) for arm, (name, variants) in
               enumerate(zip(REPEAT_WORD_CLASSES, repeat_word_groups(), strict=True))]
    return sorted(entries, key=lambda group: -len(group[2]))


def outing_cameras(tests):
    from native_verification import delivery_views, roof_conversations

    groups = []
    roof = roof_conversations(tests, current=False)
    if roof:
        views = [dict(values, side=side) for side, values in roof.items()]
        groups.append(dict(title="Rooftop", test="game-out-and-back", views=views))
    for actor, views in delivery_views(tests, current=False).items():
        name = f"game-{actor.lower()}-outing-gifts"
        obs = tests[name]["observations"]
        choices = [dict(view, item=obs[field], answer=i) for i, (field, view) in
                   enumerate(zip(("first_gift", "second_gift"), views, strict=True), 1)]
        groups.append(dict(title=actor, test=name, views=choices))
    return groups


def trip_layout(run):
    from native_verification import outing_routes, outing_returns

    owner = {pair: name for name, pairs in outing_routes().items() for pair in pairs}
    visits = outing_returns(run["tests"], current=False)
    groups = {}
    for pair, rows in sorted(visits.items()):
        actor, scene = pair
        groups.setdefault(ACTORS[actor], []).append(dict(scene=scene, visits=rows, test=owner[pair]))
    return groups


def selector_layout(run):
    """Match the direct category reports to the corresponding script masks."""
    from native_verification import lesson_selectors
    from room_outing_cases import SUBTYPE_INDEX, subtype_cases

    if not lesson_selectors(run["tests"], current=False):
        return []
    return [dict(actor=ACTORS[actor], field=field, pc=pc, arm=arm, key=key, cases=cases,
                 procedure=SUBTYPE_INDEX)
            for field, actor, pc, arm, key, cases in subtype_cases()]


def build(boot=None, record=RUN, local=None):
    data = load_json(ROOT / "docs/native-coverage.json")
    counts = Counter()
    for group in data["groups"]:
        if not group["name"] or not group["items"]:
            raise ValueError("Each group needs a name and at least one item")
        for item in group["items"]:
            if item["status"] not in STATUSES:
                raise ValueError(f"Invalid feature status: {item}")
            if not all(item[field].strip() for field in ("id", "title", "detail", "evidence")):
                raise ValueError(f"Incomplete coverage item: {item}")
            if not (ROOT / item["evidence"]).is_file():
                raise FileNotFoundError(item["evidence"])
            counts[item["status"]] += 1
    data["code"] = collect_code(ROOT, boot)
    plan = load_json(ROOT / "docs/native-acceptance.json")
    run = load_json(record) if record.is_file() else None
    status = verification(ROOT, {"groups": data["groups"]}, plan, run, local)
    status["layout"] = case_layout(status["tests"])
    status["default_slots_verified"] = default_slots_verified(status)
    status["effect_reference"] = effect_reference(status)
    status["questions"] = conversation_results(status)
    status["programs"] = (program_summary(run["tests"], run.get("script_coverage"))
                          if run and not status["stale"] and status["verified_targets"] else {})
    status["actor_commands"] = (actor_command_summary(run["tests"])
                                if run and not status["stale"] and status["verified_targets"] else [])
    status["contact_endings"] = contact_endings(run["tests"]) if status["programs"] else {}
    status["inu_backup_controls"] = inu_backup_controls(run["tests"]) if status["contact_endings"] else 0
    status["word_ratings"] = checked_ratings(run["tests"], current=False) if status["programs"] else {}
    status["topic_exits"] = (topic_exit_groups(run["tests"], run["script_coverage"])
                             if status["programs"] else {})
    status["topic_conditions"] = (topic_condition_groups(run["tests"], run["script_coverage"])
                                  if status["programs"] else {})
    for actor, ledger in status["topic_conditions"].items():
        ratings = status["word_ratings"].get(f"game-{actor.lower()}-lesson-categories", {})
        ledger["details"] = decision_reviews(ledger, run["script_coverage"][actor], ratings)
    status["inu_backup_hints"] = inu_backup_hints(status, run)
    status["motion_sounds"] = cue_summary(run["tests"]) if status["actor_commands"] else []
    status["calendar_decisions"] = calendar_decisions(run["tests"]) if run and not status["stale"] and status["verified_targets"] else {}
    status["calendar_inputs"] = calendar_inputs(run["tests"]) if status["calendar_decisions"] else {}
    status["calendar_selections"] = calendar_selections(run["tests"]) if status["calendar_decisions"] else {}
    status["new_year_contacts"] = new_year_contacts(run["tests"]) if status["calendar_decisions"] else {}
    if run and not status["stale"] and status["verified_targets"]:
        status["title_storage"] = title_storage(run["tests"])
        status["title_buttons"] = title_buttons(run["tests"])
        status["title_changes"] = title_changes(run["tests"])
        status["title_replacement"] = title_replacement(run["tests"])
        status["hall_camera"] = hall_camera(run["tests"])
        status["selection_focus"] = selection_focus(run["tests"])
    status["menu_dispatch"] = menu_dispatch(run["tests"]) if run and not status["stale"] and status["verified_targets"] else []
    status["has_room_menus"] = bool(status["menu_dispatch"] or status.get("selection_focus"))
    checked_pad = run and not status["stale"] and status["verified_targets"] and controller_input(run["tests"])
    status["controller"] = {
        "buttons": [label for label, _, _ in CONTROLLER_BUTTONS],
        "keys": [label for label, _ in KEYBOARD_KEYS],
    } if checked_pad else {}
    status["holds"] = (first_move_layout(run["tests"]) if run and not status["stale"]
                       and status["verified_targets"] else [])
    status["activities"] = activity_tables(run["tests"]) if run and not status["stale"] and status["verified_targets"] else {}
    status["initial_calendar"] = (calendar_decisions(run["tests"], initial=True)
                                  if status["calendar_decisions"] else {})
    status["outing_lessons"] = outing_lessons(run["tests"]) if run and not status["stale"] and status["verified_targets"] else {}
    status["room_trips"] = trip_layout(run) if run and not status["stale"] and status["verified_targets"] else {}
    status["outing_cameras"] = outing_cameras(run["tests"]) if status["room_trips"] else []
    status["store_camera"] = store_camera(run["tests"], current=False) if status["room_trips"] else {}
    status["store_greeting"] = store_greeting(run["tests"], current=False) if status["room_trips"] else {}
    status["near_walks"] = near_walks(run["tests"], current=False) if status["room_trips"] else {}
    status["outing_greetings"] = (outing_greetings(run["tests"], current=False)
                                  if status["room_trips"] else {})
    status["guest_profiles"] = (guest_profile_layout(run["tests"]) if run and not status["stale"]
                                and status["verified_targets"] else [])
    status["lesson_selectors"] = (selector_layout(run) if run and not status["stale"]
                                  and status["verified_targets"] else [])
    status["repeat_words"] = (repeat_word_layout(run) if run and not status["stale"]
                              and status["verified_targets"] else [])
    data["verification"] = status
    passed, checks_total = acceptance_counts(status)
    owners = load_json(ROOT / "docs/native-owners.json")
    data["progress"] = {
        **link_controllers(ROOT, data["code"], status, owners),
        **script_totals(status["programs"]),
        "implemented": counts["basic"] + counts["exact"], "exact": counts["exact"],
        "features": sum(counts.values()), "passed": passed, "checks": checks_total,
        "tests": len(status["tests"]), "test_passes": list(status["tests"].values()).count("passed"),
        "stale": bool(status["stale"]), "revision": status["source_revision"],
        "record": run["record_sha256"] if run else None,
    }
    # JavaScript treats {} as present. These grids need an actor before selecting a first cell.
    for key in ("programs", "topic_conditions", "calendar_decisions", "initial_calendar"):
        if not status[key]:
            status[key] = None
    template = (ROOT / "tools/native_coverage.html").read_text(encoding="utf-8")
    if template.count(PLACEHOLDER) != 1:
        raise ValueError("Expected one coverage-data placeholder")
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    return template.replace(PLACEHOLDER, payload), counts, data


def readme_text(path: Path, progress: dict, badge: str, overview: str) -> str:
    start = "<!-- native-progress:start -->"
    end = "<!-- native-progress:end -->"
    original = path.read_text(encoding="utf-8")
    if original.count(start) != 1 or original.count(end) != 1 or original.index(start) > original.index(end):
        raise ValueError(f"Expected one native progress block in {path}")
    images = "https://raw.githubusercontent.com/Senya01/dokodemo-native/main/windows/docs"
    interactive = "windows/docs/native-coverage.html"
    badge_version = sha256(badge.encode("utf-8")).hexdigest()[:12]
    map_version = sha256(overview.encode("utf-8")).hexdigest()[:12]
    implemented, exact, features = (progress[key] for key in ("implemented", "exact", "features"))
    passed, checks = progress["passed"], progress["checks"]
    percent = format_progress_percent(passed, checks)
    revision = progress["revision"]
    if progress["stale"]:
        verification_text = "**Windows checks need a fresh run.**"
    else:
        verification_text = (
            f"**{passed}/{checks} Windows requirements passed ({percent}).**\n\n"
            f"[Source {revision[:10]}](https://github.com/Senya01/dokodemo-native/commit/{revision})"
            f" · [Release test log](windows/docs/native-run.json) · "
            f"{progress['test_passes']}/{progress['tests']} tests passed with local inputs, no audio output and no windows."
        )
    if not progress["stale"] and progress.get("script_positions"):
        commands = format_progress_percent(progress["script_hits"], progress["script_positions"])
        outcomes = format_progress_percent(progress["branch_hits"], progress["branch_options"])
        verification_text += (
            f"\n\nThe five companion scripts reached **{progress['script_hits']:,}/{progress['script_positions']:,} "
            f"instructions ({commands})**. Tests exercised **{progress['branch_hits']:,}/{progress['branch_options']:,} "
            f"outcomes ({outcomes})** across two-way jumps and switch cases, including defaults. "
            "These totals combine separate runs. Some branches may be unreachable."
        )
    generated = (
        f"\n[![Native map progress]({images}/native-map-progress.svg?v={badge_version})]({interactive})\n\n"
        f"**{progress['linked']}/{progress['commands']} code links** across KSC opcodes, built-ins and GAME calls. "
        f"**{implemented}/{features} tracked features** have a native implementation. "
        f"Byte-exact within the recorded scope **{exact}/{features}**. {verification_text}\n\n"
        f"[Five companion scripts](windows/docs/PROGRESS.md#full-actor-script-index) contain "
        f"**{progress['script_calls']} GAME calls** to **{progress['selectors']} IDs**. "
        f"The room dispatcher compares **{progress['direct']}** IDs directly. "
        f"Tests cover the Windows behavior of **{progress['controllers']}** of those IDs, including **{progress['indirect']}** "
        f"outside those comparisons. Each ID counts once. A code link alone cannot prove every path works.\n\n"
        f"[![Native port tile map]({images}/native-code-map.svg?v={map_version})]({interactive})\n"
    )
    return original[:original.index(start) + len(start)] + generated + original[original.index(end):]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?", help="Interactive standalone HTML")
    parser.add_argument("--boot", type=Path, help="Optional original v1.01 BOOT.BIN for a local comparison")
    parser.add_argument("--badge", type=Path)
    parser.add_argument("--code-badge", type=Path)
    parser.add_argument("--overview", type=Path)
    parser.add_argument("--map-badge", type=Path)
    parser.add_argument("--readme", type=Path)
    parser.add_argument("--record", type=Path, default=RUN)
    parser.add_argument("--published", action="store_true", help="Target all tracked images, HTML and root README")
    parser.add_argument("--check", action="store_true", help="Check all requested files and run freshness without writing")
    parser.add_argument("--local-build", type=Path, help="Also compare a configured local Release and its private inputs")
    parser.add_argument("--ctest", type=Path, default="ctest")
    args = parser.parse_args()
    if args.boot and not args.boot.is_file():
        parser.error("--boot must name an existing BOOT.BIN")
    if args.record != RUN and not args.record.is_file():
        parser.error("--record must name a run summary")
    if args.published:
        if any((args.output, args.badge, args.code_badge, args.overview, args.map_badge, args.readme, args.boot)):
            parser.error("--published sets every public destination and uses only the saved BOOT inventory")
        args.output = ROOT / "docs/native-coverage.html"
        args.badge = ROOT / "docs/native-progress.svg"
        args.code_badge = ROOT / "docs/native-code-progress.svg"
        args.overview = ROOT / "docs/native-code-map.svg"
        args.map_badge = ROOT / "docs/native-map-progress.svg"
        args.readme = ROOT.parent / "README.md"
    if not args.output and not args.check:
        parser.error("Choose an HTML output path or --published")
    local = None
    if args.local_build:
        from record_native_run import snapshot
        local = snapshot(args.local_build.resolve(strict=True), ROOT, args.ctest)
    document, _, data = build(args.boot, args.record, local)
    summary = data["progress"]
    status = data["verification"]
    overview = map_svg(data)
    badge = map_badge_svg(summary)
    outputs = [(args.output, document), (args.badge, badge_svg(status)),
               (args.code_badge, code_badge_svg(data["code"])), (args.overview, overview), (args.map_badge, badge)]
    if args.readme:
        outputs.append((args.readme, readme_text(args.readme, summary, badge, overview)))
    changed = []
    for path, content in outputs:
        if path and (not path.is_file() or path.read_text(encoding="utf-8") != content):
            changed.append(path.name)
            if not args.check:
                path.write_text(content, encoding="utf-8", newline="\n")
    print(f"{summary['implemented']}/{summary['features']} features, {summary['exact']} exact. "
          f"{summary['passed']}/{summary['checks']} requirements, "
          f"{summary['test_passes']}/{summary['tests']} CTest checks.")
    for reason in status["stale"]:
        print("Needs recheck.", reason)
    if changed:
        print("Out of date" if args.check else "Updated", ", ".join(changed))
    if args.check and (changed or summary["stale"] or summary["test_passes"] != summary["tests"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
