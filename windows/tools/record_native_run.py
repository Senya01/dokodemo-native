"""Record a local, complete headless Windows CTest run without publishing fixtures."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET

from native_code_inventory import ACTORS, read_script_index
from native_verification import (
    GUEST_INVITATION_WORDS, GUEST_REMARKS, guest_phrases, guest_phrase_summary,
    INVITATION_CASES, invitation_case,
    NAME_PROMPTS, profile_name_counts, profile_farewell,
    lesson_inputs, lesson_writer_totals, lesson_reply_counts, species_entries, species_counts,
    PARTNER_WIDTHS, ROOM_PROGRAMS, rotation_routes, rotation_summary,
    OUTING_FIELDS, outing_routes, outing_returns, roof_conversations,
    FIRST_MOVES, first_move_ticks, pack_moves,
    TITLE_CAPACITIES, TITLE_CAPACITY_FIELDS, check_title_storage,
    TITLE_LIGHT_POSES, check_reflections, name_key_inventory,
    TITLE_ACTION_KEYS, title_button_rows, HALL_FIELDS, HALL_PATHS,
    FOCUS_ROUTES, focus_fields,
    PROFILE_FIELDS, REPLACEMENT_KEYS, check_replacement_form, check_returning_players,
    TITLE_CLOCK_FIELDS, TITLE_MOUNT_FIELDS, TITLE_REACHED, TITLE_TIMES, check_title_changes,
    NEW_YEAR_CONTACTS, new_year_counters, controller_counts, menu_counts, menu_repeat_count, menu_slots,
    menu_button_counts, menu_button_routes,
    ACTIVITY_APPROACHES, activity_tables, pack_activities, pack_approaches,
    pack_activity_moods, activity_mood_summary,
    pack_activity_cameras, activity_camera_summary, pack_activity_framing, pack_greetings, pack_pose_checks, pack_walk_sides, pack_side_replays, pack_walk_speech, pack_dialogue, SEQUENCE_FIELDS,
    TORO_TRAIT_QUESTIONS, CALENDAR_INPUTS, CALENDAR_SELECTORS, calendar_words, selector_counters, trait_expiry,
    ROOT, REVISION, ROUTE_PROFILES, check_plan, digest, file_hash, load_json, route_observations, route_tests,
    ASC_ALPHABET, ASC_ENTRIES, ASC_EXECUTION, contact_lessons, follow_up_lessons, ordinary_counts, word_counts,
    CUE_BANKS, CUE_SOURCE, CUE_HITS, cue_roles, cue_plan_line, cue_plan_digest,
    EXIT_LAYOUTS, INU_HISTORY_RANKS, STOCK_LOOKUPS, topic_exit_counts,
    checked_condition_order, rating_topic, RATING_TEST,
    TOPIC_STATES, checked_draw_defaults, checked_topic_states, plan_stamp, plan_tests, require, source_stamp,
)
from room_outing_cases import (
    EXTRA_OUTINGS, SCENE_START, earned_places, familiar_offers, fixed_class, lesson_menu, manual_destinations,
)
from room_series import first_series, long_series, sustained_series


def folder_stamp(root):
    require(root.is_dir(), f"Missing input directory {root}")
    entries = {p.relative_to(root).as_posix(): file_hash(p)
               for p in root.rglob("*") if p.is_file()}
    require(entries, f"Empty input directory {root}")
    return {"files": len(entries), "sha256": digest(entries)}


def build_config(build):
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
    values = {line.split(":", 1)[0]: line.partition("=")[2] for line in cache
              if not line.startswith(("#", "//")) and "=" in line}
    require(values.get("CMAKE_PROJECT_NAME") == "dokodemo_windows" and
            values.get("CMAKE_GENERATOR_PLATFORM") == "x64" and
            values.get("CMAKE_GENERATOR") == "Visual Studio 17 2022",
            "Use the Windows x64 VS 2022 Release build")
    names = {"media": "DOKODEMO_GAME_TEST_MEDIA_DIR", "tables": "DOKODEMO_USER_TABLES_DIR",
             "effects": "DOKODEMO_GAME_EFFECT_TEST_DIR"}
    for kind in ("departed", "meeting", "outing", "recovery"):
        names[kind] = f"DOKODEMO_GAME_{kind.upper()}_TEST_SLOT"
    missing = [key for key in names.values() if not values.get(key)]
    require(not missing, f"Full local input set required. Missing {missing}")
    inputs = {key: Path(values[name]).resolve(strict=True) for key, name in names.items()}
    require(not (inputs["media"] / "savedata").exists(), "Do not use a player installation")
    return Path(values["CMAKE_HOME_DIRECTORY"]).resolve(strict=True), inputs


def command_links(test, build, source, images):
    name, command = test["name"], test.get("command", [])
    props = {p["name"]: p["value"] for p in test["properties"]}
    require(command and test.get("config") == "Release" and not props.get("DISABLED"),
            f"{name} must be built and enabled in Release")
    flags = [v for v in props.get("ENVIRONMENT", []) if v.startswith("DOKODEMO_TEST_AUDIO=")]
    require(flags == ["DOKODEMO_TEST_AUDIO=null"] and not props.get("ENVIRONMENT_MODIFICATION"),
            f"{name} is missing the null audio setting")
    programs, scripts = [], []
    for arg in command:
        path = Path(arg)
        if path.suffix.lower() not in {".exe", ".py"}:
            continue
        path = path.resolve(strict=True)
        if path.suffix.lower() == ".py":
            require(path.parent == source / "tools", f"Unexpected test script for {name}")
            scripts.append(path.name)
        elif path.name.lower() not in {"python.exe", "python3.exe"}:
            require(path.parent in {build / "Release", build / "game"}, f"Wrong test build for {name}")
            old = images.setdefault(path.name, path)
            require(old == path, f"Ambiguous program name {path.name}")
            programs.append(path.name)
    require(programs or scripts, f"Missing test runner for {name}")
    if "dokodemo-game.exe" in programs:
        require(scripts == ["test_windows_startup.py"], f"Expected headless startup wrapper for {name}")
    return {"programs": programs, "scripts": scripts}


def registrations(listing, source):
    graph = listing["backtraceGraph"]
    lines = (source / "CMakeLists.txt").read_text(encoding="utf-8").splitlines()
    sites = {}
    for test in listing["tests"]:
        node = graph["nodes"][test["backtrace"]]
        location = Path(graph["files"][node["file"]]).resolve(strict=True)
        line = node["line"]
        require(location == source / "CMakeLists.txt" and graph["commands"][node["command"]] == "add_test"
                and 0 < line <= len(lines) and lines[line - 1].lstrip().startswith("add_test("),
                f"Invalid CMake registration for {test['name']}")
        sites[test["name"]] = line
    return sites


def snapshot(build, site, ctest, sites=None):
    """Read the actual CMake cache and CTest command lines on both sides of the run."""
    require(os.name == "nt" and os.environ.get("DOKODEMO_TEST_AUDIO") == "null",
            "Set DOKODEMO_TEST_AUDIO=null before capturing the Windows build")
    source, inputs = build_config(build)
    plan = load_json(site / "docs/native-acceptance.json")
    features = load_json(site / "docs/native-coverage.json")
    check_plan(site, plan, features)
    stamp = source_stamp(source)
    require(stamp == source_stamp(site), "The build and map have different source inputs")
    listing = subprocess.check_output(
        [ctest, "--test-dir", build, "-C", "Release", "--show-only=json-v1"],
        creationflags=subprocess.CREATE_NO_WINDOW,
    )
    listing = json.loads(listing)
    if sites is not None:
        sites.update(registrations(listing, source))
    tests = listing["tests"]
    names = {t["name"] for t in tests}
    expected = plan_tests(plan)
    require(len(names) == len(tests), "Duplicate CTest registration")
    require(names == expected, f"Test list drift. Missing {sorted(expected - names)}, unmapped {sorted(names - expected)}")
    images = {}
    commands = {t["name"]: command_links(t, build, source, images) for t in tests}
    require(images.get("dokodemo-game.exe") == build / "game/dokodemo-game.exe" and
            b"DOKODEMO_NULL_PCM_V1" in images["dokodemo-game.exe"].read_bytes(),
            "Use a reviewed headless-capable game binary")
    return {
        "source": stamp,
        "plan_sha256": plan_stamp(plan, features),
        "inputs": {name: folder_stamp(path) for name, path in inputs.items()},
        "binaries": {name: file_hash(path) for name, path in sorted(images.items())},
        "commands": commands,
        "registration_sha256": digest(tests),
    }


def begin(build, revision, receipt, junit, ctest):
    require(REVISION.fullmatch(revision), "Specify the full source commit ID")
    require(not junit.exists(), "Use a new private JUnit path for this run")
    data = {"source_revision": revision, "build": str(build), "junit": str(junit),
            "before": snapshot(build, ROOT, ctest)}
    require(not junit.exists(), "JUnit output appeared before the run began")
    with receipt.open("x", encoding="utf-8", newline="\n") as out:
        json.dump(data, out, indent=2)
    print(f"Recorded {len(data['before']['commands'])} tests from {revision[:12]}")

def elapsed_ms(raw):
    seconds = float(raw)
    require(math.isfinite(seconds) and 0 <= seconds < 86400 * 30, "Invalid CTest time")
    return round(seconds * 1000)


def vm_situation_measurements(name, output):
    rows = [line for line in output.splitlines() if line.startswith("VM situation")]
    expected = []
    if name == "game-robo-vm-situations":
        prefix = "VM situation actor 1 topic 35023 state "
        for period, message in enumerate(("35160", "351bd", "3521e", "3521e", "3521e", "35105")):
            if period == 2:
                for kind in ("received", "fixture-relation-only", "fixture-no-phone", "fixture-neutral"):
                    expected.append(prefix + f"{kind} period 2 answers 0 message 3a21e attempts 2 outcome retry")
            choices = (111, 112, 121, 122) if period in (0, 1, 5) else (11, 12)
            for path in (2, *choices):
                pc = "3524c" if path == 2 else message
                expected.append(prefix + f"fixture-linked period {period} answers {path} message {pc} "
                                "attempts 1 outcome returned")
        expected.append("VM situations actor 1 trials 28 answers 54 direct 24 retries 4 fixture 27 received 1 unsupported 0")
        require(rows == expected, "Missing Robo phone, time or retry outcome")
        return {"trials": 28, "answers": 54, "direct_returns": 24, "retries": 4,
                "fixture_trials": 27, "received_trials": 1, "periods": 6, "unsupported": 0}
    require(name == "game-kaeru-vm-situations", "Unknown situational conversation")
    for row, topic, message, action in ((29, "573eb", "5741d", 41), (30, "575ee", "575f6", 51),
                                        (27, "570fd", "57105", 42), (32, "577ef", "57821", 51)):
        expected.append(f"VM situation warmup actor 4 row {row} topic {topic} message {message} "
                        f"action {action} outcome returned")
    for posture, first, second in ((3, 37, 97), (1, 121, 122)):
        for path in range(16):
            choices = "".join(str(1 + ((path >> bit) & 1)) for bit in (3, 2, 1, 0))
            expected.append(f"VM situation actor 4 topic 5822b row 38 posture {posture} answers {choices} "
                            f"first {first} second {second} attempts 1 outcome returned")
    expected.append("VM situations actor 4 trials 32 answers 128 direct 32 retries 0 "
                    "warmups 4 prior-visit-fixture 1 unsupported 0")
    require(rows == expected, "Missing Kaeru posture, calendar history or answer sequence")
    return {"trials": 32, "answers": 128, "direct_returns": 32, "retries": 0, "fixture_trials": 32,
            "prior_contacts": 4, "postures": 2, "unsupported": 0}


def restored_contact_measurements(actor, output):
    """Check imported flags independently of ordinary conversation traces."""
    rows = [line for line in output.splitlines() if line.startswith("Restored contact")]
    expected = []
    counts = {}
    if actor == 3:
        routes = ((253, "3379b"), (249, "34042"), (374, "22584"), (371, "22c13"),
                  (368, "23303"), (367, "2361d"), (366, "23a1f"), (354, "25b9b"))
        for bit, (rank, site) in enumerate(routes):
            for mode in range(3):
                early = int(mode == 1)
                expected.append(f"Restored contact actor 3 bit {bit} mode {mode} rank {rank} site {site} "
                                f"early {early} direct {1-early} retry {early}")
        counts.update(restored_guards=8, restored_cases=24, restored_direct=16, restored_retry=8)
    elif actor == 1:
        for profile in range(2):
            for mode in range(3):
                early = int(mode == 1)
                expected.append(f"Restored contact actor 1 bit 71 profile {profile} mode {mode} "
                                f"rank 252 site 37b90 early {early} direct {1-early} retry {early}")
        counts.update(restored_guards=1, restored_cases=6, restored_direct=4, restored_retry=2)
    elif actor == 0:
        for mode in range(3):
            for reply in range(2):
                expected.append(f"Restored contact actor 0 bit 83 mode {mode} reply {reply} "
                                f"rank 973 site 1e6c8 reversed {int(mode == 1)} direct 1 prior 0")
        counts.update(restored_guards=1, restored_cases=6, restored_direct=6, restored_reversed=2)
    require(rows == expected, "Incomplete imported contact records")
    return counts


def vm_branch_measurements(name, output):
    # Source rank, entry, selector and expected message sites. A shared
    # message site may consume a different string in each branch.
    actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
    rank, entry, site, first, second, responses = (
        (743, "359ed", "35a42", [("35b39", 42)] * 5, [], [("35b8d", 69), ("35c14", 51)]),
        (239, "3a142", "3a146", [("3a21e", 39)] * 3, [], []),
        (108, "428d0", "4296a", [("4297c", 40), ("429a0", 42), ("429c0", 52)], [], []),
        (177, "3e856", "3e8ee", [("3e8fa", 38), ("3e918", 38), ("3e934", 38)], [], []),
        (330, "2a604", "2a660", [(pc, 51) for pc in ("2a66c", "2a681", "2a69e", "2a6b3")],
         ["2a6e0", "2a6f3", "2a708", "2a71f"], [("2a7a3", 40), ("2a82d", 51), ("2a82d", 51)]),
    )[actor]
    expected = []
    for draw, (message, action) in enumerate(first):
        for other, following in enumerate(second or ["0"]):
            for answer, (response, reaction) in enumerate(responses or [("0", 0)], start=int(bool(responses))):
                expected.append(
                    f"VM branch actor {actor} rank {rank} topic {entry} site {site} draw {draw}/{len(first)} "
                    f"second {other}/{len(second)} answer {answer}/{len(responses)} message {message} next {following} "
                    f"response {response} action {action} reaction {reaction} attempts 1 outcome returned")
    trials = len(expected)
    answers = trials if responses else 0
    expected.append(f"VM branches actor {actor} trials {trials} answers {answers} first texts {len(first)} "
                    f"second texts {len(second)} direct {trials} retries 0 refusals 0 unsupported 0")
    require([line for line in output.splitlines() if line.startswith("VM branch")] == expected,
            f"Missing or redirected conversation branch for {name}")
    return {"rng_switches": 1 + int(bool(second)), "switch_arms": len(first) + len(second),
            "direct_returns": trials, "answers": answers, "retries": 0, "unsupported": 0,
            **restored_contact_measurements(actor, output)}


def reading_measurements(name, output):
    actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
    entry = ("4e27", "4e20", "4e74", "4d85", "4d47")[actor]
    echo = ("c266", "cd78", "c165", "cec7", "cb98")[actor]
    if name.endswith("-reading-confirmation"):
        lines = [line for line in output.splitlines() if line.startswith(("Reading correction ", "Actor "))]
        require(lines == [
            f"Reading correction {entry} echo {echo} one keyboard, three answers, memo row 163 tab 5",
            f"Actor {actor} reading paths 5 from learned row 163",
        ], f"Missing branches or mismatched response for {name}")
        return {"paths": 5, "answers_on_edit": 3, "editors_on_edit": 1}

    # The four alternate scripts report the named selector. Toro uses
    # RoomActivityEvent. Both must execute the script and consume field 2.
    farewell = int(actor == 2)
    expected = [
        f"Actor {actor} memo explanation 1 separate farewell {farewell}",
        f"Actor {actor} separate lesson converted, 4 follow-up questions, activity and memo verified",
        f"Actor {actor} converted word saved with pending reading at 163",
    ]
    if actor:
        site = ("", "67e73", "63d9c", "67fac", "67da5")[actor]
        expected.append(f"Selection 1 site {site} topic {entry} row -1")
    expected.append(
        f"Actor {actor} reading topic {entry} echo {echo} answers 3 editor 1 memo row 163 activity ASC uses 0 to 1")
    if actor:
        caller = ("", "6bdfd", "67ce0", "6beb5", "6bcc8")[actor]
        lesson = ("", "8e05", "8e05", "8da4", "8d2d")[actor]
        expected.append(f"Selection 1 site {caller} topic {lesson} row -1")
    expected += [
        f"Actor {actor} cold predictions 24 to 23 index 9 to 0 cancel 1 retained memo 163",
        f"Actor {actor} cold memo row 163 confirmed",
        f"Actor {actor} lesson, edit and cold memo in separate processes with two six-file transfers",
    ]
    actual = [re.sub(r" activity [1-9]\d* uses ", " activity ASC uses ", line)
              for line in output.splitlines() if line.startswith(("Actor ", "Selection "))]
    require(actual == expected, f"Missing or out-of-order reading, return or cold transfer for {name}")
    return {"lessons": 1, "followups": 4, "answers": 3, "editors": 1, "resumes": 1,
            "uses": 1, "saved_slots": 2, "cold_memos": 1, "cold_history": 1}


def rumor_measurements(name, output):
    actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
    entry = ("89acc", "679e3", "6390c", "67b1c", "67915")[actor]
    fallback = ("7d43a", "5bdb8", "6206e", "654e7", "66058")[actor]
    site = (0, 0x67e8a, 0x63db3, 0x67fc3, 0x67dbc)[actor]
    paths = 960 if actor == 3 else 288
    expected = [f"Actor {actor} rumors {entry} paths {paths} reactions 6 consumed {paths} partial refused 1"]
    if actor:
        expected += [
            f"Actor {actor} separate lesson film, 3 follow-up questions, activity and memo verified",
            f"Selection 1 site {site:x} topic {entry} row -1",
        ]
    expected.append(f"Actor {actor} rumor topic {entry} answers 2 pair 2 consumed activity ASC")
    if actor:
        expected.append(f"Selection 1 site {site+14:x} topic {fallback} row -1")
    expected += [
        f"Actor {actor} cold rumor fallback {fallback} complete 0 partial 1",
        f"Actor {actor} rumor and cold fallback in separate processes with two six-file transfers",
    ]
    actual = [re.sub(r" activity [1-9]\d*$", " activity ASC", line)
              for line in output.splitlines() if line.startswith(("Actor ", "Selection ", "Rejected "))]
    require(actual == expected, f"Incomplete rumor responses or saved consumption for {name}")
    return {"paths": paths, "responses": 6, "answers_per_path": 2, "consumed": paths,
            "incomplete_refusals": 1, "cold_fallbacks": 1, "saved_slots": 2}


def trip_memo(actor, scene):
    resource = 30 + 3*scene + int(scene != 7)
    return (rf"Trip memo actor {actor} scene {scene} descriptor ([1-9]\d*) resource {resource} "
            r"tabs 5 13 row 163 activity ([1-9]\d*) to ([1-9]\d*) command [1-9]\d*")


def location_measurements(name, output):
    actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
    scene, no, yes, trait = ((12, "451c", "44d0", "abe9"), (19, "4555", "4511", "b6cb"),
                             (3, "4528", "44e1", "ab1c"), (16, "4437", "43ee", "b815"),
                             (11, "43f6", "43ad", "b4f1"))[actor]
    lines = [line for line in output.splitlines() if line.startswith(
        ("Actor ", "Location lesson ", "Trip memo ", "Home lesson ", "Repeat actor ", "Second visit actor "))]
    require(len(lines) == 11, f"Missing or repeated location lesson for {name}")
    memo = re.fullmatch(trip_memo(actor, scene), lines.pop(2))
    require(memo and int(memo[3]) > int(memo[2]), f"Missing on-site notebook return for {name}")
    require(manual_destinations(actor).get(int(memo[1])) == scene, f"Wrong on-site descriptor for {name}")
    start = re.fullmatch(rf"Actor {actor} scene {scene} location (\d+)", lines[0])
    again = re.fullmatch(rf"Second visit actor {actor} scene {scene} location (\d+)", lines[5])
    require(start and int(start[1]) < 163 and again and int(again[1]) < 166,
            f"Wrong destination or source row for {name}")
    place, second = int(start[1]), int(again[1])
    saved = re.fullmatch(rf"Repeat actor {actor} saved one trait (\d+) home ASC [1-9]\d*", lines[7])
    require(saved, f"Missing repeated lesson save for {name}")
    bits = int(saved[1])
    require(0 < bits < 1 << 22 and bits.bit_count() == 1, f"Unexpected trait mask for {name}")
    expected = [
        rf"Location lesson 163 accepted 0 reply {no} away ASC [1-9]\d*",
        rf"Location lesson 164 accepted 1 reply {yes} away ASC [1-9]\d*",
        r"Home lesson 165 without location ASC [1-9]\d*",
        f"Actor {actor} location {place} group 0 saved with row 164 only",
        again[0],
        rf"Repeat actor {actor} question {trait} row 163 answer 1 declined {int(second != 163)} away ASC [1-9]\d*",
        saved[0],
        rf"Actor {actor} cold location {place} linked 164 memo 3 trait {bits} return [1-9]\d*",
        f"Actor {actor} location lessons verified in four processes with three six-file transfers",
    ]
    require(all(re.fullmatch(pattern, line) for pattern, line in zip(expected, lines[1:])),
            f"Unverified location choice, return or cold word for {name}")
    return {"site": scene, "location_row": place, "away_lessons": 2, "linked": 1,
            "home_lessons": 1, "cold_entries": 3, "saved_slots": 3, "local_notebooks": 1,
            "repeat_place": second, "repeat_row": 163, "trait_mask": bits}


def travel_period_measurements(name, output):
    """Match the actual descriptor on each return to the independent per-period roster."""
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-travel-periods" for a in actors}, f"Unknown travel actor in {name}")
    actor = actors.index(name.split("-")[1])
    lines = iter(s for s in output.splitlines() if s.startswith(("Tour ", "Travel period ")))
    tour_visits(name, lines, actor)
    start = (12, 19, 3, 16, 11)[actor]
    places = earned_places(actor) | {start}
    opening = (63,15,55,55,63,15,63,48,63,63,15,63,63,15,15,15,63,63,7,63)
    scene_by_id = manual_destinations(actor)
    label_counts = (0,6,8,3,5,4,8,6,5,6,6,3,4,5,3,4,4,6,5,3)
    menus = options = cancelled = trips = pools = labels = 0
    for season in range(7):
        delta = season * 10
        limits = (0, 240-delta, 360-delta, 600, 930+delta, 1080+delta, 1440)
        for i, phase in enumerate((5, 0, 1, 2, 3, 4)):
            eligible = {k for k in places if opening[k] & (1 << phase)}
            mask = sum(1 << k for k in eligible)
            size = len(eligible)
            printed = sum(label_counts[k] for k in eligible)
            for minute in (limits[i], limits[i+1]-1):
                row = re.fullmatch(
                    rf"Travel period actor {actor} season {season} phase {phase} minute {minute} "
                    rf"visits {size} scenes {mask} menus (\d+) cancelled (\d+) offered (\d+) labels {printed} route((?: \d+)+)",
                    next(lines, ""))
                require(row, f"Missing or incorrect travel boundary for season {season} minute {minute} in {name}")
                draws, skipped, shown = map(int, row.groups()[:3])
                route = list(map(int, row[4].split()))
                require(draws == size + skipped and draws <= 256 and shown == draws * 3,
                        f"Invalid menu or cancellation count in {name}")
                require(len(route) == size and {scene_by_id.get(j) for j in route} == eligible,
                        f"Missing, closed or duplicate destination in {name}")
                menus += draws
                cancelled += skipped
                options += shown
                trips += size
                labels += printed
                pools += route.count(36)
    require(not next(lines, None), f"Extra travel records in {name}")
    return {"lessons": 14, "period_edges": 84, "round_trips": trips, "menu_draws": menus,
            "cancelled_menus": cancelled, "offered_places": options, "pool_visits": pools,
            "destination_labels": labels}


def tour_visits(name, lines, actor, returning=False):
    remaining = earned_places(actor)
    restored = manual_destinations(actor) if returning else {}
    mask = 1 << (12, 19, 3, 16, 11)[actor]
    for i in range(14):
        prefix = "restored" if returning else f"lesson {i+1}"
        suffix = "" if returning else rf" word {163+i} open (\d+)"
        match = re.fullmatch(rf"Tour {actor} {prefix} scene (\d+) descriptor (\d+)" + suffix, next(lines, ""))
        require(match, f"Missing or reordered tour visit in {name}")
        scene, label = int(match[1]), int(match[2])
        require(scene in remaining and (scene == 7) == (i == 13), f"Invalid scene or period in {name}")
        remaining.remove(scene)
        if returning:
            require(restored.get(label) == scene, f"Wrong restored destination in {name}")
        else:
            require(SCENE_START[scene] <= label < SCENE_START[scene]+2, f"Wrong invitation in {name}")
        mask |= 1 << scene
        if not returning:
            require(int(match[3]) == mask, f"Lost or unexpected place in {name}")


def tour_measurements(name, output):
    """One dictionary across all the invitations, then another actor from the saved tables."""
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-trip-series" for a in actors}, f"Unknown tour actor in {name}")
    actor = actors.index(name.split("-")[1])
    lines = iter(s for s in output.splitlines() if s.startswith(("Live tour ", "Tour ", "Known actor ")))
    # 899FB resets the repeat bit even on a silent farewell. Every reuse
    # must refer to an earlier editor result from this same tour.
    pending = earned_places(actor)
    mask = 1 << (12, 19, 3, 16, 11)[actor]
    fresh = 0
    for i in range(14):
        line = re.fullmatch(rf"Live tour {actor} trip {i+1} editor ([01]) scene (\d+) descriptor (\d+)"
                            r" word (\d+) open (\d+)", next(lines, ""))
        require(line, f"Missing live invitation in {name}")
        editor, scene, label, word, flags = map(int, line.groups())
        require(scene in pending and (scene == 7) == (i == 13)
                and SCENE_START[scene] <= label < SCENE_START[scene] + 2, f"Wrong live trip in {name}")
        pending.remove(scene)
        mask |= 1 << scene
        require(flags == mask and (word == 163 + fresh if editor else 163 <= word < 163 + fresh),
                f"Wrong word or unlock for live trip {i+1} in {name}")
        fresh += editor
    # VisitAllPlaces checks that the live tour takes both paths. The
    # number of times each path occurs is an observation of this run.
    require(0 < fresh < 14, f"Missing live lesson or reuse in {name}")
    tour_visits(name, lines, actor)
    pools = ((72,72,72,57,51,51), (71,71,71,61,56,56), (72,72,72,62,51,51),
             (71,71,71,61,56,56), (72,72,72,57,51,51))[actor]
    for period, size in enumerate(pools):
        require(next(lines, "") == f"Known actor {actor} period {period} options {size}",
                f"Incorrect invitation pool in {name}")
    tour_visits(name, lines, actor, returning=True)
    summary = re.fullmatch(rf"Tour {actor} retained 14 words after 28 returns, cancellations (\d+)", next(lines, ""))
    require(summary and int(summary[1]) <= 496 and not next(lines, None), f"Invalid tour summary in {name}")
    return {"live_lessons": fresh, "live_reuses": 14 - fresh, "live_returns": 14,
            "lessons": 14, "retained_words": 14, "returns": 28, "menu_revisits": 14,
            "cancelled_menus": int(summary[1]), "known_options_across_periods": sum(pools)}


def read_lesson_menu(lines, actor, key, scene, prompts, labels):
    """Require one observed outcome per row, including Back followed by cancel."""
    mask, rows = lesson_menu(key)
    fixed = fixed_class(key)
    tag = "Follow" if fixed else "Lesson"
    identity = tuple(row[0] for row in rows)
    filters = None
    for pick, (_, kind, detail, answers) in enumerate(rows):
        accepts = int(kind != 0)
        edits = 2-accepts + int(fixed and len(rows) == 8 and pick == 6)
        match = re.fullmatch(
            rf"{tag} route actor {actor} descriptor {key} filter ([1-9]\d*) extra (\d+) scene {scene} "
            rf"mask {mask} intro ([1-9]\d*) count {len(rows)} pick {pick} editors {edits} "
            rf"answers {answers} away {accepts} row {177*accepts} type {kind} subtype {detail} restored 1",
            next(lines, ""))
        require(match, f"Wrong invitation reply for actor {actor}, descriptor {key}, choice {pick}")
        primary, extra, intro = map(int, match.groups())
        if not pick:
            filters = (primary, extra)
        require(filters == (primary, extra) and max(filters) <= 65535
                and intro == prompts.setdefault(identity, intro) and len(set(prompts.values())) == len(prompts),
                f"Inconsistent invitation question for actor {actor}, descriptor {key}")
        if accepts:
            retry = (match[0].replace(" route ", " retry ")
                     .replace(f"editors {edits} answers {answers} ", f"editors {edits+1} answers {answers+1} "))
            require(next(lines, "") == retry, f"Wrong re-entry for invitation {actor}/{key}/{pick}")
            if fixed and len(rows) == 8 and pick == 6:
                # The two ordinary answers above each confirmed the first
                # suffix. Verify the three further outcomes per draft.
                for back in (0, 1):
                    for change, clear in ((0, 1), (1, 0), (1, 1)):
                        extra = (f"Address actor {actor} descriptor {key} retry {back} "
                                 f"change {change} clear {clear} editors {2+back+change} "
                                 f"confirm {1+change-clear} answers {answers+back+change-clear} "
                                 "away 1 row 177 restored 1")
                        require(next(lines, "") == extra, f"Wrong address correction for invitation {actor}/{key}")
    if rows:
        digest = re.fullmatch(rf"{tag} labels actor {actor} descriptor {key} count {len(rows)} sha256 ([0-9a-f]{{64}})",
                              next(lines, ""))
        require(digest and labels.setdefault(identity, digest[1]) == digest[1]
                and len(set(labels.values())) == len(labels), f"Inconsistent menu labels for {actor}/{key}")
    return len(rows)


def familiar_measurements(name, output):
    """Keep title limits separate from the eight-character editor and the repeat-word question."""
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-familiar-trips" for a in actors}, f"Unknown travel actor in {name}")
    actor = actors.index(name.split("-")[1])
    offers = familiar_offers(actor)
    # Independent first-group length checks from the five destination lists.
    # The other entries have a six-character title limit.
    limits = {3: (114,), 4: (5,26,39,71),
              5: (1,3,4,7,11,15,22,24,30,36,38,40,41,42,46,47,58,70,72,101,108,109),
              7: (21,27,44,55,63,64,65,66,67,69,88,89,91,97,102),
              8: (2,8,20,28,51,57,94)}
    length = {entry: n for n, ids in limits.items() for entry in ids}
    lines = iter(s for s in output.splitlines() if s.startswith((
        "Starting familiar ", "Familiar actor ", "Lesson route ", "Lesson retry ", "Lesson labels ",
        "Follow route ", "Follow retry ", "Follow labels ", "Lesson catalog ", "Address actor ")))
    prompts, lessons, labels, retries, address = {}, {}, {}, {}, {}
    visited = set()
    paths = reused = over = maximum = 0
    for _ in offers:
        start = re.fullmatch(rf"Starting familiar actor {actor} descriptor (\d+)", next(lines, ""))
        require(start, f"Missing known invitation for {name}")
        key = int(start[1])
        require(key in offers and key not in visited, f"Unexpected or repeated known invitation in {name}")
        visited.add(key)
        count = read_lesson_menu(lines, actor, key, offers[key], prompts, labels)
        if count:
            lessons[f"outing_lesson_{key}"] = count
            retries[f"outing_retry_{key}"] = count-1
            if fixed_class(key) and count == 8:
                address[f"outing_address_{key}"] = 8
        limit = length.get(key, 6)
        result = re.fullmatch(rf"Familiar actor {actor} scene {offers[key]} descriptor {key} "
                              rf"limit {limit} reuse ([01])", next(lines, ""))
        require(result, f"Wrong invitation or word length in {name}")
        reuse = int(result[1])
        reused += reuse
        over += limit < 8
        maximum += limit == 8
        # Short word, exact limit, one over when possible, longest if distinct,
        # then either reuse or the two alternatives at the second editor.
        paths += 2 + (limit < 8) + (limit < 7) + (2 - reuse)
    require(reused == (21,16,14,16,18)[actor] and
            next(lines, "") == f"Familiar actor {actor} covered {len(offers)} offers in {paths} paths"
            and next(lines, "") == (f"Lesson catalog actor {actor} offers {len(offers)} "
                                    f"prompts {len(lessons)} replies {sum(lessons.values())} "
                                    f"retries {sum(retries.values())}")
            and not next(lines, None), f"Incomplete known-place outcomes for {name}")
    return {**lessons, **retries, **address, "offers": len(offers), "paths": paths, "maximum_length_visits": maximum,
            "over_limit_stays": over, "reused_words": reused, "second_editors": len(offers)-reused}


def earned_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-earned-trips" for a in actors}, f"Unknown travel actor in {name}")
    actor = actors.index(name.split("-")[1])
    places = earned_places(actor)
    expected = {SCENE_START[k]+variant: k for k in places for variant in (0, 1)}
    counts = ((26, 26, 26, 20, 18, 18), (26, 26, 26, 22, 20, 20), (26, 26, 26, 24, 18, 18),
              (26, 26, 26, 22, 20, 20), (26, 26, 26, 20, 18, 18))[actor]
    # The first period covers all but the evening destination. Check both
    # descriptors for every kind, including the two that open only after dusk.
    lines = iter(line for line in output.splitlines() if line.startswith(
        ("Starting offer ", "Earned actor ", "Availability actor ")))
    for period in (2, 4, 0, 1, 3, 5):
        cases = 26 if period == 2 else 2 if period == 4 else 0
        for _ in range(cases):
            start = re.fullmatch(rf"Starting offer {actor} period {period} descriptor (\d+) scene (\d+)",
                                 next(lines, ""))
            require(start, f"Missing invitation start for {name}")
            key, scene = map(int, start.groups())
            require(expected.pop(key, None) == scene and (scene == 7) == (period == 4),
                    f"Unexpected or repeated place for {name}")
            require(re.fullmatch(rf"Earned actor {actor} descriptor {key} scene {scene} period {period} "
                                 rf"word 163 answers [3-8] visits 2 home 2 phrase {int(key in (2, 20, 51))} lines 6",
                                 next(lines, "")), f"Missing lesson, arrival speech, revisit or return in {name}")
        require(next(lines, "") == f"Availability actor {actor} period {period} entries {counts[period]}",
                f"Incorrect invitation pool for {name}")
    require(not expected and next(lines, None) is None, f"Wrong invitation set for {name}")
    return {"places": len(places), "earned_options": 28, "manual_revisits": 28, "returns": 56,
            "periods": len(counts), "eligible_options_across_periods": sum(counts),
            "trip_lines": 168, "first_visit_phrases": 3}


def day_place_measurements(name, output):
    """Match both first-day lessons, their System saves and independent return visits."""
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-day-places" for a in actors}, f"Wrong day group test {name}")
    actor = actors.index(name.split("-")[1])
    start = (12, 19, 3, 16, 11)[actor]
    school = (0x11b96, 0x1258d, 0x12169, 0x12ba0, 0x126dc)[actor]
    first = (110, 69, 99, 107, 87)[actor]
    skipped = (8, 10, 10, 9, 7)[actor]
    prefixes = ("Contact ", "After contact ", "Conversation pose ", "Descriptor ", "After offer ", "Visit ", "First-day visit ",
                "Restored invite actor ", "Invitation list actor ", "Starting conversation actor ",
                "Resumed destination ", "Trip memo ", "Visible repeat panels actor ", "Return visit actor ")
    events = iter(line for line in output.splitlines() if line.startswith(prefixes))

    def take(expression):
        match = re.fullmatch(expression, next(events, ""))
        require(match, f"Missing or unexpected day group event for {name} ({expression})")
        return match

    contacts = answers = messages = 0
    for job, (scene, entry) in enumerate(((9, 50), (4, 19))):
        topic = school + 0xa3*job
        count = skipped + job
        before = count + int(actor < 3)
        seen = set()
        last_frame = last_activity = 0
        for serial in range(1, before+1):
            warm = take(rf"Contact {serial} topic ([1-9a-f][0-9a-f]*) last [1-9a-f][0-9a-f]* "
                        r"messages [1-9]\d* answers \d+ editors \d+ completed 1 frame ([1-9]\d*)")
            after = take(rf"After contact {serial} activity ([1-9]\d*) command [1-9]\d*")
            require(int(warm[2]) > last_frame and int(after[1]) > last_activity and warm[1] not in seen
                    and int(warm[1], 16) != topic, f"Invalid day group progression for {name}")
            if not actor and serial == 6:
                pose = take(rf"Conversation pose job {job} serial 6 start ([1-9]\d*) events 2 (\d+) (\d+)")
                start_frame, first_key, seek = map(int, pose.groups())
                require(warm[1] == "8506d" and " answers 2 editors 0 " in warm[0] and
                        last_frame < start_frame and seek < int(warm[2]) and
                        (first_key, seek) == (start_frame+10, start_frame+26),
                        "First-pass voice outside Toro's conversation or wrong seek")
            last_frame, last_activity = int(warm[2]), int(after[1])
            seen.add(warm[1])
        contacts += before
        take(rf"Descriptor {entry} scene {scene} row 163 label (?:[0-9a-f]{{2}})+")
        taught = take(rf"After offer 1 answers {5+int(actor == 4 and job)} editors 1 entered {scene} ASC ([1-9]\d*)")
        trip = take(rf"Visit {actor} topic {topic:x} job {job} scene {scene} draws (\d+)")
        take(rf"First-day visit actor {actor} job {job} before {before} group {count} topic {topic:x} "
             rf"index {first+job} descriptor {entry} scene {scene} editors 1 row 163 arrival 2 home 1 "
             rf"away ASC {taught[1]} home ASC [1-9]\d* steps {trip[1]} saves 1")
        _, _, _, reply = return_visit(take, name, actor, start, scene, True)
        messages += reply[0]
        answers += reply[1]
    require(next(events, None) is None, f"Repeated day group event for {name}")
    return {"lessons": 2, "earlier_contacts": contacts, "direct_visits": 2, "home_returns": 4,
            "saves": 2, "cold_revisits": 2, "memo_reopens": 2, "away_conversations": 2,
            "messages": messages, "answers": answers, "visible_lines": 12,
            **({"conversation_poses": 2, "pose_sounds": 4} if not actor else {})}


def offer_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-{suffix}" for a in actors for suffix in ("home-offers", "place-revisits")},
            f"Unknown invitation test {name}")
    actor = actors.index(name.split("-")[1])
    start, scene, entry = ((12, 17, 100), (19, 4, 21), (3, 9, 51), (16, 4, 20), (11, 19, 112))[actor]
    # The fixture has a fixed save, clock and draw stream. No text from either
    # the invitation or the displayed choices goes into the public proof.
    prefixes = ("Trip prompts ", "School game ", "School answer ", "School replay ",
                "Place visit actor ", "Unlinked reading actor ", "Personal trip actor ", "Trip dispatch ", "Offer actor ", "Home offer actor ", "After offer ", "Descriptor ",
                "Offer save actor ", "Restored invite actor ", "Invitation list actor ",
                "Visible trip panels actor ", "Visible repeat panels actor ",
                "Return visit actor ", "Evening actor ", "Planned visit actor ", "Verified actor ",
                f"Actor {actor} home offers ", f"Actor {actor} returned from ")
    if name.endswith("-place-revisits"):
        prefixes += ("Starting conversation actor ", "Contact 2 ", "After contact 2 ", "Resumed destination ",
                     "Period change actor ", "Afternoon actor ", "Trip memo ")
    lines = [line for line in output.splitlines() if line.startswith(prefixes)]

    def take(pattern):
        found = re.fullmatch(pattern, lines.pop(0)) if lines else None
        require(found, f"Missing or unexpected home invitation event for {name}")
        return found

    opener = rf"Home offer actor {actor} before 19 clock \d+ interval 10"
    if name.endswith("-place-revisits"):
        scenes = sorted(earned_places(actor))
        require(len(scenes) == 14 and start not in scenes, f"Unexpected place list in {name}")
        durations = []
        conversations = []
        for kind in scenes:
            take(opener)
            hour = 20 if kind == 7 else 13
            plan = take(rf"Planned visit actor {actor} scene {kind} hour {hour} "
                        r"descriptor (\d+) delay (\d+) draws (\d+)")
            selected, delay, draws = map(int, plan.groups())
            require(SCENE_START[kind] <= selected < SCENE_START[kind]+2 and draws < 2048,
                    f"Unexpected offer plan in {name}")
            *_, frames, conversation = accepted_visit(take, name, actor, start, kind, selected, delay)
            conversations.append(conversation)
            durations.extend(frames)
            if kind==2:
                _, _, covered, afternoon = return_visit(take, name, actor, start, kind, True, changing=True)
                durations.append(covered)
                conversations.append(afternoon)
            take(f"Verified actor {actor} earned scene {kind} through a six-file restart")
        take(f"Actor {actor} returned from 14 earned places after a restart")
        require(not lines, f"Repeated visit in {name}")
        return {"places": 14, "earned_visits": 14, "cold_revisits": 15, "home_returns": 29,
                "period_changes": 1, "available_after_change": int(actor!=2), "local_notebooks": 15,
                "away_conversations": len(conversations), "messages": sum(c[0] for c in conversations),
                "answers": sum(c[1] for c in conversations), "editors": sum(c[2] for c in conversations),
                "daytime_places": 13, "evening_places": 1, "visible_lines": 87,
                "departures": len(durations), "covered_frames": sum(durations)}

    # A full bag lets each school game finish in the same scene.
    rounds = ((35, 3, 3), (69, 15, 11))
    for draw, linked, spoken in rounds:
        take(f"School game actor {actor} draw {draw} place 163 linked {linked} spoken {spoken} "
             f"labels {spoken} scene 9 returns 1")
    answers_at_school = ((0, 163), (34, 164), (1, 166))
    replays = 0
    for draw, word in answers_at_school:
        paired = int(word != 163)
        take(f"School answer actor {actor} draw {draw} place 163 word {word} paired {paired} "
             f"messages {1 if paired else 3} restores 1 scene 9 returns 1")
        count = paired + 1
        take(f"School replay actor {actor} draw {draw} place 163 linked {count} spoken {count} "
             f"labels {count} scene 9 returns 1")
        replays += count

    # The first day has one school entry and four workplace choices. Kaeru
    # asks an extra question on every workplace route.
    for branch, (answers, descriptor, destination, signs) in enumerate((
        (5, 50, 9, 6), (5, 19, 4, 5), (6, 0, 0, 0), (2, 0, 0, 0), (6, 0, 0, 0)
    )):
        answers += int(actor == 4 and branch != 0)
        if descriptor:
            order = "165 164 at 9" if not branch else "164 165 at 0"
            take(f"Unlinked reading actor {actor} descriptor {descriptor} word 166 after "
                 f"{164 if not branch else 165} scene {9 if not branch else 0}")
            take(f"Personal trip actor {actor} descriptor {descriptor} scene {destination} row 163 home 1 "
                 f"readings {order}")
        take(f"Place visit actor {actor} branch {branch} answers {answers} editors {int(branch != 3)} "
             f"descriptor {descriptor} scene {destination} signs {signs} home 1")
    # CheckHomeOffers uses a fresh actor at period 0. Scene 7 opens later.
    pools = ({SCENE_START[k] + i for k in earned_places(actor) if k != 7 for i in (0, 1)},
             {i for i, scene_id in familiar_offers(actor).items() if scene_id == start})
    first = []
    calls = {}
    for mode in range(2):
        for branch in range(3):
            entered = int(branch == 2)
            # Toro dispatches GAME12 here. The other four room controllers
            # consume the destination at NamedOutingStage::enter.
            route = ("6 7 12 " if actor == 0 else "6 7 ") + "21 22 28 36 40"
            dispatch = take(rf"Trip dispatch actor {actor} mode {mode} branch {branch} services ([0-9 ]+)")
            require(dispatch[1] == (route if entered else "22"), f"Unexpected trip services in {name}")
            for service in dispatch[1].split():
                key = "invitation_game_" + service
                calls[key] = calls.get(key, 0) + 1
            result = take(rf"Offer actor {actor} mode {mode} branch {branch} destination ([1-9]\d*) "
                          rf"answers ([1-9]\d*) editors {int(branch > 0)} visited {entered} word {163*entered}")
            place = int(result[1])
            if not branch:
                first.append(place)
            require(place == first[mode] and place in pools[mode] and (int(result[2]) > 1) == entered,
                    f"The invitation editor or destination changed for {name}")
    require(first[0] != first[1], f"The two destination pools must be distinct for {name}")
    # The repeat test keeps the same RNG stream until all three of
    # Kaeru's refusal lines have appeared. The others have one opening.
    refusals, greetings = (5, 3) if actor == 4 else (1, 1)
    take(f"Trip prompts actor {actor} refusals {refusals} greetings {greetings} "
         f"messages {5*refusals+1} motions {3*refusals+1} cancel 1")
    calls.update(prompt_refusals=refusals, prompt_greetings=greetings, prompt_messages=5*refusals+1,
                 prompt_motions=3*refusals+1, prompt_cancels=1)
    flags = 1 << start
    take(opener)
    take(r"After offer 1 answers 1 editors 1 entered 0 ASC [1-9]\d*")
    take(rf"Offer save actor {actor} scene 0 count 18 delay 5 flags {flags} home ASC [1-9]\d*")
    take(opener)
    answers, manual, count, frames, _ = accepted_visit(take, name, actor, start, scene, entry)
    take(f"Actor {actor} home offers verified with cancellation, acceptance and a cold return visit")
    require(not lines, f"Repeated home invitation event for {name}")
    return {**calls, "day_group_paths": 5, "immediate_visits": 2, "immediate_signs": 11, "personal_visits": 2,
            "linked_readings": 1, "fallback_readings": 1, "home_readings": 2,
            "declined_associations": 2, "unlinked_readings_at_school": 1, "unlinked_readings_at_home": 1,
            "school_rounds": len(rounds), "school_words": sum(count for _, _, count in rounds),
            "school_editor_answers": len(answers_at_school), "school_new_links": 2,
            "school_replays": len(answers_at_school), "school_replay_words": replays,
            "dialogue_paths": 6, "cancelled_edits": 1, "learned_row": 163,
            "new_scene": scene, "invitation_descriptor": entry, "answers": answers,
            "manual_descriptor": manual, "cold_revisits": 1, "menu_places": count, "visible_lines": 6,
            "departures": len(frames), "covered_frames": sum(frames)}


def trip_fields(actor, start, scene):
    walking = (75, 60, 60, 65, 75)[actor]
    cover = rf" walk {walking} wipe 40 covered ([1-9]\d*)"
    flags = (1 << start) | (1 << scene)
    return cover, flags


def accepted_visit(take, name, actor, start, scene, entry, delay=None):
    """Check the lesson, travel timing, new flag, six panels and both return activities."""
    cover, flags = trip_fields(actor, start, scene)
    take(rf"Descriptor {entry} scene {scene} row 163 label (?:[0-9a-f]{{2}})+")
    answers = take(rf"After offer 1 answers ([1-9]\d*) editors 1 entered {scene} ASC [1-9]\d*")
    first = take(f"Visible trip panels actor {actor} descriptor {entry} arrival 2 home 1" + cover)
    timer = take(rf"Offer save actor {actor} scene {scene} count 1 delay (\d+) flags {flags} home ASC [1-9]\d*")
    require(int(answers[1]) > 1 and 120 <= int(timer[1]) < 480, f"Bad invitation answers or delay for {name}")
    require(delay is None or delay == int(timer[1]), f"Planned and actual delays differ in {name}")
    manual, count, covered, interaction = return_visit(take, name, actor, start, scene, delay is not None)
    return int(answers[1]), manual, count, (int(first[1]), covered), interaction


def return_visit(take, name, actor, start, scene, contact, changing=False):
    cover, flags = trip_fields(actor, start, scene)
    take(f"Restored invite actor {actor} scene {scene} flags {flags} away 0")
    count = 1 if actor == 2 and not contact else 2
    take(f"Invitation list actor {actor} places {count}")
    interaction = None
    if changing:
        take(f"Period change actor {actor} scene 2 from 939 to 940")
    if contact:
        before = take(rf"Starting conversation actor {actor} place {scene} variant ([1-9]\d*) command ([1-9]\d*)")
        speech = take(r"Contact 2 topic [1-9a-f][0-9a-f]* last [1-9a-f][0-9a-f]* messages ([1-9]\d*) "
                      r"answers (\d+) editors (\d+) completed 1 frame [1-9]\d*")
        after = take(r"After contact 2 activity ([1-9]\d*) command ([1-9]\d*)")
        take(f"Resumed destination {scene} actor {actor} variant {before[1]} activity {after[1]} command {after[2]}")
        memo = take(trip_memo(actor, scene))
        require(memo[1] == before[1] and memo[2] == after[1] and int(memo[3]) > int(memo[2]),
                f"Notebook changed the destination or did not resume activity in {name}")
        interaction = tuple(map(int, speech.groups()))
    repeat = take(rf"Visible repeat panels actor {actor} descriptor ([1-9]\d*) arrival 2 home 1" + cover)
    if changing:
        take(rf"Afternoon actor {actor} closed 2 places {int(actor!=2)} lines [1-9]\d* ASC [1-9]\d*")
    if count == 1:
        take("Evening actor 2 places 2 cancelled deferred 1 expired 1")
    follow = take(rf"Return visit actor {actor} place {scene} option ([12]) destination ([1-9]\d*) "
                  r"away ASC ([1-9]\d*) home ASC [1-9]\d*")
    manual = int(follow[2])
    if interaction is not None:
        require(follow[2] == before[1] and follow[3] == before[2], f"Conversation changed the visit in {name}")
    require(int(follow[1]) <= count and manual_destinations(actor).get(manual) == scene
            and follow[2] == repeat[1],
            f"Bad return trip for {name}")
    return manual, count, int(repeat[2]), interaction


def gift_measurements(name, output):
    # The script cases and room processes have separate draw streams. Usagi
    # has several eligible items in both groups. The cold load must preserve
    # the exact selection made in the corresponding room.
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-outing-gifts" for a in actors}, f"Unexpected gift test {name}")
    actor = actors.index(name.split("-")[1])
    scene, caller, entry, categories, initial, unit = (
        (12, "89b85", "12c61", (7, 11), 107, (112, 117)),
        (19, "67dd2", "136a7", (3, 5), 120, (160, 157)),
        (3, "63cfb", "13281", (1, 2), 97, (50, 49)),
        (16, "67f0b", "13ced", (6, 5), 92, (133, 132)),
        (11, "67d04", "137f4", (7, 11), 102, (109, 108)),
    )[actor]
    who = actors[actor].title()
    prefixes = ("Room effects ", "Gift draw ", "Repeated place gift draw ", "Gift capacity actor ",
                "Last slot gift draw ", "Souvenir discard ", "Discard gift draw ", "Souvenir lesson ", "Souvenir follow-up ",
                "Input outing count ", "Away scene ",
                "Learned ", "Contact 3 topic ", "After answer ", "Opened slot ",
                "DOKODEMO_NULL_PCM", "Audio delivery ", "Delivery camera ", "Roof ", "Trip ", "After reward ", "Bag ",
                "Restored gift ", "Souvenir actor ", "Curtain actor ", "Trip inventory ") + tuple(a.title()+" outing gift " for a in actors)
    lines = iter(line for line in output.splitlines() if line.startswith(prefixes)
                 or re.match(r"^Actor \d+ scene \d+ draw ", line))

    def take(expression):
        match = re.fullmatch(expression, next(lines, ""))
        require(match, f"Missing or reordered gift observation for {name} ({expression})")
        return match

    take("Room effects 4 present, dual note 50416 frames matched before SE gain")
    if actor:
        cases = [(draw, choice, int(draw == 0), 2, 0, unit[choice-1])
                 for draw in (0, 35, 70) for choice in (1, 2)]
        cases.append((70, 1, 0, 2, 0, 18))
    else:
        cases = ((0, 1, 1, 2, 0, 112), (34, 2, 1, 2, 0, 117), (35, 1, 0, 1, 2, 112),
                 (69, 2, 0, 1, 2, 117), (35, 2, 0, 2, 0, 117), (69, 1, 0, 2, 0, 112),
                 (70, 1, 0, 2, 0, 112), (99, 2, 0, 2, 0, 117),
                 (0, 1, 1, 1, 0, -1), (70, 1, 0, 2, 0, 18))
    dispatch = {}

    def record_services(sequence):
        for value in sequence.split(","):
            key = "gift_game_" + value
            dispatch[key] = dispatch.get(key, 0) + 1

    for draw, answer, editors, options, linked, item in cases:
        if actor:
            take(f"Actor {actor} scene {scene} draw {draw} answer {answer}")
        if item == 18:
            # This is an existing item. The visitor never enters the room.
            take(f"Gift capacity actor {actor} retained 170 received -1 home 0 refused 1 warning 0")
        services = take(f"Gift draw {draw} answer {answer} editors {editors} choices {options} "
                        f"linked {linked} returns 1 item {item} services ([0-9,]+)")[1]
        # The declined word editor and the full bag both end before the visitor arrives.
        if item == -1 or item == 18:
            expected = "22,36" if item == -1 else "22"
        else:
            expected = ("6," if actor else "6,12,") + "22,23,27,36,37,41,44,45,73"
        require(services == expected, f"Unexpected gift services for {name}, draw {draw}, answer {answer}")
        record_services(services)
    if actor == 0:
        extra = take("Repeated place gift draw 0 answer 2 editors 1 choices 2 linked 0 returns 1 "
                     "item 117 services (6,12,21,22,23,27,36,37,41,44,45,73)")[1]
        record_services(extra)
        dispatch["repeated_place"] = 1
    else:
        take(f"Actor {actor} scene {scene} draw 70 answer 1")
    take(f"Gift capacity actor {actor} retained 169 received 169 home 1 refused 0 warning 1")
    expected = ("6," if actor else "6,12,") + "22,23,27,36,37,41,44,45,73"
    take("Last slot gift draw 70 answer 1 editors 0 choices 3 linked 0 returns 1 "
         f"item {unit[0]} services {expected}")
    record_services(expected)
    if actor:
        take(f"Actor {actor} scene {scene} draw 70 answer 2")
    take(f"Souvenir discard slot 169 item {unit[1]} declined 1 action 16 kept 169")
    take("Discard gift draw 70 answer 2 editors 0 choices 2 linked 0 returns 1 "
         f"item -1 services {expected}")
    record_services(expected)
    lesson_cases = prompts = resumes = bridges = rounds = 0
    if actor:
        # Toro already tries the first cancellation in the older draw sequence.
        take(f"Actor {actor} scene {scene} draw 0 answer 1")
        take("Gift draw 0 answer 1 editors 1 choices 1 linked 0 returns 1 item -1 services 22,36")
        record_services("22,36")
        lesson_cases += 1
    dispatch["trip_lesson_declined"] = 1
    for first in (1, 2):
        for answer in (1, 2):
            if actor:
                take(f"Actor {actor} scene {scene} draw 70 answer {answer}")
            # A second item can match the first word for Usagi and Kaeru.
            one_word = first == 1 and actor in (2, 4)
            visits = 2 if first == 1 and not one_word else 1
            for previous in range(visits):
                choices = ((4, 5, 8), (7, 3, 9), (5, 0, 7), (7, 6, 12), (5, 0, 7))[actor]
                take(f"Souvenir lesson first {first} previous {previous} editors {2-previous} "
                     f"prompts {2-previous} bridge {1-previous} choices {choices[2 if first == 2 else previous]} "
                     f"words {first+previous} restored 1 scene {scene} services 21,22,36")
                record_services("21,22,36")
                prompts += 2 - previous
                resumes += previous
                bridges += 1 - previous
                rounds += 1
            item = ((112, 115), (155, 156), (50, 49 if one_word else 48), (133, 130),
                    (107, 110 if one_word else 108))[actor][answer-1]
            word = 163 if one_word else 162 + answer
            take(f"Souvenir follow-up first {first} answer {answer} item {item} "
                 f"word {word} editors 0 returns 1 services {expected}")
            record_services(expected)
            key = f"trip_lesson_{first}_{answer}_"
            dispatch.update({key+"item": item, key+"row": word, key+"visits": visits})
            if not actor:
                key = f"roof_lesson_{item}"
                dispatch[key] = dispatch.get(key, 0) + 1
            lesson_cases += 1
    if not actor:
        dispatch.update(roof_lesson_rounds=rounds, roof_lesson_prompts=prompts,
                        roof_lesson_resumes=resumes, roof_lesson_bridges=bridges)
    lesson_cases += rounds
    dispatch.update(bag_limit_refused=170, bag_limit_retained=169, bag_limit_slot=169,
                    bag_limit_warnings=1, bag_limit_declines=1, bag_limit_discard=unit[1])
    # The script test requests the first eligible item. In the actual room,
    # selecting sign text consumes draws before the school gift is selected.
    eligible = ((50, 52, 53, 57, 58, 60), (49, 51, 54, 55, 59, 61)) if actor == 2 else ((unit[0],), (unit[1],))
    deliveries = []
    positions = {49: (18,), 50: (10,), 51: (10, 12), 52: (15,), 53: (15,), 54: (10, 12),
                 55: (11,), 57: (16,), 58: (16,), 59: (17,), 60: (10,), 61: (8,), 108: (10,),
                 109: (10,), 112: (17,), 117: (6,), 132: (14,), 133: (13,), 157: (11,), 160: (9, 12)}
    visible = 0
    panned = 0
    camera = {}
    trips = 0
    for choice in range(3):
        take(rf"Input outing count 19 clock \d+ interval 5 places {1 << scene}")
        if choice:
            for i, category in enumerate(categories):
                take(rf"Learned {163+i} category {category} serial {1+i} bytes 2 ASC [1-9]\d*")
        take(f"Away scene {scene}")
        if not choice:
            take(rf"Contact 3 topic {entry} last [0-9a-f]+ messages [1-9]\d* answers 1 editors 1 completed 1 frame \d+")
            take(r"After answer 0 saved meter 18 interval 5 home ASC [1-9]\d*")
            continue
        take("DOKODEMO_NULL_PCM_V1")
        take("Audio delivery event ports 59 57 frames 50416 tail 1192 settings 5 muted 1 ended 5 reused 4 bgm 0")
        item = int(take(r"Opened slot 1 gift ([1-9]\d*) rows 2")[1])
        require(item in eligible[choice-1], f"Ineligible gift for answer {choice} in {name}")
        deliveries.append(item)
        view = take(rf"Delivery camera actor {actor} answer {choice} start (-?\d+) centre (-?\d+) samples (\d+)")
        camera[f"delivery_camera_{choice}_start"] = 2500 + int(view[1])
        camera[f"delivery_camera_{choice}_centre"] = 2500 + int(view[2])
        camera[f"delivery_camera_{choice}_samples"] = int(view[3])
        place = "Trip" if actor else "Roof"
        take(f"{place} {caller} to {entry} answer {choice} switches 6 panels 6 "
             "visitor commands 9 host reaction 87 cue 1 home 1")
        clock = take(rf"After answer {choice} saved meter 1 interval (\d+) home ASC [1-9]\d*")
        require(30 <= int(clock[1]) <= 299, "Wrong return interval")
        take(rf"After reward {item} meter 1 gift date \d{{8}} text lengths [1-9]\d*/[1-9]\d*")
        take(f"Bag 2 row 0 gift {initial} category 1")
        take(f"Bag 2 row 1 gift {item} category 1")
        take(rf"Restored gift {item} in slot 1 home ASC [1-9]\d*")
        pair = []
        wide = None
        for action in (13, 14):
            if item == 61:
                pan = take(rf"Curtain actor 2 action {action} live 0 view ([0-9a-f]{{64}}) right 0 left ([1-9]\d*)")
                require(actor == 2 and (wide is None or wide == pan[1]), "Unpaired right-side curtain frames")
                wide = pan[1]
            row = take(rf"Souvenir actor {actor} answer {choice} item {item} action {action} slot 1 "
                       r"spot (\d+) changed ([1-9]\d*) saves 1 before ([0-9a-f]{64}) after ([0-9a-f]{64})")
            spot, pixels = int(row[1]), int(row[2])
            require(spot in positions[item] and pixels <= 480*272 and row[3] != row[4],
                    f"Invalid placement or unchanged frame for gift {item}")
            if item == 61:
                require(pixels == int(pan[2]) and pixels <= 23 * 127 and wide not in (row[3], row[4]),
                        "The fixed left view must reveal the curtain")
                panned += 1
            pair.append((spot, pixels, row[3], row[4]))
        spot, pixels, before, placed = pair[0]
        require(pair[1] == (spot, pixels, placed, before), f"Storing gift {item} did not restore the room")
        visible += pixels
        if actor == 0:
            # One fresh branch per decision, all from this placed model.
            for command, events, bound, slot, category, count in (
                (0, 0, 1, 1, 0, 2), (15, 1, -1, 1, 2, 2), (16, 1, -1, -1, -1, 1)
            ):
                take(f"Trip inventory actor 0 scene 12 item {item} action {command} "
                     f"rows 3 cancelled 1 declined 1 events {events} rebound {bound} "
                     f"slot {slot} category {category} items {count} home rows 5 saves 1 reload 1")
                trips += 1
    take(f"{who} outing gift completed both answers, two cold inventory visits and one declined lesson")
    require(next(lines, None) is None, "Duplicate outing observations")
    result = {**dispatch, **camera, "script_cases": len(cases) + 2 + int(actor == 0) + lesson_cases,
            "linked_paths": sum(bool(c[4]) for c in cases),
            "cancelled_lessons": 1, "deliveries": 2, "visitor_commands": 18, "speaker_panels": 12,
            "two_note_frames": 50416, "second_note_tail": 1192, "delivery_events": 2,
            "delivery_renders": 10, "muted_renders": 2, "channel_reuses": 8, "cold_visits": 2,
            "roof_bag_visits": trips, "roof_bag_changes": trips // 3 * 2, "roof_bag_reloads": trips,
            "live_changes": 4 - panned, "paired_side_views": panned,
            "souvenir_placements": 2, "souvenir_releases": 2, "model_saves": 4, "decorated_pixels": visible,
            "first_gift": deliveries[0], "second_gift": deliveries[1]}
    from native_verification import delivery_views
    delivery_views({name: {"state": "passed", "observations": result}})
    return result


def card_views(output, pairs):
    """Match the screen check to the participant's own interview."""
    rows = [s for s in output.splitlines() if s.startswith(("CComCard ", "Interview local "))]
    require(len(rows) == 4 * len(pairs), "Missing or duplicate card views")
    for number, visits in enumerate(pairs):
        for side, visit in enumerate(visits, 1):
            offset = 4 * number + 2 * (side - 1)
            require(rows[offset] == f"CComCard participant {side} row 601 visits {visit} preview 1 "
                    "received 1 cues 2 events 32 33 frames 4 9 fields 4" and
                    re.fullmatch(rf"Interview local {side} prompts [1-9]\d* completed 1 opinion 132 alias matched",
                                 rows[offset+1]), "Card owner, visit, animation or interview mismatch")
    views = 2 * len(pairs)
    return {"card_previews": views, "card_receipts": views, "card_cues": 2 * views, "card_frames": 2 * views}


def card_story_review(output):
    """Match sender, recipient and cancelled room to separate local card sessions."""
    marker = "\nLocal story review\n"
    require(output.count(marker) == 1, "Missing or duplicate story review")
    plain, trial = output.split(marker)
    require("Reviewed story " not in plain, "Story result outside the reviewed session")
    log = iter(trial.splitlines())
    seats = set()
    for side, include, sent, got, saved, prompts in ((1, 1, 1, 0, 0, 3), (2, 0, 0, 1, 1, 5), (0, 1, 0, 0, 1, 0)):
        def take(expected):
            require(next(log, "") == expected, f"Incomplete story exchange on local side {side}")
        take(f"{side} 0")
        take("DOKODEMO_NULL_PCM_V1")
        take(f"Card phone participant {side} default private shared {int(side == 1)}")
        take("GAME49 selected card exchange and venue 0")
        if side:
            handoff = next(log, "")
            seat = 0 if handoff.startswith("Card handoff seat 0 ") else 1
            require(handoff == f"Card handoff seat {seat} approach {267+seat} pose 273 exchange {269+seat} "
                    "messages 2 return 271 show 53" and seat not in seats, "Story card seat or handoff mismatch")
            seats.add(seat)
            take("Received and acknowledged friend row 601")
            for count in (2, 5, 7, 2, 2)[:prompts]:
                take(f"Friend interview option count {count}")
        take(f"MEISHI ASC 266 ready before GAME61 room restored exchange {int(bool(side))}")
        take(f"Reviewed story side {side} included {include} sent {sent} received {got} retained {saved} prompts {prompts}")
        if side:
            take(f"CComCard participant {side} row 601 visits 1 preview 1 received 1 cues 2 events 32 33 frames 4 9 fields 4")
            take(f"Interview local {side} prompts {prompts} completed 1 opinion 132 alias matched")
            take("Protected slot and cold notebook contain " + ("SORA" if side == 1 else "HANA"))
        else:
            take("Source cancellation returned to the room with an empty notebook")
    require(not list(log), "Extra lines after the cancelled story")
    return plain, {"story_reviews": 3, "story_transfers": 1, "story_retained": 2, "story_receipts": 1,
                   "story_sender_prompts": 3, "story_recipient_prompts": 5, "story_aborted": 1}


def card_interviews(output, returning):
    rows = [line for line in output.splitlines() if line.startswith(("Interview local ", "Friend interview option "))]
    expected = []
    for side in (1, 2):
        expected.extend(f"Friend interview option count {count}" for count in (2, 5, 7))
        expected.append(f"Interview local {side} prompts 3 completed 1 opinion 132 alias matched")
    if returning:
        for side in (1, 2):
            expected.append("Friend interview option count 2")
            expected.append(f"Interview local {side} prompts 1 completed 1 opinion 132 alias matched")
    require(rows == expected, "Missing first interview or changed relationship on a repeat visit")
    return {"first_interviews": 2, "return_greetings": 2 if returning else 0,
            "card_answers": 8 if returning else 6, "retained_aliases": 2 if returning else 0}


def notebook_gifts(actor, output):
    rows = [line for line in output.splitlines() if re.match(r"^Actor \d+ notebook ", line)]
    expected = []
    flags = 0

    def outcome(count, stage, bound=0, item=-1, slot=-1):
        expected.append(f"Actor {actor} notebook friends {count} outcome {stage} flags {flags} "
                        f"candidates {bound} gift {item} slot {slot} asks {5 if item >= 0 else 4}")

    for index, (limit, matches, gift) in enumerate(((10, 31, 106), (30, 15, 49), (50, 5, 116), (99, 4, 120))):
        outcome(limit - 1, "below")
        if not index:
            outcome(limit, "empty")
            outcome(limit, "full")
        flags |= 4096 << index
        outcome(limit, "awarded", matches, gift, index + 1)
        outcome(limit, "claimed")
    expected.append(f"Actor {actor} notebook awards 4 returns 14 flags 61440 items 5")
    require(rows == expected, "Missing notebook gift, duplicate award or incomplete meeting")
    away = [line for line in output.splitlines() if " away notebook " in line]
    scene = (12, 19, 3, 16, 11)[actor]
    trip = re.fullmatch(rf"Actor {actor} away notebook friends 10 scene {scene} descriptor (\d+) "
                        rf"restores {int(actor==0)} receipt 1 flags 4096 gift 106 slot 1 asks 5 returns 1",
                        away[0]) if len(away) == 1 else None
    require(trip and 0 < int(trip[1]) < 133, "Missing gift return from an outing")
    return {"away_notebook_awards": 1, "away_notebook_scene": scene, "away_notebook_restores": int(actor==0),
            "notebook_awards": 4, "notebook_preconditions": 6, "notebook_repeat_refusals": 4,
            "notebook_returns": 14}


def read_card_stories(actor, output):
    rows = [line for line in output.splitlines() if line.startswith("Story interview")]
    expected = [(row, reply, 0) for row in (603, 602) for reply in range(1, 5)] + [(602, 0, 1), (610, 0, 1)]
    require(len(rows) == len(expected), f"Missing or duplicate card stories for resident {actor}")
    masks = {603: 0, 602: 0}
    for actual, (row, reply, stored) in zip(rows, expected):
        require(actual == f"Story interview actor {actor} row {row} reply {reply} stored {stored} return 1",
                f"Unexpected story on card {row} for resident {actor}")
        if reply:
            masks[row] |= 1 << (reply - 1)
    return {"card_story_actor": actor, "card_story_new": masks[603], "card_story_repeat": masks[602],
            "card_story_question": expected[8][0], "card_story_award": expected[9][0], "card_story_returns": len(rows)}


def meeting_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-friends-menu" for a in actors}, f"Unknown meeting actor in {name}")
    actor = actors.index(name.split("-")[1])
    records = iter(line for line in output.splitlines() if line.startswith(
        ("Exchange ", f"Actor {actor} local meetings ", "Room meeting ", "Room meetings actor ", "Verified actor ")))
    relation, address, keyboard = ((132, 1, "none"), (66, 3, "none"), (33, 5, "none"),
                                   (264, 7, "manual"), (528, 7, "cancel"))[actor]
    count = 5 if keyboard == "manual" else 4
    handoffs = [row for row in output.splitlines() if " card handoffs across " in row]
    require(handoffs == [f"Actor {actor} card handoffs across visits 8 seats 4,4 messages 16"],
            f"Missing card presentations across both seats for {name}")
    repeat = [line for line in output.splitlines() if " repeat card row " in line]
    require(repeat == [f"Actor {actor} repeat card row 602 visits 2,10,11,20 numbered 6 short 2 choices 4,4 returns 8"],
            f"Missing repeat greeting, visit number or close for {name}")
    interviews = [line for line in output.splitlines() if "first card interview" in line]
    require(interviews == [f"Actor {actor} first card interview row 601 answer {actor+1} relation {relation} "
                           f"address {address} keyboard {keyboard} asks {count} returns 1"],
            f"Missing card questions, saved fields or return for {name}")
    cases = [(9, -1, 0), (8, -1, 3), (8, -1, 2), (8, -1, 1)]
    cases.extend((arg, venue, 0) for arg in (7, 8, 9) for venue in (4, 0, 1, 2, 3))
    cases.append((7, -1, 0))
    closed = 0
    for argument, choice, missing in cases:
        require(next(records, "") == f"Exchange {actor} action {argument} venue {choice} missing {missing}",
                f"Missing or reordered exchange case in {name}")
        services = "21" if choice < 0 else "21,22" if choice == 4 else "21,22,49,68"
        row = next(records, "")
        require(row == f"Exchange dispatch actor {actor} action {argument} venue {choice} services {services}",
                f"Missing or unexpected exchange services in {name}")
        closed += int(row.endswith(",68"))
    summary = re.fullmatch(rf"Actor {actor} local meetings refused 5 cancelled 3 tickets withdrawn 12 "
                           r"lines ([1-9]\d*) commands ([1-9]\d*)", next(records, ""))
    require(summary, f"Missing meeting outcomes in {name}")
    lines, commands = map(int, summary.groups())
    require(lines >= len(cases) and commands >= len(cases), f"Missing responses in {name}")
    balloons = 0
    for argument, choice in ((7, 5), (8, 0), (9, 5)):
        record = re.fullmatch(rf"Room meeting {actor} action {argument} venue {choice} "
                              r"lines ([1-9]\d*) ASC [1-9]\d*", next(records, ""))
        require(record, f"Expected a visible reply and resumed activity for {argument} in {name}")
        balloons += int(record.group(1))
    require(next(records, "") == f"Room meetings actor {actor} panels 3 eligible 2 saved contacts 2" and
            next(records, "") == f"Verified actor {actor} friends menus with six saved files" and
            next(records, None) is None, f"Incomplete saved meeting counters in {name}")
    return {**read_card_stories(actor, output), "script_cases": len(cases), "refusals": 5, "menu_cancels": 3,
            "withdrawn_requests": closed,
            "messages": lines, "commands": commands, "room_actions": 3, "room_messages": balloons,
            "activity_returns": 3, "saved_contacts": 2, "save_files": 6, "card_interviews": 1,
            "numbered_visits": 6, "short_visits": 2, "repeat_returns": 8,
            "repeat_handoffs": 8, "repeat_seats": 2, "repeat_messages": 16,
            "card_dialogues": count - 1, "card_editors": int(address == 7), **notebook_gifts(actor, output)}


def guest_lesson_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-guest-lessons" for a in actors}, f"Unknown guest lesson actor in {name}")
    actor = actors.index(name.split("-")[1])
    log = iter(line for line in output.splitlines() if line.startswith(
        ("Guest question ", "First visitor ", "Guest confirm ", "Visitor lesson ", "Visitor memo ",
         "Visitor follow-up ", "Visitor repeat ", "Visitor handoff ", "Visitor readback ", "Verified actor ")))
    handoff = re.fullmatch(rf"Visitor handoff actor {actor} row 601 guest 1 word 1 answers 7 contacts 2 ASC ([1-9]\d*)",
                           next(log, ""))
    row, seen = (164, 3) if actor else (163, 1)
    readback = re.fullmatch(rf"Visitor readback actor {actor} row 601 saying {row} restored 1 tab 5 mask {seen} "
                            r"visits 1 ASC ([1-9]\d*)", next(log, ""))
    require(handoff and readback and next(log, "") == f"Verified actor {actor} returning player via six files",
            f"Missing the player handoff or its saved visitor in {name}")
    flag, category = (8, 16384) if actor == 0 else (32, 32768) if actor == 4 else (16, 8192)
    require(next(log, "") == f"Guest question actor {actor} row 601 mask {flag} category {category} prepared 0 recorded 1",
            f"Missing the guest interview before the first lesson in {name}")
    first = re.fullmatch(rf"First visitor actor {actor} reply lesson choices 12 lines ([1-9]\d*) "
                         r"mentions ([1-9]\d*) updates 1 resumed (\d+) contacts 1 ASC [1-9]\d*", next(log, ""))
    require(first and int(first[2]) <= int(first[1]) and 3600 < int(first[3]) < 6000 and
            next(log, "") == f"Guest confirm actor {actor} reply lesson delay 1 count 1 volume 128",
            f"Missing first visit or lesson confirmation in {name}")
    # The four non-Toro profiles bring their own first entry into the two
    # visits. Both paths must show it beside the two guest entries.
    start, mask = (164, 7) if actor else (163, 3)
    wait = int(first[3])
    idle = prompts = followups = 0
    for offset, mode in enumerate(("keep", "replace")):
        result = re.fullmatch(rf"Visitor lesson actor {actor} row 601 choice {offset+1} answers 10 "
                              rf"words 2 saying {start+offset} updates 1 resumed (\d+) ASC [1-9]\d*", next(log, ""))
        require(result and 3600 < int(result[1]) < 6000, f"Missing {mode} lesson choice for {name}")
        wait += int(result[1])
        require(re.fullmatch(rf"Visitor memo actor {actor} row 601 saying {start+offset} "
                             rf"restored 2 tab 5 mask {mask} visits 2 ASC [1-9]\d*", next(log, "")) and
                next(log, "") == f"Verified actor {actor} guest lesson {mode} via six files",
                f"Missing the cold memo after {mode} in {name}")
        if mode == "keep":
            # The next two contacts start in separate processes, each
            # consuming just the previous System save. The companion picks.
            replies = (("c433", "a88b"), ("cd78", "cf65"), ("c165", "c329"),
                       ("d9b3", "d9b3"), ("cd7a", "b195"))[actor]
            flags = ((72, 72), (48, 112), (48, 112), (16, 16), (96, 96))[actor]
            for visit, (reply, bits) in enumerate(zip(replies, flags), 3):
                sizes = ("243222" if actor == 3 else "24232222" if visit == 4 and actor in (0, 4)
                         else "2424222")
                result = re.fullmatch(rf"Visitor follow-up actor {actor} row 601 visit {visit} choices {sizes} "
                                      rf"reply {reply} visible 1 lines (\d+) updates 1 idle (\d+) prompt (\d+)",
                                      next(log, ""))
                require(result and int(result[1]) >= len(sizes) and 3600 < int(result[2]) < 6000 and
                        0 < int(result[3]) <= int(result[2]), f"Missing reply or idle phase on visit {visit} in {name}")
                followups += len(sizes)
                idle += int(result[2])
                prompts += int(result[3])
                require(re.fullmatch(rf"Visitor follow-up save actor {actor} visit {visit} words 2 "
                                     rf"flags {bits} ASC [1-9]\d*", next(log, "")),
                        f"Missing restored words or activity on visit {visit} in {name}")
            require(re.fullmatch(rf"Visitor memo actor {actor} row 601 saying {start} "
                                 rf"restored 2 tab 5 mask {mask} visits 4 ASC [1-9]\d*", next(log, "")) and
                    next(log, "") == f"Verified actor {actor} guest lesson after four visits via six files",
                    f"Missing notebook after four visits in {name}")
            require(re.fullmatch(rf"Visitor repeat actor {actor} row {start} from 601 mentions 2 "
                                 r"words 2 visits 4 opinion 4/66 contacts 1 ASC [1-9]\d*", next(log, "")),
                    f"Missing the original teacher or repeat answer after restoring the fourth visit in {name}")
    require(next(log, None) is None, f"Unexpected extra visit in {name}")
    # This is a separate branch from the first slot. Its cold read is
    # independent of the three reads in the two-word and follow-up cases.
    return {"recap_guest": 601, "recap_choices": 7, "recap_contacts": 2, "recap_word": row,
            "recap_mask": seen, "recap_after": int(handoff[1]), "recap_readback": int(readback[1]),
            "guest": 601, "lesson_contacts": 3, "lesson_replies": 32, "first_word": start,
            "second_word": start+1, "kept": 1, "replaced": 1, "cold_reads": 3, "memo_mask": mask,
            "invitation_updates": wait, "followup_visits": 2, "followup_answers": followups,
            "followup_idle": idle, "followup_prompts": prompts,
            "repeat_lessons": 1, "teacher_mentions": 2, "repeat_word_count": 2}


def invitation_measurements(actor, output):
    rows = [line for line in output.splitlines() if line.startswith("Visitor report ")]
    require(len(rows) == len(INVITATION_CASES), "Wrong visitor report count")
    result = {}
    for number, line in enumerate(rows):
        expected = invitation_case(number)
        prefix = f"Visitor report actor {actor} case {number} "
        pattern = prefix + " ".join(rf"{k} (0|[1-9]\d*)" for k in expected)
        match = re.fullmatch(pattern, line)
        require(match and tuple(map(int, match.groups())) == tuple(expected.values()),
                f"Unexpected visitor report for actor {actor} case {number}")
        for key, value in zip(expected, match.groups(), strict=True):
            result[f"recap_{number}_{key}"] = int(value)
    return result


def guest_topic_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-guest-topics" for a in actors}, f"Unknown guest topic actor in {name}")
    actor = actors.index(name.split("-")[1])
    markers = ("Guest topic ", "Guest case ", "Guest lesson", "Guest return ", "Guest quiz", "Guest blood ", "Guest birthday ",
               "Guest teacher ", "Guest gesture ", "Guest editor ", "Guest delivery ", "Guest capacity ", "Guest vacancy ", "Guest duplicate ",
               "Guest phrase", "Private remark ", "Guest invitation ", "Guest repeat ", "Known reply ")
    log = iter(line for line in output.splitlines() if line.startswith(markers))
    require(next(log, "") == (f"Guest blood actor {actor} row 601 choices 6 values 4 clear 1 retain 1 "
                              "restores 6 rejected 4"), f"Missing blood type updates and refusals in {name}")
    birthday_lines = (12, 10, 18, 8, 14)[actor]
    require(next(log, "") == (f"Guest birthday actor {actor} row 601 adjacent 2 greetings 2 lines {birthday_lines} "
                              "exits 5 repeats 1 duplicates 0 restores 5"),
            f"Missing birthday, ordinary farewell or restored greeting check for {name}")
    refusal = 4 if actor == 2 else 5
    for proceed, count, blocked in ((0, 1, 0), (1, 3, refusal)):
        require(next(log, "") == (f"Guest capacity actor {actor} proceed {proceed} friends 99 warnings 3 "
                                  f"answers {count} refusal {blocked} contacts 0 rows 700"),
                f"Missing full notebook outcome {proceed} for {name}")
    vacancies = (601, 650, 699)
    for row in vacancies:
        duplicate = 698 if row == 699 else 699
        require(next(log, "") == (f"Guest vacancy actor {actor} row {row} duplicate {duplicate} "
                                  "entries 2 contacts 1 neighbors 98"),
                f"Missing duplicate warning or replacement at row {row} for {name}")
    known = {}
    for action, retry, new_word in (("decline", 0, 0), ("empty", 1, 0), ("learn", 1, 1)):
        require(next(log, "") == (f"Guest duplicate actor {actor} retry {retry} replace {new_word} "
                                  f"known 163 editors {1 + retry} answers {14 if new_word else 8} "
                                  f"teacher {601 if new_word else 0} restored 1"),
                f"Missing or invalid duplicate lesson ({action}) in {name}")
        known[f"guest_known_{action}"] = 1
    require(next(log, "") == (f"Guest teacher actor {actor} row 163 from 601 named 5 anonymous 5 "
                              "answers 10 duplicates 0"), f"Missing repeat lessons about the guest's word in {name}")
    # A guest taught a word and attached a free-form question. Each path
    # begins from a copy of that visit and finishes the next conversation.
    selections = messages_after_prompt = delivered_lines = 0
    variants = (("gesture", "choice 1", 5, 89, 42, 4), ("gesture", "choice 2", 5, 90, 51, 4 + (actor == 2)),
                ("editor", "canceled 0 entries 1", 5, 69, 41, 5), ("editor", "canceled 1 entries 2", 6, 69, 41, 6))
    for index, (mode, option, count, motion, reply, lines) in enumerate(variants, 1):
        expected = (f"Guest {mode} actor {actor} {option} source 601 word 163 answers {count} "
                    f"motion {motion} reply {reply} lines {lines} restored 1")
        require(next(log, "") == expected, f"Missing guest {mode} {option} for {name}")
        selections += count
        messages_after_prompt += lines
        size = 5 if index == 1 else 6
        require(next(log, "") == (f"Guest delivery actor {actor} path {index} source 601 visit 2 lines {size} "
                                  "cleared 1 reused 1 canceled 1"),
                f"Missing delivery or slot reuse after {mode} {option} for {name}")
        delivered_lines += size
    require(next(log, "") == (f"Guest lessons actor {actor} entries 9 answers 112 contacts 9 "
                              "words 8 questions 6 canceled 3"), f"Missing guest lesson outcomes in {name}")
    resident = actors[actor].title()
    remark_source = GUEST_REMARKS[resident]
    for pair in range(1, 5):
        for slot, roll, entry, pool, first, last, names in guest_phrases(resident):
            require(next(log, "") == (f"Guest phrase actor {actor} option {slot} reply {pair} roll {roll} "
                                      f"entry {entry} pool {pool} first {first} last {last} names {names} "
                                      "lines 4 contact 3"),
                    f"Missing guest phrase for {name} pair {pair} option {slot} roll {roll}")
            if slot == 0 and roll == 24:
                require(next(log, "") == (f"Private remark actor {actor} topic {remark_source} reply {pair} "
                                          "messages 4 remaining 0 third 4 repeats 0"),
                        f"Missing remark, reply or later visit for {name} pair {pair}")
    activity, place, meal = GUEST_INVITATION_WORDS[actors[actor].title()]
    accepted = declined = alternatives = 0
    for subject, word in enumerate((activity, place, meal)):
        for answer in (0, 1):
            require(next(log, "") == (f"Guest invitation actor {actor} subject {subject} visit 6 word {word} "
                                      f"answer {answer} return 1 restored 1"),
                    f"Missing sixth-visit invitation for {name}, subject {subject}, answer {answer}")
            require(next(log, "") == (f"Guest repeat actor {actor} subject {subject} visit 7 word {word} "
                                      f"answer {answer} offered 0 alternative 1 restored 1"),
                    f"Missing seventh-visit replacement for {name}, subject {subject}, answer {answer}")
            if answer:
                declined += 1
            else:
                accepted += 1
            alternatives += 1
    visits = messages = answers = 0
    require(next(log, "") == f"Guest return actor {actor} row 601 visits 2 answers 9 flags 24 contacts 1",
            f"Missing second visit or automatic question in {name}")
    require(next(log, "") == f"Guest quizzes actor {actor} row 601 modes 2 correct 6 wrong 12 declined 2",
            f"Missing third-visit quiz results in {name}")
    # Number of first-day visits ending after 0, 1, 2 or 3 successful word draws.
    # Robo has a category with exactly one eligible word on the third visit.
    lengths = (5, 5, 1, 23) if actor == 1 else (6, 6, 0, 22)
    lookups = sum(n*size for n, size in enumerate(lengths))
    require(next(log, "") == (f"Guest quiz categories actor {actor} groups 17 returned 34 "
                              f"questions {lengths[3]} lookups {lookups} lengths " +
                              " ".join(map(str, lengths))), f"Missing guest quiz categories in {name}")
    require(next(log, "") == (f"Guest quiz names actor {actor} lessons 2 answers 16 questions 27 "
                              "paired 9 incomplete 1 uses 37"), f"Incomplete quiz after name lessons in {name}")
    for topic, amount in enumerate((24, 32, 16, 16, 304)):
        if topic == 3:
            for initial in range(4):
                for repeat in range(2):
                    require(next(log, "") == (f"Known reply actor {actor} initial {initial} replace {repeat} "
                                              f"recalled 3 pending {repeat} restored 1"),
                            f"Missing relationship reply {initial} or follow-up {repeat} in {name}")
        # Two genders and two opening replies. The player trait question
        # also runs with a request for clarification before the answer.
        traits = amount if topic == 4 else 0
        retries = traits // 2
        count = 7 * amount + retries
        row = re.fullmatch(rf"Guest topic actor {actor} topic {topic} visits {amount} answers {count} "
                           rf"messages ([1-9]\d*) trait draws {traits} retries {retries} contacts {amount}",
                           next(log, ""))
        require(row and int(row[1]) >= amount, f"Missing guest topic {topic} in {name}")
        visits += amount
        answers += count
        messages += int(row[1])
    require(next(log, None) is None, f"Unexpected extra guest route in {name}")
    return {"guest_topics": 5, "guest_cases": visits, "guest_answers": answers, "guest_messages": messages,
            "guest_contacts": visits, "player_traits": 19, "trait_draws": 304, "clarifications": 152,
            "guest_lesson_cases": 9, "guest_lesson_answers": 112, "guest_lesson_contacts": 9,
            "guest_words": 8, "guest_questions": 6, "guest_cancellations": 3, "guest_return_answers": 9,
            "guest_quiz_modes": 2, "guest_quiz_correct": 6, "guest_quiz_wrong": 12, "guest_quiz_declined": 2,
            "quiz_categories": 17, "quiz_category_visits": sum(lengths), "quiz_category_lookups": lookups,
            "quiz_category_questions": lengths[3], "quiz_category_skips": sum(lengths[:3]),
            "quiz_name_lessons": 2, "quiz_lesson_answers": 16, "quiz_name_questions": 27,
            "quiz_name_pairs": 9, "quiz_name_incomplete": 1, "quiz_name_uses": 37,
            "guest_blood_types": 4, "guest_privacy": 1, "guest_retained": 1, "guest_card_reads": 6,
            "guest_write_refusals": 4, "guest_attributions": 5, "guest_unnamed": 5, "guest_repeat_answers": 10,
            "guest_reply_actions": 2, "guest_reply_texts": 2, "guest_reply_retries": 1,
            "guest_reply_choices": selections, "guest_reply_lines": messages_after_prompt, "guest_reply_restores": 4,
            "guest_delivery_returns": len(variants), "guest_delivery_lines": delivered_lines,
            "guest_delivery_reuses": len(variants), "guest_delivery_cancels": len(variants),
            "guest_book_friends": 99, "guest_book_full_cases": 2, "guest_book_full_contacts": 0,
            "guest_book_refusal_lines": refusal, "guest_book_replacements": len(vacancies),
            "guest_book_neighbors": 98 * len(vacancies),
            "guest_birthday_adjacent": 2, "guest_birthday_greetings": 2, "guest_birthday_lines": birthday_lines,
            "guest_birthday_exits": 5, "guest_birthday_repeats": 1, "guest_birthday_duplicates": 0,
            "guest_birthday_restores": 5,
            **guest_phrase_summary(resident), **invitation_measurements(actor, output),
            "guest_note_topic": remark_source, "guest_note_pairs": 4, "guest_note_first_lines": 16,
            "guest_note_next_lines": 16, "guest_note_remaining": 0, "guest_note_repeats": 0,
            "guest_invite_activity": activity, "guest_invite_place": place, "guest_invite_meal": meal,
            "guest_invite_accept": accepted, "guest_invite_decline": declined,
            "guest_invite_alternatives": alternatives, "guest_invite_repeated": 0,
            "guest_memory_replies": 4, "guest_memory_lines": 24, "guest_memory_dismiss": 4,
            "guest_memory_ask": 4, "guest_memory_pending": 4, **known}


def visitor_retry(log, name, actor, row):
    messages = 3 if actor in (2, 4) else 2
    conflict = re.fullmatch(rf"Name conflict actor {actor} row {row} editor ([1-9]\d*) messages {messages} "
                            rf"referrals {messages-1} reopened ([1-9]\d*)", next(log, ""))
    require(conflict and int(conflict[1]) < int(conflict[2]) < 6000, f"Invalid visitor retry in {name}")
    require(re.fullmatch(rf"Visitor retry actor {actor} choices 2 owner mentions 2 ASC [1-9]\d*", next(log, "")),
            f"Missing player reply after a visitor retry in {name}")
    return messages


def phone_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    revise = name.endswith("-visitor-phone-revise")
    suffix = "visitor-phone-revise" if revise else "visitor-phone"
    require(name in {f"game-{a}-{suffix}" for a in actors}, f"Unknown phone actor in {name}")
    actor = actors.index(name.split("-")[1])
    log = iter(line for line in output.splitlines() if line.startswith(
        ("Phone ", "First visitor ", "Guest confirm ", "Name conflict ", "Visitor retry ",
         "Restored guest ", "Verified actor ")))
    require(next(log, "") == f"Phone request actor {actor} choices 4 fields 140 unchanged cards 100",
            f"Missing pending phone request in {name}")
    lines = 0
    cases = (("phone", 8, 1, 1, 0), ("phone-private", 7, 0, 0, 1))
    if revise:
        cases = (("phone-revise", 9, 2, 2, 0), ("phone-cancel", 7, 1, 0, 0), ("phone-withdraw", 8, 1, 1, 0))
    for reply, count, typed, checked, denied in cases:
        state = "corrected" if reply == "phone-revise" else "empty-string"
        tail = f" acknowledgements 1 saved {state}" if revise else ""
        require(next(log, "") == f"Phone visit actor {actor} reply {reply} row 601 mask 2 editors {typed} "
                f"reviews {checked} refusals {denied} fields 140{tail}", f"Missing card or phone answer in {name}")
        first = re.fullmatch(rf"First visitor actor {actor} reply {reply} choices {count} lines ([1-9]\d*) "
                             r"mentions ([1-9]\d*) updates 1 resumed (\d+) contacts 1 ASC [1-9]\d*", next(log, ""))
        require(first and 0 < int(first[2]) <= int(first[1]) and 3600 < int(first[3]) < 6000 and
                next(log, "") == f"Guest confirm actor {actor} reply {reply} delay 1 count 1 volume 128",
                f"Incomplete phone conversation in {name}")
        lines += int(first[1])
        visitor_retry(log, name, actor, 601)
        require(next(log, "") == f"Restored guest actor {actor} unchanged cards 100" and
                next(log, "") == f"Verified actor {actor} visitor reply {reply} across three six-file saves",
                f"Missing saved phone decision in {name}")
    require(next(log, None) is None, f"Extra phone event in {name}")
    if revise:
        return {"phone_visits": 3, "phone_corrections": 1, "phone_empty": 2, "phone_reloads": 3, "phone_lines": lines}
    return {"phone_visits": 2, "phone_shared": 1, "phone_withheld": 1, "phone_reloads": 2, "phone_lines": lines}


def visitor_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-visitors" for a in actors}, f"Unknown visitor actor in {name}")
    actor = actors.index(name.split("-")[1])
    log = iter(line for line in output.splitlines() if line.startswith(
        ("Question actor ", "Question slot actor ", "Timed introduction ", "First visitor ",
         "Name conflict ", "Visitor retry ", "Restored guest ", "Verified actor ",
         "Visitor list ", "Sparse visitor list ", "Second visit ", "Guest question ",
         "Loaded visitor question ", "Guest report ", "Follow-up visit ", "Frequent guest ",
         "Guest template ", "Guest reply ", "Guest comparison ", "Guest confirm ")))
    for visit, count in enumerate((4, 1)):
        if visit:
            wait = re.fullmatch(rf"Timed introduction actor {actor} ticks (\d+) actions ([1-9]\d*) "
                                r"idle (\d+) banners closed", next(log, ""))
            require(wait and 3600 < int(wait[1]) < 6000 and int(wait[2])+1 == int(wait[3]),
                    f"Missing invitation before the visitor in {name}")
        require(re.fullmatch(rf"Question actor {actor} stage 0 visit {visit} choices {count} "
                             r"lines [1-9]\d* ASC [1-9]\d*", next(log, "")),
                f"Missing birthday setup step {visit} in {name}")
    require(next(log, "") == f"Question slot actor {actor} stage 0 prepared 1 fields 140 unchanged cards 100",
            f"Missing initial question in {name}")
    lines = mentions = waiting = 0
    for reply, count in (("already", 7), ("date", 10), ("private", 7)):
        first = re.fullmatch(rf"First visitor actor {actor} reply {reply} choices {count} lines ([1-9]\d*) "
                             r"mentions ([1-9]\d*) updates 1 resumed (\d+) contacts 1 ASC [1-9]\d*", next(log, ""))
        require(first and 3600 < int(first[3]) < 6000, f"Missing completed {reply} answer in {name}")
        require(next(log, "") == f"Guest confirm actor {actor} reply {reply} delay 1 count 1 volume 128",
                f"Missing or repeated visitor confirmation for {reply} in {name}")
        lines += int(first[1])
        mentions += int(first[2])
        waiting += int(first[3])
        visitor_retry(log, name, actor, 601)
        require(next(log, "") == f"Restored guest actor {actor} unchanged cards 100" and
                next(log, "") == f"Verified actor {actor} visitor reply {reply} across two six-file saves",
                f"Missing restored {reply} answer in {name}")
        if reply == "date":
            require(next(log, "") == f"Sparse visitor list actor {actor} chose 699 cancelled -1 browsed 601",
                    f"Missing sorted row, cancellation or browse result in {name}")
            cancel = re.fullmatch(rf"Visitor list actor {actor} row 601 tabs 2 opened ([1-9]\d*) feedback (\d+) "
                                  r"resumed (\d+) player (\d+) unchanged cards 100 ASC [1-9]\d*", next(log, ""))
            require(cancel and int(cancel[1]) < int(cancel[2]) and
                    int(cancel[2])+60 < int(cancel[3]) < int(cancel[4]) < 3600 and
                    next(log, "") == f"Verified actor {actor} cancelled a visit from the date save",
                    f"Invalid visitor list cancellation in {name}")
            second = re.fullmatch(rf"Second visit actor {actor} row 601 count 2 choices 7 lines ([1-9]\d*) "
                                  r"mentions ([1-9]\d*) replies 1 updates 1 resumed (\d+) cards 100 ASC [1-9]\d*",
                                  next(log, ""))
            require(second and int(second[1]) >= 15 and int(second[2]) <= int(second[1]) and
                    3600 < int(second[3]) < 10000 and
                    next(log, "") == f"Verified actor {actor} met the same guest twice from the date save",
                    f"Missing second visit to the selected card in {name}")
    flag, category = (8, 16384) if actor == 0 else (32, 32768) if actor == 4 else (16, 8192)
    require(next(log, "") == f"Guest question actor {actor} row 601 mask {flag} category {category} prepared 0 recorded 1",
            f"Missing automatic guest question in {name}")
    free = re.fullmatch(rf"First visitor actor {actor} reply automatic choices 7 lines ([1-9]\d*) "
                        r"mentions ([1-9]\d*) updates 1 resumed (\d+) contacts 1 ASC [1-9]\d*", next(log, ""))
    require(free and 0 < int(free[2]) <= int(free[1]) and 3600 < int(free[3]) < 6000 and
            next(log, "") == f"Guest confirm actor {actor} reply automatic delay 1 count 1 volume 128" and
            next(log, "") == f"Verified actor {actor} asked a guest without a pending question",
            f"Missing completed automatic guest question in {name}")
    require(next(log, "") == f"Loaded visitor question actor {actor} row 601 mask {flag} category {category} prepared 0 recorded 1",
            f"Missing restored guest question in {name}")
    require(next(log, "") == f"Guest report actor {actor} row 601 flags 3364 to 292 messages 17 "
            "answers 4 cleared 7 contacts 2 save 1" and
            next(log, "") == f"Verified actor {actor} discussed a visitor and returned to the room",
            f"Missing guest report, second contact or save in {name}")
    repeat_lines = repeat_wait = 0
    for visit in (2, 3, 4):
        summary = re.fullmatch(rf"Follow-up visit actor {actor} row 601 count {visit} choices 7 lines ([1-9]\d*) "
                               r"mentions ([1-9]\d*) replies 1 updates 1 resumed (\d+) cards 100 ASC [1-9]\d*",
                               next(log, ""))
        require(summary and int(summary[1]) >= 15 and int(summary[2]) <= int(summary[1]) and
                3600 < int(summary[3]) < 10000, f"Invalid follow-up visit {visit} in {name}")
        repeat_lines += int(summary[1])
        repeat_wait += int(summary[3])
    frequent = 524288 if actor < 3 else 65536
    report_lines = (11, 11, 10, 12, 11)[actor]
    require(next(log, "") == f"Frequent guest actor {actor} row 601 visits 4 category {frequent} "
            f"lines {report_lines} replies 3 saved 1 other rows 19" and
            next(log, "") == f"Verified actor {actor} saved an answer after four visits",
            f"Missing follow-up question or saved answer in {name}")
    composed, delivered = (17, 21) if actor == 0 else (18, 22)
    require(next(log, "") == f"Guest template actor {actor} row 601 visit 2 choices 10 lines {composed} "
            "editors 1 questions 1 delivered 0 pending 1 other rows 19 saved 1" and
            next(log, "") == f"Guest reply actor {actor} row 601 visit 2 lines 11 answers 3 confirmed 1 "
            "other rows 19 saved 1" and
            next(log, "") == f"Guest template actor {actor} row 601 visit 3 choices 7 lines {delivered} "
            "editors 0 questions 1 delivered 1 pending 0 other rows 19 saved 1" and
            next(log, "") == f"Verified actor {actor} delivered the answer across three saves",
            f"Missing template question, owner reply or guest delivery in {name}")
    require(next(log, "") == f"Guest comparison retry actor {actor} row 601 labels 2 back {int(actor!=4)} "
            f"timeout {int(actor==4)} contacts 0 saves 0", f"Missing comparison recovery in {name}")
    draft, delivery = composed+1, delivered+1
    require(next(log, "") == f"Guest comparison actor {actor} row 601 visit 3 choices 11 lines {draft} "
            "editors 2 selected 0 shown 1 pending 1 other rows 19 saved 1",
            f"Missing two-subject question in {name}")
    for choice in (1, 2):
        require(next(log, "") == f"Guest comparison reply actor {actor} row 601 visit 3 selected {choice} "
                "lines 11 answers 3 confirmed 1 other rows 19 saved 1" and
                next(log, "") == f"Guest comparison actor {actor} row 601 visit 4 choices 8 lines {delivery} "
                f"editors 0 selected {choice} shown 3 pending 0 other rows 19 saved 1",
                f"Guest did not receive comparison answer {choice} in {name}")
    require(next(log, "") == f"Verified actor {actor} delivered both comparison answers independently",
            f"Missing independent guest comparison saves in {name}")
    require(next(log, None) is None, f"Unexpected extra visitor event in {name}")
    return {"registrations": 4, "birthday_dates": 1, "other_replies": 2, "visitor_choices": 31,
            "visitor_confirms": 4, "visitor_delay": 1, "visitor_gain": 128,
            "visitor_lines": lines+int(free[1]), "name_mentions": mentions+int(free[2]),
            "resumed_ticks": waiting+int(free[3]), "automatic_questions": 1, "guest_question_mask": flag,
            "counted_contacts": 15, "name_retries": 3, "unchanged_cards_after_retry": 300,
            "guest_reports": 1, "report_lines": 17, "report_answers": 4, "report_contacts": 2,
            "follow_visits": 3, "follow_lines": repeat_lines, "follow_choices": 21, "follow_wait": repeat_wait,
            "fourth_category": frequent, "fourth_lines": report_lines, "fourth_answers": 3,
            "template_visits": 2, "template_choices": 20, "template_lines": composed+11+delivered,
            "template_replies": 1, "template_deliveries": 1, "template_neighbors": 57,
            "comparison_back": int(actor!=4), "comparison_timeout": int(actor==4),
            "comparison_inputs": 2, "comparison_choices": 33, "comparison_replies": 2,
            "comparison_deliveries": 2, "comparison_lines": draft+2*(11+delivery),
            "comparison_neighbors": 95, "system_saves": 23, "retry_restarts": 3, "list_cancellations": 1, "list_restarts": 2,
            "second_visits": 1, "second_choices": 7, "second_lines": int(second[1]),
            "second_mentions": int(second[2]), "second_wait_ticks": int(second[3]), "cards_checked_after_visit": 100,
            "sparse_selections": 1, "unchanged_cards_after_cancel": 100}


def question_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-first-questions" for a in actors}, f"Unknown question actor in {name}")
    actor = actors.index(name.split("-")[1])
    log = iter(line for line in output.splitlines() if line.startswith(
        ("Question actor ", "Question slot actor ", "Verified actor ", "Timed script ", "Timed introduction ",
         "Owner introduction ", "Name retry ", "Entered owner ", "Name conflict ", "Visitor retry ",
         "Visitor fixture ")) or
        re.match(r"^Actor \d+ prepared,", line))
    for boundary, ticks in enumerate((3679, 3754)):
        require(next(log, "") == f"Timed script ticks {ticks} draws 28 boundary {boundary} motions 17",
                f"Missing introduction deadline check in {name}")
    require(next(log, "") == f"Actor {actor} prepared, kept and withdrew the custom question",
            f"Missing custom question check in {name}")
    lines = 0
    for stage, choices in enumerate(((4, 1), (4, 2, 5), (4, 3, 2))):
        for visit, count in enumerate(choices):
            if stage==0 and visit==1:
                timed = re.fullmatch(rf"Timed introduction actor {actor} ticks (\d+) actions ([1-9]\d*) "
                                     r"idle (\d+) banners closed", next(log, ""))
                require(timed and 3630 < int(timed[1]) < 6000 and int(timed[3]) == int(timed[2])+1,
                        f"Invalid introduction timeout in {name}")
            if stage==2 and visit==1:
                retry = re.fullmatch(rf"Name retry actor {actor} editor (\d+) reopened (\d+) retry (\d+)",
                                     next(log, ""))
                require(retry and int(retry[1])+60 < int(retry[2]) < int(retry[3]) < 6000,
                        f"Invalid empty name retry in {name}")
            typed_owner = stage == 2 and visit == 2
            if typed_owner:
                entered = re.fullmatch(rf"Entered owner actor {actor} editor (\d+) characters 3", next(log, ""))
                require(entered, f"Missing owner name entry in {name}")
            if (stage and visit == 1) or typed_owner:
                owner = re.fullmatch(rf"Owner introduction actor {actor} early ([1-9]\d*) prompt ([1-9]\d*) "
                                     r"reply ([1-9]\d*) mentions 2 banners closed", next(log, ""))
                require(owner and int(owner[1])+1 < int(owner[2]) < int(owner[3]) <= int(owner[2])+600,
                        f"Invalid response during the introduction in {name}")
                if typed_owner:
                    require(int(owner[3]) < int(entered[1]) < 6000, f"Name entry out of order in {name}")
                elif stage == 2:
                    require(int(owner[3]) < int(retry[1]), f"Retry without choosing the editor in {name}")
            step = re.fullmatch(rf"Question actor {actor} stage {stage} visit {visit} choices {count} "
                                r"lines ([1-9]\d*) ASC [1-9]\d*", next(log, ""))
            require(step, f"Missing question visit {visit} in stage {stage} of {name}")
            lines += int(step[1])
        require(next(log, "") == f"Question slot actor {actor} stage {stage} prepared {int(stage == 0)} fields 140 unchanged cards 100",
                f"Wrong question table after stage {stage} of {name}")
    require(next(log, "") == f"Verified actor {actor} birthday question across three saves and two restarts",
            f"Missing question result in {name}")
    messages = visitor_retry(log, name, actor, 699)
    require(next(log, "") == f"Visitor fixture actor {actor} unchanged cards 100"
            and next(log, None) is None, f"Missing or repeated duplicate name result in {name}")
    return {"custom_questions": 1, "room_visits": 8, "answers": 25, "messages": lines,
            "owner_replies": 3, "entered_owner_names": 1, "blank_names": 1, "retry_delay": int(retry[2])-int(retry[1]),
            "card_checks": 300, "duplicate_fixture_card_checks": 100, "conflict_messages": messages,
            "wait_ticks": int(timed[1]), "idle_actions": int(timed[2]), "scripted_motions": 17,
            "saved_fields": 420, "system_saves": 3, "cold_restarts": 2}


def activity_routes(entries, lines, actor):
    """Check each background path in source order before packing the trace."""
    from collections import Counter

    batches = [s for s in lines if s.startswith("Activity routes ")]
    require(len(batches) == 20, "Missing conversation approaches")
    routes = [""] * len(entries)
    for scene, batch in enumerate(batches):
        group = [(i, s) for i, (n, _, s) in enumerate(entries) if n == scene]
        tokens = batch.split()
        require(tokens[:3] == ["Activity", "routes", str(scene)] and len(tokens) == len(group)+3,
                "Incorrect conversation approach scene")
        totals = Counter()
        for token, (index, setup) in zip(tokens[3:], group, strict=True):
            i, *pieces = token.split(".")
            require(i == str(index) and len(pieces) == 1 + (setup > 306) and
                    all(len(s) == (3 if scene else 1) and set(s) <= set("TWD") for s in pieces),
                    "Missing a background or walking setup")
            routes[index] = "".join(pieces)
            totals.update(pieces[0])
        expected = (f"Approach actor {actor} scene {scene} rows {len(group)} inside {totals['T']} "
                    f"direct {totals['W']} detour {totals['D']}")
        require(expected in lines, "Conversation path totals disagree")
    return routes


def dialogue_lines(lines):
    return [tuple(map(int, line.split()[2:])) for line in lines if line.startswith("Walk dialogue ")]


def speech_lines(lines):
    pairs = []
    for line in lines:
        if line.startswith("Walk speech "):
            scene, mode, *values = line.split()[2:]
            pairs.append((int(scene), mode, *map(int, values)))
    return pairs


def replay_lines(lines):
    pairs = []
    for line in lines:
        if line.startswith("Walk replay "):
            scene, mode, *values = line.split()[2:]
            pairs.append((int(scene), mode, *map(int, values)))
    return pairs


def side_lines(lines):
    pairs = []
    for line in lines:
        if line.startswith("Walk sides "):
            scene, mode, *values = line.split()[2:]
            pairs.append((int(scene), mode, *map(int, values)))
    return pairs


def pose_lines(lines):
    pairs, sequences = [], []
    for line in lines:
        if line.startswith("Near pose "):
            scene, mode, *values = line.split()[2:]
            pairs.append((int(scene), mode, *map(int, values)))
        if line.startswith("Walk sequence "):
            sequences.append(tuple(map(int, line.split()[2:])))
    return pairs, sequences


def greeting_lines(lines):
    result = []
    for line in lines:
        if line.startswith("Walk greeting "):
            scene, mode, *values = line.split()[2:]
            result.append((int(scene), mode, *map(int, values)))
    return result


def activity_framing_lines(lines):
    moves, extents = [], []
    for line in lines:
        if line.startswith("Activity framing "):
            moves.append(tuple(map(int, line.split()[2:])))
        elif line.startswith("Walk extent "):
            scene, command, mode, *bounds = line.split()[2:]
            extents.append((int(scene), int(command), mode, *map(int, bounds)))
    return moves, extents


def activity_camera_lines(lines):
    return [tuple(map(int, line.split()[2:])) for line in lines if line.startswith("Activity camera ")]


def activity_mood_lines(entries, routes, lines):
    """Match the approach after the actual preparation for this row."""
    groups = [[] for _ in entries]
    for line in lines:
        if not line.startswith("Activity moods "):
            continue
        _, _, index, command, status, *outcomes = line.split()
        require(index.isdecimal() and len(index) <= 4 and int(index) < len(entries) and outcomes, "Missing activity mood trial")
        i = int(index)
        scene, expected, setup = entries[i]
        require(not groups[i] and str(i) == index and command == str(expected) and
                status == ("S" if setup == -1 else "L"), "Duplicate mood row or incorrect activity source")
        # For a walking setup the old trace has both an idle and a prepared
        # path. The mood walk starts from the prepared position.
        path = routes[i][-(3 if scene else 1):]
        for outcome in outcomes:
            mood, ready, steps = outcome.split(".")
            observed = re.findall(r"([TWD])([0-9]+)", steps)
            require("".join(k+n for k, n in observed) == steps and
                    "".join(k for k, _ in observed) == path, "Mood approach differs from the checked route")
            # All three models of a destination agreed on elapsed ticks.
            # Do not silently drop differences if that ever changes.
            require(len({n for _, n in observed}) == 1, "Different arrival times across backgrounds")
            require(re.fullmatch(r"0|[1-9][0-9]{0,3}", observed[0][1]), "Malformed arrival time")
            arrival = int(observed[0][1])
            require(all(0 <= arrival <= 256 if k == "T" else 1 <= arrival <= 2500 for k in path),
                    "Outside mood approach deadline")
            require(len(mood) == 1 and mood in "012345" and re.fullmatch(r"[1-9][0-9]{0,3}", ready),
                    "Malformed activity timing")
            groups[i].append([int(mood), int(ready), arrival])
    return groups


def activity_details(name, output, summary):
    """Match the actor walk to each row in the original activity table."""
    entries = []
    filters = []
    receipts = []
    actor = ACTORS.index(name.split("-")[1].capitalize())
    lines = output.splitlines()
    for line in lines:
        if line.startswith("Activity links "):
            parts = line.split()
            require(len(entries) < summary["selected_rows"] and parts[2:3] == [str(len(entries))] and
                    len(parts) == 3 + min(32, summary["selected_rows"] - len(entries)),
                    "Missing or out-of-order activity links")
            for item in parts[3:]:
                require(re.fullmatch(r"(?:[0-9]|1[0-9])\.[1-9][0-9]{0,3}", item),
                        "Malformed activity link")
                scene, command = map(int, item.split("."))
                entries.append((scene, command, 0))
        elif line.startswith("Activity filters "):
            parts = line.split()
            require(parts[2:3] == [str(len(filters))] and len(parts) == 9 and
                    all(re.fullmatch(r"0|[1-9][0-9]*", v) for v in parts[3:]), "Malformed scene filters")
            filters.append(list(map(int, parts[3:])))
        elif line.startswith(("Activity setup ", "Activity separate ")):
            receipts.append(line)
    require(len(entries) == summary["selected_rows"] and len(filters) == 20,
            "Incomplete activity grid or scene filters")
    # The predecessor ID, required value and final coordinates come from the ASC and the point table.
    walks = {842: (102, -300, 100), 871: (116, 1800, 300), 872: (117, 2500, 500),
             900: (121, 800, 1400), 901: (122, -800, 1100)}
    previous = (-1, -1)
    for line in receipts:
        parts = line.split()
        require(len(parts) in (6, 8, 10) and parts[2].isdecimal(), "Missing activity setup")
        i = int(parts[2])
        require(0 <= i < len(entries), "Unknown activity row")
        scene, command, _ = entries[i]
        require((scene, i) > previous, "Duplicate or reordered activity setup")
        previous = scene, i
        if parts[1] == "separate":
            setup = -1
            expected = f"Activity separate {i} {scene} 62 {command}"
        else:
            require(parts[4].isdecimal(), "Invalid setup command")
            setup = int(parts[4])
            expected = f"Activity setup {i} {scene} 306 0 3 {command}"
            if setup != 306:
                require(setup in walks, "Unknown walking control")
                need, x, y = walks[setup]
                expected = f"Activity setup {i} {scene} {setup} {need} 1 {command} {x} {y}"
        require(line == expected, "Activity setup differs from its source row")
        entries[i] = scene, command, setup
    for scene, values in enumerate(filters):
        keys, inputs, available, hits, longest, changes = values
        require(inputs == keys * 576 and 0 < available <= inputs and
                0 < longest <= hits and changes <= inputs, "Invalid activity filter counts")
        grouped = [x for x in entries if x[0] == scene]
        reached = sum(x[2] == 0 for x in grouped)
        seats = sum(x[2] == 306 for x in grouped)
        expected = (f"Activities actor {actor} scene {scene} rows {len(grouped)} "
                    f"commands {len({x[1] for x in grouped})} linked {reached} seated {seats} "
                    f"isolated {len(grouped)-reached-seats}")
        require(expected in lines, "Activity scene counts differ")
    routes = activity_routes(entries, lines, actor)
    record = dict(summary, **pack_activities(entries, filters), **pack_approaches(routes),
                  walking_setups=sum(x[2] in walks for x in entries),
                  separate_rows=sum(x[2] == -1 for x in entries),
                  filter_combinations=sum(x[1] for x in filters), nonempty_lists=sum(x[2] for x in filters))
    trials = activity_mood_lines(entries, routes, lines)
    record.update(pack_activity_moods(trials))
    record.update(activity_mood_summary(entries, trials))
    samples = activity_camera_lines(lines)
    record.update(pack_activity_cameras(samples))
    record.update(activity_camera_summary(entries, trials, samples))
    record.update(pack_activity_framing(samples, *activity_framing_lines(lines)))
    record.update(pack_greetings(record, greeting_lines(lines)))
    poses, sequences = pose_lines(lines)
    record.update(pack_pose_checks(samples, poses, sequences))
    motion = [dict(zip(SEQUENCE_FIELDS, row[1:], strict=True)) for row in sequences]
    record.update(pack_walk_sides(motion, side_lines(lines)))
    record.update(pack_side_replays(record, replay_lines(lines)))
    record.update(pack_walk_speech(motion, speech_lines(lines)))
    record.update(pack_dialogue(motion, dialogue_lines(lines)))
    activity_tables({name: {"state": "passed", "observations": record}})
    return record


def activity_measurements(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-scene-jobs" for a in actors}, f"Unknown activity case {name}")
    actor = actors.index(name.split("-")[1])
    total, commands, pairs = ((1523, 680, 1240), (1412, 687, 1135), (1472, 679, 1199),
                              (1481, 679, 1200), (1430, 695, 1153))[actor]
    lines = [line for line in output.splitlines() if line.startswith(
        ("Activities actor ", "Approach actor ", "Activity table actor "))]
    require(len(lines) == 41, f"Missing or repeated activity scene in {name}")
    turns = straight = detours = 0
    expected_detours = {1: 9, 2: 9, 3: 33 if actor == 3 else 30, 7: 18,
                        9: 66 if actor in (3, 4) else 63, 13: 45, 18: 9}
    linked = seated = isolated = played = 0
    for scene, line in enumerate(lines[:-1:2]):
        match = re.fullmatch(rf"Activities actor {actor} scene {scene} rows (\d+) commands (\d+) "
                             r"linked (\d+) seated (\d+) isolated (\d+)", line)
        require(match, f"Expected scene {scene} in {name}")
        rows, count, from_state, sitting, direct = map(int, match.groups())
        # The idle traversal excludes the seated and prior-dependent rows.
        # activity_details checks their separate actor setups.
        extra = 2 if actor in (1, 4) and scene == 15 else 0
        require(0 < count <= rows and from_state > 0 and rows == from_state + sitting + direct
                and sitting == int(scene != 0) and direct == {7: 4, 13: 1, 14: 14}.get(scene, extra),
                f"Wrong activity state coverage for scene {scene} in {name}")
        approach = re.fullmatch(rf"Approach actor {actor} scene {scene} rows {rows} inside (\d+) "
                                r"direct (\d+) detour (\d+)", lines[2 * scene + 1])
        require(approach, f"Missing approach after activities in scene {scene} in {name}")
        inside, walking, blocked = map(int, approach.groups())
        require(inside + walking + blocked == rows * (3 if scene else 1)
                and blocked == expected_detours.get(scene, 0), f"Wrong route coverage in scene {scene} in {name}")
        turns += inside
        straight += walking
        detours += blocked
        linked += from_state
        seated += sitting
        isolated += direct
        played += count
    require(linked + seated + isolated == total and played == pairs and
            lines[-1] == f"Activity table actor {actor} selected {total} started {total} ready {total} "
                         f"replayed {total} pairs {pairs} distinct {commands}", f"Unfinished activity table in {name}")
    require((turns, straight) == ACTIVITY_APPROACHES[ACTORS[actor]], f"Wrong approach totals in {name}")
    # Each digest binds the classes to the ordered rows, including duplicate commands.
    digest = (
        "bb49f7ea4379cf98f2f3b148088a7be2f0cccdefc302455f6cb55b558b78ed32",
        "c46bc4d8c3ed4116e924a19390c5d91df0c1fd0be522c4febd1e1ee2f1aadea3",
        "ec22c3b140d44069a14eab0902bcf0e2fb5d3a3db9f20c946dad9ea486768c2f",
        "47b62a2665b01187d651fd56d6a178ea95e6fb7ed1fea7e2b4393aab81f78a0b",
        "6a69a18f6414c83ca24315bc93d65292f39cdea5b151230f251a31b1aaab6f99",
    )[actor]
    # Other scenes can add commands to the shared bank. Compare the exact
    # per-actor count to the source and execution grids in actor_command_summary.
    proof = [line for line in output.splitlines() if line.startswith("Activity proof ")]
    matched = len(proof) == 1 and re.fullmatch(
        rf"Activity proof actor {actor} scripts {ASC_ENTRIES} packed ([1-9][0-9]{{0,3}}) rows {total} "
        rf"linked {linked} posture {seated} prior {isolated} classes {digest}", proof[0])
    require(matched and commands <= int(matched[1]) <= ASC_ENTRIES and output.find(proof[0]) > output.find(lines[-1]),
            f"Missing activity path evidence in {name}")
    packed = int(matched[1])
    return {"scenes": 20, "selected_rows": total, "actor_ready": total, "repeat_starts": total,
            "original_commands": ASC_ENTRIES, "matched_commands": packed, "classified_rows": total,
            "in_range_turns": turns, "direct_paths": straight, "detours": detours,
            "commands": commands, "scene_commands": pairs, "linked_rows": linked,
            "seated_setups": seated, "isolated_commands_by_row": isolated}


def solar_measurements(output):
    observed = [line for line in output.splitlines() if line.startswith("Solar ")]
    expected = ["Solar clock changeovers 12 minutes 10080"]
    resources = set()
    fixed = 0
    for scene in range(1, 20):
        for period in (5, 0, 1, 2, 3, 4):
            resource = 30 + 3 * scene + (0, 1, 1, 2, 0, 0)[period]
            resources.add(resource)
            tracks = 0 if resource in (39, 51, 52, 53, 54) else 7
            expected.append(f"Solar scene {scene} period {period} resource {resource} tracks {tracks} samples 14")
            if not tracks:
                fixed += 14
    expected.append("Solar frames 1596 scenes 19 periods 6 rows 7 edges 2")
    require(observed == expected, "Incomplete or inconsistent destination lighting checks")
    return {"month_changes": 12, "clock_minutes": 10080, "scenes": 19, "resources": len(resources),
            "periods": 6, "solar_rows": 7, "frames": 1596, "frames_without_light_track": fixed}


def read_first_moves(name, output):
    if name not in FIRST_MOVES:
        return {}
    rows = [line for line in output.splitlines() if line.startswith("First move ")]
    order = FIRST_MOVES[name][2]
    require(len(rows) == len(order), f"Missing or duplicate first-move rows in {name}")
    counts = {}
    for (screen, case), line in zip(order, rows, strict=True):
        match = re.fullmatch(rf"First move {screen} {case} ([1-9a]{{37}})", line)
        require(match, f"Malformed first-move record for {screen} {case}")
        ticks = tuple(int(digit, 16) for digit in match[1])
        require(ticks == first_move_ticks(screen, case), f"Button repeat changed for {screen} {case}")
        counts.update(pack_moves(screen, case, ticks))
    return counts


def read_controller_input(output):
    """Keep only the fixed software measurements. Never export attached device counts."""
    rows = [line for line in output.splitlines()
            if line.startswith(("Input ", "Keyboard ", "Controller poll ", "Windows XInput API "))]
    counts = {}

    def read(pattern, *fields):
        match = rows and re.fullmatch(pattern, rows[0], re.ASCII)
        require(match, f"Missing or unexpected controller row for {fields[0]}")
        values = match.groups()
        require(all(v == str(int(v)) for v in values), "Noncanonical controller counter")
        counts.update(zip(fields, map(int, values), strict=True))
        rows.pop(0)

    read(r"Input poll calls (\d+) masks (\d+) disabled (\d+) initial (\d+) retained (\d+)",
         "poll_calls", "source_masks", "disabled", "initial", "retained")
    for bit in range(12):
        read(rf"Input button {bit} host (\d+) raw (\d+) delivered (\d+) aliases (\d+)",
             f"host_{bit}", f"raw_{bit}", f"delivered_{bit}", f"aliases_{bit}")
    read(r"Input masks (\d+) chords (\d+) aliases (\d+)", "windows_masks", "chords", "aliases")
    read(r"Input axes (\d+) bins (\d+) (\d+) (\d+) (\d+) (\d+) equal (\d+)",
         "axis_pairs", "bins", "x_first", "x_last", "y_first", "y_last", "equal_axes")
    for i, mode in enumerate(("reset", "missing")):
        read(rf"Input reconnect {i} held (\d+) neutral (\d+) rearmed (\d+)",
             f"{mode}_held", f"{mode}_neutral", f"{mode}_rearmed")
    require(rows and
            re.fullmatch(r"Windows XInput API sampled once per index, attached devices [0-4]/4\. "
                         r"No device input was injected\.", rows[0]), "Unexpected Windows controller sample")
    rows.pop(0)
    read(r"Keyboard orders (\d+) taps (\d+) reset variants (\d+)", "key_orders", "key_taps", "key_reset_variants")
    for bit in range(12):
        read(rf"Keyboard button {bit} key (\d+) raw (\d+) delivered (\d+) chords (\d+)",
             f"key_{bit}", f"key_raw_{bit}", f"key_game_{bit}", f"key_chords_{bit}")
    read(r"Keyboard keys (\d+) bindings (\d+) chords (\d+)", "virtual_keys", "key_bindings", "key_chords")
    require(rows == ["Controller poll passed: 65536 Windows and 65536 source button combinations, "
                     "retention and reconnect."] and counts == controller_counts(),
            "Controller, keyboard, axis or reconnection checks are incomplete")
    return counts


def read_menu_dispatch(output):
    layout = list(menu_slots())
    rows, routes = [], []
    for line in output.splitlines():
        if line.startswith("Room menu buttons "):
            require(re.fullmatch(r"Room menu buttons(?: (?:0|[1-9][0-9]*)){14}", line),
                    "Malformed menu button route")
            flags, start, *pairs = map(int, line.split()[3:])
            require(pairs[::2] == [0x10, 0x40, 0x80, 0x20, 0x4000, 0x2000],
                    "Expected separate Up, Down, Left, Right, Cross and Circle presses")
            routes.append((flags, start, tuple(pairs[1::2])))
        elif line.startswith("Room menu "):
            rows.append(line)
    require(routes == list(menu_button_routes(layout)), "Missing, reordered or incorrect room menu button route")
    counts = dict(contexts=0, selections=0, full=0, restricted=0)
    counts.update(menu_button_counts(routes))
    codes = [0] * 17
    for flags in range(16):
        require(rows and rows[0] == f"Room menu repeats {flags} {menu_repeat_count(flags)}",
                f"Missing menu opening or repeat checks for context {flags}")
        counts[f"repeats_{flags}"] = int(rows.pop(0).split()[-1])
        counts["contexts"] += 1
        for slot in layout:
            if slot["flags"] != flags or slot["skip"]:
                continue
            line = "Room menu pick {flags} {row} {column} {result} {owner} {step}".format(**slot)
            require(rows and rows[0] == line, f"Missing or incorrect menu selection, expected {line}")
            _, _, _, ctx, row, column, result, owner, steps = rows.pop(0).split()
            counts[f"pick_{ctx}_{row}_{column}_{result}_{owner}"] = int(steps)
            codes[int(result)] += 1
            counts["selections"] += 1
            counts["restricted" if flags & 8 else "full"] += 1
    counts["results"] = sum(n > 0 for n in codes)
    require(rows == ["Room menu contexts 16 selections 172 results 16",
                     "Room menu dispatch " + " ".join(map(str, codes))] and counts == menu_counts(),
            "Incomplete menu selection or dispatch matrix")
    return counts


def read_new_year_contacts(actor, output):
    intro, *contacts = NEW_YEAR_CONTACTS[actor]
    expected = [f"January intro {actor} invited 1 closed 1 frame {intro}"]
    for i, (_, topic, line, sites, replies, activity, frame) in enumerate(contacts, 1):
        expected.append(f"January contact {actor} serial {i} topic {topic} line {line} shown {sites} "
                        f"replies {replies} next {activity} frame {frame}")
    require([s for s in output.splitlines() if s.startswith("January ")] == expected,
            "Missing birthday, holiday or return to an activity")
    return new_year_counters(actor)


def calendar_descriptors(output):
    rows = [line for line in output.splitlines() if line.startswith("Calendar diary ")]
    counts = (124, 125, 125, 127, 124)
    expected = [f"Calendar diary actor {actor}, descriptors {count}, priority, timer and leap day verified"
                for actor, count in enumerate(counts)]
    expected.append("Calendar diary 5 actors, 625 descriptors, dates 35, meetings 170, months 30, "
                    "ordinary 390, preferred 419, dropped 148, words 378, fallback 189, unprinted lookups 6")
    require(rows == expected, "Missing actor, calendar category or dictionary branch")
    return {"actors": len(counts), "descriptors": sum(counts), "dates": 35, "meetings": 170,
            "months": 30, "ordinary": 390, "preferred": 419, "dropped": 148,
            "words": 378, "fallback": 189, "unprinted": 6}


def evening_diary(name, output):
    actors = ("toro", "robo", "usagi", "inu", "kaeru")
    require(name in {f"game-{a}-diary-evening" for a in actors}, "Unknown diary route")
    actor = actors.index(name.split("-")[1])
    rows = iter(line for line in output.splitlines() if line.startswith(
        ("Selection ", "Rejected ", "Contact ", "After contact ", "After save day ", "Timed diary ",
         "Evening diary ", "Diary transfer ")) or re.match(r"^Actor \d+ day ", line))

    def take(expression):
        match = re.fullmatch(expression, next(rows, ""))
        require(match, f"Missing diary event in {name}, expected {expression}")
        return match.groups()

    initial = 2 if actor else 1
    take(rf"Actor {actor} day 1 contacts {initial} hour \d+ minute \d+")
    previous_frame = previous_activity = 0
    for n in range(1, 12):
        if (actor, n) in ((2, 6), (3, 3)):
            candidate = "4e74" if actor == 2 else "4d85"
            take(rf"Selection {n} site [0-9a-f]+ topic {candidate} row -1")
            take(rf"Rejected {n} topic {candidate}")
        if actor:
            chosen, = take(rf"Selection {n} site [0-9a-f]+ topic ([0-9a-f]+) row -?\d+")
        topic, editors, frame = take(
            rf"Contact {n} topic ([0-9a-f]+) last [0-9a-f]+ messages [1-9]\d* answers \d+ "
            r"editors (\d+) completed 1 frame (\d+)")
        activity, = take(rf"After contact {n} activity (\d+) command [1-9]\d*")
        require(int(frame) > previous_frame and int(activity) > previous_activity and
                (not actor or topic == chosen), "Diary contact did not finish in a new activity")
        if n == 11:
            require(editors == "1" and topic == ("8dba", "8e05", "8e05", "8da4", "8d2d")[actor],
                    "Missing lesson cancellation")
        previous_frame, previous_activity = int(frame), int(activity)
    take(rf"Timed diary actor {actor} day 2 contacts 10 elapsed 10 rows 2 staged 1")
    take(rf"After save day 2 contacts {initial + 10} diary 0 expected 0 resets 1")
    photo, length = take(rf"Evening diary actor {actor} row 1 descriptor (\d+) bytes (\d+) "
                         "pages 2 turns 2 resumed 1 writes 0")
    require(int(photo) == (51 if actor else 100) and int(length) == (129, 92, 81, 129, 112)[actor],
            "Unexpected calendar picture or message length")
    take(rf"Diary transfer actor {actor} day 2 files 6 unchanged 6")
    require(next(rows, None) is None, "Duplicate diary session")
    return {"contacts": 10, "lessons_cancelled": 1, "staged": 1, "pages": 2, "turns": 2,
            "resumed": 1, "system_saves": 1, "transferred": 6, "inspection_writes": 0}


def diary_measurements(output):
    # Descriptor counts, layout counts and the hashes of the original
    # 110 by 80 pixel samples in actor and descriptor order.
    expected = (
        (135, 72, 58, 5, "39747f019adaf392924ea12962824676862926b42fb3f6a2affdd46e36666834"),
        (136, 75, 56, 5, "2d6c5184d9b8f9c1c0c3f91eeb8284696d5af38f92b0bee0cb04551e504af167"),
        (136, 73, 58, 5, "d2f219ba0979ba3c98138a215f3e9ebe9543875457c5f5502b04d74f226dc36a"),
        (138, 70, 63, 5, "303458e1e9c699bcf60e5604c2bbf39fef542bf8f8195f0b4ba2a2348b6644a9"),
        (135, 73, 57, 5, "2a2e37336dc94993a73085758a65a36ff0d5c520bb41db7209a10ef8084d048f"),
    )
    lines = [line for line in output.splitlines() if line.startswith("Diary actor ")]
    require(len(lines) == len(expected), "Missing or duplicate diary actor")
    pictures = captions = 0
    for actor, (total, left, right, large, digest) in enumerate(expected):
        require(lines[actor] == (
            f"Diary actor {actor} rows 28 pages 3 pictures {total} layouts {left} {right} {large} "
            f"captions {large} pixels {total * 8800} sha {digest}"), "Incomplete diary page verification")
        pictures += total
        captions += large
    return {"actors": len(lines), "bank_rows": 28 * len(lines), "pictures": pictures,
            "captions": captions, "sampled_pixels": pictures * 8800}


def archive_measurements(output):
    rows = [line for line in output.splitlines() if line.startswith("Archive ")]
    # At home with a previous diary and mounted media, the full notebook
    # offers all four columns. Both diary commands share the notebook gate.
    notebook = [slot["result"] for slot in menu_slots()
                if slot["flags"] == 6 and slot["row"] == 3 and not slot["skip"]]
    require(len(notebook) == 4 and len(rows) == 4 and
            rows[0] == "Archive write menus 2 copies 3 slots 1 10 refused 1 accepted 1 unchanged 8 bytes 12392 event 9 saves 1" and
            rows[2] == ("Archive replacement actor 1 owner 0 retained 10 bytes 61960 slot 1 photo 12 writes 0"
                        f" archive {notebook[3]}/13 current {notebook[2]}/12 recorded 1 revealed 0") and
            rows[3] == "Archive installations 3 transferred 6 preserved 6",
            "Missing diary write, replacement or slot transfer")
    cold = re.fullmatch(r"Archive cold menus 2 slots 1 10 pages ([1-9][0-9]?) retained 2 copies 0 saves 0", rows[1])
    require(cold and int(cold[1]) in range(2, 57, 2), "Incomplete cold diary read")
    return {"archive_banks": 10, "copied_banks": 2, "unchanged_banks": 8, "overwrites": 1,
            "refused": 2, "saves": 1, "cold_pages": int(cold[1]), "transferred": 6,
            "retained_bytes": 61960, "previous_resident": 0, "new_resident": 1}


def audio_frame_measurements(output):
    expected = [
        "Audio title silence 356 title 393 confirm 512 cues 4 0 fade 27 guide 585 voice 621 pose 62",
        "Audio title gains 105 52 105 recovery 14 voice_ends 1 music_queues 5",
        "Audio stress channels 6 music 1 menu 4 character 1 paused 6 ended 5 loop_wraps 2 unavailable 1",
        "Audio delivery controlled_overlap ports 59 57 frames 50416 tail 1192 settings 5 muted 1 ended 5 reused 4 bgm 1",
        "Audio ending levels 5 ramps 4 muted 1 fade_lead 40 staff 5 frames 9416482 loops 0",
    ]
    contact = [line for line in output.splitlines() if line.startswith("Contact Circle ")]
    require(contact == ["Contact Circle serial 1 delay 1 confirms 1 gain 96 music_queues 9"],
            "Missing or duplicate confirmation, changed music or wrong admission frame")
    motion = [
        "Motion ASC 309 step 8 key 0/3/0 volume 70 queued 1",
        "Motion ASC 309 step 30 key 0/1/11 volume 80 queued 0",
        "Motion ASC 445 step 18 key 1/0/228 volume 3 queued 0",
        "Motion ASC 444 step 1 key 3/0/1 volume 255 queued 0",
        "Motion ASC 39 step 12 key 5/3/23 volume 50 queued 0",
        "Motion absent 4 audible 1 bgm_queues 1",
    ]
    rows = [line for line in output.splitlines() if line.startswith(("Audio ", "Motion "))]
    require(rows[7:] == motion, "Incomplete actor cue timing or unexpected voice for an absent sample")
    rows = rows[:7]
    require(len(rows) == 7 and rows[:2] + rows[-3:] == expected,
            "Missing or inconsistent music, effect or closing sequence")
    bank = re.fullmatch(r"Audio arrival banks (9|1[0-3]) 2 \1 starts 3 music_queues 9 editor_voices (\d+) "
                        r"room_voices (\d+) silent_keys (\d+)", rows[2])
    require(bank and int(bank[2]) > 0 and int(bank[3]) >= 30, "Missing room or profile audio")
    require(rows[3] == "Audio gift confirm_gain 96 menu_gain 70 cues "
            "12 10 4 6 6 4 11 10 4 6 4 11 10 4 6 6 6 4 11 10 6 4 11 10 6 4 11 5 12 first_activity 1",
            "Gift menu did not return to the first activity with the expected cues")
    return {"silent_frames": 356, "music_start": 393, "confirm": 512, "menu_effects": 2, "fade_ticks": 27,
            "guide_start": 585, "voice_start": 621, "pose_ticks": 62, "gain": 105, "duck_gain": 52,
            "gain_recovery": 14, "voice_ends": 1, "music_queues": 5, "stress_channels": 6,
            "stress_paused": 6, "stress_ends": 5, "stress_wraps": 2, "stress_unavailable": 1,
            "room_bank": int(bank[1]), "arrival_starts": 3, "arrival_queues": 9, "gift_cues": 29,
            "closing_levels": 5, "closing_ramps": 4, "closing_muted": 1, "fade_lead": 40,
            "staff_tracks": 5, "staff_frames": 9416482, "staff_loops": 0,
            "delivery_music_overlaps": 5, "delivery_frames": 50416, "delivery_tail": 1192,
            "contact_confirms": 1, "contact_delay": 1, "contact_gain": 96,
            "motion_cues": 5, "motion_silent": 4, "motion_voices": 1, "motion_bgm_queues": 1,
            "editor_voices": int(bank[2]), "room_voices": int(bank[3]), "silent_keys": int(bank[4])}


# Read once from the source motions and once through the native mesh.
MOTION_CUES = ("cue timeline 1860 past_end 4 sha256 "
               "4f4acef2fb3f3ff2b3df79addc561969b74803ad226b8cb8eccfdc5c35072009")


def effect_measurements(output):
    """Require one dry-note roster per bank and a complete null-queue run."""
    # Motion banks in loader order and SE_SYS. Each dry sample is checked
    # at five settings and ten event volumes. Menu notes add five renders.
    roster = [(57, 766444, 1), (44, 595224, 1), (48, 594524, 0),
              (47, 638344, 1), (51, 649012, 0), (36, 472740, 1)]
    notes = sum(row[0] for row in roster)
    absent = sum(row[2] for row in roster)
    frames = 50 * sum(row[1] for row in roster) + 5 * 231252
    expected = ["Null queue unavailable 3 refused 5 generations 5 paused 1 resumed 1",
                "Effect motion 4/5 banks 5 volume 80 ticks 2560 1920 1280 1600 1920",
                "Effect " + MOTION_CUES,
                "Effect DAK commands 1860 keys 204 dry_variants 552 absent 4 scaled 2760 stereo 25113340"]
    expected.extend(f"Effect bank {i} dry {count} samples {size} absent {skipped}"
                    for i, (count, size, skipped) in enumerate(roster))
    reference_frames = sum(row[1] for row in roster)
    expected.append(f"Effect reference banks 6 dry {notes} stereo {notes} frames {reference_frames} gain 93")
    expected.append("Effect motion 4/5 completed 5 frames 159880")
    expected.append("Effect catalogue extra 65 frames 881468 zero_gain 27 zero_frames 268884")
    expected.append("Effect CComCap sequence 1 second 3925 stops 70075 73162 frames 76249 ended 5 muted 1")
    expected.append("Effect CComCap sequence 3 second 0 stops 16660 33320 frames 33320 ended 5 muted 1")
    expected.append("Effect standalone D1 keys 14 requests 140 parallel 9 new_frames 0")
    # A click and five local result keys at five SE settings. Both seats
    # run each wheel, with 84 or 86 clicks followed by one result.
    spins = 5 * 2 * 5
    clicks = (84 + 86) * 5 * 5
    starts = clicks + spins
    expected.append(f"Effect roulette cells 30 spins {spins} clicks {clicks} started {starts} muted {starts//5}")
    expected.append(f"Effects banks 6 notes {notes} absent {absent} scaled {notes*50} menu 75 "
                    f"stereo {frames} concurrent 4 ended 4 reused 1")
    found = [line for line in output.splitlines()
             if line.startswith(("Null queue ", "Effect ", "Effects banks "))]
    require(found == expected, "Missing or inconsistent effect PCM checks")
    return {"banks": 6, "notes": notes, "absent_keys": absent, "se_settings": 5, "menu_clips": 75,
            "reference_banks": 6, "reference_clips": notes, "reference_frames": reference_frames,
            "reference_gain": 93,
            "dak_commands": 1860, "dak_keys": 204, "dak_dry_variants": 552, "dak_scaled_clips": 2760,
            "dak_past_end": 4, "dak_stereo_frames": 25113340, "catalogue_extra": 65, "catalogue_extra_frames": 881468,
            "motion_45_completions": 5, "motion_45_frames": 159880,
            "zero_gain_notes": 27, "zero_gain_frames": 268884,
            "stop_keys": 14, "stop_calls": 140, "parallel_voices": 9, "stop_frames": 0,
            "roulette_cells": 30, "roulette_spins": spins, "roulette_clicks": clicks,
            "roulette_starts": starts, "roulette_muted": starts//5,
            "cap_sequences": 2, "cap_ports": 4, "cap_completed": 10, "cap_muted": 2,
            "cap_timed_frames": 76249, "cap_final_wait_frames": 3087, "cap_simultaneous_frames": 33320,
            "scaled_clips": 50*notes, "stereo_frames": frames, "overlapping_voices": 4,
            "completed_voices": 4, "reused_voices": 1, "unavailable_devices": 3,
            "refused_opens": 5, "queue_generations": 5, "pause_resumes": 1}


def shadow_measurements(output):
    require([line for line in output.splitlines() if line.startswith("Background frames=")] ==
            ["Background frames=18 pages=2 bytes=2097152"], "Missing full-page background comparison")
    rows = [line for line in output.splitlines() if line.startswith("Shadow ")]
    require(len(rows) == 16 and rows[0] == "Shadow plane pixels=14542 right=40 guards=3 masks=16 repeats=257",
            "Missing analytic shadow plane or off-screen guards")
    edge_counts = ((226, 208, 209), (408, 420, 422), (212, 198, 200),
                   (194, 181, 194), (194, 200, 205))
    edges = marked = shaded = 0
    for actor, expected in enumerate(edge_counts):
        for i, frame in enumerate((104, 234, 350)):
            match = re.fullmatch(r"Shadow pose actor=(\d+) frame=(\d+) edges=(\d+) "
                                 r"marked=(\d+) shaded=(\d+)", rows[1+actor*3+i])
            require(match, "Missing room shadow pose")
            model, tick, count, mask, changed = map(int, match.groups())
            require((model, tick, count) == (actor, frame, expected[i]) and
                    0 < changed <= mask < 480*272, "Unbound silhouette or invalid shadow coverage")
            edges += count
            marked += mask
            shaded += changed
    return {"characters": 5, "poses": 15, "edges": edges, "marked_pixels": marked,
            "shaded_pixels": shaded, "plane_pixels": 14542, "clipped_border": 40,
            "invalid_records": 3, "depth_patterns": 16, "repeat_casts": 257, "background_frames": 18}


def destination_sign_measurements(output):
    rows = [line for line in output.splitlines() if line.startswith("Travel signs ")]
    panels = (6, 8, 3, 4, 4, 8, 7, 5, 5, 7, 3, 3, 5, 6, 4, 8, 6, 5, 3)
    letters = {2: 4, 4: 8, 9: 7}
    require(len(rows) == 57, "Missing destination sign observations")
    visible = changed = 0
    for i, line in enumerate(rows):
        match = re.fullmatch(r"Travel signs resource=(\d+) boards=(\d+) letters=(\d+) visible=(\d+) changed=(\d+)", line)
        require(match, "Missing travel sign fields")
        model, whole, singles, drawn, diff = map(int, match.groups())
        require(model == i+33 and whole == panels[i//3] and singles == letters.get(i//3+1, 0)
                and 0 < drawn <= 3*480*272 and 0 < diff <= 3*480*272, "Incorrect sign coverage")
        visible += drawn
        changed += diff
    return {"scenes": 19, "resources": len(rows), "boards": 3*sum(panels),
            "letter_attachments": 3*sum(letters.values()), "views": 3*len(rows),
            "drawn_pixels": visible, "changed_pixels": changed}


def destination_shadow_measurements(output):
    rows = [line for line in output.splitlines() if line.startswith("Travel shadow ")]
    require(len(rows) == 285, "Missing traveller frames")
    late = [line for line in output.splitlines() if line.startswith("Late overlay ")]
    require(late == [f"Late overlay resource={resource} actor={actor} batches=4 visible=1"
                     for resource in range(63, 66) for actor in range(5)],
            "The four late surfaces must appear after the stencil for all five travellers")
    models = [30 + 3*scene + variant for variant in range(3) for scene in range(1, 20)]
    edges = marked = shaded = 0
    for i, line in enumerate(rows):
        match = re.fullmatch(r"Travel shadow resource=(\d+) actor=(\d+) edges=(\d+) marked=(\d+) shaded=(\d+)", line)
        require(match, "Missing travel shadow fields")
        model, actor, segments, pixels, changed = map(int, match.groups())
        require(model == models[i//5] and actor == i%5 and 0 < segments <= 65535
                and 0 < changed <= pixels < 480*272, "Incorrect destination or invalid shadow")
        edges += segments
        marked += pixels
        shaded += changed
    return {"characters": 5, "scenes": 19, "resources": 57, "poses": len(rows),
            "late_passes": len(late), "late_batches": 4 * len(late),
            "edges": edges, "marked": marked, "shaded": shaded}


def destination_object_measurements(output):
    rows = [line for line in output.splitlines() if line.startswith("Object ")]
    require(len(rows) == 42+15+29, "Incomplete destination object observations")
    it = iter(rows)
    pixels = 0
    for scene, count in ((3, 4), (5, 4), (7, 2), (14, 2), (18, 2)):
        for version in range(3):
            resource = 30 + 3*scene + version
            differences = []
            for key in range(count):
                track = re.fullmatch(r"Object track (\d+) (\d+) (\d+)", next(it))
                require(track, "Missing object key")
                member, selection, delta = map(int, track.groups())
                require((member, selection) == (resource, key) and 0 < delta <= 480*272,
                        "Destination object is unbound or invisible")
                differences.append(delta)
            require(differences[::2] == differences[1::2], "Unequal paired object comparisons")
            require(next(it) == f"Object scene={scene} resource={resource} commands={count} "
                    f"visible={count} pixels={sum(differences)}", "Incorrect destination object total")
            pixels += sum(differences)
    for actor in range(5):
        cases = [(3, 534, 28, 536, "45/1 at=167/0"), (3, 535, 29, 537, "45/3 at=167/2"),
                 (5, 598, 40, 600, "45/1 at=167/0"), (5, 599, 41, 601, "45/3 at=167/2"),
                 (7, 655, 59, 656, "45/1 at=167/0")]
        if actor == 1:
            cases.extend([(14, 873, 118, 302, "53/0"), (14, 873, 118, 303, "53/1")])
        if actor in (0, 4):
            cases.append((18, 987, 140, 988, "83/0 at=466/1"))
        for scene, prev, owner, activity, events in cases:
            require(next(it) == f"Object actor={actor} scene={scene} previous={prev} "
                    f"field58={owner} activity={activity} at={events}", "Incorrect actor object sequence")
    return {"characters": 5, "activities": 29, "object_events": 56, "scenes": 5, "resources": 15,
            "object_tracks": 42, "paired_pixel_differences": pixels}



def layer_measurements(output):
    rows = iter(s for s in output.splitlines() if s.startswith("Layer scene "))
    frames = solid = blended = empty = clipped = blocked = mixed = masked_pixels = overlay_pixels = 0
    variants = (0, 0, 1, 1, 2, 0)
    for season in range(7):
        for period, variant in zip((5, 0, 1, 2, 3, 4), variants):
            for place in range(20):
                resource = 30 + 3*place + variant if place else 0
                label = f"Layer scene {place} season {season} period {period} resource {resource}"
                match = re.fullmatch(label + r" solid (\d+) partial (\d+) empty (\d+) blocked (\d+) far (\d+)"
                                     r" masked (\d+) overlay (\d+)",
                                     next(rows, ""))
                require(match, f"Missing or reordered frame at {label}")
                opaque, partial, holes, guard, far, masked, overlay = map(int, match.groups())
                require(opaque > 0 and opaque + partial == guard and guard + holes == 480*272 and
                        far <= guard, f"Inconsistent depth or coverage at {label}")
                require(bool(far) == (place in (1, 15) and variant == 1), f"Wrong far-plane coverage at {label}")
                require(bool(holes) == (place in (0, 7, 19)), f"Wrong empty surface at {label}")
                # A transparent foreground over an opaque wall does not
                # transmit the clear colour, even when it leaves Z alone.
                require(overlay <= guard and masked <= overlay + far and partial <= masked,
                        f"Incorrect colour or depth masks at {label}")
                if place:
                    require(bool(overlay) == (place != 5), f"Missing or unexpected foreground at {label}")
                    require(bool(masked) == (place in (1, 2, 4, 6, 7, 9, 10, 13, 15, 18)),
                            f"Missing or unexpected depth masks at {label}")
                require(partial or place not in (4, 7, 13, 18), f"Lost a transmitted colour at {label}")
                masked_pixels += masked
                overlay_pixels += overlay
                frames += 1
                solid += opaque
                blended += partial
                mixed += int(partial > 0)
                empty += holes
                blocked += guard
                clipped += far
    require(not next(rows, None), "Unexpected extra render frame")
    return {"scenes": 20, "frames": frames, "periods": 6, "season_tracks": 7, "mixed_frames": mixed,
            "opaque_pixels": solid, "partial_pixels": blended, "empty_pixels": empty,
            "occluded_pixels": blocked, "far_pixels": clipped,
            "masked_pixels": masked_pixels, "overlay_pixels": overlay_pixels}


def companion_stay_measurements(name, output):
    """Each numbered process consumes only the preceding installation's save."""
    match = re.fullmatch(r"game-(robo|usagi|inu|kaeru)-linked-stay", name)
    require(match, f"Unknown companion stay {name}")
    actor = TALK_ACTORS.index(match[1])
    questions = (5, 12, 5, 2)[actor - 1]
    replies = (2, 1, 1, 0)[actor - 1]
    stages = ("farewell-cover-closed", "farewell-save-written",
              "farewell-save-acknowledged", "scheduled-farewell-complete")
    labels = (*stages, "Companion ", "Linked stay ", "Staff ", "Farewell choices ",
              "verified_profile ", "verified_first_room_activity ", "Continue opened ",
              "Verified day ", "Verified first-day utility read ")
    rows = iter(s for s in output.splitlines() if s.startswith(labels))

    def take(expression):
        found = re.fullmatch(expression, next(rows, ""))
        require(found, f"Missing or reordered {name} observation for {expression}")
        return found

    def title():
        graph = take(r"Verified first-day utility read at 190BC, graph ([1-9]\d*) bytes, cold title entry")[1]
        take(f"Verified first-day utility read at 3409C, graph {graph} bytes, title continue selection")
        return graph

    for process in range(1, 16):
        day = min(process, 14)
        visit = f"actor {actor} process {process} " + ("day " if process < 15 else "continue ") + str(day)
        take(f"Companion start {visit} files {0 if day == 1 else 6}")
        if day == 1:
            profile = take(rf"verified_profile actor={actor} at_frame=([1-9]\d*)")
            activity = take(r"verified_first_room_activity serial=1 asc=[1-9]\d* pause=(?:[3-5]\d|60) "
                            r"at_frame=([1-9]\d*)")
            require(int(activity[1]) > int(profile[1]), "Activity preceded the profile")
            take(f"Linked stay adopted actor {actor} introduction 1 gift 1 diary 1 saves 1")
        elif day <= 12:
            take(rf"Linked stay day {day} resumed, started ASC [1-9]\d* and saved")
        elif day == 13:
            take(rf"Companion visit actor {actor} day 13 event 2 callbacks 1 choices {questions} "
                 r"returns 1 cues 1 confirms 1 frames [1-9]\d*")
        elif process == 14:
            frames = [int(take(stage + r" at update ([1-9]\d*)")[1]) for stage in stages]
            require(frames == list(range(frames[0], frames[0] + 4)), "Skipped farewell update")
            take(f"Farewell choices {replies}, effects 0/0, stages 4, first/last messages 1/1, poses 1/1")
            graph = title()
            take(f"Staff actor {actor} mode 0 music 4 rows 166 ticks 6690 samples 6 "
                 "last 165 hold 6597 wipe 36 title 1 fade_lead 40")
            take(rf"Verified day 13 -> 14, {replies} choices, 0 EF9 effects, a protected farewell save "
                 r"with return day [1-9]\d*, and a cold boot to the title")
        else:
            require(title() == graph, "Continue opened a different departure graph size")
            take("Continue opened the departed room and word memo, then returned to the title")
        save = "title" if process == 15 else "farewell" if process == 14 else "system"
        take(f"Companion stay actor {actor} day {day} active {-1 if process == 15 else day} "
             f"save {save} gift 1 diary {2 if day == 14 else 1}")
        take(f"Companion close {visit} files 6")
    take(f"Companion stay finished actor {actor} days 14 processes 15 transfers 14 files 84")
    require(next(rows, None) is None, "Unexpected event after Continue")
    return {"days": 14, "processes": 15, "transfers": 14, "files": 84, "manual_saves": 13,
            "penultimate_answers": questions, "farewell_answers": replies, "farewell_saves": 1,
            "staff_rows": 166, "staff_ticks": 6690, "continues": 1, "diary_pages": 2}


# Answers by actor for event 2 (day 13), 3 and 6 (day 14), 4 (day 23), 5 (day 24).
STAY_ANSWERS = (
    (4, 7, 4, 4, 8), (5, 2, 2, 2, 1), (12, 1, 6, 6, 2), (5, 1, 1, 3, 5), (2, 0, 2, 5, 1)
)


def earned_stay_measurements(output, actor=0):
    """Match the cold entry and the resulting slot separately for every chapter."""
    stages = ("farewell-cover-closed", "farewell-save-written",
              "farewell-save-acknowledged", "scheduled-farewell-complete")
    labels = (*stages, "Stay ", "Earned ", "Linked stay ", "Staff ", "Extended ", "Endcard ",
              "Live save actor ", "After Continue ", "Continue opened ", "GAME75 ", "Event 5 ",
              "System save bit ", "event 1, day ", "Companion ", "Selection ", "Rejected ")
    labels += ("verified_profile ", "verified_toro_profile ", "verified_first_room_activity ", "Opening commands")
    if actor:
        labels += ("Farewell choices ",)
    rows = iter(line for line in output.splitlines() if line.startswith(labels))
    visit, farewell, reunion, penultimate, final = STAY_ANSWERS[actor]

    def take(expression):
        match = re.fullmatch(expression, next(rows, ""))
        require(match, f"Missing or reordered stay observation for {expression}")
        return match

    def snapshot(day):
        flags = 63 if day == 24 else 31 if day == 23 else 15 if day >= 14 else 3 if day == 13 else 1
        limit = 0 if day == 24 else 24 if day >= 14 else 14
        pages = 6 if day == 24 else 5 if day >= 14 else 4
        contacts = 435 if day >= 23 else 434 if day >= 14 else day + 420
        take(f"Earned snapshot actor {actor} day {day} flags {flags} contacts {contacts} pages {pages} limit {limit}")

    def credits(mode):
        for index, event in enumerate(stages):
            form = " at update " if mode == 1 else " update "
            frame = int(take(event + form + r"([1-9]\d*)")[1])
            if not index:
                first = frame
            require(frame == first + index, "Broken handoff from the farewell to the credits")
        if mode == 2:
            take(f"Extended final choices={final} farewell motions=2")
        elif actor:
            take(f"Farewell choices {farewell}, effects 0/0, stages 4, first/last messages 1/1, poses 1/1")
        take(f"Staff actor {actor} mode {mode} music 4 rows 166 ticks 6690 samples 6 "
             "last 165 hold 6597 wipe 36 title 0 fade_lead 40")

    words = frames = 0
    for day in range(1, 25):
        take(f"Stay start {day} day {day} files {0 if day == 1 else 6}")
        if day == 1:
            tag = f"verified_profile actor={actor}" if actor else "verified_toro_profile"
            profile = take(rf"{tag} at_frame=([1-9]\d*)")
            activity = take(r"verified_first_room_activity serial=1 asc=[1-9]\d* pause=(?:[3-5]\d|60) "
                            r"at_frame=([1-9]\d*)")
            require(int(activity[1]) > int(profile[1]), "Activity preceded the profile")
            opening = int(take(rf"Opening commands actor {actor} ([1-9]\d*)")[1])
            if actor:
                take(f"Linked stay adopted actor {actor} introduction 1 gift 1 diary 1 saves 1")
                take(f"Companion stay actor {actor} day 1 active 1 save system gift 1 diary 1")
            else:
                take("Linked stay adopted Toro, finished the introduction and saved day 1 through System")
        elif day <= 12:
            lessons = 41 if day == 12 else 39
            words += lessons
            if actor:
                site, topic = (("6bdfd", "8e05"), ("67ce0", "8e05"),
                               ("6beb5", "8da4"), ("6bcc8", "8d2d"))[actor-1]
                for serial in range(1, lessons+1):
                    take(f"Selection {serial} site {site} topic {topic} row -1")
            chapter = take(f"Earned stay actor {actor} day {day} lessons {lessons} contacts {words+1} "
                           rf"words {words} pages {min(day, 4)} frames ([1-9]\d*) saves 1")
            require(int(chapter[1]) >= lessons, "The lesson count exceeds the rendered frames")
            frames += int(chapter[1])
        else:
            snapshot(day-1)
            if day == 13 and actor:
                take(rf"Companion visit actor {actor} day 13 event 2 callbacks 1 choices {visit} "
                     r"returns 1 cues 1 confirms 1 frames [1-9]\d*")
            elif day == 13:
                take(r"event 1, day 12->13, deadline, navigation 1/1, offers 1, choices 4, returns 1, "
                     r"event cues 1, Circle cues 0, actor switches 1 0 1 0 1 0 1 0, primary ASC [\d ]+, "
                     r"secondary ASC 280 39 281 282, room ASC [1-9]\d*, update [1-9]\d*")
                take(r"System save bit 2, six protected slot files, reload 13->13 and ASC [1-9]\d*, no event replay")
            elif day == 14:
                credits(1)
                take(rf"Extended actor {actor} day 14 limit 24 restores 2 event 6 answers {reunion} diary 1 "
                     r"bank (9|1[0-3]) start [1-9]\d* menu 1 return [1-9]\d* title 0")
                take(f"Live save actor {actor} day 14 limit 24 flags 15 diary 7 manual 1 cold 1 replay 0 pending 1")
                take("GAME75 mode 1 wrote day 14 with a 24-day limit and cold room continuation")
            elif day <= 22:
                take(rf"Linked stay day {day} resumed, started ASC [1-9]\d* and saved")
            elif day == 23:
                take(rf"Extended penultimate event_count=1 day=22->23 second_actor=1 choices={penultimate} "
                     r"returned=1 activity=[1-9]\d*")
                take(f"Extended day 23 ran event 4 with {penultimate} answers, then saved")
            else:
                credits(2)
                take(f"Endcard actor {actor} cues 13 14 reveal 36 held 48 cross 50 confirm 52 closed 87 images 4 title 1")
                take("Event 5 ended the extended stay, wrote a protected slot and selected the cold title")
            snapshot(day)
            take(f"Earned story actor {actor} day {day} words {words} previous {day-1} complete 1")
        take(f"Stay close {day} day {day} files 6")
    take("Stay start 25 continue 24 files 6")
    snapshot(24)
    take("Continue opened the departed room and word memo, then returned to the title")
    snapshot(24)
    take(f"After Continue actor {actor} farewell day 24 active -1 elapsed 0")
    take("Stay close 25 continue 24 files 6")
    take(f"Earned stay finished actor {actor} days 24 processes 25 transfers 24 files 144")
    require(next(rows, None) is None, "Duplicate earned stay events")
    return {"days": 24, "processes": 25, "slot_transfers": 24, "slot_files": 144,
            "lessons": words, "lesson_days": 11, "lesson_day_frames": frames, "contacts": 435,
            "diary_pages": 6, "extension_days": 10, "credits": 2, "illustrations": 1,
            "cold_revisits": 1, "retained_words": words, "opening_dispatches": opening}


def ending_measurements(name, output):
    actor = 0 if name == "game-seam-calendar" else (
        "toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
    modes = 1 if name == "game-seam-calendar" else 3
    cards = int(modes == 3)
    stages = ("farewell-cover-closed", "farewell-save-written",
              "farewell-save-acknowledged", "scheduled-farewell-complete")
    rows = [s for s in output.splitlines() if s.startswith((*stages, "Staff ", "Endcard ", "Extended actor ",
                                                        "Live save actor ", "Cold extended stay "))]
    require(len(rows) == 5 * modes + 4 * cards, "Missing or duplicate ending event")
    _, _, answers, penultimate, final = STAY_ANSWERS[actor]
    actual = [row for row in output.splitlines() if row.startswith((
        "Departure menu ", *stages, "Staff ", "Cold extended stay ",
        "Extended penultimate ", "Extended day 23 ", "Extended final "))]
    expected = []
    for mode in range(modes):
        pos = 5 * mode + 3 * int(mode == 2)
        group = rows[pos:pos+5]
        event = 5 if mode == 2 else 3
        restricted = int(mode != 1)
        if mode == 2:
            # The cold event 6 return precedes the day 23 save that supplies day 24.
            eve = [s for s in actual if s.startswith("Extended penultimate ")]
            require(len(eve) == 1 and re.fullmatch(
                rf"Extended penultimate event_count=1 day=22->23 second_actor=1 choices={penultimate} "
                r"returned=1 activity=[1-9]\d*", eve[0]), f"Wrong penultimate callback in {name}")
            expected.extend((rows[12], eve[0], f"Extended day 23 ran event 4 with {penultimate} answers, then saved"))
        if restricted:
            expected.append(f"Departure menu write event {event} stage 0 old 1 new 0")
        expected.extend(group[:4])
        if mode == 2:
            expected.append(f"Extended final choices={final} farewell motions=2")
        expected.append(f"Departure menu actor {actor} event {event} mode {mode} restrictions {restricted}")
        expected.append(group[-1])
        for index, stage in enumerate(stages):
            suffix = " update " if mode == 2 else " at update "
            match = re.fullmatch(stage + suffix + r"([1-9]\d*)", group[index])
            require(match, "Out-of-order ending event")
            if index == 0:
                start = int(match[1])
            require(int(match[1]) == start + index, "Save and credit handoff skipped an update")
        require(group[-1] == f"Staff actor {actor} mode {mode} music 4 rows 166 ticks 6690 samples 6 "
                f"last 165 hold 6597 wipe 36 title {int(mode == 0)} fade_lead 40", "Incomplete GAME75 staff roll")
    require(actual == expected, "Wrong menu mode or handoff order before departure")
    if cards:
        live = re.fullmatch(rf"Extended actor {actor} day 14 limit 24 restores 2 event 6 "
                            rf"answers {answers} diary 1 bank (9|1[0-3]) "
                            r"start ([1-9]\d*) menu 1 return ([1-9]\d*) title 0", rows[10])
        require(live, "The live extension did not return to activity on day 14")
        require(rows[11] == f"Live save actor {actor} day 14 limit 24 flags 15 diary 7 "
                "manual 1 cold 1 replay 0 pending 1", "Incomplete live extension save")
        require(rows[12] == f"Cold extended stay ran event 6 and {answers} answers, "
                "saved the 24-day limit and resumed without replay", "Missing separate pending-scene restart")
        require(rows[-1] == f"Endcard actor {actor} cues 13 14 reveal 36 held 48 cross 50 confirm 52 closed 87 "
                "images 4 title 1", "Missing or incomplete extended illustration")
    if name == "game-toro-ending":
        followups = [s for s in output.splitlines() if s.startswith((
            "Answered introduction ", "Replacement greeting ", "After departure sender ",
            "Linked normal ending ", "Linked extended ending "))]
        require(followups[:2] == [
            "Linked normal ending completed and cold Continue returned to the empty room",
            "Linked extended ending completed and cold Continue returned to the empty room"],
            "Both departures must lead back to the title before replacement")
        second = len(followups) == 10
        require(followups[2:] == [
            "Answered introduction actor 0 site 7be42 options 2",
            "Answered introduction actor 0 site 7bf7a options 2",
            "Replacement greeting actor 0 first 7be42 answers 2 gift 1 diary 1",
            "After departure sender 0 replacement 0 new name 1 retained 1 day 1 saves 1",
            "Answered introduction actor 1 site 5adf5 options 2",
            *(["Answered introduction actor 1 site 5aec2 options 2"] if second else []),
            f"Replacement greeting actor 1 first 5adf5 answers {2 if second else 1} gift 1 diary 1",
            "After departure sender 0 replacement 1 new name 1 retained 1 day 1 saves 1"],
            "Missing a letter-sender question or the newly saved stay")
        replacements = {"new_stays": 2, "sender_retained": 2, "intro_replies": 3 + int(second)}
        views = [s for s in output.splitlines() if s.startswith("Sender camera ")]
        require(len(views) == 3 and views[0] ==
                "Sender camera actor 0 sender -1 changed 0 held 0 restored 0 menu 0 contacts 0 manual 0 saves 0",
                "The first resident must keep the original camera")
        for replacement, view in enumerate(views[1:]):
            marks = re.fullmatch(rf"Sender camera actor {replacement} sender 0 changed (\d+) held (\d+) "
                                 r"restored 0 menu 0 contacts 1 manual 5 saves 0", view)
            require(marks and all(4800 < int(n) <= 480 * 272 for n in marks.groups()),
                    "Missing a visible camera toggle, held view or clean return")
        require(output.index(views[0]) < output.index(followups[0]) and
                output.index(followups[-1]) < output.index(views[1]), "Camera checks crossed a replacement")
        replacements.update(camera_profiles=len(views), follow_views=2, camera_returns=2)
    else:
        replacements = {}
    if cards:
        samples = [s for s in output.splitlines() if s.startswith("Ending commands")]
        match = re.fullmatch(rf"Ending commands actor {actor}" + r" ([1-9]\d*)"*6,
                             samples[0] if len(samples) == 1 else "")
        require(match, f"Missing distinct ending scenes in {name}")
        inventory = read_script_index(ROOT)[ACTORS[actor]]["game_services"]["75"]
        proof = [s for s in output.splitlines() if s.startswith("Ending GAME75 ")]
        require(proof == [f"Ending GAME75 actor {actor} sites {inventory} scenes 6"],
                f"Missing or incomplete source comparison for {name}")
        for key, value in zip(("before", "ordinary", "extension", "resume", "eve", "last"),
                              match.groups(), strict=True):
            replacements[key + "_dispatches"] = int(value)
    return {**replacements, "menu_restrictions": sum(s.startswith("Departure menu write ") for s in actual),
            "extension_menu_kept": cards, "departures": modes, "credits": modes, "music_starts": modes,
            "closing_fades": modes, "fade_lead": 40,
            "scroll_frames": modes * 6690, "staff_screens": modes * 6, "closing_frames": modes * 36,
            "live_extensions": cards, "live_answers": answers if cards else 0,
            "extension_saves": cards * 2, "pending_restarts": cards, "saved_restarts": cards * 2,
            "illustrations": cards, "art_screens": cards * 4}


def card_measurements(output):
    rows = [s for s in output.splitlines() if s.startswith("Art ")]
    expected = [f"Art actor {i} pixels 130560 reveal 36 edge 52 close 87 samples 3" for i in range(5)]
    require(rows == expected + ["Art cards 5 valid 5 screens 15 guards 6"],
            "Missing companion, incorrect frame or unverified ENDCG input")
    return {"illustrations": 5, "pixels": 652800, "art_screens": 15, "guards": 6}


def staff_measurements(output):
    rows = [s for s in output.splitlines() if s.startswith("Staff ")]
    frames = ((18, 0), (800, 5), (1900, 38), (3400, 84), (4600, 122), (6000, 161), (6690, 165))
    require(len(rows) == 8 and rows[-1] ==
            "Staff rows 166 printed 133 gap 33 scroll 6690 hold 6597 wipe 36 samples 7",
            "Missing staff rows, clock or final wipe")
    for line, (tick, first) in zip(rows, frames):
        sample = re.fullmatch(r"Staff tick (\d+) first (\d+) pixels (\d+) bounds (\d+) (\d+)", line)
        require(sample, "Missing staff sample")
        t, index, pixels, left, right = map(int, sample.groups())
        require((t, index) == (tick, first) and 2 <= left < right < 478
                and 16 < pixels < 30000 and pixels <= (right - left + 1) * 272,
                "Invalid staff position or bounds")
    return {"rows": 166, "printed": 133, "spacers": 33, "hold": 6597, "scroll_frames": 6690,
            "closing_frames": 36, "staff_screens": 7}


TALK_ACTORS = ("toro", "robo", "usagi", "inu", "kaeru")


def room_invitation_measurements(name, output):
    """Follow all three independent continuations of the same first-day save."""
    actor = TALK_ACTORS.index(name.split("-")[1])
    require(name == f"game-{TALK_ACTORS[actor]}-room-invitations", f"Unknown invitation test {name}")
    site = ("", "6bdfd", "67ce0", "6beb5", "6bcc8")[actor]
    lesson = ("8dba", "8e05", "8e05", "8da4", "8d2d")[actor]
    # ResumeDayRoom starts each route at seed 168. Count the resulting dialogue,
    # without pinning the frame clock or the ambient commands after each return.
    opening, messages, answers = (("88ab7", 6, 1), ("666c6", 13, 1), ("62638", 8, 1),
                                  ("659c9", 17, 2), ("6653f", 7, 2))[actor]
    prefixes = ("Actor ", "Message ", "scheduled-room-return ", "room-control-request ",
                "Reply ", "Selection ", "Rejected ", "Contact ", "After contact ", "Invitation, ")
    lines = iter(s for s in output.splitlines() if s.startswith(prefixes))

    def take(pattern):
        match = re.fullmatch(pattern, next(lines, ""))
        require(match, f"Missing or displaced room invitation event in {name}")
        return match

    if actor:
        take(f"Actor {actor} separate lesson film, 3 follow-up questions, activity and memo verified")
    responses = set()
    for route in ("ignore", "first", "second"):
        take(f"Actor {actor} route {route}")
        offered = int(take(rf"Actor {actor} invited after activity 1 at ([1-9]\d*)")[1])
        reply = int(route != "ignore")
        # CheckRoomInvitation waits 80 updates before answering or expiring.
        frames = [offered + 80]
        previous = ""
        for i in range(reply * messages):
            message = take(r"Message ([1-9a-f][0-9a-f]*) at ([1-9]\d*)")
            require(message[1] != previous and (i or message[1] == opening), f"Wrong invitation message for {name}")
            previous = message[1]
            frames.append(int(message[2]))
        frames.append(int(take(r"scheduled-room-return 0 at ([1-9]\d*)")[1]))
        if reply:
            # Choosing the second option moves the cursor before confirming.
            responses.add(tuple(frame - offered for frame in frames[1:]))
        if actor:
            frames.append(int(take(r"room-control-request 162 at ([1-9]\d*)")[1]))
        frames.append(int(take(r"room-control-request (?:168|171) at ([1-9]\d*)")[1]))
        take(rf"Reply {reply} messages {reply * messages} answers {reply * answers} next activity [1-9]\d*")
        if actor:
            take(f"Selection 2 site {site} topic {lesson} row -1")
        contact = take(rf"Contact 2 topic {lesson} last [1-9a-f][0-9a-f]* messages [1-9]\d* "
                       r"answers 0 editors 1 completed 1 frame ([1-9]\d*)")
        frames.append(int(contact[1]))
        require(frames == sorted(set(frames)), f"Overlapping invitation, return or lesson in {name}")
        take(r"After contact 2 activity 3 command [1-9]\d*")
        take("Invitation, lesson cancellation and saved contact count verified")
    require(len(responses) == 2 and next(lines, None) is None, f"Repeated invitation route in {name}")
    return {"invitations": 3, "ignored": 1, "accepted": 2, "messages": 2 * messages,
            "answers": 2 * answers, "returns": 3, "cancelled_lessons": 3, "saved_checks": 3}


# The direct script tests fix the date, starting vocabulary and every draw.
# Keep separate counts for zero and seeded, in CheckFallbackRoster order.
# First answers: entries, retries, answers and the two ends of the descending roster.
FIRST_ROSTER = (
    (1057, 5, 1157, 0x77C33, 0x138D5), (512, 9, 540, 0x57E58, 0x1433E),
    (490, 0, 542, 0x4E8C1, 0x13EB1), (512, 1, 428, 0x5934B, 0x1493C),
    (547, 9, 509, 0x599B2, 0x1445C),
)

# Trials, retries, answers and non-first answers per policy.
ALTERNATE_ROSTER = (
    ((3717, 20, 5598, 3487), (3655, 14, 5502, 3396)),
    ((1808, 36, 2955, 1788), (1805, 31, 2950, 1797)),
    ((3323, 0, 29143, 6251), (3321, 0, 29139, 6248)),
    ((1345, 2, 1916, 1100), (1347, 4, 1920, 1103)),
    ((1480, 36, 2187, 1238), (1468, 24, 2149, 1222)),
)

# Calendar callbacks and penultimate returns, then trials, original refusals,
# answers and non-first answers. Calendar refusals never retry the ordinary list.
CALENDAR_ROSTER = (
    (141, 21, (652, 6, 1605, 1053), (720, 5, 1943, 1332)),
    (113, 20, (404, 0, 801, 441), (404, 0, 801, 441)),
    (124, 24, (499, 1, 1119, 613), (499, 1, 1119, 613)),
    (135, 33, (366, 0, 578, 323), (366, 0, 578, 323)),
    (113, 25, (330, 0, 602, 327), (330, 0, 602, 327)),
)


# Counts refer to distinct observed menus and replayed contacts. Direct script
# instructions have separate denominators. A helper can serve several callers.
# Per row: trials, retried, recovered, menus, labels, editors, draws, lookups,
# selectors wider than 16, values across those selectors, largest bound,
# child targets, messages and actor commands.
SWEEP_COUNTS = (
    (135481, 655, 0, 9093, 29347, 958, 96269, 18796, 1083, 81038, 109, 9, 4169, 47),
    (90233, 333, 0, 3420, 10383, 330, 74101, 10822, 488, 62060, 20001, 3, 3255, 45),
    (43809, 0, 2, 2127, 7691, 340, 33092, 6291, 292, 24883, 401, 0, 2785, 59),
    (38392, 31, 0, 2086, 6681, 203, 26556, 8779, 336, 18027, 501, 0, 4664, 43),
    (52925, 765, 0, 1205, 3550, 198, 39796, 12888, 412, 29602, 10001, 0, 4314, 53),
)
# ASK, random draw, phrase array, dynamic call. Each tuple records reached
# sites, total direct sites, reached alternatives and total direct alternatives.
SWEEP_DIRECT = (
    ((635, 1201, 1288, 2426), (9, 14, 101, 139), (66, 120, 329, 592), (14, 28, 42, 84)),
    ((340, 532, 778, 1228), (165, 219, 638, 820), (470, 749, 3768, 5970), (0, 0, 0, 0)),
    ((348, 512, 775, 1119), (123, 167, 382, 565), (162, 256, 873, 1428), (0, 0, 0, 0)),
    ((322, 377, 692, 808), (59, 63, 302, 333), (6, 8, 36, 52), (0, 0, 0, 0)),
    ((415, 466, 874, 978), (77, 84, 354, 383), (97, 131, 579, 782), (0, 0, 0, 0)),
)


# IDs reached in contacts that returned on their first attempt. These are
# regression expectations for five fixed sweeps, not a list of supported IDs.
SWEEP_OPS = (
    16, 17, 18, 19, 32, 33, 34, 35, 48, 49, 68, 72, 78, 81, 83, 101, 103, 112, 128, 129,
    130, 132, 133, 134, 135, 136, 137, 138, 139, 141, 142, 144, 145, 148, 149, 152, 153, 177,
    178, 179, 180, 184, 185, 192, 193, 194, 195, 196, 197, 200, 201, 208, 209, 210, 212, 224,
    225, 226, 227, 240, 244, 245, 246,
)
SWEEP_BUILTINS = (4, 9, 10, 17, 33, 34, 35, 83, 99, 240)


def dispatch_measurements(actor, direct, output):
    rows = [s for s in output.splitlines() if s.startswith("room_dispatch")]
    require(len(rows) == 1, "Expected one conversation dispatch report")
    match = re.fullmatch(rf"room_dispatch actor={actor} direct={direct} opcodes=([0-9,]+) "
                         r"builtins=([0-9,]+) services=([0-9,]+)", rows[0])
    require(match, "Missing actor, return count or dispatch list")
    source = read_script_index(ROOT)[ACTORS[actor]]
    expected = (
        SWEEP_OPS + ((37, 188), (37, 188), (80,), (188,), ())[actor],
        SWEEP_BUILTINS + ((11, 12, 82), (11,), (12,), (11, 82), (11, 82))[actor],
        (21, 22, 23) if actor == 0 else (21, 22),
    )
    counts = {}
    for text, ids, kind in zip(match.groups(), expected, ("opcodes", "builtins", "game_services")):
        require(text == ",".join(map(str, sorted(ids))), f"Unexpected {kind} in direct contacts")
        for value in text.split(","):
            label = value if kind == "game_services" else f"0x{int(value):02X}"
            require(source[kind].get(label, 0) > 0, f"Unindexed {kind} dispatch")
            counts[f"visited_{kind}_{value}"] = 1
        counts[f"distinct_{kind}"] = len(ids)
    return counts


def history_measurements(output):
    """Match the isolated three-attempt cases separately from two continuous passes."""
    # Additional draws, messages, answers, cancelled editors, final retries, reply PC.
    expected = ((13, 15031, 2960, 644, 0, 16407), (21, 8458, 1285, 257, 2, 16425),
                (20, 8027, 1204, 213, 1, 16467), (2, 12745, 971, 167, 0, 16463),
                (16, 11579, 1093, 170, 2, 16194))
    lines = []
    counts = {}
    for actor, (retries, messages, answers, editors, limit, reply) in enumerate(expected):
        for source, row in enumerate((1, 163, 600)):
            counts[f"probe_reply_{TALK_ACTORS[actor]}_{row}"] = reply
            lines.append(f"retry_question actor={actor} source={source} draws=3 row={row} answers=1 "
                         f"delay=60 reply={reply} selected={int(row != 600)} flags=1")
        entries = FIRST_ROSTER[actor][0]
        draws = 2 * entries
        restores = sum(i % 100 in (99, 0, 1) for i in range(1, draws + 1))
        metrics = dict(entries=entries, draws=draws, returns=draws - retries, retries=retries,
                       messages=messages, answers=answers, editors=editors, expired=draws - 100,
                       restores=restores, cursor=draws % 100, limit=limit, delayed=60 * limit, replies=limit)
        lines.append(f"room_history actor={actor} " + " ".join(f"{k}={v}" for k, v in metrics.items()))
        for key, value in metrics.items():
            if key != "cursor":
                counts[key] = counts.get(key, 0) + value
        counts[f"{TALK_ACTORS[actor]}_cursor"] = metrics["cursor"]
    observed = [s for s in output.splitlines() if s.startswith(("retry_question", "room_history", "history_failure"))]
    require(observed == lines, "Incomplete conversation history, retry or word evidence")
    return dict(counts, companions=len(expected), controlled_questions=3 * len(expected))


# Repeat the sweep after 18 independent free lessons for each actor.
# Field order follows SWEEP_COUNTS. For each family below, keep the
# learned and common counts separately for sites, then choice edges.
TAUGHT_COUNTS = (
    (96218, 318, 0, 3734, 11192, 298, 84254, 7466, 793, 72206, 101, 9, 6511, 49),
    (79349, 144, 0, 2500, 7503, 278, 73848, 2962, 395, 55897, 20001, 3, 3419, 46),
    (35339, 0, 2, 1350, 4417, 151, 30919, 2972, 255, 23108, 401, 0, 3657, 64),
    (29565, 31, 0, 1350, 4282, 163, 25771, 3033, 206, 13973, 501, 0, 4958, 43),
    (42228, 270, 0, 1011, 2913, 161, 39250, 3162, 150, 22588, 10001, 0, 4555, 54),
)

TAUGHT_SITES = (
    ((1040, 635, 2100, 1288), (12, 9, 112, 101), (107, 66, 526, 329), (26, 14, 78, 42)),
    ((368, 340, 840, 778), (168, 165, 649, 638), (495, 470, 3969, 3768), (0, 0, 0, 0)),
    ((454, 348, 999, 775), (147, 123, 481, 382), (214, 162, 1182, 873), (0, 0, 0, 0)),
    ((342, 322, 733, 692), (61, 59, 307, 302), (8, 6, 52, 36), (0, 0, 0, 0)),
    ((431, 415, 907, 874), (78, 77, 357, 354), (109, 97, 650, 579), (0, 0, 0, 0)),
)


def sweep_line(actor, sweep, direct_sites, label):
    (paths, retry, recovered, menus, labels, editors, draws, lookups, wide_sites, wide_values,
     max_bound, targets, messages, commands) = sweep
    suffix = int(actor == 1)
    result = dict(roots=FIRST_ROSTER[actor][0], paths=paths, direct=paths - retry - recovered,
                  retry=retry, retry_steps=retry, refused=0, recovered=recovered, handlers=recovered,
                  suffix_nil=suffix, suffix_preset=suffix, suffix_editor=suffix,
                  menus=menus, labels=labels, timeout=menus, submitted=editors, cancelled=editors,
                  draws=draws, lookups=lookups, sampled_out=0, wide_sites=wide_sites,
                  wide_values=wide_values, max_bound=max_bound, targets=targets,
                  messages=messages, commands=commands, planned=labels + menus + 2 * editors + draws + lookups,
                  unstarted=0, unreached=0, errors=0)
    expected = [f"{label} actor={actor} first=0", *(f"{k}={v}" for k, v in result.items())]
    for key, counts in zip(("ask", "random", "phrase", "call"), direct_sites):
        for kind, reached, total in (("sites", *counts[:2]), ("edges", *counts[2:])):
            metric = f"{key}_{kind}"
            expected.append(f"{metric}={reached}/{total}")
            result[metric] = reached
            result[metric + "_total"] = total
    return " ".join(expected), result


# New profile with two independently taught words of each observed subtype.
# The shared values in SUBTYPE_SITES compare it to the union of the first two.
SUBTYPE_COUNTS = (
    (135565, 330, 0, 7697, 18657, 218, 83240, 40385, 1757, 103122, 158, 9, 6841, 50),
    (94406, 243, 0, 3204, 9043, 215, 76794, 14062, 644, 67816, 20001, 3, 3851, 46),
    (43291, 0, 2, 1265, 3996, 99, 30724, 12148, 475, 29042, 401, 0, 3970, 64),
    (37918, 51, 0, 1513, 4787, 139, 25349, 11961, 397, 20198, 501, 0, 5091, 44),
    (45121, 549, 0, 1019, 2866, 141, 34363, 11215, 325, 26598, 10001, 0, 4737, 54),
)

SUBTYPE_SITES = (
    ((1102, 1039, 2226, 2098), (13, 12, 136, 112), (114, 107, 559, 526), (27, 26, 81, 78)),
    ((427, 368, 971, 840), (195, 168, 743, 649), (623, 495, 4969, 3969), (0, 0, 0, 0)),
    ((492, 454, 1078, 999), (161, 147, 548, 481), (243, 214, 1353, 1182), (0, 0, 0, 0)),
    ((347, 340, 743, 729), (63, 61, 333, 307), (8, 8, 52, 52), (0, 0, 0, 0)),
    ((444, 431, 934, 907), (81, 78, 367, 357), (112, 109, 668, 650), (0, 0, 0, 0)),
)


# The last three profiles add answers to repeat lessons, all five preference
# choices and the two combined. Each tuple has the same layout as SUBTYPE_COUNTS
# or SUBTYPE_SITES above. Digests bind the per-companion ordered question map.
TRAIT_COUNTS = (
    (138980, 570, 0, 7642, 17710, 178, 82345, 45559, 1767, 103456, 158, 9, 6997, 50),
    (103973, 279, 0, 3412, 9082, 162, 79108, 21493, 746, 74565, 20001, 3, 4197, 46),
    (43603, 0, 2, 1188, 3690, 89, 30589, 12907, 497, 29517, 401, 0, 4039, 64),
    (37318, 51, 0, 1269, 3782, 95, 24532, 13124, 425, 20882, 501, 0, 5382, 44),
    (44909, 549, 0, 866, 2343, 104, 34022, 11853, 332, 26913, 10001, 0, 5002, 54),
)
TRAIT_SITES = (
    ((1130, 1099, 2284, 2220), (14, 13, 139, 136), (117, 114, 575, 559), (28, 27, 84, 81)),
    ((478, 427, 1098, 971), (208, 195, 788, 743), (693, 623, 5533, 4969), (0, 0, 0, 0)),
    ((497, 492, 1089, 1078), (162, 161, 550, 548), (248, 243, 1381, 1353), (0, 0, 0, 0)),
    ((369, 347, 789, 743), (63, 63, 333, 333), (8, 8, 52, 52), (0, 0, 0, 0)),
    ((453, 444, 952, 934), (83, 81, 373, 367), (129, 112, 770, 668), (0, 0, 0, 0)),
)

RATINGS_COUNTS = (
    (177321, 366, 0, 11913, 26412, 170, 82542, 74951, 2102, 137023, 395, 9, 7016, 50),
    (116481, 432, 0, 4469, 11930, 198, 77084, 33018, 835, 86030, 20001, 3, 3937, 46),
    (55077, 0, 2, 1398, 4306, 95, 30659, 23715, 620, 38941, 401, 0, 3993, 64),
    (52710, 63, 0, 2230, 6973, 133, 25289, 24663, 541, 31008, 501, 0, 5141, 44),
    (60777, 576, 0, 1069, 2951, 137, 34309, 26916, 702, 41610, 10001, 0, 4760, 54),
)
RATINGS_SITES = (
    ((1131, 1102, 2284, 2226), (13, 13, 136, 136), (115, 114, 564, 559), (27, 27, 81, 81)),
    ((441, 427, 1006, 971), (198, 195, 751, 743), (636, 623, 5065, 4969), (0, 0, 0, 0)),
    ((494, 492, 1082, 1078), (161, 161, 548, 548), (245, 243, 1364, 1353), (0, 0, 0, 0)),
    ((348, 347, 746, 743), (63, 63, 333, 333), (8, 8, 52, 52), (0, 0, 0, 0)),
    ((444, 444, 934, 934), (81, 81, 367, 367), (112, 112, 668, 668), (0, 0, 0, 0)),
)

RATED_TRAITS_COUNTS = (
    (188549, 660, 0, 12137, 26021, 130, 81647, 87389, 2133, 138246, 395, 9, 7172, 50),
    (137236, 522, 0, 4974, 12597, 142, 79439, 50992, 1047, 101008, 20001, 3, 4298, 46),
    (56234, 0, 2, 1317, 3964, 81, 30476, 25397, 669, 40480, 401, 0, 4073, 64),
    (52968, 63, 0, 1980, 5934, 86, 24419, 26768, 577, 32535, 501, 0, 5442, 44),
    (61521, 576, 0, 904, 2390, 97, 33925, 28602, 739, 42844, 10001, 0, 5042, 54),
)
RATED_TRAITS_SITES = (
    ((1159, 1159, 2342, 2342), (14, 14, 139, 139), (118, 118, 580, 580), (28, 28, 84, 84)),
    ((493, 491, 1135, 1130), (211, 211, 796, 796), (708, 705, 5642, 5620), (0, 0, 0, 0)),
    ((500, 499, 1095, 1093), (162, 162, 550, 550), (253, 250, 1410, 1392), (0, 0, 0, 0)),
    ((370, 370, 792, 792), (63, 63, 333, 333), (8, 8, 52, 52), (0, 0, 0, 0)),
    ((454, 453, 954, 952), (84, 83, 383, 373), (130, 129, 776, 770), (0, 0, 0, 0)),
)

QUESTION_DIGESTS = (
    "b5c3963fa29f1b80f7c7117490424e0b694a0c085d0d453d6ce04f60fb4ba637",
    "559ff85c5fa760cff9174523761f6d49c400439c88dac63daa9224f73aec5c1c",
    "a9c2dfc61f3973c8ac82d9a6a57a993ef7a2b96654438c19d8bc82aa56dc4d48",
    "0bc26acd6e2692f00b3a4d8c1e495a9badef95671c57553edd81301b733178cb",
    "caafe70ebabb3f73cc55cb8a2141ecfffc15e9a753aad84ecb78c7eb6d93bb77",
)


# Each step compares the next dictionary against the union of all earlier
# ones for this companion. Do not equate root visits with successful replies.
SWEEP_STEPS = (
    ("taught", "after_lessons", "shared", "combined", TAUGHT_COUNTS, TAUGHT_SITES),
    ("subtype", "subtype", "subtype_shared", "three_profiles", SUBTYPE_COUNTS, SUBTYPE_SITES),
    ("trait", "traits", "traits_shared", "four_profiles", TRAIT_COUNTS, TRAIT_SITES),
    ("ratings", "ratings", "ratings_shared", "five_profiles", RATINGS_COUNTS, RATINGS_SITES),
    ("rated_traits", "rated_traits", "rated_traits_shared", "all_profiles", RATED_TRAITS_COUNTS, RATED_TRAITS_SITES),
)


def add_sweep_profile(actor, result, index):
    """Merge PCs in their actor's script. Keep the per-profile path counts."""
    label, prefix, shared_name, union_name, stats, sites = SWEEP_STEPS[index]
    previous = SWEEP_STEPS[index - 1][3] + "_" if index else ""
    if not index:
        overlap = [f"room_overlap actor={actor} order=initial/both/learned"]
    else:
        last_name = "pairs" if label == "subtype" else "current"
        overlap = [f"{label}_overlap actor={actor} order=prior/both/{last_name}"]
    observed = []
    for family, keys, shared in zip(("ask", "random", "phrase", "call"), SWEEP_DIRECT[actor], sites[actor]):
        values = []
        for unit, total, (now, both) in (("sites", keys[1], shared[:2]), ("edges", keys[3], shared[2:])):
            key = f"{family}_{unit}"
            prior = result[previous + key]
            require(0 <= both <= min(prior, now) and prior + now - both <= total, "Inconsistent choice totals")
            values.extend((now, total))
            overlap.append(f"{key}={prior-both}/{both}/{now-both}")
            result[f"{prefix}_{key}"] = now
            result[f"{shared_name}_{key}"] = both
            result[f"{union_name}_{key}"] = prior + now - both
        observed.append(values)
    last, learned = sweep_line(actor, stats[actor], observed, label + "_sweep")
    for field in ("paths", "direct", "retry", "recovered", "menus", "labels", "messages", "planned"):
        result[f"{prefix}_{field}"] = learned[field]
    return [last, " ".join(overlap)]


# Bind the complete sequence of numeric receipts before extracting summary
# counters. Their order includes a row for each pass, even with no questions.
REVISIT_DIGESTS = (
    "ddec20972bc09ee33d892001efd5a6cdd3f837d232746823f8b626fcc7a01d94",
    "90450acd43f90a1e31e2c7ac2b15fe024ad722d5b3c6ad07cd406f99ca6b8b16",
    "e9d6b2696fb73582df0576f0e4b2574f8a60f68b6fcda5f0c0161ec709663438",
    "7ed3eeb1e33ef398ebeaff6372b76aeaa094ff962e737a1cb31957bdabe657a1",
    "80bf7a7246a7e4d8eb099abbf0c6547f72451e7fb518d7db151ae873faa638f6",
)


def revisit_cells(actor, line):
    """Read label counts and pass flags in the original script's question order."""
    mapping = re.fullmatch(rf"revisit_map actor={actor} sites=(\d+)/(\d+) answers=(\d+)/(\d+) "
                           r"direct_sites=(\d+) direct_answers=(\d+) flags=([0-9a-f]+)", line)
    require(mapping, "Missing question results on repeat visits")
    sites, size, answers, total, direct, given = map(int, mapping.groups()[:6])
    require(len(mapping[7]) == 6 * size, "Incomplete repeat question table")
    masks = bytes.fromhex(mapping[7])
    visible = labels = available = 0
    for i in range(0, len(masks), 3):
        value = int.from_bytes(masks[i:i+3], "little")
        count = (value >> 18) & 31
        seen = bool(value & 0x3ffff)
        require(count and seen == bool(value >> 23), "Missing direct answer on repeat visit")
        visible += seen
        labels += count
        available += seen * count
    require(visible == direct == sites and labels == total and available == given == answers,
            "Incorrect observed question totals")
    return masks


def checked_guard(actor, output):
    reports = [line for line in output.splitlines() if line.startswith("question_guard")]
    expected = "question_guard actor=0 ordinal=1130 labels=2 entries=2 writes=1 skips=2"
    require(reports == ([expected] if actor == 0 else []), "Missing or unexpected question branch")
    return dict(guard_ordinal=1130, guard_entries=2, guard_writes=1, guard_skips=2) if reports else {}


def topic_outcomes(actor, result, output, revisit=False):
    """Keep ordered outcomes for each rank. Only direct paths supply command coverage."""
    lines = [s for s in output.splitlines() if s.startswith("topic_outcomes")]
    width = FIRST_ROSTER[actor][0]
    for state, line in zip((6,) if revisit else range(6), lines, strict=True):
        prefix = TOPIC_STATES[state]
        direct, retry, guarded = (result[prefix+k] for k in ("direct", "retry", "recovered"))
        header = (f"topic_outcomes actor={actor} profile={state} accepted={direct+retry} "
                  f"declined={retry} resumed={retry} guarded={guarded} ranks=")
        require(line.startswith(header) and len(line) == len(header)+width and
                re.fullmatch("[1-7]+", line[len(header):]), f"Bad topic returns for {TALK_ACTORS[actor]}")
        cells = list(map(int, line[len(header):]))
        checked_topic_states(ACTORS[actor], state, result, cells)
        for offset in range(0, width, 16):
            result[f"topic_grid_{state}_{offset//16}"] = sum(
                flags << (3*i) for i, flags in enumerate(cells[offset:offset+16]))


def revisit_measurements(name, output):
    match = re.fullmatch(r"game-([a-z]+)-roster-revisit", name)
    require(match and match[1] in TALK_ACTORS, f"Unknown revisit test {name}")
    actor = TALK_ACTORS.index(match[1])
    lines = [line for line in output.splitlines() if line.startswith((
        "Actor ", "Trait ", "Learned ", "Combined ", "roles_", "room_", "Answer ", "revisit_map",
        "history_failure", "roster_failure"))]
    require(lines and hashlib.sha256("\n".join(lines).encode()).hexdigest() == REVISIT_DIGESTS[actor],
            f"Different lessons, history, repeats or direct choices for {name}")
    masks = revisit_cells(actor, lines[-1])

    def values(prefix, key):
        return [int(re.search(rf"\b{key}=(\d+)", row)[1]) for row in lines if row.startswith(prefix + " ")]

    result = checked_guard(actor, output)
    for kind, prefix, keys in (
            ("roles_sweep", "roles", ("roots", "paths", "direct", "retry", "recovered")),
            ("room_queued", "pending", ("contacts", "polls", "depth")),
            ("room_repeat", "replayed", ("roots", "paths", "direct", "retry", "refused", "recover")),
            ("room_history", "history", ("draws", "returns", "retries", "answers", "editors", "expired", "restores"))):
        for key in keys:
            result[f"{prefix}_{key}"] = sum(values(kind, key))
    require(result["history_draws"] == result["history_returns"] + result["history_retries"]
            and result["replayed_paths"] == sum(result["replayed_" + k] for k in ("direct", "retry", "refused", "recover")),
            "Invalid replay or history accounting")
    topic_outcomes(actor, result, output, revisit=True)
    result["direct_questions"] = values("revisit_map", "direct_sites")[0]
    result["direct_answers"] = values("revisit_map", "direct_answers")[0]
    # Two 24-bit values per number, exact in the offline JavaScript viewer.
    for i in range(0, len(masks), 6):
        result[f"revisit_cells_{i // 6}"] = int.from_bytes(masks[i:i+6], "little")
    return result


def check_question_map(actor, result, line):
    """Only store the per-question status bits, in the order of the fallback list."""
    sites = result["all_profiles_ask_sites"]
    size = result["ask_sites_total"]
    answers = result["all_profiles_ask_edges"]
    total = result["ask_edges_total"]
    header = (f"question_map actor={actor} sites={sites}/{size} answers={answers}/{total} "
              f"direct_sites={sites} direct_answers={answers} flags=")
    require(line.startswith(header) and re.fullmatch("[0-9a-f]+", line[len(header):])
            and len(line) == len(header) + 2 * size, "Malformed question report")
    masks = bytes.fromhex(line[len(header):])
    require(hashlib.sha256(masks).hexdigest() == QUESTION_DIGESTS[actor]
            and all(m == 0 or 64 < m < 128 for m in masks), "Changed question outcomes")
    combined = 0
    profiles = [("", "")] + [(p + "_", u + "_") for _, p, _, u, _, _ in SWEEP_STEPS]
    for index, (prefix, union) in enumerate(profiles):
        bit = 1 << index
        combined |= bit
        require(sum(bool(m & bit) for m in masks) == result[prefix + "ask_sites"]
                and sum(bool(m & combined) for m in masks) == result[union + "ask_sites"],
                "Question identities disagree with profile totals")
    result.update(direct_questions=sites, direct_answers=answers)
    # Six one-byte status flags per counter stay exact in JavaScript.
    for i in range(0, size, 6):
        result[f"question_cells_{i // 6}"] = int.from_bytes(masks[i:i + 6], "little")


def sweep_measurements(name, output):
    match = re.fullmatch(r"game-([a-z]+)-roster-sweep", name)
    require(match and match[1] in TALK_ACTORS, f"Unknown sweep {name}")
    actor = TALK_ACTORS.index(match[1])
    first, result = sweep_line(actor, SWEEP_COUNTS[actor], SWEEP_DIRECT[actor], "roster_sweep")
    warm, pairs, traits, ratings, rated_traits = [add_sweep_profile(actor, result, i)
                                                 for i in range(len(SWEEP_STEPS))]
    prefixes = ("roster_sweep", "roster_failure", "Warm roster", "room_overlap", "room_dispatch",
                "Subtype roster", "Actor ", "Lesson ", "Trait lessons", "Ratings actor", "Answer replay",
                "question_map") + tuple(step[0] + "_" for step in SWEEP_STEPS)
    events = [s for s in output.splitlines() if s.startswith(prefixes)]
    replay = ["Answer replay actor 2 rank 153 resume 256958 answer 2 direct 1"] if actor == 2 else []
    require(len(events) >= 3 and events[1].startswith("room_dispatch ") and
            events[:-1] == [
                first, events[1], f"Warm roster actor {actor} lessons 18 questions 82 first 163 last 180", *warm,
                f"Actor {actor} completed lessons 19 alternatives 614 paths 633 answers 5496 errors 0",
                f"Actor {actor} repeat lessons 76 homophones 19",
                f"Subtype roster actor {actor} pairs 81 lessons 162 answers 822 first 163 last 324", *pairs,
                f"Trait lessons actor {actor} subtypes 81 groups 2 positive 1539 negative 1539 serial 162", *traits,
                f"Ratings actor {actor} recipes 81 lessons 405 answers 2052 0=4 1=2 2=0 3=8 4=16", *ratings,
                f"Trait lessons actor {actor} subtypes 81 groups 5 positive 3857 negative 3838 serial 405",
                *replay, *rated_traits,
            ], f"Missing or incomplete conversation sweep in {name}")
    topic_outcomes(actor, result, output)
    check_question_map(actor, result, events[-1])
    result.update(dispatch_measurements(actor, result['direct'], output))
    return {**result, "preparation_lessons": 18, "preparation_answers": 82,
            "subtype_pairs": 81, "subtype_lessons": 162, "subtype_answers": 822,
            "traits_positive": 1539, "traits_negative": 1539, "ratings_lessons": 405,
            "ratings_answers": 2052, "rated_traits_positive": 3857, "rated_traits_negative": 3838,
            "replayed_replies": len(replay)}


def first_roster(lines, actor):
    """Cross-check every rank against its own actor's summary."""
    count, retries, answers, first, last = FIRST_ROSTER[actor]
    seen_retries = seen_answers = 0
    previous = first + 1
    for rank in range(count):
        row = re.fullmatch(r"(\d+)\t([1-9a-f][0-9a-f]*)\t[1-9a-f][0-9a-f]*\t[1-9]\d*\t(\d+)\t[01]\t([12])\treturned",
                           next(lines, ""))
        require(row and row[1] == str(rank), f"Missing first-answer return for actor {actor}, rank {rank}")
        topic = int(row[2], 16)
        require(topic < previous and (rank or topic == first), f"Unexpected topic for actor {actor}, rank {rank}")
        previous = topic
        seen_answers += int(row[3])
        seen_retries += row[4] == "2"
    require((previous, seen_retries, seen_answers) == (last, retries, answers),
            f"Incomplete first-answer coverage for actor {actor}")
    return count, seen_retries, seen_answers


def robo_night_calendar(lines):
    """Check all six topics of the night row after the resident lessons."""
    from datetime import date

    seasons = (0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 0)
    for month, season in enumerate(seasons, 1):
        require(next(lines, "") == (f"Robo sky month {month} season {season} directions 8 descriptions 9 "
                                    "returned 144 second 72"),
                f"Missing Robo sky reply for month {month}")
    require(next(lines, "") == "Robo midnight weather months 12 returned 24 second 12",
            "Wrong midnight season responses")
    for day in ("2024-2-29", "2024-3-1", "2026-12-31", "2027-1-1"):
        require(next(lines, "") == f"Robo midnight date {day} openings 4 endings 4 returned 32 second 16",
                f"Wrong midnight calendar responses for {day}")
    for month in (1, 3, 6, 9):
        monday = 1 + (-date(2026, month, 1).weekday()) % 7
        require(next(lines, "") == (f"Robo awake month {month} monday {monday} days 7 reasons 3 "
                                    "returned 42 second 21"),
                f"Wrong weekday or time responses for month {month}")
    require(next(lines, "") == "Robo midnight phrases 9 endings 3 advice 9 returned 36",
            "Missing midnight remarks")
    return dict(night_compass=12*8*9*2, night_weather=12*2, night_dates=4*4*4*2,
                night_awake=4*7*3*2, night_remarks=9*3, night_advice=9)


def read_calendar_decisions(actor, lines, count, *, initial=False):
    """Require one expanded transcript per original table position."""
    kind = "initial" if initial else "decisions"
    result = {}
    for i in range(count):
        match = re.fullmatch(
            rf"Calendar {kind} {actor} index {i} entry ([1-9][0-9]*) paths ([1-9][0-9]*) "
            r"direct ([0-9]+) declines ([01]) sites ([0-9]+) choices ([0-9]+) labels ([0-9]+) "
            r"expired ([0-9]+) draws ([0-9]+) lookups ([0-9]+) submitted ([0-9]+) "
            r"cancelled ([0-9]+) arrived ([0-9]+)", next(lines, ""))
        require(match and all(s == str(int(s)) for s in match.groups()),
                f"Missing calendar decisions for actor {actor}, index {i}")
        entry, paths, direct, declined, sites, choices, labels, expired, draws, lookups, edits, cancelled, arrived = (
            map(int, match.groups()))
        require(not declined or (initial and paths == 1 and not sites and not choices and not arrived),
                f"Unexpected calendar refusal for actor {actor}, index {i}")
        require(paths == direct + declined == 1 + choices - sites and edits == cancelled
                and labels >= expired and arrived <= paths
                and choices == labels + expired + draws + lookups + edits + cancelled,
                f"Inconsistent calendar decisions for actor {actor}, index {i}")
        result.update(calendar_words(i, initial=initial, declined=declined, entry=entry, paths=paths, sites=sites, arrived=arrived,
                                     labels=labels, expired=expired, draws=draws, lookups=lookups, edits=edits))
    return result


def read_calendar_interview(actor, lines):
    answer, relation, address, keyboard, asks = (
        (1, 132, 1, "none", 4), (2, 66, 3, "none", 4), (1, 132, 5, "none", 4),
        (4, 264, 7, "manual", 5), (5, 528, 7, "cancel", 4))[actor]
    require(next(lines, "") == (f"Actor {actor} first card interview row 601 answer {answer} "
                                f"relation {relation} address {address} keyboard {keyboard} asks {asks} returns 1"),
            "Missing registered friend in the calendar check")


def read_calendar_inputs(actor, lines):
    """Read each actor's independent combinations of three lessons and one interview."""
    if actor not in CALENDAR_INPUTS:
        return {}
    result = {}
    for mask in range(16):
        lessons = (mask & 7).bit_count()
        friends = mask >> 3
        answers = (0, 8, 14, 20)[lessons]
        if friends:
            read_calendar_interview(actor, lines)
        require(next(lines, "") == (f"Calendar inputs {actor} mask {mask} lessons {lessons} "
                                    f"answers {answers} friends {friends}"),
                f"Wrong calendar household {actor}/{mask}")
        for index, (entry, _) in CALENDAR_INPUTS[actor].items():
            match = re.fullmatch(
                rf"Calendar requirement {actor} index {index} entry {entry} mask {mask} "
                r"paths ([0-9]+) direct ([0-9]+) declines ([01]) sites ([0-9]+) "
                r"choices ([0-9]+) labels ([0-9]+) expired ([0-9]+)", next(lines, ""))
            require(match and all(s == str(int(s)) for s in match.groups()),
                    f"Missing calendar path at {actor}/{index}/{mask}")
            paths, direct, refused, sites, choices, labels, expired = map(int, match.groups())
            require(0 < paths == direct + refused == 1 + choices - sites and labels == 2 * expired
                    and labels + expired <= choices and max(sites, labels, direct) < 1024
                    and ((refused and not direct and not labels) or (not refused and labels)),
                    f"Invalid calendar branch at {actor}/{index}/{mask}")
            result[f"calendar_input_{index}_{mask}"] = direct | (sites << 10) | (labels << 20)
    return result


def read_calendar_selections(actor, lines):
    """The probes start with the same seed. The birthday changes its date, not the final counts."""
    _, calls, empty, capped, removed, _ = CALENDAR_SELECTORS[actor]
    result = None
    for birthday in (0x19900101, 0x19800229):
        prefix = (f"Calendar selector {actor} birthday {birthday} calls {calls} empty {empty} "
                  f"capped {capped} removed {removed} choices ")
        line = next(lines, "")
        require(line.startswith(prefix), "Missing independent calendar selection check")
        counts = line[len(prefix):]
        require(re.fullmatch(r"[1-9][0-9]*(?:[ ,][1-9][0-9]*)*", counts), "Malformed calendar choices")
        words = selector_counters(actor, [[int(n) for n in group.split(",")] for group in counts.split(" ")])
        require(result is None or words == result, "The two calendar probes diverged")
        result = words
    return result


def read_december_layers(lines):
    result = {}
    for case, body, clothes in ((0, 0, 0), (1, 60, 163), (2, 164, 163)):
        for answer in ((1, 2) if case else (1,)):
            match = re.fullmatch(rf"December layers {case} table 53 options {2 if case else 3} reply {answer} "
                                 r"body (0|[1-9][0-9]*) clothes (0|[1-9][0-9]*) returns 1", next(lines, ""))
            require(match and tuple(map(int, match.groups())) == (body, clothes),
                    "Missing selected words in Toro's December reply")
            key = f"layers_{case}_{answer}"
            result[key + "_body"], result[key + "_garment"] = map(int, match.groups())
    return result


def read_departure_song(lines):
    result = {}
    selections = ((0, 0, 0), (0, 0, 0), (77, 107, 163), (77, 107, 163), (164, 165, 163))
    for case, expected in enumerate(selections):
        eligible = case >= 2
        for answer in ((1, 2) if eligible else (1,)):
            match = re.fullmatch(rf"Departure song {case} table 88 options {2 if eligible else 3} reply {answer} "
                                 r"actions (0|[1-9][0-9]*) (0|[1-9][0-9]*) song (0|[1-9][0-9]*) returns 1",
                                 next(lines, ""))
            require(match and tuple(map(int, match.groups())) == expected, "Wrong words on the penultimate day")
            for field, value in zip(("first", "second", "song"), match.groups(), strict=True):
                result[f"song_{case}_{answer}_{field}"] = int(value)
    return result


def resident_calendar(actor, lines):
    """Match the real interview, three lessons and all later callback replies."""
    read_calendar_interview(actor, lines)
    count = CALENDAR_ROSTER[actor][0]
    paths, submitted, alternate = ((668, 1651, 1076), (404, 803, 441), (503, 1132, 621),
                                   (364, 576, 320), (327, 596, 323))[actor]
    require(next(lines, "") == (f"calendar_resident actor={actor} lessons=3 lesson_answers=20 entries={count} "
                                f"paths={paths} direct={paths} refused=0 answers={submitted} alternate={alternate}"),
            "Unexpected calendar outcome after teaching")
    night = robo_night_calendar(lines) if actor == 1 else {}
    visits = read_calendar_decisions(actor, lines, count)
    visits.update(read_calendar_decisions(actor, lines, count, initial=True))
    visits.update(read_calendar_inputs(actor, lines))
    if actor == 0:
        visits.update(read_december_layers(lines))
        visits.update(read_departure_song(lines))
    reports = 5 if actor in CALENDAR_INPUTS else 4
    mask, cells = next(lines, ""), next(lines, "")
    require(mask.startswith(f"direct_commands actor={actor} reports={reports} ") and
            cells.startswith(f"callback_outcomes actor={actor} rows={count} cells="),
            "Missing direct calendar command trace")
    return dict(resident_lessons=3, resident_answers=submitted, resident_direct=paths,
                resident_alternate=alternate, resident_callbacks=count, **night, **visits)


def dialogue_measurements(name, output):
    """Require the full ordered transcript of each room-talk-state test."""
    lines = iter(s for s in output.splitlines() if s)
    rows = []
    extra = {}

    def summary(actor, policy, entries, paths, retries, declined, answers, non_first):
        result = re.fullmatch(rf"Actor {actor} {policy}, entries {entries}, trials (\d+), direct (\d+), "
                              r"after retry (\d+), refusals (\d+), answers (\d+), non-first (\d+)", next(lines, ""))
        expected = (paths, paths - retries - declined, retries, declined, answers, non_first)
        require(result and tuple(map(int, result.groups())) == expected,
                f"Incomplete dialogue coverage in {name} for actor {actor}, policy {policy}")
        rows.append(expected)

    if name == "game-room-talk-roster":
        for actor in range(len(TALK_ACTORS)):
            count, retries, answers = first_roster(lines, actor)
            summary(actor, "first", count, count, retries, 0, answers, 0)
    else:
        test = re.fullmatch(r"game-([a-z]+)-(invitation-answers|answers|catalog|quiz-zero|quiz-seeded)", name)
        require(test and test[1] in TALK_ACTORS, f"Unknown dialogue test {name}")
        actor, mode = TALK_ACTORS.index(test[1]), test[2]
        if mode == "invitation-answers":
            if actor in (0, 3, 4):
                prompts = 2 if actor == 0 else 1
                dates = [(2026, m, d) for m in range(1, 13) for d in (9, 10, 20, 21)]
                dates += [(2024, 2, 29), (2026, 2, 28), (2026, 3, 1), (2026, 12, 31)]
                for year, month, day in dates:
                    require(next(lines, "") == (
                        f"Calendar date {year}-{month}-{day} prompts {prompts} answers {2*prompts} returned {2*prompts}"),
                        f"Incomplete date questions in {name}")
            if actor == 0:
                for hour in range(24):
                    minute = (0, 7, 59)[hour % 3]
                    require(next(lines, "") == (
                        f"Clock {hour} minute {minute} answers 78 returned 58"),
                        f"Incomplete Toro clock questions in {name}")
            if actor == 1:
                for hour in range(24):
                    minute = (0, 7, 59)[hour % 3]
                    require(next(lines, "") == (
                        f"Robo clock {hour} minute {minute} answers 196 returned 102"),
                        f"Incomplete Robo clock questions in {name}")
            if actor == 3:
                for hour in range(24):
                    minute = (0, 7, 59)[hour % 3]
                    wrapped = 2*sum(hour+delta >= 24 for delta in (3, 4, 5, 6))
                    require(next(lines, "") == (
                        f"Inu clock {hour} minute {minute} wrapped {wrapped} answers 8 returned 8"),
                        f"Incomplete Inu clock estimates in {name}")
            if actor in (0, 1):
                keys, visits = 14, 8
                for month in range(1, 13):
                    require(next(lines, "") == (
                        f"Calendar actor {actor} month {month} season {month%12//3} answers {keys} returned {visits}"),
                        f"Incomplete seasonal conversation in {name}")
            if actor == 0:
                for gender, detail in enumerate((18, 34)):
                    require(next(lines, "") == (
                        "Trait lessons actor 0 subtypes 1 groups 1 positive 19 negative 0 serial 1"),
                        f"Incomplete Toro traits in {name}")
                    require(next(lines, "") == (
                        f"Toro action profile {gender} detail {detail} row 163 field 1 answers 8 returned 4"),
                        f"Missing Toro action question in {name}")
                require(next(lines, "") == (
                    "Toro free time replies 2 prep 12 answers 32 editor words 4 cancelled 2 returned 6"),
                    f"Missing Toro free time replies in {name}")
                require(next(lines, "") == (
                    "Toro lottery greetings 3 draws 100 gap returns 99 retries 1 slot 1 notes 6 answers 31 returned 7"),
                    f"Missing lottery repeat or purchase note in {name}")
                # The local game follows lessons. Keep these paths distinct
                # from the cold invitation tree at the eight original draws.
                rounds = (("empty-pool", "891a4"), ("reply", "88cee"), ("reply-n", "88ca0"),
                          ("wrong-initial", "88f4d"), ("player-n", "89102"), ("wrong-pool", "891a4"),
                          ("decline", "88dac"), ("cancel", "3f59"), ("used", "891a4"))
                moves = entries = replies = 0
                for game, outcome in rounds:
                    answers = 2 if game == "decline" else 3 if game == "cancel" else 10
                    editor = int(game != "decline")
                    reply = 164 if game in ("reply", "reply-n") else 0
                    require(next(lines, "") == f"Local chain {game} answers {answers} editor {editor} "
                            f"opening {editor} reply {reply} outcome {outcome} restored 1 returned 1",
                            f"Missing completed local word game {game} in {name}")
                    moves += answers
                    entries += editor
                    replies += bool(reply)
                require(next(lines, "") == (
                    "Toro endings changed 4 revisits 40 initial 4 answers 120 cancel 4 retry 4 returned 48"),
                    f"Incomplete repeat speech checks in {name}")
                extra = {"chain_rounds": len(rounds), "chain_answers": moves, "chain_editors": entries,
                         "chain_replies": replies, "ending_choices": 4, "ending_revisits": 40,
                         "ending_resets": 4, "ending_answers": 120, "ending_returns": 48,
                         "action_words": 2, "action_traits": 38, "action_answers": 16, "action_returns": 8}
            elif actor == 1:
                for gender, predicate in enumerate((0x49ba, 0x499c)):
                    require(next(lines, "") == (
                        "Trait lessons actor 1 subtypes 1 groups 1 positive 19 negative 0 serial 1"),
                        f"Incomplete Robo traits in {name}")
                    require(next(lines, "") == (
                        f"Robo comparison profile {gender} filter {predicate} row 163 field 13 answers 2 returned 2"),
                        f"Missing Robo profile question in {name}")
                for gender in range(2):
                    require(next(lines, "") == (
                        f"Robo show person {gender} answers 13/19 title 164 learned 165 returned 2"),
                        f"Missing Robo show question or activity in {name}")
                for mode, (row, lesson_keys, count) in enumerate(((-1, 8, 1), (-1, 14, 2), (164, 14, 2), (163, 6, 1))):
                    require(next(lines, "") == (
                        f"Trait lessons actor 1 subtypes {count} groups 1 positive {19 * count} negative 0 serial {count}"),
                        f"Missing Robo puzzle preparation in {name}")
                    require(next(lines, "") == (
                        f"Robo puzzle variant {mode} lesson answers {lesson_keys} row {row} answers 9 extra 3 returned 9"),
                        f"Missing Robo puzzle spelling, activity or reply in {name}")
                require(next(lines, "") == (
                    "Robo news returned 248 selected 246 stories 63 phrases 216 previous 124 fallback 2"),
                    f"Incomplete Robo news dispatch in {name}")
                extra = {"news_shows": 248, "news_stories": 6, "news_selected": 246,
                         "news_phrases": 216, "news_previous": 124, "news_fallback": 2,
                         "show_lessons": 6, "show_answers": 38, "show_fallback": 2, "show_returns": 4,
                         "puzzle_traits": 114, "puzzle_lessons": 6, "puzzle_answers": 36, "puzzle_returns": 36,
                         "comparison_names": 2, "comparison_traits": 38, "comparison_answers": 4,
                         "comparison_returns": 4}
            elif actor == 2:
                for gender in (0, 1):
                    require(next(lines, "") == (
                        f"Monthly ranking profile {gender} lessons 40 runs 102 player 60 answers 162 places 32767 returned 102"),
                        f"Incomplete monthly ranking for profile {gender} in {name}")
                extra = {"ranking_profiles": 2, "ranking_lessons": 80, "ranking_runs": 204,
                         "ranking_appearances": 120, "ranking_answers": 324}
                for month in range(1, 13):
                    count = 4 if 6 <= month <= 8 else 5
                    require(next(lines, "") == (
                        f"Season month {month} phrases {count} answers {2*count} returned {2*count}"),
                        f"Missing or incomplete seasonal visit for month {month} in {name}")
                    require(next(lines, "") == (
                        f"Usagi month {month} season {month%12//3} lines 2 answers 0 returned 1"),
                        f"Incomplete seasonal account for month {month} in {name}")
                extra.update(season_lines=24, season_accounts=12)
                extra.update(season_months=12, season_phrases=14, season_answers=114, season_returns=114)
                require(next(lines, "") == (
                    "Usagi showplace answers 3 row 163 queued 1 phrases 7 introductions 2 returned 14"),
                    f"Incomplete queued show invitation in {name}")
                extra.update(showplace_lesson=1, showplace_phrases=7, showplace_intros=2, showplace_returns=14)
                require(next(lines, "") == "Usagi editors topics 5 returns 17 answers 82 learned 15 notes 12",
                        f"Missing Usagi editor answers, lessons or saved notes in {name}")
                extra.update(editor_topics=5, editor_returns=17, editor_answers=82, editor_words=15, editor_notes=12)
                for topic, prefixes, bound in ((472, (None,), 6), (372, range(5), 2)):
                    for prefix in prefixes:
                        trial = "" if prefix is None else f" prefix {prefix}"
                        for pick in range(bound):
                            for reply in range(2):
                                require(next(lines, "") == (
                                    f"Stored draw actor 2 topic {topic}{trial} pick {pick} reply {reply} "
                                    f"arms {pick+1} {pick+1} rejected {1 if prefix is None else 2} returned 1"),
                                    f"Missing paired draw, reply or range check in {name}")
                extra.update(stored_pairs=2, stored_returns=32, stored_arms=64, stored_refusals=52)
                for gender, predicate in enumerate((0x52c3, 0x52b1)):
                    require(next(lines, "") == (
                        f"Usagi jobs profile {gender} answers 12 rows 163/164 filter {predicate} returned 1"),
                        f"Incomplete occupation story for profile {gender} in {name}")
                extra.update(job_profiles=2, job_lessons=4, job_answers=24, job_returns=2)
                for row in (-1, 163):
                    for gender in (0, 1):
                        if row == 163:
                            require(next(lines, "") == (
                                f"Comparison lesson profile {gender} answers 9 returned 1"),
                                f"Missing Usagi name lesson in {name}")
                        require(next(lines, "") == (
                            f"Usagi comparison profile {gender} word {row} answers 8 returned 8"),
                            f"Wrong profile, name or reply in {name}")
                extra.update(comparison_profiles=2, comparison_lessons=2, comparison_lesson_answers=18,
                             comparison_returns=32, comparison_names=8)
            elif actor == 3:
                for year, ages in ((2016, (9, 10, 10)), (2006, (19, 20, 20)),
                                   (1980, (45, 46, 46)), (1926, (99, 100, 100))):
                    for day, age in zip((20, 19, 18), ages):
                        guesses = 1 if age < 10 else 6
                        require(next(lines, "") == (
                            f"Inu birthday {year}-11-{day} age {age} guesses {guesses} "
                            f"answers {4*guesses+1} refused 1 returned {2*guesses+1}"),
                            f"Missing birthday or age comparison in {name}")
                require(next(lines, "") == (
                    "Inu paired topics 6 reactions 3 closings 12 entries 414 answers 1710 returned 207"),
                    f"Missing paired Inu lessons in {name}")
                require(next(lines, "") == (
                    "Inu places 3 greetings 3 endings 20 numbers 6 answers 8 references 162 returned 147"),
                    f"Missing Inu place stories in {name}")
                require(next(lines, "") == "Inu market anonymous 3 named 3",
                        f"Missing the named or anonymous market in {name}")
                require(next(lines, "") == (
                    "Inu station lessons 3 gap 100 titles 16 program draws 5 answers 14 returned 24"),
                    f"Missing Inu station conversations in {name}")
                for gender in range(2):
                    require(next(lines, "") == (
                        f"Inu profile {gender} topics 11 lessons 6 queued 4 answers 35 returned 15"),
                        f"Missing Inu profile questions in {name}")
                extra = {"age_profiles": 12, "age_guesses": 67, "age_answers": 280,
                         "age_refusals": 12, "age_returns": 146, "paired_topics": 6, "paired_closings": 12,
                         "paired_entries": 414, "paired_answers": 1710, "paired_returns": 207,
                         "profile_topics": 11, "profile_lessons": 12, "profile_queued": 8,
                         "profile_answers": 70, "profile_returns": 30, "place_lessons": 3,
                         "place_endings": 20, "place_references": 162, "place_returns": 147,
                         "station_draws": 100, "station_titles": 16, "station_answers": 14,
                         "station_returns": 24, "market_named": 3, "market_anonymous": 3}
            elif actor == 4:
                for gender in range(2):
                    require(next(lines, "") == (
                        f"Kaeru player {gender} friends 2 row {163+gender} names {2-gender} "
                        f"literals {1+gender} answers 14 returned 3"), f"Missing Kaeru friend name in {name}")
                require(next(lines, "") == "Kaeru condiments labels 3 rejected 3 defaults 0 returned 3",
                        f"Unexpected Kaeru condiment selection in {name}")
                require(next(lines, "") == (
                    "Kaeru TV lessons 2 titles 6 followups 18 names 48 answers 20 returned 20"),
                    f"Missing Kaeru television replies in {name}")
                require(next(lines, "") == (
                    "Kaeru area lessons 2 queued 2 classified 2 revisits 2 new 3 known 4 dishes 3 answers 29 returned 13"),
                    f"Missing Kaeru town recognition or specialty in {name}")
                require(next(lines, "") == (
                    "Kaeru restaurant ratings 2 draws 200 revisits 2 answers 5 returned 5"),
                    f"Missing restaurant repeat in {name}")
                for city, country in ((163, 164), (164, 163)):
                    require(next(lines, "") == (
                        "Trait lessons actor 4 subtypes 2 groups 1 positive 38 negative 0 serial 2"),
                        f"Incomplete Kaeru place lessons in {name}")
                    require(next(lines, "") == "Kaeru gap draws 100 returns 99 retries 1",
                            f"Missing place question cooldown in {name}")
                    require(next(lines, "") == (
                        f"Kaeru places city {city} country {country} lesson answers 10 classifications 2 comparisons 3"),
                        f"Missing city and country comparisons in {name}")
                    require(next(lines, "") == (
                        f"Kaeru neighbors city {city} answers 16 learned 6 returned 4"),
                        f"Incomplete Kaeru neighbor words in {name}")
                # The second invitation uses the first match's new move before
                # the repeated name is rejected. Each pair owns one vocabulary.
                for side, first, guard, count in (("win", 12, 1, 5), ("loss", 14, 0, 3)):
                    for again in (0, 1):
                        require(next(lines, "") == (
                            f"Battle {side} match {1+again} answers {first+again} editors {1+again} "
                            f"repeated {again} row {163+again} reused {count*again} guard {guard*(1+again)} returned 1"),
                            f"Missing completed {side} match {1+again} in {name}")
                extra = {"battle_matches": 4, "battle_answers": 54, "battle_editors": 6,
                         "battle_duplicates": 2, "battle_reuses": 8,
                         "place_words": 4, "place_traits": 76, "place_draws": 200, "place_intervening": 198,
                         "place_classifications": 4, "place_comparisons": 6,
                         "neighbor_lessons": 6, "neighbor_answers": 32, "neighbor_substitutions": 12,
                         "neighbor_returns": 8, "television_lessons": 2, "television_titles": 6,
                         "television_replies": 18, "television_names": 48, "television_answers": 20,
                         "television_returns": 20, "area_lessons": 2, "area_classifications": 2,
                         "area_revisits": 2, "area_new": 3, "area_known": 4, "area_dishes": 3,
                         "area_answers": 29, "area_returns": 13, "restaurant_ratings": 2,
                         "restaurant_draws": 200, "restaurant_revisits": 2, "restaurant_returns": 5,
                         "friend_names": 3, "friend_literals": 3, "friend_answers": 28, "friend_returns": 6,
                         "condiment_labels": 3, "condiment_rejected": 3, "condiment_returns": 3}
            if actor in (0, 1):
                extra.update(calendar_months=12, calendar_answers=keys*12, calendar_returns=visits*12)
            if actor in (0, 3, 4):
                extra.update(date_profiles=52, date_prompts=52*prompts, date_answers=104*prompts,
                             date_returns=104*prompts)
            if actor == 0:
                extra.update(lottery_returns=7, lottery_greetings=3, lottery_draws=100,
                             lottery_intervening=99, lottery_notes=6, lottery_answers=31)
                extra.update(free_time_preparation=12, free_time_answers=32, free_time_lessons=4,
                             free_time_cancels=2, free_time_returns=6)
                extra.update(clock_hours=24, clock_answers=1872, clock_returns=1392)
            if actor == 1:
                extra.update(clock_hours=24, clock_answers=4704, clock_returns=2448)
            if actor == 3:
                extra.update(clock_hours=24, clock_answers=192, clock_returns=192, clock_rollovers=36)
            # CheckInvitations exhausts every answer prefix at eight fixed draws.
            expected = ((16, 16, 10, 0), (24, 40, 27, 0), (22, 34, 18, 0),
                        (50, 100, 104, 0), (63200, 692104, 62, 24300))[actor]
            result = re.fullmatch(rf"Actor {actor} invitation paths (\d+) errors 0 accepted answers (\d+) "
                                  r"messages (\d+) editors (\d+)", next(lines, ""))
            require(result and tuple(map(int, result.groups())) == expected and next(lines, None) is None,
                    f"Missing or inconsistent invitation paths for {name}")
            return {**dict(zip(("paths", "answers", "messages", "editors"), expected)), **extra}
        if mode.startswith("quiz-"):
            require(actor == 2, f"Unexpected quiz actor in {name}")
            # Each quiz has one decline. Every accepted sequence also answers
            # the invitation, then plays the product of the remaining BI 21 menus.
            paths = answers = non_first = 0
            for pc, choices in (("1ccab", (2,) * 13 + (3, 3, 4)), ("1c62b", (2,) * 11 + (3,))):
                accepted = math.prod(choices)
                require(next(lines, "") == f"Quiz {pc}, complete paths {accepted + 1}",
                        f"Missing complete quiz {pc} for {name}")
                paths += accepted + 1
                answers += accepted * (1 + len(choices)) + 1
                non_first += sum(accepted - accepted // n for n in choices) + 1
            summary(actor, mode.split("-")[1], 2, paths, 0, 0, answers, non_first)
        elif mode == "answers":
            for policy, sample in zip(("zero", "seeded"), ALTERNATE_ROSTER[actor]):
                paths, retries, answers, non_first = sample
                summary(actor, policy, FIRST_ROSTER[actor][0], paths, retries, 0, answers, non_first)
        else:
            topics, returns, zero, seeded = CALENDAR_ROSTER[actor]
            checks = (14 + 24) * 4 * 32
            if actor == 0:
                shown = retries = 0
                for rank in (846, 847):
                    for day, minute in ((2, 1439), (3, 0), (3, 1439), (5, 0), (12, 0)):
                        visible = int(day >= 3)
                        require(next(lines, "") == (
                            f"Elapsed rank {rank} day {day} minute {minute} draws {2-visible} "
                            f"shown {visible} labels {1+visible}"), f"Missing elapsed day for rank {rank}")
                        shown += visible
                        retries += 1 - visible
                extra.update(elapsed_messages=shown, elapsed_retries=retries)
            require(next(lines, "") == f"Stay calendar checks {checks}, penultimate callback returns {returns}",
                    f"Missing stay calendar checks for {name}")
            extra.update(topics=topics, calendar_checks=checks, penultimate_returns=returns)
            for policy, sample in (("zero", zero), ("seeded", seeded)):
                paths, declined, answers, non_first = sample
                summary(actor, policy, topics, paths, 0, declined, answers, non_first)
                if actor == 0:
                    suffix = ("Suffix outputs 3, cancelled 20, retry menus 120, split words 0" if policy == "zero" else
                              "Suffix outputs 4, cancelled 0, retry menus 180, split words 4")
                    require(next(lines, "") == suffix, f"Missing Toro suffix checks for {policy}")
            # Keep older two-policy transcripts readable. Joining the
            # procedure grid additionally requires the resident transcript.
            trailing = list(lines)
            if trailing:
                lines = iter(trailing)
                extra.update(resident_calendar(actor, lines))
                extra.update(read_calendar_selections(actor, lines))
    require(next(lines, None) is None, f"Unexpected or repeated dialogue result for {name}")
    keys = ("paths", "direct", "retries", "declined", "answers", "non_first")
    return {**dict(zip(keys, map(sum, zip(*rows)))), **extra}


def lookup_measurements(output):
    """Check all six word checks and the third-draw controls in driver order."""
    rows = [s for s in output.splitlines() if s.startswith(("Starting lookup", "Restored Inu final"))]
    expected, fields = [], {}
    for actor, rank, count in STOCK_LOOKUPS:
        for reset in (0, 1):
            expected.append(f"Starting lookup actor {actor} rank {rank} words {count} reset {reset} "
                            f"direct {reset} declines {1-reset} accepted 1 returned 1")
            fields[f"lookup_repeat_{actor}_{rank}_{reset}"] = reset
    for partner in (14, 34):
        for bit, rank in enumerate(INU_HISTORY_RANKS):
            # 479 has already gone, then 261. Only the second removal
            # can shift a position in this set of eight candidates.
            slot = rank - int(rank > 261)
            for mode in (0, 1, 2):
                backup = int(mode == 1)
                expected.append(f"Restored Inu final partner {partner} bit {bit} mode {mode} rank {rank} "
                                f"slot {slot} declines {2+backup} accepted {1-backup} backup {backup} returned 1")
                fields[f"lookup_third_{partner}_{rank}_{mode}"] = backup
    require(rows == expected, "Wrong word reuse or third-draw transcript")
    return fields


def topic_conditions(output):
    """Check selected returns and controls separately, in callback order."""
    # Actor, roster rank, context, number of explored paths, successful returns.
    expected = [(0, 26, 0, 131, 0), (0, 26, 1, 51, 51), (1, 272, 0, 37, 0),
                (1, 272, 1, 33, 33), (2, 4, 1, 27, 27),
                (3, 479, 4, 31, 0), (3, 479, 5, 68, 68),
                (4, 4, 0, 85, 0), (4, 4, 1, 76, 76)]
    for months, counts in [((6, 7, 9, 10), {409: 51, 412: 26, 417: 21, 418: 32, 421: 32, 427: 21}),
                           ((11, 12, 2, 3), {419: 21, 420: 21})]:
        for month in months:
            for rank, paths in counts.items():
                direct = paths if month in months[1:3] else 0
                expected.append((4, rank, month, direct or 85, direct))
    lines = [s for s in output.splitlines()
             if s.startswith(("topic_condition", "robo_catalog", "topic_retry", "topic_repeat"))]
    # The exit checks precede a specific condition, even when two residents
    # use the same test state. Keep them attached to their own actor and rank.
    late = {
        (0, 26, 0): [("day=1", 847, 846, 26)],
        (1, 272, 0): [("day=1", 268, 267, 266)],
        (2, 4, 1): [("history=490", 236, 235, 234)],
        (3, 479, 4): [("partner=14", 479, 261, None), ("partner=34", 479, 261, None)],
        (4, 409, 6): [("month=6", 417, 412, 409)],
    }
    ordered = []
    endings = [[0, 0, 0, 0] for _ in TALK_ACTORS]
    for actor, rank, state, paths, direct in expected:
        at = actor, rank, state
        if at == (1, 272, 1):
            ordered.append("robo_catalog row=43 visits=17 answers=22")
        if at == (2, 4, 1):
            ordered.append("topic_repeat actor=2 history=490 flags=448 first=236 second=0 "
                           "declines=1 accepted=1 returned=1")
            endings[actor][1] += 1
        for context, one, two, last in late.get(at, ()):
            prefix = f"topic_retry actor={actor} {context} first={one} second={two} last="
            ordered.append(prefix + "0 declines=2 accepted=1 fallback=0 returned=1")
            endings[actor][2] += 1
            if last is not None:
                ordered.append(prefix + f"{last} declines=3 accepted=0 fallback=1 returned=1")
                endings[actor][3] += 1
        ordered.append(f"topic_condition actor={actor} rank={rank} state={state} paths={paths} "
                       f"direct={direct} errors=0 accepted={paths} retries={paths-direct} "
                       f"declines={paths-direct} fallback=0")
        endings[actor][0] += direct
        endings[actor][1] += paths-direct
    require(len(lines) == len(ordered), "Unexpected number of gated topics")
    for index, (actual, wanted) in enumerate(zip(lines, ordered, strict=True)):
        require(actual == wanted, f"Unexpected topic return at row {index}, expected {wanted}")
    paths = sum(row[3] for row in expected)
    direct, second, third, backup = map(sum, zip(*endings, strict=True))
    by_actor = {f"draw_exit_{actor}_{i}": value
                for actor, row in zip(TALK_ACTORS, endings, strict=True) for i, value in enumerate(row)}
    return dict(cases=len(expected), paths=paths, direct=direct, controls=paths-direct,
                entries=len({row[:2] for row in expected}), catalog_visits=17,
                second_choices=second, third_choices=third, backup_returns=backup,
                retry_draws=second+2*(third+backup), declined_topics=second+2*third+3*backup,
                returned_contacts=direct+second+third+backup, **by_actor)


def pack_cues(role, actor, states, alphabet):
    return {f"cue_grid_{role}_{actor}_{offset//16}":
            sum(alphabet.index(c) << (3*bit) for bit, c in enumerate(states[offset:offset+16]))
            for offset in range(0, len(states), 16)}


def cue_sources(output):
    lines = [s for s in output.splitlines() if s.startswith("Sound plan")]
    require(len(lines) == len(CUE_BANKS), "Missing source sound bank")
    data = {}
    for actor, line in enumerate(lines):
        states = line.partition("states=")[2]
        require(line == cue_plan_line(actor, states), "Wrong motion sound source")
        data.update(pack_cues("plan", actor, states, CUE_SOURCE))
    cue_plan_digest(lines)
    return data


def cue_commands(output):
    lines = [s for s in output.splitlines() if s.startswith("Command cues")]
    roles = [(actor, role) for actor in range(len(CUE_BANKS)) for role in cue_roles(actor)]
    require(len(lines) == len(roles), "Missing motion sound exercises")
    data = {}
    for line, (actor, role) in zip(lines, roles):
        count = sum(CUE_BANKS[actor][3:6])
        m = re.fullmatch(rf"Command cues {role} {actor} events=([1-9]\d*) last=(\d+) off_grid=(\d+) "
                         rf"blend=(\d+) restarts=(\d+) states=([{CUE_HITS}]{{{count}}})", line)
        require(m, "Unexpected motion sound exercise or bank")
        events, last, between, blends, restarts = map(int, m.groups()[:5])
        states = m[6]
        require(max(last, between) <= events and states.count("X") == CUE_BANKS[actor][5] and
                0 < states.count("1") + 2*states.count("R") <= events and
                (states.count("R") or events == states.count("1")), "Inconsistent sound exercise counts")
        for key, n in zip(("events", "last", "off_grid", "blend", "restarts"),
                          (events, last, between, blends, restarts)):
            data[f"cue_{key}_{role}_{actor}"] = n
        data.update(pack_cues(role, actor, states, CUE_HITS))
    return data


def cue_stream(output, playback):
    lines = [s for s in output.splitlines() if s.startswith(("Actor sounds", "Actor playback"))]
    require(len(lines) == 1+int(playback), "Missing or duplicate actor sound stream")
    m = re.fullmatch(r"Actor sounds runs=([1-9]\d*) updates=([1-9]\d*) events=([1-9]\d*) sha256=([0-9a-f]{64})", lines[0])
    require(m, "Invalid actor sound stream")
    data = dict(cue_runs=int(m[1]), cue_updates=int(m[2]), cue_events=int(m[3]))
    for i in range(8):
        data[f"cue_hash_{i}"] = int(m[4][8*i:8*(i+1)], 16)
    if playback:
        m = re.fullmatch(r"Actor playback started=(\d+) missing=(\d+) overlaps=(\d+) peak=(\d+) "
                         r"reused=(\d+) frames=(\d+)", lines[1])
        require(m, "Invalid actor playback statistics")
        numbers = tuple(map(int, m.groups()))
        started, missing, overlaps, peak, reused, frames = numbers
        require(started+missing == data["cue_events"] and peak > 1 and reused+peak == started and
                0 < overlaps < started < frames, "Invalid motion playback or slot reuse")
        for key, n in zip(("started", "missing", "overlaps", "peak", "reused", "frames"), numbers):
            data["cue_"+key] = n
    return data


def cue_pose_measurements(output):
    lines = [s for s in output.splitlines() if s.startswith("First-pass")]
    ordered = []
    for actor in range(5):
        for cycle in range(2):
            for cmd, release, frames in ((37, 18, "13"), (44, 26, "15" if actor == 1 else "10 26"),
                                         (49, 22, "17" if actor == 3 else "13")):
                ordered.append(f"First-pass actor {actor} command {cmd} round {cycle} release {release} sounds {frames}")
    require(lines == ordered+["First-pass poses 30 events 38 wrong 0"], "Missing first-pass sound or wrong tick")
    return dict(cue_poses=len(ordered), cue_pose_events=38)


def command_measurements(output, observed):
    prefix = "Command run " if observed else "Command plan "
    alphabet = ASC_EXECUTION if observed else ASC_ALPHABET
    lines = [line for line in output.splitlines() if line.startswith(prefix.rstrip())]
    require(len(lines) == 6, "Expected six ASC banks")
    totals = {}
    counts = dict(commands=0, loops=0, transfers=0)
    for actor, line in enumerate(lines):
        timing = r"steps=([1-9]\d*) longest=([1-9]\d*) " if observed else ""
        match = re.fullmatch(rf"{prefix}{actor} {timing}states=([{alphabet}]{{{ASC_ENTRIES}}})", line)
        require(match, "Bad command list or actor ID")
        states = match.groups()[-1]
        if observed:
            totals[f"asc_updates_{actor}"] = int(match[1])
            totals[f"asc_longest_{actor}"] = int(match[2])
            counts["commands"] += ASC_ENTRIES-states.count(".")-states.count("G")
            if "G" in states:
                counts["guarded"] = counts.get("guarded", 0) + states.count("G")
            counts["loops"] += states.count("R")
            counts["transfers"] += states.count("T")
        for offset in range(0, ASC_ENTRIES, 16):
            totals[f"asc_grid_{actor}_{offset//16}"] = sum(
                alphabet.index(code) << (3*i) for i, code in enumerate(states[offset:offset+16]))
    if observed:
        totals.update(counts)
    return totals


def motion_source_measurements(output):
    require([s for s in output.splitlines() if s.startswith("Motion cue ")] == ["Motion " + MOTION_CUES],
            "Unexpected sound keys in source motions")
    rows = [s for s in output.splitlines() if s.startswith(("Motion bank", "Motion inventory"))]
    require(len(rows) == 7, "Missing actor bank or effect inventory")
    for actor, row in enumerate(rows[:-1]):
        normal = [89, 90, 263, 264] if actor < 5 else [255, 257, 258]
        test = [1062, 1063, 1263] if actor < 5 else [1264, 1266, 1267]
        if actor in (0, 1):
            normal.extend((510, 540))
            test.append(1193)
        if actor in (1, 4):
            normal.extend((902, 903, 1023, 1024))
            test.extend((1202 if actor == 1 else 1203, 1205))
        require(row == f"Motion bank {actor} commands " + ",".join(map(str, normal)) +
                " isolated " + ",".join(map(str, sorted(test))), "Actor effects do not match the two exercise sets")
    totals = {"clips": 1072, "commands": 7764, "direct": 35, "effects": 24, "files": 1083,
              "keys": 25, "textures": 119}
    require(rows[-1] == "Motion inventory " + " ".join(f"{key}={value}" for key, value in totals.items()),
            "Unexpected source or shipping motion inventory")
    return dict(totals, dak_commands=1860, dak_past_end=4)


def motion_sequence_measurements(output):
    # Each ASC89 hands off to 90 with the old EF9 still active. Count both
    # commands, but only one sequence. The interrupt cases use the same ASCs.
    required = {(a, cmd, 0): count for a in range(5) for cmd, count in ((89, 3), (263, 1), (264, 1))}
    required.update({(a, 510, 0): 8 for a in (0, 1)})
    required.update({(a, 540, stop): 1-stop for a in (0, 1) for stop in (0, 1)})
    required.update({(a, cmd, stop): 2 for a in (1, 4) for cmd in (902, 903, 1023, 1024) for stop in (0, 1)})
    required.update({(5, 255, 0): 2, (5, 257, 0): 1, (5, 258, 0): 1})
    rows = [s for s in output.splitlines() if s.startswith("Motion sequence")]
    require(len(rows) == len(required)+1 and
            rows[-1] == "Motion sequences: commands=35 sequences=40 exits=10 keys=79 retired=79",
            "Incomplete motion sequence run")
    lengths = {}
    overlaps = 0
    for line in rows[:-1]:
        fields = re.fullmatch(r"Motion sequence: actor=(\d) command=(\d+) exit=([01]) keys=(\d+) "
                              r"retired=(\d+) peak=(\d+) frames=([1-9]\d*)", line)
        require(fields, "Invalid motion sequence")
        actor, cmd, stop, count, retired, peak, duration = map(int, fields.groups())
        key = actor, cmd, stop
        require(key not in lengths and count == retired == required.get(key), "Wrong motion sequence or key count")
        require(peak == (2 if cmd in (89, 510, 255) else int(count > 0)) and duration <= 2500,
                "Invalid actor effect overlap or duration")
        overlaps += peak == 2
        lengths[key] = duration
    for (actor, cmd, stop), duration in lengths.items():
        if stop:
            require(duration < lengths[actor, cmd, 0], "Interrupt missed the cleanup path")
    return {"shipping_commands": 35, "sequences": len(lengths), "interrupts": sum(s for a, c, s in lengths),
            "sequence_effects": sum(required.values()), "overlaps": overlaps}


def motion_clip_measurements(output):
    rows = [s for s in output.splitlines() if s.startswith(("actor=", "Motion clips:"))]
    expected = {(a, cmd): (kind, 1) for a in range(5) for cmd, kind in ((1062, 9), (1063, 1), (1263, 4))}
    expected.update({(a, 1193): (2, 1) for a in (0, 1)})
    expected.update({(1, 1202): (4, 1), (1, 1205): (4, 1), (4, 1203): (3, 1), (4, 1205): (3, 1),
                     (5, 1264): (3, 2), (5, 1266): (3, 1), (5, 1267): (3, 1)})
    require(len(rows) == len(expected)+1 and rows[-1] == "Motion clips: entries=24 keys=25 terminal=2",
            "Incomplete DAK clip coverage")
    keys = 0
    for line, ((actor, cmd), (kind, count)) in zip(rows[:-1], sorted(expected.items()), strict=True):
        require(re.fullmatch(rf"actor={actor} asc={cmd} effect={kind} instances={count} retired={count} "
                             r"visible_pixel_samples=[1-9]\d*", line), "Wrong DAK effect or lifetime")
        keys += count
    return {"actors": 6, "isolated_clips": len(expected), "timed_keys": keys, "terminal_keys": 2,
            "rendered": keys, "retired": keys}


# SHA-256 of each original dictionary's marked row 1 spelling, in actor order.
STOCK_WORD_HASH = {
    0: "eda236e2b85a907982f014e0615d3e5e7709c1c81e626d055d08d22ecdbd6e5e",
    1: "f3985cd417ef1873f85741d882f1248c035c6534c9b173955676fb0a8abe5133",
    2: "e3c3b16a630a4d75fa6f1771d33232bfca6050c96df568ec16e7aca05b9d7aee",
    3: "453e72d9b2d710e03090bb2524cf5e1c754c11f41c027d7320a9a71622aaf841",
    4: "f5e2749deacc511d29b9a3f4cb89d4e4a475757db4b1f4d35be1726d5a6e9a2a",
}


def read_repeat_labels(actor, output):
    from native_verification import repeat_word_counts
    fields = repeat_word_counts(ACTORS[actor])
    rows = [line for line in output.splitlines() if line.startswith(("Learned label", "Label group", "Label check"))]
    expected = [f"Learned labels actor {actor} pairs 81 roles 101 responses 202"]
    for arm in range(18):
        kind = 1 << arm
        mask = fields[f"repeat_label_class_{kind}"]
        expected.append(f"Label group actor {actor} class {kind} pc {fields['repeat_label_pc']} matched {mask}")
    expected.append(f"Label check actor {actor} roles 101 texts 73 responses 202")
    require(rows == expected, f"Incomplete repeat labels for {ACTORS[actor]}")
    return fields


def read_species(actor, output):
    resident = ACTORS[actor]
    rows = [s for s in output.splitlines() if s.startswith(("Stock word", "Species "))]
    stock = re.fullmatch(rf"Stock word actor {actor} row 1 bytes ((?:[0-9a-f]{{2}}){{1,16}})", rows[0] if rows else "")
    require(stock and hashlib.sha256(bytes.fromhex(stock[1])).hexdigest() == STOCK_WORD_HASH[actor],
            f"Missing or incorrect species word for {resident}")
    entries = list(species_entries(resident))
    expected = []
    for case in entries:
        kind = "writer" if "store" in case else "prompt"
        expected.append(f"Species {kind} actor {actor} " +
                        " ".join(f"{key} {value}" for key, value in case.items()) + " return 1")
    replies = sum(case["lines"] != 0 for case in entries)
    expected.append(f"Species verified actor {actor} inputs {len(entries)} responses {replies}")
    require(rows[1:] == expected, f"Incomplete species transcript for {resident}")
    return species_counts(resident)


def read_lesson_replies(actor, output):
    """A pair belongs to one field store, even when two share a topic or target."""
    resident = ACTORS[actor]
    expected = []
    for case in lesson_inputs(resident):
        if case["repeat"]:
            expected.append("Lesson repeat 1 1 4")
        expected.append(f"Lesson callback actor {actor} " +
                        " ".join(f"{key} {value}" for key, value in case.items()) + " return 1")
    assignments, targets = lesson_writer_totals(resident)
    expected.append(f"Lesson writers actor {actor} assignments {assignments} "
                    f"targets {targets} inputs {2*assignments}")
    rows = [s for s in output.splitlines() if s.startswith(("Lesson callback", "Lesson repeat", "Lesson writers"))]
    require(rows == expected, f"Incomplete lesson callback transcript for {resident}")
    return lesson_reply_counts(resident)


def profile_name_log(actor, output):
    resident = ACTORS[actor]
    expected = []
    for rank, topic, callback, lines in NAME_PROMPTS.get(resident, ()):
        for row in (0, 600):
            known = topic == 0x5090B and row == 600
            second = topic == 0x3119C and row == 0
            expected.append(f"Name callback actor {actor} rank {rank} topic {topic} target {callback} row {row} "
                            f"lines {0 if row else lines} editors {1 if known else 2} answers {2 if known or second else 1} "
                            f"free {164 if topic == 0x6E801 else 163} farewell {profile_farewell(resident, rank, row)} return 1")
    found = [s for s in output.splitlines() if s.startswith("Name callback")]
    require(found == expected, f"Missing or misplaced name prompt for {resident}")
    return profile_name_counts(resident)


def town_lesson(actor, output):
    """Read the actual town lesson and, for Kaeru, both later uses and a control."""
    rows = [s for s in output.splitlines() if s.startswith(("Residence actor ", "Kaeru creature residence "))]
    replies = 2 if actor in (2, 4) else 1
    expected = [f"Residence actor {actor} town 163 class 64 detail 288 answers {replies}"]
    details = {"town_lesson_answers": replies}
    if actor == 4:
        expected.insert(0, "Kaeru creature residence 2 unregistered 1 mentions 2")
        details.update(town_creature_named=2, town_creature_skipped=1)
    require(rows == expected, "Missing or inconsistent reply about the player's town")
    return details


def sender_history(actor, output):
    """Match the five prior companions and the independent no-letter case."""
    rows = [s for s in output.splitlines() if s.startswith("sender-lessons ")]
    require(len(rows) == 6, "Expected six sender histories")
    obs = {}
    for sender, line in enumerate(rows, -1):
        prior = sender >= 0
        answer_count = 1 + (actor < 2) if prior else int(actor == 1)
        lesson = 1 if prior else 2
        require(line == f"sender-lessons actor={actor} sender={sender} greeting_answers={answer_count} "
                f"gifts=1 diaries=1 lessons=3 memo_lesson={lesson} memo_answers=2 "
                f"name_lines={3 if prior else 0} repeats=0 flags=65", "Unexpected sender or memo lesson")
        key = str(sender) if prior else "none"
        obs[f"sender_memo_{key}"] = lesson
    return obs


def trait_histories(actor, output):
    rows = [s for s in output.splitlines() if s.startswith("Trait exhaustion ")]
    require(len(rows) == (0 if actor else len(TORO_TRAIT_QUESTIONS)), "Missing or unexpected trait history")
    if actor:
        return {}
    obs = {}
    for s, (entry, *_) in zip(rows, TORO_TRAIT_QUESTIONS, strict=True):
        result = re.fullmatch(rf"Trait exhaustion rank {entry} bit (\d+) words (\d+) answers (\d+) "
                              r"draws (\d+) contacts (\d+) retry (\d+)", s)
        require(result, "Unexpected trait question or field order")
        fields = ("bit", "words", "answers", "draws", "contacts", "retry")
        obs.update((f"repeat_trait_{entry}_{k}", int(n)) for k, n in zip(fields, result.groups(), strict=True))
    return trait_expiry({"game-toro-lesson-categories": {"state": "passed", "observations": obs}})


# One digest per reader, in the sender order of the installed diary descriptors.
LETTER_ORDER = (
    "54e1e331e5dbcde3ff3be972d9a8bd588f7f6a9dc3905cf0aa24e1316354f8fa",
    "cb245fd679e6aa455c64e6eee6dc3a6fce2f27f227f3b551412656db5d6c5db6",
    "0955f79a95735154ae1ebb668e63d6360c03e67362d9fcea8b35972bb26defe8",
    "d63cf3f5ff302a91e62aa93ff057ef686783fb20b1685b0ade4b2bbc10198e75",
    "62fdfdffbd93d452781234f696c765677cf54e6787119b82abe689b2914825aa",
)


def letter_visits(name, output):
    """Match the sender, both ways to enter day four and both responses."""
    actor = name.split("-")[1]
    reader = tuple(w.lower() for w in ACTORS).index(actor)
    rows = [r for r in output.splitlines() if r.startswith(("Letter ", "After letter ", actor+" cold ", actor+" live "))]
    require(len(rows) == 101, f"Expected twenty letter visits and an outing for {actor}")
    companion = (reader+1) % 5
    # Four visits per sender. The trip follows the camera check on the first cold reply.
    trip = re.fullmatch(rf"Letter trip reader {reader} sender {companion} destination ([1-9]\d*) "
                        r"activity ([1-9]\d*) tracking 1 wide 1 tracking 1 return ([1-9]\d*) "
                        r"home_tracking 1 home_wide 1", rows.pop(20*companion+2))
    require(trip, f"Outing does not follow the expected letter to {actor}")
    place, away, home = map(int, trip.groups())
    require(place == (12, 19, 3, 16, 11)[reader] and max(away, home) <= 1294,
            f"Wrong initial destination or missing activity for {actor}")
    i = dispatches = mask = camera_paths = camera_changes = 0
    descriptors = bytearray()
    for sender in range(5):
        original = None
        for live, mode in enumerate(("cold", "live")):
            prefix = f"Letter actor {reader} {mode}"
            for option in (1, 2):
                stage, camera, receipt, route, status = rows[i:i+5]
                i += 5
                require(camera == f"After letter reader {reader} sender {sender} mode {mode} choice {option} "
                                  "hold 1 menu 0 release 0 changes 2 saves 0",
                        f"Unexpected camera or slot state after the letter to {actor}")
                camera_paths |= 1 << (4*sender + 2*live + option-1)
                camera_changes += 2
                require(re.fullmatch(
                    rf"{prefix} start=1 offer=1 options=2 accepted=2 returned=1 activity=[1-9]\d* "
                    rf"serial={live}->{live+1} untouched=1 staged=[1-9]\d*", stage),
                    f"Incomplete day-four letter, activity or staged entry for {actor}")
                match = re.fullmatch(rf"{prefix} choice {option} descriptor (\d+) saved and cold-resumed without replay",
                                     receipt)
                require(match, f"Missing restart after a letter to {actor}")
                descriptor = int(match[1])
                if original is None:
                    original = descriptor
                require(0 <= descriptor < 140 and descriptor == original, "Diary changed across letter choices")
                trace = re.fullmatch(
                    rf"Letter route reader {reader} sender {sender} mode {mode} choice {option} "
                    rf"descriptor {descriptor} dispatches ([1-9]\d*) saved 1 replay 0", route)
                require(trace and status == f"{actor} {mode} PASS", "Wrong letter sender, mode or script result")
                dispatches += int(trace[1])
                mask |= 1 << (4*sender + 2*live + option-1)
        descriptors.append(original)
    require(len(set(descriptors)) == 5 and hashlib.sha256(descriptors).hexdigest() == LETTER_ORDER[reader],
            f"Wrong diary page for a previous companion of {actor}")
    return {"letter_paths": mask, "letter_senders": len(descriptors), "letter_dispatches": dispatches,
            "letter_saves": i//5, "letter_restarts": i//5, "letter_camera_paths": camera_paths,
            "letter_camera_changes": camera_changes, "letter_camera_writes": 0,
            "letter_trip_sender": companion, "letter_trip_scene": place,
            "letter_trip_away": away, "letter_trip_home": home}


def repeated_forms(output):
    """Match both reactions to a previously unread reply and its replacement."""
    records = [line for line in output.splitlines() if line.startswith("card-retry")]
    expected = []
    for host in range(len(ACTORS)):
        for question, original, changed in ((2, 1, 2), (2, 2, 1), (4, 1, 4), (4, 4, 1)):
            for response in (1, 2):
                expected.append(
                    f"card-retry sender={(host+1)%5} recipient={host} form={question} "
                    f"previous={original} first_reaction={response} replacement={changed} "
                    f"next_reaction={3-response} visits=3,5 queues=0,0")
    require(records == expected, "Missing, reordered or incorrect repeat card exchange")
    return {"card_unread_pairs": len(records)//2, "card_replies_changed": len(records),
            "card_birthday_reversals": len(records)//2, "card_relationship_reversals": len(records)//2}


# Ordered item identities from the five local scripts. Publish only the digest.
OPENING_DRAW_DIGEST = "9d0d6c478726f1181ce0a852c23f14181359389d50b0fad784788d629264bc2f"


def opening_draws(output):
    """Check all four outcomes of each opening draw, including the first-slot release."""
    rows = [s for s in output.splitlines() if s.startswith("Opening gift")]
    require(len(rows) == 101 and rows[-1] == "Opening gifts verified against 5 resident scripts",
            "Missing opening gift script comparison")
    slots = bytearray()
    summary = {}
    i = 0
    for owner, actor in enumerate(ACTORS):
        paths = lines = 0
        for letter in range(2):
            for draw in range(5):
                for discard in range(2):
                    text = rows[i]
                    if not (letter or discard):
                        item = re.search(r" item ([0-9]{1,3}) ", text)
                        require(item and int(item[1]) < 208, "Invalid opening gift number")
                        slots.append(int(item[1]))
                    actual = slots[owner*5+draw]
                    spoken = discard * (3 if actor == "Inu" else 2)
                    require(text == (f"Opening gift actor {owner} letter {letter} draw {draw} item {actual} "
                                     f"discard {discard} lines {spoken} kept {1-discard} diary 1"),
                            f"Missing or reordered opening gift for {actor}")
                    paths |= 1 << (10*letter + 2*draw + discard)
                    lines += spoken
                    i += 1
        summary[actor.lower()+"_opening_paths"] = paths
        summary[actor.lower()+"_opening_lines"] = lines
    require(hashlib.sha256(slots).hexdigest() == OPENING_DRAW_DIGEST, "Opening gifts changed across scripts")
    return {"opening_gift_choices": len(set(slots)), **summary}


def gift_reply_measurements(output):
    """Match both reactions to a specific participant and the item they received."""
    lines = [line for line in output.splitlines() if line.startswith("Gift reply ")]
    order = ("new", "known", "alias", "renamed", "different", "absent", "single")
    items = ((113, 16), (100, 18), (114, 14), (111, 17), (98, 19))
    require(len(lines) == 5 * len(order) * 2 * 2, "Incomplete gift conversation log")
    events = iter(lines)
    results = {}
    for first in range(5):
        for history in order:
            for answer in (1, 2):
                for seat, actor in enumerate((first, (first+1) % 5)):
                    line = next(events)
                    match = re.fullmatch(
                        rf"Gift reply actor={actor} seat={seat} history={history} answer={answer} "
                        rf"match=(\d+) field=(\d+) visits=(\d+) item={items[actor][seat]} "
                        rf"reaction={answer} returned=1", line)
                    require(match, "Missing gift speaker, item, answer or room return")
                    row, field, visits = map(int, match.groups())
                    addressed = history in ("alias", "known") or (history == "single" and seat)
                    identified = addressed or history == "renamed"
                    target = (602 if history in ("alias", "renamed") else 601) if identified else 0
                    column = (13 if history == "alias" else 1) if addressed else 0
                    require((row, field, visits) == (target, column, 2 if identified else 0),
                            "Gift addressed to the wrong notebook entry")
                    key = f"{ACTORS[actor].lower()}_gift_reply_{seat}_{history}_"
                    for name, value in (("row", row), ("field", field), ("visits", visits)):
                        require(results.setdefault(key+name, value) == value, "Gift answers refer to different cards")
                    bit = 1 << (answer-1)
                    results[key+"answers"] = results.get(key+"answers", 0) | bit
    return results


def attention_measurements(output):
    # Column 0 is the clear path. For each nonzero combination of outside,
    # interrupt and lock, check an unchanged region and a change of side.
    reports = [line for line in output.splitlines() if line.startswith("Attention ")]
    order = [(actor, scene, action) for actor in range(len(ACTORS))
             for scene in (0, 12) for action in (0, 1)]
    require(len(reports) == len(order), "Missing or extra attention observations")
    fields = {}
    for (actor, scene, action), line in zip(order, reports):
        match = re.fullmatch(rf"Attention actor={actor} scene={scene} action={action} "
                             r"shown=(\d+) walk=(\d+) turn=(\d+) returned=(\d+)", line)
        require(match, "Wrong attention observation or order")
        shown, walk, turn, returned = map(int, match.groups())
        require(shown == 0x7ffe and returned == shown.bit_count() and
                not walk & turn and walk | turn == 0x7fff, "Missing attention, command or return")
        for bit in range(15):
            outside = ((bit+1)//2) & 1
            crossed = bool(bit and bit % 2 == 0)
            require(bool((walk >> bit) & 1) == (bool(outside) != crossed),
                    "Turn or approach used stale position")
        key = ACTORS[actor].lower()+"_attention_"+("roof" if scene else "home")+("_lesson_" if action else "_talk_")
        fields.update({key+"shown": shown, key+"walk": walk, key+"turn": turn, key+"returned": returned})
    return fields


def directed_measurements(output):
    """Preserve the two recipients independently, including cancellations and recovery."""
    log = iter(line for line in output.splitlines() if line.startswith("Directed "))
    fields = {}
    for actor in range(5):
        labels = {(0, 4): hashlib.sha256(b"B").hexdigest(), (1, 3): hashlib.sha256(b"C").hexdigest()}
        masks = {601: 0, 602: 0}
        for card in masks:
            for preset in range(5):
                for pair in range(4):
                    typed = int(preset == 4) + int(pair == 3)
                    prefix = f"Directed pair {actor} {card} {preset} {pair} "
                    match = re.fullmatch(prefix + r"([0-9a-f]{64}) ([0-9a-f]{64})" + f" 2 {3+typed} 21",
                                         next(log, ""))
                    require(match is not None, f"Missing question pair {prefix}")
                    # The registered text test compares every value to this actor's
                    # script. Here a repeat must agree even across recipients.
                    for bank, choice in enumerate((preset, pair)):
                        digest = match[bank+1]
                        require(labels.setdefault((bank, choice), digest) == digest,
                                f"Question wording changed for {prefix}")
                    masks[card] |= 1 << (4*preset+pair)
        for card in masks:
            for row in range(2):
                for phase in range(3):
                    require(next(log, "") == f"Directed discard {actor} {card} {row} {phase}",
                            f"Missing question cancellation for {actor}/{card}")
                    masks[card] |= 1 << (20+3*row+phase)
            require(next(log, "") == f"Directed discards {actor} {card} 2 6 51",
                    f"Incomplete cancellation controls for {actor}/{card}")
        for card in masks:
            for route in (1, 2):
                require(next(log, "") == f"Directed recovery {actor} {card} {route} 2",
                        f"Missing comparison recovery for {actor}/{card}")
                masks[card] |= 1 << (25+route)
            fields[f"directed_questions_{actor}_{card}"] = masks[card]
    require(next(log, None) is None, "Extra directed question result")
    return fields


def lesson_measurements(output):
    """Verify button order, nested labels, reservation fields and selector returns."""
    from room_outing_cases import SUBTYPE_RESULTS, subtype_cases

    log = iter(line for line in output.splitlines() if line.startswith(("Subtype ", "Lesson dispatch ")))
    labels, fields = {}, {}
    for key, actor, selector, arm, group, cases in subtype_cases():
        mask = back = 0
        rows = SUBTYPE_RESULTS[group]
        for position, (first, second, value) in enumerate(cases):
            prefix = f"{actor} {group} {first} {second}"
            for menu in ((group, 384) if rows[first] == "food" else (group,)):
                prompt = next(log, "")
                count = len(SUBTYPE_RESULTS[menu])
                match = re.fullmatch(rf"Subtype prompt {prefix} ([1-9][0-9]*) {count} ([0-9a-f]{{64}})", prompt)
                require(match and labels.setdefault((actor, menu), match.groups()) == match.groups(),
                        f"Unexpected lesson prompt for {key}")
            if value is None:
                result = "-2 0 0"
                back += 1
            else:
                result = f"163 {value[0]} {value[1]}"
            require(next(log, "") == f"Subtype return {prefix} {result}", f"Wrong lesson return for {key}")
            mask |= 1 << position
        suffix = f"{group} {len(rows)} {len(cases)} {back}"
        require(next(log, "") == f"Lesson dispatch {actor} {selector} {arm} {suffix}",
                f"Wrong lesson dispatch for {key}")
        fields[key] = mask
    require(next(log, None) is None, "Extra lesson selector results")
    return fields


def guest_profile_measurements(output):
    """Check the concrete result of each completed card path before setting its bit."""
    from native_verification import guest_profile_cases

    log = iter(line for line in output.splitlines() if line.startswith("Card reply "))
    fields = {}
    for key, name, actor, group, rank, body, width, cases in guest_profile_cases():
        mask = 0
        for position, (case, expected) in enumerate(cases):
            for path in range(width):
                line = (f"Card reply {group} actor {actor} rank {rank} case {case} path {path + 1} "
                        f"body {body} result {expected}")
                require(next(log, "") == line, f"Wrong {name} guest profile at {rank}/{case}/{path + 1}")
                mask |= 1 << (position * width + path)
        fields[key] = mask
    require(next(log, None) is None, "Extra guest profile result")
    return fields


def partner_measurements(output):
    """Verify all paths after test_room_text validates the source addresses."""
    from itertools import product

    from native_verification import guest_profile_cases

    linked = {(i, rank): str(body) for _, _, i, _, rank, body, _, _ in guest_profile_cases()}
    log = iter(line for line in output.splitlines() if line.startswith(("Partner path ", "Partner replies ")))
    result = {}
    for actor, (name, widths) in enumerate(PARTNER_WIDTHS.items()):
        bodies = set()
        masks = {1: 0, 2: 0, 4: 0}
        paths = questions = alternate = depth = 0
        for rank, width in enumerate(map(int, widths)):
            size = width.bit_length() - 1
            depth = max(size, depth)
            expected = None
            for answers in product(range(2), repeat=size):
                row = re.fullmatch(rf"Partner path actor {actor} rank {rank} body ([1-9]\d*) choices"
                                   + "".join(rf" ([1-9]\d*)/2/{pick}" for pick in answers) + " done",
                                   next(log, ""))
                require(row, f"Missing partner answer for {name} rank {rank}")
                if expected is None:
                    expected = row.groups()
                    require(expected[0] not in bodies and len(set(expected)) == size + 1,
                            f"Duplicate partner topic or question in {name}")
                    bodies.add(expected[0])
                    require(linked.get((actor, rank), expected[0]) == expected[0],
                            f"Guest profile and partner body differ for {name} rank {rank}")
                require(row.groups() == expected, f"Partner prompt changed for {name} rank {rank}")
                paths += 1
                questions += size
                alternate += sum(answers)
            masks[width] |= 1 << rank
        require(next(log, "") == (f"Partner replies actor {actor} paths {paths} questions {questions} "
                                  f"alternate {alternate} depth {depth}"), f"Wrong partner totals for {name}")
        for width, mask in masks.items():
            result[f"interview_{name.lower()}_{width}"] = mask
    require(next(log, None) is None, "Duplicate partner output")
    return result


def posture_measurements(output):
    """Report the choice made on the first unlocked sample and the separate walk trials."""
    choices = [s for s in output.splitlines() if s.startswith("Posture choice ")]
    walks = [s for s in output.splitlines() if s.startswith("Walk posture ")]
    require(len(choices) == 64 and len(walks) == 10, "Incomplete room posture checks")
    found = {}
    lines = iter(choices)
    for position in range(8):
        mask = 0
        for index, target in enumerate((0, 1, 3, 7)):
            for mode, mood in enumerate((0, 5)):
                match = re.fullmatch(
                    rf"Posture choice current={position} target={target} mood={mood} "
                    r"result=(-1|0|14[4-7]|15[0-2]) interrupt=([01])", next(lines))
                require(match, "Missing posture selection or interrupt")
                result, interrupted = map(int, match.groups())
                # Zero waits for a new pose. One returns. All ASC numbers keep their value.
                found[f"pose_{position}_{target}_{mood}"] = result if result > 0 else result+1
                mask |= interrupted << (2*index+mode)
        found[f"pose_{position}_interrupt"] = mask
    lines = iter(walks)
    for index, actor in enumerate(ACTORS):
        for target in (3, 7):
            last, count = (144, 1) if target == 3 else (145, 2)
            match = re.fullmatch(
                rf"Walk posture actor={index} target={target} moving=([1-9]\d*) "
                rf"first=144 last={last} count={count} ready={target}", next(lines))
            require(match, "Missing movement, start, or final posture")
            found[f"{actor.lower()}_walk_to_{target}"] = int(match[1])
    from native_verification import check_posture_fields
    return check_posture_fields(found)


def store_camera_measurements(output):
    from native_verification import STORE_CAMERA_FIELDS

    lines = [line for line in output.splitlines() if line.startswith("Store camera")]
    sample = len(lines) == 1 and re.fullmatch(
        r"Store camera model (\d+) serial (\d+) frame (\d+) wide (\d+) follow (\d+) back (\d+) "
        r"RGB (\d+) home (\d+) update (\d+)", lines[0])
    require(sample, "Missing store camera pair")
    return {"store_camera_"+field: int(value)
            for field, value in zip(STORE_CAMERA_FIELDS, sample.groups(), strict=True)}


def store_greeting_measurements(output):
    from native_verification import STORE_GREETING_FIELDS

    lines = [line for line in output.splitlines() if line.startswith("Store greeting")]
    sample = len(lines) == 1 and re.fullmatch(
        r"Store greeting call (\d+) shown (\d+) ink (\d+) wide (\d+) follow (\d+) messages (\d+) "
        r"answers (\d+) editors (\d+) reset (\d+) finish (\d+) activity (\d+) at (\d+) home (\d+) at (\d+)",
        lines[0])
    require(sample, "Missing store greeting pair")
    return {"store_greeting_"+field: int(value)
            for field, value in zip(STORE_GREETING_FIELDS, sample.groups(), strict=True)}


def near_walk_measurements(output):
    from native_verification import NEAR_WALK_FIELDS

    result = {}
    scenes = set()
    for line in output.splitlines():
        if line.startswith("Near walk"):
            row = re.fullmatch(r"Near walk (4|10)" + r" (\d+)" * len(NEAR_WALK_FIELDS), line)
            require(row and row[1] not in scenes, "Invalid or repeated near walk")
            scenes.add(row[1])
            for name, value in zip(NEAR_WALK_FIELDS, row.groups()[1:], strict=True):
                result[f"near_walk_{row[1]}_{name}"] = int(value)
    require(scenes == {"4", "10"} and output.splitlines().count("2/2 near walks returned home") == 1,
            "Incomplete close walks")
    return result


def outing_greeting_measurements(output):
    from native_verification import OUTING_GREETING_FIELDS

    result = {}
    keys = set()
    for line in output.splitlines():
        if line.startswith("Outing greeting"):
            row = re.fullmatch(r"Outing greeting (13|18) ([01])" + r" (\d+)" * len(OUTING_GREETING_FIELDS), line)
            require(row and row.groups()[:2] not in keys, "Invalid or repeated outing greeting")
            keys.add(row.groups()[:2])
            lens = "follow" if row[2] == "1" else "wide"
            for name, value in zip(OUTING_GREETING_FIELDS, row.groups()[2:], strict=True):
                result[f"outing_greet_{row[1]}_{lens}_{name}"] = int(value)
    require(len(keys) == 4 and output.splitlines().count("4/4 outing greetings returned home") == 1,
            "Incomplete outing greetings")
    return result


def roof_contact_measurements(output):
    rows = [line for line in output.splitlines() if
            line.startswith(("Contact ", "After contact ", "Roof contact ")) or "roof conversations returned" in line]
    require(len(rows) == 7 and rows[-1] == "2/2 roof conversations returned home",
            "Missing a roof conversation or its final return")
    fields, sides = {}, set()
    for start in (0, 3):
        dialog = re.fullmatch(r"Contact 2 topic 7d43a last [0-9a-f]+ messages (\d+) "
                              r"answers (\d+) editors (\d+) completed 1 frame (\d+)", rows[start])
        activity = re.fullmatch(r"After contact 2 activity [1-9]\d* command (\d+)", rows[start+1])
        camera = re.fullmatch(r"Roof contact (west|east) zoom (\d+) wide (\d+) x (-?\d+) "
                              r"answers (\d+) editors (\d+) home (\d+)", rows[start+2])
        require(dialog and activity and camera and camera[1] not in sides and
                (dialog[2], dialog[3]) == (camera[5], camera[6]), "Mismatched roof conversation and camera")
        side = camera[1]
        sides.add(side)
        x = int(camera[4])
        require(x < 0 if side == "west" else x > 0, "Wrong roof camera side")
        prefix = "roof_contact_"+side+"_"
        for k, value in zip(("messages", "answers", "editors", "end", "away", "zoom", "wide", "distance", "home"),
                            (*dialog.groups(), activity[1], camera[2], camera[3], abs(x), camera[7]), strict=True):
            fields[prefix+k] = int(value)
    roof_conversations({"game-out-and-back": {"state": "passed", "observations": fields}})
    return fields


def travel_measurements(name, output):
    routes = outing_routes()[name]
    lines = [line for line in output.splitlines() if line.startswith("Actor ") and " trip " in line]
    remaining = set(routes)
    result = {}
    previous = None
    for line in lines:
        match = re.fullmatch(r"Actor (\d+) trip ([12]) destination (\d+) model (\d+) RGB (\d+) ASC (\d+) "
                             r"then home ASC (\d+), activity serials (\d+) -> (\d+) -> (\d+) at update (\d+)"
                             r"(?:, (manual|automatic) return, deadline (\d+) minutes from departure)?", line)
        require(match, f"Malformed scene transfer in {name}")
        actor, trip, scene = map(int, match.groups()[:3])
        pair = actor, scene
        timed = actor != 0 or scene == 12
        mode = ("manual" if trip == 1 else "automatic") if timed else None
        require(pair in remaining and match[12] == mode and previous == (None if trip == 1 else pair),
                f"Unexpected trip for {name}")
        if trip == 1 and timed:
            previous = pair
        else:
            remaining.remove(pair)
            previous = None
        values = (*match.groups()[3:11], match[13] or "0")
        for field, value in zip(OUTING_FIELDS, values, strict=True):
            result[f"travel_{actor}_{scene}_{trip}_{field}"] = int(value)
    require(not remaining, f"Missing scene return in {name}")
    if name == "game-out-and-back":
        pan = [line for line in output.splitlines() if line.startswith("Wide roof ")]
        sample = len(pan) == 1 and re.fullmatch(
            r"Wide roof travel updates 1650 left (\d+) right (\d+) west -(\d+) east (\d+)", pan[0])
        require(sample and output.splitlines().count("15/15 destinations returned home") == 1,
                "Missing roof camera or destination list")
        for field, value in zip(("left", "right", "west", "east"), sample.groups(), strict=True):
            result["travel_roof_"+field] = int(value)
        result.update(roof_contact_measurements(output))
        result.update(store_camera_measurements(output))
        result.update(store_greeting_measurements(output))
        result.update(near_walk_measurements(output))
        result.update(outing_greeting_measurements(output))
    if name in ("game-named-outings", "game-named-outing-roofs"):
        label = "initial outing" if name == "game-named-outings" else "additional roof"
        require(output.splitlines().count(f"4/4 alternate actors passed the {label} route") == 1,
                f"Missing {label} result")
        if name == "game-named-outing-roofs":
            menus = re.findall(r"^Actor (\d+) destination 12 survived System save and cold menu$", output, re.M)
            require(menus == ["1", "2", "3", "4"], "Missing a roof after restart")
    outing_returns({name: {"state": "passed", "observations": result}})
    return result


def read_title_changes(output):
    rows = [s for s in output.splitlines() if s.startswith(("Title mount", "Title validation",
                                                            "Title slot changes", "Title clock"))]
    require(len(rows) == 10 and rows[-2:] == [
        "Title slot changes rooms 2 new 1 boot 1 menu 1 withdrawn 1",
        "Title clock earlier/equal/later, 2 changes before validation, notices=4, text pixels=2528, "
        "declined=1, character selection=1, Continue=2, empty room=1, slot unchanged before entry"],
        "Missing title slot changes, clock notice or Continue")
    counts = dict(clock_notices=4, changes_before_validation=2, text_pixels=2528,
                  cancelled_replacements=1, carousel_entries=1, continues=2, empty_rooms=1)
    for i, line in enumerate(rows[:5]):
        m = re.fullmatch(r"Title validation ([a-z]+) ([a-z]+) notices ([0-2]) reached ([a-z]+)", line)
        require(m, "Bad title validation observations")
        first, second, n, reached = m.groups()
        values = TITLE_TIMES.index(first), TITLE_TIMES.index(second), int(n), TITLE_REACHED.index(reached)
        counts.update({f"clock_{i}_{key}": val for key, val in zip(TITLE_CLOCK_FIELDS, values)})
    for i, line in enumerate(rows[5:8]):
        m = re.fullmatch(r"Title mount initial ([01]) choice ([12]) present ([01]) warnings ([01]) ([01]) room ([01])", line)
        require(m, "Bad title mount observations")
        counts.update({f"mount_{i}_{key}": int(val) for key, val in zip(TITLE_MOUNT_FIELDS, m.groups())})
    check_title_changes(counts)
    return counts


def read_title_buttons(output):
    rows = [s for s in output.splitlines() if s.startswith(("Title priority", "Title menu inputs",
                                                             "Title carousel inputs"))]
    require(len(rows) == 10 and rows[3] == "Title menu inputs 54 moves 24 actions 15 conflicts 0" and
            rows[-1] == "Title carousel inputs 80 moves 60 confirm 10 cancel 5 conflicts 0",
            "Missing title input controls")
    counts = {}
    for i, line in enumerate(rows[:3], 1):
        m = re.fullmatch(rf"Title priority menu {i} ([.MNCP]{{9}}) ([.MNCP]{{9}})", line)
        require(m, "Malformed title menu input row")
        for press, outcomes in enumerate(m.groups()):
            for j, outcome in enumerate(outcomes):
                counts[f"button_menu_{2*(i-1)+press}_{j}"] = TITLE_ACTION_KEYS.index(outcome)
    for i, line in enumerate(rows[4:-1]):
        m = re.fullmatch(rf"Title priority carousel {i} ([.RLAB]{{16}})", line)
        require(m, "Malformed carousel input row")
        for j, outcome in enumerate(m[1]):
            counts[f"button_carousel_{i}_{j}"] = TITLE_ACTION_KEYS.index(outcome)
    title_button_rows(counts)
    return counts


def read_returning_players(output):
    rows = [s for s in output.splitlines() if s.startswith("Replacement choices")]
    require(len(rows) == 5, "Expected five saved profiles")
    counts = {}
    for i, line in enumerate(rows):
        m = re.fullmatch(rf"Replacement choices from {i} targets (\d+) year (\d+) month (\d+) day (\d+) sign (\d+)",
                         line)
        require(m, "Malformed or misplaced saved profile")
        for key, value in zip(REPLACEMENT_KEYS, m.groups(), strict=True):
            counts[f"replace_{i}_{key}"] = int(value)
    check_returning_players(counts)
    return counts


def read_replacement_form(output):
    rows = [s for s in output.splitlines() if s.startswith("Replacement ")]
    require(len(rows) == 7 and rows[4] == "Replacement No and carousel cancel preserved the authenticated slot",
            "Missing player, nickname drafts or prior slot check")
    counts = {}
    for i, line in enumerate(rows[:4]):
        m = re.fullmatch(r"Replacement nickname actor (\d+) length (\d+) expected (\d+)", line)
        require(m and m[2] == m[3], "Missing nickname draft or incorrect character count")
        counts[f"replace_{i}_actor"], counts[f"replace_{i}_length"] = int(m[1]), int(m[2])
    fields = re.fullmatch(r"Replacement fields mask (\d+) cursor (\d+) gender (\d+) date (\d+) (\d+) (\d+) "
                          r"sign (\d+) blood (\d+)", rows[5])
    saved = re.fullmatch(r"Replacement adopted actor (\d+) nickname_bytes (\d+) player_bytes (\d+) "
                         r"phone_bytes (\d+) review (\d+) slot_intact (\d+)", rows[6])
    require(fields and saved, "Missing form review or adopted player")
    for key, value in zip(PROFILE_FIELDS, fields.groups() + saved.groups(), strict=True):
        counts[f"replace_{key}"] = int(value)
    check_replacement_form(counts)
    return counts


def read_selection_focus(name, output):
    if name not in FOCUS_ROUTES:
        return {}
    rows = [line.removeprefix("Visible focus ") for line in output.splitlines()
            if line.startswith("Visible focus")]
    require(tuple(rows) == FOCUS_ROUTES[name][2], f"Missing or invalid focus trace for {name}")
    return focus_fields(rows)


def read_ratings(name, output):
    from native_verification import RATING_PROBES, rating_fields
    prefixes = ("Starting preference", "Toro starting ratings", "Toro title replies",
                "Robo partner rank", "Robo inherited reading")
    controls = tuple(line for line in output.splitlines() if line.startswith(prefixes))
    expected = tuple(key for key, _ in RATING_PROBES.get(name, ()))
    require(controls == expected, f"Missing or misplaced rating control in {name}")
    return rating_fields(name), prefixes


def measured_run(name, output, command):
    # Validate the focus lines before separating them from the original
    # per-test protocol. Some protocols require an exact transcript.
    focus = read_selection_focus(name, output)
    slots = {}
    trace = checked_trace(name, output, command, slots=slots)
    if focus:
        trace = "".join(line for line in trace.splitlines(keepends=True)
                        if not line.startswith("Visible focus "))
    choices, prefixes = read_ratings(name, output)
    if choices:
        trace = "".join(line for line in trace.splitlines(keepends=True)
                        if not line.startswith(prefixes))
    return measurements(name, trace) | read_first_moves(name, output) | focus | choices | slots


def read_hall_path(output):
    rows = [line for line in output.splitlines() if line.startswith("Hall actor")]
    require(len(rows) == len(HALL_PATHS), "Missing entrance hall activity")
    result = {}
    for i, line in enumerate(rows):
        words = line.split()
        require(words[:3] == ["Hall", "actor", str(i)] and tuple(words[3::2]) == HALL_FIELDS and
                words[4::2] == [str(n) for n in HALL_PATHS[i]], "Wrong hall camera path")
        for key, value in zip(HALL_FIELDS, words[4::2], strict=True):
            result[f"hall_{i}_{key}"] = int(value)
    return result


def read_title_capacity(output):
    rows = [s for s in output.splitlines() if s.startswith(("Title capacity", "Title storage"))]
    require(len(rows) == len(TITLE_CAPACITIES) + 1, "Missing or duplicate title storage line")
    counts = {}
    for i, line in enumerate(rows[:-1]):
        match = re.fullmatch(r"Title capacity bytes ([0-9]+) ([0-9]+) probes ([0-9]+) "
                             r"prompts ([01]) ([01]) ([01]) panel ([0-9]+)", line)
        require(match, "Bad title storage decision")
        counts.update({f"space_{i}_{key}": int(val)
                       for key, val in zip(TITLE_CAPACITY_FIELDS, match.groups())})
    summary = re.fullmatch(r"Title storage boot ([0-9]+) logos ([0-9]+) menu ([0-9]+) "
                           r"strokes ([0-9]+) selections ([0-9]+)", rows[-1])
    require(summary, "Bad title storage totals")
    keys = "boot_notices", "opening_frames", "menu_notices", "notice_pixels", "carousel_entries"
    counts.update({key: int(val) for key, val in zip(keys, summary.groups())})
    check_title_storage(counts)
    return counts


def measurements(name, output):
    """Project only allowlisted numbers. CTest text can contain private payloads."""
    if name == "game-room-timed-actions":
        return posture_measurements(output)
    if name == "game-motion-source":
        return {**motion_source_measurements(output), **command_measurements(output, False), **cue_sources(output)}
    if name == "game-actor-commands":
        return {**command_measurements(output, True), **cue_commands(output), **cue_stream(output, False)}
    if name == "game-motion-effects":
        return {**motion_clip_measurements(output), **motion_sequence_measurements(output)}
    if name == "game-room-actor":
        rows = [s for s in output.splitlines() if s.startswith(("Command ", "Kaeru approach completed"))]
        corner = ["Command 533 stopped at 1800,1500", "Command 538 stopped at 2600,2300"]
        done = "Kaeru approach completed in 89 moving updates"
        require(rows == [*corner, done, *corner, "Command 539 stopped at 2600,2300", done],
                "Missing obstacle detour at the corner or after the following activity")
        return {"corner_approaches": 2, "corner_steps": 178, "followup_command": 539,
                **read_hall_path(output), **cue_pose_measurements(output)}
    if name == "game-topic-conditions":
        return topic_conditions(output) | lookup_measurements(output)
    if match := re.fullmatch(r"game-(toro|robo|usagi|inu|kaeru)-midnight-contact", name):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(match[1])
        rows = [s for s in output.splitlines() if s.startswith(("Midnight contact ", "After midnight "))]
        require(len(rows) == 4, "Expected two independent midnight approaches and releases")
        answers = (4, 5, 12, 5, 2)[actor]
        releases = []
        for i, day in enumerate((2, 13)):
            gate = re.fullmatch(rf"After midnight actor {actor} day {day} released (\d+) free 1 "
                                r"before ([1-9]\d*) after \2", rows[2*i])
            require(gate and int(gate[1]) <= 56, "Control did not return before the next room turn")
            releases.append(int(gate[1]))
            require(re.fullmatch(
                rf"Midnight contact actor {actor} day {day-1}->{day} topics [1-9a-f][0-9a-f]* [1-9a-f][0-9a-f]* "
                rf"resets 1 event {2*i} choices {i*answers} returns {i} contacts {2+i} diary {1+i} "
                rf"saved 1 cold {day}->{day}", rows[2*i+1]), "Missing midnight dialogue, calendar or reload")
        return {"crossings": 2, "contacts": 4, "scheduled_returns": 1, "scheduled_choices": answers,
                "daily_resets": 2, "cold_reads": 2, "max_release": max(releases)}
    if name == "game-room-talk-state":
        activity = [s for s in output.splitlines() if s.startswith("Departure activity ")]
        require(activity == [
            "Departure activity 395 interrupt 1 release 1 waits 61 lamp 154 off 1 next 174",
            "Departure activity home period 0 lamp 153 after 176 before 157"],
            "Expected one interruption, actor release, lamp change and early return")
        visits = [s for s in output.splitlines() if s.startswith("Question dispatch ")]
        require(visits == [
            f"Question dispatch actor {actor} restored {restored} services 21,38,42"
            for actor in range(5) for restored in range(2)],
            "Missing recipient picker or title service in the saved question sequence")
        rows = [s for s in output.splitlines() if "directed questions" in s]
        require(rows == [
            f"Actor {actor} directed questions row 601 picks 2 asks 21 editors 3"
            " template 1 comparison 1 cancellations 2 restored 2" for actor in range(5)],
            "Missing a recipient, question preview, editor result or restored queue")
        requests = [s for s in output.splitlines() if "friend requests" in s]
        require(requests == [
            f"Actor {actor} friend requests picks 7 asks 44 created 6 reused 6 restored 6"
            " cancelled 1 answer fixture declined 1 retried 1" for actor in range(5)],
            "Missing a preset request, repeat, restore or previous reply")
        require([s for s in output.splitlines() if s.startswith("Question routing ")] ==
                ["Question routing draws 2 empty 2 local 601 remote 602 full 20 rejected 18"],
                "Missing recipient selection or full and malformed table checks")
        forms = [s for s in output.splitlines() if "mail forms" in s]
        require(forms == [
            f"Actor {i} mail forms birthday 3 previews 3 phone 4 relationship 4 reports 11 visits 23 asks 185 returns 46"
            for i in range(5)], "Incomplete contact requests or returned replies")
        greetings = [s for s in output.splitlines() if s.startswith("sender-greeting ")]
        require(greetings == [
            f"sender-greeting actor={i} sender={(i + 4) % 5 if prior else -1} "
            f"greeting_answers={1 + int(i < 2) if prior else int(i == 1)} "
            f"gifts=1 diaries=1 lessons=3 memo_lesson={1 if prior else 2} memo_answers=2 "
            f"name_lines={3 if prior else 0} repeats=0 flags=65"
            for i in range(5) for prior in (False, True)],
            "Missing a first introduction, sender greeting or first memo")
        partners = [s for s in output.splitlines() if s.startswith("partner-topics ")]
        coverage = ((48, 4), (40, 0), (33, 1), (31, 1), (30, 1))
        require(partners == [
            f"partner-topics actor={actor} accepted={count} rejected={refused} retained={refused} "
            f"deferred=4 reports=4 forgotten=4 birthday-peer={(actor + 1) % 5}"
            for actor, (count, refused) in enumerate(coverage)],
            "Missing a post-meeting topic, retained partner, deferred question or later report")
        wheel = [s for s in output.splitlines() if s.startswith("Gift roulette ")]
        awards = ((113, 16), (100, 18), (114, 14), (111, 17), (98, 19))
        require(sorted(wheel) == sorted(
            f"Gift roulette actor={i} seat={seat} target={1-seat} ticks={239 if seat else 232} "
            f"event36=1 offered={3*seat} slot=0 received={item} returned=1"
            for i, pair in enumerate(awards) for seat, item in enumerate(pair)),
            "Missing a gift roulette seat, stop, delivery or return")
        # The exact line check above ties each reading to its seat and completed return.
        receipt = {}
        for line in wheel:
            row = dict(field.split("=", 1) for field in line.split()[2:])
            actor = ACTORS[int(row["actor"])].lower()
            seat = ("first", "second")[int(row["seat"])]
            receipt[f"{actor}_gift_{seat}_item"] = int(row["received"])
            receipt[f"{actor}_gift_{seat}_ticks"] = int(row["ticks"])
        viewers = [s for s in output.splitlines() if s.startswith("GAME67 ")]
        slots = [(i, s, 3 * s, 0) for i in range(5) for s in (0, 1)] + [(0, 0, 1, 1), (1, 1, 3, 1)]
        require(sorted(viewers) == sorted(
            f"GAME67 actor={i} seat={s} offer={offer} received={slot} event35={offer},-1 returned=1"
            for i, s, offer, slot in slots), "Missing a gift selection, receipt or event 35 return")
        require([s for s in output.splitlines() if s.startswith("GAME20 ")] ==
                ["GAME20 actors 5 states 3 fields 11 reads 330 previous 5 reset 5"],
                "Missing adopted, departed or replacement profile queries")
        return {"departure_interrupts": 1, "interrupted_waits": 61, "early_lamp_returns": 1,
                "question_pickers": len(visits), "question_titles": len(visits),
                "profile_reads": 330, "profile_fields": 11, "farewell_resets": 5,
                "gift_views": len(viewers), "nonzero_receipts": 2, "view_events": 2 * len(viewers),
                "gift_returns": len(wheel), "gift_actors": len(awards), "moved_slots": len(awards),
                **receipt, **gift_reply_measurements(output), **attention_measurements(output),
                **partner_measurements(output), **guest_profile_measurements(output),
                **lesson_measurements(output),
                **directed_measurements(output),
                "partner_topics": sum(count for count, _ in coverage),
                "partner_refusals": sum(refused for _, refused in coverage),
                "partner_reports": len(partners) * 4, "forgotten_cards": len(partners) * 4,
                "sender_profiles": len(greetings), "memo_lessons": 3 * len(greetings),
                "sender_mentions": 3 * len(greetings) // 2, "memo_choices": 2 * len(greetings),
                "question_reports": 11 * len(forms), "question_visits": 23 * len(forms),
                "mail_asks": 185 * len(forms), "mail_returns": 46 * len(forms),
                **repeated_forms(output),
                **opening_draws(output),
                "routing_refusals": 18, "routing_capacity": 20,
                "request_picks": 7 * len(requests), "request_asks": 44 * len(requests),
                "created_requests": 6 * len(requests), "reused_requests": 6 * len(requests),
                "restored_requests": 6 * len(requests), "prior_reply_cases": 2 * len(requests),
                "actors": len(rows), "recipient_picks": 2 * len(rows), "question_asks": 21 * len(rows),
                "question_editors": 3 * len(rows), "restored_questions": 2 * len(rows)}
    if name == "game-reading-editor":
        expected, counts = name_key_inventory()
        rows = [line for line in output.splitlines() if line.startswith("Name keys")]
        require(rows == expected, "Missing, duplicate or incorrect name keyboard actions")
        return counts
    if name == "game-word-keyboard-spans":
        expected = (
            ("singles", 170, 171, "aa422951b7111b994c07ccdd35855fbeafdbf49ccf1b2a9aacd62797dd4fddbf"),
            ("pairs", 28900, 29239, "483b75441ebeb808a0303c0fe5825df36271e661930b4852869ee36cc9e21d53"),
            ("repeats", 1020, 1026, "fb940b57380698c55dc87de0b37bebcfe6e5d91488fc5153352a17b1071b355a"),
            ("samples", 7, 9, "b153d20635b6682df76100c06309d68e7718a613599193c788d5d9809afa5c0f"),
            ("patterns", 9840, 21948, "0d5aa5fed4d8c03455c977e57273cee36beb324192969f9d6b560709a3d129f8"),
        )
        lines = [s for s in output.splitlines() if s.startswith("Key ")]
        require(lines == [f"Key {tag} lists={lists} candidates={items} sha256={stamp}"
                          for tag, lists, items, stamp in expected],
                "Missing or inconsistent keyboard comparison")
        return {"queries": sum(q for _,q,_,_ in expected), "candidates": sum(c for _,_,c,_ in expected),
                "pairs": 170*170, "patterns": 9840}
    if name == "game-word-mixed-input":
        rows = [s for s in output.splitlines() if s.startswith(("Other then ", "Kana then "))]
        expected = [
            "Other then kana lists=13608 candidates=19572 sha256=7f2b8b56a28aa49f91df08b30274129c515084eb60157aa13cb56e88c5054d42",
            "Kana then other lists=13527 candidates=20482 sha256=db3e5b79c9e7834938d9c22528052707c2f183a6539f8695c00737f14fa860f4",
        ]
        require(rows == expected, "Missing or inconsistent mixed keyboard lists")
        return {"queries": 13608 + 13527, "candidates": 19572 + 20482}
    if name == "game-word-long-stems":
        records = [s for s in output.splitlines() if s.startswith("Long stems ")]
        require(records == ["Long stems lists=29177 candidates=108357 sha256=22c4c06be661ad29f720eb1c56b2d5d1d407817559d304b3f2961ff35bf88a9a"],
                "Missing or inconsistent long-stem output")
        return {"queries": 29177, "candidates": 108357}
    if name == "game-word-connections":
        from native_verification import CONNECTION_COUNTS, GRADED_COUNTS
        lines = [s for s in output.splitlines() if s.startswith(("Connections ", "Grammar boundaries ", "Graded endings"))]
        require(len(lines) == 3 and lines[:2] == [
                          "Grammar boundaries 6326 admitted 506 complete 11725 partial 11662 negative 410",
                          "Connections lists=13399 candidates=80244 sha256=cb84fe6dfee9e2de54bfb0ba7a9226d7fd831b2f2dc1b3c0cf0b061c3776c23f"],
                "Missing or inconsistent grammar boundaries")
        match = re.fullmatch(r"Graded endings (\d+) live pairs (\d+) restored pairs (\d+)", lines[2])
        require(match, "Missing final graded ending comparison")
        graded = dict(zip(GRADED_COUNTS, map(int, match.groups()), strict=True))
        require(graded == GRADED_COUNTS, "Incomplete live or restored graded endings")
        return CONNECTION_COUNTS | graded
    if name == "game-word-punctuation":
        records = [s for s in output.splitlines() if s.startswith("Punctuation ")]
        require(records == ["Punctuation lists=1518 candidates=6092 sha256=acc494e9b6abe1c97ca1893a6e1eed1a29542d89a5cfc4273b57b37952232e32"],
                "Missing or inconsistent punctuation results")
        return {"queries": 1518, "candidates": 6092}
    if name == "game-word-phonetic-input":
        rows = [s for s in output.splitlines() if s.startswith("Kana ")]
        expected = [
            "Kana singles lists=81 candidates=2548 sha256=369167288a406c10aac093a57f21a0a5aaea2d900be8699331a2ee0beee70ec3",
            "Kana pairs lists=6561 candidates=31816 sha256=522def3c9a78c844ab34bb83a1598274f341cce5a55d9d0ac2a3b05105f7a20a",
            "Kana prolonged lists=81 candidates=276 sha256=8b4e34989c94cd19e43febdaa3907d38b577ed1283c0e95850afe02cdd7f099c",
        ]
        require(rows == expected, "Missing or inconsistent phonetic keyboard lists")
        return {"queries": 81 + 6561 + 81, "candidates": 2548 + 31816 + 276}
    if name == "game-word-long-history":
        rows = [s for s in output.splitlines() if s.startswith(("Input ", "Learn bytes ", "Prediction ", "Capacity "))]
        expected = ["Input ABC 2 cancel 1 committed 1 prefix 1 restored 1 ink 98 98",
                    "Input mixed 2 options 2 cancel 1 committed 1 prefix 1 restored 1 ink 107 103",
                    "Input kana 100 moves 99 limit 1 committed 1 restored 1 first 1",
                    "Input preview 2 expanded 7 committed 7 frames 3 ink 212 212"]
        expected.extend(f"Input units {n} bytes {4*n} cancel 1 commit 1 restore 1" for n in (6, 7, 8))
        expected.extend(["Input spelling 16 reading 16 user 1 duplicate 0",
                         "Prediction records 1530 readings 1414 rows 2055 prolonged 46 continuation 1"])
        retired = 0
        for size in (27, 28, 58, 59, 80, 32):
            pages = (size + 4 + 30) // 31
            retired += pages
            expected.append(f"Learn bytes {size} slots {pages} retired {retired}")
        max_bytes = 4 + 961*33 + 100*86
        expected.append(f"Capacity learned 961 user 100 bytes {max_bytes} limits 40 40")
        require(rows == expected, "Missing extended keyboard, predictive dictionary or capacity result")
        return {"predictions": 1530, "readings": 1414, "suggestions": 2055, "prolonged_readings": 46,
                "keyboard_frames": 9, "committed_ink": 212, "long_inputs": 3,
                "learning_pages": 961, "registrations": 100, "retired": retired, "max_history": max_bytes}
    if name == "game-scene-layers":
        return layer_measurements(output)
    if name == "game-destination-signs":
        return destination_sign_measurements(output)
    if name == "game-destination-shadows":
        return destination_shadow_measurements(output)
    if name == "game-destination-objects":
        return destination_object_measurements(output)
    if name == "game-room-curves":
        # Separate counts from the packaged motion tables. Count components
        # of vector keys and intervals individually, including a held axis.
        expected = (
            ("home", 1, 81, 684, 541, 21, 248, 56),
            ("places", 54, 2433, 26994, 22375, 609, 10871, 2585),
            ("roof", 6, 227, 2673, 2080, 3, 1385, 165),
            ("effects", 5, 19, 128, 85, 3, 37, 0),
            ("actor-0", 1, 1622, 17850, 12984, 0, 12438, 0),
            ("actor-1", 1, 1808, 19101, 13677, 0, 13103, 0),
            ("actor-2", 1, 1570, 31347, 26637, 0, 26039, 0),
            ("actor-3", 1, 1723, 19302, 14133, 0, 12652, 0),
            ("actor-4", 1, 2163, 22644, 16155, 0, 15285, 0),
            ("actor-5", 1, 200, 1871, 1359, 0, 1308, 0),
        )
        records = [line for line in output.splitlines() if line.startswith("Curves ")]
        require(len(records) == len(expected), "Missing or duplicate motion groups")
        for record, (group, models, tracks, keys, spans, steps, active, light) in zip(records, expected):
            require(record == (f"Curves {group} models {models} tracks {tracks} keys {keys} spans {spans} "
                               f"holds {steps} active {active} probes {5*spans} lighting {light}"),
                    f"Incomplete motion samples for {group}")
        counts = dict(zip(("models", "tracks", "key_values", "intervals", "held_values",
                           "changing_values", "ambient_samples"), map(sum, tuple(zip(*expected))[1:])))
        counts["intermediate_samples"] = 5 * counts["intervals"]
        return counts
    if name == "game-mesh-overlap":
        rows = [line for line in output.splitlines() if line.startswith("Mesh overlap ")]
        # Two buffers, nine opacities, two diagonals, four winding pairs and two submission orders.
        variants = 2 * 9 * 2 * 4 * 2
        regions = [visible * 64 * variants for visible in (64, 64, 51, 31, 35, 23)]
        coverage = [f"Mesh overlap region {i} pixels {n}" for i, n in enumerate(regions)]
        cases = variants * len(regions)
        total = f"Mesh overlap squares {cases} surfaces {4*cases} pixels {sum(regions)}"
        require(rows == [*coverage, total], "Incomplete clipped mesh or blending checks")
        return {"quads": cases, "surface_comparisons": 4 * cases, "covered_pixels": sum(regions),
                "clipped_quads": variants * 4}
    if name == "game-room-chests":
        rows = [line for line in output.splitlines() if line.startswith("Chest ")]
        require(len(rows) == 3 and rows[2] == "Chest entry=2 controls=6 clocks=2 reset=2",
                "Missing home object reset")
        visible = opened = 0
        for i, control in enumerate((8, 11)):
            match = re.fullmatch(r"Chest control=(\d+) visible=(\d+) moving=(\d+) open=(\d+) hidden=1", rows[i])
            require(match, "Missing chest transition")
            key, pixels, changes, lid = map(int, match.groups())
            require(key == control and 0 < pixels < 480*272 and 2 <= changes <= 4 and 0 < lid < 480*272,
                    "Unbound chest or empty animation")
            visible += pixels
            opened += lid
        return {"chests": 2, "controls": 6, "clocks": 2, "resets": 2,
                "changed_pixels": visible, "lid_pixels": opened}
    if name == "game-end-card":
        return card_measurements(output)
    if name == "game-staff-roll":
        return staff_measurements(output)
    if name.endswith("-linked-stay"):
        return companion_stay_measurements(name, output)
    if name.endswith("-earned-stay"):
        match = re.fullmatch(r"game-([a-z]+)-earned-stay", name)
        require(match and match[1] in TALK_ACTORS, f"Unknown extended stay {name}")
        return earned_stay_measurements(output, TALK_ACTORS.index(match[1]))
    if name == "game-seam-calendar" or re.fullmatch(r"game-(toro|robo|usagi|inu|kaeru)-ending", name):
        return ending_measurements(name, output)
    if name == "game-room-shadows":
        return shadow_measurements(output)
    if name == "game-gift-motion":
        periods = ((113, 19000), (114, 180000), (165, 175000), (169, 165000))
        rows = [line for line in output.splitlines() if line.startswith("Gift motion ")]
        require(len(rows) == len(periods), "Missing two-track item")
        for (item, period), row in zip(periods, rows):
            sample = re.fullmatch(rf"Gift motion item {item} period {period} samples 12 independent "
                                  r"([1-9]\d*) ([1-9]\d*)", row)
            require(sample and max(map(int, sample.groups())) <= 12 * 480 * 272,
                    "Incorrect period or missing independent motion")
        return {"moving_items": len(rows), "tracks": 2 * len(rows), "samples": 12 * len(rows)}
    if name == "game-gift-clock":
        cases = ((44, 2109), (49, 1504), (106, 1504))
        rows = [line for line in output.splitlines() if line.startswith("Gift clock ")]
        require(len(rows) == len(cases), "Missing room clock")
        for (item, frames), row in zip(cases, rows):
            sample = re.fullmatch(rf"Gift clock {item} minutes 1440 frames {frames} pixels "
                                  r"([1-9]\d*) ([1-9]\d*) (0|[1-9]\d*)", row)
            require(sample and max(map(int, sample.groups())) <= 480 * 272 * frames
                    and (sample[3] == "0") == (item == 106), "Incorrect hand, pendulum or hourly motion")
        return {"clock_items": len(rows), "minutes": 1440 * len(rows), "comparisons": sum(n for _, n in cases)}
    if name == "game-room-emission":
        rows = [line for line in output.splitlines() if line.startswith("DVS emission ")]
        require(rows == ["DVS emission gifts=9 materials=10 background=5 controls=5"], "Missing emissive or control materials")
        return {"gifts": 9, "materials": 10, "background": 5, "controls": 5}
    if name == "game-room-culling":
        rows = [line for line in output.splitlines() if line.startswith("DVS culling ")]
        require(rows == ["DVS culling double-sided=5 controls=4 views=18"], "Missing face orientations")
        return {"double_sided": 5, "controls": 4, "views": 18}
    if name == "game-room-reflections":
        rows = [line for line in output.splitlines() if line.startswith(("Title actor", "DVS reflections"))]
        require(len(rows) == len(TITLE_LIGHT_POSES) + 1 and
                rows[-1] == "DVS reflections models=3 views=6 pixels=384",
                "Incomplete title poses or environment-map samples")
        counts = {"models": 3, "views": 6, "pixels": 384}
        for (actor, tick), row in zip(TITLE_LIGHT_POSES, rows[:-1], strict=True):
            pose = re.fullmatch(rf"Title actor {actor} tick {tick} "
                                r"visible=([1-9][0-9]{0,5}) RGB differences=(0|[1-9][0-9]{0,5})", row)
            require(pose, "Wrong title lighting pose")
            key = f"dance_{actor}_{tick}"
            counts[key + "_visible"], counts[key + "_rgb_differences"] = map(int, pose.groups())
        check_reflections(counts)
        return counts
    if name == "game-room-additive":
        rows = [line for line in output.splitlines() if line.startswith("DVS blending ")]
        require(rows == ["DVS blending additive=192 over=128 depth-writes=32 rejected=416"], "Missing source, additive or depth control fragments")
        return {"additive": 192, "over": 128, "depth_writes": 32, "rejected": 416}
    if name == "game-gift-catalogue":
        rows = [line for line in output.splitlines() if line.startswith("Gift catalogue ")]
        positions = [line for line in output.splitlines() if line.startswith("Gift reflow ")]
        require(positions == ["Gift reflow spots=6 pairs=12 existing=12 changed=12 restored=12"],
                "Missing two-gift model movement or independent redraw")
        require(rows == ["Gift catalogue items=170 placements=201 clips=32 restored=201 stored=201 "
                         "calendar=19 visible=201"], "Missing gift, attachment, frame or placement round trip")
        return {"items": 170, "placements": 201, "clips": 32, "restored": 201, "stored": 201,
                "calendar_overrides": 19, "visible": 201,
                "shared_spots": 6, "moved_gifts": 12, "moved_redraws": 12}
    if name == "controller-input":
        return read_controller_input(output)
    if name == "game-room-menu-matrix":
        return read_menu_dispatch(output)
    if match := re.fullmatch(r"game-(toro|robo|usagi|inu|kaeru)-new-year-contact", name):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(match[1])
        return read_new_year_contacts(actor, output)
    if name == "game-calendar-diary":
        return calendar_descriptors(output)
    if name.endswith("-diary-evening"):
        return evening_diary(name, output)
    if name == "game-card-diary":
        records = [line for line in output.splitlines() if line.startswith("Card diaries ")]
        require(records == ["Card diaries actors 5 pairs 25 retained 175 replaced 75"],
                "Incomplete companion-pair diary and repeat meeting outcomes")
        enrollments = [line for line in output.splitlines() if line.startswith("Card registrations ")]
        require(enrollments == ["Card registrations pairs 25 steps 275 first 25 collision 25 high-repeat 25 "
                                "phone 25 hidden 25 nickname 25 birthday 25 renamed 25 reserved 25 lookup 25 "
                                "hole 25 nil-rejected 25 reloaded 25"],
                "Incomplete card registration, name change, privacy or identity check")
        erases = [line for line in output.splitlines() if line.startswith(("Protected card menus ", "Friend deletion "))]
        require(erases == ["Protected card menus 5 sorted removals 5 deferred checks 5",
                           "Friend deletion actors 5 erased 15 links 75 questions 45 reloaded 15 peer returns 10 visitor returns 5"],
                "Missing protected menu, sorted deletion, recovery or link checks")
        return {"actors": 5, "pairs": 25, "retained": 175, "replaced": 75,
                "protected_menus": 5, "sorted_removals": 5, "erased_rows": 15, "erased_links": 75,
                "erased_questions": 45, "erased_round_trips": 15,
                "registration_steps": 275, "id_refusals": 25, "card_round_trips": 25}
    if name == "game-shiritori-board":
        require(output.strip() == "DOKODEMO_NULL_PCM_V1\n"
                "Shiritori identity v1, fields 1/21/22, 5 peer seals, 9 invalid greetings, "
                "20 invalid names, retry, repeat, cancel and isolation\n"
                "Shiritori board two rooms, local 0/1, "
                "GAME77 seat changes 2+2, GAME76 smoke 15, 2 to 1 after 55 updates, "
                "actor 4/5 once per room, 5 banks x 5 SE levels, result 90, cancel and disconnect, null PCM",
                "Incomplete participant, animation or cleanup check for the word game")
        return {"boards": 2, "peer_seals": 5, "invalid_greetings": 9, "invalid_names": 20,
                "seat_changes": 4, "smoke_ticks": 15, "removal_tick": 55, "result_ticks": 90,
                "removal_cues": 2, "audio_cases": 25, "aborts": 2}
    if name == "game-shiritori-rank":
        require(output.strip() == "Shiritori score pair 2/4 thresholds 6 models 6 reloads 6 away 1 cap 1000 "
                "repeat 6 rejected 3 retry 1 ASC288 5", "Incomplete rank, mesh or actor checks")
        return {"thresholds": 6, "models": 6, "rank_loads": 6, "rank_limit": 1000,
                "away_awards": 1, "promotions": 5, "invalid_inputs": 3, "mesh_retries": 1}
    if name in ("game-peer-shiritori", "game-seam-links"):
        paired = name == "game-peer-shiritori"
        rows = [s for s in output.splitlines() if s.startswith(("Shiritori cold ", "Shiritori finished,"))]
        require(len(rows) == (8 if paired else 4), "Missing independent scores or abort checks")
        match = re.fullmatch(r"Shiritori finished, result -1, ([56]) accepted words", rows[0])
        require(match, "Missing first participant's word count")
        moves = int(match[1])
        start = 19 if paired else 0
        tier = "rank 0 model 202" if paired else "rank -1 model -1"
        expected = []
        for side, result in ((1, -1), (2, 1)):
            award = moves + (2 if side == 2 else 0)
            expected += [f"Shiritori finished, result {result}, {moves} accepted words",
                         f"Shiritori cold side {side} accepted {moves} award {award} points {start}->{start+award} {tier}"]
        if paired:
            expected += ["Shiritori cold side 0 accepted 0 award 0 points 19->19 rank -1 model -1"]
            expected += ["Shiritori cold side 1 accepted 1 award 0 points 19->19 rank -1 model -1"] * 3
            require([s for s in output.splitlines() if s.startswith("Shiritori rejected reply ")] ==
                    [f"Shiritori rejected reply {k} and returned without marking words" for k in (1, 2, 3)] and
                    output.splitlines().count("Shiritori cancelled waiting and returned without marking words") == 1,
                    "Missing a cancelled or rejected turn")
        require(rows == expected, "Both cold scores must match the game result and the starting tier")
        return {**({} if paired else card_views(output, [(1, 1)])),
                "accepted_words": moves, "winning_points": moves + 2, "other_points": moves,
                "scored_slots": 2, "cold_awards": 2 if paired else 0, "no_award_cases": 4 if paired else 0}
    if name == "game-shiritori-cues":
        pcm = "".join(f"Shiritori audio {route} actor 0 words 5 seats 10 word_frames 76249 seat_frames 22372\n"
                      for route in ("room", "left", "right"))
        require(output.strip() == "DOKODEMO_NULL_PCM_V1\n" + pcm +
                "Shiritori paired rooms GAME76 actor 4/10=2+2, GAME77 SYS 0/6=2+2, packets=4+4, "
                "5 actor banks, 5 SE levels, null queues\n"
                "Shiritori GAME49 loss slot/count 3/2, cancel 2/1, reply wait 30, "
                "paired 31/62 words scores 33+31/62+64, two late replays rejected, "
                "five invalid replies, pass retries, disconnect, null SE",
                "Incomplete Shiritori notice, delay, count or paired seat checks")
        return {"slots": 3, "counts": 2, "cancel_slots": 2, "cancel_counts": 1, "reply_delay": 30,
                "first_length": 31, "second_length": 62, "late_replays": 2, "invalid_replies": 5,
                "first_home": 33, "first_guest": 31, "second_home": 62, "second_guest": 64,
                "paired_rooms": 2, "elimination_requests_per_room": 2, "seat_changes_per_room": 2,
                "packets_per_room": 4, "actor_banks": 5, "se_levels": 5,
                "loss_room_words": 5, "loss_left_words": 5, "loss_right_words": 5,
                "loss_seat_ends": 30, "loss_word_frames": 76249, "loss_seat_frames": 22372}
    if name == "game-peer-mail":
        # A receipt is only useful together with both independently
        # reopened notebooks after every step. Never publish card data.
        markers = ("Card phone ", "Received and acknowledged ", "Mail ", "Cold mail ",
                   "Card registration cold ", "cold_card ", "Peer mail ")
        records = iter(line for line in output.splitlines() if line.startswith(markers))

        def expect(text):
            require(next(records, "") == text, "Missing or out-of-order meeting step")

        previous = None
        for stage in range(4):
            for side in (1, 2):
                if stage == 1:
                    expect(f"Mail prepared side {side} row 601 menu {4 + side} choices {9 + side} "
                           f"editors {side} fields 140")
                    continue
                expect(f"Card phone participant {side} default private shared {int(side == (1 if stage == 0 else 2))}")
                expect("Received and acknowledged friend row 601")
                if stage == 2:
                    expect(f"Mail answered side {side} row 601 prompts 3 lines 2 fields 140")
                if stage == 3:
                    expect(f"Mail reported side {side} row 601 prompts {side} lines {side + 1} fields 140")
            pair = []
            for side, (own, peer) in enumerate((("HANA", "SORA"), ("SORA", "HANA")), 1):
                if stage:
                    expect(f"Cold mail side {side} stage {stage} pending {int(stage < 3)} fields 140")
                expect(f"Card registration cold {side} row 601 tag 2 visits {max(1, stage)} flag 3224 fields 9")
                match = re.fullmatch(rf"cold_card own={own} peer={peer} sent=([a-f0-9]{{64}}) received=([a-f0-9]{{64}})",
                                     next(records, ""))
                require(match and match[1] != match[2], "Invalid card pair")
                pair.append(match.groups())
            require(pair[0] == pair[1][::-1], "Different cards after restart")
            if previous is not None:
                require(all((left != right) == (stage == 2) for left, right in zip(previous, pair[0])),
                        "Unexpected change in card disclosure")
            previous = pair[0]
        expect("Peer mail visits 3 peers 2 editors 3 prepared 2 answered 2 reported 2 pending 0 cold loads 8")
        require(next(records, None) is None, "Duplicate exchange receipt")
        return {**card_views(output, [(1, 1), (2, 2), (3, 3)]),
                "visits": 3, "peers": 2, "editors": 3, "prepared": 2, "answered": 2, "reported": 2,
                "cold_loads": 8, "queue_fields": 140, "pending": 0}
    if name == "game-network-channel":
        expected = [f"Meeting venue {venue} mode {mode} participant {peer} received 2048 peer bytes"
                    for mode in range(3) for venue in range(4) for peer in (1, 2)]
        expected += ["Meeting venue 1 mode 0 isolated", "Meeting venue 2 mode 0 isolated",
                     "Meeting venue 1 mode 0 isolated", "Meeting venue 1 mode 2 isolated"]
        require([line for line in output.splitlines() if line.startswith("Meeting venue ")] == expected,
                "Incomplete loopback peer pair, venue or activity separation")
        return {"loopback_pairs": 12, "received_frames": 24, "received_bytes": 24 * 2048,
                "isolated_endpoints": 4}
    if name == "game-record-stage":
        require(output.strip().splitlines() == [
                    "Meeting participants pairs 10 cleared 60 refused 9 reversed 1",
                    "Record exchange legacy 1 extended 1 rejected 21 cancelled 1 disconnected 1 maximum 2048"],
                "Incomplete second-record validation")
        return {"legacy": 1, "extended": 1, "refusals": 21, "cancelled": 1, "disconnected": 1, "max_bytes": 2048,
                "seat_pairs": 10, "cleared_rows": 60, "rejected_seats": 9, "seat_reversal": 1}
    if name == "game-peer-card-removal":
        prefix = ("Card phone ", "Friend removal ", "Interview local ", "Card registration cold ",
                  "Revisited friend ", "Returned after deletion ", "cold_card ")
        records = [line for line in output.splitlines() if line.startswith(prefix)]
        expected = []
        for phase in ("first", "return"):
            for side in (1, 2):
                new = phase == "first" or side == 1
                expected.append(f"Card phone participant {side} default private shared {int((side==1)==(phase=='first'))}")
                expected.append(f"Interview local {side} prompts {3 if new else 1} completed 1 opinion 132 alias matched")
            if phase == "first":
                expected.extend(f"Friend removal saved {side} refused 1 events {2-side} remaining {side-1} diary retained"
                                for side in (1, 2))
                expected.extend(f"Friend removal cold {side} remaining {side-1} checked fields 30"
                                for side in (1, 2))
        expected.append("Revisited friend 2 row 601 same id visits 2 entries 1")
        hashes = []
        for side, (own, peer) in enumerate((("HANA", "SORA"), ("SORA", "HANA")), 1):
            expected.append(f"Card registration cold {side} row 601 tag 2 visits {side} flag 3224 fields 9")
            require(len(records) > len(expected), "Missing card after removal")
            actual = records[len(expected)]
            values = re.fullmatch(rf"cold_card own={own} peer={peer} sent=([0-9a-f]{{64}}) received=([0-9a-f]{{64}})",
                                  actual)
            require(values and values[1] != values[2], "Invalid card after removal")
            hashes.append(values.groups())
            expected.append(actual)
        expected.append("Returned after deletion reciprocal 2 ids 2 slots 2 first 1 repeat 1")
        require(records == expected and hashes[0] == hashes[1][::-1], "Card did not return after one-sided deletion")
        return {**card_views(output, [(1, 1), (1, 2)]),
                "erased": 1, "kept": 1, "refusals": 2, "independent_loads": 4,
                "same_installations": 2, "first_again": 1, "repeat_again": 1}
    if name == "game-peer-card-repeat":
        markers = ("Card phone ", "Card registration cold ", "Revisited friend ", "Reciprocal ",
                   "Card preflight ", "Refused ", "cold_meeting ", "cold_card ")
        records = [line for line in output.splitlines() if line.startswith(markers)]
        expected = []
        previous = None
        for visits, phase in enumerate(("first", "repeat"), 1):
            for side in (1, 2):
                expected.append(f"Card phone participant {side} default private shared {int(side==visits)}")
                if visits == 2:
                    expected.append(f"Revisited friend {side} row 601 same id visits 2 entries 1")
            cards = []
            for side, (own, peer) in enumerate((("HANA", "SORA"), ("SORA", "HANA")), 1):
                expected.extend([f"Card registration cold {side} row 601 tag 2 visits {visits} flag 3224 fields 9",
                                 f"cold_meeting actor=0 row=601 owner={peer} nickname=matched"])
                require(len(records) > len(expected), "Missing independent read on another visit")
                peer_hash = records[len(expected)]
                values = re.fullmatch(rf"cold_card own={own} peer={peer} sent=([0-9a-f]{{64}}) received=([0-9a-f]{{64}})",
                                      peer_hash)
                require(values and values[1] != values[2], "Invalid friend card receipts")
                cards.append(values.groups())
                expected.append(peer_hash)
            require(cards[0] == cards[1][::-1] and (previous is None or all(
                left != right for left, right in zip(previous, cards[0]))), "Missing reciprocal privacy update")
            previous = cards[0]
            expected.append(f"Reciprocal {phase} identical ids 2 cold peers 2 slots 2")
        expected.extend(["Card preflight invalid opens 0 notebook 1 activity resumed"] * 4)
        expected.append("Card preflight cancel opens 0 notebook 0 activity resumed")
        expected.extend(f"Refused {label} identity preserved"
                        for label in ("bad-tag", "high-bit", "short", "trailing", "cancel"))
        require(records == expected, "Missing repeated exchange, identity check, refusal or restart")
        return {**card_views(output, [(1, 1), (2, 2)]),
                "partners": 2, "repeat_exchanges": 1, "cold_cards": 4, "privacy_changes": 2,
                "refused_identities": 4, "consent_cancellations": 1, **card_interviews(output, True)}
    if name == "game-peer-gift":
        # The host order is independent of the order in which the channel
        # assigns seats. The first pair completes, the third player declines.
        # Both members of a second pair then cancel before the ceremony.
        lines = output.splitlines()
        offer = "GAME67 offer slot 0 event 35"
        opened = "GAME49 selected gift exchange and venue 0"
        receipt = "GAME67 receipt slot 0 event 35 arg -1 held 96 returned"
        screens = [s for s in lines if s.startswith(("GAME67 ", "GAME49 selected gift"))]
        require(screens == [offer, opened, receipt] * 2 + [offer, opened] * 3 and
                all(i and lines[i-1] == offer for i, line in enumerate(lines) if line == opened),
                "A gift selection, delivery screen or cancellation is out of order")
        stage = "PRESENT event 32 ASC 272 room restored exchange "
        events = [line for line in lines if line.startswith("PRESENT ") or line in (opened, receipt)]
        require(events == [opened,receipt,stage+"1"]*2 + [opened,stage+"0"]*3,
                "Missing gift speaker or room restoration")
        seats = [line for line in lines if line.startswith("Gift wheel ")]
        require(sorted(seats) == ["Gift wheel seat 0 target 1 ticks 232 event 36",
                                  "Gift wheel seat 1 target 0 ticks 239 event 36"],
                "Missing the two opposite stops of the gift wheel")
        for i, line in enumerate(seats):
            at = lines.index(line)
            award = ("Received gift 58 in exchange for 18", "Received gift 18 in exchange for 58")[i]
            require(at >= 2 and lines[at-2:at+3] == [offer, opened, line, award, receipt],
                    "Gift ceremony is out of order")
        receipts = [line for line in lines if line.startswith(("GAME49 selected gift", "Received gift ",
                    "Prepared gift ", "Cold gift bags ", "saved_gift ", "cold_gift "))]
        require(receipts.count("GAME49 selected gift exchange and venue 0")==5 and
                [s for s in receipts if s.startswith("Prepared gift ")] ==
                [f"Prepared gift exchange closed without committing (participant {n})" for n in (1, 2)] and
                [s for s in receipts if s.startswith("Cold gift bags ")] ==
                [f"Cold gift bags matched all 170 inventory rows and six files for {n} slots" for n in (3, 2)]
                and sum(s.startswith("Received gift ") for s in receipts)==2,
                "Missing gift delivery, cancellation or inventory comparison")
        saved = re.findall(r"^saved_gift inventory=([0-9a-f]{64})$", output, re.M)
        cold = re.findall(r"^cold_gift inventory=([0-9a-f]{64})$", output, re.M)
        require(len(receipts)==21 and len(saved)==5 and saved==cold and saved[0]!=saved[1]
                and saved[3:]==[saved[1],saved[0]] and saved[2]==saved[0],
                "The two inventories or a cancelled offer changed on cold load")
        return {"offers": 5, "receipts": 2, "receipt_ticks": 96, "stops": 2, "awards": 2,
                "cancelled": 3, "cold_inventories": 5, "slots_checked": 850,
                "speaker_opens": 5, "speaker_returns": 5}
    if name == "game-peer-card":
        output, review = card_story_review(output)
        consent = [line for line in output.splitlines() if line.startswith("Card phone ")]
        stage = "MEISHI ASC 266 ready before GAME61 room restored exchange "
        phases = [line for line in output.splitlines() if line.startswith(("Card phone ", "MEISHI "))]
        require(len(consent)==3 and phases==[value for i,row in enumerate(consent)
                                            for value in (row,stage+str(int(i!=2)))],
                "Missing card speaker or room restoration")
        # Seat order belongs to the connection. Each pair takes each seat
        # once and the third, disconnected room must never start the walk.
        handoffs = [line for line in output.splitlines() if line.startswith("Card handoff")]
        expected = [f"Card handoff seat {seat} approach {267+seat} pose 273 exchange {269+seat} "
                    "messages 2 return 271 show 53" for seat in (0,1)]
        require(sorted(handoffs)==expected and
                [row for row in output.splitlines() if row.startswith(("Card phone ", "Card handoff", "MEISHI "))] ==
                [consent[0],handoffs[0],stage+"1",consent[1],handoffs[1],stage+"1",consent[2],stage+"0"],
                "Missing, misplaced or repeated card handoff")
        require(consent == [f"Card phone participant {side} default private shared {int(side==1)}"
                            for side in (1, 2, 0)], "Unverified phone permission at a card exchange")
        rows = [line for line in output.splitlines() if line.startswith("Card registration cold ")]
        require(rows == [f"Card registration cold {side} row 601 tag 2 visits 1 flag 3224 fields 9"
                         for side in (1, 2)], "Missing peer registration on cold start")
        peer_rows = [line for line in output.splitlines() if line.startswith("cold_card ")]
        require(len(peer_rows) == 2, "Missing independent friend card reads")
        swaps = []
        for line, (own, peer) in zip(peer_rows, (("HANA", "SORA"), ("SORA", "HANA"))):
            values = re.fullmatch(rf"cold_card own={own} peer={peer} sent=([0-9a-f]{{64}}) received=([0-9a-f]{{64}})", line)
            require(values and values[1] != values[2], "Invalid friend card identities")
            swaps.append(values.groups())
        require(swaps[0] == swaps[1][::-1], "Card receipts are not reciprocal")
        diary = [line for line in output.splitlines() if line.startswith("cold_meeting ")]
        require(diary == [f"cold_meeting actor=0 row=601 owner={owner} nickname=matched" for owner in ("SORA", "HANA")],
                "The saved diary fields do not match both cold cards")
        require(output.splitlines().count("Source cancellation returned to the room with an empty notebook") == 1,
                "Unverified meeting cancellation")
        contacts = [s for s in output.splitlines() if s.startswith(("Interview local ", "Contact 2 ",
                                                                  "After contact 2 ", "After card side "))]
        require(len(contacts) == 8, "Missing a post-card contact or resumed activity")
        for i, side in ((0, 1), (4, 2)):
            line = re.fullmatch(rf"After card side {side} topic 89a8a messages (\d+) names (\d+) answers (\d+) "
                                r"activity ([1-9]\d*) saves 0", contacts[i+3])
            require(line and 0 < int(line[2]) <= int(line[1]) and int(line[1]) >= 2,
                    "Post-card contact did not mention the peer")
            require(contacts[i].startswith(f"Interview local {side} ") and
                    re.fullmatch(rf"Contact 2 topic 89a8a last [a-f0-9]+ messages {line[1]} answers {line[3]} "
                                 r"editors 0 completed 1 frame [1-9]\d*", contacts[i+1]) and
                    re.fullmatch(rf"After contact 2 activity [1-9]\d* command {line[4]}", contacts[i+2]),
                    "Meeting postscript or return mismatched")
        return {**review, **card_views(output, [(1, 1)]),
                "local_peers": 2, "cold_cards": 2, "diary_fields": 6, "cancellations": 1,
                "post_card_contacts": 2, "post_card_returns": 2, "speaker_opens": 3, "speaker_returns": 3,
                "card_seats": 2, "card_handoffs": 2, "handoff_messages": 4,
                "card_phone_shared": 1, "card_phone_private": 1, "transferred_fields": 18,
                **card_interviews(output, False)}
    if name == "game-room-vocabulary":
        require(output.strip().splitlines() == [
            "GAME48 dictionaries 5 rows 810 numbers 12960 texts 2430 vacant 2185",
            "Toro word import, filters, repeat, display, cold special-contact and reservation passed",
        ], "Incomplete cold dictionary comparison")
        return {"dictionaries": 5, "initial_words": 810, "numeric_fields": 12960,
                "text_fields": 2430, "vacant_rows": 2185}
    if name == "room_word_reading":
        require(output.strip().splitlines() == [
            "GAME39 kana 83 letters 52 digits 10 mark cases 2",
            "Word reading normalization and conditional NJ arguments passed",
        ], "Incomplete word reading conversion")
        return {"kana": 83, "letters": 52, "digits": 10, "mark_cases": 2}
    if name == "room_input_gate":
        require(output.strip().splitlines() == [
            "GAME0/3 scheduled handoffs 4 busy polls 68",
            "GAME78 default 0 enabled 1 held 0 independent 1 retained 1 fallthrough 1 empty 1",
            "Room event (0,0), (12,5), GAME0/3 ordering, modal edges and Right priority passed",
        ], "Incomplete menu permission and room input checks")
        return {"scheduled_handoffs": 4, "busy_polls": 68, "menu_permissions": 2,
                "independent_rooms": 2, "departed_menus": 1}
    if name == "game-actor-script-index":
        scripts = read_script_index(ROOT)
        records = [line for line in output.splitlines() if line.startswith("Script ")]
        require(len(records) == len(ACTORS), "Missing or duplicate companion script")
        services = set(scripts["Toro"]["game_services"])
        for actor, record in zip(ACTORS, records, strict=True):
            row = scripts[actor]
            require(set(row["game_services"]) == services and sum(row["game_services"].values()) == row["game_calls"],
                    "Unaccounted companion service sites")
            require(record == f"Script {actor} rows {row['instructions']} cases {row['switch_cases']} "
                    f"builtins {sum(row['builtins'].values())} calls {row['game_calls']} "
                    f"services 66 unresolved 0 other 0 bindings {row['game_bindings_sha256']}",
                    f"Unverified script index for {actor}")
        return {"actors": len(records), "decoded_rows": sum(r["instructions"] for r in scripts.values()),
                "switch_rows": sum(r["switch_cases"] for r in scripts.values()),
                "builtin_sites": sum(sum(r["builtins"].values()) for r in scripts.values()),
                "service_sites": sum(r["game_calls"] for r in scripts.values()), "service_ids": len(services),
                "unresolved": 0}
    if name == "game-diary-pages":
        return diary_measurements(output)
    if name == "game-room-memories":
        return archive_measurements(output)
    if name == "game-title-transition":
        return {**read_title_capacity(output), **read_title_buttons(output), **read_returning_players(output)}
    if name == "game-title-clock":
        return read_title_changes(output)
    if name == "game-readoption":
        stages = (("empty", 2, 3, 3), ("mounted", 3, 2, 1), ("cold", 3, 2, 1),
                  ("replacement", 3, 2, 1), ("cancel", 3, 2, 1), ("apply", 3, 0, 0),
                  ("handoff", 3, 0, 0), ("bank0", 3, 0, 0))
        rows = [line for line in output.splitlines() if line.startswith(("System music ", "Title options "))]
        require(len(rows) == len(stages)+1, "Missing a System music or title options event")
        room = re.fullmatch(r"System music room (9|1[0-3]) save_fades 0 return_fades 1 fade_frames 39730 "
                            r"silent_updates 9 title_bank 0 title_update 37", rows[0])
        require(room, "Expected one complete fade on the successful System return")
        settings = rows[1:]
        require(settings == [f"Title options {kind} text {text} effects {se} music {bgm}"
                             for kind, text, se, bgm in stages], "Missing option state at the title transition")
        return {"option_stages": len(settings), "muted_stages": 3, "title_music_requests": 1,
                "room_bank": int(room[1]), "save_fades": 0, "return_fades": 1, "return_frames": 39730,
                "silent_updates": 9, "title_update": 37, **read_replacement_form(output)}
    if name == "game-music-banks":
        lines = [line for line in output.splitlines() if line.startswith(("Bank ", "Music banks "))]
        require(len(lines) == 26 and lines[-1] == (
            "Music banks 25 loops 24 ending 1 settings 5 streams 625 frames 51610909 samples 1362978774"
        ), "Missing music envelope or completion check")
        # Digest of the ordered BOOT names, indices and reference PCM frame counts.
        require(hashlib.sha256("\n".join(lines[:-1]).encode()).hexdigest() ==
                "d952a2e935e2f6e819a9d5594c54005fbc06df1c2b455b9e096b184f973e7cbe", "Missing or out-of-order music bank")
        return {"banks": 25, "loops": 24, "ending": 1, "settings": 5, "streams": 625,
                "frames": 51610909, "samples": 1362978774}
    if name == "game-music-rotation":
        rows = [line for line in output.splitlines() if line.startswith(
            ("Music picker ", "Audio arrival ", "Audio gift ", "Music rotation "))]
        require(len(rows) == 4 and rows[0] == "Music picker groups 4 current 19 cases 84 draws 84 alternates 8 14 17 24"
                and rows[2] == "Audio gift confirm_gain 96 menu_gain 70 cues 12 10 4 6 4 11 5 12 first_activity 1",
                "Missing music picker matrix or first activity")
        arrival = re.fullmatch(r"Audio arrival banks (9|1[0-3]) 2 \1 starts 3 music_queues 9 editor_voices [1-9]\d* "
                               r"room_voices (\d+) silent_keys \d+", rows[1])
        banks = re.fullmatch(r"Music rotation banks (9|1[0-3]) (9|1[0-4]) (9|1[0-4]) waits 600 180 600 "
                             r"outgoing 53 incoming 27 frames 77988 queues 11", rows[3])
        require(arrival and int(arrival[2]) >= 9 and banks and banks[1] == arrival[1] and
                banks[1] != banks[2] and banks[2] != banks[3], "Missing or premature home music transition")
        handoff = [line for line in output.splitlines() if line.startswith("Timed ")]
        require(len(handoff) == 2, "Missing or duplicate timed streams")
        overlap = re.fullmatch(r"Timed overlap effects (\d+) frames (\d+) character (\d+) frames (\d+) "
                               r"completed (\d+)", handoff[0])
        transitions = re.fullmatch(r"Timed music banks (\d+) draws (\d+) pairs (\d+) steady (\d+) fades (\d+) "
                                   r"arrivals (\d+) loops (\d+)", handoff[1])
        require(overlap and transitions, "Malformed simultaneous queue report")
        obs = {"music_groups": 4, "music_choices": 84, "room_bank": int(banks[1]), "next_bank": int(banks[2]),
               "rearmed_bank": int(banks[3]), "deadline_seconds": 600, "retry_seconds": 180,
               "fade_out_ticks": 53, "fade_in_ticks": 27, "tail_frames": 77988, "music_queues": 11}
        fields = ("effects", "effect_frames", "character", "character_frames", "completed",
                  "banks", "draws", "pairs", "steady", "fades", "arrivals", "loops")
        obs.update(("timed_"+field, int(value)) for field, value in
                   zip(fields, overlap.groups()+transitions.groups(), strict=True))
        # The menu and conversation start in different room sessions. Do not mix
        # the two music queues, even when both runs happen to pick the same bank.
        controls = [line for line in output.splitlines() if line.startswith(
            ("Rearm ", "Music rotation ", "Music outing ", "Invitation "))]
        require(len(controls) == 7 and controls[1] == rows[3], "Missing music handoff")
        trip = re.fullmatch(r"Music outing destination ([1-9]\d?) rotation (\d+) away (\d+) home (\d+) "
                            r"activities (\d+) (\d+) fades 3 loads 2 starts 3 quiet (\d+) (\d+) devices 0",
                            controls.pop(2))
        require(trip and trip[2] == banks[3], "Missing outing from the rearmed menu song")
        trip_fields = ("scene", "rotation", "away", "home", "away_activity", "home_activity",
                       "away_quiet", "home_quiet")
        obs.update(("timed_trip_"+key, int(value)) for key, value in
                   zip(trip_fields, trip.groups(), strict=True))
        obs.update(timed_trip_fades=3, timed_trip_preloads=2, timed_trip_starts=3, timed_trip_devices=0)
        extra = [line for line in output.splitlines() if line.startswith(("Options audio ", "Expiry audio "))]
        require(extra == [f"Options audio SE 70 45 15 0 BGM 105 70 35 0 cancel 5 12 home {trip[4]}",
                          "Expiry audio actor 0/4/4 repeats 0 menu 5/0/13 music 10"],
                "Missing option gains, return track or final room cue")
        obs.update(timed_option_se=4, timed_option_bgm=4, timed_expiry_music=10,
                   timed_expiry_repeats=0, timed_expiry_menu=13)
        diary = [line for line in output.splitlines() if line.startswith("Diary audio ")]
        require(diary == ["Diary audio photos 9 12 open 12 turn 6 12 cover 12 delay 35 close 5 12 silent_edges 2 voices 6"],
                "Missing or incorrect dated diary PCM sequence")
        obs.update(timed_diary_voices=6, timed_diary_silent_edges=2, timed_diary_delay=35)
        require(re.fullmatch(r"Rearm state invitation 0 ticks \d+ running 0 argument \d+ current "
                             + banks[2] + r" activity \d+", controls[0]),
                "Missing free menu at the music deadline")
        require(re.fullmatch(r"Invitation Audio arrival banks 10 2 10 starts 3 music_queues 9 "
                             r"editor_voices [1-9]\d* room_voices [1-9]\d* silent_keys 0", controls[2]) and
                controls[3] == "Invitation " + rows[2] and
                controls[4] == "Rearm state invitation 1 ticks 1 running 1 argument 6 current 9 activity 344" and
                controls[5] == "Invitation held controls 6 music 9 menu 0 preload 0",
                "Missing independent invitation at the music deadline")
        obs.update(timed_menu_switch=1, timed_invitation_hold=1, timed_invitation_bank=9,
                   timed_invitation_argument=6, timed_invitation_activity=344)
        routes = [line for line in output.splitlines() if line.startswith("Room rotation ")]
        require(len(routes) == obs["timed_draws"] == 84, "Missing timer draw")
        for line, expected in zip(routes, rotation_routes(), strict=True):
            pair = re.fullmatch(r"Room rotation from (\d+) draw (\d+) to (\d+) offset (\d+) "
                                r"fade (\d+) restart (\d+) simultaneous (\d+)", line)
            require(pair and tuple(map(int, pair.groups())) == expected, "Unexpected timed room transition")
            old, draw, target, offset, _, restart, voices = map(int, pair.groups())
            obs[f"timed_pick_{old}_{draw}"] = target
            obs[f"timed_offset_{old}"] = offset
            obs[f"timed_restart_{target}"] = restart
            obs[f"timed_voices_{old}_{draw}"] = voices
        return rotation_summary({name: {"state": "passed", "observations": obs}})
    if name == "game-roster-history":
        return history_measurements(output)
    if name.endswith("-roster-revisit"):
        return revisit_measurements(name, output)
    if name.endswith("-roster-sweep"):
        return sweep_measurements(name, output)
    if name.endswith("-vm-branches"):
        return vm_branch_measurements(name, output)
    if name.endswith("-vm-situations"):
        return vm_situation_measurements(name, output)
    if name in ("game-save-fields", "game-save-field-layout"):
        actors = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")
        rows = [line for line in output.splitlines() if line.startswith(("Save fields ", "Save layout "))]
        if name == "game-save-fields":
            require(rows == [f"Save fields {actor} exports=26 imports=26 refused=26 version=1 version-refused=1"
                             for actor in actors], "Missing companion save owner or partial rejection")
            return {"actors": 5, "exports": 130, "imports": 130, "refusals": 130, "versions": 5, "bad_versions": 5}
        sites = ("8D1FD 8D382 8D39A", "6B0C2 6B247 6B25F", "66FA3 67128 67140",
                 "6B17A 6B2FF 6B317", "6AF8B 6B110 6B128")
        expected = []
        for actor, addresses in zip(actors, sites):
            builder, save, restore = addresses.split()
            expected.append(f"Save layout {actor} builder={builder} GAME46={save} GAME47={restore} "
                            "fields=26 version=2004-11-16")
        require(rows == expected, "Missing save layout or unexpected field order")
        return {"actors": 5, "source_fields": 130, "builders": 5, "save_calls": 5, "restore_calls": 5}
    if name.endswith(("-visitor-phone", "-visitor-phone-revise")):
        return phone_measurements(name, output)
    if name == "game-robo-visitor-35023":
        events = [line for line in output.splitlines() if line.startswith(
            ("Phone request ", "Phone visit ", "Robo visitor ", "Selection ", "Verified ROBO "))]
        expected = ["Phone request actor 1 choices 4 fields 140 unchanged cards 100"]
        for reply, allowed, message in (("phone", 1, "350de"), ("phone-private", 0, "3a21e")):
            expected += [
                f"Phone visit actor 1 reply {reply} row 601 mask 2 editors {allowed} reviews {allowed} "
                f"refusals {1-allowed} fields 140",
                "Selection 1 site 67d80 topic 1168f row -1",
                "Selection 2 site 67e98 topic 5bdb8 row -1",
                f"Robo visitor reply {reply} row 601 eligible {allowed} report 1168f dispatcher 5bdb8 "
                f"topic 35023 message {message} answers {2*allowed} attempts {2-allowed} usage {1+allowed} "
                "contacts 2 save 1",
                f"Robo visitor reload reply {reply} cards 100 questions 20 contacts 0 save 1"]
        expected.append("Verified ROBO 35023 after shared and withheld local phone replies in eight processes")
        require(events == expected, "Missing visitor contact, retry or saved decision for Robo")
        return {"phone_routes": 2, "phone_direct": 1, "phone_retry": 1, "phone_contacts": 4,
                "phone_processes": 8, "phone_cold_checks": 2}
    if name == "game-audio-frame":
        return audio_frame_measurements(output)
    if name == "game-effect-voices":
        return {**effect_measurements(output), **cue_stream(output, True)}
    if name == "game-destination-seasons":
        return solar_measurements(output)
    if name.endswith("-scene-jobs"):
        return activity_details(name, output, activity_measurements(name, output))
    if name.endswith("-guest-lessons"):
        return guest_lesson_measurements(name, output)
    if name.endswith("-guest-topics"):
        return guest_topic_measurements(name, output)
    if name.endswith("-visitors"):
        return visitor_measurements(name, output)
    if name.endswith("-first-questions"):
        return question_measurements(name, output)
    if name.endswith("-friends-menu"):
        return meeting_measurements(name, output)
    if name.endswith("-day-places"):
        return day_place_measurements(name, output)
    if name.endswith(("-home-offers", "-place-revisits")):
        return offer_measurements(name, output)
    if name.endswith("-earned-trips"):
        return earned_measurements(name, output)
    if name.endswith("-travel-periods"):
        return travel_period_measurements(name, output)
    if name.endswith("-trip-series"):
        return tour_measurements(name, output)
    if name.endswith("-familiar-trips"):
        return familiar_measurements(name, output)
    if name.endswith("-outing-gifts"):
        return gift_measurements(name, output)
    if name.endswith("-location-lesson"):
        return location_measurements(name, output)
    if name.endswith("-rumors"):
        return rumor_measurements(name, output)
    if name.endswith(("-reading-confirmation", "-reading-resume")):
        return reading_measurements(name, output)
    if name.endswith(("-resume-talk", "-resume-lesson")):
        contacts = re.findall(r"^greetings=([01]) topic=0x[0-9a-f]+ answers=(\d+) editor=([01]) completed=1$",
                              output, re.MULTILINE)
        phases = re.findall(r"^room (live|reload) minutes=([0-9]+) action=(talk|lesson)$", output, re.MULTILINE)
        action = name.rsplit("-", 1)[-1]
        resumes = len(re.findall(r"^room resumed ASC \d+$", output, re.MULTILINE))
        require(phases == [("live", "4", action), ("reload", "0", action), ("live", "5", action)] and
                [r[0] for r in contacts] == ["0", "1", "1"] and resumes == 3,
                f"Missing timed or cold contact results for {name}")
        return {"contacts": len(contacts), "greetings": 2, "resumes": resumes,
                "answers": sum(int(r[1]) for r in contacts), "editors": sum(int(r[2]) for r in contacts)}
    if name.endswith("-sustained"):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
        return sustained_series(output, actor)
    if name.endswith("-long-session"):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
        expected = f"Verified actor {actor} after 30 contacts, one cancelled lesson and a cold reload"
        require(output.splitlines().count(expected) == 1, f"Missing long-session reload for {name}")
        return {**long_series(output, actor), "cold_resumes": 1}
    if name.endswith("-room-letters"):
        return letter_visits(name, output)
    if name.endswith("-room-continuity"):
        match = re.search(r"^Verified (\d+) room contacts, diary timer, next-day contact, System saves and cold lesson$",
                          output, re.MULTILINE)
        require(match and int(match.group(1)) == 12 and
                "Verified live midnight, a second-day contact, a cancelled lesson and System save" in output,
                f"Missing contact or rollover checks for {name}")
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
        return {**first_series(output, actor), "live_midnights": 1}
    if name in ("game-out-and-back", "game-named-outings", "game-named-outing-roofs"):
        return travel_measurements(name, output)
    if name.endswith("-additional-outings"):
        actor, scenes, food = EXTRA_OUTINGS[name.split("-")[1]]
        live = re.findall(r"^Actor (\d+) separate lesson (\w+), 4 follow-up questions, activity and memo verified$",
                          output, re.MULTILINE)
        lessons = re.findall(r"^Saved actor (\d+) learned (\w+) fields 28708 1 (\d+) (\d+) 132$",
                             output, re.MULTILINE)
        trips = re.findall(r"^Actor (\d+) trip ([12]) destination (\d+) model \d+ RGB \d+ ASC \d+ then home ASC \d+"
                           r".*?, (manual|automatic) return, deadline (?:[5-9]|10) minutes from departure$",
                           output, re.MULTILINE)
        cold = re.findall(r"^Actor (\d+) destination (\d+) survived System save and cold menu$", output, re.MULTILINE)
        refused = re.findall(r"^Actor (\d+) destination (\d+) refused occupation and resumed at home$",
                             output, re.MULTILINE)
        require(live == [(str(actor), "occupation"), (str(actor), "food")]
                and lessons == [(str(actor), "occupation", "8", "4"), (str(actor), "food", "128", "2")]
                and len(set(scenes)) == 13 and set(food) <= set(scenes)
                and trips == [(str(actor), trip, str(scene), route) for scene in scenes
                              for trip, route in (("1", "manual"), ("2", "automatic"))]
                and cold == [(str(actor), str(scene)) for scene in scenes]
                and refused == [(str(actor), str(scene)) for scene in food],
                f"Missing lesson, outing, refusal or cold restore for {name}")
        return {"lessons": len(lessons), "destinations": len(scenes), "trips": len(trips),
                "cold_menus": len(cold), "refusals": len(refused), **travel_measurements(name, output)}
    if name.endswith("-vocabulary-capacity"):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
        lines = [s for s in output.splitlines() if s.startswith("Dictionary ")]
        require(lines == [f"Dictionary {actor} lessons 439 answers 1319 capacity 437 recent 163 replacement 164"
                          " cancel 165 cleared 19 flags 11 reuse 165 snapshots 6"],
                f"Missing or incomplete word capacity exercise for {name}")
        return {"lessons": 439, "answers": 1319, "free_slots": 437, "replaced": 164, "preserved": 163,
                "reused": 165, "cancellations": 1, "snapshots": 6}
    if name.endswith("-lesson-categories"):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
        traits, details = contact_lessons(actor)
        details.update(follow_up_lessons(actor))
        details.update(trait_histories(actor, output))
        details.update(sender_history(actor, output))
        details.update(town_lesson(actor, output))
        details.update(profile_name_log(actor, output))
        details.update(read_lesson_replies(actor, output))
        details.update(read_species(actor, output))
        details.update(read_repeat_labels(actor, output))
        if actor == 4:
            details.update(childhood_named=6, childhood_fallback=9, childhood_restored=3, childhood_removed=3)
        forms = []
        for gender in (1, 2):
            if actor == 1:
                forms.append("Robo place actor 1 subtypes 1 groups 1 positive 19 negative 0 serial 1")
            forms.append(f"Player forms actor {actor} gender {gender} returned {details['form_cases']//2}")
        history, interval = details["history_topics"], details["history_intervals"]
        rows = [line for line in output.splitlines()
                if line.startswith(("Actor ", "Trait lessons ", "Repeated traits ", "History actor ",
                                    "Robo greetings ", "Robo series ", "Prompt traits ", "City story ",
                                    "Robo birthdays ", "Robo work study ", "Robo age checks ", "Robo place ",
                                    "Player forms ", "Toro heartbreak ", "Toro partner ", "Snack actor ",
                                    "Time together ", "Habit traits ", "Hourly plan ", "Missed show ",
                                    "Recipe age ", "First day ", "Toro bonus ", "Contest traits ",
                                    "Robo contest ", "Usagi party ", "Inu memories ", "Break traits ",
                                    "Inu free time ", "Inu age replies ", "Inu partner names ",
                                    "Family traits ", "Kaeru family ", "Gift traits ",
                                    "Inu thread story ", "Toro romance spellings ", "Kaeru childhood "))]
        require(rows == [
            f"Actor {actor} completed lessons 19 alternatives 614 paths 633 answers 5496 errors 0",
            f"Actor {actor} repeat lessons 76 homophones 19",
            *(f"Trait lessons actor {actor} subtypes 1 groups 1 positive {yes} negative {19-yes} serial 1"
              for yes in (0, 19, 0, 19)),
            f"Repeated traits actor {actor} pools 2 initial 2 draws 88 answers 528 returned 352",
            *(["Actor 1 first card interview row 601 answer 2 relation 66 address 3 keyboard none asks 4 returns 1",
               "Robo greetings first 7 interval 700 repeat 7 returns 14",
               "Robo series cold 3 taught 1 replay 2 opened 6",
               *(["Actor 1 first card interview row 601 answer 2 relation 66 address 3 keyboard none asks 4 returns 1"] * 2),
               "Robo birthdays both 2 player 2 visitor 2 neither 2",
               "Robo work study profiles 4 topics 5 direct 20 replacements 4 age replies 8",
               "Contest traits actor 1 subtypes 1 groups 2 positive 19 negative 19 serial 2",
               "Robo contest returned 8",
               "Robo age checks birthdays 2 before 2 on 2"] if actor == 1 else []),
            *(["Inu memories age 14 returned 9 age 15 returned 9"] if actor == 3 else []),
            *forms,
            *([f"Snack actor {actor} hours 24 answered 88 retried 2"] if actor in (0, 4) else []),
            *(["Time together topics 2 returned 12 retried 2",
               "Habit traits actor 0 subtypes 1 groups 1 positive 19 negative 0 serial 1",
               "Hourly plan learned 163 returned 46 retried 1",
               "Missed show returned 288 yesterday 36",
               "Recipe age 20 retried 1 age 21 returned 4",
               "First day Toro profiles 4 callbacks 72 returned 16",
               "Toro bonus groups 4 returned 8",
               "Toro romance spellings declined 1 answered 2"] if actor == 0 else []),
            *(["First day Usagi profiles 2 callbacks 40 returned 8",
               "Usagi party named 2 fallback 2"] if actor == 2 else []),
            *(["First day Inu profiles 4 callbacks 76 returned 20",
               *(["Break traits actor 3 subtypes 1 groups 1 positive 19 negative 0 serial 1"] * 2),
               "Inu free time profiles 2 callbacks 38 returned 4",
               "Inu age replies original 6 adjusted 6 clamped 2",
               "Inu partner names asked 4 retried 2",
               "Gift traits actor 3 subtypes 1 groups 1 positive 19 negative 0 serial 1",
               "Inu thread story named 2 plain 2"] if actor == 3 else []),
            *(["Family traits actor 4 subtypes 1 groups 1 positive 19 negative 0 serial 1",
               "Kaeru family named 2 fallback 2",
               "Kaeru childhood named 6 fallback 9 restored 3 removed 3"] if actor == 4 else []),
            *([f"History actor {actor} first {history} interval {interval} redraws {2*history} restored {history}"]
              if history else []),
            *(f"Prompt traits actor {actor} subtypes {n} groups 1 positive {19*n-no} negative {no} serial {n}"
              for n, no in traits),
            *(["Toro heartbreak learned 1 no 1 cancelled 1 repeated 3 restored 3",
               "Toro partner new 2 received 2 introduced 2"] if actor == 0 else []),
            *(["City story actor 4 learned 1 row 163 uses 1 returned 1"] if actor == 4 else []),
        ], f"Missing or incomplete lesson paths for {name}")
        return {"categories": 18, "redo": 1, "alternatives": 614, "paths": 633, "answers": 5496,
                "repeats": 76, "homophones": 19, "trait_pools": 2, "trait_draws": 88,
                "trait_answers": 528, "trait_returns": 352, **details}
    if name.endswith(("-room-wake", "-sleep-replies")):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
        if name.endswith("-sleep-replies"):
            choices = (70, 33, 144, 69, 69)[actor]
            attempts = 2 * choices + 5
            nested = 2 if not actor else 0
            matches = re.findall(r"^Actor (\d+) sleep responses (\d+) attempts (\d+) completed (\d+) "
                                 r"additional answers (\d+) errors (\d+)$", output, re.MULTILINE)
            require(matches == [tuple(map(str, (actor, choices, attempts, attempts, nested, 0)))],
                    f"Missing or incomplete wake-up replies for {name}")
            return {"responses": choices, "paths": attempts, "extra_answers": nested}
        outcomes = re.findall(r"^Actor (\d+) stayed asleep then woke for (\w+) prompts (\d+) "
                              r"saved contacts delta (\d+)$", output, re.MULTILINE)
        rests = re.findall(r"^Night 21:10 mood 4 posture 7 activity [1-9]\d* controls(.*?) frame (\d+)$",
                           output, re.MULTILINE)
        require(outcomes == [(str(actor), "talk", "1", "1"), (str(actor), "lesson", "0", "0")]
                and len(rests) == 4 and all(rests[i][0].endswith(" 145") and not rests[i+1][0]
                and int(rests[i+1][1]) > int(rests[i][1]) for i in (0, 2)),
                f"Missing wake choice, continued rest or save for {name}")
        dreams = re.findall(r"^Dream 315 serial ([1-9]\d*) start ([1-9]\d*) released ([01]) "
                            r"mood (\d+) wake (\d+)$", output, re.MULTILINE)
        require(len(dreams) == 2 and dreams[0][:2] == dreams[1][:2]
                and all(int(dreams[i][1]) > int(rests[2*i+1][1]) for i in range(2))
                and [d[2:] for d in dreams] == [("1", "4", "146"), ("0", "5", "150")],
                f"Missing paired completed and live dream wakes in {name}")
        return {"declined": len(outcomes), "woken": len(outcomes), "saved_contacts": 1}
    if name.endswith("-room-night"):
        actor = ("toro", "robo", "usagi", "inu", "kaeru").index(name.split("-")[1])
        samples = re.findall(r"^Night (\d+:\d+) mood (\d+) posture (\d+) activity ([1-9]\d*) "
                             r"controls((?: \d+)*) frame (\d+)$", output, re.MULTILINE)
        frames = [int(s[5]) for s in samples]
        require([s[0] for s in samples] == ["21:4", "21:10", "21:20", "7:0", "7:1", "8:1"]
                and frames == sorted(set(frames)) and samples[0][1] == "3" and samples[1][1] == "4"
                and all(s[1] in ("4", "5") and s[2] == "7" for s in samples[1:4])
                and samples[4][1] == "3" and samples[5][1] == "0"
                and f"Actor {actor} woke, cancelled a lesson and saved day 2" in output,
                f"Missing sleep, wake or save in {name}")
        require(all(s[3] in (("315",) if s[1] == "5" else ("313", "314")) for s in samples[1:4]),
                f"Wrong sleeping or dreaming motion in {name}")
        wake = 146  # Each sampled activity has returned, including ASC 315's mood change.
        require(samples[4][4].split()[:1] == [str(wake)], f"Wrong wake-up action in {name}")
        return {"activities": len(samples), "wake_action": wake, "saved_day": 2}
    if name.endswith("-room-invitations"):
        return room_invitation_measurements(name, output)
    if name == "game-room-talk-roster" or name.endswith(("-answers", "-catalog")) or "-quiz-" in name:
        return dialogue_measurements(name, output)
    return {}


class SwitchCoverage:
    """Combine the arms selected by dispatch, including each terminal default."""

    def __init__(self, data, size, expected, cases):
        require(len(data) == 6*expected and re.fullmatch("[0-9a-f]+", data), "Malformed switch layout")
        self.sites = []
        self.count = 0
        self.mask = 0
        self.size = size
        last = -1
        for offset in range(0, len(data), 6):
            value = int(data[offset:offset+6], 16)
            site, width = value >> 6, (value & 63)+1
            require(last < site < size, "Unordered or misplaced switch")
            self.sites.append((site, self.count, width))
            self.count += width
            last = site
        require(self.count == cases+expected, "Switch choices disagree with the original index")

    def add(self, seen, raw):
        require(raw and len(raw) == 2*((self.count+7)//8) and re.fullmatch("[0-9a-f]+", raw),
                "Missing or malformed switch result")
        bits = int.from_bytes(bytes.fromhex(raw), "little")
        require(bits.bit_length() <= self.count, "Switch mask extends past the last arm")
        seen_bytes = seen.to_bytes((self.size+7)//8, "little")
        for site, start, width in self.sites:
            hit = (bits >> start) & ((1 << width)-1)
            require(bool(hit) == bool(seen_bytes[site//8] & (1 << (site%8))),
                    "Switch arms disagree with the observed dispatches")
        self.mask |= bits

    def procedures(self, layout):
        # The first character of each group is the first tested case.
        # The last is the default even when it merely ends the switch.
        packed, start, pos = [], 0, 0
        for group in layout:
            end = start+(group & 1023)
            entries = []
            while pos < len(self.sites) and self.sites[pos][0] < end:
                site, shift, width = self.sites[pos]
                require(site > start, "Switch at procedure entry")
                entries.append(f"{(self.mask >> shift) & ((1 << width)-1):0{width}b}"[::-1])
                pos += 1
            packed.append(".".join(entries))
            start = end
        require(pos == len(self.sites) and start == self.size, "Unbound switch sites")
        return packed


def merge_outcomes(sites, outcomes, size, seen, raw, label):
    require(raw and len(raw) == 2*((len(sites)+3)//4) and re.fullmatch("[0-9a-f]+", raw),
            f"Missing or malformed {label} outcomes")
    bits = bytes.fromhex(raw)
    if len(sites) % 4:
        require(not bits[-1] >> (2*(len(sites)%4)), f"Nonzero {label} padding")
    locations = seen.to_bytes((size+7)//8, "little")
    for i, site in enumerate(sites):
        outcome = (bits[i//4] >> (2*(i%4))) & 3
        require(bool(outcome) == bool(locations[site//8] & (1 << (site%8))),
                f"{label} outcome disagrees with command coverage")
        outcomes[i] |= outcome


class CallCoverage:
    """Group each main script's four call forms by the procedure making the call."""

    def __init__(self, data, size, opcodes):
        expected = [opcodes.get(f"0x{op:02x}", 0) for op in range(0x20, 0x24)]
        require(len(data) == 6*sum(expected) and re.fullmatch("[0-9a-f]+", data), "Malformed call layout")
        self.sites, self.kinds, self.size = [], [], size
        inventory = [0]*4
        last = -1
        for offset in range(0, len(data), 6):
            value = int(data[offset:offset+6], 16)
            site, op, mounted = value >> 3, value & 3, bool(value & 4)
            require(last < site < size and not (op >= 2 and mounted), "Invalid call site")
            inventory[op] += 1
            self.sites.append(site)
            # Direct to a packaged procedure, direct to another target or indirect.
            self.kinds.append(2 if op >= 2 else int(not mounted))
            last = site
        require(inventory == expected, "Call forms disagree with companion index")
        self.outcomes = bytearray(len(self.sites))

    def add(self, seen, raw):
        merge_outcomes(self.sites, self.outcomes, self.size, seen, raw, "call")

    def procedures(self, layout):
        result = []
        first = start = 0
        for group in layout:
            stop = start + (group & 1023)
            row = []
            while first < len(self.sites) and self.sites[first] < stop:
                kind, value = self.kinds[first], self.outcomes[first]
                require(self.sites[first] > start and (kind != 1 or not (value & 1)),
                        "Invalid call position or entry into an unpackaged target")
                row.append(f"{(kind<<2)|value:x}")
                first += 1
            result.append("".join(row))
            start = stop
        require(first == len(self.sites) and start == self.size, "Unbound call sites")
        return result


class ConditionalCoverage:
    """Fold private per-run outcomes into anonymous counts for each procedure."""

    def __init__(self, mask, size, expected, switches=None, calls=None):
        self.switches = switches
        require(len(mask) == 2*((size+7)//8) and re.fullmatch("[0-9a-f]+", mask),
                "Malformed conditional layout")
        self.positions = int.from_bytes(bytes.fromhex(mask), "little")
        require(self.positions.bit_length() <= size and self.positions.bit_count() == expected,
                "Invalid conditional count or nonzero padding")
        self.size = size
        self.sites = [byte*8+i for byte, value in enumerate(bytes.fromhex(mask))
                      for i in range(8) if value & (1 << i)]
        if switches is not None:
            require(switches.size == size and not set(self.sites).intersection(p for p, _, _ in switches.sites),
                    "Switch and conditional layouts overlap")
        if calls is not None:
            require(switches is not None and calls.size == size and
                    not set(calls.sites).intersection(self.sites) and
                    not set(calls.sites).intersection(p for p, _, _ in switches.sites),
                    "Call, switch or conditional layouts overlap")
        self.calls = calls
        self.edges = bytearray(expected)

    def add(self, seen, raw):
        merge_outcomes(self.sites, self.edges, self.size, seen, raw, "conditional")

    def procedures(self, layout):
        # Publish one outcome digit per conditional, grouped by the
        # owning procedure. No bytecode, offsets or operands leave the run.
        result = []
        mask, used, width = self.positions, 0, 0
        for group in layout:
            length = group & 1023
            count = (mask & ((1 << length)-1)).bit_count()
            require(length and not (mask & 1), "Invalid conditional layout in procedure")
            result.append("".join(str(v) for v in self.edges[used:used+count]))
            mask >>= length
            used += count
            width += length
        require(not mask and used == len(self.edges) and width == self.size, "Unbound conditional sites")
        return result


def trace_members(records, actor, number, expected, size, *, route=False, retry=False, roster=False,
                  decisions=None, rating=None):
    """Read one mask in the original, switch-free command order."""
    rows = [s for s in records if s.startswith(("direct_commands", "route_commands", "retry_commands", "roster_commands"))]
    require(len(rows) == 1, f"Expected exactly one command mask for {actor}")
    require(route + retry + roster <= 1, "Ambiguous command trace owner")
    header = f"direct_commands actor={number} reports"
    if route or retry or roster:
        kind = "route" if route else "retry" if retry else "roster"
        header = f"{kind}_commands actor={number} profile"
    match = re.fullmatch(rf"{header}={expected} total={size} "
                         rf"seen=([1-9]\d*) mask=([0-9a-f]{{{2*((size+7)//8)}}})"
                         r"(?: edges=([0-9a-f]+))?(?: switches=([0-9a-f]+))?(?: calls=([0-9a-f]+))?", rows[0])
    require(match, f"Wrong command record for {actor}")
    seen = int.from_bytes(bytes.fromhex(match[2]), "little")
    require(seen.bit_length() <= size and seen.bit_count() == int(match[1]),
            f"Wrong command padding or count for {actor}")
    if rating is not None:
        # Inspect the source mask, never the accumulated decisions.edges.
        require(route and (actor, number, expected) == ("Toro", 0, 32) and decisions is not None and match[3],
                "Wrong source for the starting word test")
        layout, row = rating
        group = rating_topic(row, visited=False)
        require(group < len(layout) and layout[group] == (3072 | 53), "Wrong starting word procedure")
        start = sum(cell & 1023 for cell in layout[:group])
        site = start + 16
        positions = [i for i, pc in enumerate(decisions.sites) if start <= pc < start+53]
        require(len(positions) == 1 and decisions.sites[positions[0]] == site, "Wrong starting word guard")
        ordinal = positions[0]
        directions = bytes.fromhex(match[3])
        require(ordinal//4 < len(directions) and ((directions[ordinal//4] >> (2*(ordinal%4))) & 3) == 3
                and ((seen >> start) & ((1 << 53)-1)) == (1 << 53)-1,
                "Profile 32 did not observe both starting word paths")
    if decisions is not None:
        decisions.add(seen, match[3])
        if decisions.switches is not None:
            decisions.switches.add(seen, match[4])
        else:
            require(match[4] is None, "Unbound switch result")
        if decisions.calls is not None:
            decisions.calls.add(seen, match[5])
        else:
            require(match[5] is None, "Unbound call result")
    return seen


def join_procedures(layout, size, primary, later, conditions, calendar, callbacks, routes=(), decisions=None):
    """Combine visit flags in source order. Count each dispatched instruction once."""
    require(not routes or len(routes) == len(ROUTE_PROFILES), "Incomplete route groups")
    routes = list(routes)
    digits = 9 if routes else 7
    cells = []
    for group, callback in zip(layout, callbacks, strict=True):
        width = group & 1023
        loaded, ordinary = bool(group & 1024), bool(group & 2048)
        mask = (1 << width) - 1
        a, b = primary & mask, later & mask
        c = conditions & mask
        d = calendar & mask
        require(callback in (0, 1, 2, 3) and (not callback or (not ordinary and d & 1)),
                "Missing callback dispatch or overlapping roster entry")
        visited = a | b | c | d
        flags = 0
        for n, trace in enumerate(routes):
            reached = trace & mask
            visited |= reached
            flags |= bool(reached) << n
            routes[n] >>= width
        count = visited.bit_count()
        require(0 < group < 4096 and width and (loaded or not (count or ordinary)),
                "Procedure outside the loaded conversation image")
        cells.append(group | (count << 12) | (bool(a) << 22)
                     | (bool(b) << 23) | (bool(c) << 24) | (bool(d) << 25) | (callback << 26)
                     | (flags << 28))
        primary >>= width
        later >>= width
        conditions >>= width
        calendar >>= width
        size -= width
    require(not size and not primary and not later and not conditions and not calendar and not any(routes),
            "Different script and trace lengths")
    if decisions is not None:
        require(routes, "Missing routes in decision map")
        bundle = {"procedures": "".join(f"{cell:0{digits}x}" for cell in cells),
                  "decisions": decisions.procedures(layout)}
        if decisions.switches is not None:
            bundle["switches"] = decisions.switches.procedures(layout)
        if decisions.calls is not None:
            bundle["calls"] = decisions.calls.procedures(layout)
        return bundle
    return "".join(f"{cell:0{digits}x}" for cell in cells)


def route_map(results, lines, actor, number, size, seen, decisions=None, *, rating=None):
    """Measure further dispatches from standalone scenarios on the same actor program."""
    masks = [0] * len(ROUTE_PROFILES)
    for n, name, profile, counters in route_observations(results, actor.lower()):
        if "choice_starting" in counters:
            require(name == RATING_TEST and rating is not None, "Missing starting word layout")
        bits = trace_members(lines[name], actor, number, profile, size, route=True, decisions=decisions,
                             rating=rating if name == RATING_TEST else None)
        counters.update(route_profile=profile, route_commands=bits.bit_count(),
                        additional_commands=(bits & ~seen).bit_count())
        seen |= bits
        masks[n] |= bits
    return masks


PARTNER_TEST = "game-room-talk-state"


def room_test_traces(records):
    # The runner binds the two sides of each pair and each opening gift before sorting by owner.
    # Require exactly one group for each resident, in published order.
    rows = [s for s in records if s.startswith(("direct_commands", "route_commands",
                                                "retry_commands", "roster_commands"))]
    width = len(ROOM_PROGRAMS)
    require(len(rows) == len(ACTORS)*width and all(
        rows[number*width + column].startswith(f"route_commands actor={number} profile={profile} ")
        for number in range(len(ACTORS)) for column, profile in enumerate(ROOM_PROGRAMS)),
        "Missing, foreign or repeated room test trace")
    return [rows[n:n+width] for n in range(0, len(rows), width)]


def add_room_visits(counters, rows, actor, number, size, prior, masks, decisions):
    for seen in masks:
        prior |= seen
    for (profile, role), row in zip(ROOM_PROGRAMS.items(), rows, strict=True):
        bits = trace_members([row], actor, number, profile, size, route=True, decisions=decisions)
        key = f"{actor.lower()}_{role}"
        counters[key+"_commands"] = bits.bit_count()
        counters[key+"_additional"] = (bits & ~prior).bit_count()
        prior |= bits
        masks[0] |= bits


CONTROL_PROFILES = ((21, 46, 47, 48), (21, 46, 47, 48), (21, 46, 47, 48), (21, 46, 47), (21, 46, 47, 48))


def selection_masks(actor, layout, traces):
    """Mark the sources for each procedure and count their union once."""
    direct, second, third, backup = traces
    retry = second | third | backup
    combined = direct | retry
    members = []
    left = list(traces)
    for group in layout:
        width = group & 1023
        mask = (1 << width) - 1
        digit = sum(bool(v & mask) << n for n, v in enumerate(left))
        members.append(format(digit, "x"))
        left = [v >> width for v in left]
    require(not any(left), f"Invalid selection trace width for {actor}")
    coverage = dict(direct_commands=direct.bit_count(), retry_commands=retry.bit_count(),
                    second_commands=second.bit_count(), third_commands=third.bit_count(),
                    backup_commands=backup.bit_count(), shared_commands=(direct & retry).bit_count(),
                    condition_commands=combined.bit_count())
    return combined, "".join(members), coverage


def selection_records(name, records):
    retries = [s for s in records if s.startswith("retry_commands")]
    if name != "game-topic-conditions":
        require(not retries, f"Unexpected replacement trace in {name}")
        return
    rows = [s for s in records if s.startswith(("direct_commands", "retry_commands"))]
    expected = [(i, p) for i, batch in enumerate(CONTROL_PROFILES) for p in batch]
    require(len(rows) == len(expected), "Missing or duplicate command trace in condition tests")
    groups = [[] for _ in ACTORS]
    scripts = read_script_index(ROOT)
    for (i, profile), row in zip(expected, rows, strict=True):
        actor = ACTORS[i]
        trace_members([row], actor, i, 1 if profile == 21 else profile, scripts[actor]["instructions"],
                      retry=profile != 21)
        groups[i].append(row)
    return groups


# Six independent sweeps start in the first test. The relationship sweep
# belongs to revisit. Usagi has two guarded exits and no replacement in each.
ROSTER_GROUPS = {f"game-{actor.lower()}-roster-{mode}": (i, start, stop)
                 for i, actor in enumerate(ACTORS)
                 for mode, start, stop in (("sweep", 0, 6), ("revisit", 6, 7))}


def roster_records(name, records):
    rows = [s for s in records if s.startswith("roster_commands")]
    if name not in ROSTER_GROUPS:
        require(not rows, f"Unexpected ordinary replacement in {name}")
        return
    i, start, stop = ROSTER_GROUPS[name]
    profiles = [] if i == 2 else range(start, stop)
    require(len(rows) == len(profiles) and all(
        row.startswith(f"roster_commands actor={i} profile={p} ") for row, p in zip(rows, profiles)),
        f"Wrong ordinary replacement reports in {name}")
    return rows


def roster_sources(results, lines, layout, a, b, size, decisions):
    """Retain the two direct sources, then each replacement group, per procedure."""
    require(ROSTER_GROUPS[a][0] == ROSTER_GROUPS[b][0] and ROSTER_GROUPS[a][1] == 0
            and ROSTER_GROUPS[b][1] == 6, "Mismatched roster traces")
    batches = []
    members = [0] * 9
    for table, name in enumerate((a, b)):
        i, start, stop = ROSTER_GROUPS[name]
        expected = 6 if table == 0 else (11, 13, 9, 9, 7)[i]
        traces = roster_records(name, lines[name])
        records = [s for s in lines[name] if not s.startswith("roster_commands")]
        direct = trace_members(records, ACTORS[i], i, expected, size, decisions=decisions)
        members[table] = direct
        obs = results[name]["observations"]
        union = 0
        for p in range(start, stop):
            bits = 0 if i == 2 else trace_members([traces[p-start]], ACTORS[i], i, p, size,
                                                   roster=True, decisions=decisions)
            prefix = TOPIC_STATES[p]
            require(bool(bits) == bool(obs[prefix+"retry"]), f"Unexpected retry mask for {name}")
            members[p+2] = bits
            obs[prefix+"replacement_commands"] = bits.bit_count()
            union |= bits
        obs.update(direct_commands=direct.bit_count(), roster_commands=(direct | union).bit_count(),
                   replaced_commands=union.bit_count(), overlap_commands=(direct & union).bit_count())
        batches.append(direct | union)
    # A packed cell is a set of sources. A visit can belong to many sets.
    cells = []
    for group in layout:
        width = group & 1023
        mask = (1 << width) - 1
        flags = sum(bool(v & mask) << n for n, v in enumerate(members))
        cells.append(f"{flags:03x}")
        members = [v >> width for v in members]
    require(not any(members), f"Invalid ordinary trace width for {a}")
    return batches[0], batches[1], "".join(cells)


def trace_topic_exits(layout, size, exits, mask):
    """Match three actual command positions for every observed return."""
    sites = mask.to_bytes((size+7)//8, "little")
    starts = []
    pos = 0
    for group in layout:
        starts.append(pos)
        pos += group & 1023
    require(pos == size and mask >> size == 0, "Invalid command stream for returns")

    def visited(at):
        return bool(sites[at//8] & (1 << (at % 8)))

    checked = []
    for row in exits.split("."):
        index = int(row[:3], 16)
        parts = [row[:3]]
        for k in range(3, len(row), 3):
            value = int(row[k:k+3], 16)
            offset = value >> 2
            require(not (value & 1) and 3 <= offset < (layout[index] & 1023), "Bad topic return index")
            pc = starts[index] + offset
            hit = visited(pc)
            require(hit == visited(pc-1) == visited(pc-2), "Incomplete topic return")
            parts.append(f"{value | int(hit):03x}")
        checked.append("".join(parts))
    return checked


def program_map(results, lines):
    """Join script layout, ordinary and calendar visits, and individually checked routes."""
    index = "game-actor-script-index"
    names = [f"game-{a.lower()}-roster-{m}" for a in ACTORS for m in ("sweep", "revisit")]
    guided = "game-topic-conditions"
    calendars = [f"game-{a.lower()}-catalog" for a in ACTORS]
    needed = [index, guided, PARTNER_TEST, *names, *calendars]
    routes = [name for actor in ACTORS for _, name, *_ in route_tests(actor.lower())]
    if any(results.get(name, {}).get("state") != "passed" for name in (*needed, *routes)):
        return {}
    for name in needed:
        record = results[name]
        script = "test_room_script_index.py" if name == index else "test_room_text.py"
        require(record["programs"] == ["room-talk-state-tests.exe"] and record["scripts"] == [script],
                f"Wrong conversation runner for {name}")
    layouts = [s for s in lines[index] if s.startswith("program_layout")]
    require(len(layouts) == len(ACTORS), "Missing or duplicate script layout")
    scripts = read_script_index(ROOT)
    totals = results[index]["observations"]
    scenarios = selection_records(guided, lines[guided])
    controls = results[guided]["observations"]
    room_groups = room_test_traces(lines[PARTNER_TEST])
    room_counts = results[PARTNER_TEST]["observations"]
    cells = {}
    for i, (actor, row) in enumerate(zip(ACTORS, layouts, strict=True)):
        index_row = scripts[actor]
        size = index_row["instructions"]
        entries = index_row["opcodes"]["0x30"]
        match = re.fullmatch(rf"program_layout actor={i} ranges=([1-9]\d*) bytes=([1-9]\d*) "
                             rf"groups={entries} cells=([0-9a-f]{{{3*entries}}}) conditions=([0-9a-f]+) "
                             r"switches=([0-9a-f]+) calls=([0-9a-f]+) draw_defaults=([01]+) "
                             r"word_checks=([01.]+) exits=([0-9a-f.]+) choices=([0-9a-f]{64})", row)
        require(match and int(match[2]) <= index_row["code_size"], f"Wrong layout for {actor}")
        require(hashlib.sha256(match[9].encode("ascii")).hexdigest() == EXIT_LAYOUTS[actor],
                f"Wrong ordinary return layout for {actor}")
        layout = [int(match[3][j:j+3], 16) for j in range(0, 3*entries, 3)]
        groups = sum(bool(v & 1024) for v in layout)
        ordinary = sum(bool(v & 2048) for v in layout)
        compiled = sum(v & 1023 for v in layout if v & 1024)
        require(groups == int(match[1]) + (2 if i == 0 else 0) and ordinary == FIRST_ROSTER[i][0],
                f"Unexpected grouped ranges or missing topics for {actor}")
        binary_count = sum(index_row["opcodes"][op] for op in ("0x11", "0x12"))
        switches = SwitchCoverage(match[5], size, index_row["opcodes"]["0x13"], index_row["switch_cases"])
        calls = CallCoverage(match[6], size, index_row["opcodes"])
        decisions = ConditionalCoverage(match[4], size, binary_count, switches, calls)
        a, b = names[2*i:2*i+2]
        initial, repeat, sources = roster_sources(results, lines, layout, a, b, size, decisions)
        traces = [0]*4
        for n, (key, line) in enumerate(zip(CONTROL_PROFILES[i], scenarios[i], strict=True)):
            traces[n] = trace_members([line], actor, i, key if n else 1, size, retry=bool(n), decisions=decisions)
        extra, choices, counts = selection_masks(actor, layout, traces)
        catalog = calendars[i]
        reports = 5 if i in CALENDAR_INPUTS else 4
        calendar = trace_members(lines[catalog], actor, i, reports, size, decisions=decisions)
        events = [s for s in lines[catalog] if s.startswith("callback_outcomes")]
        require(len(events) == 1, f"Missing callback list for {actor}")
        measured = results[catalog]["observations"]
        count = CALENDAR_ROSTER[i][0]
        record = re.fullmatch(rf"callback_outcomes actor={i} rows={count} cells=([0-3]{{{entries}}})", events[0])
        require(record and measured.get("resident_callbacks") == count, f"Wrong calendar trace for {actor}")
        outcomes = list(map(int, record[1]))
        classes = tuple(outcomes.count(x) for x in (1, 2, 3))
        require(classes == ((131, 5, 1), (113, 0, 0), (115, 1, 0), (133, 0, 0), (113, 0, 0))[i],
                f"Unexpected cold callback returns for {actor}")
        measured.update(direct_commands=calendar.bit_count(), callbacks=sum(classes),
                        additional_commands=(calendar & ~(initial | repeat | extra)).bit_count(),
                        trained_only=classes[1], mixed=classes[2])
        # match[9] is the original, checked return order, with visit bits clear.
        rating = (layout, match[9].split(".")[914]) if actor == "Toro" else None
        masks = route_map(results, lines, actor, i, size, initial | repeat | extra | calendar,
                           decisions, rating=rating)
        add_room_visits(room_counts, room_groups[i], actor, i, size, initial | repeat | extra | calendar,
                           masks, decisions)
        cells[actor] = join_procedures(layout, size, initial, repeat, extra, calendar, outcomes, masks, decisions)
        totals[actor.lower()+"_conditionals"] = binary_count
        totals[actor.lower()+"_fall_only"] = decisions.edges.count(1)
        totals[actor.lower()+"_jump_only"] = decisions.edges.count(2)
        totals[actor.lower()+"_both"] = decisions.edges.count(3)
        cells[actor]["word_checks"] = match[8]
        request_counts = word_counts(actor, layout, cells[actor]["decisions"], match[8])
        request_counts.update(ordinary_counts(layout, cells[actor]["decisions"]))
        for key, count in request_counts.items():
            totals[actor.lower()+"_"+key] = count
        cells[actor]["draw_defaults"] = match[7]
        totals[actor.lower()+"_bounded_draws"] = checked_draw_defaults(
            cells[actor]["switches"], match[7], match[7].count("1"))
        totals[actor.lower()+"_switches"] = len(switches.sites)
        totals[actor.lower()+"_arms"] = switches.count
        totals[actor.lower()+"_selected_arms"] = switches.mask.bit_count()
        totals[actor.lower()+"_call_sites"] = len(calls.sites)
        totals[actor.lower()+"_call_targets"] = calls.outcomes.count(1)
        totals[actor.lower()+"_call_other"] = calls.outcomes.count(2)
        totals[actor.lower()+"_call_mixed"] = calls.outcomes.count(3)
        totals[actor.lower()+"_call_unmounted"] = calls.kinds.count(1)
        cells[actor]["selection_paths"] = choices
        for field, value in counts.items():
            controls[actor.lower()+"_"+field] = value
        controls[actor.lower()+"_additional_commands"] = (extra & ~(initial | repeat)).bit_count()
        for tag, count in (("loaded_commands", compiled), ("loaded_procedures", groups),
                           ("loaded_bytes", int(match[2])), ("ordinary_entries", ordinary)):
            totals[actor.lower()+"_"+tag] = count
        cells[actor]["roster_paths"] = sources
        visited = initial | repeat | extra | calendar
        for trace in masks:
            visited |= trace
        exits = trace_topic_exits(layout, size, match[9], visited)
        counts = topic_exit_counts(actor, cells[actor]["procedures"], 9, exits)
        cells[actor]["returns"] = exits
        totals.update({actor.lower()+"_topic_exit_"+k: n for k, n in counts.items()})
        order_checks = checked_condition_order(actor, cells[actor], match[10])
        totals.update({actor.lower()+"_choice_"+k: n for k, n in order_checks.items()})
        results[b]["observations"]["additional_commands"] = (repeat & ~initial).bit_count()
    return cells


DEFAULT_SLOT_CHECKS = (8, 3, 0)
ROUTE_COMMANDS = {name: (number, actor, profile, programs, script)
                  for number, actor in enumerate(ACTORS)
                  for _, name, profile, programs, script in route_tests(actor.lower())}


# (actor, route) -> first, second, third request pairs, distinct sites and
# SHA-256 of the sorted roster ranks, prior choices and final filter indices.
WORD_REQUESTS = {
    (0, 32): (3, 54, 2, 58, "1d4ddc2095547dc66f14e9fd7805f101dd04e23bc6597329d46079601541d1dc"),
    (1, 32): (1, 17, 5, 23, "c62d80ea3aa934eb5434c38e3e6b1503d6041a917350286530de92fc918ae912"),
    (2, 32): (0, 22, 4, 26, "4f90a8e898065f3ecd67ce42c6a0a4f435f09b9caaec867680ad9c58b51ce013"),
    (2, 30): (0, 1, 0, 1, "4d33c3ca9daface19be061b5aaa9ea87189ea92759073043647110c842aff2bc"),
    (3, 32): (0, 0, 0, 0, "4f53cda18c2baa0c0354bb5f9a3ecbe5ed12ab4d8e11ba873c2f11161202b945"),
    (4, 32): (0, 5, 0, 5, "797d91aad85b93cdccd855a3de1fe28f4320cd5ed303b0a7897461e5147e3ed3"),
}


def check_word_requests(name, rows):
    observed = [s for s in rows if s.startswith(("word_requests", "room_prompt"))]
    expected = []
    if name in ROUTE_COMMANDS:
        actor, _, profile, *_ = ROUTE_COMMANDS[name]
        if (actor, profile) in WORD_REQUESTS:
            a, b, c, sites, digest = WORD_REQUESTS[actor, profile]
            expected.append(f"word_requests actor={actor} profile={profile} pairs={a+b+c} "
                            f"first={a} second={b} third={c} sites={sites} sha256={digest}")
    require(observed == expected, f"Missing or misplaced paired word requests in {name}")
    if expected:
        tail = [s for s in rows if s][-2:]
        require(len(tail) == 2 and tail[0] == expected[0]
                and tail[1].startswith(f"route_commands actor={actor} profile={profile} "),
                f"Word requests separated from their own route in {name}")


def checked_trace(name, output, command, *, slots=None):
    """Validate the room test's dispatch prelude without changing the saved digest."""
    rows = output.split("\n")
    check_word_requests(name, rows)
    selection_records(name, rows)
    replacements = roster_records(name, rows)
    if replacements:
        i, start, stop = ROSTER_GROUPS[name]
        actor = ACTORS[i]
        size = read_script_index(ROOT)[actor]["instructions"]
        for p, row in zip(range(start, stop), replacements):
            trace_members([row], actor, i, p, size, roster=True)
    prefix = "KSC default slot "
    positions = [pos for pos, row in enumerate(rows) if row.startswith(prefix)]
    runner = "room-talk-state-tests.exe" in command.get("programs", ())
    if name == PARTNER_TEST:
        require(command.get("programs") == ["room-talk-state-tests.exe"]
                and command.get("scripts") == ["test_room_text.py"], "Wrong partner runner")
        scripts = read_script_index(ROOT)
        for i, (actor, group) in enumerate(zip(ACTORS, room_test_traces(rows), strict=True)):
            for profile, row in zip(ROOM_PROGRAMS, group, strict=True):
                trace_members([row], actor, i, profile, scripts[actor]["instructions"], route=True)
    elif name in ROUTE_COMMANDS:
        number, actor, profile, programs, script = ROUTE_COMMANDS[name]
        require(command.get("programs") == programs and command.get("scripts") == [script],
                f"Wrong runner for {name}")
        trace_members(rows, actor, number, profile, read_script_index(ROOT)[actor]["instructions"], route=True)
    else:
        require(not any(row.startswith("route_commands") for row in rows), f"Unexpected route trace in {name}")
    if name.endswith(("-place-revisits", "-visitors", "-guest-lessons", "-day-places",
                      "-room-letters", "-visitor-phone", "-visitor-phone-revise")):
        require(not runner, f"Unexpected component runner in profile-only test {name}")
    if not runner:
        require(not positions, f"Unexpected slot checks in {name}")
        return output
    # --loaded-code compares the actor program and returns before the general
    # opcode checks. Each layout must be followed by the same actor's
    # loaded scene comparison and then its service inventory.
    if name == "game-actor-script-index":
        require(command["programs"] == ["room-talk-state-tests.exe"] and
                command.get("scripts") == ["test_room_script_index.py"] and not positions,
                "Unexpected actor layout runner")
        rows = [row for row in rows if row]
        require(len(rows) == 3*len(ACTORS) and all(
            rows[3*i].startswith(f"program_layout actor={i} ") and
            rows[3*i+1] == f"{actor} scene inventory compared 133 positions. Player reachability is separate." and
            rows[3*i+2].startswith(f"Script {actor} ") for i, actor in enumerate(ACTORS)),
            "Incomplete or out-of-order actor layout transcript")
        return output
    first = int(name.endswith("-outing-gifts"))
    expected = [f"{prefix}{op} next byte, frame and child dispatch verified" for op in DEFAULT_SLOT_CHECKS]
    require(positions == list(range(first, first + len(expected))) and
            rows[first:first + len(expected)] == expected,
            f"Missing or misplaced default dispatch checks in {name}")
    # Publish one record per verified slot from the test linked by the map.
    # Other invocations of the same prelude are not extra coverage.
    if name == PARTNER_TEST and slots is not None:
        for index in positions:
            op = int(rows[index].split()[3])
            slots[f"ksc_default_slot_{op}"] = 1
    # Keep the original trace for the cross-test union. The per-case parser
    # consumes just the gameplay transcript, after both records were checked.
    return "\n".join(row for row in rows[:first] + rows[first + len(expected):]
                     if not row.startswith(("route_commands ", "word_requests ")))


def read_logs(xml_bytes, verbose_bytes, commands, coverage=None):
    """Keep the per-test text digest. JUnit itself limits the output of long tests."""
    suite = ET.fromstring(xml_bytes)
    require(suite.tag == "testsuite" and int(suite.get("tests")) == len(commands),
            "Expected one complete CTest suite")
    cases = suite.findall("testcase")
    require(len(cases) == len(commands) and {c.get("name") for c in cases} == set(commands),
            "Missing, duplicate or unexpected test in JUnit")
    verbose = verbose_bytes.decode("utf-8", errors="replace").replace("\r\n", "\n")
    starts = re.findall(r"^\s*Start\s+(\d+): ([a-z0-9_-]+)\s*$", verbose, re.MULTILINE)
    require(len(starts) == len(commands) and {name for _, name in starts} == set(commands)
            and len({i for i, _ in starts}) == len(starts), "Expected one verbose log entry per test")
    by_number = {i: name for i, name in starts}
    ends = re.findall(r"^\s*\d+/(\d+) Test\s+#(\d+): ([a-z0-9_-]+) [ .]*(Passed|\*\*\*).*?$",
                      verbose, re.MULTILINE)
    require(len(ends) == len(commands) and {name for _, _, name, _ in ends} == set(commands)
            and all(by_number.get(i) == name and int(total) == len(commands) for total, i, name, _ in ends),
            "Incomplete CTest console results")
    passed = {name for _, _, name, state in ends if state == "Passed"}
    text = {name: [] for name in commands}
    for line in verbose.splitlines():
        index, sep, body = line.partition(": ")
        if sep and index in by_number:
            text[by_number[index]].append(body)
    results = {}
    for case in cases:
        name = case.get("name")
        state = case.get("status")
        require((name in passed) == (state == "run"), f"Console and JUnit disagree for {name}")
        require(state in ("run", "fail") and case.find("skipped") is None and case.find("error") is None,
                f"{name} did not run")
        require((state == "fail") == (case.find("failure") is not None), f"Inconsistent JUnit result for {name}")
        lines = text[name]
        require(" DOKODEMO_TEST_AUDIO=null" in lines, f"Silent mode absent from log for {name}")
        cut = next((i + 1 for i, line in enumerate(lines) if line.startswith("Test timeout computed to be:")), None)
        require(cut is not None, f"Missing CTest output for {name}")
        output = "\n".join(lines[cut:])
        results[name] = {
            **commands[name],
            "state": "passed" if state == "run" else "failed",
            "duration_ms": elapsed_ms(case.get("time")),
            "output_sha256": hashlib.sha256(output.encode()).hexdigest(),
            "observations": measured_run(name, output, commands[name]) if state == "run" else {},
        }
    require(sum(c["state"] == "failed" for c in results.values()) == int(suite.get("failures"))
            and not any(int(suite.get(k, "0")) for k in ("skipped", "errors", "disabled")),
            "JUnit summary disagrees with test results")
    if coverage is not None:
        coverage.update(program_map(results, text))
    return results, elapsed_ms(suite.get("time"))


def finish(receipt, output, ctest):
    data = load_json(receipt)
    junit = Path(data["junit"])
    log = junit.with_suffix(".log")
    require(all(p.stat().st_mtime_ns >= receipt.stat().st_mtime_ns for p in (junit, log)), "Outdated results")
    sites = {}
    current = snapshot(Path(data["build"]), ROOT, ctest, sites)
    require(data["before"] == current, "Sources, inputs, registration or binaries changed during the run")
    xml_bytes, verbose = junit.read_bytes(), log.read_bytes()
    coverage = {}
    tests, duration = read_logs(xml_bytes, verbose, current.pop("commands"), coverage)
    for name in tests:
        tests[name]["cmake_line"] = sites[name]
    run = {
        "schema": 1, "source_revision": data["source_revision"],
        "completed_utc": datetime.fromtimestamp(junit.stat().st_mtime, timezone.utc).isoformat(timespec="seconds"),
        "platform": "Windows x64", "configuration": "Release", "audio": "null", "windows": False,
        **current, "tests": tests, "duration_ms": duration, "script_coverage": coverage,
        "junit_sha256": hashlib.sha256(xml_bytes).hexdigest(),
        "log_sha256": hashlib.sha256(verbose).hexdigest(),
    }
    run["record_sha256"] = digest(run)
    from native_verification import validate_record
    validate_record(run)
    output.write_text(json.dumps(run, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"{sum(t['state']=='passed' for t in tests.values())}/{len(tests)} passed. Record {run['record_sha256']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ctest", type=Path, default="ctest")
    commands = parser.add_subparsers(dest="action", required=True)
    capture = commands.add_parser("begin", help="Snapshot all binaries, configured inputs and tests")
    capture.add_argument("build", type=Path)
    capture.add_argument("revision")
    capture.add_argument("receipt", type=Path, help="New private JSON file outside the repository")
    capture.add_argument("junit", type=Path, help="Future CTest JUnit file, with matching .log alongside it")
    publish = commands.add_parser("finish", help="Read the log and output a portable summary")
    publish.add_argument("receipt", type=Path)
    publish.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.action == "begin":
        begin(args.build.resolve(strict=True), args.revision, args.receipt, args.junit.resolve(), args.ctest)
    else:
        finish(args.receipt, args.output, args.ctest)


if __name__ == "__main__":
    main()
