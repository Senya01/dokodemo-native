"""Self-tests for the offline report reader. No game files or executables required."""
from copy import deepcopy
from pathlib import Path
import hashlib
import re
import tempfile
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

from native_verification import (
    guest_responses, rotation_routes, rotation_summary, outing_returns, outing_routes,
    MEDIA_INPUTS, ROOT, ROUTE_PROFILES, check_plan, digest, load_json, parts, plan_stamp, plan_tests,
    requirement_states, source_stamp, validate_record, verification,
)
from record_native_run import command_links, folder_stamp, measurements, read_logs
from render_native_coverage import build, link_controllers, owner_line
from render_native_status_images import map_svg

SUMMARY = ROOT / "docs/native-run.json"


def minimal_logs():
    return (
        b'<testsuite tests="1" failures="0" time="1">'
        b'<testcase name="example" status="run" time="0.5"/></testsuite>',
        b"Start 1: example\n1:  DOKODEMO_TEST_AUDIO=null\n1: Test timeout computed to be: 60\n"
        b"1: An example\n1/1 Test #1: example .... Passed  0.50 sec\n",
        {"example": {"scripts": ["example.py"], "programs": []}},
    )


def altered_cue_hash(log):
    """Change one hex digit of the actual timeline, even after a new capture."""
    digest, = re.findall(r"^.* cue timeline .* sha256 ([a-f0-9]{64})$", log, re.MULTILINE)
    return digest, ("1" if digest[0] == "0" else "0") + digest[1:]


def example_visits(actor, count, kind="decisions"):
    return [f"Calendar {kind} {actor} index {i} entry {500+i} paths 3 direct 3 declines 0 sites 1 "
            "choices 3 labels 2 expired 1 draws 0 lookups 0 submitted 0 cancelled 0 arrived 0"
            for i in range(count)]


def example_usagi_inputs():
    lines = []
    for mask in range(16):
        n = (mask & 7).bit_count()
        if mask & 8:
            lines.append("Actor 2 first card interview row 601 answer 1 relation 132 address 5 keyboard none asks 4 returns 1")
        lines.append(f"Calendar inputs 2 mask {mask} lessons {n} answers {(0, 8, 14, 20)[n]} friends {mask >> 3}")
        outcome = ("paths 13 direct 13 declines 0 sites 7 choices 19 labels 6 expired 3" if mask & 8 else
                   "paths 1 direct 0 declines 1 sites 0 choices 0 labels 0 expired 0")
        lines.append(f"Calendar requirement 2 index 15 entry 329403 mask {mask} {outcome}")
    return lines


class JournalTests(unittest.TestCase):
    def test_guest_questions_retain_only_the_current_pair(self):
        import test_room_friends_menu as guests
        from test_slot_recovery import FILES, SLOT, snapshot

        with tempfile.TemporaryDirectory() as test:
            root = Path(test).resolve()
            package, donor = root/"package", root/"seed"
            asset = package/"assets"/"read-only.txt"
            asset.parent.mkdir(parents=True)
            asset.write_bytes(b"fixture")

            def save(folder, value):
                slot = folder/"savedata"/SLOT
                slot.mkdir(parents=True)
                for name in FILES:
                    (slot/name).write_bytes(bytes([value]))

            save(donor, 0)
            for abort in (False, True):
                paths = []

                def run(program, target, action, slot):
                    stage = len(paths)
                    paths.append(target)
                    self.assertTrue(asset.samefile(target/"assets"/asset.name))
                    self.assertEqual([p for p in paths if p.exists()], paths[-2:])
                    self.assertEqual(snapshot(slot), dict.fromkeys(FILES, bytes([stage])))
                    if stage == 3 and abort:
                        raise RuntimeError("interrupted during duplicate check")
                    save(target, stage+1)
                    if stage == 3:
                        self.assertEqual(action, "--session-question-duplicate")
                        return b"Visitor fixture actor 0 unchanged cards 100"
                    self.assertEqual(action, ("--session-question", "--session-question-keep",
                                              "--session-question-cleared")[stage])
                    return (f"Question slot actor 0 stage {stage} prepared {int(stage == 0)} "
                            "fields 140 unchanged cards 100").encode()

                with patch.object(guests, "run", run), patch("builtins.print"):
                    if abort:
                        with self.assertRaisesRegex(RuntimeError, "interrupted during duplicate check"):
                            guests.questions("room", package, root, donor, 0)
                    else:
                        guests.questions("room", package, root, donor, 0)
                self.assertEqual(len(paths), 4)
                self.assertEqual(set(root.iterdir()), {donor, package})
                self.assertEqual(asset.stat().st_nlink, 1)
                self.assertEqual(snapshot(donor/"savedata"/SLOT), dict.fromkeys(FILES, bytes([0])))

    def test_guest_visits_release_only_consumed_branches(self):
        import test_room_friends_menu as guests
        from test_slot_recovery import FILES, SLOT, snapshot

        with tempfile.TemporaryDirectory() as test:
            root = Path(test).resolve()
            package, donor = root/"package", root/"seed"
            asset = package/"assets"/"read-only.txt"
            asset.parent.mkdir(parents=True)
            asset.write_bytes(b"fixture")

            def save(folder, value):
                slot = folder/"savedata"/SLOT
                slot.mkdir(parents=True)
                for name in FILES:
                    (slot/name).write_bytes(value)

            save(donor, b"start")
            original = snapshot(donor/"savedata"/SLOT)
            for abort in (False, True):
                paths = []

                def run(program, target, action, slot, visitor_traces):
                    paths.append(target)
                    self.assertTrue(asset.samefile(target/"assets"/asset.name))
                    self.assertEqual(len([p for p in paths if p.exists()]), len(paths) if len(paths) < 4 else 2)
                    expected = [b"start", b"first", b"left", b"first"][len(paths)-1]
                    self.assertEqual(snapshot(slot), dict.fromkeys(FILES, expected))
                    if abort and len(paths) == 3:
                        raise RuntimeError("interrupted during guest visit")
                    save(target, action.removeprefix("--session-").encode())
                    return b""

                def branch(launch, first, actor, lessons):
                    parent, _ = launch("first", first, "first")
                    left, _ = launch("left", parent, "left", keep_parent=True)
                    launch("probe", left, "probe", leaf=True)
                    self.assertTrue(parent.exists())
                    self.assertFalse(left.exists() or paths[-1].exists())
                    launch("right", parent, "right", leaf=True)
                    self.assertFalse(parent.exists() or paths[-1].exists())

                with (patch.object(guests, "visit_paths", branch), patch.object(guests, "run", run),
                      patch.object(guests, "original_questions", return_value=(None, [])),
                      patch.object(guests, "trace_masks"), patch("builtins.print")):
                    if abort:
                        with self.assertRaisesRegex(RuntimeError, "interrupted during guest visit"):
                            guests.visitors("room", package, root, donor, 0)
                    else:
                        guests.visitors("room", package, root, donor, 0)
                self.assertEqual(len(paths), 3 if abort else 4)
                self.assertTrue(all(not path.exists() for path in paths))
                self.assertEqual(set(root.iterdir()), {donor, package})
                self.assertEqual(snapshot(donor/"savedata"/SLOT), original)
                self.assertEqual(asset.stat().st_nlink, 1)

    def test_outing_visits_release_each_branch_and_preserve_the_donors(self):
        import test_room_outing_gifts as gifts
        from test_slot_recovery import FILES, SLOT

        with tempfile.TemporaryDirectory() as test:
            root = Path(test).resolve()
            package = root / "package"
            assets = package / "assets"
            assets.mkdir(parents=True)
            fixed = assets / "read-only.txt"
            fixed.write_bytes(b"fixture")
            existing = root / "outing-gift-existing"
            existing.mkdir()
            for actor, stop, total in ((0, False, 16), (2, False, 10), (0, True, 7)):
                visits = []

                def visit(program, install, action, *args):
                    self.assertTrue(fixed.samefile(install / "assets" / fixed.name))
                    self.assertFalse((install / "savedata").exists())
                    if visits and action == "--session-away-threshold":
                        self.assertTrue(all(not path.exists() for path in visits[1:]))
                    if action == "--session-trip-inventory":
                        self.assertFalse(visits[-1].exists())
                    self.assertLessEqual(fixed.stat().st_nlink, 5)
                    visits.append(install)
                    if len(visits) > 1:
                        self.assertEqual(set(gifts.snapshot(args[0])), set(FILES))
                    if stop and action == "--session-trip-inventory":
                        raise RuntimeError("interrupted during visit")
                    if action != "--session-away-cold":
                        slot = install / "savedata" / SLOT
                        slot.mkdir(parents=True)
                        for name in FILES:
                            (slot / name).write_bytes(action.encode())

                with patch.object(gifts, "run", visit):
                    if stop:
                        with self.assertRaisesRegex(RuntimeError, "interrupted during visit"):
                            gifts.gift_visits(package, "room", actor, "toro")
                    else:
                        gifts.gift_visits(package, "room", actor, None if actor else "toro")
                self.assertEqual(len(visits), total)
                self.assertTrue(all(not path.exists() for path in visits))
                self.assertEqual(set(root.iterdir()), {existing, package})
                self.assertEqual(fixed.read_bytes(), b"fixture")
                self.assertEqual(fixed.stat().st_nlink, 1)

    def test_stay_releases_all_but_the_current_and_previous_visit(self):
        from stay_installations import stay_installations

        with tempfile.TemporaryDirectory() as test:
            root = Path(test).resolve()
            package, stages = root / "package", root / "stages"
            stages.mkdir()
            assets = package / "assets"
            assets.mkdir(parents=True)
            fixed = assets / "read-only.txt"
            fixed.write_bytes(b"fixture")
            existing = stages / "day-01-old"
            existing.mkdir()
            with self.assertRaisesRegex(RuntimeError, "visit interrupted"):
                with stay_installations(stages, package) as fresh:
                    past = []
                    for index in range(25):
                        today = fresh(min(index + 1, 24), index == 24)
                        self.assertTrue(fixed.samefile(today / "assets" / fixed.name))
                        self.assertFalse((today / "slot").exists())
                        if past:
                            self.assertEqual((past[-1] / "slot").read_bytes(), bytes([index - 1]))
                        (today / "slot").write_bytes(bytes([index]))
                        past.append(today)
                        self.assertEqual(set(stages.iterdir()), {existing, *past[-2:]})
                    raise RuntimeError("visit interrupted")
            self.assertEqual(list(stages.iterdir()), [existing])
            self.assertEqual(fixed.read_bytes(), b"fixture")
            self.assertEqual(fixed.stat().st_nlink, 1)

    def test_vocabulary_capacity_tracks_use_before_replacement(self):
        test = "game-inu-vocabulary-capacity"
        line = ("Dictionary 3 lessons 439 answers 1319 capacity 437 recent 163 replacement 164"
                " cancel 165 cleared 19 flags 11 reuse 165 snapshots 6")
        observed = measurements(test, line)
        self.assertEqual((observed["lessons"], observed["answers"], observed["free_slots"],
                          observed["preserved"], observed["replaced"], observed["reused"]),
                         (439, 1319, 437, 163, 164, 165))
        for field in ("Dictionary 3", "439", "1319", "437", "163", "164", "cancel 165", "19 flags", "reuse 165", "6"):
            with self.assertRaises(ValueError):
                measurements(test, line.replace(field, "-", 1))
        with self.assertRaises(ValueError):
            measurements(test, line+"\n"+line)

    def test_guest_lesson_requires_both_branches_and_four_visits(self):
        names = ("toro", "robo", "usagi", "inu", "kaeru")
        for actor, key in enumerate(names):
            name = f"game-{key}-guest-lessons"
            row, mask = (164, 7) if actor else (163, 3)
            flag, category = (8, 16384) if not actor else (32, 32768) if actor == 4 else (16, 8192)
            handoff = [
                f"Visitor handoff actor {actor} row 601 guest 1 word 1 answers 7 contacts 2 ASC 340",
                f"Visitor readback actor {actor} row 601 saying {row} restored 1 tab 5 mask {3 if actor else 1} "
                "visits 1 ASC 368", f"Verified actor {actor} returning player via six files"]
            events = [f"Guest question actor {actor} row 601 mask {flag} category {category} prepared 0 recorded 1",
                      f"First visitor actor {actor} reply lesson choices 12 lines 30 mentions 6 "
                      "updates 1 resumed 3635 contacts 1 ASC 348",
                      f"Guest confirm actor {actor} reply lesson delay 1 count 1 volume 128"]
            for i, mode in enumerate(("keep", "replace")):
                events.extend((f"Visitor lesson actor {actor} row 601 choice {i+1} answers 10 words 2 "
                               f"saying {row+i} updates 1 resumed 3644 ASC 381",
                               f"Visitor memo actor {actor} row 601 saying {row+i} restored 2 tab 5 mask {mask} visits 2 ASC 381",
                               f"Verified actor {actor} guest lesson {mode} via six files"))
                if i == 0:
                    prompts = (("c433", 72, "a88b", 72), ("cd78", 48, "cf65", 112),
                               ("c165", 48, "c329", 112), ("d9b3", 16, "d9b3", 16),
                               ("cd7a", 96, "b195", 96))[actor]
                    for j in (0, 1):
                        sizes = ("243222" if actor == 3 else "24232222" if actor in (0, 4) and j else "2424222")
                        events.extend((
                            f"Visitor follow-up actor {actor} row 601 visit {3+j} choices {sizes} "
                            f"reply {prompts[j*2]} visible 1 lines 20 updates 1 idle 3649 prompt 3599",
                            f"Visitor follow-up save actor {actor} visit {3+j} words 2 flags {prompts[j*2+1]} ASC 371"))
                    events.extend((
                        f"Visitor memo actor {actor} row 601 saying {row} restored 2 tab 5 mask {mask} visits 4 ASC 395",
                        f"Verified actor {actor} guest lesson after four visits via six files",
                        f"Visitor repeat actor {actor} row {row} from 601 mentions 2 words 2 visits 4 "
                        "opinion 4/66 contacts 1 ASC 346"))
            log = "\n".join(handoff + events)
            result = measurements(name, log)
            self.assertEqual((result["recap_guest"], result["recap_word"], result["recap_mask"],
                              result["recap_after"], result["recap_readback"], result["recap_contacts"],
                              result["recap_choices"]), (601, row, 3 if actor else 1, 340, 368, 2, 7))
            for line in handoff:
                for wrong in ("", line + "\n" + line, line.replace(f"actor {actor}", "actor 5")):
                    with self.assertRaises(ValueError):
                        measurements(name, log.replace(line, wrong))
            for wrong in ("contacts 2", "answers 7", "restored 1", "ASC 340", "ASC 368", "visits 1"):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(wrong, wrong.split()[0] + " 0", 1))
            self.assertEqual((result["first_word"], result["second_word"], result["memo_mask"],
                              result["cold_reads"], result["invitation_updates"]), (row, row+1, mask, 3, 10923))
            self.assertEqual((result["followup_visits"], result["followup_answers"],
                              result["followup_idle"], result["followup_prompts"]),
                             (2, (15, 14, 14, 12, 15)[actor], 7298, 7198))
            self.assertEqual((result["repeat_lessons"], result["teacher_mentions"], result["repeat_word_count"]),
                             (1, 2, 2))
            repeat = events[-4]
            for before, after in ((repeat, ""), (repeat, repeat+"\n"+repeat), ("from 601 mentions", "from 602 mentions"),
                                  ("mentions 2 words 2", "mentions 2 words 3"), ("opinion 4/66", "opinion 4/4"),
                                  ("4/66 contacts 1 ASC 346", "4/66 contacts 1 ASC 0"),
                                  (events[0], ""), (events[4], ""), (events[6], events[3]), (events[8], ""),
                                  (events[9], events[7]), (events[10], events[4]), (events[11], ""),
                                  ("idle 3649", "idle 3600"), ("prompt 3599", "prompt 3650"),
                                  ("visible 1", "visible 0"), ("visit 4", "visit 3"), ("words 2 flags", "words 1 flags"),
                                  (events[-1], events[-1]+"\n"+events[-1]), ("resumed 3644", "resumed 0"),
                                  ("volume 128", "volume 0"), ("tab 5", "tab 13"), ("row 601", "row 602"),
                                  ("restored 2", "restored 1"), (f"saying {row}", f"saying {row+1}"),
                                  ("visits 2", "visits 3"), ("ASC 348", "ASC 0"), ("answers 10", "answers 9")):
                with self.subTest(actor=key, field=before), self.assertRaises(ValueError):
                    measurements(name, log.replace(before, after, 1))

    @staticmethod
    def report_rows(actor):
        from native_verification import INVITATION_CASES, invitation_case
        return [f"Visitor report actor {actor} case {i} " +
                " ".join(f"{key} {value}" for key, value in invitation_case(i).items())
                for i in range(len(INVITATION_CASES))]

    def test_guest_report_needs_the_first_guest_and_both_totals(self):
        from native_verification import invitation_results
        from record_native_run import invitation_measurements

        rows = self.report_rows(2)
        self.assertEqual(len(rows), 23)
        self.assertEqual(rows[22], "Visitor report actor 2 case 22 friends 10 row 609 people 2 words 2 name 0 "
                                  "answers 8 previous 0 marker 4096 alias 5 inventory 2 return 1")
        self.assertIn("row 601 people 0 words 1", rows[17])
        self.assertIn("previous 32768 marker 32768 alias 1 inventory 1", rows[14])
        fields = invitation_measurements(2, "\n".join(rows))
        self.assertEqual(sum(fields[f"recap_{n}_answers"] for n in range(23)), 154)
        for i, line in enumerate(rows):
            for bad in ("", line + "\n" + line, rows[i-1], line.replace("actor 2", "actor 1"),
                        line.replace("return 1", "return 0")):
                with self.assertRaises(ValueError):
                    invitation_measurements(2, "\n".join(rows[:i] + [bad] + rows[i+1:]))
        for old, new in (("row 609", "row 610"), ("people 2", "people 1"), ("words 2", "words 1"),
                         ("alias 5", "alias 1"), ("inventory 2", "inventory 1"), ("answers 8", "answers 08")):
            with self.assertRaises(ValueError):
                invitation_measurements(2, "\n".join(rows[:-1] + [rows[-1].replace(old, new)]))

        room = dict(recap_guest=601, recap_choices=7, recap_contacts=2, recap_word=164, recap_mask=3,
                    recap_after=373, recap_readback=373)
        for route, data, programs, script in (
                ("topics", fields, ["room-talk-state-tests.exe"], "test_room_text.py"),
                ("lessons", room, ["post-profile-tests.exe"], "test_room_friends_menu.py")):
            case = dict(state="passed", observations={}, scripts=[script], programs=programs)
            tests = {f"game-usagi-guest-{route}": case}
            self.assertEqual(invitation_results(tests, current=False), {})
            with self.assertRaises(ValueError):
                invitation_results(tests)
            case["observations"] = data
            self.assertEqual(invitation_results(tests)["Usagi"][route], data)
            for field in list(data):
                value = data.pop(field)
                with self.assertRaises(ValueError):
                    invitation_results(tests, current=False)
                data[field] = bool(value)
                with self.assertRaises(ValueError):
                    invitation_results(tests)
                data[field] = value
            if route == "lessons":
                case["programs"] = programs + ["room-contact-tests.exe"]
                with self.assertRaises(ValueError):
                    invitation_results(tests)
                toro = {"game-toro-guest-lessons": dict(case, observations=dict(data, recap_word=163, recap_mask=1))}
                self.assertIn("lessons", invitation_results(toro)["Toro"])
                case["programs"] = programs
            case["scripts"] = []
            with self.assertRaises(ValueError):
                invitation_results(tests, current=False)

    def test_guest_topics_require_every_case_and_an_ordered_return(self):
        test = "game-usagi-guest-topics"
        lines = [f"Guest topic actor 2 topic {i} visits {n} answers {a} messages {n*20} "
                 f"trait draws {traits} retries {repeats} contacts {n}"
                 for i, (n, a, traits, repeats) in enumerate(((24, 168, 0, 0), (32, 224, 0, 0),
                    (16, 112, 0, 0), (16, 112, 0, 0), (304, 2280, 304, 152)))]
        lesson = "Guest lessons actor 2 entries 9 answers 112 contacts 9 words 8 questions 6 canceled 3"
        revisit = "Guest return actor 2 row 601 visits 2 answers 9 flags 24 contacts 1"
        quiz = "Guest quizzes actor 2 row 601 modes 2 correct 6 wrong 12 declined 2"
        card = "Guest blood actor 2 row 601 choices 6 values 4 clear 1 retain 1 restores 6 rejected 4"
        teacher = "Guest teacher actor 2 row 163 from 601 named 5 anonymous 5 answers 10 duplicates 0"
        groups = "Guest quiz categories actor 2 groups 17 returned 34 questions 22 lookups 72 lengths 6 6 0 22"
        names = "Guest quiz names actor 2 lessons 2 answers 16 questions 27 paired 9 incomplete 1 uses 37"
        replies = [
            "Guest gesture actor 2 choice 1 source 601 word 163 answers 5 motion 89 reply 42 lines 4 restored 1",
            "Guest gesture actor 2 choice 2 source 601 word 163 answers 5 motion 90 reply 51 lines 5 restored 1",
            "Guest editor actor 2 canceled 0 entries 1 source 601 word 163 answers 5 motion 69 reply 41 lines 5 restored 1",
            "Guest editor actor 2 canceled 1 entries 2 source 601 word 163 answers 6 motion 69 reply 41 lines 6 restored 1"]
        deliveries = [f"Guest delivery actor 2 path {i} source 601 visit 2 lines {n} cleared 1 reused 1 canceled 1"
                      for i, n in enumerate((5, 6, 6, 6), 1)]
        reports = [event for pair in zip(replies, deliveries) for event in pair]
        capacity = [
            "Guest capacity actor 2 proceed 0 friends 99 warnings 3 answers 1 refusal 0 contacts 0 rows 700",
            "Guest capacity actor 2 proceed 1 friends 99 warnings 3 answers 3 refusal 4 contacts 0 rows 700",
            "Guest vacancy actor 2 row 601 duplicate 699 entries 2 contacts 1 neighbors 98",
            "Guest vacancy actor 2 row 650 duplicate 699 entries 2 contacts 1 neighbors 98",
            "Guest vacancy actor 2 row 699 duplicate 698 entries 2 contacts 1 neighbors 98"]
        birthday = ("Guest birthday actor 2 row 601 adjacent 2 greetings 2 lines 18 "
                    "exits 5 repeats 1 duplicates 0 restores 5")
        remarks = [f"Private remark actor 2 topic 255234 reply {pair} messages 4 remaining 0 third 4 repeats 0"
                   for pair in range(1, 5)]
        invitations = []
        for subject, word in enumerate((78, 129, 26)):
            for answer in range(2):
                invitations += [f"Guest invitation actor 2 subject {subject} visit 6 word {word} "
                                f"answer {answer} return 1 restored 1",
                                f"Guest repeat actor 2 subject {subject} visit 7 word {word} "
                                f"answer {answer} offered 0 alternative 1 restored 1"]
        remembered = [f"Known reply actor 2 initial {initial} replace {repeat} recalled 3 pending {repeat} restored 1"
                      for initial in range(4) for repeat in range(2)]
        duplicates = [
            "Guest duplicate actor 2 retry 0 replace 0 known 163 editors 1 answers 8 teacher 0 restored 1",
            "Guest duplicate actor 2 retry 1 replace 0 known 163 editors 2 answers 8 teacher 0 restored 1",
            "Guest duplicate actor 2 retry 1 replace 1 known 163 editors 2 answers 14 teacher 601 restored 1"]
        def guest_lines(number, targets, pool_sizes):
            output = []
            for pair in range(1, 5):
                for slot, group in enumerate((0, 1, 2, 2, 3, 3, 3, 1, 3)):
                    for roll in (24, 25):
                        pool, first, last = pool_sizes[group]
                        if number == 1 and slot == 8 and roll == 25:
                            pool, first, last = 1, 1, 1
                        output.append(f"Guest phrase actor {number} option {slot} reply {pair} roll {roll} "
                                      f"entry {targets[slot]} pool {pool} first {first} last {last} "
                                      "names 0 lines 4 contact 3")
                        if not slot and roll == 24:
                            output.append(remarks[pair - 1])
            return "\n".join(output)

        usagi_lines = guest_lines(2, (0xE85C, 0xE81E, 0xE7D3, 0xE793, 0xE751, 0xE70F, 0xE6CF, 0xE697, 0xE652),
                                  ((14, 147, 162), (32, 78, 127), (8, 54, 61), (120, 2, 162)))
        phrases = usagi_lines.splitlines()
        log = "\n".join([*self.report_rows(2), card, birthday, *capacity, *duplicates, teacher, *reports, lesson, *phrases,
                         *invitations, revisit,
                         quiz, groups, names, *lines[:3], *remembered, *lines[3:]])
        actual = measurements(test, log)
        self.assertEqual((actual["guest_cases"], actual["guest_answers"], actual["guest_contacts"]), (392, 2896, 392))
        self.assertEqual((actual["player_traits"], actual["clarifications"]), (19, 152))
        self.assertEqual((actual["guest_lesson_cases"], actual["guest_lesson_answers"],
                          actual["guest_lesson_contacts"], actual["guest_words"], actual["guest_questions"],
                          actual["guest_cancellations"]), (9, 112, 9, 8, 6, 3))
        self.assertEqual(actual["guest_return_answers"], 9)
        self.assertEqual((actual["guest_quiz_modes"], actual["guest_quiz_correct"],
                          actual["guest_quiz_wrong"], actual["guest_quiz_declined"]), (2, 6, 12, 2))
        self.assertEqual((actual["quiz_categories"], actual["quiz_category_visits"],
                          actual["quiz_category_lookups"], actual["quiz_category_questions"],
                          actual["quiz_category_skips"]), (17, 34, 72, 22, 12))
        self.assertEqual((actual["quiz_name_lessons"], actual["quiz_lesson_answers"],
                          actual["quiz_name_questions"], actual["quiz_name_pairs"],
                          actual["quiz_name_incomplete"], actual["quiz_name_uses"]), (2, 16, 27, 9, 1, 37))
        self.assertEqual((actual["guest_reply_actions"], actual["guest_reply_texts"], actual["guest_reply_retries"],
                          actual["guest_reply_choices"], actual["guest_reply_lines"], actual["guest_reply_restores"]),
                         (2, 2, 1, 21, 20, 4))
        self.assertEqual((actual["guest_delivery_returns"], actual["guest_delivery_lines"],
                          actual["guest_delivery_reuses"], actual["guest_delivery_cancels"]), (4, 23, 4, 4))
        self.assertEqual((actual["guest_book_friends"], actual["guest_book_full_cases"],
                          actual["guest_book_full_contacts"], actual["guest_book_refusal_lines"],
                          actual["guest_book_replacements"], actual["guest_book_neighbors"]), (99, 2, 0, 4, 3, 294))
        self.assertEqual([actual["guest_birthday_" + key]
                          for key in ("adjacent", "greetings", "lines", "exits", "repeats", "duplicates", "restores")],
                         [2, 2, 18, 5, 1, 0, 5])
        for before, after in (("actor 2", "actor 3"), ("row 601", "row 602"), ("adjacent 2", "adjacent 0"),
                              ("greetings 2", "greetings 1"), ("lines 18", "lines 12"), ("exits 5", "exits 4"),
                              ("repeats 1", "repeats 0"), ("duplicates 0", "duplicates 1"), ("restores 5", "restores 4")):
            with self.assertRaises(ValueError):
                measurements(test, log.replace(birthday, birthday.replace(before, after)))
        self.assertEqual((actual["guest_phrase_8_entry"], actual["guest_phrase_8_24"],
                          actual["guest_phrase_8_25"], actual["guest_phrase_cases"],
                          actual["guest_phrase_visits"], actual["guest_phrase_names"]),
                         (0xE652, 120, 120, 72, 4592, 0))
        for before in ("option 8", "reply 4", "roll 25", f"entry {0xE652}", "pool 120",
                       "first 2", "last 162", "names 0", "lines 4", "contact 3"):
            with self.assertRaises(ValueError):
                measurements(test, log.replace(phrases[-1], phrases[-1].replace(before, before + "1")))
        with self.assertRaises(ValueError):
            measurements(test, log.replace(phrases[1] + "\n" + phrases[2], phrases[2] + "\n" + phrases[1]))
        guest_tests = {test: {"state": "passed", "observations": actual}}
        self.assertEqual(guest_responses(guest_tests)["Usagi"]["guest_phrase_visits"], 4592)
        for key in list(actual):
            if key.startswith("guest_phrase_"):
                value = actual.pop(key)
                with self.assertRaises(ValueError):
                    guest_responses(guest_tests, current=False)
                actual[key] = float(value)
                with self.assertRaises(ValueError):
                    guest_responses(guest_tests)
                actual[key] = value
        old = {k: v for k, v in actual.items() if not k.startswith("guest_phrase_")}
        legacy = {test: {"state": "passed", "observations": old}}
        with self.assertRaises(ValueError):
            guest_responses(legacy)
        self.assertNotIn("guest_phrase_visits", guest_responses(legacy, current=False)["Usagi"])
        self.assertEqual([actual["guest_note_" + field] for field in
                          ("topic", "pairs", "first_lines", "next_lines", "remaining", "repeats")],
                         [0x3E502, 4, 16, 16, 0, 0])
        for before, after in (("topic 255234", "topic 126983"), ("reply 1", "reply 4"),
                              ("messages 4", "messages 1"), ("remaining 0", "remaining 1"),
                              ("third 4", "third 3"), ("repeats 0", "repeats 1")):
            with self.assertRaises(ValueError):
                measurements(test, log.replace(remarks[0], remarks[0].replace(before, after)))
        self.assertEqual([actual["guest_invite_" + k] for k in
                          ("activity", "place", "meal", "accept", "decline", "alternatives", "repeated")],
                         [78, 129, 26, 3, 3, 6, 0])
        for before, after in (("subject 0", "subject 1"), ("visit 6", "visit 7"), ("word 78", "word 77"),
                              ("answer 0", "answer 1"), ("offered 0", "offered 1"),
                              ("alternative 1", "alternative 0"), ("restored 1", "restored 0")):
            with self.assertRaises(ValueError):
                changed = "\n".join(invitations).replace(before, after, 1)
                measurements(test, log.replace("\n".join(invitations), changed))
        with self.assertRaises(ValueError):
            measurements(test, log.replace("\n".join(invitations), "\n".join(reversed(invitations))))
        self.assertEqual([actual["guest_memory_" + k] for k in
                          ("replies", "lines", "dismiss", "ask", "pending")], [4, 24, 4, 4, 4])
        for before, after in (("initial 0", "initial 1"), ("replace 0", "replace 1"), ("recalled 3", "recalled 2"),
                              ("pending 0", "pending 1"), ("restored 1", "restored 0")):
            with self.assertRaises(ValueError):
                measurements(test, log.replace(remembered[0], remembered[0].replace(before, after)))
        with self.assertRaises(ValueError):
            measurements(test, log.replace("\n".join(remembered), "\n".join(reversed(remembered))))
        self.assertEqual([actual["guest_known_" + k] for k in ("decline", "empty", "learn")], [1, 1, 1])
        for before, after in (("retry 1", "retry 0"), ("replace 1", "replace 0"), ("known 163", "known 164"),
                              ("editors 2", "editors 1"), ("answers 14", "answers 8"), ("teacher 601", "teacher 0"),
                              ("restored 1", "restored 0")):
            with self.assertRaises(ValueError):
                measurements(test, log.replace(duplicates[2], duplicates[2].replace(before, after)))
        with self.assertRaises(ValueError):
            measurements(test, log.replace("\n".join(duplicates), "\n".join(reversed(duplicates))))
        for line in [birthday, *capacity, *duplicates, *phrases, *invitations, *remembered]:
            for replacement in ("", line + "\n" + line, line.replace("actor 2", "actor 3")):
                with self.assertRaises(ValueError):
                    measurements(test, log.replace(line, replacement))
        for before, after in (("duplicate 698", "duplicate 699"), ("friends 99", "friends 98"),
                              ("neighbors 98", "neighbors 97"), ("rows 700", "rows 699"),
                              ("refusal 4", "refusal 5"), ("contacts 0 rows", "contacts 1 rows")):
            with self.assertRaises(ValueError):
                measurements(test, log.replace(before, after))
        for line in deliveries:
            for replacement in ("", line + "\n" + line, line.replace("source 601", "source 602"),
                                line.replace("cleared 1", "cleared 0"), line.replace("reused 1", "reused 0"),
                                line.replace("canceled 1", "canceled 0"), line.replace("visit 2", "visit 3")):
                with self.assertRaises(ValueError):
                    measurements(test, log.replace(line, replacement))
        for line in replies:
            for replacement in ("", line + "\n" + line, line.replace("source 601", "source 602"),
                                line.replace("restored 1", "restored 0"), line.replace("word 163", "word 164")):
                with self.assertRaises(ValueError):
                    measurements(test, log.replace(line, replacement))
        for before, after in (("motion 89", "motion 90"), ("canceled 1 entries 2", "canceled 1 entries 1"),
                              ("reply 51 lines 5", "reply 51 lines 4"), ("answers 6 motion 69", "answers 5 motion 69"),
                              ("\n".join(reports), "\n".join(reversed(reports)))):
            with self.assertRaises(ValueError):
                measurements(test, log.replace(before, after))
        robo_lines = guest_lines(1, (0xF466, 0xF428, 0xF3DD, 0xF39D, 0xF35B, 0xF319, 0xF2D9, 0xF2A1, 0xF25C),
                                 ((21, 142, 162), (34, 74, 115), (6, 60, 65), (119, 1, 162)))
        robo = log.replace(usagi_lines, robo_lines).replace("actor 2", "actor 1")
        robo = robo.replace("reply 51 lines 5", "reply 51 lines 4")
        robo = robo.replace("refusal 4 contacts", "refusal 5 contacts")
        robo = robo.replace("topic 255234", "topic 126983")
        robo = robo.replace("word 78 ", "word 74 ").replace("word 129 ", "word 121 ")
        robo = robo.replace("greetings 2 lines 18", "greetings 2 lines 10")
        with self.assertRaises(ValueError):
            measurements("game-robo-guest-topics", robo)
        robo = robo.replace("22 lookups 72 lengths 6 6 0 22", "23 lookups 76 lengths 5 5 1 23")
        self.assertEqual(measurements("game-robo-guest-topics", robo)["quiz_category_lookups"], 76)
        self.assertEqual((actual["guest_blood_types"], actual["guest_privacy"], actual["guest_retained"],
                          actual["guest_card_reads"], actual["guest_write_refusals"]), (4, 1, 1, 6, 4))
        self.assertEqual((actual["guest_attributions"], actual["guest_unnamed"],
                          actual["guest_repeat_answers"]), (5, 5, 10))
        for before, after in ((teacher, ""), (teacher, teacher+"\n"+teacher), ("duplicates 0", "duplicates 1"),
                              ("named 5", "named 4"), ("anonymous 5", "anonymous 6"), ("from 601", "from 600"),
                              (card, ""), (card, card + "\n" + card), ("values 4", "values 3"),
                              ("clear 1", "clear 0"), ("retain 1", "retain 0"), ("row 601", "row 600"),
                              ("restores 6", "restores 5"), ("rejected 4", "rejected 3"),
                              (names, ""), (names, names + "\n" + names), ("paired 9", "paired 8"),
                              ("incomplete 1", "incomplete 0"), ("uses 37", "uses 36"),
                              (groups, ""), (groups, groups + "\n" + groups), ("groups 17", "groups 16"),
                              ("returned 34", "returned 33"), ("lookups 72", "lookups 71"),
                              ("6 6 0 22", "6 5 1 22"), ("questions 22", "questions 21"),
                              (quiz, ""), (quiz, quiz + "\n" + quiz), ("modes 2", "modes 1"),
                              ("correct 6", "correct 5"), ("wrong 12", "wrong 13"), ("declined 2", "declined 1"),
                              (revisit, ""), (revisit, revisit + "\n" + revisit), ("row 601", "row 602"),
                              ("flags 24", "flags 8"), ("visits 2 ", "visits 1 "),
                              (lesson, ""), (lesson, lesson + "\n" + lesson), ("words 8", "words 7"),
                              ("questions 6", "questions 7"), ("canceled 3", "canceled 1"), ("answers 112", "answers 111"),
                              ("actor 2", "actor 1"), ("visits 24", "visits 23"), ("answers 224", "answers 223"),
                              ("messages 480", "messages 0"), ("trait draws 304", "trait draws 303"),
                              ("retries 152", "retries 151"), ("contacts 16", "contacts 15"), (lines[0], lines[1]),
                              (lines[2], ""), (lines[3], lines[3]+"\n"+lines[3]), (lines[0], "Guest case error\n"+lines[0])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(test, log.replace(before, after, 1))

    def test_guest_registration_and_retry_require_the_same_answer(self):
        lines = ["Question actor 0 stage 0 visit 0 choices 4 lines 6 ASC 345",
                 "Timed introduction actor 0 ticks 3721 actions 14 idle 15 banners closed",
                 "Question actor 0 stage 0 visit 1 choices 1 lines 2 ASC 370",
                 "Question slot actor 0 stage 0 prepared 1 fields 140 unchanged cards 100"]
        for reply, count in (("already", 7), ("date", 10), ("private", 7)):
            lines += [f"First visitor actor 0 reply {reply} choices {count} lines 20 mentions 5 "
                      "updates 1 resumed 3672 contacts 1 ASC 408",
                      f"Guest confirm actor 0 reply {reply} delay 1 count 1 volume 128",
                      "Name conflict actor 0 row 601 editor 390 messages 2 referrals 1 reopened 494",
                      "Visitor retry actor 0 choices 2 owner mentions 2 ASC 371",
                      "Restored guest actor 0 unchanged cards 100",
                      f"Verified actor 0 visitor reply {reply} across two six-file saves"]
            if reply == "date":
                lines += ["Sparse visitor list actor 0 chose 699 cancelled -1 browsed 601",
                          "Visitor list actor 0 row 601 tabs 2 opened 392 feedback 481 resumed 546 player 559 "
                          "unchanged cards 100 ASC 371",
                          "Verified actor 0 cancelled a visit from the date save",
                          "Second visit actor 0 row 601 count 2 choices 7 lines 15 mentions 3 replies 1 updates 1 "
                          "resumed 3671 cards 100 ASC 345",
                          "Verified actor 0 met the same guest twice from the date save"]
        lines += ["Guest question actor 0 row 601 mask 8 category 16384 prepared 0 recorded 1",
                  "First visitor actor 0 reply automatic choices 7 lines 21 mentions 5 updates 1 resumed 3653 contacts 1 ASC 371",
                  "Guest confirm actor 0 reply automatic delay 1 count 1 volume 128",
                  "Verified actor 0 asked a guest without a pending question",
                  "Loaded visitor question actor 0 row 601 mask 8 category 16384 prepared 0 recorded 1",
                  "Guest report actor 0 row 601 flags 3364 to 292 messages 17 answers 4 cleared 7 contacts 2 save 1",
                  "Verified actor 0 discussed a visitor and returned to the room",
                  "Follow-up visit actor 0 row 601 count 2 choices 7 lines 15 mentions 4 replies 1 updates 1 resumed 3671 cards 100 ASC 371",
                  "Follow-up visit actor 0 row 601 count 3 choices 7 lines 15 mentions 4 replies 1 updates 1 resumed 3671 cards 100 ASC 371",
                  "Follow-up visit actor 0 row 601 count 4 choices 7 lines 15 mentions 4 replies 1 updates 1 resumed 3671 cards 100 ASC 371",
                  "Frequent guest actor 0 row 601 visits 4 category 524288 lines 11 replies 3 saved 1 other rows 19",
                  "Verified actor 0 saved an answer after four visits",
                  "Guest template actor 0 row 601 visit 2 choices 10 lines 17 editors 1 questions 1 delivered 0 pending 1 other rows 19 saved 1",
                  "Guest reply actor 0 row 601 visit 2 lines 11 answers 3 confirmed 1 other rows 19 saved 1",
                  "Guest template actor 0 row 601 visit 3 choices 7 lines 21 editors 0 questions 1 delivered 1 pending 0 other rows 19 saved 1",
                  "Verified actor 0 delivered the answer across three saves",
                  "Guest comparison retry actor 0 row 601 labels 2 back 1 timeout 0 contacts 0 saves 0",
                  "Guest comparison actor 0 row 601 visit 3 choices 11 lines 18 editors 2 selected 0 shown 1 pending 1 other rows 19 saved 1",
                  "Guest comparison reply actor 0 row 601 visit 3 selected 1 lines 11 answers 3 confirmed 1 other rows 19 saved 1",
                  "Guest comparison actor 0 row 601 visit 4 choices 8 lines 22 editors 0 selected 1 shown 3 pending 0 other rows 19 saved 1",
                  "Guest comparison reply actor 0 row 601 visit 3 selected 2 lines 11 answers 3 confirmed 1 other rows 19 saved 1",
                  "Guest comparison actor 0 row 601 visit 4 choices 8 lines 22 editors 0 selected 2 shown 3 pending 0 other rows 19 saved 1",
                  "Verified actor 0 delivered both comparison answers independently"]
        log, name = "\n".join(lines), "game-toro-visitors"
        result = measurements(name, log)
        self.assertEqual((result["registrations"], result["visitor_choices"], result["name_mentions"]), (4, 31, 20))
        self.assertEqual((result["visitor_lines"], result["resumed_ticks"], result["system_saves"]), (81, 14669, 23))
        self.assertEqual((result["guest_reports"], result["report_contacts"], result["report_answers"]), (1, 2, 4))
        self.assertEqual((result["automatic_questions"], result["guest_question_mask"]), (1, 8))
        self.assertEqual((result["second_visits"], result["second_mentions"], result["second_choices"]), (1, 3, 7))
        self.assertEqual((result["second_wait_ticks"], result["counted_contacts"]), (3671, 15))
        self.assertEqual((result["template_visits"], result["template_choices"], result["template_lines"]),
                         (2, 20, 49))
        self.assertEqual((result["template_replies"], result["template_deliveries"],
                          result["template_neighbors"], result["counted_contacts"]), (1, 1, 57, 15))
        self.assertEqual((result["comparison_back"], result["comparison_timeout"]), (1, 0))
        self.assertEqual((result["comparison_inputs"], result["comparison_choices"], result["comparison_lines"]),
                         (2, 33, 84))
        self.assertEqual((result["comparison_replies"], result["comparison_deliveries"],
                          result["comparison_neighbors"]), (2, 2, 95))
        self.assertEqual((result["follow_visits"], result["follow_lines"], result["follow_choices"]), (3, 45, 21))
        self.assertEqual((result["fourth_category"], result["fourth_answers"]), (524288, 3))
        self.assertEqual((result["list_cancellations"], result["unchanged_cards_after_cancel"]), (1, 100))
        self.assertEqual((result["retry_restarts"], result["unchanged_cards_after_retry"]), (3, 300))
        self.assertEqual((result["visitor_confirms"], result["visitor_delay"], result["visitor_gain"]), (4, 1, 128))
        confirm = "Guest confirm actor 0 reply automatic delay 1 count 1 volume 128"
        for text in ("", confirm + "\n" + confirm, confirm.replace("automatic", "private"),
                     confirm.replace("delay 1", "delay 0"), confirm.replace("volume 128", "volume 0"),
                     confirm.replace("actor 0", "actor 1"), confirm.replace("count 1", "count 2")):
            with self.subTest(text=text), self.assertRaises(ValueError):
                measurements(name, "\n".join(lines).replace(confirm, text))
        for old, new in (("actor 0", "actor 1"), ("prepared 1", "prepared 0"), (lines[0], ""),
                         ("idle 15", "idle 14"), ("already", "private"), ("date choices 10", "date choices 7"),
                         ("mentions 5", "mentions 0"), ("lines 20", "lines 0"), ("updates 1", "updates 2"),
                         ("resumed 3672", "resumed 3600"), ("contacts 1", "contacts 0"), ("ASC 408", "ASC 0"),
                         ("row 601", "row 699"), ("reopened 494", "reopened 390"), ("messages 2", "messages 3"),
                         ("referrals 1", "referrals 0"), ("cards 100", "cards 99"), (lines[7], ""),
                         ("chose 699", "chose 601"), ("cancelled -1", "cancelled 699"),
                         ("tabs 2", "tabs 1"), ("feedback 481", "feedback 390"), ("resumed 546", "resumed 541"),
                         ("player 559", "player 546"), ("date save", "different save"),
                         ("count 2 choices", "count 1 choices"), ("lines 15", "lines 14"),
                         ("mentions 3", "mentions 16"), ("replies 1", "replies 0"),
                         ("resumed 3671", "resumed 3600"), ("same guest", "another guest"),
                         ("mask 8", "mask 16"), ("category 16384", "category 8192"), ("recorded 1", "recorded 0"),
                         ("flags 3364 to 292", "flags 3364 to 3364"), ("contacts 2 save 1", "contacts 1 save 1"),
                         ("cleared 7", "cleared 0"), ("messages 17", "messages 0"), ("Loaded visitor question", ""),
                         ("count 3 choices", "count 4 choices"), ("visits 4 category", "visits 3 category"),
                         (lines[-14], ""), (lines[-13], lines[-13]+"\n"+lines[-13]),
                         (lines[-10], ""), (lines[-9], lines[-9]+"\n"+lines[-9]), (lines[-11], lines[-9]),
                         (lines[-7], ""), ("back 1 timeout 0", "back 0 timeout 1"),
                         ("contacts 0 saves 0", "contacts 1 saves 0"),
                         (lines[-6], ""), (lines[-4], lines[-2]), (lines[-3], lines[-5]),
                         ("visit 4 choices 8", "visit 3 choices 8"), ("shown 3", "shown 2"),
                         ("selected 0 shown 1", "selected 0 shown 0"), ("editors 2 selected", "editors 1 selected"),
                         (lines[-3], ""), (lines[-2], lines[-2]+"\n"+lines[-2]), (lines[-4], lines[-2]),
                         ("questions 1 delivered 0", "questions 0 delivered 0"), ("confirmed 1", "confirmed 0"),
                         ("delivered 1 pending 0", "delivered 1 pending 1"), ("category 524288", "category 65536"),
                         ("other rows 19", "other rows 18"), ("lines 11 replies 3", "lines 11 replies 2"),
                         ("automatic choices 7", "automatic choices 6"), ("resumed 3653", "resumed 0"),
                         (lines[10], lines[10]+"\n"+lines[10]), (lines[-1], ""), (lines[-1], lines[8])):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new, 1))

    def test_gift_wheel_stops_before_delivery_and_cancelled_slots_survive(self):
        name = "game-peer-gift"
        opened = "GAME49 selected gift exchange and venue 0"
        left, right = "a"*64, "b"*64
        rows = [opened, "Gift wheel seat 1 target 0 ticks 239 event 36", "Received gift 58 in exchange for 18",
                "saved_gift inventory="+left, opened, "Gift wheel seat 0 target 1 ticks 232 event 36",
                "Received gift 18 in exchange for 58", "saved_gift inventory="+right, opened,
                "saved_gift inventory="+left]
        rows.extend("cold_gift inventory="+value for value in (left, right, left))
        rows.append("Cold gift bags matched all 170 inventory rows and six files for 3 slots")
        for n, value in enumerate((right,left),1):
            rows.extend([opened, f"Prepared gift exchange closed without committing (participant {n})",
                         "saved_gift inventory="+value])
        rows.extend("cold_gift inventory="+value for value in (right,left))
        rows.append("Cold gift bags matched all 170 inventory rows and six files for 2 slots")
        for at in reversed(range(len(rows))):
            if rows[at] == opened:
                if not rows[at+1].startswith("Gift wheel "):
                    rows.insert(at+1, "PRESENT event 32 ASC 272 room restored exchange 0")
                rows.insert(at, "GAME67 offer slot 0 event 35")
            elif rows[at].startswith("Received gift "):
                rows.insert(at + 1, "GAME67 receipt slot 0 event 35 arg -1 held 96 returned")
                rows.insert(at + 2, "PRESENT event 32 ASC 272 room restored exchange 1")
        output = "\n".join(rows)
        self.assertEqual(measurements(name, output), {"offers": 5, "receipts": 2, "receipt_ticks": 96,
                                                     "stops": 2, "awards": 2, "cancelled": 3,
                                                     "cold_inventories": 5, "slots_checked": 850,
                                                     "speaker_opens": 5, "speaker_returns": 5})
        for altered in ("event 33 ASC 272", "event 32 ASC 266", "event 32 ASC 272 twice"):
            with self.assertRaises(ValueError):
                measurements(name,output.replace("event 32 ASC 272",altered,1))
        for i in range(len(rows)):
            with self.subTest(removed=i), self.assertRaises(ValueError):
                measurements(name, "\n".join(rows[:i]+rows[i+1:]))
        for old, new in (("239", "232"),("event 36","event 35"),("target 1","target 0"),
                         (left,right),("cold_gift inventory="+right,"cold_gift inventory="+left),
                         ("offer slot 0", "offer slot 1"), ("arg -1", "arg 0"), ("held 96", "held 95"),
                         ("gift 58","gift 18")):
            with self.assertRaises(ValueError):
                measurements(name,output.replace(old,new,1))

    @staticmethod
    def example_gifts(offset=0):
        return [f"Opening gift actor {a} letter {l} draw {d} item {offset+5*a+d} discard {s} "
                f"lines {s*(2+(a==3))} kept {1-s} diary 1"
                for a in range(5) for l in range(2) for d in range(5) for s in range(2)] + [
                "Opening gifts verified against 5 resident scripts"]

    @patch("record_native_run.OPENING_DRAW_DIGEST", hashlib.sha256(bytes(range(25))).hexdigest())
    def test_addressed_questions_need_a_pick_and_restore_for_each_actor(self):
        test = "game-room-talk-state"
        visits = [f"Question dispatch actor {a} restored {r} services 21,38,42"
                  for a in range(5) for r in range(2)]
        rows = [f"Actor {actor} directed questions row 601 picks 2 asks 21 editors 3"
                " template 1 comparison 1 cancellations 2 restored 2" for actor in range(5)]
        rows.extend(f"Actor {actor} friend requests picks 7 asks 44 created 6 reused 6 restored 6"
                    " cancelled 1 answer fixture declined 1 retried 1" for actor in range(5))
        rows.append("Question routing draws 2 empty 2 local 601 remote 602 full 20 rejected 18")
        rows.extend(f"Actor {i} mail forms birthday 3 previews 3 phone 4 relationship 4 reports 11 "
                    "visits 23 asks 185 returns 46" for i in range(5))
        rows.extend(self.returning_card_rows())
        rows.extend(self.example_gifts())
        for actor, counts in enumerate(((0, 2), (1, 2), (0, 1), (0, 1), (0, 1))):
            for sender, answers, memo, mentions in ((-1, counts[0], 2, 0), ((actor-1) % 5, counts[1], 1, 3)):
                rows.append(f"sender-greeting actor={actor} sender={sender} greeting_answers={answers} "
                            f"gifts=1 diaries=1 lessons=3 memo_lesson={memo} memo_answers=2 "
                            f"name_lines={mentions} repeats=0 flags=65")
        gifts = {}
        names = ("toro", "robo", "usagi", "inu", "kaeru")
        items = ((113, 16), (100, 18), (114, 14), (111, 17), (98, 19))
        replies, expected_replies = self.example_gift_replies(items)
        rows.extend(replies)
        for actor, pair in enumerate(items):
            for index, role in enumerate(("first", "second")):
                gifts[f"{names[actor]}_gift_{role}_item"] = pair[index]
                gifts[f"{names[actor]}_gift_{role}_ticks"] = 239 if index else 232
            for seat, item in enumerate(pair):
                rows.append(f"Gift roulette actor={actor} seat={seat} target={1-seat} ticks={239 if seat else 232} "
                            f"event36=1 offered={3*seat} slot=0 received={item} returned=1")
                rows.append(f"GAME67 actor={actor} seat={seat} offer={3*seat} received=0 "
                            f"event35={3*seat},-1 returned=1")
        rows.extend(("GAME67 actor=0 seat=0 offer=1 received=1 event35=1,-1 returned=1",
                     "GAME67 actor=1 seat=1 offer=3 received=1 event35=3,-1 returned=1"))
        for actor, count in enumerate((48, 40, 33, 31, 30)):
            refused = (4, 0, 1, 1, 1)[actor]
            rows.append(f"partner-topics actor={actor} accepted={count} rejected={refused} retained={refused} "
                        f"deferred=4 reports=4 forgotten=4 birthday-peer={(actor + 1) % 5}")
        from itertools import product
        from native_verification import PARTNER_WIDTHS, partner_replies
        from native_verification import guest_profile_cases, guest_profile_replies
        profiles, variants, addresses = {}, [], {}
        for key, name, actor, group, rank, body, width, cases in guest_profile_cases():
            addresses[actor, rank] = body
            profiles[key] = (1 << (width * len(cases))) - 1
            for case, result in cases:
                for path in range(1, width + 1):
                    variants.append(f"Card reply {group} actor {actor} rank {rank} case {case} path {path} "
                                    f"body {body} result {result}")
        self.assertEqual((len(variants), len(profiles)), (129, 20))
        rows.extend(variants)
        from room_outing_cases import SUBTYPE_RESULTS, subtype_cases
        from native_verification import lesson_selectors
        selectors, direct = {}, []
        for key, actor, pc, arm, group, cases in subtype_cases():
            selectors[key] = (1 << len(cases)) - 1
            top = SUBTYPE_RESULTS[group]
            back = 0
            for first, second, result in cases:
                fields = f"{actor} {group} {first} {second}"
                for menu in ((group, 384) if top[first] == "food" else (group,)):
                    count = len(SUBTYPE_RESULTS[menu])
                    direct.append(f"Subtype prompt {fields} {menu + actor} {count} {menu:064x}")
                value = "-2 0 0" if result is None else f"163 {result[0]} {result[1]}"
                back += result is None
                direct.append(f"Subtype return {fields} {value}")
            direct.append(f"Lesson dispatch {actor} {pc} {arm} {group} {len(top)} {len(cases)} {back}")
        self.assertEqual((len(direct), len(selectors)), (495, 45))
        rows.extend(direct)
        from native_verification import directed_questions
        addressed, events = {}, []
        for actor in range(5):
            for card in (601, 602):
                addressed[f"directed_questions_{actor}_{card}"] = (1 << 28) - 1
                for first in range(5):
                    a = hashlib.sha256(b"B").hexdigest() if first == 4 else f"{100*actor+first:064x}"
                    for second in range(4):
                        b = hashlib.sha256(b"C").hexdigest() if second == 3 else f"{100*actor+50+second:064x}"
                        count = 3 + int(first == 4) + int(second == 3)
                        events.append(f"Directed pair {actor} {card} {first} {second} {a} {b} 2 {count} 21")
            for card in (601, 602):
                events.extend(f"Directed discard {actor} {card} {draft} {phase}"
                              for draft in (0, 1) for phase in range(3))
                events.append(f"Directed discards {actor} {card} 2 6 51")
            events.extend(f"Directed recovery {actor} {card} {mode} 2" for card in (601, 602) for mode in (1, 2))
        self.assertEqual(len(events), 290)
        rows.extend(events)
        masks = {}
        for actor, (name, widths) in enumerate(PARTNER_WIDTHS.items()):
            for width in (1, 2, 4):
                masks[f"interview_{name.lower()}_{width}"] = sum(
                    1 << i for i, n in enumerate(widths) if n == str(width))
            for rank, width in enumerate(map(int, widths)):
                entry = addresses.get((actor, rank), 5000 + 100 * rank)
                for path in product(range(2), repeat=width.bit_length()-1):
                    choices = "".join(f" {entry+5+i*10}/2/{pick}" for i, pick in enumerate(path))
                    rows.append(f"Partner path actor {actor} rank {rank} body {entry} choices{choices} done")
            paths, questions, depth = ((104, 120, 2), (56, 32, 1), (67, 70, 2), (37, 14, 2), (37, 16, 2))[actor]
            rows.append(f"Partner replies actor {actor} paths {paths} questions {questions} "
                        f"alternate {questions//2} depth {depth}")
        rows.append("GAME20 actors 5 states 3 fields 11 reads 330 previous 5 reset 5")
        rows.extend(("Departure activity 395 interrupt 1 release 1 waits 61 lamp 154 off 1 next 174",
                     "Departure activity home period 0 lamp 153 after 176 before 157"))
        rows.extend(visits)
        attention = {}
        for index, name in enumerate(names):
            for scene, place in ((0, "home"), (12, "roof")):
                for action, purpose in enumerate(("talk", "lesson")):
                    rows.append(f"Attention actor={index} scene={scene} action={action} "
                                "shown=32766 walk=13106 turn=19661 returned=14")
                    key = f"{name}_attention_{place}_{purpose}_"
                    for field, n in zip(("shown", "walk", "turn", "returned"), (32766, 13106, 19661, 14)):
                        attention[key+field] = n
        output = "\n".join(rows)
        self.assertEqual(measurements(test, output), {
            **masks, **profiles, **selectors, **addressed, "opening_gift_choices": 25,
            **{name+"_opening_paths": 0xfffff for name in ("toro", "robo", "usagi", "inu", "kaeru")},
            **{name+"_opening_lines": 30 if name == "inu" else 20
               for name in ("toro", "robo", "usagi", "inu", "kaeru")},
            "departure_interrupts": 1, "interrupted_waits": 61, "early_lamp_returns": 1,
            "question_pickers": 10, "question_titles": 10,
            "profile_reads": 330, "profile_fields": 11, "farewell_resets": 5,
            "gift_views": 12, "nonzero_receipts": 2, "view_events": 24,
            "gift_returns": 10, "gift_actors": 5, "moved_slots": 5,
            **gifts, **expected_replies, **attention,
            "partner_topics": 182, "partner_refusals": 7, "partner_reports": 20, "forgotten_cards": 20,
            "sender_profiles": 10, "memo_lessons": 30, "sender_mentions": 15, "memo_choices": 20,
            "question_reports": 55, "question_visits": 115, "mail_asks": 925, "mail_returns": 230,
            "card_unread_pairs": 20, "card_replies_changed": 40,
            "card_birthday_reversals": 20, "card_relationship_reversals": 20,
            "routing_refusals": 18, "routing_capacity": 20,
            "request_picks": 35, "request_asks": 220, "created_requests": 30, "reused_requests": 30,
            "restored_requests": 30, "prior_reply_cases": 10,
            "actors": 5, "recipient_picks": 10, "question_asks": 105,
            "question_editors": 15, "restored_questions": 10})
        log = [r for r in rows if r.startswith("Partner path ")]
        for row in (log[0], log[1], log[-1]):
            for replacement in ("", row+"\n"+row, row.replace("/2/", "/3/"), row.replace("rank ", "rank 1")):
                with self.assertRaises(ValueError):
                    measurements(test, output.replace(row, replacement))
        for before, after in (("5005/2/0", "5005/2/1"), ("5005/2/1", "5010/2/1"),
                              ("body 5100", "body 5000"), ("paths 104", "paths 103")):
            with self.assertRaises(ValueError):
                measurements(test, output.replace(before, after, 1))

        def decoded(values, current=True):
            obs = {"partner_topics": 182, **values}
            return partner_replies({test: {"state": "passed", "observations": obs}}, current=current)

        for fragment in (variants[0], variants[10], variants[-1]):
            for replacement in ("", fragment + "\n" + fragment, fragment + "0"):
                with self.assertRaises(ValueError):
                    measurements(test, output.replace(fragment, replacement))
        record = {"state": "passed", "programs": ["room-talk-state-tests.exe"],
                  "scripts": ["test_room_text.py"]}

        def read_directed(fields, current=True, **override):
            return directed_questions({test: {**record, "observations": fields, **override}}, current=current)

        self.assertEqual(read_directed({}, False), {})
        self.assertEqual(read_directed(addressed), addressed)
        self.assertEqual(sum(m.bit_count() for m in addressed.values()), 280)
        for key, mask in addressed.items():
            for wrong in (True, float(mask), mask ^ 1, mask ^ (1 << 25), mask ^ (1 << 27), 1 << 28, None):
                invalid = {**addressed, key: wrong}
                if wrong is None:
                    del invalid[key]
                with self.assertRaises(ValueError):
                    read_directed(invalid, False)
        with self.assertRaises(ValueError):
            read_directed({})
        with self.assertRaises(ValueError):
            read_directed(addressed, scripts=[])
        with self.assertRaises(ValueError):
            read_directed({**addressed, "directed_questions_0_603": 1})
        for fragment in (events[0], events[39], events[40], events[53], events[54], events[-1]):
            for replacement in ("", fragment + "\n" + fragment, fragment + "0"):
                with self.assertRaises(ValueError):
                    measurements(test, output.replace(fragment, replacement, 1))
        for index in (0, 3, 19, 20):
            fragment = events[index]
            with self.assertRaises(ValueError):
                measurements(test, output.replace(fragment, fragment.replace(fragment.split()[6], "f"*64), 1))

        def read_selectors(fields, current=True):
            return lesson_selectors({test: {**record, "observations": fields}}, current=current)

        self.assertEqual(read_selectors({}, False), {})
        self.assertEqual(read_selectors(selectors), selectors)
        self.assertEqual(sum(m.bit_count() for m in selectors.values()), 210)
        for k, v in selectors.items():
            for wrong in (True, float(v), v ^ 1, None):
                invalid = {**selectors, k: wrong}
                if wrong is None:
                    del invalid[k]
                with self.assertRaises(ValueError):
                    read_selectors(invalid, False)
        with self.assertRaises(ValueError):
            read_selectors({})
        with self.assertRaises(ValueError):
            read_selectors({**selectors, "lesson_selector_0_10": 1})
        for fragment in (direct[0], direct[1], direct[12], direct[-1]):
            for replacement in ("", fragment + "\n" + fragment, fragment + "0"):
                with self.assertRaises(ValueError):
                    measurements(test, output.replace(fragment, replacement, 1))

        def read_profiles(fields, current=True):
            obs = {"partner_topics": 182, **masks, **fields}
            return guest_profile_replies({test: {**record, "observations": obs}}, current=current)

        self.assertEqual(read_profiles({}, False), {})
        self.assertEqual(read_profiles(profiles), profiles)
        with self.assertRaises(ValueError):
            read_profiles({})
        for key, value in profiles.items():
            for wrong in (True, float(value), value ^ 1, None):
                values = {**profiles, key: wrong}
                if wrong is None:
                    del values[key]
                with self.assertRaises(ValueError):
                    read_profiles(values, current=False)
        with self.assertRaises(ValueError):
            read_profiles({**profiles, "guest_profile_toro_38": 1})
        with self.assertRaises(ValueError):
            read_profiles({**profiles, "interview_toro_2": 1})
        with self.assertRaises(ValueError):
            record["programs"] = ["post-profile-tests.exe"]
            read_profiles(profiles)

        self.assertEqual(sum(sum(n) for n in decoded(masks).values()), 301)
        self.assertEqual(decoded({}, False), {})
        for key in masks:
            for replacement in (True, masks[key] ^ 1, None):
                values = {**masks, key: replacement}
                if replacement is None:
                    del values[key]
                with self.assertRaises(ValueError):
                    decoded(values)
        for token in ("interrupt 1", "release 1 waits", "waits 61", "lamp 154", "lamp 153", "next 174",
                      "services 21,38,42", "restored 1 services", "fields 11", "reads 330", "reset 5", "Actor 2", "row 601", "picks 2", "asks 21", "editors 3", "template 1",
                      "comparison 1", "cancellations 2", "restored 2", "picks 7", "asks 44", "created 6",
                      "reused 6", "restored 6", "cancelled 1", "declined 1", "retried 1", "rejected 18", "full 20",
                      "birthday 3", "previews 3", "phone 4", "relationship 4", "reports 11", "visits 23",
                      "Opening gifts verified", "kept 1 diary 1", "discard 1 lines 3",
                      "asks 185", "returns 46", "sender=0", "sender=-1", "greeting_answers=2",
                      "gifts=1", "diaries=1", "lessons=3", "memo_lesson=2", "memo_lesson=1",
                      "memo_answers=2", "name_lines=3", "repeats=0", "flags=65", "accepted=33", "rejected=4",
                      "offer=1 received=1", "event35=3,-1", "event35=0,-1",
                      "retained=1", "deferred=4", "reports=4", "forgotten=4", "birthday-peer=0",
                      "seat=1", "target=0", "ticks=232", "ticks=239", "offered=3", "received=100",
                      "event36=1", "slot=0", "returned=1"):
            with self.assertRaises(ValueError):
                measurements(test, output.replace(token, "-", 1))
        for bad in (rows[1:], rows[::-1], rows + rows[:1]):
            with self.assertRaises(ValueError):
                measurements(test, "\n".join(bad))

    def test_questions_require_the_old_card_and_two_empty_saves(self):
        lines = ["Timed script ticks 3679 draws 28 boundary 0 motions 17",
                 "Timed script ticks 3754 draws 28 boundary 1 motions 17",
                 "Actor 2 prepared, kept and withdrew the custom question",
                 "Question actor 2 stage 0 visit 0 choices 4 lines 6 ASC 345",
                 "Timed introduction actor 2 ticks 3721 actions 14 idle 15 banners closed",
                 "Question actor 2 stage 0 visit 1 choices 1 lines 2 ASC 370",
                 "Question slot actor 2 stage 0 prepared 1 fields 140 unchanged cards 100",
                 "Question actor 2 stage 1 visit 0 choices 4 lines 4 ASC 400",
                 "Owner introduction actor 2 early 88 prompt 116 reply 304 mentions 2 banners closed",
                 "Question actor 2 stage 1 visit 1 choices 2 lines 5 ASC 340",
                 "Question actor 2 stage 1 visit 2 choices 5 lines 4 ASC 341",
                 "Question slot actor 2 stage 1 prepared 0 fields 140 unchanged cards 100",
                 "Question actor 2 stage 2 visit 0 choices 4 lines 5 ASC 399",
                 "Name retry actor 2 editor 382 reopened 513 retry 525",
                 "Owner introduction actor 2 early 88 prompt 116 reply 304 mentions 2 banners closed",
                 "Question actor 2 stage 2 visit 1 choices 3 lines 12 ASC 371",
                 "Entered owner actor 2 editor 390 characters 3",
                 "Owner introduction actor 2 early 88 prompt 116 reply 304 mentions 2 banners closed",
                 "Question actor 2 stage 2 visit 2 choices 2 lines 9 ASC 344",
                 "Question slot actor 2 stage 2 prepared 0 fields 140 unchanged cards 100",
                 "Verified actor 2 birthday question across three saves and two restarts",
                 "Name conflict actor 2 row 699 editor 401 messages 3 referrals 2 reopened 510",
                 "Visitor retry actor 2 choices 2 owner mentions 2 ASC 444",
                 "Visitor fixture actor 2 unchanged cards 100"]
        log, name = "\n".join(lines), "game-usagi-first-questions"
        result = measurements(name, log)
        self.assertEqual((result["messages"], result["answers"], result["saved_fields"]), (47, 25, 420))
        self.assertEqual((result["room_visits"], result["owner_replies"], result["retry_delay"]), (8, 3, 131))
        self.assertEqual(result["entered_owner_names"], 1)
        self.assertEqual((result["duplicate_fixture_card_checks"], result["conflict_messages"]), (100, 3))
        self.assertEqual((result["wait_ticks"], result["idle_actions"]), (3721,14))
        for old, new in (("actor 2", "actor 3"), ("prepared 1", "prepared 0"), ("prepared 0", "prepared 1"),
                         ("fields 140", "fields 139"), ("ASC 345", "ASC 0"), ("choices 5", "choices 4"),
                         (lines[0], ""), (lines[3], ""), (lines[4], lines[3]), (lines[-1], ""),
                         ("ticks 3721", "ticks 3630"), ("idle 15", "idle 14"), ("boundary 1", "boundary 0"),
                         ("banners closed", "banners open"), ("motions 17", "motions 16"),
                         ("early 88", "early 115"), ("reply 304", "reply 116"), ("reply 304", "reply 717"),
                         ("mentions 2", "mentions 1"), ("visit 2 choices 5", "visit 1 choices 5"),
                         (lines[8], ""), (lines[9], lines[8]), ("unchanged cards 100", "unchanged cards 99"),
                         ("editor 382", "editor 300"), ("reopened 513", "reopened 442"),
                         ("retry 525", "retry 513"), ("choices 3 lines 12", "choices 2 lines 12"),
                         ("editor 390", "editor 304"), ("characters 3", "characters 2"),
                         ("Entered owner actor 2", "Entered owner actor 0"), (lines[-8], ""),
                         (lines[-6], ""), (lines[-8], lines[-8]+"\n"+lines[-8]),
                         ("row 699", "row 698"), ("messages 3 referrals 2", "messages 2 referrals 1"),
                         ("reopened 510", "reopened 401"), ("owner mentions 2", "owner mentions 0"),
                         (lines[-1], lines[-1]+"\n"+lines[-1]), (lines[-4], ""), (lines[-2], ""),
                         (lines[5], lines[5]+"\n"+lines[5])):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new, 1))

    def test_sustained_room_load_matches_the_last_clock_and_all_history_bytes(self):
        # Synthetic transcript. This checks the reader, independent of the native tests.
        empty = "28839e33bb13b096eabbc70eccbfeed1183d206254f4e77d24ff5eb0060c1b3b"
        events = []
        for cold, count in enumerate((180, 1)):
            before = 60 * cold
            total = 2 + cold * 180
            clock = 697 + 180 * cold
            events += [f"Sustained actor 2 resume {cold} input 6",
                       f"Conversation history input actor 2 topics {before} cursor {before} digest " + (empty, "b" * 64)[cold],
                       f"Actor 2 day 1 contacts {total} hour {clock//60} minute {clock%60}"]
            for i in range(1, count + 2):
                back = not cold and i >= 10
                serial = i + int(back)
                if i == 10:
                    events.append("Automatic return 10 before input 10")
                if i <= count:
                    scene = 3 if i == 9 else 0
                    if i == 121:
                        events += ["Timed room-control-request minute 818 step 33 value 162",
                                   "Timed pause minute 818 activity 241 current 242 waiting 0 selected 445 started 445 "
                                   "released 0 remaining 0 conversation 121 active 0 topic 401518 boundary 0 script 0",
                                   "Timed resume minute 818 frames 1840 activity 242"]
                    command = 445 if i == 121 else 351
                    events.append(f"Play minute {clock+i} scene {scene} activity {i*2} command {command} request {serial}")
                if i == 7:
                    events += ["Selection 7 site 625a4 topic 4f919 row 7", "Rejected 7 topic 4f919"]
                pc = "8e05" if i > count else "6206e"
                events += [f"Selection {serial} site 63dc1 topic {pc} row -1",
                           f"Contact {serial} topic {pc} last 96ab messages 3 answers 1 editors 1 completed 1 frame {260*i}",
                           f"After contact {serial} activity {2*i+1} command 341"]
            events.append(f"Conversation history output actor 2 topics {60+cold} cursor {60+cold} digest "
                          + "bc"[cold] * 64)
            if cold:
                events.append("Cold session actor 2 changed 1 retained 99")
            events += [f"After save day 1 contacts {total+count} diary {2+cold} expected {2+cold} resets {0 if cold else 18}",
                       f"Sustained actor 2 resume {cold} output 6 unchanged 6"]
        log, name = "\n".join(events), "game-usagi-sustained"
        actual = measurements(name, log)
        self.assertEqual((actual["consecutive_contacts"], actual["cold_contacts"], actual["resumed_activities"],
                          actual["topic_declines"], actual["history_rows"], actual["unchanged_cells"]),
                         (180, 1, 183, 1, 60, 99))
        self.assertEqual((actual["timed_controls"], actual["extended_waits"], actual["longest_wait"]),
                         (1, 1, 1840))
        for old, new in (("value 162", "value 168"), ("frames 1840", "frames 1800"),
                         ("selected 445", "selected 407"), ("boundary 0", "boundary 7"),
                         ("activity 242 command 445", "activity 242 command 407"),
                         ("conversation 121 active 0", "conversation 121 active 1"),
                         ("9 scene 0", "9 scene 21"), ("return 10", "return 11"), ("Rejected 7", "Rejected 8"),
                         ("7 topic 6206e", "7 topic 6206f"), ("request 181", "request 180"),
                         ("Contact 181", "Contact 180"), ("completed 1", "completed 0"),
                         ("After contact 182", "After contact 181"), ("topic 8e05 last", "topic 6206e last"),
                         ("activity 363", "activity 361"), ("contacts 182 hour 14", "contacts 182 hour 13"),
                         (empty, "f" * 64), ("topics 60 cursor 60", "topics 60 cursor 61"), ("b" * 64, "a" * 64),
                         ("changed 1 retained 99", "changed 0 retained 100"), ("contacts 183", "contacts 182"),
                         ("resets 18", "resets 17"), ("resume 1 output 6", "resume 1 output 5"),
                         (events[-1], events[-1] + "\n" + events[-1])):
            self.assertTrue(old in log, old)
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new, 1))

    def test_sound_positions_distinguish_repetition_and_extra_tracks(self):
        from native_verification import cue_cells, cue_key_counts, CUE_SOURCE
        from record_native_run import cue_sources, pack_cues
        plan = "677X66SSU"
        self.assertEqual(cue_key_counts(plan, dict(base=".1RX..", gait="R1.X..", tail="...X1.")),
                         ("GBBXT6SSU", 3))
        for bad in (".1RX.", ".1RX..X", ".1RR..", "X1RX.."):
            with self.assertRaises(ValueError):
                cue_key_counts(plan, {"base": bad})
        pattern = "6"*322+"777XX"+"U"*9
        data = pack_cues("plan", 0, pattern, CUE_SOURCE)
        self.assertEqual(cue_cells(data, 0, "plan"), pattern)
        for value in (7, 1 << 48, -1, True):
            with self.assertRaises(ValueError):
                cue_cells(dict(data, cue_grid_plan_0_0=value), 0, "plan")
        with self.assertRaises(ValueError):
            cue_sources("Sound plan 0 mounted=207 other=0 unnamed=3 states="+pattern)

    def test_motion_sound_finders_distinguish_unmounted_and_unnamed(self):
        from native_verification import CUE_BANKS
        page = (ROOT / "tools/native_coverage.html").read_text(encoding="utf-8")
        actions = re.findall(r'<button [^>]*data-cue-find="([^"]+)"[^>]*>([^<]+)</button>', page)
        self.assertCountEqual([mark for mark, _ in actions], "7GTAMXSU")
        labels = dict(actions)
        self.assertEqual(labels["S"], "Find unpackaged")
        self.assertIn("without an ASC name", labels["U"])
        # The current bank has only unnamed positions outside the mounted clips.
        self.assertEqual(sum(row[6] for row in CUE_BANKS), 0)
        self.assertEqual([row[7] for row in CUE_BANKS], [9, 0, 0, 0, 0, 0])

    def test_motion_sound_exercises_keep_the_guest_walk_separate(self):
        from native_verification import CUE_BANKS, cue_roles, cue_cells
        from record_native_run import cue_commands
        lines = []
        for actor, bank in enumerate(CUE_BANKS):
            states = "R" + "."*(sum(bank[3:5])-1) + "X"*bank[5]
            for role in cue_roles(actor):
                lines.append(f"Command cues {role} {actor} events=2 last=0 off_grid=0 blend=1 restarts=0 states={states}")
        valid = "\n".join(lines)
        result = cue_commands(valid)
        self.assertEqual(cue_cells(result, 5, "approach"), "R"+"."*30)
        for old, new in (("approach", "base"), ("gait 1", "gait 0"), ("XX", "X."), ("events=2", "events=1"),
                         ("last=0", "last=3"), ("R.", "R"), (lines[-1], ""), ("R.", "1.")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                cue_commands(valid.replace(old, new, 1))

    @staticmethod
    def hall_lines():
        return [
            "Hall actor 0 samples 1485 commands 63 doors 204 entry 182 held 934 release 1192 requests 1",
            "Hall actor 1 samples 1226 commands 63 doors 204 entry 138 held 790 release 979 requests 1",
            "Hall actor 2 samples 1397 commands 63 doors 204 entry 159 held 876 release 1105 requests 1",
            "Hall actor 3 samples 1366 commands 63 doors 204 entry 164 held 872 release 1101 requests 1",
            "Hall actor 4 samples 1485 commands 63 doors 204 entry 182 held 934 release 1192 requests 1",
        ]

    def test_rating_probes_belong_to_one_scenario(self):
        from native_verification import RATING_PROBES, checked_ratings
        from record_native_run import read_ratings

        for name, spec in RATING_PROBES.items():
            output = "\n".join(line for line, _ in spec)
            fields, _ = read_ratings(name, output)
            row = dict(state="passed", observations=fields,
                       programs=["room-talk-state-tests.exe"], scripts=["test_room_text.py"])
            self.assertEqual(checked_ratings({name: row}), {name: fields})
            self.assertEqual(checked_ratings({name: dict(row, state="failed")}), {})
            self.assertEqual(checked_ratings({name: dict(row, observations={})}, current=False), {})
            for broken in ("", output+"\n"+output, output+"9"):
                with self.assertRaises(ValueError):
                    read_ratings(name, broken)
            for attr in ("scripts", "programs"):
                with self.assertRaises(ValueError):
                    checked_ratings({name: dict(row, **{attr: []})})
            with self.assertRaises(ValueError):
                checked_ratings({"game-roster-history": row})
            for k, v in fields.items():
                for bad in (v+1, float(v)):
                    with self.assertRaises(ValueError):
                        checked_ratings({name: dict(row, observations={**fields, k: bad})})

    def test_rating_pair_comes_from_one_lesson_trace(self):
        from record_native_run import ConditionalCoverage, trace_members

        # A separate procedure contributes an earlier conditional. Its two
        # bits cannot substitute for either direction at rank 914.
        size = 55
        layout = [1026, 3072 | 53]
        full = (1 << size)-1
        sites = ((1 << 1) | (1 << 18)).to_bytes(7, "little").hex()
        decisions = ConditionalCoverage(sites, size, 2)
        decisions.add(full, "0f")  # Earlier profiles already show both directions.

        def read(edges="0d", mask=full, profile=32, row="00104e0d0"):
            bits = mask.to_bytes(7, "little").hex()
            line = (f"route_commands actor=0 profile={profile} total={size} "
                    f"seen={mask.bit_count()} mask={bits} edges={edges}")
            return trace_members([line], "Toro", 0, profile, size, route=True, decisions=decisions,
                                 rating=(layout, row))

        self.assertEqual(read(), full)
        for bad in (dict(edges="07"), dict(edges="09"), dict(profile=33), dict(row="00104c0d2"),
                    dict(row="00104f0d1"), dict(row="00004e0d0"),
                    *(dict(mask=full ^ (1 << (i+2))) for i in (0, 17, 18, 19, 20, 50, 51, 52))):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                read(**bad)

    def test_rating_map_matches_the_decline_and_acceptance(self):
        from native_verification import RATING_TEST, check_rating_map, rating_fields

        cell = (1 << 30) | (53 << 12) | 3072 | 53

        def verify(pair="3", row="00104f0d1", word=cell, profile=32, hits=53):
            obs = dict(rating_fields(RATING_TEST), route_profile=profile, route_commands=hits)
            tests = {RATING_TEST: dict(state="passed", observations=obs)}
            record = dict(procedures=f"000000402{word:09x}", decisions=["3", pair],
                          returns=[""]*914+[row])
            check_rating_map(tests, {"Toro": record})

        verify()
        for bad in (dict(pair="1"), dict(pair="2"), dict(pair="30"), dict(row="00104e0d1"),
                    dict(row="00104f0d0"), dict(row="00104d0d3"), dict(word=cell ^ (1 << 30)),
                    dict(word=cell - (1 << 12)), dict(profile=33), dict(hits=52)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                verify(**bad)

    def test_selected_rows_require_their_own_input_and_render_checks(self):
        from native_verification import FOCUS_ROUTES, selection_focus
        from record_native_run import read_selection_focus

        self.assertEqual(len(FOCUS_ROUTES), 11)
        for name, (program, script, lines) in FOCUS_ROUTES.items():
            text = "\n".join(f"Visible focus {line}" for line in lines)
            with self.subTest(test=name):
                row = {"state": "passed", "programs": [program + ".exe"],
                       "scripts": [script + ".py"] if script else [],
                       "observations": read_selection_focus(name, text)}
                paths = selection_focus({name: row})
                self.assertEqual(paths[0]["name"], name)
                self.assertEqual(len(paths[0]["rows"]), len(lines))
                for bad in ("", text + "\n" + text, text + "0", text.replace(" ", "   ", 1)):
                    with self.assertRaises(ValueError):
                        read_selection_focus(name, bad)
                for bad in (dict(row, observations={}), dict(row, programs=[]),
                            dict(row, scripts=["other.py"])):
                    with self.assertRaises(ValueError):
                        selection_focus({name: bad})
                for k, v in row["observations"].items():
                    for invalid in (float(v), v + 1):
                        bad = dict(row, observations={**row["observations"], k: invalid})
                        with self.assertRaises(ValueError):
                            selection_focus({name: bad})
                self.assertEqual(selection_focus({name: dict(row, state="failed")}), [])
                self.assertEqual(selection_focus({name: dict(row, observations={})}, current=False), [])
        self.assertEqual(read_selection_focus("other", "Visible focus lesson rows 19"), {})

    def test_apply_timing_leaves_the_room_input_transcript_intact(self):
        from record_native_run import measured_run
        test = "room_input_gate"
        owner = {"programs": ["room_input_gate-tests.exe"], "scripts": []}
        lines = [
            "GAME0/3 scheduled handoffs 4 busy polls 68",
            "GAME78 default 0 enabled 1 held 0 independent 1 retained 1 fallthrough 1 empty 1",
            "Visible focus options held 2 restored 1",
            "Visible focus options held 3 restored 1",
            "Room event (0,0), (12,5), GAME0/3 ordering, modal edges and Right priority passed",
        ]
        data = measured_run(test, "\n".join(lines), owner)
        self.assertEqual(data["scheduled_handoffs"], 4)
        self.assertEqual(data["focus_options_1_held"], 3)
        for index in range(len(lines)):
            with self.assertRaises(ValueError):
                measured_run(test, "\n".join(lines[:index] + lines[index + 1:]), owner)
        with self.assertRaises(ValueError):
            measured_run(test, "\n".join(lines + ["unrelated"]), owner)

    def test_hall_tracking_uses_each_character_and_both_doors(self):
        from native_verification import hall_camera
        from record_native_run import read_hall_path
        lines = self.hall_lines()
        full = "\n".join(lines)
        actual = read_hall_path(full)
        trial = dict(state="passed", observations=actual, programs=["cold-room-actor-tests.exe"], scripts=[])

        def rows(**changes):
            return hall_camera({"game-room-actor": {**trial, **changes}})

        self.assertEqual(len(actual), 35)
        self.assertEqual([r["held"] for r in rows()], [934, 790, 876, 872, 934])
        self.assertEqual(rows(state="failed"), [])
        self.assertEqual(hall_camera({"game-room-actor": {**trial, "observations": {}}}, current=False), [])
        for bad in (lines[1:], lines[::-1], lines + lines[:1], [lines[0].replace("doors 204", "doors 200"), *lines[1:]]):
            with self.assertRaises(ValueError):
                read_hall_path("\n".join(bad))
        for key in actual:
            for bad in ({k: n for k, n in actual.items() if k != key}, {**actual, key: actual[key] + 1}):
                with self.assertRaises(ValueError):
                    rows(observations=bad)
        for changes in (dict(programs=[]), dict(scripts=["test.py"]), dict(observations={}),
                        dict(observations={**actual, "hall_3_requests": True}),
                        dict(observations={**actual, "hall_5_entry": 182})):
            with self.assertRaises(ValueError):
                rows(**changes)

    def test_corner_needs_both_activity_sequences(self):
        corner = ["Command 533 stopped at 1800,1500", "Command 538 stopped at 2600,2300"]
        done = "Kaeru approach completed in 89 moving updates"
        followup = "Command 539 stopped at 2600,2300"
        poses = [f"First-pass actor {a} command {cmd} round {r} release {end} sounds {at}"
                 for a in range(5) for r in range(2)
                 for cmd, end, at in [(37, 18, 13), (44, 26, ["10 26", "15", "10 26", "10 26", "10 26"][a]),
                                      (49, 22, [13, 13, 13, 17, 13][a])]]
        text = "\n".join([*self.hall_lines(), *corner, done, *corner, followup, done, *poses, "First-pass poses 30 events 38 wrong 0"])
        result = measurements("game-room-actor", text)
        self.assertEqual({k: v for k, v in result.items() if not k.startswith("hall_")}, {"corner_approaches": 2, "corner_steps": 178, "followup_command": 539,
                                  "cue_poses": 30, "cue_pose_events": 38})
        for bad in (text.replace("10 26", "10", 1), text.replace("17", "13", 1), text.replace(poses[0], "", 1),
                    text.replace("539", "538"), text.replace("2600", "1800", 1),
                    text.replace(done, "", 1), text + "\n" + done):
            with self.assertRaises(ValueError):
                measurements("game-room-actor", bad)

    def test_long_session_keeps_the_automatic_return_separate(self):
        events = ["Actor 4 day 1 contacts 2 hour 11 minute 37"]
        for i in range(1, 32):
            serial = i + int(i >= 30)
            if i == 30:
                events.append("Automatic return 30 before input 30")
            if i <= 30:
                scene = 3 if 20 <= i < 30 else 0
                command = 409 if i == 23 else 345
                events.append(f"Play minute {697+i} scene {scene} activity {2*i} command {command} request {serial}")
            pc = "8d2d" if i == 31 else "66058"
            events += [f"Selection {serial} site 67dca topic {pc} row -1",
                       f"Contact {serial} topic {pc} last 960a messages 3 answers 1 editors 1 completed 1 frame {175*i}",
                       f"After contact {serial} activity {2*i+1} command 341"]
        events += ["After save day 1 contacts 32 diary 2 expected 2 resets 3",
                   "Verified actor 4 after 30 contacts, one cancelled lesson and a cold reload"]
        name, log = "game-kaeru-long-session", "\n".join(events)
        actual = measurements(name, log)
        self.assertEqual((actual["consecutive_contacts"], actual["automatic_returns"], actual["away_contacts"],
                          actual["messages"], actual["cold_resumes"]), (30, 1, 10, 90, 1))
        for old, new in (("Automatic return 30", "Automatic return 31"), ("command 409", "command 538"),
                         ("minute 718 scene 3", "minute 718 scene 0"),
                         ("request 31", "request 30"), ("minute 720", "minute 719"),
                         ("activity 47", "activity 46"), ("completed 1", "completed 0"),
                         ("Selection 23 site 67dca topic 66058", "Selection 23 site 67dca topic 8d2d"),
                         ("contacts 32", "contacts 33"), (events[-1], ""), ("resets 3", "resets 2"),
                         (events[1], ""), (events[2], events[2] + "\n" + events[2])):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new, 1))

    def test_activity_bound_requires_a_producer_in_the_same_scene(self):
        from test_room_activity_paths import classify, effects

        stop = (0x8000,)
        blocks = {
            1: (0x8030, 0, 3, *stop),
            2: (0x8001, 3, *stop),
            3: (0x8030, 5, 28, 0x8001, 2, *stop),
            4: (0x8030, 5, 17, *stop),
        }
        _, writes = effects(blocks)
        # 1 needs its own posture, 4 needs an external producer. Command 2
        # can supply 28 through the cycle, but only in the scene that includes it.
        rows = [(0, 1, 0, 8), (0, 4, 17, 2), (0, 1, 28, 2), (0, 2, 0, 2), (1, 1, 28, 2)]
        self.assertEqual(classify(rows, writes), "RVRRV")
        self.assertEqual(classify(rows[:2] + rows[3:], writes), "PVRV")
        for broken in ((0x8001, 5, *stop), (0x8030, 5), (0x8030, 0, 16, *stop),
                       (0x8030, 1, 4), (0x8070, *stop)):
            with self.subTest(script=broken), self.assertRaises(ValueError):
                effects({1: broken})

    def test_activity_filter_counts_preserve_duplicate_candidates(self):
        from test_room_activity_paths import filter_summary

        rows = [(0, 7, 0, 2, 1, 1, 1), (0, 7, 0, 2, 1, 1, 1), (0, 6, 3, 2, 3, 1, 1)]
        self.assertEqual(next(filter_summary(rows)), (0, 3, 1728, 3, 4, 2, 3))
        with self.assertRaises(ValueError):
            next(filter_summary([(0, 7, 0, 2, 64, 1, 1)]))

    def test_activity_mood_times_preserve_last_bit_and_sparse_masks(self):
        from native_verification import pack_activity_moods, read_activity_moods
        from record_native_run import activity_mood_lines

        rows = [(0, 331, 0), (12, 340, 842), (7, 443, -1)]
        trace = ["T", "TTTWDW", "DDD"]
        log = ["Activity moods 1 340 L 3.7970.W2500D2500W2500", "Activity moods 2 443 S 5.615.D20D20D20",
               "Activity moods 0 331 L 0.1.T0 3.180.T22 5.120.T6"]
        results = activity_mood_lines(rows, trace, log)
        self.assertEqual(results, [[[0, 1, 0], [3, 180, 22], [5, 120, 6]], [[3, 7970, 2500]], [[5, 615, 20]]])
        fields = pack_activity_moods(results)
        self.assertEqual(read_activity_moods(3, fields)[0], results)
        for key in fields:
            bad = fields.copy()
            del bad[key]
            with self.assertRaises(ValueError):
                read_activity_moods(3, bad)
        for changes in (dict(mood_mask_1=0), dict(mood_time_2=True), dict(mood_time_2=1 << 25),
                        dict(mood_mask_0=1 << 20)):
            with self.assertRaises(ValueError):
                read_activity_moods(3, dict(fields, **changes))
        for token, altered in (("3.7970", "3.7971"), ("3.7970", "6.200"), ("340 L", "340 S"),
                               ("W2500", "T10"), ("D2500", "D2501"), ("D2500", "D2000"),
                               ("3.7970", "3.0"), ("3.7970", "3.0797"), ("1 340", "0 340")):
            with self.subTest(altered=altered), self.assertRaises(ValueError):
                pack_activity_moods(activity_mood_lines(rows, trace, [log[0].replace(token, altered), *log[1:]]))
        for trial in (log[1:], log + log[:1], [log[2]+" 5.101.T6", *log[:2]]):
            with self.assertRaises(ValueError):
                pack_activity_moods(activity_mood_lines(rows, trace, trial))

    def test_greeting_frame_pairs(self):
        from native_verification import pack_greetings
        from record_native_run import greeting_lines

        lines, frame = [], {}
        for scene in (13, 17):
            for mode in ("wide", "follow"):
                lines.append(f"Walk greeting {scene} {mode} 6320 38 6358 0 170 275 40 113")
                frame[f"frame_{scene}_{mode}_left"] = 310
                frame[f"frame_{scene}_{mode}_pixels"] = 1900
        packed = pack_greetings(frame, greeting_lines(["other entry", *lines]))
        self.assertEqual(len(packed), 32)
        self.assertEqual(packed["greeting_17_follow_right"], 275)
        valid = lines[-1].replace("6320 38", "0 0")
        self.assertEqual(pack_greetings(frame, greeting_lines([*lines[:-1], valid]))
                         ["greeting_17_follow_old_pixels"], 0)
        for bad in (lines[1:], lines + lines[:1], lines[::-1], lines[:2]*2):
            with self.assertRaises(ValueError):
                pack_greetings(frame, greeting_lines(bad))
        for before, after in (("6358 0", "6358 1"), ("6358", "0"), ("6320", "8"),
                              ("6320", "200000"), ("38", "1901"), ("275", "310"),
                              ("170", "0"), ("113", "271"), ("40", "100"),
                              ("17", "12"), ("follow", "missing"), ("38", "bad")):
            with self.assertRaises(ValueError):
                pack_greetings(frame, greeting_lines(lines[:-1] + [lines[-1].replace(before, after)]))
        with self.assertRaises(ValueError):
            pack_greetings({}, greeting_lines(lines))

    def test_dialogue_views(self):
        from native_verification import pack_dialogue
        from record_native_run import dialogue_lines

        motion = [{"walks": 3} for _ in range(20)]
        rows = [f"Walk dialogue {scene} 3 2 110 1 4 3 1" for scene in range(20)]
        samples = dialogue_lines(["Walk speech 3 follow", *rows])
        fields = pack_dialogue(motion, samples)
        self.assertEqual(len(fields), 20 * 7)
        self.assertEqual(fields["dialogue_8_hidden"], 110)
        self.assertEqual(fields["dialogue_19_edges"], 4)
        for bad in (samples[1:], samples + samples[:1], samples[::-1]):
            with self.assertRaises(ValueError):
                pack_dialogue(motion, bad)
        for i, value in enumerate((False, 4, 4, 1, 4, 1501, 4, -1)):
            row = list(samples[0])
            row[i] = value
            with self.subTest(field=i), self.assertRaises(ValueError):
                pack_dialogue(motion, [tuple(row), *samples[1:]])

    def test_speakers_in_motion(self):
        from native_verification import pack_walk_speech
        from record_native_run import speech_lines

        motion = [{"walks": 2} for _ in range(20)]
        rows = [f"Walk speech {scene} {lens} 2 62 3 19 14 2 1"
                for scene in range(20) for lens in ("wide", "follow")]
        pairs = speech_lines(["Walk replay 1 wide", *rows])
        fields = pack_walk_speech(motion, pairs)
        self.assertEqual(len(fields), 20 * 2 * 7)
        self.assertEqual(fields["speech_8_follow_hidden"], 19)
        self.assertEqual(fields["speech_18_wide_switches"], 2)
        for bad in (pairs[1:], pairs + pairs[:1], pairs[::-1]):
            with self.assertRaises(ValueError):
                pack_walk_speech(motion, bad)
        for i, value in enumerate((True, "left", 3, 61, 15, 2, 63, 61, 15)):
            row = list(pairs[0])
            row[i] = value
            with self.subTest(field=i), self.assertRaises(ValueError):
                pack_walk_speech(motion, [tuple(row), *pairs[1:]])

    def test_side_replay_positions(self):
        from native_verification import pack_side_replays
        from record_native_run import replay_lines

        found = {f"side_{i}_{mode}_clipped": 0 for i in range(20) for mode in ("wide", "follow")}
        self.assertEqual(pack_side_replays(found, []), {"side_replay_count": 0})
        found["side_3_wide_clipped"] = 1
        found["side_7_follow_clipped"] = 4
        pairs = replay_lines(["Walk replay 3 wide 116 482 5100 276 481 15 5121 272 477 0",
                              "Walk replay 7 follow 32 299 5043 -12 108 31 5051 2 122 0"])
        result = pack_side_replays(found, pairs)
        self.assertEqual(result["side_replay_7_follow_old_first"], 132)
        self.assertEqual(result["side_replay_3_wide_old_first"], 420)
        self.assertEqual(result["side_replay_3_wide_last"], 477)
        for incomplete in (pairs[:1], pairs + pairs, pairs[::-1]):
            with self.assertRaises(ValueError):
                pack_side_replays(found, incomplete)
        for i, value in ((0, 3), (1, "wide"), (2, 0), (3, -1), (4, True), (5, -144),
                         (5, 0), (6, 335), (7, 0), (7, 5044), (8, 1000), (9, 0), (10, 479), (11, 1)):
            changed = list(pairs[1])
            changed[i] = value
            with self.subTest(field=i, value=value), self.assertRaises(ValueError):
                pack_side_replays(found, pairs[:1] + [tuple(changed)])

    def test_walking_side_limits(self):
        from native_verification import pack_walk_sides
        from record_native_run import side_lines

        motion = [{"frames": 34, "steps": 443} for _ in range(20)]
        lines = [f"Walk sides {i} {lens} 22 3 19 2 477 5 17"
                 for i in range(20) for lens in ("wide", "follow")]
        pairs = side_lines(lines)
        result = pack_walk_sides(motion, pairs)
        self.assertEqual(len(result), 280)
        self.assertEqual(result["side_19_follow_clipped"], 3)
        self.assertEqual(result["side_0_wide_lost"], 19)
        for incomplete in (pairs[:-1], pairs + pairs[-1:], pairs[::-1]):
            with self.assertRaises(ValueError):
                pack_walk_sides(motion, incomplete)
        for i, value in ((0, 0), (1, "other"), (2, 16), (2, 444), (3, 6), (3, 0),
                         (4, 2), (5, 0), (5, 477), (6, 479), (7, 23), (8, -1), (8, True)):
            changed = list(pairs[-1])
            changed[i] = value
            with self.subTest(field=i, value=value), self.assertRaises(ValueError):
                pack_walk_sides(motion, pairs[:-1]+[tuple(changed)])

    def test_walking_height_limits(self):
        from native_verification import pack_pose_checks
        from record_native_run import pose_lines

        samples = [(i, 40, 1000) for i in range(20)]
        lines = []
        for i in range(20):
            for mode in ("wide", "follow"):
                lines.append(f"Near pose {i} {mode} 542 825 -1200 15 275 1200 25 6 268 1300 0")
            lines.append(f"Walk sequence {i} 30 520 80 0 0 10 5 1 43")
        stats = pack_pose_checks(samples, *pose_lines(["other", *lines]))
        self.assertEqual(len(stats), 620)
        self.assertEqual(stats["pose_4_wide_depth"], 3200)
        self.assertEqual(stats["pose_4_follow_outside"], 25)
        self.assertEqual(stats["sequence_0_peak_tenths"], 43)
        for index, value in ((0, "19"), (1, "50"), (2, "2500"), (3, "79"), (4, "521"), (8, "511"), (9, "0")):
            trial = lines.copy()
            words = trial[2].split()
            words[2 + index] = value
            trial[2] = " ".join(words)
            with self.assertRaises(ValueError):
                pack_pose_checks(samples, *pose_lines(trial))
        for index, value in ((0, "19"), (1, "wide"), (2, "543"), (3, "1000"), (4, "-1201"),
                             (5, "-137"), (6, "408"), (7, "0"), (8, "0"), (9, "-1"),
                             (10, "272"), (11, "0"), (12, "1")):
            words = lines[1].split()
            words[2 + index] = value
            with self.assertRaises(ValueError):
                pack_pose_checks(samples, *pose_lines([lines[0], " ".join(words), *lines[2:]]))
        with self.assertRaises(ValueError):
            pack_pose_checks(samples, *pose_lines(lines[1:]))
        with self.assertRaises(ValueError):
            pack_pose_checks(samples, *pose_lines(lines + lines[-1:]))

    def test_activity_framing_bounds(self):
        from native_verification import pack_activity_framing
        from record_native_run import activity_framing_lines

        samples = [(i, 1, 200, -1800, 4200, 0, 20, 0, 12) for i in range(20)]
        moves = [f"Activity framing {i} 3 12 1" for i in range(20)]
        frames = [f"Walk extent {s} {cmd} {mode} 1900 296 470 20 240"
                  for s, cmd in ((13, 839), (17, 956)) for mode in ("wide", "follow")]
        lines = moves + frames
        parsed = activity_framing_lines(["other entry", *lines])
        fields = pack_activity_framing(samples, *parsed)
        self.assertEqual(len(fields), 20 * 3 + 4 * 5)
        self.assertEqual(fields["frame_19_past_edge"], 1)
        self.assertEqual(fields["frame_13_follow_right"], 470)
        for change in ("0 201 12 1", "0 1 11 12", "0 0 -1 0", "0 1 12 -1", "0 1 201 0", "1 3 12 1"):
            with self.assertRaises(ValueError):
                pack_activity_framing(samples, *activity_framing_lines(["Activity framing " + change, *lines[1:]]))
        for bad in (lines[1:], lines[:-1], lines + [lines[-1]], moves + frames[::-1], moves * 2 + frames,
                    [*moves, frames[0].replace("839", "956"), *frames[1:]]):
            with self.assertRaises(ValueError):
                pack_activity_framing(samples, *activity_framing_lines(bad))
        for change in ("follow 1900 296 479 20 240", "follow 1900 144 470 20 240",
                       "follow 1900 296 470 0 240", "follow 1900 296 470 20 271",
                       "follow 1000 296 470 20 240", "follow 1900 300 301 20 240",
                       "wide 1900 296 470 20 240", "follow 1900 296 470 20 240 0"):
            with self.assertRaises(ValueError):
                pack_activity_framing(samples, *activity_framing_lines([*lines[:-1], "Walk extent 17 956 " + change]))
        parsed[0][1] = (1, 3, 12, True)
        with self.assertRaises(ValueError):
            pack_activity_framing(samples, *parsed)

    def test_activity_camera_sizes_and_edges(self):
        from native_verification import activity_camera_summary, pack_activity_cameras, unpack_activity_cameras
        from record_native_run import activity_camera_lines

        samples = [(0, 1, 200, -1700, 800, 41, 0, 26, 0)] + [
            (i, 1, 100, -2000, 3008, 0, 43, 0, 32) for i in range(1, 20)]
        lines = ["Activity camera " + " ".join(map(str, row)) for row in samples]
        self.assertEqual(activity_camera_lines(lines), samples)
        fields = pack_activity_cameras(samples)
        self.assertEqual(unpack_activity_cameras(fields), samples)
        self.assertEqual(fields["camera_scene_0_left"], 1700)
        entries = [(i, 343, 0) for i in range(20)]
        trials = [[(0, 170, 6)]] + [[(1, 70, 18)] for _ in range(19)]
        self.assertEqual(activity_camera_summary(entries, trials, samples),
                         dict(camera_updates=2100, wide_limit_updates=858, follow_limit_updates=634))
        with self.assertRaises(ValueError):
            activity_camera_summary(entries, trials[::-1], samples)
        for key in fields:
            bad = fields.copy()
            del bad[key]
            with self.assertRaises(ValueError):
                unpack_activity_cameras(bad)
        for k, n in [(0, 1), (1, 0), (2, 30), (3, -1200), (4, 951), (5, 25), (6, 201), (7, -1), (8, 1)]:
            row = list(samples[0])
            row[k] = n
            with self.assertRaises(ValueError):
                pack_activity_cameras([row, *samples[1:]])
        for bad in (lines[:-1], lines * 2, lines[::-1], [lines[0] + " 0", *lines[1:]],
                    [lines[0].replace("-1700", "1700"), *lines[1:]]):
            with self.assertRaises(ValueError):
                pack_activity_cameras(activity_camera_lines(bad))

    def test_activity_camera_counts_include_pause_and_all_moods(self):
        from test_room_activity_paths import check_camera_totals, check_mood_paths

        inputs = [(0, 331, 1, 2, 1, 9, 1), (7, 443, 62, 1, 1, 1, 1), (0, 409, 0, 1, 2, 4, 1)]
        runs = [b"Activity moods 1 443 S 0.110.W60D88T6", b"Activity moods 2 409 L 2.101.T0",
                b"Activity moods 0 331 L 0.250.T8 3.272.T6"]
        totals = check_mood_paths(inputs, runs)
        self.assertEqual(totals, {0: (3, 713), 7: (1, 140)})
        home = b"Activity camera 0 3 713 -1700 800 36 0 16 0"
        away = b"Activity camera 7 1 140 -2500 3100 0 9 0 1"
        check_camera_totals(totals, [home, *runs, away])
        for bad in ([home], [away, home], [home, away, home], [home, away[:-2]],
                    [home.replace(b"713", b"623"), away], [home, away.replace(b"1 140", b"2 140")]):
            with self.assertRaises(ValueError):
                check_camera_totals(totals, bad)

    def test_activity_moods_need_all_commands_times_and_backgrounds(self):
        from test_room_activity_paths import check_mood_paths

        rows = [(0, 331, 1, 2, 1, 9, 1), (7, 443, 62, 1, 1, 1, 1)]
        home = b"Activity moods 0 331 L 0.250.T8 3.272.T6"
        away = b"Activity moods 1 443 S 0.110.W60D88T6"
        check_mood_paths(rows, [home, away])
        for before, after in ((b"443", b"442"), (b"S ", b"L "), (b"W60", b"W0"),
                              (b"D88", b""), (b"T6", b"T257"), (b"W60", b"W60X")):
            with self.assertRaises(ValueError):
                check_mood_paths(rows, [home, away.replace(before, after)])
        for first in (home.rsplit(b" ", 1)[0], home.replace(b"3.", b"0."),
                      home.replace(b"250.", b"0."), home.replace(b"0.250", b"1.250")):
            with self.assertRaises(ValueError):
                check_mood_paths(rows, [first, away])
        for incomplete in ([home], [home, home], [away, away, home]):
            with self.assertRaises(ValueError):
                check_mood_paths(rows, incomplete)

    def test_missing_previous_activity_checks_every_command(self):
        from test_room_activity_paths import check_absent_producer

        check_absent_producer({1: [0x8030, 5, 61], 2: [0x8030, 7, 62]}, 62)
        for prefix in ([], [0x8000], [0x8001, 2]):
            with self.assertRaises(ValueError):
                check_absent_producer({1: [0x8000], 2: [*prefix, 0x8030, 5, 62]}, 62)

    def test_activity_grid_keeps_the_last_slot_and_setup(self):
        from native_verification import ACTIVITY_RADIX, ACTIVITY_SETUP, activity_tables, pack_activities, unpack_activity

        for setup in ACTIVITY_SETUP:
            entries = [(0, 1, 0), (19, 1024, -1), (12, 791, setup), (19, 1024, setup)]
            result = pack_activities(entries, [])
            self.assertLess(result["activity_cells_0"], 2**53)
            self.assertEqual([unpack_activity(result[f"activity_cells_{i//3}"] //
                                              ACTIVITY_RADIX**(i%3) % ACTIVITY_RADIX)
                              for i in range(len(entries))], entries)
        for invalid in [(0, 0, 0), (20, 1, 0), (0, 1, 62)]:
            with self.assertRaises(ValueError):
                pack_activities([invalid], [])
        with self.assertRaises(ValueError):
            activity_tables({"game-toro-scene-jobs": {"state": "passed", "observations": result}})

    def test_conversation_paths_cross_block_and_model_boundaries(self):
        from native_verification import pack_approaches, read_approaches

        rows = [(0, 1, 0), (12, 791, 0)] * 8 + [(13, 844, 842)]
        paths = ["D", "DWT"] * 8 + ["TTTWWW"]
        fields = pack_approaches(paths)
        self.assertEqual(len(fields), 2)
        self.assertLess(max(fields.values()), 2**53)
        self.assertEqual(read_approaches(rows, fields), paths)
        for last in (3**6, -1, True):
            with self.assertRaises(ValueError):
                read_approaches(rows, dict(fields, approach_cells_1=last))
        with self.assertRaises(ValueError):
            pack_approaches(["W?T"])

    def test_activity_rows_keep_controlled_states_separate(self):
        events = []
        rows = (92, 74, 80, 67, 68, 78, 69, 64, 84, 85, 66, 93, 69, 81, 89, 67, 81, 76, 73, 67)
        counts = (83, 58, 59, 60, 59, 63, 60, 55, 62, 68, 59, 67, 64, 67, 55, 58, 61, 59, 59, 64)
        turns = (60, 159, 126, 114, 111, 102, 135, 120, 105, 48, 141, 210, 177, 120, 168, 132, 114, 147, 153, 129)
        for scene, (n, count) in enumerate(zip(rows, counts, strict=True)):
            seated = int(scene != 0)
            direct = {7: 4, 13: 1, 14: 14}.get(scene, 0)
            events.append(f"Activities actor 0 scene {scene} rows {n} commands {count} "
                          f"linked {n-seated-direct} seated {seated} isolated {direct}")
            detours = {1: 9, 2: 9, 3: 30, 7: 18, 9: 63, 13: 45, 18: 9}.get(scene, 0)
            straight = n * (3 if scene else 1) - turns[scene] - detours
            events.append(f"Approach actor 0 scene {scene} rows {n} inside {turns[scene]} "
                          f"direct {straight} detour {detours}")
        events.append("Activity table actor 0 selected 1523 started 1523 ready 1523 replayed 1523 pairs 1240 distinct 680")
        events.append("Activity proof actor 0 scripts 1294 packed 842 rows 1523 linked 1485 posture 19 prior 19 "
                      "classes bb49f7ea4379cf98f2f3b148088a7be2f0cccdefc302455f6cb55b558b78ed32")
        name, log = "game-toro-scene-jobs", "\n".join(events)
        from record_native_run import activity_measurements
        with self.assertRaises(ValueError):
            measurements(name, log)  # No per-row evidence in this summary.
        parsed = activity_measurements(name, log)
        self.assertEqual((parsed["linked_rows"], parsed["seated_setups"], parsed["isolated_commands_by_row"]),
                         (1485, 19, 19))
        self.assertEqual((parsed["in_range_turns"], parsed["direct_paths"], parsed["detours"]), (2571, 1631, 183))
        self.assertEqual((parsed["original_commands"], parsed["matched_commands"], parsed["classified_rows"]),
                         (1294, 842, 1523))
        for old, new in ((events[-1], ""), ("packed 842", "packed 679"), ("packed 842", "packed 1295"),
                         ("packed 842", "packed 0842"), ("prior 19", "prior 20"),
                         ("classes bb49", "classes 0b49"), (events[-1], events[-1] + "\n" + events[-1]),
                         ("ready 1523", "ready 1522"), ("scene 9 ", "scene 8 "), ("seated 1", "seated 0"),
                         ("inside 60 direct 32", "inside 61 direct 31"), ("detour 30", "detour 29"),
                         ("inside 114 direct 57 detour 30", "inside 114 direct 58 detour 29"),
                         (events[3], ""), (events[3], events[1]),
                         ("actor 0", "actor 1"), ("replayed 1523", "replayed 0"), ("commands 83", "commands 82"),
                         ("linked 59 seated 1 isolated 4", "linked 63 seated 1 isolated 0"),
                         (events[0], ""), (events[1], events[1] + "\n" + events[1])):
            with self.subTest(field=old), self.assertRaises(ValueError):
                activity_measurements(name, log.replace(old, new, 1))

    def test_card_story_reports_need_each_recipient_and_both_delays(self):
        from native_code_inventory import ACTORS
        from native_verification import card_story_results, route_tests
        tests = {}
        self.assertEqual(card_story_results(tests, current=False), {})
        for index, actor in enumerate(ACTORS):
            _, name, _, programs, script = next(row for row in route_tests(actor.lower()) if row[2] == 42)
            tests[name] = dict(programs=programs, scripts=[script], state="passed",
                               observations=dict(card_story_actor=index, card_story_new=15, card_story_repeat=15,
                                                 card_story_question=602, card_story_award=610, card_story_returns=10))
        self.assertEqual(list(card_story_results(tests)), list(ACTORS))
        for name, result in tests.items():
            for field, value in result["observations"].items():
                with self.subTest(case=name, field=field), self.assertRaises(ValueError):
                    card_story_results({**tests, name: {**result, "observations": {
                        **result["observations"], field: value ^ 1}}}, current=False)
            with self.assertRaises(ValueError):
                card_story_results({**tests, name: {**result, "scripts": []}})

    def test_local_meetings_bind_venues_actor_returns_and_saved_count(self):
        lines = ["Exchange 0 action 9 venue -1 missing 0"]
        lines += [f"Exchange 0 action 8 venue -1 missing {n}" for n in (3, 2, 1)]
        for action in (7, 8, 9):
            lines += [f"Exchange 0 action {action} venue {n} missing 0" for n in (4, 0, 1, 2, 3)]
        lines.append("Actor 0 first card interview row 601 answer 1 relation 132 address 1 keyboard none asks 4 returns 1")
        lines.append("Actor 0 card handoffs across visits 8 seats 4,4 messages 16")
        lines.append("Actor 0 repeat card row 602 visits 2,10,11,20 numbered 6 short 2 choices 4,4 returns 8")
        for row in (603, 602):
            for answer in range(1, 5):
                lines.append(f"Story interview actor 0 row {row} reply {answer} stored 0 return 1")
        for row in (602, 610):
            lines.append(f"Story interview actor 0 row {row} reply 0 stored 1 return 1")
        prior = 0
        for slot, (n, flags, count, gift) in enumerate(((10, 4096, 31, 106), (30, 12288, 15, 49),
                                                      (50, 28672, 5, 116), (99, 61440, 4, 120)), 1):
            lines.append(f"Actor 0 notebook friends {n-1} outcome below flags {prior} candidates 0 gift -1 slot -1 asks 4")
            if n == 10:
                for kind in ("empty", "full"):
                    lines.append(f"Actor 0 notebook friends 10 outcome {kind} flags 0 candidates 0 gift -1 slot -1 asks 4")
            lines.append(f"Actor 0 notebook friends {n} outcome awarded flags {flags} candidates {count} "
                         f"gift {gift} slot {slot} asks 5")
            lines.append(f"Actor 0 notebook friends {n} outcome claimed flags {flags} candidates 0 gift -1 slot -1 asks 4")
            prior = flags
        lines += ["Actor 0 notebook awards 4 returns 14 flags 61440 items 5",
                  "Actor 0 away notebook friends 10 scene 12 descriptor 119 restores 1 receipt 1 flags 4096 "
                  "gift 106 slot 1 asks 5 returns 1",
                  "Exchange 0 action 7 venue -1 missing 0",
                  "Actor 0 local meetings refused 5 cancelled 3 tickets withdrawn 12 lines 76 commands 75",
                  "Room meeting 0 action 7 venue 5 lines 4 ASC 371",
                  "Room meeting 0 action 8 venue 0 lines 3 ASC 436",
                  "Room meeting 0 action 9 venue 5 lines 4 ASC 344",
                  "Room meetings actor 0 panels 3 eligible 2 saved contacts 2",
                  "Verified actor 0 friends menus with six saved files"]
        original = lines
        lines = []
        for line in original:
            lines.append(line)
            if line.startswith("Exchange "):
                choice = int(line.split()[5])
                commands = "21,22,49,68" if choice in range(4) else "21,22" if choice == 4 else "21"
                action = line.split()[3]
                lines.append(f"Exchange dispatch actor 0 action {action} venue {choice} services {commands}")
        name, log = "game-toro-friends-menu", "\n".join(lines)
        for before, after in (("services 21,22,49,68", "services 21,22,49"),
                              ("venue 4 services 21,22", "venue 4 services 21,22,49,68")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        result = measurements(name, log)
        self.assertEqual((result["script_cases"], result["room_messages"], result["saved_contacts"]), (20, 11, 2))
        self.assertEqual(result["card_interviews"], 1)
        self.assertEqual([result["card_story_" + field] for field in
                          ("actor", "new", "repeat", "question", "award", "returns")], [0, 15, 15, 602, 610, 10])
        for before, after in (("actor 0 row 603", "actor 1 row 603"), ("row 603 reply 1", "row 603 reply 2"),
                              ("row 602 reply 0", "row 610 reply 0"), ("stored 1", "stored 0"),
                              ("stored 0 return 1", "stored 0 return 0"), ("Story interview", "Other")):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertEqual((result["repeat_handoffs"], result["repeat_seats"], result["repeat_messages"]),
                         (8, 2, 16))
        self.assertEqual((result["notebook_awards"], result["notebook_returns"]), (4, 14))
        for old, new in (("relation 132", "relation 66"), ("asks 4", "asks 3"), ("returns 1", "returns 2"),
                         ("flags 61440", "flags 28672"), ("candidates 31", "candidates 30"),
                         ("visits 2,10,11,20", "visits 2,10,11,21"), ("short 2", "short 0"),
                         ("seats 4,4", "seats 4,3"), ("across visits 8", "across visits 7"),
                         ("4,4 messages 16", "4,4 messages 15"),
                         ("restores 1", "restores 0"), ("receipt 1", "receipt 0"), ("scene 12", "scene 19"),
                         ("gift 116", "gift 115"), ("outcome claimed", "outcome awarded"),
                         ("saved contacts 2", "saved contacts 0"), ("3 ASC 436", "3 ASC 0"),
                         ("action 7 venue 1", "action 7 venue 2"), ("7 venue 5", "7 venue 3"),
                         ("withdrawn 12", "withdrawn 0"), ("missing 3", "missing 2"),
                         (lines[1], ""), ("Exchange 0", "Exchange 1"), (lines[-1], ""),
                         (lines[8], lines[8] + "\n" + lines[8])):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new, 1))

    def test_destination_signs_require_text_changes_and_all_layouts(self):
        name = "game-destination-signs"
        layouts = ((6,0), (8,4), (3,0), (4,8), (4,0), (8,0), (7,0), (5,0), (5,7), (7,0),
                   (3,0), (3,0), (5,0), (6,0), (4,0), (8,0), (6,0), (5,0), (3,0))
        rows = [f"Travel signs resource={33+3*i+j} boards={n} letters={k} visible=30 changed=31"
                for i, (n, k) in enumerate(layouts) for j in range(3)]
        log = "\n".join(rows)
        report = measurements(name, log)
        self.assertEqual((report["boards"], report["letter_attachments"], report["views"]), (300, 57, 171))
        for before, after in (("resource=88", "resource=89"), ("boards=7", "boards=6"),
                              ("letters=8", "letters=7"), ("visible=30", "visible=0"),
                              ("changed=31", "changed=0"), ("changed=31", "changed=391681"),
                              (rows[0], ""), (rows[-1], rows[-1]+"\n"+rows[-1])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))

    def test_travel_shadows_require_a_visible_change_for_every_pose(self):
        name = "game-destination-shadows"
        rows = [f"Travel shadow resource={i} actor={actor} edges=51 marked=34 shaded=20"
                for variant in range(3) for i in range(33+variant, 90, 3) for actor in range(5)]
        late = [f"Late overlay resource={resource} actor={actor} batches=4 visible=1"
                for resource in range(63, 66) for actor in range(5)]
        log = "\n".join(rows + late)
        result = measurements(name, log)
        self.assertEqual((result["poses"], result["marked"], result["shaded"]), (285, 9690, 5700))
        self.assertEqual((result["late_passes"], result["late_batches"]), (15, 60))
        for before, after in ((late[0], late[1]), (late[0], ""), (late[-1], late[-1]+"\n"+late[-1]),
                              ("batches=4", "batches=3"), ("visible=1", "visible=0"),
                              ("actor=4", "actor=3"), ("resource=67", "resource=66"),
                              ("edges=51", "edges=0"), ("marked=34", "marked=130560"),
                              ("shaded=20", "shaded=0"), ("shaded=20", "shaded=35"),
                              (rows[0], ""), (rows[-1], rows[-1]+"\n"+rows[-1])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))

    def test_destination_object_pairs_and_activity_ticks(self):
        name = "game-destination-objects"
        rows = []
        for scene in (3, 5, 7, 14, 18):
            count = 4 if scene in (3, 5) else 2
            for member in range(3*scene+30, 3*scene+33):
                rows.extend(f"Object track {member} {i} 3" for i in range(count))
                rows.append(f"Object scene={scene} resource={member} commands={count} "
                            f"visible={count} pixels={3*count}")
        for actor in range(5):
            def event(scene, previous, position, current, ticks):
                rows.append(f"Object actor={actor} scene={scene} previous={previous} "
                            f"field58={position} activity={current} at={ticks}")
            for scene, entry, seat in ((3, 534, 28), (5, 598, 40), (7, 655, 59)):
                for side in range(1 if scene == 7 else 2):
                    event(scene, entry+side, seat+side, entry+side+(1 if scene == 7 else 2),
                          f"45/{2*side+1} at=167/{2*side}")
            if actor == 1:
                for side in range(2):
                    event(14, 873, 118, 302+side, f"53/{side}")
            if actor in (0, 4):
                event(18, 987, 140, 988, "83/0 at=466/1")
        log = "\n".join(rows)
        result = measurements(name, log)
        self.assertEqual((result["paired_pixel_differences"], result["object_events"]), (126, 56))
        for before, after in (("39 0 3", "39 0 0"), ("39 1 3", "39 0 3"),
                              ("39 2 3", "39 2 4"), ("39 3 3", "40 3 3"),
                              ("pixels=12", "pixels=11"), ("previous=535", "previous=534"),
                              ("field58=118", "field58=0"), ("53/1", "53/0"), ("466/1", "465/1"),
                              (rows[0], ""), (rows[-1], rows[-1]+"\n"+rows[-1])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))

    def test_name_keyboard_requires_each_source_group_and_both_fields(self):
        from native_verification import check_name_keys
        name = "game-reading-editor"
        rows = []
        for field in ("player", "toro"):
            for i, size in enumerate((25, 20, 20, 30, 10, 30, 10, 12, 10, 2, 8)):
                width = {7: 3, 9: 2, 10: 4}.get(i, 5)
                blanks = {0: 4, 3: 8}.get(i, 0)
                rows.append(f"Name keys {field} group {i} columns {width} rows {size//width} "
                            f"accepted {size-blanks} blanks {blanks}")
            rows.append(f"Name keys {field} disabled_group 11")
        log = "\n".join(rows)
        counts = measurements(name, log)
        for field in ("player", "toro"):
            self.assertEqual(sum(counts[f"name_{field}_{i}_accepted"] for i in range(11)), 165)
            self.assertEqual(sum(counts[f"name_{field}_{i}_blanks"] for i in range(11)), 12)
        for old, new in ((rows[0], ""), (rows[1], rows[2]), (rows[9], rows[21]),
                         (rows[-1], ""), ("disabled_group 11", "disabled_group 10"), ("columns 3", "columns 4"),
                         ("accepted 21 blanks 4", "accepted 22 blanks 3"), (log, log+"\n"+rows[-1])):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new, 1))
        record = dict(state="passed", programs=["reading-editor-tests.exe"], scripts=["test_room_text.py"],
                      observations=counts)
        check_name_keys({name: record})
        check_name_keys({name: dict(record, observations={})}, current=False)
        for change in (dict(observations={}), dict(observations=dict(counts, name_toro_9_accepted=0)),
                       dict(programs=["another.exe"]), dict(scripts=[])):
            with self.subTest(change=change), self.assertRaises(ValueError):
                check_name_keys({name: dict(record, **change)})

    def test_keyboard_history_compares_each_list_and_digest(self):
        rows = [
            "Key singles lists=170 candidates=171 sha256=aa422951b7111b994c07ccdd35855fbeafdbf49ccf1b2a9aacd62797dd4fddbf",
            "Key pairs lists=28900 candidates=29239 sha256=483b75441ebeb808a0303c0fe5825df36271e661930b4852869ee36cc9e21d53",
            "Key repeats lists=1020 candidates=1026 sha256=fb940b57380698c55dc87de0b37bebcfe6e5d91488fc5153352a17b1071b355a",
            "Key samples lists=7 candidates=9 sha256=b153d20635b6682df76100c06309d68e7718a613599193c788d5d9809afa5c0f",
            "Key patterns lists=9840 candidates=21948 sha256=0d5aa5fed4d8c03455c977e57273cee36beb324192969f9d6b560709a3d129f8",
        ]
        name, log = "game-word-keyboard-spans", "\n".join(rows)
        metrics = measurements(name, log)
        self.assertEqual((metrics["queries"], metrics["candidates"]), (39937, 52393))
        for bad in (rows[1:], rows[:-1], [*rows, rows[-1]], reversed(rows)):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))
        for src in ("170", "28900", "21948", "sha256=fb94", "samples", "patterns"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(src, "0", 1))

    def test_mixed_input_checks_both_orders(self):
        before = "Other then kana lists=13608 candidates=19572 sha256=7f2b8b56a28aa49f91df08b30274129c515084eb60157aa13cb56e88c5054d42"
        after = "Kana then other lists=13527 candidates=20482 sha256=db3e5b79c9e7834938d9c22528052707c2f183a6539f8695c00737f14fa860f4"
        name, log = "game-word-mixed-input", before + "\n" + after
        self.assertEqual(measurements(name, log), {"queries": 27135, "candidates": 40054})
        for bad in (before, after, after+"\n"+before, before+"\n"+log, log[:-1], log.replace("19572", "19571")):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_phonetic_input_requires_all_three_corpora(self):
        rows = [
            "Kana singles lists=81 candidates=2548 sha256=369167288a406c10aac093a57f21a0a5aaea2d900be8699331a2ee0beee70ec3",
            "Kana pairs lists=6561 candidates=31816 sha256=522def3c9a78c844ab34bb83a1598274f341cce5a55d9d0ac2a3b05105f7a20a",
            "Kana prolonged lists=81 candidates=276 sha256=8b4e34989c94cd19e43febdaa3907d38b577ed1283c0e95850afe02cdd7f099c",
        ]
        name, log = "game-word-phonetic-input", "\n".join(rows)
        self.assertEqual(measurements(name, log), {"queries": 6723, "candidates": 34640})
        for bad in (rows[1:], rows[:-1], [*rows, rows[-1]], reversed(rows)):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))
        for fragment in ("2548", "31816", "276", "sha256=8b4e", "pairs"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(fragment, "000", 1))

    def test_long_stems_require_the_complete_ordered_list_digest(self):
        name = "game-word-long-stems"
        row = "Long stems lists=29177 candidates=108357 sha256=22c4c06be661ad29f720eb1c56b2d5d1d407817559d304b3f2961ff35bf88a9a"
        self.assertEqual(measurements(name, row), {"queries": 29177, "candidates": 108357})
        for bad in ("", row + "\n" + row, row[:-1], row.replace("29177", "29176"),
                    row.replace("108357", "108356"), row.replace("22c4", "0000")):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_connections_require_boundaries_and_original_list_order(self):
        name = "game-word-connections"
        first = "Grammar boundaries 6326 admitted 506 complete 11725 partial 11662 negative 410"
        second = "Connections lists=13399 candidates=80244 sha256=cb84fe6dfee9e2de54bfb0ba7a9226d7fd831b2f2dc1b3c0cf0b061c3776c23f"
        from native_verification import checked_grammar
        third = "Graded endings 2 live pairs 1 restored pairs 1"
        legacy = first + "\n" + second
        log = legacy + "\n" + third
        counts = measurements(name, log)
        base = dict(queries=13399, candidates=80244, joins=6326, pairs=506, negative=410)
        self.assertEqual(counts, dict(base, graded_endings=2, graded_live_pairs=1, graded_restored_pairs=1))
        row = dict(state="passed", observations=counts, programs=["room-conversion-history-tests.exe"], scripts=[])
        checked_grammar({name: row})
        checked_grammar({name: dict(row, observations=base)}, current=False)
        for changes in (dict(observations=base), dict(programs=[]), dict(scripts=["test_room_text.py"]),
                        dict(observations=dict(counts, graded_restored_pairs=True)),
                        dict(observations=dict(counts, queries=13401)), dict(state="failed")):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                checked_grammar({name: dict(row, **changes)})
        with self.assertRaises(ValueError):
            checked_grammar({"game-toro-lesson-categories": row})
        for bad in (first, second, legacy, log + "\n" + second, log + "\n" + third,
                    second + "\n" + first + "\n" + third, third + "\n" + legacy,
                    log.replace("endings 2", "endings 1"), log.replace("live pairs 1", "live pairs 0"),
                    log.replace("restored pairs 1", "restored pairs 0")):
            with self.assertRaises(ValueError):
                measurements(name, bad)
        for token in ("6326", "506", "11725", "11662", "410", "13399", "80244", "cb84fe6d"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(token, "0"))

    def test_punctuation_requires_the_complete_list_digest(self):
        name = "game-word-punctuation"
        row = "Punctuation lists=1518 candidates=6092 sha256=acc494e9b6abe1c97ca1893a6e1eed1a29542d89a5cfc4273b57b37952232e32"
        self.assertEqual(measurements(name, row), {"queries": 1518, "candidates": 6092})
        for bad in ("", row + "\n" + row, row[:-1], row.replace("1518", "1517"),
                    row.replace("6092", "6091"), row.replace("acc4", "abcd")):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_long_history_requires_all_pages_and_native_confirmations(self):
        rows = ["Input ABC 2 cancel 1 committed 1 prefix 1 restored 1 ink 98 98",
                "Input mixed 2 options 2 cancel 1 committed 1 prefix 1 restored 1 ink 107 103",
                "Input kana 100 moves 99 limit 1 committed 1 restored 1 first 1",
                "Input preview 2 expanded 7 committed 7 frames 3 ink 212 212"]
        rows.extend(f"Input units {n} bytes {4*n} cancel 1 commit 1 restore 1" for n in (6, 7, 8))
        rows.extend(["Input spelling 16 reading 16 user 1 duplicate 0",
                     "Prediction records 1530 readings 1414 rows 2055 prolonged 46 continuation 1"])
        for size, slots, count in ((27,1,1), (28,2,3), (58,2,5), (59,3,8), (80,3,11), (32,2,13)):
            rows.append(f"Learn bytes {size} slots {slots} retired {count}")
        rows.append("Capacity learned 961 user 100 bytes 40317 limits 40 40")
        name, log = "game-word-long-history", "\n".join(rows)
        metrics = measurements(name, log)
        self.assertEqual((metrics["readings"], metrics["retired"], metrics["max_history"]), (1414, 13, 40317))
        for bad in (rows[1:], rows[:-1], [*rows, rows[-1]], rows[:1]+rows[3:]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))
        for src in ("98 98", "107 103", "moves 99", "212", "1530", "1414", "2055", "46", "retired 11", "bytes 59",
                    "commit 1", "user 1", "duplicate 0", "restore 1", "961", "40317"):
            with self.subTest(field=src), self.assertRaises(ValueError):
                measurements(name, log.replace(src, "0", 1))

    def test_controller_transfer_requires_every_button_axis_and_reconnect(self):
        from native_verification import controller_input
        tag = "controller-input"
        rows = ["Input poll calls 65542 masks 65536 disabled 1 initial 2 retained 4"]
        host = (1, 2, 4, 8, 8192, 4096, 32768, 16384, 256, 512, 32, 16)
        raw = (16, 64, 128, 32, 8192, 16384, 4096, 32768, 256, 512, 1, 8)
        for i in range(12):
            rows.append(f"Input button {i} host {host[i]} raw {raw[i]} delivered {1 << i} aliases 16")
        rows.extend(("Input masks 65536 chords 4096 aliases 16",
                     "Input axes 65536 bins 256 256 256 255 257 equal 256",
                     "Input reconnect 0 held 4095 neutral 4096 rearmed 4096",
                     "Input reconnect 1 held 4095 neutral 4096 rearmed 4096",
                     "Windows XInput API sampled once per index, attached devices 0/4. No device input was injected.",
                     "Keyboard orders 20 taps 10 reset variants 512"))
        virtual = (38, 40, 37, 39, 13, 27, 84, 9, 76, 82, 113, 32)
        for i in range(12):
            rows.append(f"Keyboard button {i} key {virtual[i]} raw {raw[i]} delivered {1 << i} chords 2048")
        rows.extend(("Keyboard keys 256 bindings 12 chords 4096",
                     "Controller poll passed: 65536 Windows and 65536 source button combinations, retention and reconnect."))
        trace = "\n".join(rows)
        counts = measurements(tag, trace)
        self.assertEqual(len(counts), 123)
        self.assertEqual(counts["key_10"], 113)
        self.assertEqual(counts["key_chords_8"], 2048)
        self.assertEqual(counts["delivered_11"], 2048)
        self.assertEqual(counts["y_last"], 257)
        for n in range(5):
            self.assertEqual(measurements(tag, trace.replace("0/4.", f"{n}/4.")), counts)
        for row in rows:
            for bad in (trace.replace(row, ""), trace + "\n" + row):
                with self.assertRaises(ValueError):
                    measurements(tag, bad)
        for original, wrong in ((" 257 ", " 256 "), ("held 4095", "held 4096"), (" 65542 ", " 65541 "),
                                (" 16 ", " 016 "), ("0/4.", "5/4."), ("host 8192", "host 4096"),
                                ("raw 1 ", "raw 8 "), ("aliases 16", "aliases 15"),
                                (rows[1] + "\n" + rows[2], rows[2] + "\n" + rows[1])):
            with self.assertRaises(ValueError):
                measurements(tag, trace.replace(original, wrong, 1))

        def report(fields, state="passed"):
            return {tag: dict(state=state, observations=fields, programs=["controller-input-tests.exe"], scripts=[])}

        self.assertEqual(controller_input(report(counts)), counts)
        for key, wrong in (("programs", ["post-profile-tests.exe"]), ("scripts", ["test_room_text.py"])):
            altered = report(counts)
            altered[tag][key] = wrong
            with self.assertRaises(ValueError):
                controller_input(altered)
        self.assertFalse(controller_input(report(counts, "failed")))
        self.assertFalse(controller_input({}))
        self.assertFalse(controller_input(report({}), current=False))
        old = {k: v for k, v in counts.items() if not k.startswith("key_") and k != "virtual_keys"}
        self.assertEqual(len(old), 69)
        self.assertEqual(controller_input(report(old), current=False), old)
        with self.assertRaises(ValueError):
            controller_input(report(old))
        with self.assertRaises(ValueError):
            controller_input(report(dict(old, key_1=40)), current=False)
        with self.assertRaises(ValueError):
            controller_input(report({}))
        for field in counts:
            bad = counts.copy()
            bad[field] += 1
            with self.assertRaises(ValueError):
                controller_input(report(bad))
            del bad[field]
            with self.assertRaises(ValueError):
                controller_input(report(bad), current=False)
        for bad in (dict(counts, disabled=True), dict(counts, attached=1)):
            with self.assertRaises(ValueError):
                controller_input(report(bad))

    def test_arrow_handoffs_keep_all_37_durations_and_screen_owners(self):
        from native_verification import FIRST_MOVES, first_moves
        from record_native_run import read_first_moves

        normal = "21" * 18 + "2"
        editor = "a987654321" + "21" * 13 + "2"
        reports = {}
        for name, (program, scripts, cases) in FIRST_MOVES.items():
            lines = []
            for group, i in cases:
                checks = editor if group == "memo" and i else normal
                lines.append(f"First move {group} {i} {checks}")
            trace = "\n".join(lines)
            counters = read_first_moves(name, trace)
            reports[name] = dict(programs=[program], scripts=scripts, state="passed", observations=counters)
            for bad in (lines[0], trace + "\n" + lines[-1], trace[::-1], trace[:-1],
                        trace.replace(lines[0], lines[1]), trace.replace("21", "11", 1),
                        "\n".join(lines[::-1]), trace + "0", trace.replace("21", "01", 1)):
                with self.assertRaises(ValueError):
                    read_first_moves(name, bad)
        rows = first_moves(reports)
        self.assertEqual(len(rows), 32)
        self.assertEqual(sum(len(row["ticks"]) for row in rows), 1184)
        self.assertEqual(sum(row["screen"] == "options" for row in rows), 2)
        self.assertEqual(rows[-1]["ticks"][:12], (10,9,8,7,6,5,4,3,2,1,2,1))
        self.assertTrue(all(0 <= n < 2**52 for t in reports.values() for n in t["observations"].values()))
        self.assertFalse(first_moves({k: dict(t, observations={}) for k, t in reports.items()}, current=False))
        for name, state in reports.items():
            changed = dict(reports)
            changed[name] = dict(state, state="failed")
            self.assertFalse(first_moves(changed))
            for bad in (dict(programs=["example.exe"]), dict(scripts=["wrong.py"]), dict(observations={})):
                changed[name] = dict(state, **bad)
                with self.assertRaises(ValueError):
                    first_moves(changed, current=False)
            values = state["observations"]
            for key, n in values.items():
                changed[name] = dict(state, observations={**values, key: n+1})
                with self.assertRaises(ValueError):
                    first_moves(changed)

    def test_room_menu_dispatch_requires_each_available_command(self):
        tag = "game-room-menu-matrix"
        top = "Room menu contexts 16 selections 172 results 16"
        row = "Room menu dispatch 8 4 4 16 16 16 16 12 8 8 8 8 0 16 8 16 8"
        from native_verification import menu_counts, menu_dispatch, menu_slots

        layout = list(menu_slots())
        self.assertEqual(len(layout), 192)
        self.assertEqual(sum(bool(x["skip"]) for x in layout), 20)
        picks = []
        for flags in range(16):
            expected = (11, 12, 8, 9)[flags >> 2]
            picks.append(f"Room menu repeats {flags} {expected}")
            picks.extend("Room menu pick {flags} {row} {column} {result} {owner} {step}".format(**x)
                         for x in layout if x["flags"] == flags and not x["skip"])
        # An independent fixture for the route recorder. Each pair is a physical
        # position and its Circle destination. The lists are in Down order.
        # No calls to menu_slots or the route generator to build these edges.
        buttons = []
        expected_routes = {}

        def emit(context, start, before, after, back, right, select):
            ends = (before, after, back, right, back, select)
            buttons.append(f"Room menu buttons {context} {start} 16 {before} 64 {after} 128 {back} "
                           f"32 {right} 16384 {back} 8192 {select}")
            expected_routes[f"buttons_{context}_{start}"] = sum(n * 64**i for i, n in enumerate(ends))

        def cycle(pairs):
            return zip(pairs[-1:]+pairs[:-1], pairs, pairs[1:]+pairs[:1], strict=True)

        for context in range(16):
            if context & 8:
                roots = [(0, 51), (1, 11), (2, 40), (3, 19)]
                panels = {1: [(11, 38), (12, 39), (13, 41), (14, 42)],
                          3: [(19, 48), (20, 49), (21, 50)]}
                if not context & 4:
                    panels[3].remove((20, 49))
            else:
                travel = (2, 36) if context & 1 else (1, 37)
                roots = [(0, 35), travel, (3, 19), (4, 23), (5, 40), (6, 31)]
                panels = {3: [(19, 38), (20, 39), (21, 41), (22, 42)],
                          4: [(23, 43), (24, 44), (25, 45), (26, 46)],
                          6: [(31, 48), (32, 49), (33, 50)]}
                if not context & 2:
                    panels[3].pop()
                if not context & 4:
                    panels[6].remove((32, 49))
            for prev, (root, result), nxt in cycle(roots):
                emit(context, root, prev[0], nxt[0], 52, result if root in panels else root, result)
                for up, (child, command), down in cycle(panels.get(root, [])):
                    emit(context, child, up[0], down[0], root, child, command)
        good = "\n".join(picks + buttons + [top, row])
        observed = measurements(tag, good)
        self.assertEqual(len(observed), 193 + 212 + 8)
        self.assertEqual((observed["cursor_positions"], observed["button_checks"], observed["cursor_moves"],
                          observed["submenu_opens"], observed["parent_returns"], observed["menu_cancellations"],
                          observed["sent_commands"], observed["unchanged_positions"]),
                         (212, 1272, 424, 80, 264, 160, 172, 172))
        self.assertTrue(all(0 <= value < 2**36 for value in observed.values()))
        self.assertEqual({k: n for k, n in observed.items() if k.startswith("buttons_")}, expected_routes)
        # The grid has one square per command. A blocked submenu command still
        # describes its parent row, whereas a hidden travel row has no cursor.
        parents = {(s["flags"], s["row"]) for s in layout if s["column"] > 0}
        described = set()
        blocked = []
        for slot in layout:
            flags, menu_row, column = slot["flags"], slot["row"], slot["column"]
            child = (flags, menu_row) in parents
            if child:
                described.add(f"buttons_{flags}_{menu_row}")
            state = 7+4*menu_row+column if child else menu_row
            key = f"buttons_{flags}_{state}"
            if slot["skip"]:
                self.assertNotIn(key, observed)
                blocked.append((child, slot["result"]))
            else:
                described.add(key)
        self.assertEqual(len(parents), 40)
        self.assertCountEqual(blocked, [(False, 1)]*4 + [(False, 2)]*4 +
                              [(True, 7)]*4 + [(True, 14)]*8)
        self.assertEqual(described, set(expected_routes))
        # Swapping Up and Down leaves every aggregate unchanged. Reject a
        # combined Right + Circle mask even if the endpoints look correct.
        first = buttons[0]
        for replacement in ("", buttons[1], first+"\n"+first, first.replace("16 6 64 1", "16 1 64 6"),
                            first.replace("8192 35", "8224 35"), first.replace("16384", "128"),
                            first.rsplit(" ", 1)[0], first.replace("8192 35", "8192 99")):
            with self.subTest(replacement=replacement), self.assertRaises(ValueError):
                measurements(tag, good.replace(buttons[0]+"\n", replacement+"\n", 1))
        legacy = {tag: dict(state="passed", observations=menu_counts(buttons=False))}
        self.assertEqual(menu_dispatch(legacy, current=False), layout)
        with self.assertRaises(ValueError):
            menu_dispatch(legacy)
        for key in ("buttons_0_0", "buttons_15_21", "button_checks", "unchanged_positions"):
            with self.subTest(counter=key), self.assertRaises(ValueError):
                menu_dispatch({tag: dict(state="passed", observations={**observed, key: observed[key]+1})})
        self.assertEqual(observed["pick_0_1_0_2_outing"], 2)
        self.assertEqual(observed["pick_1_2_0_1_return_home"], 2)
        self.assertEqual(observed["pick_8_1_3_7_notebook"], 1)
        self.assertEqual(observed["pick_15_3_1_14_save_request"], 1)
        report = {tag: dict(state="passed", observations=observed)}
        self.assertEqual(menu_dispatch(report), layout)
        with self.assertRaises(ValueError):
            menu_dispatch({tag: dict(state="passed", observations=dict(observed, pick_0_1_0_2_outing=1))})
        self.assertFalse(menu_dispatch({tag: dict(state="failed", observations=observed)}))
        for bad in (row, top, good + "\n" + row, good.replace(" 172 ", " 171 "),
                    good.replace(" 0 16 ", " 1 15 "), good.replace(" 4 4 ", " 5 3 "),
                    good.replace("teaching 2", "inventory 2", 1), good.replace("outing 2", "outing 1", 1),
                    good.replace(picks[1], picks[2]), good.replace(picks[2], ""),
                    good.replace(picks[0], picks[0] + "0"), top + "\n" + row):
            with self.assertRaises(ValueError):
                measurements(tag, bad)

    def test_january_contacts_need_both_distinct_topics_in_one_room(self):
        from native_verification import new_year_contacts
        name = "game-toro-new-year-contact"
        lines = ["January intro 0 invited 1 closed 1 frame 1572",
                 "January contact 0 serial 1 topic 514511 line 514585 shown 10 replies 1 next 345 frame 2895",
                 "January contact 0 serial 2 topic 514912 line 514945 shown 7 replies 1 next 408 frame 3893"]
        data = measurements(name, "\n".join(lines))
        actual = new_year_contacts({name: dict(state="passed", observations=data)})
        self.assertEqual((actual["Toro"][0]["order"], actual["Toro"][1]["activity"]), (1, 408))
        for bad in (lines[1:], lines[:-1], lines + lines[1:], lines[::-1],
                    [lines[0], lines[1], lines[1].replace("serial 1", "serial 2")]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))
        for field in ("514912", "514585", "345", "2895", "replies 1"):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(lines).replace(field, "0"))
        for key in data:
            for n in (False, data[key] + 1):
                bad = dict(data, **{key: n})
                with self.assertRaises(ValueError):
                    new_year_contacts({name: dict(state="passed", observations=bad)})

    def test_calendar_descriptor_coverage_needs_each_actor_and_all_lookups(self):
        lines = [f"Calendar diary actor {actor}, descriptors {count}, priority, timer and leap day verified"
                 for actor, count in enumerate([124, 125, 125, 127, 124])]
        lines.append("Calendar diary 5 actors, 625 descriptors, dates 35, meetings 170, months 30, "
                     "ordinary 390, preferred 419, dropped 148, words 378, fallback 189, unprinted lookups 6")
        name, log = "game-calendar-diary", "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["descriptors"], result["words"] + result["fallback"]), (625, 567))
        for bad in (lines[1:], [*lines, lines[0]], [lines[0], lines[2], lines[1], *lines[3:]]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))
        for field in ("unprinted lookups 6", "meetings 170", "dropped 148", "actor 3, descriptors 127"):
            with self.subTest(field=field), self.assertRaises(ValueError):
                measurements(name, log.replace(field, "0"))

    def test_evening_diary_requires_ten_contacts_and_a_separate_read(self):
        events = ["Actor 2 day 1 contacts 2 hour 11 minute 37"]
        for n in range(1, 12):
            if n == 6:
                events.extend(["Selection 6 site 63d9c topic 4e74 row -1", "Rejected 6 topic 4e74"])
            topic = "8e05" if n == 11 else "6206e"
            events.extend([f"Selection {n} site 63dc1 topic {topic} row -1",
                           f"Contact {n} topic {topic} last 7 messages 1 answers 0 editors 1 completed 1 frame {n}",
                           f"After contact {n} activity {n+1} command 300"])
        events.extend(["Timed diary actor 2 day 2 contacts 10 elapsed 10 rows 2 staged 1",
                       "After save day 2 contacts 12 diary 0 expected 0 resets 1",
                       "Evening diary actor 2 row 1 descriptor 51 bytes 81 pages 2 turns 2 resumed 1 writes 0",
                       "Diary transfer actor 2 day 2 files 6 unchanged 6"])
        name, log = "game-usagi-diary-evening", "\n".join(events)
        result = measurements(name, log)
        self.assertEqual((result["turns"], result["contacts"], result["transferred"]), (2, 10, 6))
        for field in ("Selection 4", "After contact 7", "Rejected 6", "staged 1", "completed 1",
                      "rows 2", "resets 1", "descriptor 51", "bytes 81", "turns 2", "writes 0", "unchanged 6"):
            with self.subTest(field=field), self.assertRaises(ValueError):
                measurements(name, log.replace(field, "--", 1))
        with self.assertRaises(ValueError):
            measurements(name, log + "\n" + events[-1])
        with self.assertRaises(ValueError):
            measurements("game-inu-diary-evening", log)

    def test_card_diary_checks_every_pair_and_the_repeat_threshold(self):
        name = "game-card-diary"
        good = ("Card diaries actors 5 pairs 25 retained 175 replaced 75\n"
                "Card registrations pairs 25 steps 275 first 25 collision 25 high-repeat 25 phone 25 hidden 25 "
                "nickname 25 birthday 25 renamed 25 reserved 25 lookup 25 hole 25 nil-rejected 25 reloaded 25\n"
                "Protected card menus 5 sorted removals 5 deferred checks 5\n"
                "Friend deletion actors 5 erased 15 links 75 questions 45 reloaded 15 peer returns 10 visitor returns 5")
        self.assertEqual(measurements(name, good)["erased_questions"], 45)
        for part in ("sorted removals 5", "deferred checks", "erased 15", "links 75", "visitor returns"):
            with self.assertRaises(ValueError):
                measurements(name, good.replace(part, "?"))
        self.assertEqual(measurements(name, good)["registration_steps"], 275)
        for part in ("collision", "phone", "hidden", "renamed", "lookup", "nil-rejected", "reloaded"):
            with self.assertRaises(ValueError):
                measurements(name, good.replace(part, "?"))
        self.assertEqual(measurements(name, good)["pairs"], 25)
        for bad in ("", good + "\n" + good, good.replace("25 ", "24 "), good.replace("175", "174"),
                    good.replace("replaced 75", "replaced 76")):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    @staticmethod
    def card_view(side, visit):
        return (f"CComCard participant {side} row 601 visits {visit} preview 1 received 1 cues 2 "
                "events 32 33 frames 4 9 fields 4")

    def received_interview(self, side, initial):
        if not initial:
            return ["Friend interview option count 2", self.card_view(side, 2),
                    f"Interview local {side} prompts 1 completed 1 opinion 132 alias matched"]
        return [*(f"Friend interview option count {count}" for count in (2, 5, 7)), self.card_view(side, 1),
                f"Interview local {side} prompts 3 completed 1 opinion 132 alias matched"]

    def test_selected_contact_and_other_notebook_after_removal(self):
        name = "game-peer-card-removal"
        a, b = "a"*64, "b"*64
        log = ["Card phone participant 1 default private shared 1", self.card_view(1, 1),
               "Interview local 1 prompts 3 completed 1 opinion 132 alias matched",
               "Card phone participant 2 default private shared 0", self.card_view(2, 1),
               "Interview local 2 prompts 3 completed 1 opinion 132 alias matched",
               "Friend removal saved 1 refused 1 events 1 remaining 0 diary retained",
               "Friend removal saved 2 refused 1 events 0 remaining 1 diary retained",
               "Friend removal cold 1 remaining 0 checked fields 30",
               "Friend removal cold 2 remaining 1 checked fields 30",
               "Card phone participant 1 default private shared 0", self.card_view(1, 1),
               "Interview local 1 prompts 3 completed 1 opinion 132 alias matched",
               "Card phone participant 2 default private shared 1", self.card_view(2, 2),
               "Interview local 2 prompts 1 completed 1 opinion 132 alias matched",
               "Revisited friend 2 row 601 same id visits 2 entries 1",
               "Card registration cold 1 row 601 tag 2 visits 1 flag 3224 fields 9",
               f"cold_card own=HANA peer=SORA sent={a} received={b}",
               "Card registration cold 2 row 601 tag 2 visits 2 flag 3224 fields 9",
               f"cold_card own=SORA peer=HANA sent={b} received={a}",
               "Returned after deletion reciprocal 2 ids 2 slots 2 first 1 repeat 1"]
        receipt = "\n".join(log)
        self.assertEqual(measurements(name, receipt)["erased"], 1)
        for missing in range(len(log)):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(log[:missing]+log[missing+1:]))
        for old, new in (("visits 1","visits 2"), ("events 1","events 0"), (a,"3"*64), ("remaining 1","remaining 0"),
                         ("row 601","row 602"), ("prompts 3","prompts 0")):
            with self.assertRaises(ValueError):
                measurements(name, receipt.replace(old, new, 1))

    def test_shiritori_board_requires_both_roles_and_elimination(self):
        name = "game-shiritori-board"
        output = ("DOKODEMO_NULL_PCM_V1\n"
                  "Shiritori identity v1, fields 1/21/22, 5 peer seals, 9 invalid greetings, "
                  "20 invalid names, retry, repeat, cancel and isolation\n"
                  "Shiritori board two rooms, local 0/1, GAME77 seat changes 2+2, "
                  "GAME76 smoke 15, 2 to 1 after 55 updates, actor 4/5 once per room, "
                  "5 banks x 5 SE levels, result 90, cancel and disconnect, null PCM")
        self.assertEqual(measurements(name, output)["seat_changes"], 4)
        for token in ("DOKODEMO_NULL_PCM_V1", "fields 1/21/22", "5 peer seals", "9 invalid greetings",
                      "20 invalid names", "retry", "repeat", "isolation", "local 0/1", "2+2", "15", "55", "4/5", "5 banks", "5 SE",
                      "90", "cancel", "disconnect", "null PCM"):
            with self.assertRaises(ValueError):
                measurements(name, output.replace(token, "-"))

    def test_shiritori_rank_and_cold_awards(self):
        name = "game-shiritori-rank"
        proof = ("Shiritori score pair 2/4 thresholds 6 models 6 reloads 6 away 1 cap 1000 "
                 "repeat 6 rejected 3 retry 1 ASC288 5")
        self.assertEqual(measurements(name, proof)["promotions"], 5)
        for token in ("2/4", "thresholds", "models", "reloads", "away 1", "1000", "repeat 6", "retry", "ASC288"):
            with self.assertRaises(ValueError):
                measurements(name, proof.replace(token, "-"))
        for name, start in (("game-peer-shiritori", 19), ("game-seam-links", 0)):
            for moves in (5, 6):
                tier = "0 model 202" if start else "-1 model -1"
                rows = [f"Shiritori finished, result -1, {moves} accepted words",
                        f"Shiritori cold side 1 accepted {moves} award {moves} points {start}->{start+moves} rank {tier}",
                        f"Shiritori finished, result 1, {moves} accepted words",
                        f"Shiritori cold side 2 accepted {moves} award {moves+2} points {start}->{start+moves+2} rank {tier}"]
                if start:
                    rows.extend(["Shiritori cold side 0 accepted 0 award 0 points 19->19 rank -1 model -1",
                                 "Shiritori cancelled waiting and returned without marking words"])
                    for i in range(1, 4):
                        rows.extend(["Shiritori cold side 1 accepted 1 award 0 points 19->19 rank -1 model -1",
                                     f"Shiritori rejected reply {i} and returned without marking words"])
                if not start:
                    rows = [text for side in (1, 2) for text in
                            (self.card_view(side, 1),
                             f"Interview local {side} prompts 3 completed 1 opinion 132 alias matched")] + rows
                sample = "\n".join(rows)
                self.assertEqual(measurements(name, sample)["winning_points"], moves+2)
                for bad in (rows[::-1], rows + rows[:1], *(rows[:n]+rows[n+1:] for n in range(len(rows)))):
                    with self.assertRaises(ValueError):
                        measurements(name, "\n".join(bad))
                for token in ("points", f"award {moves+2}", "model", "result -1", "side 2"):
                    with self.assertRaises(ValueError):
                        measurements(name, sample.replace(token, "-", 1))

    def test_shiritori_cues_require_count_order_and_both_winners(self):
        name = "game-shiritori-cues"
        paired = ("Shiritori paired rooms GAME76 actor 4/10=2+2, GAME77 SYS 0/6=2+2, packets=4+4, "
                  "5 actor banks, 5 SE levels, null queues\n")
        from native_verification import check_shiritori_audio
        pcm = "".join(f"Shiritori audio {side} actor 0 words 5 seats 10 word_frames 76249 seat_frames 22372\n"
                      for side in ("room", "left", "right"))
        output = (f"DOKODEMO_NULL_PCM_V1\n{pcm}{paired}Shiritori GAME49 loss slot/count 3/2, cancel 2/1, reply wait 30, "
                  "paired 31/62 words scores 33+31/62+64, two late replays rejected, "
                  "five invalid replies, pass retries, disconnect, null SE")
        self.assertEqual(measurements(name, output)["cancel_counts"], 1)
        self.assertEqual(measurements(name, output)["elimination_requests_per_room"], 2)
        self.assertEqual(measurements(name, output)["seat_changes_per_room"], 2)
        counts = measurements(name, output)
        self.assertEqual((counts["first_home"], counts["first_guest"]), (33, 31))
        self.assertEqual((counts["second_home"], counts["second_guest"]), (62, 64))
        self.assertEqual((counts["loss_room_words"], counts["loss_left_words"],
                          counts["loss_right_words"], counts["loss_seat_ends"]), (5, 5, 5, 30))
        for old, new in ((pcm, ""), (pcm, pcm + pcm), ("audio right", "audio left"),
                         ("actor 0", "actor 1"), ("words 5", "words 4"), ("seats 10", "seats 9"),
                         ("76249", "73162"), ("22372", "22371")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, output.replace(old, new, 1))
        record = dict(state="passed", programs=["post-profile-tests.exe"], scripts=[], observations=counts)
        check_shiritori_audio({name: record})
        legacy = {k: v for k, v in counts.items() if not k.startswith("loss_")}
        check_shiritori_audio({name: dict(record, observations=legacy)}, current=False)
        for changes in (dict(observations=legacy), dict(programs=["different.exe"]),
                        dict(observations=dict(counts, loss_left_words=0)),
                        dict(observations=dict(counts, loss_word_frames=73162))):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                check_shiritori_audio({name: dict(record, **changes)})
        with self.assertRaises(ValueError):
            measurements(name, output.replace(paired, ""))
        for part in ("DOKODEMO_NULL_PCM_V1", "3/2", "2/1", "wait 30", "31/62", "33+31", "62+64", "two",
                     "five", "retries", "disconnect",
                     "null SE", "GAME76 actor 4/10=2+2", "GAME77 SYS 0/6=2+2", "packets=4+4", "5 actor banks",
                     "5 SE levels", "null queues"):
            with self.assertRaises(ValueError):
                measurements(name, output.replace(part, "-"))
        with self.assertRaises(ValueError):
            measurements(name, output + "\n" + output)

    def test_questions_travel_in_both_directions_and_survive_four_restarts(self):
        name = "game-peer-mail"
        log = []
        for stage, visit in enumerate((1, 1, 2, 3)):
            for side in (1, 2):
                if stage == 1:
                    log.append(f"Mail prepared side {side} row 601 menu {side+4} choices {side+9} "
                               f"editors {side} fields 140")
                    continue
                log.append(f"Card phone participant {side} default private shared {int(side==min(2,visit))}")
                log.append("Received and acknowledged friend row 601")
                log.append(self.card_view(side, visit))
                log.append(f"Interview local {side} prompts {side if stage == 3 else 3} completed 1 opinion 132 alias matched")
                if stage == 2:
                    log.append(f"Mail answered side {side} row 601 prompts 3 lines 2 fields 140")
                if stage == 3:
                    log.append(f"Mail reported side {side} row 601 prompts {side} lines {1+side} fields 140")
            for side, (own, peer) in enumerate((("HANA", "SORA"), ("SORA", "HANA")), 1):
                if stage:
                    log.append(f"Cold mail side {side} stage {stage} pending {int(stage != 3)} fields 140")
                log.append(f"Card registration cold {side} row 601 tag 2 visits {visit} flag 3224 fields 9")
                sent, received = (str(int(stage >= 2)*2+i)*64 for i in (side, 3-side))
                log.append(f"cold_card own={own} peer={peer} sent={sent} received={received}")
        log.append("Peer mail visits 3 peers 2 editors 3 prepared 2 answered 2 reported 2 pending 0 cold loads 8")
        output = "\n".join(log)
        self.assertEqual(measurements(name, output)["cold_loads"], 8)
        for i in range(len(log)):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(log[:i]+log[i+1:]))
        for bad in (output.replace("pending 0", "pending 1", 1), output.replace("2"*64, "a"*64, 1),
                    output.replace("3"*64, "1"*64), output+"\n"+log[-1]):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_lobby_measurement_requires_each_mode_venue_and_both_peers(self):
        name = "game-network-channel"
        lines = [f"Meeting venue {v} mode {m} participant {p} received 2048 peer bytes"
                 for m in (0, 1, 2) for v in (0, 1, 2, 3) for p in (1, 2)]
        lines.extend(f"Meeting venue {v} mode {m} isolated" for v, m in ((1, 0), (2, 0), (1, 0), (1, 2)))
        def check(sample):
            return measurements(name, "\n".join(sample))
        self.assertEqual(check(lines)["received_bytes"], 49152)
        self.assertEqual(check(lines)["isolated_endpoints"], 4)
        for i in range(len(lines)):
            with self.assertRaises(ValueError):
                check(lines[:i] + lines[i+1:])
        for wrong in (lines + [lines[-1]], [lines[0]] + lines, [lines[1], lines[0]] + lines[2:],
                      [lines[0].replace("2048", "2047")] + lines[1:], lines[:-1] + [lines[-2]]):
            with self.assertRaises(ValueError):
                check(wrong)

    def test_second_record_requires_both_commits_and_all_refusals(self):
        name = "game-record-stage"
        output = ("Meeting participants pairs 10 cleared 60 refused 9 reversed 1\n"
                  "Record exchange legacy 1 extended 1 rejected 21 cancelled 1 disconnected 1 maximum 2048")
        self.assertEqual(measurements(name, output)["cleared_rows"], 60)
        self.assertEqual(measurements(name, output)["max_bytes"], 2048)
        for key in ("pairs 10", "cleared 60", "refused 9", "reversed 1", "legacy", "extended", "21", "cancelled", "disconnected", "2048"):
            with self.assertRaises(ValueError):
                measurements(name, output.replace(key, "-"))
        with self.assertRaises(ValueError):
            measurements(name, output + "\n" + output)

    def test_returning_card_uses_current_consent_and_same_id(self):
        name = "game-peer-card-repeat"
        log = []
        for visit, phase in enumerate(("first", "repeat"), 1):
            for side in (1, 2):
                log.append(f"Card phone participant {side} default private shared {int(side==visit)}")
                log.extend(self.received_interview(side, visit == 1))
                if visit == 2:
                    log.append(f"Revisited friend {side} row 601 same id visits 2 entries 1")
            for side, (own, peer) in enumerate((("HANA", "SORA"), ("SORA", "HANA")), 1):
                sent, received = (str(visit * 2 + i) * 64 for i in (side, 3 - side))
                log.extend((f"Card registration cold {side} row 601 tag 2 visits {visit} flag 3224 fields 9",
                            f"cold_meeting actor=0 row=601 owner={peer} nickname=matched",
                            f"cold_card own={own} peer={peer} sent={sent} received={received}"))
            log.append(f"Reciprocal {phase} identical ids 2 cold peers 2 slots 2")
        log.extend(["Card preflight invalid opens 0 notebook 1 activity resumed"] * 4)
        log.append("Card preflight cancel opens 0 notebook 0 activity resumed")
        log.extend(f"Refused {label} identity preserved" for label in ("bad-tag", "high-bit", "short", "trailing", "cancel"))
        receipt = "\n".join(log)
        self.assertEqual(measurements(name, receipt)["privacy_changes"], 2)
        for missing in range(len(log)):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(log[:missing] + log[missing+1:]))
        for old, new in (("visits 2", "visits 1"), ("shared 1", "shared 0"), ("same id", "new id"),
                         ("opens 0", "opens 1"), ("6"*64, "4"*64), ("601", "602")):
            with self.assertRaises(ValueError):
                measurements(name, receipt.replace(old, new))
        with self.assertRaises(ValueError):
            measurements(name, receipt.replace("6"*64, "a"*64, 1))

    def test_cold_peer_diaries_belong_to_the_received_cards(self):
        name = "game-peer-card"
        one, two = "1" * 64, "2" * 64
        def follow(side):
            return ("Contact 2 topic 89a8a last 7d5fa messages 6 answers 1 editors 0 completed 1 frame 3122",
                    "After contact 2 activity 6 command 372",
                    f"After card side {side} topic 89a8a messages 6 names 1 answers 1 activity 372 saves 0")
        log = "\n".join((*self.received_interview(1, True), *follow(1),
                         *self.received_interview(2, True), *follow(2),
                         "Card phone participant 1 default private shared 1",
                         "Card handoff seat 0 approach 267 pose 273 exchange 269 messages 2 return 271 show 53",
                         "MEISHI ASC 266 ready before GAME61 room restored exchange 1",
                         "Card phone participant 2 default private shared 0",
                         "Card handoff seat 1 approach 268 pose 273 exchange 270 messages 2 return 271 show 53",
                         "MEISHI ASC 266 ready before GAME61 room restored exchange 1",
                         "Card phone participant 0 default private shared 0",
                         "MEISHI ASC 266 ready before GAME61 room restored exchange 0",
                         "Source cancellation returned to the room with an empty notebook",
                         "Card registration cold 1 row 601 tag 2 visits 1 flag 3224 fields 9",
                         "cold_meeting actor=0 row=601 owner=SORA nickname=matched",
                         f"cold_card own=HANA peer=SORA sent={one} received={two}",
                         "Card registration cold 2 row 601 tag 2 visits 1 flag 3224 fields 9",
                         "cold_meeting actor=0 row=601 owner=HANA nickname=matched",
                         f"cold_card own=SORA peer=HANA sent={two} received={one}"))
        review = ["Local story review"]
        for side in (1, 2, 0):
            review.extend((f"{side} 0", "DOKODEMO_NULL_PCM_V1",
                           f"Card phone participant {side} default private shared {int(side == 1)}",
                           "GAME49 selected card exchange and venue 0"))
            if side:
                seat = side - 1
                review.append(f"Card handoff seat {seat} approach {267+seat} pose 273 exchange {269+seat} "
                              "messages 2 return 271 show 53")
                review.append("Received and acknowledged friend row 601")
                review.extend(f"Friend interview option count {n}" for n in (2, 5, 7))
                if side == 2:
                    review.extend(["Friend interview option count 2"]*2)
            review.append(f"MEISHI ASC 266 ready before GAME61 room restored exchange {int(bool(side))}")
            if side:
                prompts = 3 if side == 1 else 5
                review.append(f"Reviewed story side {side} included {2-side} sent {2-side} received {seat} "
                              f"retained {seat} prompts {prompts}")
                review.append(self.card_view(side, 1))
                review.append(f"Interview local {side} prompts {prompts} completed 1 opinion 132 alias matched")
                review.append("Protected slot and cold notebook contain " + ("SORA" if side == 1 else "HANA"))
            else:
                review.extend(("Reviewed story side 0 included 1 sent 0 received 0 retained 1 prompts 0",
                               "Source cancellation returned to the room with an empty notebook"))
        prior, log = log, log + "\n" + "\n".join(review)
        from native_verification import card_review_results
        record = {"state": "passed", "programs": ["post-profile-tests.exe"], "scripts": ["test_room_meetings.py"],
                  "observations": measurements(name, log)}
        counts = card_review_results({name: record})
        self.assertEqual((counts["story_reviews"], counts["story_transfers"], counts["story_retained"]), (3, 1, 2))
        for key in counts:
            bad = {**record, "observations": {**counts, key: False}}
            with self.assertRaises(ValueError):
                card_review_results({name: bad}, current=False)
        for i in range(len(review)):
            with self.subTest(line=i), self.assertRaises(ValueError):
                measurements(name, prior + "\n" + "\n".join(review[:i] + review[i+1:]))
        self.assertEqual(measurements(name, log)["diary_fields"], 6)
        self.assertEqual(measurements(name, log)["card_phone_private"], 1)
        self.assertEqual(measurements(name, log)["post_card_returns"], 2)
        self.assertEqual(measurements(name, log)["speaker_opens"], 3)
        self.assertEqual(measurements(name, log)["handoff_messages"], 4)
        for token in ("ASC 266", "ready before GAME61", "restored exchange 0",
                      "seat 1", "approach 267", "pose 273", "exchange 270",
                      "messages 2 return 271", "show 53"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(token, "", 1))
        self.assertEqual(measurements(name, log)["card_cues"], 4)
        for token in ("events 32 33", "fields 4", "frames 4 9", "participant 1 row 601", "cues 2", "preview 1"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(token, "-", 1))
        for part in ("names 1", "89a8a", "completed 1 frame", "activity 372", "command 372", "saves 0", "side 2 topic"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(part, "-", 1))
        for option in ("default private", "shared 0", "shared 1", "participant 2", "Source cancellation",
                       "tag 2", "visits 1", "flag 3224", "fields 9", "alias matched", "opinion 132", "count 5"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(option, "?"))
        for bad in (log[1:], log + "\n" + log, log.replace(one, two), log.replace("owner=HANA", "owner=SORA"),
                    log.replace("601", "602"), log.replace("actor=0", "actor=1", 1), log.replace(one, "3" * 64, 1)):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_dictionary_initialization_covers_the_five_sources(self):
        log = ("GAME48 dictionaries 5 rows 810 numbers 12960 texts 2430 vacant 2185\n"
               "Toro word import, filters, repeat, display, cold special-contact and reservation passed")
        self.assertEqual(measurements("game-room-vocabulary", log)["initial_words"], 810)
        for token in ("5 rows", "810", "12960", "2430", "2185", "reservation passed"):
            with self.assertRaises(ValueError):
                measurements("game-room-vocabulary", log.replace(token, "?"))
        with self.assertRaises(ValueError):
            measurements("game-room-vocabulary", log + "\n" + log)

    def test_source_word_reading_needs_every_class_and_registration(self):
        log = ("GAME39 kana 83 letters 52 digits 10 mark cases 2\n"
               "Word reading normalization and conditional NJ arguments passed")
        self.assertEqual(measurements("room_word_reading", log)["kana"], 83)
        for token in ("kana 83", "letters 52", "digits 10", "cases 2", "NJ arguments"):
            with self.assertRaises(ValueError):
                measurements("room_word_reading", log.replace(token, "?"))

    def test_room_menu_permissions_are_per_owner(self):
        log = ("GAME0/3 scheduled handoffs 4 busy polls 68\n"
               "GAME78 default 0 enabled 1 held 0 independent 1 retained 1 fallthrough 1 empty 1\n"
               "Room event (0,0), (12,5), GAME0/3 ordering, modal edges and Right priority passed")
        self.assertEqual(measurements("room_input_gate", log)["independent_rooms"], 2)
        self.assertEqual(measurements("room_input_gate", log)["scheduled_handoffs"], 4)
        for field in ("held 0", "retained 1", "fallthrough 1", "empty 1", "GAME0/3", "busy polls 68", "handoffs 4"):
            with self.assertRaises(ValueError):
                measurements("room_input_gate", log.replace(field, ""))

    def test_paired_draws_require_one_unmodified_local_and_no_external_entry(self):
        import struct
        from ksc_format import VERSION, validate
        from test_room_script_index import draw_defaults

        def example(n, fault=None):
            code = bytearray()

            def emit(*values):
                code.extend(values)

            def address(target):
                code.extend(target.to_bytes(3, "little"))

            def dispatch(first):
                emit(0x13)
                jumps = []
                for i in range(n):
                    value = n if not first and fault == "tag" and i == n-1 else i
                    emit(value, 0, 0, 0x20)
                    link = len(code)
                    address(0)
                    if first and n == 6:
                        emit(0x91, 0 if fault == "label" else 1, 0, 0x8E, 65, 0, 0x51)
                    else:
                        emit(0x48, 65, 0)
                    emit(0x10)
                    jumps.append(len(code))
                    address(0)
                    code[link:link+3] = len(code).to_bytes(3, "little")
                emit(0, 0, 0, 0)
                for j in jumps:
                    dest = 0 if first and fault == "join" else len(code)
                    code[j:j+3] = dest.to_bytes(3, "little")

            emit(0x30, 3, 0x91, 0, 0, 0x80, n+int(fault == "bound"), 0x8B, 17, 1, 0x89, 0x51,
                 0x90, int(fault == "first"), 0)
            dispatch(True)
            emit(0x48, 65, 0)
            if n == 6:
                emit(0x80, 1, 0x44)
            emit(0x80, 1, 0x84, 0x8B, 0x22, 2, 0x48, 65, 0, 0x88, 0, 0, 0, 0x88, 0, 0, 0,
                 0x8B, 0x21 if fault != "builtin" else 0x11, 2, 0x80, 2, 0x84, 0x8B, 0x22, 2)
            if n == 2:
                emit(0x91, 0 if fault == "alias" else 2, 0, 0x94, 21, 0, 0xF0, 0x51)
            emit(0x48, 65, 0)
            if n == 6:
                emit(0x80, 1, 0x44)
            second = len(code)
            emit(0x90, int(fault == "second"), 0)
            dispatch(False)
            emit(0x31)
            if fault == "jump":
                emit(0x10)
                address(second)
            header = struct.pack("<5I4H", 0x0043534B, VERSION, second if fault == "entry" else 0,
                                 len(code), 1, 0, int(fault == "table"), 0, 0)
            table = struct.pack("<I", 0x70000000+second) if fault == "table" else b""
            data = header+code+b"\0"+table
            _, rows, _ = validate(data)
            return draw_defaults(data, rows)

        for n in (2, 6):
            self.assertEqual(example(n), "11")
            for fault in ("tag", "join", "bound", "first", "second", "builtin", "jump", "entry", "table",
                          "alias" if n == 2 else "label"):
                with self.subTest(n=n, fault=fault):
                    self.assertEqual(example(n, fault), "00")

    def test_only_exhaustive_immediate_draws_mark_a_default(self):
        import struct
        from ksc_format import HEADER_SIZE, VERSION
        from test_room_script_index import draw_defaults
        from native_verification import checked_draw_defaults

        def example(bound=2, first=0, second=1, builtin=17, target=None, op=0x80):
            data = bytearray(HEADER_SIZE)
            rows = []

            def emit(number, args=b"", **attrs):
                rows.append(dict(opcode=number, offset=len(data), code_offset=len(data)-HEADER_SIZE,
                                 references=[], **attrs))
                data.extend(bytes([number])+args)

            emit(op, bound.to_bytes(1 if op == 0x80 else 2, "little"))
            emit(0x8B, bytes((builtin, 1)))
            emit(0x89)
            emit(0x13, switch_arms=3)
            for tag in first, second:
                data.extend(struct.pack("<I", 0x20000000+tag))
                data.extend((len(data)+3-HEADER_SIZE).to_bytes(3, "little"))
            data.extend(bytes(4))
            if target is not None:
                rows[0]["references"] = [dict(kind="code", target=rows[target]["code_offset"])]
            struct.pack_into("<5I4H", data, 0, 0x0043534B, VERSION, 0, len(data)-HEADER_SIZE, 0, 0, 0, 0, 0)
            return draw_defaults(data, rows)

        self.assertEqual(example(), "1")
        self.assertEqual(example(first=1, second=0, op=0x81), "1")
        self.assertEqual(example(target=0), "1")
        for kwargs in (dict(bound=3), dict(bound=0), dict(first=1), dict(second=2), dict(builtin=16),
                       dict(target=1), dict(target=2), dict(target=3)):
            self.assertEqual(example(**kwargs), "0")
        self.assertEqual(checked_draw_defaults(["", "110.11", "000"], "101", 2), 2)
        for mask, count in (("100", 2), ("10", 1), ("1000", 1), ("12x", 1), ("010", 1), ("101", True)):
            with self.assertRaises(ValueError):
                checked_draw_defaults(["", "110.11", "000"], mask, count)
        with self.assertRaises(ValueError):
            checked_draw_defaults(["0"], "1", 1)

    def test_return_masks_match_three_positions_in_the_same_procedure(self):
        from unittest.mock import patch
        import hashlib
        from record_native_run import trace_topic_exits
        from native_verification import check_exit_counts, topic_exit_counts
        layout = [1026, 3079, 3076]
        packed = "".join(f"{n | (seen << 12):09x}" for n, seen in zip(layout, (2, 4, 4)))
        codes = "00200c.00100e018"
        # The second topic in source order is first in roster order.
        mask = 0x1e3f
        found = trace_topic_exits(layout, 13, codes, mask)
        self.assertEqual(found, ["00200d", "00100f018"])
        for n in (3, 4, 5, 6, 7, 8, 10, 11, 12, 14):
            with self.assertRaises(ValueError):
                trace_topic_exits(layout, 13, codes, mask ^ (1 << n))
        with patch.dict("native_verification.EXIT_LAYOUTS", {"Test": hashlib.sha256(codes.encode()).hexdigest()}):
            counts = topic_exit_counts("Test", packed, 9, found)
            self.assertEqual([counts[k] for k in ("sites", "success", "declines", "missing_success")],
                             [3, 1, 1, 1])
            data = {"test_topic_exit_"+k: n for k, n in counts.items()}
            self.assertEqual(check_exit_counts("Test", packed, 9, found, data), counts)
            for bad in (found[::-1], found[:1], found*2, ["00200d", "00200d"],
                        ["00200d", "00100f016"], ["00200d", "00100e019"], ["00200c", "00100f018"],
                        ["00200d", "00100f01a"], ["00200d", "00100f019"], [None, "00100f018"]):
                with self.assertRaises(ValueError):
                    check_exit_counts("Test", packed, 9, bad, data)
            for field in data:
                with self.assertRaises(ValueError):
                    check_exit_counts("Test", packed, 9, found, {**data, field: data[field]+1})

    def test_reviewed_condition_requires_the_original_sources(self):
        from ksc_format import HEADER_SIZE
        from test_room_script_index import condition_entries

        edges = [(1, 9), (3, 9), (9, 15)]
        refs = [dict(kind="code", command_offset=HEADER_SIZE+a, target=b) for a, b in edges]
        # An entry into the preceding instruction is harmless.
        condition_entries(7, refs)(8, 15, edges)
        for start, changed in ((8, refs), (15, refs), (7, refs[1:]), (7, refs+refs[:1]),
                               (7, [dict(refs[0], command_offset=HEADER_SIZE+2), *refs[1:]]),
                               (7, refs+[dict(kind="code_tagged28", target=14)])):
            with self.subTest(entry=start, refs=changed), self.assertRaises(ValueError):
                condition_entries(start, changed)(8, 15, edges)

    def test_topic_exit_order_literals_and_single_entry(self):
        from test_room_script_index import topic_exit_layout
        ops = (0x30, 0x31, 0x30, 0x13, -1, 0x86, 0x70, 0x31, 0x87, 0x70, 0x31,
               0x30, 0x87, 0x70, 0x31)
        rows = [dict(code_offset=i, opcode=op, references=[]) for i, op in enumerate(ops)]
        # Entry 0 is not a topic. The switch data does not advance the command index.
        self.assertEqual(topic_exit_layout(rows, [11, 2]), "00200c.00101201c")
        for roots in ([], [0], [1], [2, 2], [2, 10]):
            with self.assertRaises(ValueError):
                topic_exit_layout(rows, roots)
        for pos, fields in ((5, dict(opcode=0x84)), (6, dict(code_offset=5)),
                            (9, dict(opcode=0x87)), (14, dict(opcode=0x32)),
                            (3, dict(references=[dict(kind="code", target=6)])),
                            (4, dict(references=[dict(kind="code", target=7)]))):
            with self.assertRaises(ValueError):
                topic_exit_layout([*rows[:pos], dict(rows[pos], **fields), *rows[pos+1:]], [11, 2])

    def test_group_actual_code_ranges_by_script_procedure(self):
        from test_room_script_index import program_layout
        # The second area holds two adjacent procedures. The switch is data.
        script = [dict(code_offset=i, opcode=op) for i, op in
                  enumerate((0x30, 0x31, 0x30, 0x13, -1, 0x31, 0x30, 0x31))]
        self.assertEqual(program_layout(script, 8, [(2, 8)], [2]), [2, 3075, 1026])
        for bad, topics in (([(3, 8)], [2]), ([(2, 7)], [2]), ([(2, 6), (2, 8)], [2]),
                            ([(6, 8), (2, 6)], [2]), ([(2, 6)], [6]), ([(2, 8)], [2, 2])):
            with self.assertRaises(ValueError):
                program_layout(script, 8, bad, topics)

    def test_call_forms_and_frame_outcomes_follow_their_own_sites(self):
        from test_room_script_index import call_layout
        from test_room_text import trace_masks
        from record_native_run import CallCoverage, ConditionalCoverage, SwitchCoverage, join_procedures, trace_members

        def command(pc, op, target=None, **extra):
            refs = [] if target is None else [dict(kind="code", target=target)]
            return dict(code_offset=pc, opcode=op, references=refs, **extra)

        code = [command(0, 0x30), command(2, 0x20, 16), command(7, 0x21, 48), command(11, 0x11),
                command(16, 0x30), command(18, 0x22), command(20, 0x23),
                command(21, 0x13, switch_arms=2), command(29, -1), command(48, 0x30)]
        layout = [1028, 1028, 1]
        forms = dict.fromkeys(("0x20", "0x21", "0x22", "0x23"), 1)
        packed = call_layout(code, layout)
        self.assertEqual(packed, "00000c00001100002a000033")
        for index, row in ((1, command(2, 0x20)), (2, command(7, 0x21, 18)), (5, command(18, 0x22, 16))):
            with self.assertRaises(ValueError):
                call_layout([*code[:index], row, *code[index+1:]], layout)
        for malformed in (packed[:-1], packed[:6]*2+packed[12:], packed[:-1]+"7", packed[:-1]+"2",
                          packed[:12]+"000032"+packed[18:], packed[:18]+"00004b"):
            with self.subTest(data=malformed), self.assertRaises(ValueError):
                CallCoverage(malformed, 9, forms)

        def fresh(calls=packed):
            switches = SwitchCoverage("0001c1", 9, 1, 1)
            return ConditionalCoverage("0800", 9, 1, switches, CallCoverage(calls, 9, forms))

        for overlap in ("00000c00001900002a000033", "00000c00001100002a00003b"):
            with self.assertRaises(ValueError):
                fresh(overlap)

        def line(first, second=2):
            trace = (f"room_trace 0 21 00000030{first<<30|0x220:08x}{second<<30|0x721:08x}"
                     "40000b11000010304000122280001423000015130000000000000002")
            return trace_masks(0, code, [trace.encode()], conditions=True)

        def collect(profile, *logs):
            for entry in logs:
                self.assertEqual(trace_members([entry], "Toro", 0, 1, 9, decisions=profile), 255)
            return join_procedures(layout, 9, 255, 0, 0, 0, [0]*3, [0]*len(ROUTE_PROFILES), profile)

        target, other = line(1), line(2)
        self.assertTrue(target.endswith(" calls=99"))
        cells = collect(fresh(), target, other, target)
        self.assertEqual(cells["calls"], ["36", "9a", ""])
        self.assertEqual(cells["decisions"], ["1", "", ""])
        self.assertEqual(cells["switches"], ["", "01", ""])
        with self.assertRaises(ValueError):
            line(0)
        with self.assertRaises(ValueError):
            collect(fresh(), line(1, 1))
        for bad in ("", " calls=9", " calls=98", " calls=9900"):
            with self.assertRaises(ValueError):
                collect(fresh(), target.split(" calls=")[0]+bad)
        with self.assertRaises(ValueError):
            fresh().calls.procedures([1, 7, 1])

    def test_selected_switch_arms_must_match_each_dispatch_and_script(self):
        from test_room_text import trace_masks
        from record_native_run import ConditionalCoverage, SwitchCoverage, join_procedures, trace_members

        # The second real case jumps to the same successor as the default.
        # Only the actual comparison can tell which one was selected.
        code = [dict(code_offset=0, opcode=0x30), dict(code_offset=2, opcode=0x13, switch_arms=3),
                dict(code_offset=9, opcode=-1), dict(code_offset=17, opcode=0x11),
                dict(code_offset=23, opcode=0x30), dict(code_offset=25, opcode=0x13, switch_arms=36)]

        def line(low, high):
            row = f"room_trace 0 21 0000003000000213{low:016x}400011110000173000001913{high:016x}".encode()
            return trace_masks(0, code, [row], conditions=True)

        def fresh():
            switches = SwitchCoverage("000042000123", 5, 2, 37)
            return ConditionalCoverage("04", 5, 1, switches)

        profile = fresh()
        left = line(2, 1 << 35)
        right = line(4, 1)
        for record in (left, right, left):
            self.assertEqual(trace_members([record], "Toro", 0, 1, 5, decisions=profile), 31)
        cells = join_procedures([3075, 1026], 5, 31, 0, 0, 0, [0, 0], [0]*len(ROUTE_PROFILES), profile)
        self.assertEqual(cells["switches"], ["011", "1"+"0"*34+"1"])
        self.assertEqual(cells["decisions"], ["1", ""])
        self.assertEqual(profile.switches.procedures([1029]), ["011.1"+"0"*34+"1"])
        for bad in ((0, 1), (8, 1), (1, 1 << 36), (1, 0)):
            with self.assertRaises(ValueError):
                line(*bad)
        with self.assertRaises(ValueError):
            trace_masks(0, code, [b"room_trace 0 21 000000300000021300000000"], conditions=True)
        for layout in ("000042", "000042000042", "000042000163", "000123000042", "000041000123"):
            with self.assertRaises(ValueError):
                SwitchCoverage(layout, 5, 2, 37)
        with self.assertRaises(ValueError):
            ConditionalCoverage("02", 5, 1, fresh().switches)
        for raw in ("", " switches=00", " switches=0000000000", " switches=0100000080", " switches=0100000000"):
            with self.assertRaises(ValueError):
                trace_members([left.split(" switches=")[0]+raw], "Toro", 0, 1, 5, decisions=fresh())
        with self.assertRaises(ValueError):
            trace_members([left.replace("seen=5 mask=1f", "seen=4 mask=1d")],
                          "Toro", 0, 1, 5, decisions=fresh())
        with self.assertRaises(ValueError):
            profile.switches.procedures([1028, 1025])
        with self.assertRaises(ValueError):
            profile.switches.procedures([1027])

    def test_word_requests_exclude_unrelated_and_calendar_branches(self):
        from room_game_inventory import WORD_STATUS, word_checks
        from test_room_script_index import word_layout

        rows = [dict(code_offset=p, opcode=op, references=[]) for p, op in (
            (0, 0x30), (1, 0x20), (6, 0x89), (7, 0x11), (11, 0x12),
            (15, 0x30), (16, 0x20), (21, 0x89), (22, 0x11),
            (26, 0x30), (27, 0x12), (31, 0x30))]
        for call in (1, 6):
            rows[call]["references"] = [dict(kind="code", target=WORD_STATUS[1])]
        roster = [31, 26, 0]
        self.assertEqual(word_checks(rows, 1, roster), {31: [], 26: [], 0: [7]})
        self.assertEqual(word_layout(rows, 1, roster), "10.0.")
        self.assertEqual(word_layout(rows, 0, roster), "00.0.")
        for at, field, value in ((1, "opcode", 0x21), (2, "opcode", 0x90), (3, "opcode", 0x12),
                                 (2, "code_offset", 5), (3, "code_offset", 8)):
            broken = deepcopy(rows)
            broken[at][field] = value
            with self.assertRaises(ValueError):
                word_checks(broken, 1, roster)
        for entries in ([], [0, 0], [1]):
            with self.assertRaises(ValueError):
                word_checks(rows, 1, entries)

    def test_refusal_and_empty_editor_must_reach_the_same_word(self):
        from test_room_text import prompt_pairs

        first = b"room_prompt 2 0 42 1 0 0 104 115"
        second = b"room_prompt 2 0 42 1 1 0 104 115"
        checks = {80: [], 42: [104, 115, 303]}
        evidence, label = prompt_pairs(2, 30, [first, second], checks)
        self.assertEqual(evidence, {104: 2, 115: 1})
        self.assertIn("pairs=1 first=0 second=1 third=0 sites=1", label)
        for tail in ([], [first], [second, first], [second.replace(b" 115", b" 303")],
                     [second.replace(b"2 0", b"2 1")], [second.replace(b" 42 ", b" 80 ")],
                     [second.replace(b" 104 ", b" ")], [second.replace(b" 2 ", b" 1 ")]):
            with self.assertRaises(ValueError):
                prompt_pairs(2, 30, [first, *tail], checks)

    def test_prompt_trace_needs_the_target_return_read_and_branch(self):
        from test_room_text import trace_masks

        code = [dict(code_offset=pc, opcode=op) for pc, op in
                ((0, 0x30), (1, 0x20), (6, 0x89), (7, 0x11), (11, 0x31))]
        trace = b"room_trace 0 32 0000003040000120000006894000071100000b31"
        seen = trace_masks(0, code, [trace], route=32, word_evidence={7: 1})
        self.assertIn("edges=01 calls=01", seen)
        for bad, bits in ((trace, 2), (trace, 3), (trace.replace(b"40000120", b"80000120"), 1),
                          (trace.replace(b"00000689", b""), 1), (trace.replace(b"40000711", b""), 1)):
            with self.assertRaises(ValueError):
                trace_masks(0, code, [bad], route=32, word_evidence={7: bits})

    def test_word_counts_keep_topic_boundaries_and_use_both_outcomes(self):
        from hashlib import sha256
        from native_verification import WORD_LAYOUTS, word_counts

        mask = "10.11."
        groups = [2048, 1024, 2048, 2048]
        outcomes = ["13", "33", "23", ""]
        pin = (3, 2, 3, sha256(mask.encode()).hexdigest())
        with patch.dict(WORD_LAYOUTS, {"Robo": pin}):
            self.assertEqual(word_counts("Robo", groups, outcomes, mask), dict(
                word_sites=3, word_topics=2, word_known=2, word_missing=2, word_both=1))
            for broken in ("01.11.", "10.11", "10.21.", None):
                with self.assertRaises(ValueError):
                    word_counts("Robo", groups, outcomes, broken)
            for values in (["1", "33", "323", ""], ["43", "33", "23", ""]):
                with self.assertRaises(ValueError):
                    word_counts("Robo", groups, values, mask)

    def test_word_requests_are_adjacent_to_their_own_route(self):
        from record_native_run import check_word_requests
        name = "game-inu-lesson-categories"
        row = ("word_requests actor=3 profile=32 pairs=0 first=0 second=0 third=0 sites=0 sha256="
               "4f53cda18c2baa0c0354bb5f9a3ecbe5ed12ab4d8e11ba873c2f11161202b945")
        trace = "route_commands actor=3 profile=32 total=40"
        check_word_requests(name, ["other", row, trace, ""])
        for bad in ([row], [trace], [trace, row], [row, "other", trace], [row, trace, "extra"],
                    [row, trace.replace("actor=3", "actor=4")], [row.replace("pairs=0", "pairs=1"), trace]):
            with self.assertRaises(ValueError):
                check_word_requests(name, bad)

    def test_program_conditionals_use_evaluated_edges_and_match_dispatch(self):
        from test_room_text import trace_masks
        from record_native_run import ConditionalCoverage, join_procedures, trace_members
        from render_native_status_images import procedure_states

        code = [dict(code_offset=pc, opcode=op) for pc, op in
                ((0, 0x30), (1, -1), (2, 0x11), (6, 0x12), (10, 0x31))]

        def mask(tail):
            return trace_masks(0, code, [b"room_trace 0 21 00000030"+tail], conditions=True)

        first = mask(b"400002118000061200000a31")
        self.assertTrue(first.endswith("mask=0f edges=09"))
        other = mask(b"8000021100000a31")
        self.assertTrue(other.endswith("mask=0b edges=02"))
        both = mask(b"c000021100000a31")
        self.assertTrue(both.endswith("mask=0b edges=03"))
        for bad in (b"00000211", b"40000631", b"80000a31", b"80000111", b"8000021180000211"):
            with self.assertRaises(ValueError):
                mask(bad)
        for layout in ("02", "86", "", "0600", "gg"):
            with self.assertRaises(ValueError):
                ConditionalCoverage(layout, 4, 2)
        for raw in ("", " edges=04", " edges=00", " edges=02", " edges=49", " edges=0900"):
            with self.assertRaises(ValueError):
                trace_members([first.replace(" edges=09", raw)], "Toro", 0, 1, 4,
                              decisions=ConditionalCoverage("06", 4, 2))
        decisions = ConditionalCoverage("06", 4, 2)
        for observed in (first, other, other):
            trace_members([observed], "Toro", 0, 1, 4, decisions=decisions)
        self.assertEqual(list(decisions.edges), [3, 2])
        result = join_procedures([3076], 4, 15, 11, 0, 0, [0], [0]*len(ROUTE_PROFILES), decisions)
        self.assertEqual(result["decisions"], ["32"])
        self.assertEqual(len(result["procedures"]), 9)
        self.assertEqual(procedure_states(result["procedures"], 9), "A")
        with self.assertRaises(ValueError):
            decisions.procedures([3074, 1026])  # Second jump reported at the procedure header.
        with self.assertRaises(ValueError):
            decisions.procedures([3075])

    def test_map_dispatch_to_instruction_ordinals(self):
        from test_room_text import trace_masks
        from record_native_run import join_procedures, trace_members

        code = [dict(code_offset=pc, opcode=op) for pc, op in ((0, 0x30), (2, -1), (6, 0x31))]
        traces = [f"room_trace 0 {i} 0000003000000631".encode() for i in range(6)]
        mask = trace_masks(0, code, traces)
        self.assertEqual(trace_members([mask], "Toro", 0, 6, 2), 3)
        for wrong in (b"00000030", b"00000200", b"00000630", b"0000063", b"00000A30"):
            with self.assertRaises(ValueError):
                trace_masks(0, code, [traces[0][:-8]+wrong, *traces[1:]])
        for bad in ([mask]*2, [mask.replace("seen=2", "seen=1")], [mask.replace("03", "05")],
                    [mask.replace("actor=0", "actor=1")], [mask.replace("reports=6", "reports=5")]):
            with self.assertRaises(ValueError):
                trace_members(bad, "Toro", 0, 6, 2)
        # One shared site, one extra on the return visit and a procedure outside this loader.
        self.assertEqual(join_procedures([3075, 1], 4, 3, 6, 0, 0, [0, 0]), "0c03c030000001")
        self.assertEqual(join_procedures([3075, 1], 4, 1, 2, 5, 0, [0, 0]), "1c03c030000001")
        for size, first, later in ((5, 3, 6), (4, 8, 0), (4, 0, 8), (4, 16, 0)):
            with self.assertRaises(ValueError):
                join_procedures([3075, 1], size, first, later, 0, 0, [0, 0])

        for broken in (8, 16):
            with self.assertRaises(ValueError):
                join_procedures([3075, 1], 4, 0, 0, broken, 0, [0, 0])
        single = trace_masks(0, code, [b"room_trace 0 21 00000631"], conditions=True)
        self.assertEqual(trace_members([single], "Toro", 0, 1, 2), 2)
        with self.assertRaises(ValueError):
            trace_masks(0, code, [traces[0]], conditions=True)

    def test_control_traces_check_the_selector_loop_and_both_exits(self):
        from test_room_text import trace_masks
        from record_native_run import trace_members

        # The second and third choices are separated by the actual draw count
        # in the transcript. The bit sets alone cannot distinguish the two.
        sites = ((13, 0x11), (23, 0xf6), (31, 0x23), (33, 0x11),
                 (44, 0x31), (45, 0x21), (57, 0x21), (68, 0x31))
        code = [dict(code_offset=0x2676+pos, opcode=op) for pos, op in sites]

        def record(profile, visits):
            path = "".join(f"{(mark << 30) | ((0x2676+pos) << 8) | op:08x}"
                           for mark, (pos, op) in zip(visits, sites, strict=True) if mark is not None)
            raw = f"room_trace 4 {profile} {path}".encode()
            return trace_masks(4, code, [raw], conditions=True, check_returns=True,
                               retry=None if profile == 21 else profile)

        first = [1, 0, 1, 1, 0, None, None, None]
        later = [1, 0, 1, 3, 0, 2, None, None]
        backup = [3, 0, 1, 2, None, 2, 1, 0]
        for profile, visits, mask in ((21, first, 31), (46, later, 63), (47, later, 63), (48, backup, 239)):
            row = record(profile, visits)
            self.assertEqual(trace_members([row], "Kaeru", 4, profile if profile != 21 else 1,
                                           8, retry=profile != 21), mask)
            for i, visit in enumerate(visits):
                changed = list(visits)
                if visit is None:
                    changed[i] = 0 if i in (4, 7) else 1
                else:
                    changed[i] = None if not visit else 1 if visit != 1 else 2
                with self.assertRaises(ValueError):
                    record(profile, changed)
        for profile, visits in ((21, later), (46, first), (47, backup), (48, later), (45, first)):
            with self.assertRaises(ValueError):
                record(profile, visits)

    def test_vocabulary_replacements_are_separate_from_first_attempts(self):
        from native_verification import TOPIC_STATES, check_roster_commands
        from record_native_run import roster_sources

        a, b = ("game-toro-roster-"+mode for mode in ("sweep", "revisit"))
        early = {p+"retry": 1 for p in TOPIC_STATES[:6]}
        later = {"roles_retry": 1}
        results = {a: {"observations": early}, b: {"observations": later}}
        lines = {a: ["direct_commands actor=0 reports=6 total=5 seen=2 mask=03"],
                 b: ["direct_commands actor=0 reports=11 total=5 seen=2 mask=14"]}
        lines[a].extend(f"roster_commands actor=0 profile={i} total=5 seen=2 mask=06" for i in range(6))
        lines[b].append("roster_commands actor=0 profile=6 total=5 seen=1 mask=08")
        for name in (a, "game-inu-roster-revisit"):
            with self.assertRaises(ValueError):
                roster_sources(results, lines, [1026, 1027], a, name, 5, None)
        start, revisit, flags = roster_sources(results, lines, [1026, 1027], a, b, 5, None)
        self.assertEqual((start, revisit, flags), (7, 28, "0fd1fe"))
        self.assertEqual((early["direct_commands"], early["replaced_commands"], early["overlap_commands"]),
                         (2, 2, 1))
        self.assertEqual((later["direct_commands"], later["replaced_commands"], later["overlap_commands"]),
                         (2, 1, 0))

        packed = f"{(1026 | (2 << 12) | (1 << 22)):09x}{(1027 | (3 << 12) | (3 << 22)):09x}"
        def check(left=early, right=later, cells=flags):
            return check_roster_commands("Toro", left, right, packed, 9, cells)
        self.assertEqual(check(), (3, 3))
        for cells in (None, "", flags[:-1], flags+"000", "0fz1fe", "2fd1fe", "0ff1fe", "001102"):
            with self.assertRaises(ValueError):
                check(cells=cells)
        for key in ("overlap_commands", "replacement_commands", "direct_commands", "roster_commands"):
            with self.assertRaises(ValueError):
                check(left=early | {key: 0})
        for invalid in (None, True, 0, "1", -1):
            with self.assertRaises(ValueError):
                check(left=early | {"after_lessons_retry": invalid})
        for key in ("roles_retry", "roles_replacement_commands", "replaced_commands"):
            with self.assertRaises(ValueError):
                check(right=later | {key: False})

    def test_vocabulary_trace_owner_order_and_repetition(self):
        from record_native_run import roster_records, trace_members

        records = [f"roster_commands actor=3 profile={i} total=3 seen=2 mask=06" for i in range(6)]
        owner = "game-inu-roster-sweep"
        self.assertEqual(roster_records(owner, records), records)
        self.assertEqual(roster_records("game-usagi-roster-sweep", []), [])
        self.assertEqual(trace_members(records[:1], "Inu", 3, 0, 3, roster=True), 6)
        for group in (records[:-1], records[::-1], records+records[:1], [records[0]]*6):
            with self.assertRaises(ValueError):
                roster_records(owner, group)
        for name in ("game-usagi-roster-sweep", "game-actor-script-index", "game-toro-roster-sweep",
                     "game-inu-roster-revisit", "game-topic-conditions"):
            with self.assertRaises(ValueError):
                roster_records(name, records)
        for options in (dict(route=True), dict(retry=True), dict(roster=True, retry=True)):
            with self.assertRaises(ValueError):
                trace_members(records[:1], "Inu", 3, 0, 3, **options)

    def test_selection_sources_can_overlap_without_inflating_command_totals(self):
        from record_native_run import selection_masks
        combined, choices, counts = selection_masks("Kaeru", [1027, 1026, 1025], [3, 14, 6, 20])
        self.assertEqual(choices, "fa0")
        self.assertEqual(combined, 31)
        self.assertEqual(counts, dict(direct_commands=2, retry_commands=4, second_commands=3,
                                      third_commands=2, backup_commands=2, shared_commands=1, condition_commands=5))
        with self.assertRaises(ValueError):
            selection_masks("Kaeru", [1027, 1026], [3, 14, 6, 32])

    def test_no_replacement_without_the_matching_companion(self):
        from record_native_run import selection_records, trace_members
        name = "game-topic-conditions"
        row = "retry_commands actor=4 profile=47 total=3 seen=2 mask=05"
        self.assertEqual(trace_members([row], "Kaeru", 4, 47, 3, retry=True), 5)
        for kw in ({}, dict(route=True), dict(route=True, retry=True)):
            with self.assertRaises(ValueError):
                trace_members([row], "Kaeru", 4, 47, 3, **kw)
        for rows in ([row], [row]*11, [row]*12, []):
            with self.assertRaises(ValueError):
                selection_records(name, rows)
        with self.assertRaises(ValueError):
            selection_records("game-kaeru-lesson-categories", [row])

    @staticmethod
    def controlled_exits():
        rows, fields = [], {}
        for actor, rank, count in ((0, 914, 30), (0, 938, 17), (1, 186, 3)):
            start = f"Starting lookup actor {actor} rank {rank} words {count}"
            rows += [start+" reset 0 direct 0 declines 1 accepted 1 returned 1",
                     start+" reset 1 direct 1 declines 0 accepted 1 returned 1"]
            fields[f"lookup_repeat_{actor}_{rank}_0"] = 0
            fields[f"lookup_repeat_{actor}_{rank}_1"] = 1
        ordered = [(253, 253), (249, 249), (374, 373), (371, 370),
                   (368, 367), (367, 366), (366, 365), (354, 353)]
        for lesson in (14, 34):
            for bit, (rank, slot) in enumerate(ordered):
                for mode, counts in enumerate(("2 accepted 1 backup 0", "3 accepted 0 backup 1",
                                               "2 accepted 1 backup 0")):
                    rows.append(f"Restored Inu final partner {lesson} bit {bit} mode {mode} rank {rank} "
                                f"slot {slot} declines {counts} returned 1")
                    fields[f"lookup_third_{lesson}_{rank}_{mode}"] = int(mode == 1)
        return rows, fields

    def test_decision_controls_are_separate_from_combined_traces(self):
        from unittest.mock import patch
        from native_verification import (TOPIC_CONDITION_LAYOUTS, checked_condition_order,
                                         topic_condition_groups)
        # Three topics in a different order from their procedure numbers.
        actor, key = "Toro", "game-actor-script-index"
        record = {"decisions": ["203", "3", "12"], "returns": ["002", "000", "001"]}
        reviews = {"Toro": ((0, 0, 50, "H"), (1, 0, 4, "W"), (1, 1, 9, "skipped"), (2, 0, 40, "H"))}
        with patch("native_verification.TOPIC_CONDITIONS", reviews), \
                patch("native_verification.imported_contact_results", return_value=True) as history, \
                patch("native_verification.lookup_controls", return_value=True) as stock:
            with self.assertRaises(ValueError):
                checked_condition_order(actor, record, "0"*64)
            fields = checked_condition_order(actor, record, TOPIC_CONDITION_LAYOUTS[actor])
            obs = {"toro_choice_"+name: value for name, value in fields.items()}
            tests, maps = {key: {"observations": obs}}, {actor: record}
            self.assertEqual(topic_condition_groups({}, maps, current=False), {})
            self.assertEqual(topic_condition_groups(tests, maps)[actor]["marks"], "H2W033")
            # A measured second direction replaces the separate word control.
            paired = dict(record, decisions=["303", "3", "12"])
            with self.assertRaises(ValueError):
                topic_condition_groups(tests, {actor: paired})
            updated = checked_condition_order(actor, paired, TOPIC_CONDITION_LAYOUTS[actor])
            fresh = {key: {"observations": {"toro_choice_"+k: v for k, v in updated.items()}}}
            self.assertEqual(topic_condition_groups(fresh, {actor: paired})[actor]["marks"], "H23033")
            history.return_value = {}
            self.assertEqual(topic_condition_groups(tests, maps)[actor]["marks"], "12W033")
            stock.return_value = {}
            self.assertEqual(topic_condition_groups(tests, maps)[actor]["marks"], "122033")
            for field in obs:
                value = obs[field]
                for bad in (None, True, value+1):
                    obs[field] = bad
                    with self.assertRaises(ValueError):
                        topic_condition_groups(tests, maps)
                obs[field] = value
            record["decisions"][0] = "023"
            with self.assertRaises(ValueError):
                topic_condition_groups(tests, maps)
            record["decisions"][0] = "3"
            with self.assertRaises(ValueError):
                topic_condition_groups(tests, maps)

    def test_return_groups_keep_the_second_decline_with_its_own_control(self):
        from unittest.mock import patch
        from native_verification import topic_exit_groups
        pairs = {"Toro": [914, 938], "Robo": [186, 252],
                 "Inu": [253, 249, 374, 371, 368, 367, 366, 354]}
        maps = {actor: {"returns": ["00000d"]*(max(ranks)+1)} for actor, ranks in pairs.items()}
        for actor, ranks in pairs.items():
            for rank in ranks:
                maps[actor]["returns"][rank] = "00000e"
        maps["Robo"]["returns"][252] = "00000f01a"
        with patch("native_verification.imported_contact_results", return_value=True), \
                patch("native_verification.lookup_controls", return_value=True):
            result = topic_exit_groups({}, maps)
            self.assertEqual(result["Toro"].count("W"), 2)
            maps["Toro"]["returns"][914] = "00000f"
            observed = topic_exit_groups({}, maps)["Toro"]
            self.assertEqual((observed[914], observed[938], observed.count("W")), ("D", "W", 1))
            self.assertTrue(result["Robo"].endswith("DH"))
            self.assertEqual(result["Robo"][186], "W")
            self.assertEqual(result["Inu"].count("H"), 8)
            maps["Inu"]["returns"][374] = "00000f"
            self.assertEqual(topic_exit_groups({}, maps)["Inu"][374], "D")
            maps["Inu"]["returns"][374] = "00000d"
            with self.assertRaises(ValueError):
                topic_exit_groups({}, maps)
        self.assertTrue(topic_exit_groups({}, maps, current=False)["Robo"].endswith("D-"))
        self.assertEqual(topic_exit_groups({}, {"Inu": {}}), {})

    def test_isolated_lookups_keep_their_own_transcript(self):
        from native_verification import lookup_controls
        from record_native_run import lookup_measurements
        from render_native_coverage import inu_backup_controls
        rows, fields = self.controlled_exits()
        name = "game-topic-conditions"
        entry = dict(state="passed", observations=fields, programs=["room-talk-state-tests.exe"],
                     scripts=["test_room_text.py"])
        log = "\n".join(rows)
        self.assertEqual(lookup_measurements(log), fields)
        self.assertEqual(lookup_controls({name: entry}), fields)
        self.assertEqual(inu_backup_controls({name: entry}), 16)
        with self.assertRaises(ValueError):
            inu_backup_controls({name: dict(entry, observations={k: v for k, v in fields.items()
                                                                if not k.startswith("lookup_third_14_")})})
        self.assertEqual(len(fields), 54)
        for i, row in enumerate(rows):
            for new in ("", row+"\n"+row, rows[i-1], row[:-1]+"0"):
                with self.assertRaises(ValueError):
                    lookup_measurements(log.replace(row, new))
        for key in fields:
            for replacement in (None, not fields[key], bool(fields[key]), 1-fields[key]):
                with self.assertRaises(ValueError):
                    lookup_controls({name: dict(entry, observations={**fields, key: replacement})})
        missing = dict(entry, observations={})
        self.assertFalse(lookup_controls({name: missing}, current=False))
        self.assertEqual(inu_backup_controls({name: missing}), 0)
        for bad in ({"other": entry}, {name: missing}, {name: dict(entry, programs=[])},
                    {name: dict(entry, scripts=[])}, {name: dict(entry, state="failed")}):
            with self.assertRaises(ValueError):
                lookup_controls(bad)

    def test_contact_endings_keep_selector_and_word_controls_separate(self):
        from native_verification import CONTACT_ENDINGS, contact_endings
        main, words = "game-topic-conditions", "game-roster-history"
        live = dict(direct=705, second_choices=1645, third_choices=6, backup_returns=4)
        control = dict(controlled_questions=15)
        for actor, (counts, pc) in CONTACT_ENDINGS.items():
            live.update({f"draw_exit_{actor.lower()}_{i}": value for i, value in enumerate(counts)})
            control.update({f"probe_reply_{actor.lower()}_{row}": pc for row in (1, 163, 600)})

        def passed(obs):
            return dict(observations=obs, state="passed", programs=["room-talk-state-tests.exe"],
                        scripts=["test_room_text.py"])

        tests = {main: passed(live), words: passed(control)}
        prior = {"game-toro-invitation-answers": passed(dict(ending_choices=3))}
        self.assertEqual(contact_endings(prior, current=False), {})
        self.assertEqual(contact_endings({**tests, **prior}), CONTACT_ENDINGS)
        self.assertEqual(list(contact_endings(tests)), ["Toro", "Robo", "Usagi", "Inu", "Kaeru"])
        self.assertEqual(contact_endings({main: tests[main]}), {})
        self.assertEqual(contact_endings({words: tests[words]}), {})
        self.assertEqual(contact_endings({main: passed({}), words: passed({})}, current=False), {})
        for name, row in tests.items():
            for field, value in row["observations"].items():
                for wrong in (value + 1, bool(value), None):
                    less = row["observations"].copy()
                    if wrong is None:
                        del less[field]
                    else:
                        less[field] = wrong
                    with self.assertRaises(ValueError):
                        contact_endings({**tests, name: passed(less)})
            for field, value in [("programs", []), ("scripts", []), ("state", "failed")]:
                with self.assertRaises(ValueError):
                    contact_endings({**tests, name: {**row, field: value}})
            with self.assertRaises(ValueError):
                contact_endings({**tests, "foreign-copy": row})
        with self.assertRaises(ValueError):
            contact_endings({main: passed(control), words: passed(live)})
        with self.assertRaises(ValueError):
            contact_endings({main: passed(dict(live, draw_exit_inu_3=1, draw_exit_kaeru_3=0)), words: tests[words]})

    def test_calendar_and_dictionary_controls(self):
        # A retry cannot count towards the command map. A callback from a
        # different row cannot establish Robo's learned relationship.
        rows = ["topic_condition actor=0 rank=26 state=0 paths=131 direct=0 errors=0",
                "topic_condition actor=0 rank=26 state=1 paths=51 direct=51 errors=0",
                "topic_condition actor=1 rank=272 state=0 paths=37 direct=0 errors=0",
                "robo_catalog row=43 visits=17 answers=22",
                "topic_condition actor=1 rank=272 state=1 paths=33 direct=33 errors=0",
                "topic_condition actor=2 rank=4 state=1 paths=27 direct=27 errors=0",
                "topic_condition actor=3 rank=479 state=4 paths=31 direct=0 errors=0",
                "topic_condition actor=3 rank=479 state=5 paths=68 direct=68 errors=0",
                "topic_condition actor=4 rank=4 state=0 paths=85 direct=0 errors=0",
                "topic_condition actor=4 rank=4 state=1 paths=76 direct=76 errors=0"]
        for month in (6, 7, 9, 10, 11, 12, 2, 3):
            summer = [(409, 51), (412, 26), (417, 21), (418, 32), (421, 32), (427, 21)]
            for rank, paths in (summer if 6 <= month <= 10 else [(419, 21), (420, 21)]):
                hits = paths if month in (2, 7, 9, 12) else 0
                rows.append(f"topic_condition actor=4 rank={rank} state={month} "
                            f"paths={hits or 85} direct={hits} errors=0")
        for i, row in enumerate(rows):
            if row.startswith("topic_condition"):
                paths = int(row.split("paths=")[1].split()[0])
                retries = paths if "direct=0 " in row else 0
                rows[i] += f" accepted={paths} retries={retries} declines={retries} fallback=0"
        rows[10:10] = [
            "topic_retry actor=4 month=6 first=417 second=412 last=0 declines=2 accepted=1 fallback=0 returned=1",
            "topic_retry actor=4 month=6 first=417 second=412 last=409 declines=3 accepted=0 fallback=1 returned=1"]
        rows[6:6] = [
            "topic_retry actor=3 partner=14 first=479 second=261 last=0 declines=2 accepted=1 fallback=0 returned=1",
            "topic_retry actor=3 partner=34 first=479 second=261 last=0 declines=2 accepted=1 fallback=0 returned=1"]
        rows[5:5] = [
            "topic_repeat actor=2 history=490 flags=448 first=236 second=0 declines=1 accepted=1 returned=1",
            "topic_retry actor=2 history=490 first=236 second=235 last=0 declines=2 accepted=1 fallback=0 returned=1",
            "topic_retry actor=2 history=490 first=236 second=235 last=234 declines=3 accepted=0 fallback=1 returned=1"]
        rows[2:2] = [
            "topic_retry actor=1 day=1 first=268 second=267 last=0 declines=2 accepted=1 fallback=0 returned=1",
            "topic_retry actor=1 day=1 first=268 second=267 last=266 declines=3 accepted=0 fallback=1 returned=1"]
        rows[:0] = [
            "topic_retry actor=0 day=1 first=847 second=846 last=0 declines=2 accepted=1 fallback=0 returned=1",
            "topic_retry actor=0 day=1 first=847 second=846 last=26 declines=3 accepted=0 fallback=1 returned=1"]
        controls, extra = self.controlled_exits()
        log = "\n".join(rows+controls)
        name = "game-topic-conditions"
        expected = ((51, 131, 1, 1), (33, 37, 1, 1), (27, 1, 1, 1), (68, 31, 2, 0), (526, 1445, 1, 1))
        names = ("toro", "robo", "usagi", "inu", "kaeru")
        endings = {f"draw_exit_{who}_{i}": count for who, row in zip(names, expected, strict=True)
                   for i, count in enumerate(row)}
        self.assertEqual(measurements(name, log), dict(
            cases=41, paths=2349, direct=705, controls=1644, entries=13, catalog_visits=17,
            second_choices=1645, third_choices=6, backup_returns=4, retry_draws=1665,
            declined_topics=1669, returned_contacts=2360, **endings, **extra))
        for bad in (log+"\n"+rows[0], log.replace("row=43", "row=42"), log.replace("direct=0", "direct=1", 1),
                    log.replace("state=5", "state=4"), log.replace("state=7", "state=6"), log[:-1],
                    log.replace("accepted=37", "accepted=36"), log.replace("retries=85", "retries=0", 1),
                    log.replace("declines=2 ", "declines=3 "), log.replace("fallback=1", "fallback=0"),
                    log.replace("first=847", "first=846"), log.replace("second=846", "second=26"),
                    log.replace("last=26 ", "last=27 "), log.replace("day=1 ", "day=2 "),
                    log.replace(rows[0], ""), log.replace(rows[1], rows[0]),
                    log.replace("second=267", "second=268"), log.replace("last=266", "last=260"),
                    log.replace("flags=448", "flags=0"), log.replace("history=490", "history=489"),
                    log.replace("second=235", "second=234"), log.replace(rows[9], ""),
                    log.replace("partner=14", "partner=34"), log.replace("second=261", "second=252"),
                    log.replace("partner=34", "history=490"), log.replace("first=479", "first=478"),
                    log.replace(rows[4], rows[0]), log.replace("last=409 ", "last=412 "),
                    log.replace("returned=1", "returned=0")):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    @patch("record_native_run.LETTER_ORDER", [hashlib.sha256(bytes(range(5))).hexdigest()]*5)
    def test_return_letters_bind_reader_sender_answer_and_reload(self):
        from native_verification import return_letters
        from record_native_run import letter_visits

        def example(reader, name):
            rows = []
            for sender in range(5):
                for live, mode in enumerate(("cold", "live")):
                    for choice in (1, 2):
                        rows.extend((f"Letter actor {reader} {mode} start=1 offer=1 options=2 accepted=2 "
                                     f"returned=1 activity=368 serial={live}->{live+1} untouched=1 staged=123",
                                     f"After letter reader {reader} sender {sender} mode {mode} choice {choice} "
                                     "hold 1 menu 0 release 0 changes 2 saves 0",
                                     f"Letter actor {reader} {mode} choice {choice} descriptor {sender} "
                                     "saved and cold-resumed without replay",
                                     f"Letter route reader {reader} sender {sender} mode {mode} choice {choice} "
                                     f"descriptor {sender} dispatches 401 saved 1 replay 0",
                                     f"{name} {mode} PASS"))
            sender = (reader+1) % 5
            place = (12, 19, 3, 16, 11)[reader]
            rows.insert(20*sender+2, f"Letter trip reader {reader} sender {sender} destination {place} "
                                     "activity 341 tracking 1 wide 1 tracking 1 return 367 home_tracking 1 home_wide 1")
            return rows

        tests = {}
        for reader, name in enumerate(("toro", "robo", "usagi", "inu", "kaeru")):
            key = f"game-{name}-room-letters"
            rows = example(reader, name)
            obs = letter_visits(key, "\n".join(rows))
            self.assertEqual(obs["letter_dispatches"], 20*401)
            self.assertEqual(obs["letter_paths"], 0xfffff)
            self.assertEqual(obs["letter_trip_sender"], (reader+1) % 5)
            self.assertEqual((obs["letter_trip_away"], obs["letter_trip_home"]), (341, 367))
            moved = rows[:]
            pos = ((reader+1) % 5)*20+2
            moved.insert(pos+1, moved.pop(pos))
            with self.assertRaises(ValueError):
                letter_visits(key, "\n".join(moved))
            programs = ["post-profile-tests.exe"] + ([] if reader else ["room-contact-tests.exe"])
            tests[key] = {"programs": programs, "scripts": ["test_room_continuity.py"], "state": "passed",
                          "observations": {**obs, "route_profile": 61, "route_commands": 10, "additional_commands": 1}}
            for broken in (rows[:-1], rows + rows[-5:], rows[5:]+rows[:5], rows[:5]*20):
                with self.assertRaises(ValueError):
                    letter_visits(key, "\n".join(broken))
            for token in ("Letter trip", "destination ", "activity 341", "tracking 1", "wide 1", "return 367",
                          "home_tracking", "home_wide", "After letter reader", "hold 1", "menu 0", "release 0", "changes 2", "saves 0",
                          "start=1", "options=2", "accepted=2", "untouched=1", "returned=1", "serial=1->2",
                          "sender 4", "live choice 2", "descriptor 3", "dispatches 401", "saved 1", "replay 0", "PASS"):
                with self.assertRaises(ValueError):
                    letter_visits(key, "\n".join(rows).replace(token, "-", 1))
            # The same wrong page on all four visits should still be rejected.
            with self.assertRaises(ValueError):
                letter_visits(key, "\n".join(rows).replace("descriptor 2", "descriptor 6"))

        self.assertEqual(len(return_letters(tests)), 5)
        self.assertEqual(return_letters({}, current=False), {})
        key = "game-toro-room-letters"
        archived = deepcopy(tests)
        for t in archived.values():
            for field in ("letter_trip_sender", "letter_trip_scene", "letter_trip_away", "letter_trip_home"):
                del t["observations"][field]
        self.assertNotIn("trip", return_letters(archived, current=False)["Toro"])
        self.assertEqual(return_letters(tests)["Toro"]["trip"]["scene"], 12)
        with self.assertRaises(ValueError):
            return_letters(archived)
        for t in archived.values():
            obs = t["observations"]
            for field in ("letter_camera_paths", "letter_camera_changes", "letter_camera_writes"):
                del obs[field]
        self.assertNotIn("camera", return_letters(archived, current=False)["Toro"])
        self.assertEqual(return_letters(tests)["Toro"]["camera"], 0xfffff)
        with self.assertRaises(ValueError):
            return_letters(archived)
        for field in ("letter_camera_paths", "letter_camera_changes", "letter_camera_writes"):
            mixed = deepcopy(tests)
            del mixed[key]["observations"][field]
            with self.assertRaises(ValueError):
                return_letters(mixed, current=False)
            with self.assertRaises(ValueError):
                return_letters(mixed)
        old = {key: {**tests[key], "observations": {}}}
        self.assertEqual(return_letters(old, current=False), {})
        with self.assertRaises(ValueError):
            return_letters(old)
        for field in tests[key]["observations"]:
            for bad in (None, True, -1):
                damaged = deepcopy(tests)
                damaged[key]["observations"][field] = bad
                with self.assertRaises(ValueError):
                    return_letters(damaged)
        with self.assertRaises(ValueError):
            return_letters({key: {**tests[key], "scripts": ["test_room_friends_menu.py"]}})
        self.assertEqual(return_letters({key: {**tests[key], "state": "failed"}}), {})

    def test_visit_profiles_match_each_branch_and_preserve_distinct_pcs(self):
        from native_verification import route_tests
        from record_native_run import join_procedures, route_map, trace_members
        from test_room_text import trace_masks
        from render_native_status_images import procedure_states

        code = [dict(code_offset=pc, opcode=op) for pc, op in
                ((0, 0x30), (2, -1), (6, 0x31), (7, 0x30), (12, 0x31))]
        logs, results = {}, {}
        cases = list(route_tests("toro"))
        self.assertEqual(sorted(case[2] for case in cases), [*range(25, 37), 38, 39, 40, 41, 42, 43, 44, 45, 61, 64, 65])
        for group, name, profile, programs, script in cases:
            # One shared instruction, plus different replies on two visits.
            tail = {25: "00000631", 27: "00000730", 31: "00000c31"}.get(profile, "")
            row = f"room_trace 0 {profile} 00000030{tail}".encode()
            batch = [row] * {44: 19, 45: 7, 61: 20, 64: 2, 65: 3}.get(profile, 1)
            line = trace_masks(0, code, batch, route=profile)
            if profile in (44, 45, 61, 64, 65):
                self.assertEqual(programs, ["post-profile-tests.exe", "room-contact-tests.exe"])
                expected = "test_room_continuity.py" if profile == 61 else "test_room_friends_menu.py"
                if profile in (64, 65):
                    expected = "test_room_visitor_phone.py"
                self.assertEqual(script, expected)
                for bad in (batch[:-1], batch + [row], batch[:-1] + [row[:-8]],
                            batch[:-1] + [row.replace(b"trace 0 ", b"trace 1 ")]):
                    with self.assertRaises(ValueError):
                        trace_masks(0, code, bad, route=profile)
            logs[name] = [line]
            results[name] = {"observations": {}, "state": "passed", "programs": programs, "scripts": [script]}
            with self.assertRaises(ValueError):
                trace_masks(0, code, [row], route=profile + 1)
            with self.assertRaises(ValueError):
                trace_masks(0, code, [row], route=profile, conditions=True)
            with self.assertRaises(ValueError):
                trace_members([line], "Toro", 1, profile, 4, route=True)
            with self.assertRaises(ValueError):
                trace_members([line], "Toro", 0, profile, 4)
        masks = route_map(results, logs, "Toro", 0, 4, 3)
        self.assertEqual(masks, [3, 5, 1, 9, 1, 1, 1])
        self.assertEqual(sum(run["observations"]["additional_commands"] for run in results.values()), 2)
        self.assertEqual(results["game-toro-trip-series"]["observations"]["additional_commands"], 1)
        self.assertEqual(results["game-toro-guest-topics"]["observations"]["additional_commands"], 0)
        packed = join_procedures([3074, 1026], 4, 3, 0, 0, 4, [0, 2], masks)
        self.assertEqual(int(packed[:9], 16) >> 28, 127)
        self.assertEqual(int(packed[9:], 16) >> 28, 10)
        self.assertEqual((int(packed[9:], 16) >> 26) & 3, 2)
        self.assertEqual(procedure_states(packed, 9), "AA")
        for broken in (masks[:-1], [3, 21, 1, 9, 1, 1, 1], [3, 5, 1, -1, 1, 1, 1],
                       [3, 5, 1, 9, 1, 16, 1], [3, 5, 1, 9, 1, 1, 16]):
            with self.assertRaises(ValueError):
                join_procedures([3074, 1026], 4, 3, 0, 0, 4, [0, 2], broken)
        with self.assertRaises(ValueError):
            join_procedures([3074, 2], 4, 3, 0, 0, 0, [0, 0], masks)
        with self.assertRaises(ValueError):
            procedure_states(packed[:-1], 9)
        from native_verification import route_observations
        legacy = {key: result for key, result in results.items() if "-visitor-phone" not in key}
        self.assertEqual(len(list(route_observations(legacy, "toro", phones=False))), 21)
        with self.assertRaises(ValueError):
            list(route_observations(legacy, "toro"))
        letter = "game-toro-room-letters"
        self.assertEqual(results[letter]["observations"]["route_profile"], 61)
        prior = {name: result for name, result in results.items() if name != letter}
        self.assertEqual(len(list(route_observations(prior, "toro", letters=False))), 20)
        with self.assertRaises(ValueError):
            route_map(prior, logs, "Toro", 0, 4, 3)
        with self.assertRaises(ValueError):
            route_map(results, {**logs, letter: logs["game-toro-guest-lessons"]}, "Toro", 0, 4, 3)
        earlier = {name: result for name, result in results.items() if not name.endswith(("visitors", "guest-lessons"))}
        self.assertEqual(len(list(route_observations(earlier, "toro", visitors=False))), 18)
        with self.assertRaises(ValueError):
            route_map(earlier, logs, "Toro", 0, 4, 3)
        meetings, questions = "game-toro-friends-menu", "game-toro-first-questions"
        for profile, case, other in ((42, meetings, questions), (43, questions, meetings)):
            self.assertEqual(results[case]["observations"]["route_profile"], profile)
            self.assertEqual(results[case]["scripts"], ["test_room_friends_menu.py"])
            with self.assertRaises(ValueError):
                route_map(results, {**logs, case: logs[other]}, "Toro", 0, 4, 3)
        former = {name: result for name, result in results.items() if name not in (meetings, questions)}
        self.assertEqual(len(list(route_observations(former, "toro", friends=False))), 16)
        with self.assertRaises(ValueError):
            route_map(former, logs, "Toro", 0, 4, 3)
        gifts = "game-toro-outing-gifts"
        self.assertEqual(results[gifts]["observations"]["route_profile"], 41)
        self.assertEqual(results[gifts]["scripts"], ["test_room_outing_gifts.py"])
        self.assertEqual(results[gifts]["programs"],
                         ["post-profile-tests.exe", "room-talk-state-tests.exe", "room-contact-tests.exe"])
        before_gifts = {name: result for name, result in results.items() if name != gifts}
        self.assertEqual(len(list(route_observations(before_gifts, "toro", gifts=False))), 15)
        with self.assertRaises(ValueError):
            route_map(before_gifts, logs, "Toro", 0, 4, 3)
        with self.assertRaises(ValueError):
            route_map(results, {**logs, gifts: logs["game-toro-trip-series"]}, "Toro", 0, 4, 3)
        answers = "game-toro-answers"
        self.assertEqual(results[answers]["observations"]["route_profile"], 40)
        self.assertEqual(results[answers]["observations"]["additional_commands"], 0)
        without = {name: result for name, result in results.items() if name != answers}
        self.assertEqual(len(list(route_observations(without, "toro", replies=False))), 14)
        with self.assertRaises(ValueError):
            route_map(without, logs, "Toro", 0, 4, 3)
        with self.assertRaises(ValueError):
            route_map(results, {**logs, answers: logs["game-toro-invitation-answers"]}, "Toro", 0, 4, 3)
        opening = "game-toro-earned-stay"
        self.assertEqual(results[opening]["programs"], ["post-profile-tests.exe"])
        self.assertEqual(results[opening]["scripts"], ["test_toro_earned_stay.py"])
        self.assertEqual(results[opening]["observations"]["route_profile"], 39)
        early = {name: result for name, result in results.items() if name != opening}
        self.assertEqual(len(list(route_observations(early, "toro", openings=False))), 13)
        with self.assertRaises(ValueError):
            route_map(early, logs, "Toro", 0, 4, 3)
        with self.assertRaises(ValueError):
            route_map(results, {**logs, opening: logs["game-toro-ending"]}, "Toro", 0, 4, 3)
        ending = "game-toro-ending"
        self.assertEqual(results[ending]["programs"], ["post-profile-tests.exe"])
        self.assertEqual(results[ending]["scripts"], ["test_toro_ending.py"])
        self.assertEqual(results[ending]["observations"]["route_profile"], 38)
        previous = {name: result for name, result in results.items() if name != ending}
        self.assertEqual(len(list(route_observations(previous, "toro", endings=False))), 12)
        with self.assertRaises(ValueError):
            route_map(previous, logs, "Toro", 0, 4, 3)
        with self.assertRaises(ValueError):
            route_map(results, {**logs, ending: logs["game-toro-rumors"]}, "Toro", 0, 4, 3)
        rumor = "game-toro-rumors"
        older = {name: result for name, result in results.items()
                 if result["observations"]["route_profile"] < 36}
        self.assertEqual(len(list(route_observations(older, "toro", decisions=False))), 11)
        with self.assertRaises(ValueError):
            list(route_observations(older, "toro"))
        self.assertEqual(results[rumor]["programs"],
                         ["post-profile-tests.exe", "room-talk-state-tests.exe", "room-contact-tests.exe"])
        self.assertEqual(results[rumor]["scripts"], ["test_room_rumors.py"])
        self.assertEqual(results[rumor]["observations"]["route_profile"], 36)
        with self.assertRaises(ValueError):
            route_map(results, {**logs, rumor: logs["game-toro-invitation-answers"]}, "Toro", 0, 4, 3)
        bad = "game-toro-home-offers"
        for fields in ({"programs": ["room-talk-state-tests.exe"]}, {"state": "failed"},
                       {"scripts": ["test_room_text.py"]}):
            census = {**results, bad: {**results[bad], **fields}}
            with self.assertRaises(ValueError):
                route_map(census, logs, "Toro", 0, 4, 3)
        for lines in ([], 2*logs[bad], logs["game-toro-sleep-replies"]):
            with self.assertRaises(ValueError):
                route_map(results, {**logs, bad: lines}, "Toro", 0, 4, 3)

    def test_guest_number_traces(self):
        from native_verification import phone_visits

        shared = {"phone_visits": 2, "phone_reloads": 2, "phone_lines": 40, "route_profile": 64,
                  "phone_shared": 1, "phone_withheld": 1, "route_commands": 250, "additional_commands": 21}
        revise = {"phone_visits": 3, "phone_reloads": 3, "phone_lines": 60, "route_profile": 65,
                  "phone_corrections": 1, "phone_empty": 2, "route_commands": 300, "additional_commands": 0}
        key = "game-toro-visitor-phone"
        run = {"state": "passed", "programs": ["post-profile-tests.exe", "room-contact-tests.exe"],
               "scripts": ["test_room_visitor_phone.py"]}
        tests = {key: {**run, "observations": shared}, key+"-revise": {**run, "observations": revise}}
        self.assertEqual(phone_visits(tests), {"Toro": [(2, 250, 21), (3, 300, 0)]})
        for name, result in tests.items():
            saved = result["observations"]
            for field, value in saved.items():
                for wrong in (None, float(value), -1):
                    result["observations"] = {**saved, field: wrong}
                    with self.assertRaises(ValueError):
                        phone_visits(tests, current=False)
            result["observations"] = saved
            for bad in [{"scripts": ["test_room_friends_menu.py"]}, {"programs": ["post-profile-tests.exe"]},
                        {"observations": {**saved, "additional_commands": 9999}}]:
                with self.assertRaises(ValueError):
                    phone_visits({**tests, name: {**result, **bad}})
        prior = {key: {**run, "observations": {"phone_visits": 2, "phone_reloads": 2}}}
        self.assertEqual(phone_visits(prior, current=False), {})
        with self.assertRaises(ValueError):
            phone_visits(prior)

    def test_route_log_requires_the_matched_profile_and_separate_transcript(self):
        from native_code_inventory import read_script_index
        from record_native_run import DEFAULT_SLOT_CHECKS, ROOT, checked_trace
        prefix = "".join(f"KSC default slot {op} next byte, frame and child dispatch verified\n"
                         for op in DEFAULT_SLOT_CHECKS)
        name = "game-toro-invitation-answers"
        command = {"programs": ["room-talk-state-tests.exe"], "scripts": ["test_room_text.py"]}
        size = read_script_index(ROOT)["Toro"]["instructions"]
        line = f"route_commands actor=0 profile=30 total={size} seen=1 mask=01" + "00"*((size+7)//8-1)
        self.assertEqual(checked_trace(name, prefix + line + "\naccepted", command), "accepted")
        for raw in (line + "accepted", line.replace("30 total=", "31 total="), "", line + "\n" + line,
                    line.replace("seen=1", "seen=2")):
            with self.assertRaises(ValueError):
                checked_trace(name, prefix + raw, command)
        with self.assertRaises(ValueError):
            checked_trace("game-room-talk-roster", prefix + line, command)
        with self.assertRaises(ValueError):
            checked_trace(name, prefix + line, {**command, "programs": ["another.exe"]})

    def test_layout_reader_has_its_own_transcript(self):
        from native_code_inventory import ACTORS
        from record_native_run import checked_trace
        name = "game-actor-script-index"
        command = {"programs": ["room-talk-state-tests.exe"], "scripts": ["test_room_script_index.py"]}
        lines = [
            f"program_layout actor={i} ranges=1\n"
            f"{actor} scene inventory compared 133 positions. Player reachability is separate.\n"
            f"Script {actor} rows 1" for i, actor in enumerate(ACTORS)
        ]
        valid = "\n".join(lines)
        self.assertEqual(checked_trace(name, valid, command), valid)
        scene = lines[0].splitlines()[1] + "\n"
        for payload in (valid.replace(scene, ""), valid.replace(scene, scene * 2),
                        valid.replace("133 positions", "132 positions", 1),
                        valid.replace("Toro scene", "Inu scene", 1),
                        "\n".join(lines[1:]), "\n".join(reversed(lines)), valid + "\n" + lines[-1],
                        "KSC default slot 8\n"+valid, valid.replace("actor=1", "actor=3", 1)):
            with self.assertRaises(ValueError):
                checked_trace(name, payload, command)
        with self.assertRaises(ValueError):
            checked_trace(name, valid, {**command, "scripts": ["test_room_text.py"]})

    @staticmethod
    def returning_card_rows():
        return [f"card-retry sender={sender} recipient={peer} form={menu} previous={first} "
                f"first_reaction={read} replacement={last} next_reaction={end} visits=3,5 queues=0,0"
                for sender, peer in [(1, 0), (2, 1), (3, 2), (4, 3), (0, 4)]
                for menu, first, last in [(2, 1, 2), (2, 2, 1), (4, 1, 4), (4, 4, 1)]
                for read, end in [(1, 2), (2, 1)]]

    def test_returning_card_orders_each_pair_and_both_reactions(self):
        from record_native_run import repeated_forms
        rows = self.returning_card_rows()
        def parse(lines):
            return repeated_forms("\n".join(lines))
        self.assertEqual(parse(["other checks", *rows]), {
            "card_unread_pairs": 20, "card_replies_changed": 40,
            "card_birthday_reversals": 20, "card_relationship_reversals": 20})
        for i, row in enumerate(rows):
            for bad in ("", row + "\n" + row, rows[(i+8)%40], rows[i^1],
                        row.replace("3,5", "5,3"), row.replace("0,0", "0,1"),
                        row.replace("previous=", "previous=0"), row.replace("replacement=", "replacement=0")):
                with self.assertRaises(ValueError):
                    parse([*rows[:i], bad, *rows[i+1:]])

    def test_card_reports_require_both_mail_roles_and_all_five_programs(self):
        from native_verification import card_reports
        summary = {"question_reports": 55, "question_visits": 115, "mail_asks": 925, "mail_returns": 230,
                   "partner_topics": 182, "partner_reports": 20, "forgotten_cards": 20,
                   "card_unread_pairs": 20, "card_replies_changed": 40,
                   "card_birthday_reversals": 20, "card_relationship_reversals": 20}
        for actor in ("toro", "robo", "usagi", "inu", "kaeru"):
            for name in ("partner", "form_sender", "form_recipient", "deferred_sender", "deferred_recipient"):
                summary[f"{actor}_{name}_commands"] = 1
                summary[f"{actor}_{name}_additional"] = 0

        def check(obs, current=True, **kwargs):
            record = {"state": "passed", "observations": obs, "programs": ["room-talk-state-tests.exe"],
                      "scripts": ["test_room_text.py"], **kwargs}
            return card_reports({"game-room-talk-state": record}, current=current)

        self.assertEqual(len(check(summary)), 5)
        self.assertEqual(check(summary)["Robo"]["form_sender"], (1, 0))
        self.assertEqual(check(summary, state="failed"), {})
        self.assertEqual(check({}, current=False), {})
        with self.assertRaises(ValueError):
            check({})
        for key in summary:
            for bad in (None, True, -1):
                damaged = dict(summary)
                if bad is None:
                    del damaged[key]
                else:
                    damaged[key] = bad
                with self.assertRaises(ValueError):
                    check(damaged)
        with self.assertRaises(ValueError):
            check({**summary, "toro_form_sender_additional": 2})
        with self.assertRaises(ValueError):
            check(summary, programs=["room-contact-tests.exe"])

    def test_opening_gifts_bind_each_draw_to_both_adoptions_and_removal(self):
        import record_native_run as runner
        from native_verification import opening_presents

        def parse(rows):
            return runner.opening_draws("\n".join(rows))

        rows = self.example_gifts()
        with patch.object(runner, "OPENING_DRAW_DIGEST", hashlib.sha256(bytes(range(25))).hexdigest()):
            values = parse(rows)
            self.assertEqual(values["opening_gift_choices"], 25)
            self.assertEqual(values["inu_opening_lines"], 30)
            self.assertEqual(values["usagi_opening_paths"], 0xfffff)
            for bad in (rows[:-1], rows[1:], rows + rows[:1], rows[::-1], self.example_gifts(1),
                        [rows[1], rows[0], *rows[2:]], [*rows[:90], *rows[80:90], rows[-1]]):
                with self.assertRaises(ValueError):
                    parse(bad)
            for i, row in enumerate(rows[:-1]):
                for field in ("item", "letter", "draw", "discard", "lines", "kept", "diary"):
                    damaged = row.replace(f" {field} ", f" {field} 9")
                    with self.assertRaises(ValueError):
                        parse([*rows[:i], damaged, *rows[i+1:]])

        def verify(obs, current=True, **kwargs):
            record = {"state": "passed", "observations": obs, "programs": ["room-talk-state-tests.exe"],
                      "scripts": ["test_room_text.py"], **kwargs}
            return opening_presents({"game-room-talk-state": record}, current=current)

        for actor in ("toro", "robo", "usagi", "inu", "kaeru"):
            values[actor+"_arrival_gift_commands"] = 15
            values[actor+"_arrival_gift_additional"] = 3
        self.assertEqual(len(verify(values)), 5)
        self.assertEqual(verify(values)["Kaeru"]["commands"], 15)
        self.assertEqual(verify({}, current=False), {})
        self.assertEqual(verify(values, state="failed"), {})
        for key in values:
            for bad in (None, True, -1):
                damaged = dict(values)
                if bad is None:
                    del damaged[key]
                else:
                    damaged[key] = bad
                with self.assertRaises(ValueError):
                    verify(damaged, current=False)
        with self.assertRaises(ValueError):
            verify({})
        with self.assertRaises(ValueError):
            verify({**values, "toro_opening_paths": 0xeffff})
        with self.assertRaises(ValueError):
            verify({**values, "robo_arrival_gift_additional": 16})
        with self.assertRaises(ValueError):
            verify(values, scripts=["test_room_friends_menu.py"])

    def test_room_visits_keep_ten_programs_separate(self):
        from native_code_inventory import ACTORS, read_script_index
        from record_native_run import (DEFAULT_SLOT_CHECKS, PARTNER_TEST, ROOT, ConditionalCoverage,
                                       add_room_visits, checked_trace, room_test_traces)

        prefix = "".join(f"KSC default slot {op} next byte, frame and child dispatch verified\n"
                         for op in DEFAULT_SLOT_CHECKS)
        source = read_script_index(ROOT)
        command = {"programs": ["room-talk-state-tests.exe"], "scripts": ["test_room_text.py"]}
        lines = []
        for i, actor in enumerate(ACTORS):
            size = source[actor]["instructions"]
            mask = b"\x01" + bytes((size+7)//8 - 1)
            for p in (37, 56, 57, 58, 59, 60, 66, 67, 68, 69):
                lines.append(f"route_commands actor={i} profile={p} total={size} seen=1 mask={mask.hex()}")
        self.assertEqual(room_test_traces(lines), [lines[i:i+10] for i in range(0, 50, 10)])
        slots = {}
        def read(rows, runner=command):
            return checked_trace(PARTNER_TEST, prefix+"accepted\n"+"\n".join(rows), runner, slots=slots)
        self.assertEqual(read(lines), "accepted")
        self.assertEqual(slots, {"ksc_default_slot_8": 1, "ksc_default_slot_3": 1, "ksc_default_slot_0": 1})
        for rows in (lines[1:], lines + lines[:1], lines[::-1], [lines[0]]*50,
                     [lines[0], lines[2], lines[1], *lines[3:]], lines[:10]*5,
                     [*lines[:-1], lines[9]], [*lines, "roster_commands"], [*lines, "retry_commands"],
                     [lines[0].replace("=37 ", "=36 "), *lines[1:]], [*lines, "direct_commands"],
                     [*lines[:-1], lines[-1].replace("seen=1", "seen=2")]):
            with self.assertRaises(ValueError):
                read(rows)
        with self.assertRaises(ValueError):
            read(lines, {**command, "scripts": ["test_room_friends_menu.py"]})
        # Indices 0 and 2 have prior owners. Four forms overlap the pool
        # and one another. Index 1 is new to the pool, 3 to the sender and
        # 4 to the recipient of a deferred request. The gift overlaps all three.
        counts, groups = {}, [0, 0, 1, 0]
        edges = ConditionalCoverage("04", 5, 1)
        records = [f"route_commands actor=0 profile={p} total=5 seen=3 mask={mask} edges={outcome}"
                   for p, mask, outcome in ((37, "07", "02"), (56, "0e", "01"), (57, "07", "02"),
                                            (58, "0d", "01"), (59, "16", "01"), (60, "1a", "00"),
                                            (66, "16", "01"), (67, "1a", "00"), (68, "1a", "00"),
                                            (69, "16", "01"))]
        add_room_visits(counts, records, "Toro", 0, 5, 4, groups, edges)
        roles = ("partner", "form_sender", "form_recipient", "deferred_sender", "deferred_recipient",
                 "arrival_gift", "gift_first", "gift_second", "attention", "directed")
        self.assertEqual([counts[f"toro_{k}_commands"] for k in roles], [3]*10)
        self.assertEqual([counts[f"toro_{k}_additional"] for k in roles], [1, 1, 0, 0, 1, 0, 0, 0, 0, 0])
        self.assertEqual(groups, [31, 0, 1, 0])
        self.assertEqual(edges.edges, bytes([3]))
        with self.assertRaises(ValueError):
            add_room_visits({}, records, "Robo", 1, 5, 4, groups, edges)
        with self.assertRaises(ValueError):
            add_room_visits({}, [*records[:-2], records[-2][:-1]+"1", records[-1]], "Toro", 0, 5, 4, groups, edges)
        with self.assertRaises(ValueError):
            add_room_visits({}, [*records[:-1], records[-1][:-1]+"0"], "Toro", 0, 5, 4, groups, edges)

    def test_attention_tracks_the_second_region_sample(self):
        from native_verification import attention_contacts
        from record_native_run import attention_measurements
        from native_code_inventory import ACTORS
        rows = [f"Attention actor={actor} scene={scene} action={action} "
                "shown=32766 walk=13106 turn=19661 returned=14"
                for actor in range(5) for scene in (0, 12) for action in (0, 1)]
        inputs = "\n".join(rows)
        fields = {}
        case = {"state": "passed", "programs": ["room-talk-state-tests.exe"],
                "scripts": ["test_room_text.py"], "observations": fields}
        tests = {"game-room-talk-state": case}
        self.assertEqual(attention_contacts(tests, current=False), {})
        with self.assertRaises(ValueError):
            attention_contacts(tests)
        for incomplete in (rows[:-1], [rows[0]]+rows, rows[::-1], rows[:1]*len(rows)):
            with self.assertRaises(ValueError):
                attention_measurements("\n".join(incomplete))
        for pos, row in enumerate(rows):
            for bit in range(15):
                bad = row.replace("walk=13106 turn=19661", f"walk={13106 ^ 1<<bit} turn={19661 ^ 1<<bit}")
                with self.assertRaises(ValueError, msg=f"row {pos}, bit {bit}"):
                    attention_measurements(inputs.replace(row, bad))
        fields.update(attention_measurements(inputs))
        for actor in ACTORS:
            fields[actor.lower()+"_attention_commands"] = 3
            fields[actor.lower()+"_attention_additional"] = 0
        self.assertEqual(sum(map(len, attention_contacts(tests).values())), 20)
        for key in list(fields):
            old = fields.pop(key)
            with self.assertRaises(ValueError):
                attention_contacts(tests, current=False)
            for value in (float(old), True, -1, old+20):
                fields[key] = value
                with self.assertRaises(ValueError):
                    attention_contacts(tests)
            fields[key] = old

    @staticmethod
    def example_gift_replies(items):
        from native_code_inventory import ACTORS
        expected = {}
        rows = []
        for first in range(5):
            for history in ("new", "known", "alias", "renamed", "different", "absent", "single"):
                for answer in (1, 2):
                    for seat, actor in enumerate((first, (first+1) % 5)):
                        row, field = {"known": (601, 1), "alias": (602, 13), "renamed": (602, 0),
                                      "single": (601*seat, seat)}.get(history, (0, 0))
                        rows.append(f"Gift reply actor={actor} seat={seat} history={history} answer={answer} "
                                    f"match={row} field={field} visits={2 if row else 0} item={items[actor][seat]} "
                                    f"reaction={answer} returned=1")
                        key = f"{ACTORS[actor].lower()}_gift_reply_{seat}_{history}_"
                        expected.update({key+"row": row, key+"field": field, key+"visits": 2 if row else 0,
                                         key+"answers": 3})
        return rows, expected

    def test_wait_for_the_end_of_a_walk(self):
        from native_verification import posture_results
        from record_native_run import posture_measurements
        lines = []
        for pos in range(8):
            for target in (0, 1, 3, 7):
                for mood in (0, 5):
                    interrupt = int(pos not in (2, 6))
                    if pos in (2, 6) or (pos == 0 and target in (3, 7)):
                        value = -1
                    elif pos == 7:
                        value = 0 if target == 7 else 150 if mood else 146
                    elif not target or target == (3 if pos >= 3 else 1):
                        value = 0
                    else:
                        value = {1: 144, 3: 147 if target == 1 else 145, 4: 151, 5: 152}[pos]
                    lines.append(f"Posture choice current={pos} target={target} mood={mood} "
                                 f"result={value} interrupt={interrupt}")
        for actor, duration in enumerate((28, 13, 18, 22, 28)):
            for target in (3, 7):
                n = 1 if target == 3 else 2
                lines.append(f"Walk posture actor={actor} target={target} moving={duration} first=144 "
                             f"last={143+n} count={n} ready={target}")
        log = "\n".join(lines)
        result = posture_measurements(log)
        self.assertEqual(len(result), 82)
        case = {"state": "passed", "observations": {}, "programs": ["post-profile-tests.exe"], "scripts": []}
        tests = {"game-room-timed-actions": case}
        self.assertEqual({}, posture_results(tests, current=False))
        with self.assertRaises(ValueError):
            posture_results(tests)
        case["observations"] = result
        self.assertEqual(posture_results(tests), result)
        for tag, wrong in (("interrupt=0", "interrupt=1"), ("result=-1", "result=144"),
                           ("moving=28", "moving=29"), ("count=2", "count=1"), ("ready=7", "ready=3")):
            with self.assertRaises(ValueError):
                posture_measurements(log.replace(tag, wrong, 1))
        for changed in (lines[1:], lines[:-1], lines+[lines[0]], lines[::-1]):
            with self.assertRaises(ValueError):
                posture_measurements("\n".join(changed))
        for key in ("pose_0_3_0", "pose_3_7_0", "pose_7_3_5", "pose_2_interrupt", "inu_walk_to_3"):
            value = result.pop(key)
            with self.assertRaises(ValueError):
                posture_results(tests, current=False)
            for wrong in (bool(value), float(value), value+1):
                result[key] = wrong
                with self.assertRaises(ValueError):
                    posture_results(tests)
            result[key] = value

    def test_receipt_identity_and_both_gift_answers(self):
        from native_code_inventory import ACTORS
        from native_verification import gift_replies
        from record_native_run import gift_reply_measurements
        fields = {"gift_returns": 10, "gift_actors": 5, "moved_slots": 5, "gift_views": 12,
                  "nonzero_receipts": 2, "view_events": 24}
        record = {"state": "passed", "programs": ["room-talk-state-tests.exe"],
                  "scripts": ["test_room_text.py"], "observations": fields}
        tests = {"game-room-talk-state": record}
        items = ((113, 16), (100, 18), (114, 14), (111, 17), (98, 19))
        for actor, pair in zip(ACTORS, items, strict=True):
            for seat, name in enumerate(("first", "second")):
                key = f"{actor.lower()}_gift_{name}_"
                fields.update({key+"commands": 10, key+"additional": 4, key+"item": pair[seat],
                               key+"ticks": (232, 239)[seat]})
        self.assertEqual(gift_replies(tests, current=False), {})
        with self.assertRaises(ValueError):
            gift_replies(tests)
        rows, expected = self.example_gift_replies(items)
        for changed in (rows[:-1], rows + rows[:1], rows[::-1], [rows[1], *rows[1:]]):
            with self.assertRaises(ValueError):
                gift_reply_measurements("\n".join(changed))
        log = "\n".join(rows)
        for tag in ("match=602", "field=13", "visits=2", "reaction=1", "returned=1", "item=113"):
            with self.assertRaises(ValueError):
                gift_reply_measurements(log.replace(tag, tag.split("=")[0]+"=0", 1))
        readings = gift_reply_measurements(log)
        self.assertEqual(len(readings), 280)
        self.assertEqual(readings, expected)
        fields.update(readings)
        result = gift_replies(tests)
        for now in ACTORS:
            self.assertEqual(result[now][1]["alias"][:4], (602, 13, 2, 3))
            self.assertEqual(result[now][0]["renamed"][:4], (602, 0, 2, 3))
            self.assertEqual(result[now][1]["absent"][:4], (0, 0, 0, 3))
        for key in ("toro_gift_reply_0_alias_field", "robo_gift_reply_1_absent_visits",
                    "inu_gift_reply_1_single_row", "usagi_gift_reply_0_new_answers",
                    "kaeru_gift_reply_1_known_field"):
            saved = fields.pop(key)
            with self.assertRaises(ValueError):
                gift_replies(tests, current=False)
            for value in (saved+1, True, float(saved), -1):
                fields[key] = value
                with self.assertRaises(ValueError):
                    gift_replies(tests)
            fields[key] = saved

    def test_gift_exchange_needs_both_seats(self):
        from native_verification import gift_exchanges
        from native_code_inventory import ACTORS
        counters = {"gift_returns": 10, "gift_actors": 5, "moved_slots": 5, "gift_views": 12,
                    "nonzero_receipts": 2, "view_events": 24}
        record = {"state": "passed", "programs": ["room-talk-state-tests.exe"],
                  "scripts": ["test_room_text.py"], "observations": counters}
        tests = {"game-room-talk-state": record}
        self.assertEqual(gift_exchanges(tests, current=False), {})
        with self.assertRaises(ValueError):
            gift_exchanges(tests)
        observed = {}
        awards = ((113, 16), (100, 18), (114, 14), (111, 17), (98, 19))
        for actor, pair in zip(ACTORS, awards, strict=True):
            observed[actor] = []
            for index, seat in enumerate(("first", "second")):
                prefix = f"{actor.lower()}_gift_{seat}_"
                counters[prefix+"commands"] = 32
                counters[prefix+"additional"] = int(seat == "first")
                counters[prefix+"item"] = pair[index]
                counters[prefix+"ticks"] = 239 if index else 232
                observed[actor].append((32, 1-index, pair[index], 239 if index else 232))
        self.assertEqual(gift_exchanges(tests), observed)
        for key in list(counters):
            if key.endswith(("_item", "_ticks")):
                counters[key] += 1
                with self.assertRaises(ValueError):
                    gift_exchanges(tests)
                counters[key] -= 1
            saved = counters.pop(key)
            with self.assertRaises(ValueError):
                gift_exchanges(tests, current=False)
            for bad in (-1, float(saved), True):
                counters[key] = bad
                with self.assertRaises(ValueError):
                    gift_exchanges(tests)
            counters[key] = saved
        counters["toro_gift_second_additional"] = 33
        with self.assertRaises(ValueError):
            gift_exchanges(tests)

    def test_calendar_selection_replays_the_birthday_and_each_saved_bit(self):
        from test_room_text import calendar_keys, schedule_results
        keys = list(calendar_keys())
        self.assertEqual(len(keys), 397)
        examples = []
        for birthday in (0x19900101, 0x19800229):
            history = "0 0 0 0 0"
            for key, mask in keys:
                prefix = f"room_schedule 0 {birthday} {key} {int(mask)}"
                if key == birthday & 65535:
                    history = "536870913 0 0 0 0"
                    examples.append(f"{prefix} 0 22 17 0 {history} 0")
                examples.append(f"{prefix} 999 0 0 0 {history}")

        def parse(lines):
            return list(schedule_results(0, [(0, (22,))], 8, "\n".join(lines).encode()))

        self.assertEqual([r[1:] for r in parse(examples)], [(398, 397, 0, 1, [[1]])] * 2)
        for bad in (examples[1:], examples[:-1], examples + examples[:1], examples[::-1]):
            with self.assertRaises(ValueError):
                parse(bad)
        for before, after in ((" 22 ", " 23 "), (" 17 0 ", " 17 1 "), ("536870913", "536870912"),
                              (" 0 22 ", " 1 22 "), (" 999 0 0 0 ", " 999 0 0 1 ")):
            with self.assertRaises(ValueError):
                parse([text.replace(before, after) for text in examples])

    def test_calendar_programs_match_the_same_source_entries(self):
        from test_room_text import catalog_outcomes
        from record_native_run import join_procedures, resident_calendar

        outcomes = [b"room_callbacks 0 22 17 42 17", b"room_callbacks 0 23 17 42 18",
                    b"room_callbacks 0 24 17 41 17", b"room_callbacks 0 62 17 42 17"]

        def evidence(rows):
            return catalog_outcomes(0, [4, 10, 4], [2, 4, 10], rows)

        self.assertEqual(evidence(outcomes), "032")
        for bad in (outcomes[:2], outcomes[::-1], outcomes[1:] + outcomes[:1],
                    [*outcomes[:2], b"room_callbacks 0 24 17 42 17", outcomes[3]],
                    [b"room_callbacks 0 22 17 42 41", *outcomes[1:]],
                    [b"room_callbacks 0 22 17 42 16", *outcomes[1:]]):
            with self.assertRaises(ValueError):
                evidence(bad)
        self.assertEqual(join_procedures([1027], 3, 1, 2, 0, 5, [2]), "ac03403")
        for layout, hits, kinds in (([3075], 5, [1]), ([1027], 2, [2]), ([1027], 5, [4]),
                                    ([3], 5, [3]), ([1027], 9, [2]), ([1027], 1, [])):
            with self.assertRaises(ValueError):
                join_procedures(layout, 3, 0, 0, 0, hits, kinds)
        record = ["Actor 2 first card interview row 601 answer 1 relation 132 address 5 keyboard none asks 4 returns 1",
                  "calendar_resident actor=2 lessons=3 lesson_answers=20 entries=124 paths=503 direct=503 "
                  "refused=0 answers=1132 alternate=621", *example_visits(2, 124),
                  *example_visits(2, 124, "initial"), *example_usagi_inputs(),
                  "direct_commands actor=2 reports=5 total=2 seen=1 mask=01", "callback_outcomes actor=2 rows=124 cells=1"]
        self.assertEqual(resident_calendar(2, iter(record))["resident_callbacks"], 124)
        for before, after in (("actor=2", "actor=1"), ("row 601", "row 600"), ("lessons=3", "lessons=0"),
                              ("direct=503", "direct=502"), ("relation 132", "relation 33"), ("reports=5", "reports=1")):
            with self.assertRaises(ValueError):
                resident_calendar(2, iter(line.replace(before, after) for line in record))

    def test_toro_calendar_words_require_both_ratings_and_the_second_lesson(self):
        from native_verification import toro_calendar_words
        from record_native_run import read_december_layers, read_departure_song

        layers = [f"December layers {case} table 53 options {2 if case else 3} reply {reply} "
                  f"body {body} clothes {163 if case else 0} returns 1"
                  for case, body in enumerate((0, 60, 164)) for reply in ((1, 2) if case else (1,))]
        songs = [f"Departure song {case} table 88 options {2 if case > 1 else 3} reply {reply} "
                 f"actions {actions} song {163 if case > 1 else 0} returns 1"
                 for case, actions in enumerate(("0 0", "0 0", "77 107", "77 107", "164 165"))
                 for reply in ((1, 2) if case > 1 else (1,))]
        record = dict(programs=["room-talk-state-tests.exe"], scripts=["test_room_text.py"],
                      state="passed", observations={})
        tests = {"game-toro-catalog": record}
        self.assertEqual(toro_calendar_words(tests, current=False), {})
        with self.assertRaises(ValueError):
            toro_calendar_words(tests)
        data = record["observations"]
        for reader, rows in ((read_december_layers, layers), (read_departure_song, songs)):
            data.update(reader(iter(rows)))
            for n, line in enumerate(rows):
                for bad in ([], [rows[n - 1]], [line.replace("returns 1", "returns 0")],
                            [line.replace("table ", "table 0")]):
                    with self.assertRaises(ValueError):
                        reader(iter(rows[:n] + bad + rows[n+1:]))
        self.assertEqual(len(toro_calendar_words(tests)), 34)
        for key in list(data):
            value = data.pop(key)
            with self.assertRaises(ValueError):
                toro_calendar_words(tests, current=False)
            for bad in (float(value), value+1, bool(value)):
                data[key] = bad
                with self.assertRaises(ValueError):
                    toro_calendar_words(tests)
            data[key] = value
        record["scripts"] = []
        with self.assertRaises(ValueError):
            toro_calendar_words(tests, current=False)

    def test_calendar_household_requires_a_live_card_interview_in_the_right_order(self):
        from native_verification import calendar_inputs
        from record_native_run import read_calendar_inputs

        lines = example_usagi_inputs()
        counts = read_calendar_inputs(2, iter(lines))
        record = {"game-usagi-catalog": dict(state="passed", observations=counts)}
        self.assertEqual(calendar_inputs(record)["Usagi"][15]["direct"], [0] * 8 + [13] * 8)
        for word, change in (("mask 7 ", "mask 8 "), ("lessons 1", "lessons 2"), ("601", "602"),
                             ("329403", "329405"), ("choices 19", "choices 18"), ("expired 3", "expired 2")):
            with self.assertRaises(ValueError):
                read_calendar_inputs(2, iter(line.replace(word, change) for line in lines))
        for value in (True, 1 << 30, counts["calendar_input_15_9"] + 1):
            counts["calendar_input_15_8"] = value
            with self.assertRaises(ValueError):
                calendar_inputs(record, current=False)

    def test_initial_calendar_preserves_unavailable_topics_before_any_choices(self):
        from record_native_run import read_calendar_decisions
        refused = ("Calendar initial 2 index 0 entry 500 paths 1 direct 0 declines 1 sites 0 choices 0 "
                   "labels 0 expired 0 draws 0 lookups 0 submitted 0 cancelled 0 arrived 0")
        words = read_calendar_decisions(2, iter([refused]), 1, initial=True)
        self.assertEqual(words["first_visit_edge_0"], 0)
        self.assertEqual(words["first_visit_path_0"] >> 52, 1)
        for before, after in (("arrived 0", "arrived 1"), ("direct 0", "direct 1"),
                              ("declines 1", "declines 0"), ("sites 0", "sites 1"),
                              ("initial", "decisions")):
            with self.assertRaises(ValueError):
                read_calendar_decisions(2, iter([refused.replace(before, after)]), 1, initial=True)
        with self.assertRaises(ValueError):
            read_calendar_decisions(2, iter([refused.replace("initial", "decisions")]), 1)

    def test_calendar_replay_requires_separate_ordered_rows_and_complete_decisions(self):
        from native_verification import calendar_decisions
        from record_native_run import read_calendar_decisions
        first, second = example_visits(2, 2)
        words = read_calendar_decisions(2, iter([first, second]), 2)
        self.assertEqual(len(words), 4)
        self.assertNotEqual(words["visit_path_0"], words["visit_path_1"])
        for bad in ([first], [second, first], [first, first]):
            with self.assertRaises(ValueError):
                read_calendar_decisions(2, iter(bad), 2)
        for before, after in (("decisions 2", "decisions 3"), ("direct 3", "direct 2"),
                              ("declines 0", "declines 1"), ("sites 1", "sites 0"),
                              ("labels 2", "labels 1"), ("cancelled 0", "cancelled 1"),
                              ("arrived 0", "arrived 4"), ("entry 500", "entry 1048576")):
            with self.assertRaises(ValueError):
                read_calendar_decisions(2, iter([first.replace(before, after)]), 1)
        record = {"game-usagi-catalog": dict(state="passed", observations={})}
        self.assertEqual(calendar_decisions(record, current=False), {})
        with self.assertRaises(ValueError):
            calendar_decisions(record)
        record["game-usagi-catalog"]["observations"] = read_calendar_decisions(2, iter(example_visits(2, 124)), 124)
        with self.assertRaises(ValueError):
            calendar_decisions(record, current=False)

    def test_robo_night_topics_require_all_months_dates_and_replies(self):
        from record_native_run import resident_calendar

        start = ["Actor 1 first card interview row 601 answer 2 relation 66 address 3 keyboard none asks 4 returns 1",
                 "calendar_resident actor=1 lessons=3 lesson_answers=20 entries=113 paths=404 direct=404 "
                 "refused=0 answers=803 alternate=441"]
        sky = [f"Robo sky month {month} season {(month % 12)//3} directions 8 descriptions 9 returned 144 second 72"
               for month in range(1, 13)]
        dates = [f"Robo midnight date {day} openings 4 endings 4 returned 32 second 16"
                 for day in ("2024-2-29", "2024-3-1", "2026-12-31", "2027-1-1")]
        awake = [f"Robo awake month {month} monday {day} days 7 reasons 3 returned 42 second 21"
                 for month, day in ((1, 5), (3, 2), (6, 1), (9, 7))]
        nights = [*sky, "Robo midnight weather months 12 returned 24 second 12", *dates, *awake,
                  "Robo midnight phrases 9 endings 3 advice 9 returned 36"]
        end = [*example_visits(1, 113), *example_visits(1, 113, "initial"),
               "direct_commands actor=1 reports=4 total=2 seen=1 mask=01",
               "callback_outcomes actor=1 rows=113 cells=1"]
        observed = resident_calendar(1, iter(start+nights+end))
        self.assertEqual(observed["resident_direct"], 404)
        self.assertEqual({k: n for k, n in observed.items() if k.startswith("night_")},
                         dict(night_compass=1728, night_weather=24, night_dates=128, night_awake=168,
                              night_remarks=27, night_advice=9))
        for i, line in enumerate(nights):
            for change in ([], [line, line], [line[:-1]+"0"]):
                with self.subTest(line=line, change=change), self.assertRaises(ValueError):
                    resident_calendar(1, iter(start+nights[:i]+change+nights[i+1:]+end))

    def test_script_inventory_keeps_coverage_separate_from_dispatch(self):
        from native_code_inventory import ACTORS, collect_code, read_script_index
        from room_game_inventory import _literal_service

        scripts = read_script_index(ROOT)
        name = "game-actor-script-index"
        lines = []
        for actor in ACTORS:
            row = scripts[actor]
            lines.append(f"Script {actor} rows {row['instructions']} cases {row['switch_cases']} "
                         f"builtins {sum(row['builtins'].values())} calls {row['game_calls']} "
                         f"services 66 unresolved 0 other 0 bindings {row['game_bindings_sha256']}")
        log = "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["decoded_rows"], result["service_sites"], result["service_ids"]),
                         (528619, 743, 66))
        for bad in (log[1:], log+"\n"+lines[0], log.replace("Toro", "Inu"), log.replace("0 other", "1 other"),
                    log.replace("services 66", "services 25"), log.replace("calls 151", "calls 150"), log[:-1]):
            with self.assertRaises(ValueError):
                measurements(name, bad)
        groups = collect_code(ROOT)["groups"]
        selectors = {t["label"]: t for t in groups[2]["items"]}
        self.assertEqual(sum(sum(row["sites"].values()) for row in selectors.values()), 743)
        self.assertEqual({row["label"] for row in groups[0]["items"] if row.get("fallback")},
                         {"0x00", "0x03", "0x08"})
        defaults = [row for row in groups[0]["items"] if row.get("fallback")]
        self.assertEqual({row["label"] for row in defaults if row["lines"]}, {"0x00", "0x03", "0x08"})
        for row in defaults:
            self.assertTrue(row["scope"])
            self.assertEqual(row.get("checks", []), ["game-room-talk-state"] if row["lines"] else [])
        self.assertTrue(selectors["GAME41"]["lines"])
        self.assertIn("slot", selectors["GAME41"]["scope"])
        self.assertIn("game-peer-card", selectors["GAME49"]["checks"])
        self.assertFalse(selectors["GAME71"]["lines"])
        self.assertEqual(selectors["GAME71"]["owner"], "src/gameplay/room_notebook_diary.cpp")
        self.assertEqual(_literal_service([(0x85, None), (0x84, None)]), 0)
        self.assertEqual(_literal_service([(0x80, 55), (0x90, None), (0xB8, None)]), 55)
        self.assertEqual(_literal_service([(0x80, 32), (0x90, None), (0x80, 6), (0xF4, None)]), 32)
        for ambiguous in ([], [(0x80, 3)], [(0x90, None), (0x85, None)],
                          [(0x80, 49), (0x80, 3), (0xF4, None)]):
            self.assertIsNone(_literal_service(ambiguous))

    def test_diary_layouts_and_caption_samples_belong_to_each_actor(self):
        samples = (
            (135, "72 58", "39747f019adaf392924ea12962824676862926b42fb3f6a2affdd46e36666834"),
            (136, "75 56", "2d6c5184d9b8f9c1c0c3f91eeb8284696d5af38f92b0bee0cb04551e504af167"),
            (136, "73 58", "d2f219ba0979ba3c98138a215f3e9ebe9543875457c5f5502b04d74f226dc36a"),
            (138, "70 63", "303458e1e9c699bcf60e5604c2bbf39fef542bf8f8195f0b4ba2a2348b6644a9"),
            (135, "73 57", "2a2e37336dc94993a73085758a65a36ff0d5c520bb41db7209a10ef8084d048f"),
        )
        lines = [f"Diary actor {n} rows 28 pages 3 pictures {count} layouts {layouts} 5 captions 5 "
                 f"pixels {count * 8800} sha {digest}" for n, (count, layouts, digest) in enumerate(samples)]
        tag, log = "game-diary-pages", "\n".join(lines)
        self.assertEqual(measurements(tag, log), {"actors": 5, "bank_rows": 140, "pictures": 680,
                                                  "captions": 25, "sampled_pixels": 5984000})
        for bad in (lines[1:], [*lines, lines[0]], [lines[1], lines[0], *lines[2:]]):
            with self.assertRaises(ValueError):
                measurements(tag, "\n".join(bad))
        for before in ("rows 28", "pages 3", "pictures 136", "72 58", "captions 5", "1188000", samples[3][2]):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(tag, log.replace(before, "0", 1))

    def test_scene_layers_bind_every_period_and_each_depth_class(self):
        rows = []
        for season in range(7):
            for period, variant in ((5, 0), (0, 0), (1, 1), (2, 1), (3, 2), (4, 0)):
                for place in range(20):
                    resource = (30 + place*3 + variant) if place else 0
                    holes = int(place in (0, 7, 19))
                    overlay = int(place not in (0, 5))
                    masked = int(place in (1, 2, 4, 6, 7, 9, 10, 13, 15, 18))
                    partial = int(place in (4, 7, 13, 18))
                    far = int(place in (1, 15) and variant == 1)
                    rows.append(f"Layer scene {place} season {season} period {period} resource {resource}"
                                f" solid {130560-holes-partial} partial {partial} empty {holes}"
                                f" blocked {130560-holes} far {far} masked {masked} overlay {overlay}")
        name, log = "game-scene-layers", "\n".join(rows)
        metrics = measurements(name, log)
        self.assertEqual((metrics["frames"], metrics["mixed_frames"], metrics["partial_pixels"],
                          metrics["empty_pixels"], metrics["far_pixels"]), (840, 168, 168, 126, 28))
        self.assertEqual((metrics["masked_pixels"], metrics["overlay_pixels"]), (420, 756))
        for bad in (rows[1:], rows[:-1], [*rows, rows[-1]], [*rows[1:3], rows[0], *rows[3:]]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))
        for src, dst in (("season 6", "season 5"), ("period 1", "period 0"),
                         ("resource 88", "resource 87"), ("blocked 130559", "blocked 130560"),
                         ("far 1", "far 0"), ("far 0", "far 1"),
                         ("masked 1", "masked 0"), ("overlay 1", "overlay 0"),
                         ("masked 0", "masked 1"), ("overlay 1", "overlay 130561"),
                         ("solid 130559 partial 1", "solid 130560 partial 0"),
                         ("solid 130559 partial 0 empty 1 blocked 130559",
                          "solid 130560 partial 0 empty 0 blocked 130560")):
            with self.subTest(field=src), self.assertRaises(ValueError):
                measurements(name, log.replace(src, dst, 1))

    def test_motion_curves_bind_each_bank_and_hold_count(self):
        rows = [
            ("home", 1, 81, 684, 541, 21, 248, 56),
            ("places", 54, 2433, 26994, 22375, 609, 10871, 2585),
            ("roof", 6, 227, 2673, 2080, 3, 1385, 165),
            ("effects", 5, 19, 128, 85, 3, 37, 0),
        ]
        for i, (n, k, active) in enumerate(((1622,17850,12438), (1808,19101,13103),
                                           (1570,31347,26039), (1723,19302,12652), (2163,22644,15285))):
            rows.append((f"actor-{i}", 1, n, k, k-3*n, 0, active, 0))
        rows.append(("actor-5", 1, 200, 1871, 1359, 0, 1308, 0))
        name = "game-room-curves"
        lines = [f"Curves {g} models {m} tracks {t} keys {k} spans {s} holds {h} "
                 f"active {a} probes {s*5} lighting {l}" for g,m,t,k,s,h,a,l in rows]
        log = "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["intermediate_samples"], result["ambient_samples"], result["held_values"]),
                         (550130, 2806, 636))
        for source in ("models 54", "tracks 1622", "keys 2673", "holds 21", "active 1308",
                       "tracks 1808", "spans 26637", "keys 19302", "active 15285",
                       "probes 64920", "lighting 2585", "actor-3", lines[-1]):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(source, "", 1))
        with self.assertRaises(ValueError):
            measurements(name, log+"\n"+lines[0])

    def test_mesh_overlap_binds_every_clipped_area_and_layer(self):
        sizes = (1179648, 1179648, 940032, 571392, 645120, 423936)
        rows = [f"Mesh overlap region {i} pixels {n}" for i, n in enumerate(sizes)]
        rows.append("Mesh overlap squares 1728 surfaces 6912 pixels 4939776")
        name, log = "game-mesh-overlap", "\n".join(rows)
        self.assertEqual(measurements(name, log)["clipped_quads"], 1152)
        for bad in (rows[1:], rows[:-1], [*rows, rows[-1]], [*reversed(rows)]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))
        for number in ("1728", "6912", "4939776", *map(str, sizes)):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(number, "0", 1))

    def test_chests_require_two_independent_lids_and_home_reset(self):
        log = """Chest control=8 visible=731 moving=4 open=1204 hidden=1
Chest control=11 visible=448 moving=3 open=793 hidden=1
Chest entry=2 controls=6 clocks=2 reset=2"""
        name = "game-room-chests"
        result = measurements(name, log)
        self.assertEqual((result["changed_pixels"], result["lid_pixels"]), (1179, 1997))
        for before, after in (("control=11","control=8"), ("moving=4","moving=1"), ("open=793","open=0"),
                              ("hidden=1","hidden=0"), ("visible=731","visible=0"), ("reset=2","reset=1"),
                              (log, log+"\n"+log), (log, log.partition("\n")[2])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before,after,1))

    def test_room_shadow_requires_clipping_depth_and_all_poses(self):
        name = "game-room-shadows"
        edges = (226, 208, 209, 408, 420, 422, 212, 198, 200, 194, 181, 194, 194, 200, 205)
        lines = ["Shadow plane pixels=14542 right=40 guards=3 masks=16 repeats=257",
                 "Background frames=18 pages=2 bytes=2097152"]
        for i, count in enumerate(edges):
            lines.append(f"Shadow pose actor={i//3} frame={(104,234,350)[i%3]} "
                         f"edges={count} marked=1000 shaded=800")
        log = "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["edges"],result["poses"],result["shaded_pixels"]),
                         (sum(edges),15,12000))
        for before, after in (("14542","14543"), ("right=40","right=0"), ("guards=3","guards=2"),
                              ("masks=16","masks=15"), ("repeats=257","repeats=255"),
                              ("frames=18","frames=17"), ("pages=2","pages=1"), ("bytes=2097152","bytes=4"),
                              ("actor=0","actor=1"), ("frame=350","frame=234"), ("edges=226","edges=228"),
                              ("shaded=800","shaded=0"), ("marked=1000","marked=799"),
                              ("marked=1000","marked=130560"), (lines[-1],""), (log,log+"\n"+lines[1])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before,after,1))

    def test_staff_roll_rejects_repeated_samples_and_clipped_ink(self):
        frames = ((18, 0), (800, 5), (1900, 38), (3400, 84), (4600, 122), (6000, 161), (6690, 165))
        lines = [f"Staff tick {tick} first {first} pixels 1000 bounds 10 301" for tick, first in frames]
        lines.append("Staff rows 166 printed 133 gap 33 scroll 6690 hold 6597 wipe 36 samples 7")
        log = "\n".join(lines)
        result = measurements("game-staff-roll", log)
        self.assertEqual((result["printed"], result["staff_screens"]), (133, 7))
        for before, after in (("bounds 10", "bounds 0"), ("301", "479"), ("1000", "0"),
                              ("tick 1900", "tick 800"), ("first 165", "first 164"), ("6597", "6690"),
                              (lines[-1], ""), ("wipe 36", "wipe 35"), (lines[5], lines[5]+"\n"+lines[5])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements("game-staff-roll", log.replace(before, after, 1))

    def test_end_card_needs_a_full_image_for_each_companion(self):
        heads = [f"Art actor {i} pixels 130560 reveal 36 edge 52 close 87 samples 3" for i in range(5)]
        log = "\n".join(heads+["Art cards 5 valid 5 screens 15 guards 6"])
        name = "game-end-card"
        self.assertEqual(measurements(name, log)["pixels"], 652800)
        for before, after in (("actor 1", "actor 0"), ("130560", "130559"), ("edge 52", "edge 36"),
                              ("guards 6", "guards 5"), (heads[0], ""), (heads[4], heads[4]+"\n"+heads[3])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))

    def test_short_stay_checks_each_day_and_the_departed_slot(self):
        title = ["Verified first-day utility read at 190BC, graph 76728 bytes, cold title entry",
                 "Verified first-day utility read at 3409C, graph 76728 bytes, title continue selection"]
        rows = []
        for day in range(1, 15):
            rows.append(f"Companion start actor 1 process {day} day {day} files {0 if day == 1 else 6}")
            if day == 1:
                rows.extend(("verified_profile actor=1 at_frame=982",
                             "verified_first_room_activity serial=1 asc=371 pause=46 at_frame=4099",
                             "Linked stay adopted actor 1 introduction 1 gift 1 diary 1 saves 1"))
            elif day <= 12:
                rows.append(f"Linked stay day {day} resumed, started ASC 341 and saved")
            elif day == 13:
                rows.append("Companion visit actor 1 day 13 event 2 callbacks 1 choices 5 returns 1 "
                            "cues 1 confirms 1 frames 2563")
            else:
                rows.extend(("farewell-cover-closed at update 2262", "farewell-save-written at update 2263",
                             "farewell-save-acknowledged at update 2264", "scheduled-farewell-complete at update 2265",
                             "Farewell choices 2, effects 0/0, stages 4, first/last messages 1/1, poses 1/1",
                             *title, "Staff actor 1 mode 0 music 4 rows 166 ticks 6690 samples 6 last 165 "
                             "hold 6597 wipe 36 title 1 fade_lead 40",
                             "Verified day 13 -> 14, 2 choices, 0 EF9 effects, a protected farewell save "
                             "with return day 3, and a cold boot to the title"))
            save = "system" if day < 14 else "farewell"
            rows.extend((f"Companion stay actor 1 day {day} active {day} save {save} gift 1 diary {1 + (day == 14)}",
                         f"Companion close actor 1 process {day} day {day} files 6"))
        rows.extend(("Companion start actor 1 process 15 continue 14 files 6", *title,
                     "Continue opened the departed room and word memo, then returned to the title",
                     "Companion stay actor 1 day 14 active -1 save title gift 1 diary 2",
                     "Companion close actor 1 process 15 continue 14 files 6",
                     "Companion stay finished actor 1 days 14 processes 15 transfers 14 files 84"))
        name, log = "game-robo-linked-stay", "\n".join(rows)
        result = measurements(name, log)
        self.assertEqual((result["manual_saves"], result["transfers"], result["files"]), (13, 14, 84))
        mutations = (("actor=1", "actor=3"), ("process 1 day 1 files 0", "process 1 day 1 files 6"),
                     ("ASC 341", "ASC 0"), ("day 8 resumed", "day 9 resumed"), ("gift 1", "gift 0"),
                     ("choices 5", "choices 4"), ("2263", "2264"), ("76728", "74200"),
                     ("music 4", "music 1"), ("save farewell", "save system"), ("diary 2", "diary 1"),
                     ("active -1", "active 14"), ("files 84", "files 78"), (rows[-2], ""))
        for before, after in mutations:
            self.assertIn(before, log)
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        for other in ("game-usagi-linked-stay", "game-toro-linked-stay"):
            with self.assertRaises(ValueError):
                measurements(other, log)

    @staticmethod
    def earned_stay_log(actor=0):
        sites = ["", "6bdfd", "67ce0", "6beb5", "6bcc8"]
        lessons = ["", "8e05", "8e05", "8da4", "8d2d"]
        first, leave, stay, visit, final = [
            (4, 7, 4, 4, 8), (5, 2, 2, 2, 1), (12, 1, 6, 6, 2), (5, 1, 1, 3, 5), (2, 0, 2, 5, 1)
        ][actor]

        def state(day):
            fields = ((1,432,4,14) if day == 12 else (3,433,4,14) if day == 13 else
                      (15,434,5,24) if day < 23 else (31,435,5,24) if day == 23 else (63,435,6,0))
            return ("Earned snapshot actor 0 day %d flags %d contacts %d pages %d limit %d" % (day,*fields))

        lines = []
        for day in range(1, 25):
            lines.append(f"Stay start {day} day {day} files {0 if day == 1 else 6}")
            if day == 1:
                tag = f"verified_profile actor={actor}" if actor else "verified_toro_profile"
                lines.extend((f"{tag} at_frame=1000",
                              "verified_first_room_activity serial=1 asc=370 pause=42 at_frame=2400",
                              f"Opening commands actor {actor} 234"))
            if day == 1 and actor:
                lines.extend((f"Linked stay adopted actor {actor} introduction 1 gift 1 diary 1 saves 1",
                              f"Companion stay actor {actor} day 1 active 1 save system gift 1 diary 1"))
            elif day == 1:
                lines.append("Linked stay adopted Toro, finished the introduction and saved day 1 through System")
            elif day <= 12:
                words = 431 if day == 12 else 39*(day-1)
                if actor:
                    lines.extend(f"Selection {n} site {sites[actor]} topic {lessons[actor]} row -1"
                                 for n in range(1, 42 if day == 12 else 40))
                lines.append(f"Earned stay actor 0 day {day} lessons {41 if day==12 else 39} contacts {words+1} "
                             f"words {words} pages {min(day,4)} frames 33000 saves 1")
            else:
                lines.append(state(day-1))
                if day == 13 and actor:
                    lines.append(f"Companion visit actor {actor} day 13 event 2 callbacks 1 choices {first} "
                                 "returns 1 cues 1 confirms 1 frames 3000")
                elif day == 13:
                    lines.extend(["event 1, day 12->13, deadline, navigation 1/1, offers 1, choices 4, returns 1, "
                                  "event cues 1, Circle cues 0, actor switches 1 0 1 0 1 0 1 0, primary ASC 79 74, "
                                  "secondary ASC 280 39 281 282, room ASC 368, update 2831",
                                  "System save bit 2, six protected slot files, reload 13->13 and ASC 420, no event replay"])
                elif day in (14,24):
                    mode = 1 if day==14 else 2
                    link = " at update " if mode==1 else " update "
                    for index, event in enumerate(("farewell-cover-closed", "farewell-save-written",
                                                    "farewell-save-acknowledged", "scheduled-farewell-complete")):
                        lines.append(event+link+str(3144+index))
                    if mode == 2:
                        lines.append(f"Extended final choices={final} farewell motions=2")
                    elif actor:
                        lines.append(f"Farewell choices {leave}, effects 0/0, stages 4, "
                                     "first/last messages 1/1, poses 1/1")
                    lines.append(f"Staff actor 0 mode {mode} music 4 rows 166 ticks 6690 samples 6 "
                                 "last 165 hold 6597 wipe 36 title 0 fade_lead 40")
                    if mode == 1:
                        lines.extend(["Extended actor 0 day 14 limit 24 restores 2 event 6 "
                                      f"answers {stay} diary 1 bank 10 start 444 menu 1 return 447 title 0",
                                      "Live save actor 0 day 14 limit 24 flags 15 diary 7 manual 1 cold 1 replay 0 pending 1",
                                      "GAME75 mode 1 wrote day 14 with a 24-day limit and cold room continuation"])
                    else:
                        lines.extend(["Endcard actor 0 cues 13 14 reveal 36 held 48 cross 50 confirm 52 closed 87 images 4 title 1",
                                      "Event 5 ended the extended stay, wrote a protected slot and selected the cold title"])
                elif day < 23:
                    lines.append(f"Linked stay day {day} resumed, started ASC 420 and saved")
                else:
                    lines.extend([f"Extended penultimate event_count=1 day=22->23 second_actor=1 choices={visit} "
                                  "returned=1 activity=437",
                                  f"Extended day 23 ran event 4 with {visit} answers, then saved"])
                lines.extend([state(day), f"Earned story actor 0 day {day} words 431 previous {day-1} complete 1"])
            lines.append(f"Stay close {day} day {day} files 6")
        lines.extend(["Stay start 25 continue 24 files 6", state(24),
                      "Continue opened the departed room and word memo, then returned to the title", state(24),
                      "After Continue actor 0 farewell day 24 active -1 elapsed 0", "Stay close 25 continue 24 files 6",
                      "Earned stay finished actor 0 days 24 processes 25 transfers 24 files 144"])
        return "\n".join(lines).replace("actor 0 ", f"actor {actor} ")

    def test_extended_companions_keep_actor_and_daily_lesson_order(self):
        for actor, label in enumerate(("robo", "usagi", "inu", "kaeru"), 1):
            name = f"game-{label}-earned-stay"
            log = self.earned_stay_log(actor)
            counts = measurements(name, log)
            self.assertEqual((counts["lessons"], counts["credits"], counts["retained_words"]), (431, 2, 431))
            for token in ("Selection 1 site", "Selection 41 site", "row -1", "callbacks 1", "Farewell choices ",
                          "event 6 answers ", "Extended final choices=", f"Staff actor {actor}", "saves 1", "active -1", "files 144"):
                self.assertIn(token, log)
                with self.subTest(actor=actor, token=token), self.assertRaises(ValueError):
                    measurements(name, log.replace(token, "-", 1))
            for other in (0, 1 if actor == 4 else actor + 1):
                with self.assertRaises(ValueError):
                    measurements(name, self.earned_stay_log(other))

    def test_earned_stay_requires_commands_in_the_opening_room(self):
        for actor, key in enumerate(("toro", "robo", "usagi", "inu", "kaeru")):
            name = f"game-{key}-earned-stay"
            log = self.earned_stay_log(actor)
            self.assertEqual(measurements(name, log)["opening_dispatches"], 234)
            line = f"Opening commands actor {actor} 234"
            for bad in ("", line + "\n" + line, line.replace("234", "0"),
                        f"Opening commands actor {(actor+1)%5} 234"):
                with self.subTest(actor=key, bad=bad), self.assertRaises(ValueError):
                    measurements(name, log.replace(line, bad))
            with self.assertRaises(ValueError):
                measurements(name, log.replace("at_frame=2400", "at_frame=999", 1))

    def test_earned_stay_needs_each_transfer_and_both_late_days(self):
        name = "game-toro-earned-stay"
        log = self.earned_stay_log()
        result = measurements(name, log)
        self.assertEqual((result["lessons"], result["credits"], result["diary_pages"],
                          result["lesson_day_frames"], result["slot_files"]), (431,2,6,363000,144))
        for before, after in (("day 1 files 0","day 1 files 6"), ("Stay start 4","Stay start 5"),
                              ("words 195","words 194"), ("contacts 432","contacts 591"),
                              ("13->13","13->14"), ("at update 3145","at update 3144"),
                              ("answers 4 diary","answers 3 diary"), ("flags 15","flags 14"),
                              ("event 4 with 4","event 3 with 4"), ("title 1","title 0"),
                              ("active -1","active 24"), ("files 144","files 143")):
            with self.subTest(before=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        with self.assertRaises(ValueError):
            measurements(name, log + "\n" + log.splitlines()[-1])

    def test_ending_calls_match_original_sites_in_each_complete_scene(self):
        from test_toro_ending import check_farewell_calls

        bindings = {9: 72, 17: 75}
        probes = [f"room_trace farewell 1 {scene} {hit} 9".encode() + (b" 17" if hit else b"")
                  for scene, hit in enumerate((0, 1, 1, 0, 0, 1))]
        self.assertEqual(check_farewell_calls(1, bindings, probes), 1)
        for source in ({9: 72}, {9: 72, 17: 75, 25: 75}, {9: None, 17: 75}):
            with self.assertRaises(RuntimeError):
                check_farewell_calls(1, source, probes)
        for bad in (probes[:-1], probes + probes[-1:], probes[::-1],
                    [probes[0].replace(b"farewell 1", b"farewell 0"), *probes[1:]],
                    [probes[0], probes[1].replace(b" 17", b""), *probes[2:]],
                    [*probes[:2], probes[2].replace(b" 17", b""), *probes[3:]],
                    [*probes[:2], probes[2].replace(b"2 1 9", b"2 0 9"), *probes[3:]],
                    [*probes[:3], probes[3] + b" 17", *probes[4:]],
                    [*probes[:-1], probes[-1] + b" 17"]):
            with self.assertRaises(RuntimeError):
                check_farewell_calls(1, bindings, bad)

    def test_ending_binds_each_staff_roll_to_its_own_farewell(self):
        stages = ("farewell-cover-closed", "farewell-save-written",
                  "farewell-save-acknowledged", "scheduled-farewell-complete")
        late_answers = ((4, 8), (2, 1), (6, 2), (3, 5), (5, 1))

        def playback(actor, mode):
            eve, final = late_answers[actor]
            sep = " update " if mode == 2 else " at update "
            event = (3, 3, 5)[mode]
            lines = [] if mode == 1 else [f"Departure menu write event {event} stage 0 old 1 new 0"]
            lines.extend(stage + sep + str(2130+i) for i, stage in enumerate(stages))
            if mode == 2:
                lines.append(f"Extended final choices={final} farewell motions=2")
            lines.append(f"Departure menu actor {actor} event {event} mode {mode} restrictions {int(mode != 1)}")
            lines.append(f"Staff actor {actor} mode {mode} music 4 rows 166 ticks 6690 samples 6 "
                         f"last 165 hold 6597 wipe 36 title {int(mode == 0)} fade_lead 40")
            if mode == 1:
                lines.append(f"Extended actor {actor} day 14 limit 24 restores 2 event 6 "
                             f"answers {(4, 2, 6, 1, 2)[actor]} diary 1 bank 13 "
                             "start 372 menu 1 return 408 title 0")
                lines.append(f"Live save actor {actor} day 14 limit 24 flags 15 diary 7 "
                             "manual 1 cold 1 replay 0 pending 1")
                lines.append(f"Cold extended stay ran event 6 and {(4, 2, 6, 1, 2)[actor]} answers, "
                             "saved the 24-day limit and resumed without replay")
                lines.append(f"Extended penultimate event_count=1 day=22->23 second_actor=1 choices={eve} "
                             "returned=1 activity=437")
                lines.append(f"Extended day 23 ran event 4 with {eve} answers, then saved")
            if mode == 2:
                lines.append(f"Endcard actor {actor} cues 13 14 reveal 36 held 48 cross 50 confirm 52 closed 87 "
                             "images 4 title 1")
            return "\n".join(lines)
        self.assertEqual(measurements("game-seam-calendar", playback(0, 0))["credits"], 1)
        for actor, key in enumerate(("toro", "robo", "usagi", "inu", "kaeru")):
            name = f"game-{key}-ending"
            trace = f"Ending commands actor {actor} 8 9 10 13 11 12"
            receipt = f"Ending GAME75 actor {actor} sites 1 scenes 6"
            log = "\n".join([*(playback(actor, i) for i in range(3)), trace, receipt])
            if not actor:
                followups = [
                    "Linked normal ending completed and cold Continue returned to the empty room",
                    "Linked extended ending completed and cold Continue returned to the empty room",
                    "Answered introduction actor 0 site 7be42 options 2",
                    "Answered introduction actor 0 site 7bf7a options 2",
                    "Replacement greeting actor 0 first 7be42 answers 2 gift 1 diary 1",
                    "After departure sender 0 replacement 0 new name 1 retained 1 day 1 saves 1",
                    "Answered introduction actor 1 site 5adf5 options 2",
                    "Replacement greeting actor 1 first 5adf5 answers 1 gift 1 diary 1",
                    "After departure sender 0 replacement 1 new name 1 retained 1 day 1 saves 1"]
                views = ["Sender camera actor 0 sender -1 changed 0 held 0 restored 0 menu 0 contacts 0 manual 0 saves 0"]
                views.extend(f"Sender camera actor {a} sender 0 changed 115000 held 115001 restored 0 menu 0 "
                             "contacts 1 manual 5 saves 0" for a in range(2))
                def include(parts):
                    return "\n".join([log, views[0], *parts, *views[1:]])
                sample = include(followups)
                for marker in ("sender -1", "restored 0", "menu 0", "contacts 1", "manual 5", "saves 0",
                               views[2], "Sender camera actor 1"):
                    with self.assertRaises(ValueError):
                        measurements(name, sample.replace(marker, "-", 1))
                for old, new in (("115000", "4800"), ("115001", "130561"), (views[1], views[2])):
                    with self.assertRaises(ValueError):
                        measurements(name, sample.replace(old, new))
                with self.assertRaises(ValueError):
                    measurements(name, sample + "\n" + views[2])
                self.assertEqual(measurements(name, sample)["follow_views"], 2)
                for i in range(len(followups)):
                    with self.assertRaises(ValueError):
                        measurements(name, include(followups[:i] + followups[i+1:]))
                extra = followups[:7] + ["Answered introduction actor 1 site 5aec2 options 2",
                                         followups[7].replace("answers 1", "answers 2"), followups[8]]
                self.assertEqual(measurements(name, include(extra))["intro_replies"], 4)
                log = sample
                for token in ("7be42", "7bf7a", "new name 1", "retained 1", "5adf5", "replacement 1"):
                    with self.assertRaises(ValueError):
                        measurements(name, log.replace(token, "-", 1))
                self.assertEqual(measurements(name, log)["new_stays"], 2)
            result = measurements(name, log)
            self.assertEqual(result["credits"], 3)
            for bad in ("", receipt.replace("sites 1", "sites 2"), receipt.replace("scenes 6", "scenes 5"),
                        receipt.replace(f"actor {actor}", "actor 5"), receipt + "\n" + receipt):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(receipt, bad))
            scenes = ("before", "ordinary", "extension", "resume", "eve", "last")
            self.assertEqual([result[k+"_dispatches"] for k in scenes], [8, 9, 10, 13, 11, 12])
            for bad in ("", trace[:-3], trace+" 1", trace.replace(" 11 ", " 0 "),
                        trace.replace(" 13 ", " "), trace.replace(" 8 ", " 0 "),
                        trace.replace(f"actor {actor}", "actor 5"), trace+"\n"+trace):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(trace, bad))
            self.assertEqual((result["menu_restrictions"], result["extension_menu_kept"]), (2, 1))
            for before, after in (("stage 0 old 1 new 0", "stage 1 old 1 new 0"),
                                  ("stage 0 old 1 new 0", "stage 0 old 1 new 1"),
                                  ("mode 1 restrictions 0", "mode 1 restrictions 1"),
                                  ("write event 5", "write event 3")):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(before, after, 1))
            self.assertEqual(result["illustrations"], 1)
            self.assertEqual(result["live_extensions"], 1)
            self.assertEqual((result["closing_fades"], result["fade_lead"]), (3, 40))
            self.assertEqual(result["saved_restarts"], 2)
            self.assertEqual(result["pending_restarts"], 1)
            self.assertEqual(result["live_answers"], (4, 2, 6, 1, 2)[actor])
            eve, final = late_answers[actor]
            other_eve, other_final = late_answers[(actor+1) % len(late_answers)]
            foreign_eve = log.replace(f"choices={eve} returned", f"choices={other_eve} returned").replace(
                f"event 4 with {eve} answers", f"event 4 with {other_eve} answers")
            foreign_final = log.replace(f"final choices={final} ", f"final choices={other_final} ")
            write = "Departure menu write event 5 stage 0 old 1 new 0\n"
            early = log.replace(write, "").replace("Cold extended stay ", write + "Cold extended stay ")
            missing = "\n".join(row for row in log.splitlines() if not row.startswith("Extended final "))
            for reason, bad in (("day 23", foreign_eve), ("day 24", foreign_final),
                                ("premature restriction", early), ("missing choices", missing)):
                self.assertNotEqual(bad, log)
                with self.subTest(actor=key, reason=reason), self.assertRaises(ValueError):
                    measurements(name, bad)
            with self.subTest(actor=key), self.assertRaises(ValueError):
                measurements(name, playback(actor, 0))
            for fragment in ("Endcard actor", "cues 13 14", "images 4", "confirm 52", "closed 87", "title 0",
                             "day 14", "event 6", "diary 1", "answers ", "menu 1", "bank 13", "return 408",
                             "manual 1", "flags 15", "cold 1", "replay 0", "pending 1", "Cold extended stay"):
                with self.subTest(actor=key, field=fragment), self.assertRaises(ValueError):
                    measurements(name, log.replace(fragment, "missing"))
            for before, after in ((f"actor {actor}", "actor 9"), ("mode 0", "mode 2"), ("title 1", "title 0"),
                                  ("music 4", "music 3"), ("6690", "0"), ("last 165", "last 164"),
                                  ("2132", "2133"), (stages[2], stages[1]), ("Staff actor", "Partial actor"),
                                  ("fade_lead 40", "fade_lead 4"), (" fade_lead 40", ""),
                                  (log, log+"\n"+playback(actor, 0))):
                with self.subTest(actor=key, field=before), self.assertRaises(ValueError):
                    measurements(name, log.replace(before, after, 1))

    @staticmethod
    def replacement_profiles():
        return [
            "Replacement choices from 0 targets 31 year 1980 month 2 day 29 sign 11",
            "Replacement choices from 1 targets 31 year 1999 month 12 day 31 sign 9",
            "Replacement choices from 2 targets 31 year 2000 month 2 day 29 sign 11",
            "Replacement choices from 3 targets 31 year 2001 month 3 day 21 sign 0",
            "Replacement choices from 4 targets 31 year 2024 month 9 day 22 sign 5",
        ]

    @staticmethod
    def replacement_slot():
        return [
            "Replacement nickname actor 0 length 4 expected 4",
            "Replacement nickname actor 1 length 3 expected 3",
            "Replacement nickname actor 0 length 2 expected 2",
            "Replacement nickname actor 0 length 4 expected 4",
            "Replacement No and carousel cancel preserved the authenticated slot",
            "Replacement fields mask 127 cursor 0 gender 2 date 1980 2 29 sign 11 blood 0",
            "Replacement adopted actor 1 nickname_bytes 6 player_bytes 3 phone_bytes 3 review 5 slot_intact 1",
        ]

    def test_replacement_confirmation_requires_both_title_owners(self):
        from native_verification import title_replacement
        from record_native_run import read_replacement_form, read_returning_players
        start, edit = "game-title-transition", "game-readoption"
        records = {}
        for name, program, scripts, read, lines in (
                (start, "title-transition-tests.exe", [], read_returning_players, self.replacement_profiles()),
                (edit, "room-readoption-tests.exe", ["test_room_readoption.py"],
                 read_replacement_form, self.replacement_slot())):
            raw = "\n".join(lines)
            record = dict(state="passed", programs=[program], scripts=scripts, observations=read(raw))
            records[name] = record
            self.assertEqual(title_replacement({name: record}), {})
            self.assertEqual(title_replacement({name: dict(record, observations={})}, current=False), {})
            for bad in (*[raw.replace(line, "", 1) for line in lines], raw+"\n"+lines[-1],
                        "\n".join([lines[1], lines[0], *lines[2:]])):
                with self.assertRaises(ValueError):
                    read(bad)
            for field, value in record["observations"].items():
                for v in (value+1, float(value), None):
                    obs = dict(record["observations"])
                    if v is None:
                        del obs[field]
                    else:
                        obs[field] = v
                    with self.assertRaises(ValueError, msg=field):
                        title_replacement({name: dict(record, observations=obs)})
            for change in (dict(programs=[]), dict(scripts=["wrong.py"]), dict(observations={})):
                with self.assertRaises(ValueError):
                    title_replacement({name: dict(record, **change)})
        results = title_replacement(records)
        self.assertEqual([row["targets"] for row in results["choices"]], [31]*5)
        self.assertEqual(results["draft"], [[0, 4], [1, 3], [0, 2], [0, 4]])
        self.assertEqual(results["fields"]["review"], 5)
        self.assertEqual(title_replacement({**records, edit: dict(records[edit], state="failed")}), {})

    def test_title_free_space_requires_two_independent_probes_and_a_repeat(self):
        from native_verification import title_buttons, title_storage
        name = "game-title-transition"
        lines = [
            "Title capacity bytes 819200 819199 probes 2 prompts 0 1 1 panel 3",
            "Title capacity bytes 819200 819200 probes 2 prompts 0 0 0 panel 3",
            "Title capacity bytes 819200 819201 probes 2 prompts 0 0 0 panel 3",
            "Title capacity bytes 819200 0 probes 2 prompts 0 1 1 panel 3",
            "Title capacity bytes 819200 4294967296 probes 2 prompts 0 0 0 panel 3",
            "Title capacity bytes 819199 819200 probes 2 prompts 1 0 0 panel 3",
            "Title capacity bytes 0 819199 probes 2 prompts 1 1 1 panel 3",
            "Title storage boot 2 logos 319 menu 6 strokes 2369 selections 14",
            "Title priority menu 1 ......... NNNNNNNNN",
            "Title priority menu 2 .M.MMMMMM CMCMMMMMM",
            "Title priority menu 3 .MMMMM... PMMMMMPPP",
            "Title menu inputs 54 moves 24 actions 15 conflicts 0",
            *(f"Title priority carousel {actor} .RLRARLRBRLRARLR" for actor in range(5)),
            "Title carousel inputs 80 moves 60 confirm 10 cancel 5 conflicts 0",
            *self.replacement_profiles(),
        ]
        output = "\n".join(lines)
        actual = measurements(name, "DOKODEMO_NULL_PCM_V1\n" + output)
        record = dict(programs=["title-transition-tests.exe"], scripts=[], state="passed", observations=actual)
        rows = title_storage({name: record})
        self.assertEqual(len(rows), 7)
        self.assertEqual(rows[1]["menu_warning"], 0)
        actions = title_buttons({name: record})
        self.assertEqual(sum(map(len, actions["menu"])), 54)
        self.assertEqual(sum(map(len, actions["carousel"])), 80)
        self.assertEqual(actions["menu"][5][7], "P")
        self.assertEqual([row[12] for row in actions["carousel"]], ["A"]*5)
        for before, after in (("PMMMMMPPP", "PMMMMMPMP"), ("BRLRARLR", "BRLRBRLR"),
                              ("moves 60", "moves 61"), ("carousel 2", "carousel 3")):
            with self.assertRaises(ValueError):
                measurements(name, output.replace(before, after))
        self.assertEqual(rows[4]["menu_bytes"], 1 << 32)
        self.assertEqual([x["boot_warning"] for x in rows], [0, 0, 0, 0, 0, 1, 1])
        self.assertEqual([x["menu_warning"] for x in rows], [1, 0, 0, 1, 0, 0, 1])
        for line in lines:
            with self.assertRaises(ValueError):
                measurements(name, output.replace(line, ""))
        for bad in (output + "\n" + lines[1], output.replace(lines[0], lines[1]),
                    output.replace("1 0 0 panel", "1 0 1 panel"), output.replace("319", "318"),
                    output.replace("probes 2", "probes 3"), output.replace("panel 3", "panel 2"),
                    output.replace("2369", "0")):
            with self.assertRaises(ValueError):
                measurements(name, bad)
        for key in actual:
            for replacement in (actual[key] + 1, float(actual[key])):
                with self.assertRaises(ValueError, msg=key):
                    title_storage({name: dict(record, observations={**actual, key: replacement})})
        previous = {k: v for k, v in actual.items() if not k.startswith("button_")}
        legacy = {name: dict(record, observations=previous)}
        self.assertEqual(title_storage(legacy, current=False), rows)
        self.assertEqual(title_buttons(legacy, current=False), {})
        with self.assertRaises(ValueError):
            title_buttons(legacy)
        with self.assertRaises(ValueError):
            title_storage({name: dict(record, observations={**actual, "button_menu_6_0": 0})})
        old = {name: dict(record, observations={})}
        self.assertEqual(title_storage(old, current=False), [])
        with self.assertRaises(ValueError):
            title_storage(old)
        with self.assertRaises(ValueError):
            title_storage({name: dict(record, programs=["other.exe"])})
        self.assertEqual(title_storage({name: dict(record, state="failed")}), [])
        self.assertEqual(title_storage({}), [])

    def test_title_clock_notice_includes_text_and_the_other_choice(self):
        from native_verification import title_changes

        name = "game-title-clock"
        lines = [
            "Title validation earlier earlier notices 2 reached carousel",
            "Title validation equal equal notices 1 reached menu",
            "Title validation later earlier notices 1 reached menu",
            "Title validation earlier later notices 0 reached transition",
            "Title validation later later notices 0 reached room",
            "Title mount initial 0 choice 2 present 1 warnings 0 0 room 1",
            "Title mount initial 1 choice 1 present 0 warnings 0 1 room 0",
            "Title mount initial 0 choice 2 present 0 warnings 1 0 room 1",
            "Title slot changes rooms 2 new 1 boot 1 menu 1 withdrawn 1",
            "Title clock earlier/equal/later, 2 changes before validation, notices=4, text pixels=2528, "
            "declined=1, character selection=1, Continue=2, empty room=1, slot unchanged before entry",
        ]
        row = "\n".join(lines)
        actual = measurements(name, row)
        old = {"clock_notices": 4, "changes_before_validation": 2, "text_pixels": 2528,
               "cancelled_replacements": 1, "carousel_entries": 1, "continues": 2, "empty_rooms": 1}
        self.assertEqual({k: actual[k] for k in old}, old)
        record = dict(programs=["post-profile-tests.exe"], scripts=["test_room_readoption.py"],
                      state="passed", observations=actual)
        samples = title_changes({name: record})
        self.assertEqual([x["room"] for x in samples["mount"]], [1, 0, 1])
        self.assertEqual([x["reached"] for x in samples["clock"]], [1, 0, 0, 2, 3])
        self.assertEqual(title_changes({name: dict(record, observations=old)}, current=False), {})
        self.assertEqual(title_changes({name: dict(record, state="failed")}), {})
        with self.assertRaises(ValueError):
            title_changes({name: dict(record, observations=old)})
        with self.assertRaises(ValueError):
            title_changes({name: dict(record, scripts=[])})
        for key in actual:
            for replacement in (actual[key] + 1, float(actual[key])):
                with self.assertRaises(ValueError, msg=key):
                    title_changes({name: dict(record, observations={**actual, key: replacement})})
        for token in (*lines, "earlier", "equal", "later", "2 changes", "notices=4", "2528", "declined=1",
                      "selection=1", "Continue=2", "room=1", "unchanged"):
            with self.assertRaises(ValueError):
                measurements(name, row.replace(token, "-", 1))
        for bad in (row + "\n" + row, row.replace(lines[0], lines[1]), row.replace("withdrawn 1", "withdrawn 0"),
                    row.replace("choice 1", "choice 2"), row.replace("notices 1", "notices 2")):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_title_options_require_mute_at_handoff_and_music_request(self):
        name = "game-readoption"
        slot = "\n".join(self.replacement_slot())
        logs = f"""System music room 9 save_fades 0 return_fades 1 fade_frames 39730 silent_updates 9 title_bank 0 title_update 37
Title options empty text 2 effects 3 music 3
Title options mounted text 3 effects 2 music 1
{slot}
Title options cold text 3 effects 2 music 1
Title options replacement text 3 effects 2 music 1
Title options cancel text 3 effects 2 music 1
Title options apply text 3 effects 0 music 0
Title options handoff text 3 effects 0 music 0
Title options bank0 text 3 effects 0 music 0"""
        for bank in range(9, 14):
            m = measurements(name, logs.replace("room 9", f"room {bank}"))
            self.assertEqual((m["muted_stages"], m["room_bank"], m["save_fades"], m["return_fades"],
                              m["return_frames"], m["silent_updates"], m["title_update"]), (3, bank, 0, 1, 39730, 9, 37))
        for before, after in (("room 9", "room 8"), ("room 9", "room 14"), ("39730", "39729"),
                              ("return_fades 1", "return_fades 2"), ("title_update 37", "title_update 28"),
                              ("silent_updates 9", "silent_updates 8"), ("title_bank 0", "title_bank 1")):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, logs.replace(before, after))
        rows = logs.splitlines()
        for i, stage in enumerate(rows):
            changed = (stage.replace("effects 0", "effects 1").replace("effects 2", "effects 0")
                             .replace("effects 3", "effects 0").replace("save_fades 0", "save_fades 1")
                             .replace("Replacement ", "Replacement invalid ", 1))
            self.assertNotEqual(stage, changed)
            for invalid in ("", changed, stage + "\n" + stage):
                with self.subTest(stage=i, invalid=invalid), self.assertRaises(ValueError):
                    measurements(name, logs.replace(stage, invalid))

    def test_music_banks_require_every_original_index_and_its_frames(self):
        name = "game-music-banks"
        log = """Bank 0 BGM_TITLE frames 8921024
Bank 1 BGM_GUIDE frames 1607043
Bank 2 BGM_DAYORI frames 1713431
Bank 3 BGM_BYE frames 1327428
Bank 4 BGM_ENDING frames 9416482
Bank 5 BGM_TSUSHIN frames 1432640
Bank 6 asa1 frames 1368419
Bank 7 asa2 frames 1305549
Bank 8 asa3 frames 1211886
Bank 9 hiru1 frames 1372984
Bank 10 hiru2 frames 1304239
Bank 11 hiru3 frames 1513704
Bank 12 hiru4 frames 1295383
Bank 13 hiru5 frames 1274440
Bank 14 hiru6 frames 1584603
Bank 15 yuu1 frames 1392550
Bank 16 yuu2 frames 1355904
Bank 17 yuu3 frames 1314457
Bank 18 yoru1 frames 1474305
Bank 19 yoru2 frames 1675076
Bank 20 yoru3 frames 1360269
Bank 21 yoru4 frames 1710832
Bank 22 yoru5 frames 1444075
Bank 23 yoru6 frames 1562103
Bank 24 yoru7 frames 1672083
Music banks 25 loops 24 ending 1 settings 5 streams 625 frames 51610909 samples 1362978774"""
        self.assertEqual(measurements(name, log)["banks"], 25)
        for before, after in (("3 BGM_BYE", "4 BGM_BYE"), ("asa3", "asa1"), ("9416482", "9416481"),
                              ("loops 24", "loops 25"), ("ending 1", "ending 0"),
                              ("settings 5", "settings 4"), ("625", "624"), ("1362978774", "1362978773")):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        lines = log.splitlines()
        for bad in (lines[1:], lines[:-1], lines[:2] + [lines[1]] + lines[2:], lines[:2][::-1] + lines[2:]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))

    def test_trait_history_uses_each_word_before_a_retry(self):
        from native_verification import trait_expiry
        from record_native_run import trait_histories
        lines = [
            "Trait exhaustion rank 903 bit 8 words 8 answers 8 draws 800 contacts 792 retry 1",
            "Trait exhaustion rank 951 bit 9 words 48 answers 96 draws 4800 contacts 4752 retry 1",
            "Trait exhaustion rank 806 bit 21 words 62 answers 62 draws 6200 contacts 6138 retry 1",
        ]
        log = "\n".join(lines)
        counts = trait_histories(0, log)
        self.assertEqual(len(counts), 18)
        self.assertEqual(counts["repeat_trait_951_answers"], 96)
        self.assertEqual(trait_histories(2, ""), {})
        with self.assertRaises(ValueError):
            trait_histories(4, log)
        for i, line in enumerate(lines):
            for bad in ["", lines[i-1], line + "\n" + line, line + " retry 1"]:
                with self.subTest(line=i, row=bad), self.assertRaises(ValueError):
                    trait_histories(0, log.replace(line, bad))
            for n in re.finditer(r"\d+", line):
                bad = line[:n.start()] + str(int(n[0])+1) + line[n.end():]
                with self.subTest(row=bad), self.assertRaises(ValueError):
                    trait_histories(0, log.replace(line, bad))
        def record(values):
            return {"game-toro-lesson-categories": {"state": "passed", "observations": values}}
        self.assertEqual(trait_expiry(record(counts)), counts)
        self.assertEqual(trait_expiry(record({}), current=False), {})
        with self.assertRaises(ValueError):
            trait_expiry(record({}))
        for key in counts:
            bad = {k: v for k, v in counts.items() if k != key}
            for partial in (bad, {**bad, key: True}, {**bad, key: counts[key]+1}):
                with self.subTest(field=key), self.assertRaises(ValueError):
                    trait_expiry(record(partial), current=False)

    def test_timed_room_banks_wait_for_menu_and_retirement(self):
        name = "game-music-rotation"
        log = """Music picker groups 4 current 19 cases 84 draws 84 alternates 8 14 17 24
Timed overlap effects 283 frames 3716288 character 84 frames 5687136 completed 367
Timed music banks 19 draws 84 pairs 73 steady 123016753 fades 6550992 arrivals 124671556 loops 84
Audio arrival banks 13 2 13 starts 3 music_queues 9 editor_voices 35 room_voices 49 silent_keys 0
Audio gift confirm_gain 96 menu_gain 70 cues 12 10 4 6 4 11 5 12 first_activity 1
Rearm state invitation 0 ticks 4 running 0 argument 0 current 14 activity 368
Music rotation banks 13 14 13 waits 600 180 600 outgoing 53 incoming 27 frames 77988 queues 11
Music outing destination 12 rotation 13 away 9 home 13 activities 399 340 fades 3 loads 2 starts 3 quiet 21 56 devices 0
Options audio SE 70 45 15 0 BGM 105 70 35 0 cancel 5 12 home 13
Invitation Audio arrival banks 10 2 10 starts 3 music_queues 9 editor_voices 35 room_voices 52 silent_keys 0
Invitation Audio gift confirm_gain 96 menu_gain 70 cues 12 10 4 6 4 11 5 12 first_activity 1
Rearm state invitation 1 ticks 1 running 1 argument 6 current 9 activity 344
Invitation held controls 6 music 9 menu 0 preload 0
Expiry audio actor 0/4/4 repeats 0 menu 5/0/13 music 10
Diary audio photos 9 12 open 12 turn 6 12 cover 12 delay 35 close 5 12 silent_edges 2 voices 6"""
        routes = [f"Room rotation from {a} draw {b} to {c} offset {d} fade {e} restart {f} simultaneous {g}"
                  for a, b, c, d, e, f, g in rotation_routes()]
        self.assertEqual(len(routes), 84)
        log += "\n" + "\n".join(routes)
        result = measurements(name, log)
        self.assertEqual([result["timed_pick_6_0"], result["timed_pick_6_1"],
                          result["timed_pick_23_5"], result["timed_restart_24"]], [7, 7, 24, 39730])
        for bad in [routes[0], "", routes[1].replace("to 7", "to 8"),
                    routes[1].replace("simultaneous 5", "simultaneous 4"),
                    routes[1].replace("restart 39730", "restart 39729")]:
            with self.subTest(draw=bad), self.assertRaises(ValueError):
                measurements(name, log.replace(routes[1], bad))
        self.assertEqual((result["music_choices"], result["next_bank"], result["tail_frames"]), (84, 14, 77988))
        self.assertEqual((result["timed_pairs"], result["timed_completed"]), (73, 367))
        self.assertEqual(result["timed_expiry_repeats"], 0)
        self.assertEqual((result["timed_diary_voices"], result["timed_diary_silent_edges"],
                          result["timed_diary_delay"]), (6, 2, 35))
        self.assertEqual((result["timed_option_se"], result["timed_option_bgm"]), (4, 4))
        for line in log.splitlines():
            if line.startswith(("Options audio ", "Expiry audio ", "Diary audio ")):
                for value in ("", line + "\n" + line, line[:-1]+"2"):
                    with self.subTest(control=line, replacement=value), self.assertRaises(ValueError):
                        measurements(name, log.replace(line, value))
        for before, after in (("SE 70 45", "SE 70 44"), ("BGM 105", "BGM 104"),
                              ("turn 6 12", "turn 12 6"), ("cover 12", "cover 6"),
                              ("delay 35", "delay 34"), ("silent_edges 2", "silent_edges 1"),
                              ("repeats 0", "repeats 1"), ("menu 5/0/13", "menu 0/4/4")):
            with self.subTest(control=after), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        self.assertEqual((result["timed_menu_switch"], result["timed_invitation_hold"],
                          result["timed_invitation_bank"]), (1, 1, 9))
        for old, new in (("current 14", "current 13"), ("running 0", "running 1"),
                         ("ticks 1 running 1", "ticks 0 running 1"), ("10 2 10", "9 2 9"),
                         ("current 9", "current 10"), ("argument 6", "argument 0"),
                         ("activity 344", "activity 341"), ("held controls 6", "held controls 1"),
                         ("music 9 menu 0", "music 10 menu 0"), ("menu 0", "menu 1"),
                         ("preload 0", "preload 1"), ("Invitation Audio", "Audio")):
            with self.subTest(state=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new))
        for line in log.splitlines():
            if line.startswith(("Rearm ", "Invitation ")):
                for bad in ["", line+"\n"+line]:
                    with self.subTest(line=line, value=bad), self.assertRaises(ValueError):
                        measurements(name, log.replace(line, bad))
        entry = {"state": "passed", "observations": result}
        self.assertEqual(rotation_summary({name: entry}), result)
        self.assertEqual((result["timed_trip_scene"], result["timed_trip_rotation"],
                          result["timed_trip_away"], result["timed_trip_home"]), (12, 13, 9, 13))
        without_diary = dict(entry, observations={k: v for k, v in result.items()
                                                   if not k.startswith("timed_diary_")})
        self.assertEqual(rotation_summary({name: without_diary}, current=False), without_diary["observations"])
        with self.assertRaises(ValueError):
            rotation_summary({name: without_diary})
        without_trip = dict(entry, observations={k: v for k, v in result.items() if not k.startswith("timed_trip_")})
        self.assertEqual(rotation_summary({name: without_trip}, current=False), without_trip["observations"])
        with self.assertRaises(ValueError):
            rotation_summary({name: without_trip})
        trip = next(s for s in log.splitlines() if s.startswith("Music outing "))
        for old, new in (("destination 12", "destination 20"), ("rotation 13", "rotation 14"),
                         ("away 9", "away 14"), ("home 13", "home 8"), ("399 340", "0 340"),
                         ("399 340", "399 1295"), ("quiet 21 56", "quiet 0 56"), ("56 devices", "0 devices"),
                         ("fades 3", "fades 2"), ("loads 2", "loads 1"), ("starts 3", "starts 2"),
                         ("devices 0", "devices 1")):
            with self.subTest(change=new), self.assertRaises(ValueError):
                measurements(name, log.replace(trip, trip.replace(old, new)))
        for broken in ("", trip+"\n"+trip):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(trip, broken))
        for key in result:
            with self.subTest(counter=key), self.assertRaises(ValueError):
                rotation_summary({name: dict(entry, observations={k: v for k, v in result.items() if k != key})})
        old = dict(entry, observations={k: v for k, v in result.items() if not k.startswith("timed_")})
        self.assertEqual(rotation_summary({name: old}, current=False), {})
        with self.assertRaises(ValueError):
            rotation_summary({name: old})
        lines = log.splitlines()
        for i in [1, 2]:
            for replacement in ["", lines[i]+"\n"+lines[i], lines[3-i]]:
                with self.subTest(row=i, replacement=replacement), self.assertRaises(ValueError):
                    measurements(name, log.replace(lines[i], replacement))
            for n in re.finditer(r"\d+", lines[i]):
                changed = lines[i][:n.start()]+str(int(n[0])+1)+lines[i][n.end():]
                with self.subTest(report=changed), self.assertRaises(ValueError):
                    measurements(name, log.replace(lines[i], changed))
        for before, after in (("84 draws", "83 draws"), ("17 24", "17 23"), ("13 2 13", "12 2 12"),
                              ("13 14 13", "13 13 13"), ("13 14 13", "13 14 14"), ("13 14 13", "13 15 13"),
                              ("600 180 600", "600 120 600"), ("53 incoming", "27 incoming"),
                              ("77988", "77987"), ("queues 11", "queues 10")):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in (log + "\n" + log, "\n".join(log.splitlines()[1:])):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_imported_contact_words_are_not_gameplay_transcripts(self):
        from record_native_run import restored_contact_measurements

        routes = ((253, "3379b"), (249, "34042"), (374, "22584"), (371, "22c13"),
                  (368, "23303"), (367, "2361d"), (366, "23a1f"), (354, "25b9b"))
        cases = [f"Restored contact actor 3 bit {bit} mode {mode} rank {rank} site {site} {result}"
                 for bit, (rank, site) in enumerate(routes) for mode, result in enumerate((
                     "early 0 direct 1 retry 0", "early 1 direct 0 retry 1", "early 0 direct 1 retry 0"))]
        log = "\n".join(cases)
        self.assertEqual(restored_contact_measurements(3, log), {
            "restored_guards": 8, "restored_cases": 24, "restored_direct": 16, "restored_retry": 8})
        for actor, bad in ((2, log), (3, ""), (3, log+"\n"+cases[-1]),
                           (3, log.replace(cases[3], cases[4])), (3, log.replace("3379b", "3379c")),
                           (3, log.replace("early 1", "early 0")), (3, log.replace("retry 1", "retry 0"))):
            with self.assertRaises(ValueError):
                restored_contact_measurements(actor, bad)

    def test_imported_robo_flags_follow_first_day(self):
        from record_native_run import restored_contact_measurements

        cases = [f"Restored contact actor 1 bit 71 profile {profile} mode {mode} rank 252 site 37b90 "
                 f"early {int(mode == 1)} direct {int(mode != 1)} retry {int(mode == 1)}"
                 for profile in (0, 1) for mode in (0, 1, 2)]
        log = "\n".join(cases)
        self.assertEqual(restored_contact_measurements(1, log), {
            "restored_guards": 1, "restored_cases": 6, "restored_direct": 4, "restored_retry": 2})
        for bad in (log.replace("bit 71", "bit 15"), log.replace("profile 1", "profile 0"),
                    log.replace(cases[3], cases[4]), log.replace("retry 1", "retry 0")):
            with self.assertRaises(ValueError):
                restored_contact_measurements(1, bad)

    def test_imported_toro_answer_distinguishes_the_seen_bank(self):
        from record_native_run import restored_contact_measurements

        cases = [f"Restored contact actor 0 bit 83 mode {mode} reply {reply} rank 973 site 1e6c8 "
                 f"reversed {int(mode == 1)} direct 1 prior 0"
                 for mode in (0, 1, 2) for reply in (0, 1)]
        log = "\n".join(cases)
        self.assertEqual(restored_contact_measurements(0, log), {
            "restored_guards": 1, "restored_cases": 6, "restored_direct": 6, "restored_reversed": 2})
        for bad in (log.replace("bit 83", "bit 82"), log.replace("reversed 1", "reversed 0"),
                    log.replace(cases[3], cases[4]), log.replace("prior 0", "prior 1")):
            with self.assertRaises(ValueError):
                restored_contact_measurements(0, bad)

    def test_imported_history_measurements_require_all_owners(self):
        import copy
        from native_verification import imported_contact_results

        self.assertEqual(imported_contact_results({}, current=False), {})
        with self.assertRaises(ValueError):
            imported_contact_results({})
        rows = {}
        for actor, guards, cases, direct, other in (
                ("toro", 1, 6, 6, {"restored_reversed": 2}),
                ("robo", 1, 6, 4, {"restored_retry": 2}),
                ("inu", 8, 24, 16, {"restored_retry": 8})):
            rows[f"game-{actor}-vm-branches"] = {
                "state": "passed", "programs": ["room-talk-state-tests.exe"], "scripts": ["test_room_text.py"],
                "observations": dict(restored_guards=guards, restored_cases=cases, restored_direct=direct, **other)}
        self.assertEqual(sum(x["cases"] for x in imported_contact_results(rows).values()), 36)
        for key, value in rows.items():
            for changed in ({}, {"state": "pending"}, {"programs": ["other.exe"]}, {"scripts": []}):
                bad = copy.deepcopy(rows)
                if not changed:
                    del bad[key]
                else:
                    bad[key].update(changed)
                with self.assertRaises(ValueError):
                    imported_contact_results(bad, current=False)
            for field, n in value["observations"].items():
                for change in (True, n-1, float(n), str(n), None):
                    bad = copy.deepcopy(rows)
                    if change is None:
                        del bad[key]["observations"][field]
                    else:
                        bad[key]["observations"][field] = change
                    with self.assertRaises(ValueError):
                        imported_contact_results(bad)
        rows["game-usagi-vm-branches"] = rows["game-inu-vm-branches"]
        with self.assertRaises(ValueError):
            imported_contact_results(rows)

    def test_selected_script_switches_require_all_direct_returns(self):
        name = "game-usagi-vm-branches"
        rows = [f"VM branch actor 2 rank 108 topic 428d0 site 4296a draw {index}/3 second 0/0 "
                f"answer 0/0 message {pc} next 0 response 0 action {act} reaction 0 attempts 1 outcome returned"
                for index, (pc, act) in enumerate([("4297c", 40), ("429a0", 42), ("429c0", 52)])]
        rows.append("VM branches actor 2 trials 3 answers 0 first texts 3 second texts 0 "
                    "direct 3 retries 0 refusals 0 unsupported 0")
        log = "\n".join(rows)
        self.assertEqual(measurements(name, log)["direct_returns"], 3)
        for token in ("actor 2", "108", "4296a", "1/3", "429a0", "52", "attempts 1", "direct 3", "unsupported 0"):
            with self.subTest(field=token), self.assertRaises(ValueError):
                measurements(name, log.replace(token, "?"))
        for bad in (rows[1:], rows[:-1], [rows[0], *rows], [rows[1], rows[0], *rows[2:]]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(bad))

    def test_situations_cannot_be_credited_by_totals_alone(self):
        for who, line in (("robo", "actor 1 trials 28 answers 54 direct 24 retries 4 fixture 27 received 1"),
                          ("kaeru", "actor 4 trials 32 answers 128 direct 32 retries 0 warmups 4 prior-visit-fixture 1")):
            with self.subTest(who=who), self.assertRaises(ValueError):
                measurements(f"game-{who}-vm-situations", f"VM situations {line} unsupported 0")

    def test_save_owners_are_measured_in_both_directions(self):
        actors = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")
        states = "\n".join(f"Save fields {who} exports=26 imports=26 refused=26 version=1 version-refused=1"
                           for who in actors)
        layout = """Save layout Toro builder=8D1FD GAME46=8D382 GAME47=8D39A fields=26 version=2004-11-16
Save layout Robo builder=6B0C2 GAME46=6B247 GAME47=6B25F fields=26 version=2004-11-16
Save layout Usagi builder=66FA3 GAME46=67128 GAME47=67140 fields=26 version=2004-11-16
Save layout Inu builder=6B17A GAME46=6B2FF GAME47=6B317 fields=26 version=2004-11-16
Save layout Kaeru builder=6AF8B GAME46=6B110 GAME47=6B128 fields=26 version=2004-11-16"""
        data = measurements("game-save-fields", states)
        self.assertEqual((data["exports"], data["imports"], data["refusals"]), (130, 130, 130))
        self.assertEqual(measurements("game-save-field-layout", layout)["source_fields"], 130)
        for test, log, tokens in (("game-save-fields", states, ("exports=26", "imports=26", "refused=26",
                                                             "version-refused=1", "Kaeru")),
                                  ("game-save-field-layout", layout, ("6AF8B", "67128", "8D39A", "fields=26",
                                                                     "2004-11-16", "Usagi"))):
            for token in tokens:
                with self.subTest(field=token), self.assertRaises(ValueError):
                    measurements(test, log.replace(token, "?"))
            for bad in (log.split("\n", 1)[1], log + "\n" + log, "\n".join(reversed(log.splitlines()))):
                with self.assertRaises(ValueError):
                    measurements(test, bad)

    def test_guest_phone_preserves_empty_text_on_both_cancellations(self):
        name = "game-toro-visitor-phone-revise"
        lines = ["Phone request actor 0 choices 4 fields 140 unchanged cards 100"]
        for reply, editors, reviews, status in (("phone-revise", 2, 2, "corrected"),
                                                ("phone-cancel", 1, 0, "empty-string"),
                                                ("phone-withdraw", 1, 1, "empty-string")):
            lines += [
                f"Phone visit actor 0 reply {reply} row 601 mask 2 editors {editors} reviews {reviews} "
                f"refusals 0 fields 140 acknowledgements 1 saved {status}",
                f"First visitor actor 0 reply {reply} choices {7+reviews} lines 22 mentions 5 "
                "updates 1 resumed 3674 contacts 1 ASC 373",
                f"Guest confirm actor 0 reply {reply} delay 1 count 1 volume 128",
                "Name conflict actor 0 row 601 editor 410 messages 2 referrals 1 reopened 518",
                "Visitor retry actor 0 choices 2 owner mentions 2 ASC 373",
                "Restored guest actor 0 unchanged cards 100",
                f"Verified actor 0 visitor reply {reply} across three six-file saves"]
        log = "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["phone_empty"], result["phone_corrections"], result["phone_reloads"]), (2, 1, 3))
        for bad in ("editors 2", "reviews 0", "reviews 1", "empty-string", "corrected", "phone-withdraw",
                    "acknowledgements 1", "choices 9"):
            with self.subTest(field=bad), self.assertRaises(ValueError):
                measurements(name, log.replace(bad, "?"))

    def test_guest_phone_requires_both_replies_and_restored_cards(self):
        for actor, key in enumerate(("toro", "robo", "usagi", "inu", "kaeru")):
            name = f"game-{key}-visitor-phone"
            lines = [f"Phone request actor {actor} choices 4 fields 140 unchanged cards 100"]
            messages = 3 if actor in (2, 4) else 2
            for reply, shared in (("phone", 1), ("phone-private", 0)):
                lines += [
                    f"Phone visit actor {actor} reply {reply} row 601 mask 2 editors {shared} "
                    f"reviews {shared} refusals {1-shared} fields 140",
                    f"First visitor actor {actor} reply {reply} choices {7+shared} lines 22 mentions 5 "
                    "updates 1 resumed 3674 contacts 1 ASC 373",
                    f"Guest confirm actor {actor} reply {reply} delay 1 count 1 volume 128",
                    f"Name conflict actor {actor} row 601 editor 410 messages {messages} "
                    f"referrals {messages-1} reopened 518",
                    f"Visitor retry actor {actor} choices 2 owner mentions 2 ASC 373",
                    f"Restored guest actor {actor} unchanged cards 100",
                    f"Verified actor {actor} visitor reply {reply} across three six-file saves"]
            log = "\n".join(lines)
            measures = measurements(name, log)
            self.assertEqual((measures["phone_reloads"], measures["phone_lines"]), (2, 44))
            for bad in (lines[1:], lines[:-1], lines + lines[-1:], lines[:8] + lines[1:8]):
                with self.assertRaises(ValueError):
                    measurements(name, "\n".join(bad))
            for field in ("actor", "reviews 1", "editors 0", "mask 2", "refusals 1", "unchanged cards 100",
                          "choices 7", "fields 140", "row 601", "volume 128", "resumed 3674"):
                with self.subTest(field=field), self.assertRaises(ValueError):
                    measurements(name, log.replace(field, "?"))

    def test_robo_needs_the_local_visit_before_the_phone_topic(self):
        name = "game-robo-visitor-35023"
        log = """Phone request actor 1 choices 4 fields 140 unchanged cards 100
Phone visit actor 1 reply phone row 601 mask 2 editors 1 reviews 1 refusals 0 fields 140
Selection 1 site 67d80 topic 1168f row -1
Selection 2 site 67e98 topic 5bdb8 row -1
Robo visitor reply phone row 601 eligible 1 report 1168f dispatcher 5bdb8 topic 35023 message 350de answers 2 attempts 1 usage 2 contacts 2 save 1
Robo visitor reload reply phone cards 100 questions 20 contacts 0 save 1
Phone visit actor 1 reply phone-private row 601 mask 2 editors 0 reviews 0 refusals 1 fields 140
Selection 1 site 67d80 topic 1168f row -1
Selection 2 site 67e98 topic 5bdb8 row -1
Robo visitor reply phone-private row 601 eligible 0 report 1168f dispatcher 5bdb8 topic 35023 message 3a21e answers 0 attempts 2 usage 1 contacts 2 save 1
Robo visitor reload reply phone-private cards 100 questions 20 contacts 0 save 1
Verified ROBO 35023 after shared and withheld local phone replies in eight processes"""
        self.assertEqual(measurements(name, log)["phone_contacts"], 4)
        for key in ("reply phone-private", "Selection 2", "attempts 2", "usage 2", "350de", "3a21e",
                    "actor 1", "questions 20", "eligible 0", "save 1", "5bdb8"):
            with self.subTest(field=key), self.assertRaises(ValueError):
                measurements(name, log.replace(key, "?", 1))

    def test_archive_requires_save_on_close_and_previous_owner_after_replacement(self):
        name = "game-room-memories"
        log = """Archive write menus 2 copies 3 slots 1 10 refused 1 accepted 1 unchanged 8 bytes 12392 event 9 saves 1
Archive cold menus 2 slots 1 10 pages 2 retained 2 copies 0 saves 0
Archive replacement actor 1 owner 0 retained 10 bytes 61960 slot 1 photo 12 writes 0 archive 7/13 current 6/12 recorded 1 revealed 0
Archive installations 3 transferred 6 preserved 6"""
        result = measurements(name, log)
        self.assertEqual((result["copied_banks"], result["saves"], result["cold_pages"],
                          result["retained_bytes"], result["transferred"]), (2, 1, 2, 61960, 6))
        self.assertEqual(measurements(name, log.replace("pages 2", "pages 56"))["cold_pages"], 56)
        for before, after in (("copies 3", "copies 2"), ("1 10", "1 1"), ("refused 1", "refused 0"),
                              ("unchanged 8", "unchanged 7"), ("event 9", "event 8"), ("pages 2", "pages 0"),
                              ("pages 2", "pages 3"), ("pages 2", "pages 58"), ("saves 0", "saves 1"),
                              ("owner 0", "owner 1"), ("retained 10", "retained 9"), ("61960", "61959"),
                              ("archive 7/13", "archive 16/13"), ("current 6/12", "current 7/13"),
                              ("current 6/12", "current 6/13"), ("recorded 1", "recorded 0"),
                              ("revealed 0", "revealed 1"), (" archive 7/13 current 6/12 recorded 1 revealed 0", ""),
                              ("transferred 6", "transferred 5"), ("preserved 6", "preserved 0"),
                              (log, log+"\n"+log), (log, log.partition("\n")[2])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))

    def test_frame_audio_matches_dispatch_and_null_voice_timing(self):
        name = "game-audio-frame"
        log = """Audio title silence 356 title 393 confirm 512 cues 4 0 fade 27 guide 585 voice 621 pose 62
Audio title gains 105 52 105 recovery 14 voice_ends 1 music_queues 5
Audio arrival banks 9 2 9 starts 3 music_queues 9 editor_voices 35 room_voices 46 silent_keys 0
Audio gift confirm_gain 96 menu_gain 70 cues 12 10 4 6 6 4 11 10 4 6 4 11 10 4 6 6 6 4 11 10 6 4 11 10 6 4 11 5 12 first_activity 1
Contact Circle serial 1 delay 1 confirms 1 gain 96 music_queues 9
Audio stress channels 6 music 1 menu 4 character 1 paused 6 ended 5 loop_wraps 2 unavailable 1
Audio delivery controlled_overlap ports 59 57 frames 50416 tail 1192 settings 5 muted 1 ended 5 reused 4 bgm 1
Audio ending levels 5 ramps 4 muted 1 fade_lead 40 staff 5 frames 9416482 loops 0
Motion ASC 309 step 8 key 0/3/0 volume 70 queued 1
Motion ASC 309 step 30 key 0/1/11 volume 80 queued 0
Motion ASC 445 step 18 key 1/0/228 volume 3 queued 0
Motion ASC 444 step 1 key 3/0/1 volume 255 queued 0
Motion ASC 39 step 12 key 5/3/23 volume 50 queued 0
Motion absent 4 audible 1 bgm_queues 1"""
        result = measurements(name, log)
        self.assertEqual((result["contact_confirms"], result["contact_delay"], result["contact_gain"]), (1, 1, 96))
        confirmation = "Contact Circle serial 1 delay 1 confirms 1 gain 96 music_queues 9"
        for bad in ["", confirmation + "\n" + confirmation, confirmation.replace("delay 1", "delay 0"),
                    confirmation.replace("gain 96", "gain 128"), confirmation.replace("queues 9", "queues 10")]:
            with self.assertRaises(ValueError):
                measurements(name, log.replace(confirmation, bad))
        self.assertEqual((result["motion_cues"], result["motion_silent"], result["motion_voices"],
                          result["motion_bgm_queues"]), (5, 4, 1, 1))
        for before, after in (("volume 70 queued 1", "volume 70 queued 0"), ("volume 255 queued 0", "volume 255 queued 1"),
                              ("volume 3 queued", "volume 100 queued"), ("1/0/228", "1/0/229"),
                              ("step 30 key", "step 29 key"), ("bgm_queues 1", "bgm_queues 2")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        self.assertEqual((result["music_start"], result["voice_start"], result["gain_recovery"]),
                         (393, 621, 14))
        self.assertEqual((result["stress_channels"], result["stress_ends"], result["stress_wraps"]),
                         (6, 5, 2))
        self.assertEqual((result["arrival_starts"], result["arrival_queues"], result["gift_cues"]), (3, 9, 29))
        self.assertEqual((result["delivery_music_overlaps"], result["delivery_frames"], result["delivery_tail"]),
                         (5, 50416, 1192))
        self.assertEqual((result["closing_levels"], result["closing_ramps"], result["closing_muted"],
                          result["fade_lead"], result["staff_tracks"], result["staff_frames"],
                          result["staff_loops"]), (5, 4, 1, 40, 5, 9416482, 0))
        for bad in (log.replace("fade_lead 40", "fade_lead 4"), log.replace("9416482", "9416481"),
                    log.replace("loops 0", "loops 1"), log.replace("ramps 4", "ramps 3"),
                    log.rsplit("\n", 1)[0], log.replace("bgm 1", "bgm 0"), log.replace("tail 1192", "tail 0"),
                    log.replace("controlled_overlap", "event"), log + "\n" + log.splitlines()[-1]):
            with self.assertRaises(ValueError):
                measurements(name, bad)
        for bank in range(9, 14):
            alt = log.replace("9 2 9", f"{bank} 2 {bank}")
            self.assertEqual(measurements(name, alt)["room_bank"], bank)
        for before, after in (("9 2 9", "9 2 10"), ("9 2 9", "14 2 14"), ("96 menu_gain 70", "70 menu_gain 96"),
                              ("editor_voices 35", "editor_voices 0"), ("room_voices 46", "room_voices 8"),
                              ("first_activity 1", "first_activity 0"), ("10 4 6", "6 4 10"),
                              ("6 6 4 11", "6 6 11 4"), ("11 10 6 4 11 5", "11 6 4 11 5"),
                              ("silence 356", "silence 355"), ("393", "394"), ("cues 4 0", "cues 0 4"),
                              ("voice 621", "voice 622"), ("52 105", "52 52"), ("recovery 14", "recovery 0"),
                              ("paused 6", "paused 5"), ("ended 5", "ended 4"), ("loop_wraps 2", "loop_wraps 1"),
                              ("unavailable 1", "unavailable 0"), (log, log+"\n"+log), (log, log.partition("\n")[2])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))

    def test_effect_catalog_requires_all_notes_and_completed_channels(self):
        name = "game-effect-voices"
        log = """Null queue unavailable 3 refused 5 generations 5 paused 1 resumed 1
Effect motion 4/5 banks 5 volume 80 ticks 2560 1920 1280 1600 1920
Effect cue timeline 1860 past_end 4 sha256 4f4acef2fb3f3ff2b3df79addc561969b74803ad226b8cb8eccfdc5c35072009
Effect DAK commands 1860 keys 204 dry_variants 552 absent 4 scaled 2760 stereo 25113340
Effect bank 0 dry 57 samples 766444 absent 1
Effect bank 1 dry 44 samples 595224 absent 1
Effect bank 2 dry 48 samples 594524 absent 0
Effect bank 3 dry 47 samples 638344 absent 1
Effect bank 4 dry 51 samples 649012 absent 0
Effect bank 5 dry 36 samples 472740 absent 1
Effect reference banks 6 dry 283 stereo 283 frames 3716288 gain 93
Effect motion 4/5 completed 5 frames 159880
Effect catalogue extra 65 frames 881468 zero_gain 27 zero_frames 268884
Effect CComCap sequence 1 second 3925 stops 70075 73162 frames 76249 ended 5 muted 1
Effect CComCap sequence 3 second 0 stops 16660 33320 frames 33320 ended 5 muted 1
Effect standalone D1 keys 14 requests 140 parallel 9 new_frames 0
Effect roulette cells 30 spins 50 clicks 4250 started 4300 muted 860
Effects banks 6 notes 283 absent 4 scaled 14150 menu 75 stereo 186970660 concurrent 4 ended 4 reused 1
Actor sounds runs=3 updates=100 events=5 sha256=a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1
Actor playback started=4 missing=1 overlaps=2 peak=3 reused=1 frames=1000"""
        result = measurements(name, log)
        self.assertEqual((result["cue_hash_7"], result["cue_frames"]), (0xa1a1a1a1, 1000))
        for bad in (log.replace("missing=1", "missing=0"), log.replace("a1a1", "a1"),
                    log.replace("peak=3", "peak=2"), log.replace("Actor sounds", "Skipped")):
            with self.assertRaises(ValueError):
                measurements(name, bad)
        self.assertEqual((result["stereo_frames"], result["absent_keys"], result["se_settings"]),
                         (186970660, 4, 5))
        self.assertEqual((result["dak_keys"], result["dak_dry_variants"], result["dak_stereo_frames"]),
                         (204, 552, 25113340))
        self.assertEqual((result["reference_banks"], result["reference_clips"], result["reference_frames"],
                          result["reference_gain"]), (6, 283, 3716288, 93))
        from render_native_coverage import effect_reference
        row = dict(state="passed", programs=["title-transition-tests.exe"], scripts=[], observations=result)
        status = dict(run={"tests": {name: row}}, tests={name: "passed"}, stale=[],
                      verified_targets=True, motion_sounds=[])
        self.assertEqual(effect_reference(status), dict(banks=6, clips=283, frames=3716288, gain=93))
        for bad in (dict(stale=["old"]), dict(verified_targets=False), dict(tests={name: "failed"})):
            self.assertIsNone(effect_reference(dict(status, **bad)))
        for bad in (dict(programs=[]), dict(scripts=["test_room_text.py"]), dict(state="failed"),
                    dict(observations={k: v for k, v in result.items() if k != "reference_frames"}),
                    dict(observations=dict(result, reference_gain=92)),
                    dict(observations=dict(result, reference_clips=283.0)),
                    dict(observations=dict(result, notes=282))):
            self.assertIsNone(effect_reference(dict(status, run={"tests": {name: dict(row, **bad)}})))
        self.assertEqual((result["motion_45_completions"], result["motion_45_frames"]), (5, 159880))
        self.assertEqual((result["roulette_cells"], result["roulette_spins"], result["roulette_clicks"],
                          result["roulette_starts"], result["roulette_muted"]), (30, 50, 4250, 4300, 860))
        wheel = next(line for line in log.splitlines() if line.startswith("Effect roulette "))
        for bad in ("roulette cells 29", "spins 49", "clicks 4249", "started 4299", "muted 859"):
            key = bad.rsplit(" ", 1)[0]
            with self.subTest(field=key), self.assertRaises(ValueError):
                measurements(name, log.replace(wheel, re.sub(key + r" \d+", bad, wheel)))
        self.assertEqual((result["catalogue_extra"], result["zero_gain_notes"], result["zero_gain_frames"]),
                         (65, 27, 268884))
        self.assertEqual((result["stop_keys"], result["stop_calls"], result["parallel_voices"],
                          result["stop_frames"]), (14, 140, 9, 0))
        self.assertEqual((result["cap_sequences"], result["cap_completed"], result["cap_muted"],
                          result["cap_final_wait_frames"]), (2, 10, 2, 3087))
        self.assertEqual((result["unavailable_devices"], result["refused_opens"],
                          result["queue_generations"], result["pause_resumes"]), (3, 5, 5, 1))
        for before, after in (("unavailable 3", "unavailable 2"), ("refused 5", "refused 4"),
                              ("generations 5", "generations 4"), ("resumed 1", "resumed 0"),
                              ("absent 1", "absent 0"), ("638344", "638343"), ("dry 48", "dry 47"),
                              ("186970660", "186970658"), ("ended 4", "ended 3"), ("reused 1", "reused 0"),
                              ("menu 75", "menu 74"), ("scaled 14150", "scaled 283"),
                              ("dry 36 samples 472740", "dry 23 samples 382916"),
                              ("reference banks 6", "reference banks 5"), ("dry 283", "dry 282"),
                              ("stereo 283", "stereo 282"), ("3716288", "3716287"), ("gain 93", "gain 92"),
                              ("commands 1860", "commands 1769"), ("dry_variants 552", "dry_variants 535"),
                              ("scaled 2760", "scaled 2759"), ("25113340", "25113339"),
                              altered_cue_hash(log), ("past_end 4", "past_end 3"),
                              ("volume 80", "volume 100"), ("1280 1600", "1600 1280"),
                              ("completed 5", "completed 4"), ("159880", "159879"),
                              ("extra 65", "extra 69"), ("zero_gain 27", "zero_gain 26"),
                              ("zero_frames 268884", "zero_frames 0"),
                              ("second 3925", "second 0"), ("70075 73162", "70075 70075"),
                              ("frames 76249", "frames 73162"), ("16660 33320", "16660 16660"),
                              ("ended 5 muted 1", "ended 4 muted 1"),
                              ("D1 keys 14", "D1 keys 13"), ("requests 140", "requests 139"),
                              ("parallel 9", "parallel 8"), ("new_frames 0", "new_frames 1"),
                              (log, log + "\n" + log), (log, log.partition("\n")[2])):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))

    def test_static_actor_grid_counts_only_requested_commands(self):
        import xml.etree.ElementTree as ET
        from render_native_status_images import dense_panels
        parts = []
        palette = {mark: ("#444444", mark) for mark in "DRTN.EL"}
        grid = {"Toro": "DRTNE.L", "Kuro": "E.D.RNL"}
        dense_panels(parts, 0, 0, 600, 4, grid, palette, 5, "motion")
        image = ET.fromstring("<svg>"+"".join(parts)+"</svg>")
        paths = image.findall("path")
        self.assertEqual(len(paths), 13)
        self.assertTrue(all(p.get("data-series") == "motion" and p.get("d").count("M") ==
                            int(p.get("data-count")) for p in paths))
        self.assertEqual(sum(int(p.get("data-count")) for p in paths), 14)
        self.assertEqual([x.text for x in image.findall("text")], ["Toro", "4/7", "Kuro", "3/7"])

    def test_actor_command_endings_use_uninterrupted_control_flow(self):
        from test_room_motion_source import normal_release
        table = {20: [0x8030, 0x8001, 21, 0x8000], 21: [0x8020, 1, 0x8010, 4, 8, 0x8021, 0x8000],
                 22: [0x8020, 0, 0x8010, 7, 0, 0x8021, 0x8000],
                 23: [0x8043, 0x8001, 22, 0x8000], 24: [0x8001, 21], 25: [0x8001, 25]}
        self.assertEqual("".join(normal_release(table, i) for i in range(20, 25)), "DDRDT")
        table[26] = [0x8030, 0, 1, 0x8020, 0, 0x8021, 0x8000]
        self.assertEqual(normal_release(table, 26), "G")
        with self.assertRaises(ValueError):
            normal_release(table, 25)

    def test_actor_admission_and_release_match_each_source_position(self):
        from native_verification import ASC_ENTRIES, actor_command_summary
        from record_native_run import command_measurements
        plans, runs = [], []
        for i in range(6):
            row = list(("L"*(12 if i == 5 else 13)).ljust(ASC_ENTRIES, "."))
            row[19:24] = "DRTNE"
            if i == 5:
                row[252:260] = "DDDRDDRR"
            plan = "".join(row)
            result = plan.translate(str.maketrans("ELN", "..D"))
            plans.append(f"Command plan {i} states={plan}")
            runs.append(f"Command run {i} steps=120 longest=50 states={result}")

        source = command_measurements("\n".join(plans), False)
        live = command_measurements("\n".join(runs), True)
        source["commands"] = 77+6*4+8
        tests = {
            "game-motion-source": dict(programs=[], scripts=["test_room_motion_source.py"],
                                       observations=source, state="passed"),
            "game-actor-commands": dict(programs=["cold-room-actor-tests.exe"], scripts=[],
                                        observations=live, state="passed"),
        }
        groups = actor_command_summary(tests)
        self.assertEqual([x["requests"] for x in groups], [4]*5+[12])
        self.assertEqual((groups[0]["empty"], groups[0]["unused"], groups[5]["loops"]), (1, 1, 4))
        for target, key, value in ((source, "commands", 108), (live, "commands", 31), (live, "asc_grid_0_1", 0),
                                   (source, "asc_grid_1_0", 0), (live, "asc_grid_3_80", 1 << 42),
                                   (source, "asc_grid_0_79", 7), (source, "asc_grid_4_79", False),
                                   (live, "asc_updates_2", 10), (live, "asc_longest_4", 20001),
                                   (live, "asc_grid_1_0", 1), (live, "loops", 8)):
            old = target[key]
            with self.subTest(key=key), self.assertRaises(ValueError):
                target[key] = value
                actor_command_summary(tests)
            target[key] = old
        # An unrelated scene can legitimately grow a resident bank. Its
        # exact size must still match both independent command traces.
        for companion in ("toro", "robo", "usagi", "inu", "kaeru"):
            key = f"game-{companion}-scene-jobs"
            tests[key] = dict(state="passed", observations={"original_commands": ASC_ENTRIES, "matched_commands": 17})
        self.assertEqual(groups, actor_command_summary(tests))
        toro = tests["game-toro-scene-jobs"]["observations"]
        inu = tests["game-inu-scene-jobs"]["observations"]
        toro["matched_commands"], inu["matched_commands"] = 16, 18
        with self.assertRaisesRegex(ValueError, "bank disagree for toro"):
            actor_command_summary(tests)
        toro["matched_commands"] = 17
        with self.assertRaisesRegex(ValueError, "bank disagree for inu"):
            actor_command_summary(tests)
        inu["matched_commands"] = 17
        # A swap preserves the total number of running loops and returns.
        swapped = "\n".join(runs).replace("DRTD", "RDTD", 1)
        tests["game-actor-commands"]["observations"] = command_measurements(swapped, True)
        with self.assertRaises(ValueError):
            actor_command_summary(tests)
        for log in (runs[:-1], [runs[0], *runs], [runs[1], *runs[1:]], [runs[0][:-1], *runs[1:]]):
            with self.assertRaises(ValueError):
                command_measurements("\n".join(log), True)

    def test_motion_banks_distinguish_direct_calls_from_isolated_entries(self):
        log = """Motion bank 0 commands 89,90,263,264,510,540 isolated 1062,1063,1193,1263
Motion bank 1 commands 89,90,263,264,510,540,902,903,1023,1024 isolated 1062,1063,1193,1202,1205,1263
Motion bank 2 commands 89,90,263,264 isolated 1062,1063,1263
Motion bank 3 commands 89,90,263,264 isolated 1062,1063,1263
Motion bank 4 commands 89,90,263,264,902,903,1023,1024 isolated 1062,1063,1203,1205,1263
Motion bank 5 commands 255,257,258 isolated 1264,1266,1267
Motion cue timeline 1860 past_end 4 sha256 4f4acef2fb3f3ff2b3df79addc561969b74803ad226b8cb8eccfdc5c35072009
Motion inventory clips=1072 commands=7764 direct=35 effects=24 files=1083 keys=25 textures=119"""
        from record_native_run import motion_source_measurements as read
        result = read(log)
        self.assertEqual((result["direct"], result["effects"], result["keys"]), (35, 24, 25))
        for before, after in (("bank 0", "bank 1"), ("255,257,258", "255,258,257"), ("1203", "1202"),
                              ("89,90", "89,1062"), ("bank 5", "bank 4"), ("25 textures", "24 textures"),
                              ("textures=119", "textures=118"), altered_cue_hash(log),
                              ("past_end 4", "past_end 5"), (log, log+"\n"+log)):
            with self.subTest(field=before), self.assertRaises(ValueError):
                read(log.replace(before, after, 1))

    def test_effect_index_skips_operands_and_stops_at_the_command_end(self):
        from test_room_motion_source import effect_commands
        frames = {18: [0x8010, 31, 8, 0x8000],
                  19: [0x8030, 0x8010, 31, 0x8000, 0x8010, 31, 8]}
        self.assertEqual(effect_commands(frames, {31}), {18: {31}})
        for words in ([0x8010, 31], [0x8123, 31, 8, 0x8000], [0x8010, 29, 8, 0x8000]):
            with self.subTest(words=words), self.assertRaises(ValueError):
                effect_commands({18: words}, {31})

    def test_motion_clips_include_every_key_and_both_terminals(self):
        from record_native_run import motion_clip_measurements as read
        timeline = (((1062, 9), (1063, 1), (1193, 2), (1263, 4)),
                    ((1062, 9), (1063, 1), (1193, 2), (1202, 4), (1205, 4), (1263, 4)),
                    ((1062, 9), (1063, 1), (1263, 4)), ((1062, 9), (1063, 1), (1263, 4)),
                    ((1062, 9), (1063, 1), (1203, 3), (1205, 3), (1263, 4)),
                    ((1264, 3), (1266, 3), (1267, 3)))
        lines = []
        for actor, clips in enumerate(timeline):
            for cmd, effect in clips:
                n = 2 if cmd == 1264 else 1
                lines.append(f"actor={actor} asc={cmd} effect={effect} instances={n} retired={n} visible_pixel_samples=1")
        lines.append("Motion clips: entries=24 keys=25 terminal=2")
        log = "\n".join(lines)
        result = read(log)
        self.assertEqual((result["rendered"], result["retired"], result["terminal_keys"]), (25, 25, 2))
        for before, after in (("actor=1 asc=1202", "actor=0 asc=1202"), ("instances=2", "instances=1"),
                              ("retired=2", "retired=1"), ("terminal=2", "terminal=1"), ("effect=3", "effect=4"),
                              ("samples=1", "samples=0"), (lines[0], lines[1]), (lines[-1], ""), (log, log+"\n"+log)):
            with self.subTest(field=before), self.assertRaises(ValueError):
                read(log.replace(before, after, 1))

    def test_motion_sequences_run_both_exits_and_retire_overlaps(self):
        from record_native_run import motion_sequence_measurements as read
        log = []
        for actor, commands in enumerate(((89, 263, 264, 510, 540), (89, 263, 264, 510, 540, 902, 903, 1023, 1024),
                                          (89, 263, 264), (89, 263, 264), (89, 263, 264, 902, 903, 1023, 1024),
                                          (255, 257, 258))):
            for cmd in commands:
                for stop in range(2 if cmd >= 540 else 1):
                    count = {89: 3, 263: 1, 264: 1, 510: 8, 540: 1-stop, 257: 1, 258: 1}.get(cmd, 2)
                    peak = 2 if cmd in (89, 255, 510) else int(count != 0)
                    log.append(f"Motion sequence: actor={actor} command={cmd} exit={stop} keys={count} "
                               f"retired={count} peak={peak} frames={300 if stop else 800}")
        log.append("Motion sequences: commands=35 sequences=40 exits=10 keys=79 retired=79")
        output = "\n".join(log)
        result = read(output)
        self.assertEqual((result["sequences"], result["interrupts"], result["overlaps"]), (40, 10, 8))
        for before, after in (("actor=0", "actor=1"), ("retired=3", "retired=2"), ("peak=2", "peak=1"),
                              ("exit=1", "exit=0"), ("keys=0", "keys=1"), ("frames=300", "frames=800"),
                              (log[0], log[1]), (log[-1], ""), ("keys=79", "keys=80"), ("command=510", "command=511")):
            with self.subTest(field=before), self.assertRaises(ValueError):
                read(output.replace(before, after, 1))

    def test_solar_boundaries_include_fixed_scenes_and_both_edges(self):
        name = "game-destination-seasons"
        events = ["Solar clock changeovers 12 minutes 10080"]
        for scene in range(1, 20):
            for period, variant in ((5, 0), (0, 0), (1, 1), (2, 1), (3, 2), (4, 0)):
                resource = 30 + 3 * scene + variant
                fixed = scene == 7 or (scene in (3, 8) and variant == 0)
                events.append(f"Solar scene {scene} period {period} resource {resource} "
                              f"tracks {0 if fixed else 7} samples 14")
        events.append("Solar frames 1596 scenes 19 periods 6 rows 7 edges 2")
        text = "\n".join(events)
        result = measurements(name, text)
        self.assertEqual((result["resources"], result["frames"], result["frames_without_light_track"]),
                         (57, 1596, 168))
        for old, new in (("10080", "10079"), ("tracks 0", "tracks 7"), ("period 0", "period 5"),
                         ("resource 67", "resource 66"), ("samples 14", "samples 13"),
                         (events[-1], ""), (events[1], events[1] + "\n" + events[1])):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, text.replace(old, new, 1))

    def test_reads_timings_and_hashes_only(self):
        tests, elapsed = read_logs(*minimal_logs())
        self.assertEqual(elapsed, 1000)
        self.assertEqual(tests["example"]["duration_ms"], 500)
        self.assertNotIn("An example", str(tests))

    def test_duplicate_missing_disabled_and_inconsistent_tests(self):
        xml, log, commands = minimal_logs()
        examples = [
            (xml.replace(b"example", b"unmapped"), log),
            (xml.replace(b' time="0.5"', b' time="NaN"'), log),
            (xml.replace(b'status="run"', b'status="notrun"'), log),
            (xml.replace(b'/>', b'><skipped/></testcase>'), log),
            (xml.replace(b'/>', b'><failure/></testcase>'), log),
            (xml.replace(b"</testsuite>", b'<testcase name="example"/></testsuite>'), log),
            (xml, log.replace(b"AUDIO=null", b"AUDIO=other")),
            (xml, log.replace(b"Passed", b"***Failed")),
            (xml, log.replace(b"Start 1", b"Start 2")),
            (xml, log + log),
        ]
        for data, console in examples:
            with self.subTest(data=data, console=console):
                with self.assertRaises(ValueError):
                    read_logs(data, console, commands)

    def test_failed_checks_are_not_passes(self):
        xml, log, commands = minimal_logs()
        xml = xml.replace(b'failures="0"', b'failures="1"').replace(b'"run"', b'"fail"')
        tests, _ = read_logs(xml.replace(b'/>', b'><failure/></testcase>'), log.replace(b"Passed", b"***Failed"), commands)
        self.assertEqual(tests["example"]["state"], "failed")

    def test_midnight_contact_needs_two_dates_and_the_actual_next_action(self):
        for i, (key, choices) in enumerate(zip(("toro", "robo", "usagi", "inu", "kaeru"), (4, 5, 12, 5, 2))):
            name = f"game-{key}-midnight-contact"
            rows = [
                f"After midnight actor {i} day 2 released 1 free 1 before 3 after 3",
                f"Midnight contact actor {i} day 1->2 topics a b resets 1 event 0 choices 0 returns 0 "
                "contacts 2 diary 1 saved 1 cold 2->2",
                f"After midnight actor {i} day 13 released 52 free 1 before 1 after 1",
                f"Midnight contact actor {i} day 12->13 topics c d resets 1 event 2 choices {choices} returns 1 "
                "contacts 3 diary 2 saved 1 cold 13->13"]
            log = "\n".join(rows)
            self.assertEqual(measurements(name, log), {
                "crossings": 2, "contacts": 4, "scheduled_returns": 1, "scheduled_choices": choices,
                "daily_resets": 2, "cold_reads": 2, "max_release": 52})
            for token in ("day 1->2", "day 12->13", "free 1", "diary 1", "diary 2", "contacts 3",
                          "after 3", "resets 1", "event 2", "returns 1", "cold 2->2", "cold 13->13",
                          f"actor {i}", f"choices {choices}", "saved 1"):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(token, "-", 1))
            for bad in (rows[::-1], rows[1:], rows + rows[:1], rows[:2] * 2):
                with self.assertRaises(ValueError):
                    measurements(name, "\n".join(bad))
            for bad in (log.replace("52 free", "60 free"), log.replace("a b", "a 0")):
                with self.assertRaises(ValueError):
                    measurements(name, bad)

    def test_contact_and_calendar_require_observed_phases(self):
        for name in ("game-toro-resume-talk", "game-inu-resume-lesson", "game-toro-room-continuity",
                     "game-room-talk-roster", "game-usagi-quiz-zero", "game-toro-invitation-answers"):
            with self.assertRaises(ValueError):
                measurements(name, "passed")
        lines = [
            f"room {mode} minutes={n} action=talk\ngreetings={g} topic=0x1 answers=1 editor=0 completed=1\nroom resumed ASC 1"
            for mode, n, g in (("live", 4, 0), ("reload", 0, 1), ("live", 5, 1))
        ]
        self.assertEqual(measurements("game-inu-resume-talk", "\n".join(lines))["resumes"], 3)
        with self.assertRaises(ValueError):
            measurements("game-inu-resume-talk", "\n".join(lines).replace("minutes=5", "minutes=4"))

    def test_sleep_requires_fresh_activities_and_the_matching_wake_action(self):
        samples = (("21:4", 3), ("21:10", 4), ("21:20", 4), ("7:0", 5), ("7:1", 3), ("8:1", 0))
        motions = {4: 313, 5: 315}
        lines = [f"Night {stamp} mood {mood} posture {7 if mood>=4 else 1} activity {motions.get(mood, 1)} "
                 f"controls{' 146' if stamp=='7:1' else ''} frame {i}" for i, (stamp, mood) in enumerate(samples, 1)]
        lines.append("Actor 0 woke, cancelled a lesson and saved day 2")
        name, log = "game-toro-room-night", "\n".join(lines)
        self.assertEqual(measurements(name, log)["wake_action"], 146)
        for before, after in (("saved day 2", "saved day 1"), ("Actor 0", "Actor 1"), ("frame 2", "frame 1"),
                              ("7:0 mood 5", "7:0 mood 3"), ("activity 315", "activity 314"),
                              (" 146 ", " 150 ")):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))

    def test_wake_requires_rest_and_both_contact_counters(self):
        samples = ["Night 21:10 mood 4 posture 7 activity 1 controls 144 145 frame 12",
                   "Night 21:10 mood 4 posture 7 activity 2 controls frame 25"]
        rows = [f"Actor 2 stayed asleep then woke for {kind} prompts {n} saved contacts delta {n}"
                for kind, n in (("talk", 1), ("lesson", 0))]
        done = "Dream 315 serial 5 start 100 released 1 mood 4 wake 146"
        live = "Dream 315 serial 5 start 100 released 0 mood 5 wake 150"
        log = "\n".join([*samples, done, rows[0], *samples, live, rows[1]])
        name = "game-usagi-room-wake"
        self.assertEqual(measurements(name, log)["declined"], 2)
        for bad in (log.replace("delta 0", "delta 1"), log.replace("frame 25", "frame 5"),
                    log.replace("start 100", "start 101", 1), log.replace("wake 146", "wake 150"),
                    log.replace("mood 5", "mood 4"), log.replace(live, ""),
                    log.replace("lesson", "talk"), log.replace("Actor 2", "Actor 0"), log + "\n" + log):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_sleep_replies_require_every_selection_and_nested_question(self):
        name = "game-toro-sleep-replies"
        log = "Actor 0 sleep responses 70 attempts 145 completed 145 additional answers 2 errors 0"
        self.assertEqual(measurements(name, log)["paths"], 145)
        for bad in (log.replace("70", "69"), log.replace("145", "144"), log.replace("answers 2", "answers 1"),
                    log.replace("errors 0", "errors 1"), ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_familiar_offers_distinguish_length_and_repeat_word_outcomes(self):
        from native_verification import outing_lessons
        from room_outing_cases import fixed_class, lesson_menu
        labels = {}
        sizes = {1:"58554", 2:"58665", 3:"66566", 4:"875656", 5:"47865",
                 6:"66665", 7:"54555", 8:"76556", 9:"86667", 10:"85666",
                 11:"77777", 12:"75456", 13:"666666", 17:"65766", 18:"66556"}
        offsets = (0,1,7,13,20,26,32,38,44,51,57,63,69,75,82,88,94,100,106)
        reused = {3,13,17,22,24,29,40,41,45,46,53,55,65,70,73,75,76,100,102,109,110}
        lines = []
        for scene, group in sizes.items():
            for key, limit in enumerate(group, offsets[scene]):
                lines.append(f"Starting familiar actor 0 descriptor {key}")
                mask, rows = lesson_menu(key)
                fixed = fixed_class(key)
                tag = "Follow" if fixed else "Lesson"
                identity = tuple(row[0] for row in rows)
                intro = labels.setdefault(identity, 100000+key if fixed else mask or 77777)
                for pick, (_, kind, detail, answers) in enumerate(rows):
                    away = int(bool(kind))
                    edits = 2-away + int(fixed and len(rows) == 8 and pick == 6)
                    lines.append(f"{tag} route actor 0 descriptor {key} filter 7 extra 0 scene {scene} "
                                 f"mask {mask} intro {intro} count {len(rows)} pick {pick} editors {edits} "
                                 f"answers {answers} away {away} row {177*away} type {kind} subtype {detail} restored 1")
                    if kind:
                        lines.append(f"{tag} retry actor 0 descriptor {key} filter 7 extra 0 scene {scene} "
                                     f"mask {mask} intro {intro} count {len(rows)} pick {pick} editors {edits+1} "
                                     f"answers {answers+1} away 1 row 177 type {kind} subtype {detail} restored 1")
                        if fixed and len(rows) == 8 and pick == 6:
                            for back in (0, 1):
                                for change, clear, confirms in ((0, 1, 0), (1, 0, 2), (1, 1, 1)):
                                    lines.append(f"Address actor 0 descriptor {key} retry {back} change {change} "
                                                 f"clear {clear} editors {2+back+change} confirm {confirms} "
                                                 f"answers {answers-1+back+confirms} away 1 row 177 restored 1")
                if rows:
                    lines.append(f"{tag} labels actor 0 descriptor {key} count {len(rows)} sha256 {intro:064x}")
                lines.append(f"Familiar actor 0 scene {scene} descriptor {key} limit {limit} reuse {int(key in reused)}")
        lines.append("Familiar actor 0 covered 77 offers in 418 paths")
        lines.append("Lesson catalog actor 0 offers 77 prompts 77 replies 529 retries 452")
        name, log = "game-toro-familiar-trips", "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["offers"], result["paths"], result["second_editors"]), (77,418,56))
        self.assertEqual((result["over_limit_stays"], result["maximum_length_visits"]), (71,6))
        receipt = {name: {"state": "passed", "observations": result}}
        choices = outing_lessons(receipt)["Toro"]
        self.assertEqual(len(choices), 77)
        self.assertEqual(sum(m["fixed"] for m in choices.values()), 38)
        self.assertEqual(choices[17]["rows"][6], ("Custom suffix", 1, 18, 8))
        self.assertEqual(choices[42]["rows"][2], ("Both", 32, 112, 5))
        self.assertEqual(len(choices[13]["rows"]), 19)
        self.assertEqual(choices[13]["rows"][3], ("Description", 8, 26, 7))
        self.assertEqual(choices[102]["rows"][3], ("Description", 8, 26, 8))
        self.assertEqual(sum(m["retries"] for m in choices.values()), 452)
        self.assertEqual(choices[17]["address_paths"], 8)
        self.assertEqual(sum(m.get("address_paths", 0) for m in choices.values()), 144)
        self.assertNotIn("address_paths", choices[35])
        previous = {k: v for k, v in result.items() if not k.startswith("outing_address_")}
        legacy = {name: {"state": "passed", "observations": previous}}
        self.assertNotIn("address_paths", outing_lessons(legacy, current=False)["Toro"][17])
        with self.assertRaises(ValueError):
            outing_lessons(legacy)
        for key, n in ((17, True), (17, 8.0), (17, 7), (35, 8)):
            bad = {**result, f"outing_address_{key}": n}
            with self.assertRaises(ValueError):
                outing_lessons({name: {"state": "passed", "observations": bad}}, current=False)
        first = {k: n for k, n in previous.items() if not k.startswith("outing_retry_")}
        before = {name: {"state": "passed", "observations": first}}
        self.assertNotIn("retries", outing_lessons(before, current=False)["Toro"][35])
        with self.assertRaises(ValueError):
            outing_lessons(before)
        copy = dict(result, outing_retry_35=True)
        with self.assertRaises(ValueError):
            outing_lessons({name: {"state": "passed", "observations": copy}})
        for prefix in ("Lesson retry", "Lesson labels", "Follow retry", "Follow labels", "Address actor"):
            index = next(i for i, line in enumerate(lines) if line.startswith(prefix))
            for change in ([], [lines[index]]*2, [lines[index]+"0"]):
                with self.assertRaises(ValueError):
                    measurements(name, "\n".join(lines[:index]+change+lines[index+1:]))
        self.assertEqual(sum(len(menu["rows"]) for menu in choices.values()), 529)
        self.assertEqual(choices[35]["rows"], [("With others", 32, 26, 6), ("Without others", 16, 40, 5),
                                               ("Back", 0, 0, 2)])
        old = {name: {"state": "passed", "observations": {"offers": 77}}}
        self.assertEqual(outing_lessons(old, current=False), {})
        with self.assertRaises(ValueError):
            outing_lessons(old)
        for value in (None, 2, True, 3.0):
            copy = dict(result, outing_lesson_35=value)
            with self.assertRaises(ValueError):
                outing_lessons({name: {"state": "passed", "observations": copy}}, current=False)
        for before, after in (("subtype 26", "subtype 18"), ("answers 7", "answers 6"),
                              ("editors 2", "editors 1"), ("away 0", "away 1"), ("pick 1", "pick 0"),
                              ("row 177", "row 178"), ("restored 1", "restored 0"), ("extra 0", "extra 2"),
                              ("intro 48", "intro 47"), ("count 3", "count 4"), ("replies 529", "replies 528"),
                              ("retries 452", "retries 451"), ("editors 3", "editors 2"), ("Lesson retry", "Lesson route")):
            self.assertIn(before, log)
            with self.subTest(before=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        for before, after in (("actor 0", "actor 1"), ("limit 8", "limit 9"), ("reuse 0", "reuse 1"),
                              ("scene 9 ", "scene 7 "), ("descriptor 1 ", "descriptor 3 "),
                              ("covered 77", "covered 76"), ("418 paths", "417 paths")):
            self.assertIn(before, log)
            with self.subTest(before=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in ("", "\n".join(lines[2:]), "\n".join(lines[:2] + lines)):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_manual_destination_boundaries_are_not_invitation_ranges(self):
        from room_outing_cases import familiar_offers, manual_destinations
        for actor, start in enumerate((12, 19, 3, 16, 11)):
            with self.subTest(actor=actor):
                manual = manual_destinations(actor)
                offers = familiar_offers(actor)
                self.assertEqual([manual.get(i) for i in (0, 1, 18, 19, 20, 49, 50, 51, 133)],
                                 [None, 1, 3, 4, 4, 8, 9, 9, None])
                self.assertEqual({i for i in manual if i >= 118}, set(range(118+3*actor, 121+3*actor)))
                self.assertTrue(all(k == start for i, k in manual.items() if i >= 118))
                self.assertFalse({19, 50} & offers.keys())
                self.assertEqual((offers[20], offers[51]), (4, 9))

    def test_travel_hours_bind_menu_and_returned_descriptors_to_season(self):
        labels = {1:1, 2:7, 3:13, 4:20, 5:26, 6:36, 7:38, 8:44, 9:51, 10:57,
                  11:63, 12:120, 13:75, 17:100, 18:106}
        flags = 1 << 12
        lines = []
        for i, scene in enumerate((1,2,3,4,5,6,8,9,10,11,13,17,18,7)):
            flags |= 1 << scene
            descriptor = 32 if scene == 6 else labels[scene]
            lines.append(f"Tour 0 lesson {i+1} scene {scene} descriptor {descriptor} word {163+i} open {flags}")
        for s in range(7):
            limits = (0, 240-10*s, 360-10*s, 600, 930+10*s, 1080+10*s, 1440)
            for i, phase in enumerate((5,0,1,2,3,4)):
                closed = {1,5,10,13,18} if phase>=4 else {2,3,7,18} if phase==3 else {7}
                route = [k for k in labels if k not in closed]
                counts = (0,6,8,3,5,4,8,6,5,6,6,3,4,5,3,4,4,6,5,3)
                printed = sum(counts[k] for k in route)
                mask = sum(1 << k for k in route)
                n = len(route)
                for minute in (limits[i], limits[i+1]-1):
                    lines.append(f"Travel period actor 0 season {s} phase {phase} minute {minute} "
                                 f"visits {n} scenes {mask} menus {n+1} cancelled 1 offered {3*n+3} labels {printed} route "
                                 + " ".join(str(labels[k]) for k in route))
        name, log = "game-toro-travel-periods", "\n".join(lines)
        actual = measurements(name, log)
        self.assertEqual((actual["period_edges"], actual["round_trips"], actual["pool_visits"]), (84, 1022, 84))
        self.assertEqual(actual["destination_labels"], 5432)
        for original, valid, duplicate in ((" 13 20 ", " 13 19 ", " 19 20 "), (" 44 51 ", " 44 50 ", " 50 51 ")):
            self.assertIn(original, log)
            self.assertEqual(measurements(name, log.replace(original, valid, 1)), actual)
            with self.assertRaises(ValueError):
                measurements(name, log.replace(original, duplicate, 1))
        for before, after in (("actor 0", "actor 1"), ("season 6", "season 5"), ("phase 0", "phase 5"),
                              ("minute 239", "minute 240"), ("minute 180 ", "minute 179 "),
                              ("visits 10", "visits 11"), ("scenes 409470", "scenes 409598"),
                              ("menus 11", "menus 12"), ("cancelled 1", "cancelled 0"), ("offered 33", "offered 32"),
                              ("labels 54", "labels 53"), ("labels 54 ", ""),
                              ("36 38", "36 36"), ("36 38", "36 75"), ("120 100", "123 100"),
                              ("route 7", "route 7 13"), ("word 164", "word 163")):
            self.assertIn(before, log)
            with self.subTest(before=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        for malformed in (lines[1:], lines[:-1], lines+lines[-1:]):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(malformed))

    def test_tour_keeps_the_same_words_and_accumulating_place_flags(self):
        order = ((1,1), (2,7), (3,13), (4,20), (5,26), (6,32), (8,44), (9,51),
                 (10,57), (11,63), (13,75), (17,100), (18,106), (7,38))
        flags = 1 << 12
        lines = []
        for i, (scene, label) in enumerate(order):
            flags |= 1 << scene
            lines.append(f"Live tour 0 trip {i+1} editor {int(i < 10)} scene {scene} descriptor {label}"
                         f" word {163 + i % 10} open {flags}")
        flags = 1 << 12
        for i, (scene, label) in enumerate(order):
            flags |= 1 << scene
            lines.append(f"Tour 0 lesson {i+1} scene {scene} descriptor {label} word {163+i} open {flags}")
        lines.extend(f"Known actor 0 period {p} options {n}" for p, n in enumerate((72,72,72,57,51,51)))
        lines.extend(f"Tour 0 restored scene {s} descriptor {label+1}" for s, label in order)
        lines.append("Tour 0 retained 14 words after 28 returns, cancellations 3")
        name, log = "game-toro-trip-series", "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["live_lessons"], result["live_reuses"], result["live_returns"]), (10,4,14))
        alternate = lines.copy()
        for i in range(8, 14):
            alternate[i] = re.sub(r"editor [01](.*) word \d+ ", rf"editor 0\g<1> word {163+i%8} ",
                                  alternate[i])
        second = measurements(name, "\n".join(alternate))
        self.assertEqual((second["live_lessons"], second["live_reuses"]), (8, 6))
        for i in range(14):
            alternate[i] = re.sub(r"editor [01](.*) word \d+ ", rf"editor 1\g<1> word {163+i} ",
                                  alternate[i])
        with self.assertRaises(ValueError):
            measurements(name, "\n".join(alternate))
        for before, after in (("trip 1 editor 1", "trip 1 editor 0"), ("trip 11 editor 0", "trip 11 editor 1"),
                              ("trip 12 ", "trip 13 "), ("word 163", "word 177"), ("word 165", "word 162")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertEqual((result["retained_words"], result["menu_revisits"], result["returns"]), (14,14,28))
        self.assertEqual((result["cancelled_menus"], result["known_options_across_periods"]), (3,375))
        for scene, previous, personal in ((4, 21, 19), (9, 52, 50)):
            old = f"restored scene {scene} descriptor {previous}"
            self.assertIn(old, log)
            self.assertEqual(measurements(name, log.replace(old, f"restored scene {scene} descriptor {personal}")), result)
            wrong = f"restored scene {scene-1} descriptor "
            with self.assertRaises(ValueError):
                measurements(name, re.sub(wrong + r"\d+", wrong + str(personal), log))
        for before, after in (("actor 0", "actor 1"), ("open 4102", "open 4100"), ("word 164", "word 163"),
                              ("scene 9 ", "scene 7 "), ("period 1", "period 0"), ("options 72", "options 71"),
                              ("descriptor 1 ", "descriptor 3 "), ("restored scene 2", "restored scene 1"),
                              ("descriptor 8", "descriptor 13"), ("cancellations 3", "cancellations 497"),
                              ("retained 14", "retained 13"), ("28 returns", "27 returns")):
            self.assertIn(before, log)
            with self.subTest(before=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in ("", "\n".join(lines[1:]), "\n".join(lines + lines[-1:])):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_earned_trips_need_each_pair_and_all_six_periods(self):
        day = {1: 1, 7: 2, 13: 3, 20: 4, 26: 5, 32: 6, 44: 8, 51: 9, 57: 10, 63: 11,
               75: 13, 100: 17, 106: 18}
        lines = []
        for period, size in ((2, 26), (4, 18), (0, 26), (1, 26), (3, 20), (5, 18)):
            entries = day if period == 2 else {38: 7} if period == 4 else {}
            for first, place in entries.items():
                for variant in (first, first+1):
                    lines.extend((f"Starting offer 0 period {period} descriptor {variant} scene {place}",
                                  f"Earned actor 0 descriptor {variant} scene {place} period {period} "
                                  f"word 163 answers 4 visits 2 home 2 phrase {int(variant in (2, 20, 51))} lines 6"))
            lines.append(f"Availability actor 0 period {period} entries {size}")
        name, log = "game-toro-earned-trips", "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["places"], result["earned_options"], result["returns"]), (14, 28, 56))
        self.assertEqual((result["trip_lines"], result["first_visit_phrases"]), (168, 3))
        for before, after in (("actor 0", "actor 4"), ("scene 9 ", "scene 7 "), ("period 4 ", "period 3 "),
                              ("phrase 0", "phrase 1"), ("phrase 1", "phrase 0"), ("lines 6", "lines 5"),
                              ("descriptor 39 ", "descriptor 38 "), ("visits 2", "visits 1"), ("home 2", "home 1"),
                              ("word 163", "word 0"), ("answers 4", "answers 1"), ("entries 18", "entries 20")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in (log + "\n" + log, "\n".join(lines[2:]), log.rsplit("\n", 1)[0], ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_revisits_bind_the_lesson_to_the_slot_and_manual_selection(self):
        events = []
        places = ((1, 1), (2, 7), (3, 13), (4, 20), (5, 26), (6, 32), (7, 38), (8, 44),
                  (9, 51), (10, 57), (11, 63), (13, 75), (17, 100), (18, 106))
        for scene, entry in places:
            mask = 4096 | (1 << scene)
            events.extend((
                "Home offer actor 0 before 19 clock 1234 interval 10",
                f"Planned visit actor 0 scene {scene} hour {20 if scene==7 else 13} descriptor {entry} delay 200 draws 4",
                f"Descriptor {entry} scene {scene} row 163 label 4142",
                f"After offer 1 answers 3 editors 1 entered {scene} ASC 344",
                f"Visible trip panels actor 0 descriptor {entry} arrival 2 home 1 walk 75 wipe 40 covered 48",
                f"Offer save actor 0 scene {scene} count 1 delay 200 flags {mask} home ASC 401",
                f"Restored invite actor 0 scene {scene} flags {mask} away 0",
                "Invitation list actor 0 places 2",
                f"Starting conversation actor 0 place {scene} variant {entry+2} command 456",
                "Contact 2 topic 7d43a last 7d617 messages 7 answers 2 editors 0 completed 1 frame 2000",
                "After contact 2 activity 4 command 456",
                f"Resumed destination {scene} actor 0 variant {entry+2} activity 4 command 456",
                f"Trip memo actor 0 scene {scene} descriptor {entry+2} resource {30+3*scene+(scene!=7)} "
                "tabs 5 13 row 163 activity 4 to 5 command 352",
                f"Visible repeat panels actor 0 descriptor {entry+2} arrival 2 home 1 walk 75 wipe 40 covered 47",
                f"Return visit actor 0 place {scene} option 2 destination {entry+2} away ASC 456 home ASC 344",
                f"Verified actor 0 earned scene {scene} through a six-file restart"))
            if scene == 2:
                afternoon = events[-10:-1]
                afternoon.insert(2, "Period change actor 0 scene 2 from 939 to 940")
                afternoon.insert(-1, "Afternoon actor 0 closed 2 places 1 lines 2 ASC 451")
                events[-1:-1] = afternoon
        events.append("Actor 0 returned from 14 earned places after a restart")
        name, log = "game-toro-place-revisits", "\n".join(events)
        result = measurements(name, log)
        self.assertEqual((result["places"], result["cold_revisits"], result["visible_lines"]), (14, 15, 87))
        self.assertEqual((result["period_changes"], result["available_after_change"]), (1, 1))
        self.assertEqual(result["local_notebooks"], 15)
        self.assertEqual((result["departures"], result["covered_frames"]), (29, 14 * 95 + 47))
        self.assertEqual((result["away_conversations"], result["messages"], result["answers"], result["editors"]),
                         (15, 105, 30, 0))
        self.assertNotIn("4142", str(result))
        for before, after in (("draws 4", "draws 2048"), ("delay 200 flags", "delay 201 flags"),
                              ("Resumed destination 3 ", "Resumed destination 4 "),
                              ("3 resource 34", "4 resource 34"), ("resource 51", "resource 52"),
                              ("activity 4 to 5", "activity 3 to 5"), ("activity 4 to 5", "activity 4 to 4"),
                              ("from 939 to 940", "from 939 to 941"), ("closed 2 places 1", "closed 2 places 0"),
                              ("Afternoon actor 0", "Other actor 0"), ("Period change actor 0", "Period change actor 4"),
                              ("completed 1", "completed 0"), ("messages 7", "messages 0"),
                              ("After contact 2 activity 4", "After contact 2 activity 3"),
                              ("away ASC 456", "away ASC 457"), ("variant 3 command", "variant 4 command"),
                              ("walk 75", "walk 60"), ("wipe 40", "wipe 39"), ("covered 47", "covered 0"),
                              ("scene 7 hour 20", "scene 7 hour 13"), ("row 163", "row 164"),
                              ("flags 4098 away", "flags 4096 away"), ("arrival 2", "arrival 1"),
                              ("descriptor 1 delay", "descriptor 7 delay"), ("places 2", "places 1"),
                              ("scene 4 through", "scene 3 through"), ("14 earned", "13 earned")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        wrong = log.replace("descriptor 3 arrival", "descriptor 7 arrival").replace("destination 3 ", "destination 7 ")
        for bad in (wrong, "", "\n".join(events[15:]), "\n".join(events[:15] + events)):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_visit_requires_the_completed_lesson_and_its_own_cold_room(self):
        lines = []
        for job, (scene, topic, row, id_, alt) in enumerate(((9, "11b96", 110, 50, 51), (4, "11c39", 111, 19, 20))):
            for serial in range(1, 10+job):
                entry, answers = (0x8506d, 2) if serial == 6 else (serial, 1)
                lines.extend((
                    f"Contact {serial} topic {entry:x} last a6df messages 3 answers {answers} editors 0 "
                    f"completed 1 frame {300*serial}",
                    f"After contact {serial} activity {serial+1} command 402"))
                if serial == 6:
                    lines.append(f"Conversation pose job {job} serial 6 start 1600 events 2 1610 1626")
            lines.extend((
                f"Descriptor {id_} scene {scene} row 163 label 4142",
                f"After offer 1 answers 5 editors 1 entered {scene} ASC 344",
                f"Visit 0 topic {topic} job {job} scene {scene} draws 80",
                f"First-day visit actor 0 job {job} before {9+job} group {8+job} topic {topic} index {row} "
                f"descriptor {id_} scene {scene} editors 1 row 163 arrival 2 home 1 away ASC 344 home ASC 341 "
                "steps 80 saves 1",
                f"Restored invite actor 0 scene {scene} flags {(1<<12)|(1<<scene)} away 0",
                "Invitation list actor 0 places 2",
                f"Starting conversation actor 0 place {scene} variant {alt} command 352",
                "Contact 2 topic 7d43a last 7d617 messages 7 answers 2 editors 0 completed 1 frame 2000",
                "After contact 2 activity 4 command 456",
                f"Resumed destination {scene} actor 0 variant {alt} activity 4 command 456",
                f"Trip memo actor 0 scene {scene} descriptor {alt} resource {31+3*scene} "
                "tabs 5 13 row 163 activity 4 to 5 command 352",
                f"Visible repeat panels actor 0 descriptor {alt} arrival 2 home 1 walk 75 wipe 40 covered 47",
                f"Return visit actor 0 place {scene} option 2 destination {alt} away ASC 352 home ASC 344"))
        name, log = "game-toro-day-places", "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["earlier_contacts"], result["direct_visits"], result["cold_revisits"]),
                         (19, 2, 2))
        self.assertEqual((result["memo_reopens"], result["messages"], result["answers"]), (2, 14, 4))
        self.assertEqual((result["conversation_poses"], result["pose_sounds"]), (2, 4))
        for before, after in (("job 1 serial", "job 0 serial"), ("1610 1626", "1610 1627"),
                              ("1600 events 2 1610 1626", "1550 events 1 1560"),
                              ("1600 events 2 1610 1626", "1800 events 2 1810 1826"),
                              ("topic 8506d", "topic 8506e"), ("answers 2 editors 0", "answers 1 editors 0")):
            with self.subTest(field=before), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        # The selector may return the new word or another point in the same scene.
        def choose(report, old, new):
            for field in ("destination", "variant", "descriptor"):
                report = report.replace(f"{field} {old} ", f"{field} {new} ")
            return report
        personal = choose(choose(log, 51, 50), 20, 19)
        self.assertEqual(measurements(name, personal), result)
        with self.assertRaises(ValueError):
            measurements(name, choose(log, 20, 50))
        for before, after in (("completed 1", "completed 0"), ("topic 2 ", "topic 1 "), ("frame 600", "frame 300"),
                              ("group 8", "group 9"), ("saves 1", "saves 0"), ("index 110", "index 111"),
                              ("steps 80", "steps 81"), ("topic 11c39", "topic 11b96"), ("row 163", "row 164"),
                              ("entered 9", "entered 4"), ("scene 9 flags", "scene 4 flags"),
                              ("tabs 5 13", "tabs 13 5"), ("variant 20", "variant 51"), ("home 1", "home 0"),
                              ("arrival 2", "arrival 1"), (lines[-1], ""), (lines[1], lines[1] + "\n" + lines[1])):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertNotIn("4142", str(result))

    def test_invitations_bind_both_pools_cancellation_and_the_return_visit(self):
        lines = [
            f"Trip dispatch actor 2 mode {mode} branch {b} services {'6 7 21 22 28 36 40' if b==2 else '22'}\n"
            f"Offer actor 2 mode {mode} branch {b} destination {13 if mode else 1} "
            f"answers {6 if b==2 else 1} editors {int(b>0)} visited {int(b==2)} word {163 if b==2 else 0}"
            for mode in range(2) for b in range(3)]
        visits = [
            "Unlinked reading actor 2 descriptor 50 word 166 after 164 scene 9",
            "Personal trip actor 2 descriptor 50 scene 9 row 163 home 1 readings 165 164 at 9",
            "Place visit actor 2 branch 0 answers 5 editors 1 descriptor 50 scene 9 signs 6 home 1",
            "Unlinked reading actor 2 descriptor 19 word 166 after 165 scene 0",
            "Personal trip actor 2 descriptor 19 scene 4 row 163 home 1 readings 164 165 at 0",
            "Place visit actor 2 branch 1 answers 5 editors 1 descriptor 19 scene 4 signs 5 home 1",
            "Place visit actor 2 branch 2 answers 6 editors 1 descriptor 0 scene 0 signs 0 home 1",
            "Place visit actor 2 branch 3 answers 2 editors 0 descriptor 0 scene 0 signs 0 home 1",
            "Place visit actor 2 branch 4 answers 6 editors 1 descriptor 0 scene 0 signs 0 home 1",
        ]
        school = [
            "School game actor 2 draw 35 place 163 linked 3 spoken 3 labels 3 scene 9 returns 1",
            "School game actor 2 draw 69 place 163 linked 15 spoken 11 labels 11 scene 9 returns 1",
            "School answer actor 2 draw 0 place 163 word 163 paired 0 messages 3 restores 1 scene 9 returns 1",
            "School replay actor 2 draw 0 place 163 linked 1 spoken 1 labels 1 scene 9 returns 1",
            "School answer actor 2 draw 34 place 163 word 164 paired 1 messages 1 restores 1 scene 9 returns 1",
            "School replay actor 2 draw 34 place 163 linked 2 spoken 2 labels 2 scene 9 returns 1",
            "School answer actor 2 draw 1 place 163 word 166 paired 1 messages 1 restores 1 scene 9 returns 1",
            "School replay actor 2 draw 1 place 163 linked 2 spoken 2 labels 2 scene 9 returns 1",
        ]
        lines[:0] = school + visits
        prompt = "Trip prompts actor 2 refusals 1 greetings 1 messages 6 motions 4 cancel 1"
        lines.append(prompt)
        start = "Home offer actor 2 before 19 clock 1234 interval 10"
        lines.extend((
            start, "After offer 1 answers 1 editors 1 entered 0 ASC 334",
            "Offer save actor 2 scene 0 count 18 delay 5 flags 8 home ASC 334",
            start, "Descriptor 51 scene 9 row 163 label 4142",
            "After offer 1 answers 4 editors 1 entered 9 ASC 341",
            "Visible trip panels actor 2 descriptor 51 arrival 2 home 1 walk 60 wipe 40 covered 48",
            "Offer save actor 2 scene 9 count 1 delay 130 flags 520 home ASC 342",
            "Restored invite actor 2 scene 9 flags 520 away 0",
            "Invitation list actor 2 places 1",
            "Visible repeat panels actor 2 descriptor 51 arrival 2 home 1 walk 60 wipe 40 covered 46",
            "Evening actor 2 places 2 cancelled deferred 1 expired 1",
            "Return visit actor 2 place 9 option 1 destination 51 away ASC 341 home ASC 423",
            "Actor 2 home offers verified with cancellation, acceptance and a cold return visit"))
        name, log = "game-usagi-home-offers", "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["new_scene"], result["cold_revisits"]), (9, 1))
        self.assertEqual(result["visible_lines"], 6)
        self.assertEqual((result["departures"], result["covered_frames"]), (2, 94))
        # All three branches can agree on the same invalid invitation ID.
        for old, new in ((1, 19), (1, 50), (1, 132), (13, 19), (13, 124)):
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                measurements(name, log.replace(f"destination {old} answers", f"destination {new} answers"))
        personal = log.replace("repeat panels actor 2 descriptor 51", "repeat panels actor 2 descriptor 50")
        self.assertEqual(measurements(name, personal.replace("destination 51 ", "destination 50 "))["manual_descriptor"], 50)
        self.assertEqual(result["invitation_game_6"], 2)
        self.assertEqual(result["invitation_game_22"], 6)
        self.assertNotIn("invitation_game_12", result)
        self.assertEqual(result["personal_visits"], 2)
        self.assertEqual([result["school_" + key] for key in
                          ("rounds", "words", "editor_answers", "new_links", "replays", "replay_words")],
                         [2, 14, 3, 2, 3, 5])
        for line in school:
            for bad in ("", line + "\n" + line, line.replace("actor 2", "actor 1"),
                        line.replace("scene 9", "scene 4"), line.replace("returns 1", "returns 0")):
                with self.subTest(school=bad), self.assertRaises(ValueError):
                    measurements(name, log.replace(line, bad))
        for before, after in (("draw 69", "draw 70"), ("linked 15", "linked 11"), ("spoken 11", "spoken 12"),
                              ("labels 11", "labels 10"), ("word 166 paired", "word 165 paired"),
                              ("paired 0", "paired 1"), ("restores 1 scene", "restores 0 scene"),
                              ("linked 2 spoken 2", "linked 2 spoken 1"), (school[0], school[1])):
            with self.subTest(school=after), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertEqual((result["declined_associations"], result["unlinked_readings_at_school"],
                          result["unlinked_readings_at_home"]), (2, 1, 1))
        for index in (0, 3):
            line = visits[index]
            for bad in ("", line+"\n"+line, line.replace("actor 2", "actor 3"),
                        line.replace("166", "165"), line.replace("after 16", "after 17"),
                        line.replace("scene ", "scene 1")):
                with self.subTest(unlinked=bad), self.assertRaises(ValueError):
                    measurements(name, log.replace(line, bad))
        self.assertEqual((result["linked_readings"], result["fallback_readings"], result["home_readings"]),
                         (1, 1, 2))
        for before, after in (("readings 165 164 at 9", ""), ("165 164 at 9", "164 165 at 9"),
                              ("164 165 at 0", "164 164 at 0"), ("164 165 at 0", "164 165 at 4"),
                              ("165 164 at 9", "165 164 at 0")):
            with self.subTest(readings=after), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertEqual((result["prompt_messages"], result["prompt_motions"], result["prompt_cancels"]), (6, 4, 1))
        for bad in ("", prompt+"\n"+prompt, prompt.replace("messages 6", "messages 5"),
                    prompt.replace("motions 4", "motions 3"), prompt.replace("actor 2", "actor 3"),
                    prompt.replace("cancel 1", "cancel 0")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(prompt, bad))
        self.assertEqual((result["day_group_paths"], result["immediate_visits"], result["immediate_signs"]),
                         (5, 2, 11))
        for before, after in (("actor 2 branch 0 answers 5", "actor 3 branch 0 answers 5"),
                              ("50 scene 9", "19 scene 4"), ("scene 9 signs 6", "scene 9 signs 5"),
                              ("scene 4 signs 5", "scene 0 signs 0"), ("home 1", "home 0"),
                              ("branch 3 answers 2 editors 0", "branch 3 answers 2 editors 1"),
                              (visits[1], ""), (visits[4], visits[4].replace("163", "164")),
                              (visits[2], ""), (visits[5], visits[5] + "\n" + visits[5])):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        for before, after in (("6 7 21", "6 7 12 21"), ("6 7 21", "7 21"), ("services 22", "services 7 22"),
                              ("28 36 40", "28 40"), ("36 40", "36 36 40"), ("Trip dispatch", "Omitted")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertNotIn("4142", str(result))
        for before, after in (("destination 13", "destination 1"), ("branch 2", "branch 1"),
                              ("walk 60", "walk 65"), ("wipe 40", "wipe 0"), (" covered 48", ""),
                              ("arrival 2", "arrival 1"), ("home 1", "home 0"), ("Visible trip", "Dropped"),
                              ("repeat panels actor 2 descriptor 51", "repeat panels actor 2 descriptor 52"),
                              ("destination 51", "destination 52"),
                              ("count 18", "count 19"), ("row 163", "row 164"), ("delay 130", "delay 480"),
                              ("flags 520", "flags 512"), ("away 0", "away 4"), ("option 1", "option 2"),
                              ("Evening actor 2", "Other"), ("place 9", "place 8"), ("home ASC 423", "home ASC 0")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in (log + "\n" + log, "\n".join(reversed(lines)), ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_location_lessons_require_both_branches_and_same_cold_group(self):
        log = (
            "Actor 3 scene 16 location 4\n"
            "Location lesson 163 accepted 0 reply 4437 away ASC 905\n"
            "Trip memo actor 3 scene 16 descriptor 127 resource 79 tabs 5 13 row 163 activity 7 to 8 command 907\n"
            "Location lesson 164 accepted 1 reply 43ee away ASC 409\n"
            "Home lesson 165 without location ASC 345\n"
            "Actor 3 location 4 group 0 saved with row 164 only\n"
            "Second visit actor 3 scene 16 location 165\n"
            "Repeat actor 3 question b815 row 163 answer 1 declined 1 away ASC 376\n"
            "Repeat actor 3 saved one trait 2048 home ASC 372\n"
            "Actor 3 cold location 4 linked 164 memo 3 trait 2048 return 396\n"
            "Actor 3 location lessons verified in four processes with three six-file transfers")
        name = "game-inu-location-lesson"
        self.assertEqual(measurements(name, log)["location_row"], 4)
        self.assertEqual(measurements(name, log)["local_notebooks"], 1)
        same = log.replace("location 165", "location 163").replace("declined 1", "declined 0")
        self.assertEqual(measurements(name, same)["repeat_place"], 163)
        self.assertEqual(measurements(name, same)["trait_mask"], 2048)
        for before, after in (("3 scene", "4 scene"), ("scene 16", "scene 12"), ("4437", "43ee"),
                              ("location 4", "location 163"), ("accepted 1", "accepted 0"),
                              ("tabs 5 13", "tabs 5 5"), ("descriptor 127", "descriptor 126"),
                              ("resource 79", "resource 67"), ("to 8 command", "to 7 command"),
                              ("Home lesson 165", "Home lesson 164"), ("return 396", "return 0"),
                              ("cold location 4", "cold location 5"), ("row 164 only", "row 163 only"),
                              ("2048 return", "1 return"), ("2048", "0"), ("2048", "2049"), ("2048", "4194304"),
                              ("b815", "abe9"), ("declined 1", "declined 0"), ("location 165", "location 166"),
                              ("row 163 answer", "row 164 answer"), ("ASC 372", "ASC 0"), ("ASC 905", "ASC")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in (log + "\n" + log, "\n".join(reversed(log.splitlines())), ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_motion_needs_both_clips_on_each_item(self):
        name = "game-gift-motion"
        rows = [f"Gift motion item {i} period {duration} samples 12 independent 400 21"
                for i, duration in [(113, 19000), (114, 180000), (165, 175000), (169, 165000)]]
        text = "\n".join(rows)
        self.assertEqual(measurements(name, text), {"moving_items": 4, "tracks": 8, "samples": 48})
        for bad in [text.replace(old, new, 1) for old, new in (("400", "0"), ("21", "0"), ("400", "8000000"),
                    ("175000", "165000"), ("samples 12", "samples 11"), ("item 114", "item 113"))] + [
                        "\n".join(rows[:-1]), "\n".join(reversed(rows)), text + "\n" + rows[-1]]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                measurements(name, bad)

    def test_room_clocks_require_both_hands_and_their_own_motions(self):
        name = "game-gift-clock"
        text = ("Gift clock 44 minutes 1440 frames 2109 pixels 552 512 88528\n"
                "Gift clock 49 minutes 1440 frames 1504 pixels 386 420 4124\n"
                "Gift clock 106 minutes 1440 frames 1504 pixels 452 486 0")
        self.assertEqual(measurements(name, text), {"clock_items": 3, "minutes": 4320, "comparisons": 5117})
        for old, new in (("452", "0"), ("420", "0"), ("88528", "0"), ("486 0", "486 10"),
                         ("2109", "2108"), ("1440", "1439"), ("clock 49", "clock 44"), ("4124", "999999999")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                measurements(name, text.replace(old, new, 1))
        with self.assertRaises(ValueError):
            measurements(name, text + "\n" + text.splitlines()[1])

    def test_room_emission_needs_all_probes(self):
        name = "game-room-emission"
        text = "DVS emission gifts=9 materials=10 background=5 controls=5"
        self.assertEqual(measurements(name, text), {"gifts": 9, "materials": 10, "background": 5, "controls": 5})
        for bad in ["", text + "\n" + text] + [text.replace(t, t.split("=")[0] + "=0")
                                            for t in text.split() if "=" in t]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                measurements(name, bad)

    def test_room_culling_needs_all_probes(self):
        name = "game-room-culling"
        text = "DVS culling double-sided=5 controls=4 views=18"
        self.assertEqual(measurements(name, text), {"double_sided": 5, "controls": 4, "views": 18})
        for bad in ["", text + "\n" + text] + [text.replace(t, t.split("=")[0] + "=0")
                                            for t in text.split() if "=" in t]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                measurements(name, bad)

    def test_room_reflections_needs_all_probes(self):
        from native_verification import title_lighting
        name = "game-room-reflections"
        summary = "DVS reflections models=3 views=6 pixels=384"
        poses = [f"Title actor {actor} tick {tick} visible={501+actor} RGB differences=0"
                 for actor in (0, 1) for tick in (160, 4800, 12160)]
        text = "\n".join([*poses, summary])
        actual = measurements(name, text)
        legacy = {"models": 3, "views": 6, "pixels": 384}
        self.assertEqual({k: actual[k] for k in legacy}, legacy)
        self.assertEqual(actual["dance_0_160_visible"], 501)
        self.assertEqual(actual["dance_1_12160_visible"], 502)
        self.assertEqual(actual["dance_1_4800_rgb_differences"], 0)
        bad_logs = ["", summary, text + "\n" + summary, text.replace(poses[3], ""),
                    text.replace(poses[3], poses[0]), text + "\n" + poses[0],
                    "\n".join([*reversed(poses), summary]), "\n".join([summary, *poses])]
        for field in ("models=3", "views=6", "pixels=384"):
            bad_logs.append(text.replace(field, field.split("=")[0] + "=0"))
        for old, new in (("actor 1", "actor 2"), ("tick 160", "tick 161"),
                         ("visible=501", "visible=500"), ("visible=502", "visible=130561"),
                         ("differences=0", "differences=1")):
            bad_logs.append(text.replace(old, new, 1))
        for bad in bad_logs:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                measurements(name, bad)

        record = dict(state="passed", programs=["post-profile-tests.exe"], scripts=[], observations=actual)
        title_lighting({name: record})
        title_lighting({name: dict(record, observations=legacy)}, current=False)
        partial = actual.copy()
        del partial["dance_0_4800_visible"]
        for change in (dict(observations=legacy), dict(observations=partial),
                       dict(observations=dict(actual, dance_1_160_rgb_differences=1)),
                       dict(observations=dict(actual, dance_0_160_rgb_differences=False)),
                       dict(observations=dict(actual, dance_1_4800_visible=500)),
                       dict(programs=["different.exe"]), dict(scripts=["wrapper.py"])):
            with self.subTest(change=change), self.assertRaises(ValueError):
                title_lighting({name: dict(record, **change)})

    def test_room_additive_needs_all_probes(self):
        name = "game-room-additive"
        text = "DVS blending additive=192 over=128 depth-writes=32 rejected=416"
        self.assertEqual(measurements(name, text), {"additive": 192, "over": 128, "depth_writes": 32, "rejected": 416})
        for bad in ["", text + "\n" + text] + [text.replace(t, t.split("=")[0] + "=0")
                                            for t in text.split() if "=" in t]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                measurements(name, bad)

    def test_catalogue_requires_every_position_and_rebind(self):
        name = "game-gift-catalogue"
        log = ("Gift reflow spots=6 pairs=12 existing=12 changed=12 restored=12\n"
               "Gift catalogue items=170 placements=201 clips=32 restored=201 stored=201 "
               "calendar=19 visible=201")
        result = measurements(name, log)
        self.assertEqual((result["shared_spots"], result["moved_gifts"], result["moved_redraws"]), (6, 12, 12))
        self.assertEqual((result["items"], result["placements"], result["clips"], result["restored"],
                          result["stored"], result["calendar_overrides"], result["visible"]),
                         (170, 201, 32, 201, 201, 19, 201))
        for line in ["", log+"\n"+log] + [log.replace(token, token.split("=")[0]+"=0")
                                          for token in log.split() if "=" in token]:
            with self.subTest(line=line), self.assertRaises(ValueError):
                measurements(name, line)

    def test_school_gifts_preserve_the_room_draw_across_processes(self):
        lines = ["Room effects 4 present, dual note 50416 frames matched before SE gain"]
        for draw in (0, 35, 70):
            for answer, item in enumerate((50, 49), 1):
                lines.extend([f"Actor 2 scene 3 draw {draw} answer {answer}",
                              f"Gift draw {draw} answer {answer} editors {int(draw==0)} choices 2 "
                              f"linked 0 returns 1 item {item} services 6,22,23,27,36,37,41,44,45,73"])
        capacity = ("Actor 2 scene 3 draw 70 answer 1",
                    "Gift capacity actor 2 retained 170 received -1 home 0 refused 1 warning 0",
                    "Gift draw 70 answer 1 editors 0 choices 2 linked 0 returns 1 item 18 services 22",
                    "Actor 2 scene 3 draw 70 answer 1",
                    "Gift capacity actor 2 retained 169 received 169 home 1 refused 0 warning 1",
                    "Last slot gift draw 70 answer 1 editors 0 choices 3 linked 0 returns 1 item 50 "
                    "services 6,22,23,27,36,37,41,44,45,73",
                    "Actor 2 scene 3 draw 70 answer 2",
                    "Souvenir discard slot 169 item 49 declined 1 action 16 kept 169",
                    "Discard gift draw 70 answer 2 editors 0 choices 2 linked 0 returns 1 item -1 "
                    "services 6,22,23,27,36,37,41,44,45,73")
        lines.extend(capacity)
        lesson = ["Actor 2 scene 3 draw 0 answer 1",
                  "Gift draw 0 answer 1 editors 1 choices 1 linked 0 returns 1 item -1 services 22,36"]
        for first, answer, choices, item, row in ((1, 1, 5, 50, 163), (1, 2, 5, 49, 163),
                                                   (2, 1, 7, 50, 163), (2, 2, 7, 48, 164)):
            lesson += [f"Actor 2 scene 3 draw 70 answer {answer}",
                       f"Souvenir lesson first {first} previous 0 editors 2 prompts 2 bridge 1 "
                       f"choices {choices} words {first} restored 1 scene 3 services 21,22,36",
                       f"Souvenir follow-up first {first} answer {answer} item {item} word {row} "
                       "editors 0 returns 1 services 6,22,23,27,36,37,41,44,45,73"]
        lines.extend(lesson)
        start = "Input outing count 19 clock 420 interval 5 places 8"
        lines.extend([start, "Away scene 3",
                      "Contact 3 topic 13281 last 96c4 messages 4 answers 1 editors 1 completed 1 frame 2997",
                      "After answer 0 saved meter 18 interval 5 home ASC 336"])
        for answer, item in enumerate((60, 61), 1):
            lines.extend([start, "Learned 163 category 1 serial 1 bytes 2 ASC 424",
                          "Learned 164 category 2 serial 2 bytes 2 ASC 424", "Away scene 3",
                          "DOKODEMO_NULL_PCM_V1",
                          "Audio delivery event ports 59 57 frames 50416 tail 1192 settings 5 muted 1 ended 5 reused 4 bgm 0",
                          f"Opened slot 1 gift {item} rows 2",
                          f"Delivery camera actor 2 answer {answer} start 732 centre 0 samples 26",
                          f"Trip 63cfb to 13281 answer {answer} switches 6 panels 6 "
                          "visitor commands 9 host reaction 87 cue 1 home 1",
                          f"After answer {answer} saved meter 1 interval 245 home ASC 309",
                          f"After reward {item} meter 1 gift date 20261118 text lengths 12/48",
                          "Bag 2 row 0 gift 97 category 1", f"Bag 2 row 1 gift {item} category 1",
                          f"Restored gift {item} in slot 1 home ASC 373"])
            for action, old, new in ((13, "a", "b"), (14, "b", "a")):
                if item == 61:
                    lines.append(f"Curtain actor 2 action {action} live 0 view {'c'*64} right 0 left 330")
                lines.append(f"Souvenir actor 2 answer {answer} item {item} action {action} slot 1 "
                             f"spot {10 if answer == 1 else 8} changed 330 saves 1 before {old*64} after {new*64}")
        lines.append("Usagi outing gift completed both answers, two cold inventory visits and one declined lesson")
        log = "\n".join(lines)
        name = "game-usagi-outing-gifts"
        result = measurements(name, log)
        self.assertEqual((result["script_cases"], result["linked_paths"], result["cold_visits"]), (18, 0, 2))
        from native_verification import gift_capacity
        record = {name: {"state": "passed", "observations": result}}
        self.assertEqual(gift_capacity(record)["Usagi"]["bag_limit_slot"], 169)
        for k in ("bag_limit_refused", "bag_limit_retained", "bag_limit_slot", "bag_limit_warnings",
                  "bag_limit_declines", "bag_limit_discard",
                  "gift_game_22", "gift_game_36", "gift_game_37", "script_cases"):
            for value in (True, result[k]+1, 0):
                with self.assertRaises(ValueError):
                    gift_capacity({name: {"state": "passed", "observations": {**result, k: value}}})
        for row in capacity[1:3] + capacity[4:]:
            for invalid in ("", row+"\n"+row):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(row, invalid))
        for before, after in (("actor 2 retained", "actor 3 retained"), ("retained 170", "retained 169"),
                              ("received -1", "received 1"), ("received 169", "received 0"),
                              ("warning 1", "warning 0"), ("refused 1", "refused 0"),
                              ("discard slot 169", "discard slot 1"), ("kept 169", "kept 170"),
                              ("item 49 declined 1", "item 50 declined 1"), ("declined 1 action 16", "declined 0 action 16"),
                              ("choices 3", "choices 2"), ("item 50 services", "item 60 services")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        self.assertEqual((result["live_changes"], result["paired_side_views"]), (2, 2))
        self.assertEqual((result["gift_game_37"], result["gift_game_21"]), (12, 4))
        for key in [k for k in result if k.startswith("trip_lesson_")] + ["gift_game_21"]:
            for value in (None, True, result[key] + 1):
                modified = {**result, key: value}
                if value is None:
                    del modified[key]
                with self.assertRaises(ValueError):
                    gift_capacity({name: {"state": "passed", "observations": modified}})
        block = "\n".join(lesson)
        for i, row in enumerate(lesson):
            for replacement in ("", row + "\n" + row):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(block, "\n".join(lesson[:i] + [replacement] + lesson[i+1:])))
        for wrong in ("item 49 word 164", "item 48 word 163", "item 48 word 164"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace("item 49 word 163", wrong))
        old = {k: v for k, v in result.items() if not k.startswith("trip_lesson_") and k != "gift_game_21"}
        old.update(script_cases=9, gift_game_22=9, gift_game_36=8)
        for service in (6, 23, 27, 37, 41, 44, 45, 73):
            old[f"gift_game_{service}"] = 8
        legacy = {name: {"state": "passed", "observations": old}}
        self.assertIn("Usagi", gift_capacity(legacy, current=False))
        with self.assertRaises(ValueError):
            gift_capacity(legacy)
        self.assertNotIn("gift_game_12", result)
        with self.assertRaises(ValueError):
            measurements(name, log.replace("services 6,22,", "services 6,12,22,", 1))
        for twist in ("right 1 left 330", "right 0 left 331", "right 0 left 0"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace("right 0 left 330", twist, 1))
        with self.assertRaises(ValueError):
            measurements(name, log.replace("c" * 64, "d" * 64, 1))

        def school_draw(a, b):
            trial = log if b == 61 else "\n".join(line for line in lines if not line.startswith("Curtain actor "))
            spots = {49: 18, 50: 10, 51: 12, 52: 15, 53: 15, 54: 10, 55: 11,
                     57: 16, 58: 16, 59: 17, 60: 10, 61: 8}
            for old, new in ((60, a), (61, b)):
                for action in (13, 14):
                    trial = trial.replace(f"item {old} action {action} slot 1 spot {spots[old]} ",
                                          f"item {new} action {action} slot 1 spot {spots.get(new, 6)} ")
                for label in ("gift", "reward"):
                    trial = trial.replace(f"{label} {old} ", f"{label} {new} ")
            return measurements(name, trial)
        for a in (50, 52, 53, 57, 58, 60):
            for b in (49, 51, 54, 55, 59, 61):
                drawn = school_draw(a, b)
                self.assertEqual((drawn["first_gift"], drawn["second_gift"]), (a, b))
        for a, b in ((49, 61), (60, 58), (56, 61), (53, 56), (107, 61)):
            with self.assertRaises(ValueError):
                school_draw(a, b)
        for changed in ("Opened slot 1 gift", "After reward", "row 1 gift", "Restored gift"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(changed + " 60 ", changed + " 53 "))
        for before, after in (("Actor 2", "Actor 3"), ("draw 35", "draw 34"), ("63cfb", "67dd2"),
                              ("item 49", "item 61"), ("gift 60", "gift 50"), ("reward 61", "reward 49"),
                              ("gift 97", "gift 107"), ("scene 3", "scene 12"), ("Usagi", "Toro")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for other in ("toro", "robo", "inu", "kaeru"):
            with self.assertRaises(ValueError):
                measurements(f"game-{other}-outing-gifts", log)

    def test_outing_gifts_require_a_distinct_receipt_for_each_choice(self):
        lines = ["Room effects 4 present, dual note 50416 frames matched before SE gain"]
        for n, draw in enumerate((0, 34, 35, 69, 35, 69, 70, 99, 0, 70)):
            choice = 2 if n in (1, 3, 4, 7) else 1
            editors = int(n in (0, 1, 8))
            linked = 2 if n in (2, 3) else 0
            choices = 1 if linked or n == 8 else 2
            item = (-1 if n == 8 else 18) if n >= 8 else (112 if choice == 1 else 117)
            services = ("6,12,22,23,27,36,37,41,44,45,73" if n < 8 else "22,36" if n == 8 else "22")
            if n == 9:
                lines.append("Gift capacity actor 0 retained 170 received -1 home 0 refused 1 warning 0")
            lines.append(f"Gift draw {draw} answer {choice} editors {editors} choices {choices} "
                         f"linked {linked} returns 1 item {item} services {services}")
        echo = ("Repeated place gift draw 0 answer 2 editors 1 choices 2 linked 0 returns 1 "
                "item 117 services 6,12,21,22,23,27,36,37,41,44,45,73")
        lines.append(echo)
        lines.extend(("Gift capacity actor 0 retained 169 received 169 home 1 refused 0 warning 1",
                      "Last slot gift draw 70 answer 1 editors 0 choices 3 linked 0 returns 1 item 112 "
                      "services 6,12,22,23,27,36,37,41,44,45,73",
                      "Souvenir discard slot 169 item 117 declined 1 action 16 kept 169",
                      "Discard gift draw 70 answer 2 editors 0 choices 2 linked 0 returns 1 item -1 "
                      "services 6,12,22,23,27,36,37,41,44,45,73"))
        lessons = []
        for first in (1, 2):
            for answer in (1, 2):
                if first == 1:
                    lessons.extend(("Souvenir lesson first 1 previous 0 editors 2 prompts 2 bridge 1 choices 4 "
                                    "words 1 restored 1 scene 12 services 21,22,36",
                                    "Souvenir lesson first 1 previous 1 editors 1 prompts 1 bridge 0 choices 5 "
                                    "words 2 restored 1 scene 12 services 21,22,36"))
                else:
                    lessons.append("Souvenir lesson first 2 previous 0 editors 2 prompts 2 bridge 1 choices 8 "
                                   "words 2 restored 1 scene 12 services 21,22,36")
                item, word = (112, 163) if answer == 1 else (115, 164)
                lessons.append(f"Souvenir follow-up first {first} answer {answer} item {item} word {word} "
                               "editors 0 returns 1 services 6,12,22,23,27,36,37,41,44,45,73")
        lines.extend(lessons)
        start = "Input outing count 19 clock 420 interval 5 places 4096"
        lines.extend([start, "Away scene 12",
                      "Contact 3 topic 12c61 last 7d5fa messages 4 answers 1 editors 1 completed 1 frame 3000",
                      "After answer 0 saved meter 18 interval 5 home ASC 344"])
        for choice, item in ((1, 112), (2, 117)):
            lines.extend([start, "Learned 163 category 7 serial 1 bytes 2 ASC 342",
                          "Learned 164 category 11 serial 2 bytes 2 ASC 407", "Away scene 12",
                          "DOKODEMO_NULL_PCM_V1",
                          "Audio delivery event ports 59 57 frames 50416 tail 1192 settings 5 muted 1 ended 5 reused 4 bgm 0",
                          f"Opened slot 1 gift {item} rows 2",
                          f"Delivery camera actor 0 answer {choice} start 274 centre 0 samples 26",
                          f"Roof 89b85 to 12c61 answer {choice} switches 6 panels 6 "
                          "visitor commands 9 host reaction 87 cue 1 home 1",
                          f"After answer {choice} saved meter 1 interval 182 home ASC 344",
                          f"After reward {item} meter 1 gift date 20261020 text lengths 8/48",
                          "Bag 2 row 0 gift 107 category 1", f"Bag 2 row 1 gift {item} category 1",
                          f"Restored gift {item} in slot 1 home ASC 371"])
            for action, old, new in ((13, "a", "b"), (14, "b", "a")):
                lines.append(f"Souvenir actor 0 answer {choice} item {item} action {action} slot 1 "
                             f"spot {17 if choice == 1 else 6} changed 330 saves 1 before {old*64} after {new*64}")
            for command, end in ((0, "0 rebound 1 slot 1 category 0 items 2"),
                                 (15, "1 rebound -1 slot 1 category 2 items 2"),
                                 (16, "1 rebound -1 slot -1 category -1 items 1")):
                lines.append(f"Trip inventory actor 0 scene 12 item {item} action {command} "
                             f"rows 3 cancelled 1 declined 1 events {end} home rows 5 saves 1 reload 1")
        lines.append("Toro outing gift completed both answers, two cold inventory visits and one declined lesson")
        log = "\n".join(lines)
        name = "game-toro-outing-gifts"
        self.assertEqual(measurements(name, log)["cold_visits"], 2)
        seen = measurements(name, log)
        self.assertEqual([seen["gift_game_" + str(service)] for service in (12, 22, 27, 36, 37, 41, 44, 45, 73)],
                         [15, 23, 15, 22, 15, 15, 15, 15, 15])
        from native_verification import repeated_destination
        self.assertTrue(repeated_destination({name: {"state": "passed", "observations": seen}}))
        self.assertEqual((seen["repeated_place"], seen["gift_game_21"], seen["script_cases"]), (1, 7, 23))
        from native_verification import delivery_views
        evidence = {name: {"state": "passed", "observations": seen}}
        self.assertEqual(delivery_views(evidence)["Toro"][0], {"start": 274, "centre": 0, "samples": 26})
        for first, bad in (("actor 0 answer 2 start", "actor 0 answer 1 start"),
                           ("start 274", "start 273"), ("centre 0", "centre 10"), ("samples 26", "samples 25")):
            with self.subTest(field=first), self.assertRaises(ValueError):
                measurements(name, log.replace(first, bad, 1))
        from native_verification import gift_capacity
        combined = gift_capacity({name: {"state": "passed", "observations": seen}})
        self.assertEqual(combined["Toro"]["bag_limit_retained"], 169)
        self.assertEqual([seen["roof_lesson_" + field] for field in
                          ("rounds", "prompts", "resumes", "bridges", "112", "115")], [6, 10, 2, 4, 2, 2])
        for before, after in (("first 1", "first 2"), ("previous 0", "previous 1"), ("prompts 1", "prompts 2"),
                              ("bridge 1", "bridge 0"), ("choices 4", "choices 5"), ("words 2", "words 1"),
                              ("restored 1", "restored 0"), ("item 115", "item 112"), ("word 163", "word 164"),
                              ("editors 0", "editors 1"), ("returns 1", "returns 0"), ("21,22,36", "22,36")):
            original = "\n".join(lessons)
            with self.assertRaises(ValueError):
                measurements(name, log.replace(original, original.replace(before, after, 1)))
        for i in range(len(lessons)):
            altered = lessons[:i] + lessons[i+1:]
            for rows in (altered, [*altered, lessons[i], lessons[i]]):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace("\n".join(lessons), "\n".join(rows)))
        for key in (k for k in seen if k.startswith("roof_lesson_")):
            for value in (True, seen[key]+1, 0):
                with self.assertRaises(ValueError):
                    gift_capacity({name: {"state": "passed", "observations": {**seen, key: value}}})
        for key in ("repeated_place", "gift_game_21", "gift_game_22", "gift_game_36", "gift_game_37", "script_cases"):
            for value in (True, seen[key]+1, 0):
                with self.assertRaises(ValueError):
                    repeated_destination({name: {"state": "passed", "observations": {**seen, key: value}}})
        for invalid in ("", echo+"\n"+echo, echo.replace("21,", ""), echo.replace("editors 1", "editors 2"),
                        echo.replace("117", "112"), echo.replace("answer 2", "answer 1")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(echo, invalid))
        for before, after in (("45,73", "45"), ("37,41,44", "37,44"),
                              ("item -1 services 22,36", "item -1 services 22,36,41"),
                              ("item 18 services 22", "item 18 services 22,37")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertEqual((seen["delivery_events"], seen["delivery_renders"], seen["muted_renders"],
                          seen["second_note_tail"], seen["channel_reuses"]), (2, 10, 2, 1192, 8))
        self.assertEqual((seen["roof_bag_visits"], seen["roof_bag_changes"], seen["roof_bag_reloads"]), (6, 4, 6))
        for before, after in (("rows 3 cancelled", "rows 5 cancelled"), ("action 15 rows", "action 13 rows"),
                              ("declined 1 events 0", "declined 1 events 1"), ("rebound 1 slot", "rebound 0 slot"),
                              ("category -1 items 1", "category 0 items 2"), ("home rows 5", "home rows 3"),
                              ("item 117 action 16", "item 112 action 16"), ("saves 1 reload 1", "saves 0 reload 1")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        self.assertEqual((seen["souvenir_placements"], seen["souvenir_releases"], seen["model_saves"],
                          seen["decorated_pixels"]), (2, 2, 4, 660))
        for before, after in (("ports 59 57", "ports 57 59"), ("settings 5", "settings 4"), ("bgm 0", "bgm 1"),
                              ("spot 17", "spot 6"), ("action 13", "action 14"), ("slot 1 spot", "slot 0 spot"),
                              ("item 117 action", "item 112 action"), ("330 saves", "331 saves"),
                              ("a"*64, "b"*64), ("b"*64, "1"*64), ("330 saves", "130561 saves"),
                              ("ended 5", "ended 4"), ("muted 1", "muted 0"), ("reused 4", "reused 3"),
                              ("delivery event", "delivery controlled_overlap")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        for before, after in (("draw 35", "draw 34"), ("50416", "50417"), ("linked 2", "linked 1"),
                              ("meter 18", "meter 1"), ("interval 182", "interval 12"), ("12c61", "0"),
                              ("PCM_V1", "PCM"), ("commands 9", "commands 10"), ("cue 1", "cue 0"),
                              ("switches 6", "switches 5"), ("panels 6", "panels 5"),
                              ("host reaction 87", "host reaction 39"),
                              ("gift 117", "gift 112"), ("Restored gift 112", "Restored gift 117")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in (log + "\n" + log, "\n".join(reversed(lines)), ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_rumor_binding_checks_reaction_set_returns_and_next_load(self):
        log = (
            "Actor 3 rumors 67b1c paths 960 reactions 6 consumed 960 partial refused 1\n"
            "Actor 3 separate lesson film, 3 follow-up questions, activity and memo verified\n"
            "Selection 1 site 67fc3 topic 67b1c row -1\n"
            "Actor 3 rumor topic 67b1c answers 2 pair 2 consumed activity 422\n"
            "Selection 1 site 67fd1 topic 654e7 row -1\n"
            "Actor 3 cold rumor fallback 654e7 complete 0 partial 1\n"
            "Actor 3 rumor and cold fallback in separate processes with two six-file transfers")
        name = "game-inu-rumors"
        self.assertEqual(measurements(name, log)["paths"], 960)
        for before, after in (("960", "288"), ("67fc3", "67fd1"), ("6 consumed", "5 consumed"),
                              ("activity 422", "activity 0"), ("pair 2", "pair 1"), ("complete 0", "complete 1"),
                              ("partial 1", "partial 0"), ("Actor 3", "Actor 2"), ("654e7", "67b1c")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(before, after))
        for bad in (log + "\n" + log, "\n".join(reversed(log.splitlines())), ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_reading_checks_bind_both_addresses_and_all_branches(self):
        name = "game-toro-reading-confirmation"
        log = ("Reading correction 4e27 echo c266 one keyboard, three answers, memo row 163 tab 5\n"
               "Actor 0 reading paths 5 from learned row 163")
        self.assertEqual(measurements(name, log)["paths"], 5)
        for bad in (log.replace("4e27", "4e20"), log.replace("c266", "ce00"), log.replace("paths 5", "paths 4"),
                    log.replace("Actor 0", "Actor 1"), log.replace("tab 5", "tab 13"), log + "\n" + log, ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_reading_cannot_mix_lessons_actors_or_reversed_transfers(self):
        name = "game-usagi-reading-resume"
        rows = [
            "Actor 2 memo explanation 1 separate farewell 1",
            "Actor 2 separate lesson converted, 4 follow-up questions, activity and memo verified",
            "Actor 2 converted word saved with pending reading at 163",
            "Selection 1 site 63d9c topic 4e74 row -1",
            "Actor 2 reading topic 4e74 echo c165 answers 3 editor 1 memo row 163 activity 422 uses 0 to 1",
            "Selection 1 site 67ce0 topic 8e05 row -1",
            "Actor 2 cold predictions 24 to 23 index 9 to 0 cancel 1 retained memo 163",
            "Actor 2 cold memo row 163 confirmed",
            "Actor 2 lesson, edit and cold memo in separate processes with two six-file transfers",
        ]
        log = "\n".join(rows)
        self.assertEqual(measurements(name, log)["cold_memos"], 1)
        self.assertEqual(measurements(name, log)["cold_history"], 1)
        for bad in (log.replace("Actor 2", "Actor 1", 1), log.replace("farewell 1", "farewell 0"),
                    log.replace("24 to 23", "24 to 24"), log.replace("9 to 0", "9 to 1"),
                    log.replace("67ce0", "6bdfd"), log.replace("8e05", "8d2d"),
                    log.replace("cancel 1", "cancel 0"), log.replace("retained memo 163", "retained memo 164"),
                    "\n".join(rows[:-3] + rows[-2:]), "\n".join(rows[:-3] + rows[-3:-1][::-1] + rows[-1:]),
                    log.replace("63d9c", "67fac"), log.replace("activity 422", "activity 0"),
                    log.replace("echo c165", "echo cb98"), log.replace("uses 0", "uses 1"),
                    log.replace("editor 1", "editor 2"), "\n".join(rows[:-2] + rows[-2:][::-1]),
                    "\n".join(rows[1:]), log + "\n" + rows[-1]):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_history_and_selection_reports_require_their_own_lesson_fields(self):
        from native_verification import check_contact_lessons, contact_lessons

        old = dict(history_topics=3, history_intervals=297, redraws=6, restored_topics=3,
                   repeat_greetings=0, follow_up_answers=0, word_profiles=3)
        _, current = contact_lessons(0)
        check_contact_lessons("Toro", old, False)
        check_contact_lessons("Toro", current, True)
        with self.assertRaises(ValueError):
            check_contact_lessons("Toro", old, True)
        with self.assertRaises(ValueError):
            check_contact_lessons("Toro", current, False)
        for record, selection in ((old, False), (current, True)):
            for field in record:
                missing = record.copy()
                del missing[field]
                with self.assertRaises(ValueError):
                    check_contact_lessons("Toro", missing, selection)
                with self.assertRaises(ValueError):
                    check_contact_lessons("Toro", dict(record, **{field: True}), selection)

    def test_ordinary_branches_separate_helpers_and_topics_without_a_condition(self):
        from native_verification import ordinary_counts

        self.assertEqual(ordinary_counts([3072, 1024, 3072, 3072], ["3012", "333", "", "33"]),
                         dict(topic_conditions=6, topic_both=3, topic_unseen=1, topic_outcomes=8,
                              branching_topics=2, paired_topics=1))
        for bad in ([], ["0", "1"], ["x"]):
            with self.assertRaises(ValueError):
                ordinary_counts([3072], bad)

    def test_follow_up_questions_require_the_owning_report_and_actor(self):
        from native_code_inventory import ACTORS
        from native_verification import check_contact_lessons, contact_lessons, follow_up_lessons

        for actor, name in enumerate(ACTORS):
            _, earlier = contact_lessons(actor)
            fields = follow_up_lessons(actor)
            current = earlier | fields
            check_contact_lessons(name, earlier, True)
            check_contact_lessons(name, current, True, True)
            with self.assertRaises(ValueError):
                check_contact_lessons(name, current, True)
            with self.assertRaises(ValueError):
                check_contact_lessons(name, current, False, True)
            for key in fields:
                missing = current.copy()
                del missing[key]
                for bad in (missing, current | {key: True}, current | {key: current[key]+1}):
                    with self.assertRaises(ValueError):
                        check_contact_lessons(name, bad, True, True)

    @staticmethod
    def inu_name_report():
        prefix = "Lesson callback actor 3 rank 83 topic 334368 store 334743 target 334186 row "
        pair = [prefix + f"{row} lines {count} editors 2 answers 2 free 163 visits 1 repeat 0 return 1"
                for row, count in [(0, 4), (600, 0)]]
        total = "Lesson writers actor 3 assignments 1 targets 1 inputs 2"
        return "\n".join(pair + [total])

    def test_familiar_name_writers(self):
        from native_verification import lesson_replies, lesson_writer_totals
        from record_native_run import read_lesson_replies

        self.assertEqual([lesson_writer_totals(whom) for whom in ("Toro", "Robo", "Usagi", "Inu", "Kaeru")],
                         [(33, 8), (10, 10), (23, 23), (1, 1), (0, 0)])
        log = self.inu_name_report()
        *pair, total = log.splitlines()
        fields = read_lesson_replies(3, log)
        self.assertEqual(fields["lesson_reply_334743_lines_0"], 4)
        self.assertEqual(fields["lesson_reply_334743_lines_600"], 0)
        self.assertEqual(read_lesson_replies(4, "Lesson writers actor 4 assignments 0 targets 0 inputs 0"), {})
        for bad in (log.replace("334743", "334744"), log.replace("repeat 0", "repeat 1"),
                    log.replace("334186", "334187"), log.replace("row 600", "row 0"),
                    log.replace("inputs 2", "inputs 1"), log.replace("visits 1", "visits 2"),
                    "\n".join(pair[::-1] + [total]), log + "\n" + pair[0], log.replace(pair[1], "")):
            with self.assertRaises(ValueError):
                read_lesson_replies(3, bad)
        name = "game-inu-lesson-categories"
        node = dict(state="passed", observations=fields)
        self.assertEqual(lesson_replies({name: node}), {"Inu": fields})
        self.assertEqual(lesson_replies({name: {"state": "passed"}}, current=False), {})
        for bad in ({"game-robo-lesson-categories": node}, {name: {**node, "state": "failed"}},
                    {name: {"state": "passed"}}, {name: {**node, "observations": {**fields,
                     "lesson_reply_334743_visits": True}}}):
            with self.assertRaises(ValueError):
                lesson_replies(bad)

    def test_existing_name_prompts(self):
        from native_verification import profile_name_results
        from record_native_run import profile_name_log

        lines = []
        for rank, topic in [(818, 190761), (436, 329995), (99, 452609)]:
            for row in (0, 600):
                known = topic == 329995 and row == 600
                lines.append(f"Name callback actor 0 rank {rank} topic {topic} target 40116 row {row} "
                             f"lines {0 if row else 3} editors {1 if known else 2} answers {2 if known else 1} "
                             f"free {164 if rank == 99 else 163} farewell 513530 return 1")
        log = "\n".join(lines)
        fields = profile_name_log(0, log)
        self.assertEqual(len(fields), 21)
        self.assertEqual(fields["profile_name_436_editors"], 3)
        self.assertEqual(fields["profile_name_99_answers"], 2)
        self.assertEqual(fields["profile_name_818_nickname"], 0x7D5FA)
        self.assertEqual(profile_name_log(2, ""), {})
        with self.assertRaises(ValueError):
            profile_name_log(1, log)
        for bad in [log.replace(" 818 ", " 436 "), log.replace("row 600", "row 0"), log.replace("164", "163"),
                    log.replace("513530", "376515"), "\n".join(lines[::-1]), log + "\n" + lines[-1], ""]:
            with self.assertRaises(ValueError):
                profile_name_log(0, bad)
        name = "game-toro-lesson-categories"
        node = {"state": "passed", "observations": fields}
        self.assertEqual(profile_name_results({name: node}), {"Toro": fields})
        with self.assertRaises(ValueError):
            profile_name_results({"game-inu-lesson-categories": node})
        with self.assertRaises(ValueError):
            profile_name_results({name: {**node, "state": "failed"}})
        for key, value in fields.items():
            for wrong in (value + 1, float(value)):
                node["observations"] = {**fields, key: wrong}
                with self.assertRaises(ValueError):
                    profile_name_results({name: node}, current=False)
        node["observations"] = {}
        self.assertEqual(profile_name_results({name: node}, current=False), {})
        with self.assertRaises(ValueError):
            profile_name_results({name: node})

    @staticmethod
    def town_reports(actor):
        lines = ["Kaeru creature residence 2 unregistered 1 mentions 2"] if actor == 4 else []
        lines.append(f"Residence actor {actor} town 163 class 64 detail 288 answers {[1, 1, 2, 1, 2][actor]}")
        return "\n".join(lines)+"\n"

    def test_town_is_used_only_after_the_lesson(self):
        from native_verification import town_lessons
        from record_native_run import town_lesson
        names = ["toro", "robo", "usagi", "inu", "kaeru"]
        tests = {}
        for actor, name in enumerate(names):
            lines = self.town_reports(actor)
            counts = town_lesson(actor, lines)
            tests[f"game-{name}-lesson-categories"] = {"state": "passed", "observations": counts}
            for invalid in [lines+lines, lines.replace(" 288 ", " 32 "), lines.replace(" 163 ", " 164 "),
                            self.town_reports((actor+1) % 5), ""]:
                with self.assertRaises(ValueError):
                    town_lesson(actor, invalid)
        self.assertEqual(len(town_lessons(tests)), 5)
        for record in tests.values():
            values = record["observations"]
            for key, n in values.items():
                for changed in [True, 3-n]:
                    record["observations"] = {**values, key: changed}
                    with self.assertRaises(ValueError):
                        town_lessons(tests)
            record["observations"] = {}
            with self.assertRaises(ValueError):
                town_lessons(tests, current=False)
            record["observations"] = values

    @staticmethod
    def letter_reports(actor):
        lines = []
        for prior in [-1, 0, 1, 2, 3, 4]:
            answers = [0, 1, 0, 0, 0] if prior == -1 else [2, 2, 1, 1, 1]
            lines.append(f"sender-lessons actor={actor} sender={prior} greeting_answers={answers[actor]} "
                         f"gifts=1 diaries=1 lessons=3 memo_lesson={2 if prior == -1 else 1} memo_answers=2 "
                         f"name_lines={0 if prior == -1 else 3} repeats=0 flags=65")
        return "\n".join(lines)+"\n"

    def test_sender_histories_belong_to_one_companion_and_one_lesson(self):
        from native_verification import sender_lessons
        from record_native_run import sender_history
        names = ["toro", "robo", "usagi", "inu", "kaeru"]
        tests = {}
        for actor, name in enumerate(names):
            lines = self.letter_reports(actor)
            counts = sender_history(actor, lines)
            tests[f"game-{name}-lesson-categories"] = {"state": "passed", "observations": counts}
            for row in lines.splitlines():
                for change in ("", row+"\n"+row, row.replace("repeats=0", "repeats=1"),
                               row.replace("memo_lesson=", "memo_lesson=4")):
                    with self.subTest(row=row, change=change), self.assertRaises(ValueError):
                        sender_history(actor, lines.replace(row, change))
            with self.assertRaises(ValueError):
                sender_history((actor + 1) % 5, lines)
        self.assertEqual(list(sender_lessons(tests).values()), [[2, 1, 1, 1, 1, 1]]*5)
        for record in tests.values():
            values = record["observations"]
            for key, n in values.items():
                for changed in [True, 3-n]:
                    record["observations"] = {**values, key: changed}
                    with self.subTest(key=key, n=n), self.assertRaises(ValueError):
                        sender_lessons(tests)
            record["observations"] = {}
            with self.assertRaises(ValueError):
                sender_lessons(tests, current=False)
            record["observations"] = values

    @staticmethod
    def stock_report(actor):
        if actor == 4:
            return ("Stock word actor 4 row 1 bytes 414243\n"
                    "Species verified actor 4 inputs 0 responses 0")
        return ("Stock word actor 3 row 1 bytes 4142\n"
                "Species writer actor 3 rank 83 topic 334368 store 334743 target 334186 row 1 lines 4 "
                "editors 2 answers 2 free 163 visits 1 repeat 0 return 1\n"
                "Species verified actor 3 inputs 1 responses 1")

    @patch.dict("record_native_run.STOCK_WORD_HASH", {3: hashlib.sha256(b"AB").hexdigest()})
    def test_species_names(self):
        from native_verification import species_entries, species_results
        from record_native_run import read_species

        entries = [e for actor in ("Toro", "Robo", "Usagi", "Inu", "Kaeru") for e in species_entries(actor)]
        self.assertEqual(len(entries), 67)
        self.assertEqual(sum(e["lines"] > 0 for e in entries), 59)
        self.assertEqual(len({e["reused"] for e in entries if e.get("reused")}), 7)
        self.assertEqual([e["rank"] for e in entries if not e["lines"] and e["editors"] == 2], [481])
        log = self.stock_report(3)
        fields = read_species(3, log)
        self.assertEqual(fields["species_writer_334743_answers"], 2)
        for bad in (log.replace("4142", "4143"), log.replace("4142", "41"), log.replace("4142", "4"),
                    log.replace("rank 83", "rank 82"), log.replace("row 1", "row 0"), log.replace("return 1", "return 0"),
                    log.replace("responses 1", "responses 0"), log + "\n" + log, ""):
            with self.assertRaises(ValueError):
                read_species(3, bad)
        name = "game-inu-lesson-categories"
        record = dict(state="passed", observations=fields)
        self.assertEqual(species_results({name: record}), {"Inu": fields})
        self.assertEqual(species_results({name: {"state": "passed"}}, current=False), {})
        for bad in ({"game-robo-lesson-categories": record}, {name: {**record, "state": "failed"}},
                    {name: {"state": "passed"}}, {name: {**record, "observations": {**fields, "species_inputs": True}}}):
            with self.assertRaises(ValueError):
                species_results(bad)

    @staticmethod
    def repeat_log(actor):
        from room_outing_cases import REPEAT_WORD_MESSAGES
        lines = [f"Learned labels actor {actor} pairs 81 roles 101 responses 202"]
        lengths = (13, 3, 9, 14, 6, 11, 11, 3, 1, 3, 3, 7, 3, 4, 1, 7, 1, 1)
        for arm, length in enumerate(lengths):
            mask = 4**length - 1
            lines.append(f"Label group actor {actor} class {1 << arm} pc {REPEAT_WORD_MESSAGES[actor]} matched {mask}")
        lines.append(f"Label check actor {actor} roles 101 texts 73 responses 202")
        return "\n".join(lines)

    def test_repeated_word_classes_bind_both_answers_to_their_actor(self):
        from native_code_inventory import ACTORS
        from native_verification import repeat_word_results
        from record_native_run import read_repeat_labels
        from room_outing_cases import repeat_lesson_roles
        roles = repeat_lesson_roles()
        self.assertEqual(len(set(roles)), 101)
        self.assertEqual(len({(kind, detail) for kind, detail, _ in roles}), 81)
        self.assertEqual({detail for kind, detail, _ in roles if kind == 16}, {17, 33, 34, 36, 40, 65})
        guest = {"game-toro-guest-lessons": {"state": "passed", "observations": {"repeat_word_count": 2}}}
        self.assertEqual(repeat_word_results(guest), {})
        self.assertEqual(repeat_word_results(guest, current=False), {})
        for i, actor in enumerate(ACTORS):
            name = f"game-{actor.lower()}-lesson-categories"
            sample = self.repeat_log(i)
            fields = read_repeat_labels(i, sample)
            test = {"state": "passed", "observations": fields, "scripts": ["test_room_text.py"],
                    "programs": ["room-talk-state-tests.exe"]}
            self.assertEqual(repeat_word_results({name: test}), {actor: fields})
            self.assertEqual(sum(v.bit_count() for k, v in fields.items() if k.startswith("repeat_label_class_")), 202)
            old = {name: {**test, "observations": {}}}
            self.assertEqual(repeat_word_results(old, current=False), {})
            with self.assertRaises(ValueError):
                repeat_word_results(old)
            for key, value in fields.items():
                for wrong in (True, value - 1, value + 1):
                    altered = {**test, "observations": {**fields, key: wrong}}
                    with self.assertRaises(ValueError):
                        repeat_word_results({name: altered})
            for changed in ({"state": "failed"}, {"programs": []}, {"scripts": ["another.py"]}):
                with self.assertRaises(ValueError):
                    repeat_word_results({name: {**test, **changed}})
            for line in sample.splitlines():
                for wrong in ("", line + "\n" + line, line + "0"):
                    with self.assertRaises(ValueError):
                        read_repeat_labels(i, sample.replace(line, wrong))
            with self.assertRaises(ValueError):
                read_repeat_labels((i + 1) % 5, sample)

    @patch.dict("record_native_run.STOCK_WORD_HASH", {3: hashlib.sha256(b"AB").hexdigest(),
                                                     4: hashlib.sha256(b"ABC").hexdigest()})
    def test_lesson_paths_require_all_answers_from_the_selected_actor(self):
        name = "game-kaeru-lesson-categories"
        log = ("Actor 4 completed lessons 19 alternatives 614 paths 633 answers 5496 errors 0\n"
               "Actor 4 repeat lessons 76 homophones 19\n"
               "Trait lessons actor 4 subtypes 1 groups 1 positive 0 negative 19 serial 1\n"
               "Trait lessons actor 4 subtypes 1 groups 1 positive 19 negative 0 serial 1\n"
               "Trait lessons actor 4 subtypes 1 groups 1 positive 0 negative 19 serial 1\n"
               "Trait lessons actor 4 subtypes 1 groups 1 positive 19 negative 0 serial 1\n"
               "Repeated traits actor 4 pools 2 initial 2 draws 88 answers 528 returned 352\n"
               "Player forms actor 4 gender 1 returned 1\n"
               "Player forms actor 4 gender 2 returned 1\n"
               "Snack actor 4 hours 24 answered 88 retried 2\n"
               "Family traits actor 4 subtypes 1 groups 1 positive 19 negative 0 serial 1\n"
               "Kaeru family named 2 fallback 2\n"
               "Kaeru childhood named 6 fallback 9 restored 3 removed 3\n"
               "History actor 4 first 7 interval 693 redraws 14 restored 7\n"
               "Prompt traits actor 4 subtypes 1 groups 1 positive 19 negative 0 serial 1\n"
               "City story actor 4 learned 1 row 163 uses 1 returned 1")
        log = self.letter_reports(4) + self.town_reports(4) + log
        log = "Lesson writers actor 4 assignments 0 targets 0 inputs 0\n" + log
        log = self.stock_report(4) + "\n" + log
        log = self.repeat_log(4) + "\n" + log
        self.assertEqual(measurements(name, log)["redraws"], 14)
        self.assertEqual(measurements(name, log)["restored_topics"], 7)
        self.assertEqual(measurements(name, log)["form_cases"], 2)
        self.assertEqual(measurements(name, log)["snack_visits"], 88)
        self.assertEqual(measurements(name, log)["snack_retries"], 2)
        self.assertEqual(measurements(name, log)["family_fallback"], 2)
        from native_verification import kaeru_childhood
        record = {"state": "passed", "observations": measurements(name, log)}
        counts = kaeru_childhood({name: record})
        self.assertEqual((counts["childhood_named"], counts["childhood_fallback"]), (6, 9))
        for key in counts:
            for n in [None, True, counts[key] - 1]:
                bad = dict(counts)
                if n is None:
                    del bad[key]
                else:
                    bad[key] = n
                with self.subTest(key=key, n=n), self.assertRaises(ValueError):
                    kaeru_childhood({name: dict(record, observations=bad)}, current=False)
        for receipt in log.splitlines()[-9:]:
            for replacement in ("", receipt + "\n" + receipt, receipt.replace("actor 4", "actor 3").replace("named 2", "named 1")
                                .replace("named 6", "named 5")):
                with self.assertRaises(ValueError):
                    measurements(name, log.replace(receipt, replacement))
        for value in ("interval 693", "redraws 14", "restored 7", "row 163"):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(value, value[:-1]+"0"))
        for bad in (log.replace("88 retried 2", "89 retried 1"), log.replace("hours 24", "hours 23")):
            with self.assertRaises(ValueError):
                measurements(name, bad)
        guest = log[:log.index("Snack actor")].replace(self.town_reports(4), self.town_reports(3))
        guest = guest.replace(self.letter_reports(4), self.letter_reports(3))
        guest = guest.replace("Lesson writers actor 4 assignments 0 targets 0 inputs 0", self.inu_name_report())
        guest = guest.replace(self.stock_report(4), self.stock_report(3))
        guest = guest.replace(self.repeat_log(4), self.repeat_log(3))
        guest = guest.replace("actor 4", "actor 3").replace("Actor 4", "Actor 3")
        guest = guest.replace("gender 1 returned 1", "gender 1 returned 16").replace(
            "gender 2 returned 1", "gender 2 returned 16")
        guest = guest.replace("Player forms actor 3 gender 1",
                              "Inu memories age 14 returned 9 age 15 returned 9\nPlayer forms actor 3 gender 1")
        guest += ("First day Inu profiles 4 callbacks 76 returned 20\n"
                  "Break traits actor 3 subtypes 1 groups 1 positive 19 negative 0 serial 1\n"
                  "Break traits actor 3 subtypes 1 groups 1 positive 19 negative 0 serial 1\n"
                  "Inu free time profiles 2 callbacks 38 returned 4\n"
                  "Inu age replies original 6 adjusted 6 clamped 2\n"
                  "Inu partner names asked 4 retried 2\n"
                  "Gift traits actor 3 subtypes 1 groups 1 positive 19 negative 0 serial 1\n"
                  "Inu thread story named 2 plain 2\n")
        self.assertEqual(measurements("game-inu-lesson-categories", guest)["thread_with_name"], 2)
        self.assertEqual(measurements("game-inu-lesson-categories", guest)["age_clamps"], 2)
        self.assertEqual(measurements("game-inu-lesson-categories", guest)["history_topics"], 0)
        self.assertEqual(measurements("game-inu-lesson-categories", guest)["form_cases"], 32)
        for broken in (guest.replace("gender 2", "gender 1"), guest.replace("returned 16", "returned 15"),
                       guest.replace("named 2 plain 2", "named 1 plain 3"),
                       guest.replace("Gift traits actor 3", "Gift traits actor 2"),
                       guest + "Toro romance spellings declined 1 answered 2",
                       guest + "Toro partner new 2 received 2 introduced 2"):
            with self.assertRaises(ValueError):
                measurements("game-inu-lesson-categories", broken)
        with self.assertRaises(ValueError):
            measurements("game-inu-lesson-categories", guest + "Robo series cold 3 taught 1 replay 2 opened 6")
        self.assertEqual(measurements(name, log)["paths"], 633)
        self.assertEqual(measurements(name, log)["repeats"], 76)
        self.assertEqual(measurements(name, log)["trait_returns"], 352)
        for old, new in (("pools 2", "pools 1"), ("draws 88", "draws 87"),
                         ("initial 2", "initial 1"), ("negative 19", "negative 18"),
                         ("answers 528", "answers 527"), ("returned 352", "returned 351"),
                         ("positive 19", "positive 18"), ("traits actor 4", "traits actor 3")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(old, new, 1))
        for bad in (log.replace("Actor 4", "Actor 1"), log.replace("19", "18"), log.replace("614", "0"),
                    log.replace("633", "632"), log.replace("5496", "5495"), log.replace("errors 0", "errors 1"),
                    log.splitlines()[0], log.replace("76", "75"), log.replace("homophones 19", "homophones 18"),
                    log.replace("4 repeat", "2 repeat"), log + "\n" + log, ""):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_series_binds_the_selection_completion_and_new_activity(self):
        name = "game-usagi-room-continuity"
        lines = ["Actor 2 day 1 contacts 2 hour 11 minute 37"]
        selections = [("625a4", "4f919", 7), ("625a4", "4f4cf", 4)]
        selections += [("63dc1", "6206e", -1)] * 10 + [("67ce0", "8e05", -1)]
        for i, (site, topic, row) in enumerate(selections, 1):
            lines += [f"Selection {i} site {site} topic {topic} row {row}",
                      f"Contact {i} topic {topic} last 123 messages 2 answers 1 editors 1 completed 1 frame {i}",
                      f"After contact {i} activity {i} command 368"]
        lines += ["After save day 1 contacts 14 diary 4 expected 4 resets 1",
                  "Verified 12 room contacts, diary timer, next-day contact, System saves and cold lesson",
                  "Verified live midnight, a second-day contact, a cancelled lesson and System save"]
        log = "\n".join(lines)
        self.assertEqual(measurements(name, log)["catalog_picks"], 2)
        for fragment, replacement in (("4f919", "6206e"), ("site 625a4", "site 65935"),
                                      ("row 4", "row 7"), ("After contact 5", "After contact 6"),
                                      ("activity 13", "activity 12"), ("resets 1", "resets 0"),
                                      ("day 1 contacts 2", "day 1 contacts 1")):
            with self.assertRaises(ValueError):
                measurements(name, log.replace(fragment, replacement, 1))

    def test_ineligible_reading_is_rejected_before_the_same_contact_continues(self):
        name = "game-inu-room-continuity"
        lines = ["Actor 3 day 1 contacts 2 hour 11 minute 37"]
        choices = [("65935", "51d23", 62), ("65935", "5b8a6", 29)]
        choices += [("67fd1", "654e7", -1)] * 10 + [("6beb5", "8da4", -1)]
        for i, (site, topic, row) in enumerate(choices, 1):
            if i == 3:
                lines += ["Selection 3 site 67fac topic 4d85 row -1", "Rejected 3 topic 4d85"]
            lines += [f"Selection {i} site {site} topic {topic} row {row}",
                      f"Contact {i} topic {topic} last 123 messages 2 answers 1 editors 1 completed 1 frame {i}",
                      f"After contact {i} activity {i} command 368"]
        lines += ["After save day 1 contacts 14 diary 4 expected 4 resets 1",
                  "Verified 12 room contacts, diary timer, next-day contact, System saves and cold lesson",
                  "Verified live midnight, a second-day contact, a cancelled lesson and System save"]
        log = "\n".join(lines)
        self.assertEqual(measurements(name, log)["reading_skips"], 1)
        for bad in (log.replace("Rejected 3 topic 4d85\n", ""), log.replace("Rejected 3", "Rejected 2"),
                    log.replace("site 67fac", "site 67fd1"), log.replace("Rejected 3 topic 4d85", "Rejected 3 topic 654e7"),
                    log.replace("Contact 3 topic 654e7", "Contact 3 topic 4d85"),
                    log.replace("Selection 3 site 67fd1 topic 654e7 row -1", "Selection 3 site 65935 topic 5b8a6 row 29")):
            with self.assertRaises(ValueError):
                measurements(name, bad)

    def test_calendar_requires_both_policies_and_returns_for_each_actor(self):
        name = "game-usagi-catalog"
        checks = "Stay calendar checks 4864, penultimate callback returns 24"
        row = ("Actor 2 zero, entries 124, trials 499, direct 498, after retry 0, "
               "refusals 1, answers 1119, non-first 613")
        log = "\n".join((checks, row, row.replace("zero", "seeded")))
        for bad in (log.replace("Actor 2", "Actor 1", 1), log.replace("124", "113", 1),
                    log.replace("4864", "0"), log.replace("returns 24", "returns 23"),
                    log.replace("seeded", "zero"), log.replace(checks, ""), log + "\n" + checks):
            with self.assertRaises(ValueError):
                measurements(name, bad)
        values = measurements(name, log)
        self.assertEqual((values["topics"], values["penultimate_returns"], values["declined"]), (124, 24, 2))

    def test_extra_outings_need_both_trips_and_cold_menus_for_every_scene(self):
        name = "game-robo-additional-outings"
        lines = []
        for course, fields in (("occupation", "8 4"), ("food", "128 2")):
            lines.append(f"Actor 1 separate lesson {course}, 4 follow-up questions, activity and memo verified")
            lines.append(f"Saved actor 1 learned {course} fields 28708 1 {fields} 132")
        for scene in (1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 14, 15, 16):
            for trip, how in enumerate(("manual", "automatic"), 1):
                model = 51 if scene == 7 else 31+3*scene
                lines.append(f"Actor 1 trip {trip} destination {scene} model {model} RGB 130560 ASC 336 "
                             f"then home ASC 368, activity serials {2*trip} -> {2*trip+1} -> {2*trip+2} "
                             f"at update {2000*trip}, {how} return, deadline 7 minutes from departure")
            lines.append(f"Actor 1 destination {scene} survived System save and cold menu")
        for scene in (11, 15, 16):
            lines.append(f"Actor 1 destination {scene} refused occupation and resumed at home")
        self.assertEqual(measurements(name, "\n".join(lines))["trips"], 26)
        for index in range(len(lines)):
            with self.assertRaises(ValueError):
                measurements(name, "\n".join(lines[:index] + lines[index+1:]))

    def test_two_store_contacts_keep_the_same_greeting(self):
        from native_verification import store_greeting
        from record_native_run import store_camera_measurements, store_greeting_measurements
        line = ("Store greeting call 3691 shown 3707 ink 156 wide 345 follow 275 messages 5 answers 1 "
                "editors 1 reset 4380 finish 4380 activity 953 at 4441 home 444 at 4991")
        route = ("Store camera model 82 serial 12 frame 3687 wide 2658 follow 3406 back 2658 "
                 "RGB 129411 home 408 update 4249")
        base = {"travel_0_17_1_model": 82, **store_camera_measurements(route)}
        obs = {**base, **store_greeting_measurements(line)}

        def check(data, current=True):
            return store_greeting({"game-out-and-back": {"state": "passed", "observations": data}},
                                  current=current)

        self.assertEqual(check(base, False), {})
        self.assertEqual(check(obs)["home"], 444)
        for key in obs:
            with self.assertRaises(ValueError):
                check({k: n for k, n in obs.items() if k != key})
        for key, n in (("shown", 3690), ("answers", True), ("editors", 0), ("home", 953), ("activity", 444),
                       ("ink", 0), ("wide", 275), ("finish", 4381), ("resumed", 4380), ("extra", 1)):
            with self.assertRaises(ValueError):
                check({**obs, "store_greeting_"+key: n})
        for malformed in ("", line + "\n" + line, line + " ", line.replace("156", "-1")):
            with self.assertRaises(ValueError):
                store_greeting_measurements(malformed)

    def test_outing_greeting_pairs(self):
        from native_verification import outing_greetings
        from record_native_run import outing_greeting_measurements

        lines = [
            "Outing greeting 13 0 70 838 2 1678 1696 2 156 366 10 2 0 2739 2800 837 3350 421",
            "Outing greeting 13 1 70 838 2 1678 1698 2 156 295 10 2 0 2794 2855 818 3405 441",
            "Outing greeting 18 0 85 986 6 2908 2926 2 156 351 6 1 1 3570 3631 981 4181 445",
            "Outing greeting 18 1 85 986 6 2908 2928 2 156 345 5 1 1 3576 3637 983 4187 409",
            "4/4 outing greetings returned home",
        ]
        values = outing_greeting_measurements("\n".join(reversed(lines)))

        def run(obs):
            return {"game-out-and-back": {"state": "passed", "observations": obs}}

        self.assertEqual(len(values), 64)
        self.assertEqual(outing_greetings(run({}), current=False), {})
        self.assertEqual(outing_greetings(run(values))[18]["follow"]["home"], 409)
        for key in values:
            with self.assertRaises(ValueError):
                outing_greetings(run({k: v for k, v in values.items() if k != key}))
            with self.assertRaises(ValueError):
                outing_greetings(run({**values, key: False}))
        for label, n in (("13_wide_right", 473), ("13_follow_spoken", 1696),
                         ("18_follow_editors", 0), ("18_wide_home", 0), ("13_extra", 7)):
            with self.assertRaises(ValueError):
                outing_greetings(run({**values, f"outing_greet_{label}": n}))
        for invalid in (lines[1:], lines[:-1], lines+lines[:1]):
            with self.assertRaises(ValueError):
                outing_greeting_measurements("\n".join(invalid))

    def test_near_walk_counters(self):
        from native_verification import near_walks
        from record_native_run import near_walk_measurements

        lines = ["Near walk 4 43 547 3 1562 535 858 408 5 2124",
                 "Near walk 10 61 732 12 4360 563 942 408 14 4922",
                 "2/2 near walks returned home"]
        obs = near_walk_measurements("\n".join(reversed(lines)))

        def run(values):
            return {"game-out-and-back": {"state": "passed", "observations": values}}

        self.assertEqual(len(obs), 18)
        self.assertEqual(near_walks(run(obs))[10]["follow_height"], 563)
        self.assertEqual(near_walks(run({}), current=False), {})
        for key in obs:
            with self.assertRaises(ValueError):
                near_walks(run({**obs, key: False}))
            with self.assertRaises(ValueError):
                near_walks(run({k: v for k, v in obs.items() if k != key}))
        for key, n in (("4_follow_height", 600), ("10_wide_height", 980), ("10_home_frame", 4372),
                       ("4_serial", 5), ("10_command", 547), ("4_extra", 7)):
            with self.assertRaises(ValueError):
                near_walks(run({**obs, f"near_walk_{key}": n}))
        for bad in (lines[1:], lines[:-1], lines + lines[:1], lines + ["Near walk 4"]):
            with self.assertRaises(ValueError):
                near_walk_measurements("\n".join(bad))

    def test_store_camera_requires_two_visits_and_both_lenses(self):
        from native_verification import store_camera
        from record_native_run import store_camera_measurements

        line = ("Store camera model 82 serial 12 frame 3687 wide 2658 follow 3406 "
                "back 2658 RGB 129411 home 408 update 4249")
        record = {"travel_0_17_1_model": 82, **store_camera_measurements(line)}
        def check(data, current=True):
            return store_camera({"game-out-and-back": {"state": "passed", "observations": data}},
                                current=current)

        self.assertEqual(check(record)["follow"], 3406)
        self.assertEqual(check({}, current=False), {})
        self.assertEqual(store_camera({"game-out-and-back": {"state": "failed"}}), {})
        for key in record:
            for n in (False, None, 0):
                with self.assertRaises(ValueError):
                    check({**record, key: n})
            with self.assertRaises(ValueError):
                check({k: n for k, n in record.items() if k != key})
        for key, n in (("wide", 2657), ("follow", 2658), ("back", 3406), ("serial", 1),
                       ("frame", 4237), ("rgb", 100000), ("rgb", 130561), ("home", 1295),
                       ("model", 81), ("extra", 1)):
            with self.assertRaises(ValueError):
                check({**record, "store_camera_"+key: n}, current=False)
        for bad in ("", line + "\n" + line, line + " 0", line.replace("back", "follow"),
                    line.replace("2658", "-2658")):
            with self.assertRaises(ValueError):
                store_camera_measurements(bad)

    def test_outing_grid_requires_visible_scenes_and_successive_activities(self):
        plan = outing_routes()
        destinations = [pair for visits in plan.values() for pair in visits]
        self.assertEqual(len(destinations), 75)
        self.assertEqual(len(set(destinations)), 75)
        self.assertEqual({scene for _, scene in destinations}, set(range(1, 20)))
        name = "game-out-and-back"
        rows = []
        for _, scene in plan[name]:
            model = 51 if scene == 7 else 31+3*scene
            line = (f"Actor 0 trip 1 destination {scene} model {model} RGB 130560 ASC 795 then home ASC 342, "
                    "activity serials 1 -> 2 -> 3 at update 1800")
            if scene == 12:
                rows.append(line+", manual return, deadline 10 minutes from departure")
                line = ("Actor 0 trip 2 destination 12 model 67 RGB 130560 ASC 788 then home ASC 345, "
                        "activity serials 3 -> 6 -> 7 at update 4100, automatic return, deadline 5 minutes from departure")
            rows.append(line)
        rows.extend(("Wide roof travel updates 1650 left 568 right 524 west -1800 east 1781",
                     "Near walk 4 43 547 3 1562 535 858 408 5 2124",
                     "Near walk 10 61 732 12 4360 563 942 408 14 4922",
                     "2/2 near walks returned home",
                     "Outing greeting 13 0 70 838 2 1678 1696 2 156 366 10 2 0 2739 2800 837 3350 421",
                     "Outing greeting 13 1 70 838 2 1678 1698 2 156 295 10 2 0 2794 2855 818 3405 441",
                     "Outing greeting 18 0 85 986 6 2908 2926 2 156 351 6 1 1 3570 3631 981 4181 445",
                     "Outing greeting 18 1 85 986 6 2908 2928 2 156 345 5 1 1 3576 3637 983 4187 409",
                     "4/4 outing greetings returned home",
                     "Store camera model 82 serial 12 frame 3687 wide 2658 follow 3406 back 2658 RGB 129411 home 408 update 4249",
                     "Store greeting call 3691 shown 3707 ink 156 wide 345 follow 275 messages 5 answers 1 "
                     "editors 1 reset 4380 finish 4380 activity 953 at 4441 home 444 at 4991",
                     "Contact 2 topic 7d43a last 7d5fa messages 5 answers 1 editors 1 completed 1 frame 2429",
                     "After contact 2 activity 6 command 796",
                     "Roof contact west zoom 530 wide 35 x -1800 answers 1 editors 1 home 346",
                     "Contact 2 topic 7d43a last 7d577 messages 7 answers 2 editors 0 completed 1 frame 3751",
                     "After contact 2 activity 11 command 807",
                     "Roof contact east zoom 770 wide 35 x 1800 answers 2 editors 0 home 374",
                     "2/2 roof conversations returned home",
                     "15/15 destinations returned home"))
        log = "\n".join(rows)
        obs = measurements(name, log)
        visits = outing_returns({name: {"state": "passed", "observations": obs}})
        self.assertEqual(sum(map(len, visits.values())), 16)
        self.assertEqual(len(visits[0, 12]), 2)
        self.assertEqual(visits[0, 12][1]["away"], 788)
        from native_verification import roof_conversations
        frame = {name: {"state": "passed", "observations": obs}}
        contacts = roof_conversations(frame)
        self.assertEqual((contacts["west"]["answers"], contacts["east"]["editors"]), (1, 0))
        for key in ("roof_contact_west_wide", "roof_contact_east_end", "roof_contact_east_distance"):
            for value in (None, True, 0):
                with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                    roof_conversations({name: {"state": "passed", "observations": {**obs, key: value}}})
        for old, new in (("trip 2", "trip 1"), ("model 51", "model 52"), ("RGB 130560", "RGB 0"),
                         ("ASC 795", "ASC 1295"), ("then home ASC 342", "then home ASC 0"),
                         ("3 -> 6", "4 -> 6"), ("4100", "1800"), ("automatic", "manual"),
                         ("5 minutes", "4 minutes"), ("left 568", "left 0"), ("east 1781", "east 942"),
                         ("-1800", "-2600"), ("right 524", "right 1200"), ("15/15", "14/15"),
                         ("x -1800", "x 1800"), ("530", "25"), ("east zoom", "west zoom"),
                         ("editors 0 home", "editors 1 home"), ("command 807", "command 1295")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                measurements(name, log.replace(old, new))
        for line in rows:
            for new in ("", line+"\n"+line):
                with self.subTest(line=line), self.assertRaises(ValueError):
                    measurements(name, log.replace(line, new))
        old = {name: {"state": "passed", "observations": {}}}
        self.assertEqual(outing_returns(old, current=False), {})
        with self.assertRaises(ValueError):
            outing_returns(old)

    def test_command_must_be_headless_and_silent(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            exe = root / "game/dokodemo-game.exe"
            exe.parent.mkdir()
            exe.touch()
            test = {"name": "example", "command": [str(exe)], "config": "Release",
                    "properties": [{"name": "ENVIRONMENT", "value": ["DOKODEMO_TEST_AUDIO=null"]}]}
            with self.assertRaisesRegex(ValueError, "headless startup"):
                command_links(test, root, root, {})
            test["properties"] = []
            with self.assertRaisesRegex(ValueError, "null audio"):
                command_links(test, root, root, {})

    def test_source_and_input_stamps(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "CMakeLists.txt").write_bytes(b"example\n")
            for folder in ("tools", "src", "scripts", "assets"):
                (root / folder).mkdir()
            before = source_stamp(root)
            code = root / "src/example.cpp"
            code.write_bytes(b"example\n")
            after = source_stamp(root)
            self.assertNotEqual(before, after)
            code.write_bytes(b"example\r\n")
            self.assertEqual(after, source_stamp(root))
            code.write_bytes(b"change\n")
            self.assertNotEqual(after, source_stamp(root))
            code.unlink()
            self.assertEqual(before, source_stamp(root))
            media = root / "assets/example"
            media.write_bytes(b"one")
            stamp = folder_stamp(media.parent)
            media.write_bytes(b"two")
            self.assertNotEqual(stamp, folder_stamp(media.parent))
            self.assertEqual(before, source_stamp(root))


class DialogueTests(unittest.TestCase):
    def test_room_default_dispatch_prelude(self):
        from record_native_run import DEFAULT_SLOT_CHECKS, checked_trace
        name = "game-room-talk-roster"
        runner = {"programs": ["room-talk-state-tests.exe"]}
        prefix = "".join(f"KSC default slot {op} next byte, frame and child dispatch verified\n"
                         for op in DEFAULT_SLOT_CHECKS)
        body = "first\nsecond"
        self.assertEqual(checked_trace(name, prefix + body, runner), body)
        from native_code_inventory import read_script_index
        from record_native_run import ROOT
        gift = "game-toro-outing-gifts"
        delivery = {"programs": ["post-profile-tests.exe", "room-talk-state-tests.exe", "room-contact-tests.exe"],
                    "scripts": ["test_room_outing_gifts.py"]}
        size = read_script_index(ROOT)["Toro"]["instructions"]
        line = f"route_commands actor=0 profile=41 total={size} seen=1 mask=01" + "00"*((size+7)//8-1)
        log = "audio\n" + prefix + line + "\n" + body
        self.assertEqual(checked_trace(gift, log, delivery), "audio\n" + body)
        for text, command in ((log, runner), (log.replace(line, ""), delivery),
                              (log.replace("audio\n", ""), delivery),
                              (log.replace("profile=41", "profile=40"), delivery)):
            with self.assertRaises(ValueError):
                checked_trace(gift, text, command)
        for text in (body, prefix + prefix + body, body + "\n" + prefix, prefix.replace(" 8 ", " 9 ") + body,
                     prefix.replace("frame", "ignored") + body):
            with self.assertRaises(ValueError):
                checked_trace(name, text, runner)
        for suffix in ("visitors", "place-revisits", "guest-lessons", "day-places"):
            task = "game-robo-" + suffix
            with self.assertRaises(ValueError):
                checked_trace(task, prefix + body, runner)
            with self.assertRaises(ValueError):
                checked_trace(task, body, runner)
        size = read_script_index(ROOT)["Robo"]["instructions"]
        command = {"programs": ["post-profile-tests.exe"], "scripts": ["test_room_friends_menu.py"]}
        for suffix, profile in (("visitors", 44), ("guest-lessons", 45)):
            task = "game-robo-" + suffix
            line = f"route_commands actor=1 profile={profile} total={size} seen=1 mask=01" + "00"*((size+7)//8-1)
            log = body + "\n" + line
            self.assertEqual(checked_trace(task, log, command), log)
            for raw in (body, prefix + log, log + "\n" + line):
                with self.assertRaises(ValueError):
                    checked_trace(task, raw, command)
        for task, binding in ((name, {}), ("game-robo-place-revisits", {"programs": ["post-profile-tests.exe"]})):
            self.assertEqual(checked_trace(task, body, binding), body)
            with self.assertRaises(ValueError):
                checked_trace(task, prefix + body, binding)

    def reject_changes(self, name, log, *changes):
        for before, after in changes:
            self.assertIn(before, log)
            with self.subTest(test=name, field=before, replacement=after), self.assertRaises(ValueError):
                measurements(name, log.replace(before, after, 1))
        for invalid in ("", log + "\n" + log):
            with self.subTest(test=name, size=len(invalid)), self.assertRaises(ValueError):
                measurements(name, invalid)

    def test_first_roster_reconciles_every_rank_and_scripted_retry(self):
        name = "game-room-talk-roster"
        lines, summaries = [], []
        for actor, (count, direct, answers, start, end) in enumerate((
                (1057, 1052, 1157, 0x77c33, 0x138d5), (512, 503, 540, 0x57e58, 0x1433e),
                (490, 490, 542, 0x4e8c1, 0x13eb1), (512, 511, 428, 0x5934b, 0x1493c),
                (547, 538, 509, 0x599b2, 0x1445c))):
            for rank in range(count):
                topic = end if rank == count - 1 else start - rank
                replies = answers // count + int(rank < answers % count)
                lines.append(f"{rank}\t{topic:x}\t7d5fa\t4\t{replies}\t0\t{1 + int(rank >= direct)}\treturned")
            summaries.append(f"Actor {actor} first, entries {count}, trials {count}, direct {direct}, "
                             f"after retry {count - direct}, refusals 0, answers {answers}, non-first 0")
            lines.append(summaries[-1])
        log = "\n".join(lines)
        actual = measurements(name, log)
        self.assertEqual(actual, {"paths": 3118, "direct": 3094, "retries": 24, "declined": 0,
                                  "answers": 3176, "non_first": 0})
        with self.assertRaises(ValueError):
            measurements(name, "\n".join(summaries))
        self.reject_changes(name, log, (lines[1], lines[0]), (lines[0] + "\n", ""), ("77c32", "77c33"),
                            ("returned", "unfinished"), ("\t2\treturned", "\t1\treturned"),
                            ("\t4\t2\t0\t", "\t4\t1\t0\t"), ("Actor 1 first", "Actor 3 first"),
                            ("direct 1052, after retry 5", "direct 1057, after retry 0"),
                            ("answers 1157", "answers 0"), ("non-first 0", "non-first 1"))

    def test_roster_history_requires_real_returns_and_both_dictionary_paths(self):
        name = "game-roster-history"
        samples = (
            (1057, 2101, 13, 15031, 2960, 644, 64, 0, 16407),
            (512, 1003, 21, 8458, 1285, 257, 31, 2, 16425),
            (490, 960, 20, 8027, 1204, 213, 28, 1, 16467),
            (512, 1022, 2, 12745, 971, 167, 31, 0, 16463),
            (547, 1078, 16, 11579, 1093, 170, 31, 2, 16194),
        )
        lines = []
        for actor, (n, returns, retries, messages, answers, edits, restores, limit, pc) in enumerate(samples):
            for source, result in enumerate(("1", "163", "600")):
                lines.append(f"retry_question actor={actor} source={source} draws=3 row={result} answers=1 "
                             f"delay=60 reply={pc} selected={int(source < 2)} flags=1")
            lines.append(f"room_history actor={actor} entries={n} draws={2*n} returns={returns} retries={retries} "
                         f"messages={messages} answers={answers} editors={edits} expired={2*n-100} "
                         f"restores={restores} cursor={2*n%100} limit={limit} delayed={60*limit} replies={limit}")
        log = "\n".join(lines)
        result = measurements(name, log)
        self.assertEqual((result["draws"], result["returns"], result["retries"], result["expired"]),
                         (6236, 6164, 72, 5736))
        self.assertEqual((result["restores"], result["usagi_cursor"], result["controlled_questions"],
                          result["limit"], result["replies"]), (185, 80, 15, 5, 5))
        for actor, sample in zip(("toro", "robo", "usagi", "inu", "kaeru"), samples, strict=True):
            for row in (1, 163, 600):
                self.assertEqual(result[f"probe_reply_{actor}_{row}"], sample[-1])
        self.reject_changes(name, log, ("row=163", "row=600"), ("reply=16425", "reply=16467"),
                            ("flags=1", "flags=0"), ("selected=0", "selected=1"), ("delay=60", "delay=59"),
                            ("cursor=14", "cursor=0"), ("expired=880", "expired=879"),
                            ("returns=1022", "returns=1024"), ("restores=28", "restores=27"),
                            (lines[5], ""), (lines[7], lines[7]+"\n"+lines[7]), (log, log+"\nhistory_failure"))

    def test_sweep_distinguishes_direct_returns_from_protected_recovery(self):
        name = "game-usagi-roster-sweep"
        log = ("roster_sweep actor=2 first=0 roots=490 paths=43809 direct=43807 retry=0 retry_steps=0 "
               "refused=0 recovered=2 handlers=2 suffix_nil=0 suffix_preset=0 suffix_editor=0 menus=2127 "
               "labels=7691 timeout=2127 submitted=340 cancelled=340 draws=33092 lookups=6291 "
               "sampled_out=0 wide_sites=292 wide_values=24883 max_bound=401 "
               "targets=0 messages=2785 commands=59 planned=49881 unstarted=0 "
               "unreached=0 errors=0 ask_sites=348/512 ask_edges=775/1119 random_sites=123/167 "
               "random_edges=382/565 phrase_sites=162/256 phrase_edges=873/1428 call_sites=0/0 call_edges=0/0")
        dispatch = ("room_dispatch actor=2 direct=43807 opcodes=16,17,18,19,32,33,34,35,48,49,68,72,78,"
                    "80,81,83,101,103,112,128,129,130,132,133,134,135,136,137,138,139,141,142,144,145,"
                    "148,149,152,153,177,178,179,180,184,185,192,193,194,195,196,197,200,201,208,209,"
                    "210,212,224,225,226,227,240,244,245,246 builtins=4,9,10,12,17,33,34,35,83,99,240 "
                    "services=21,22")
        learned = ("\nWarm roster actor 2 lessons 18 questions 82 first 163 last 180"
                   "\ntaught_sweep actor=2 first=0 roots=490 paths=35339 direct=35337 retry=0 retry_steps=0"
                   " refused=0 recovered=2 handlers=2 suffix_nil=0 suffix_preset=0 suffix_editor=0 menus=1350"
                   " labels=4417 timeout=1350 submitted=151 cancelled=151 draws=30919 lookups=2972"
                   " sampled_out=0 wide_sites=255 wide_values=23108 max_bound=401 targets=0 messages=3657"
                   " commands=64 planned=39960 unstarted=0 unreached=0 errors=0 ask_sites=454/512"
                   " ask_edges=999/1119 random_sites=147/167 random_edges=481/565 phrase_sites=214/256"
                   " phrase_edges=1182/1428 call_sites=0/0 call_edges=0/0"
                   "\nroom_overlap actor=2 order=initial/both/learned ask_sites=0/348/106 ask_edges=0/775/224"
                   " random_sites=0/123/24 random_edges=0/382/99 phrase_sites=0/162/52 phrase_edges=0/873/309"
                   " call_sites=0/0/0 call_edges=0/0/0")
        paired = ("\nActor 2 completed lessons 19 alternatives 614 paths 633 answers 5496 errors 0"
                  "\nActor 2 repeat lessons 76 homophones 19"
                  "\nSubtype roster actor 2 pairs 81 lessons 162 answers 822 first 163 last 324"
                  "\nsubtype_sweep actor=2 first=0 roots=490 paths=43291 direct=43289 retry=0 retry_steps=0"
                  " refused=0 recovered=2 handlers=2 suffix_nil=0 suffix_preset=0 suffix_editor=0 menus=1265"
                  " labels=3996 timeout=1265 submitted=99 cancelled=99 draws=30724 lookups=12148 sampled_out=0"
                  " wide_sites=475 wide_values=29042 max_bound=401 targets=0 messages=3970 commands=64"
                  " planned=48331 unstarted=0 unreached=0 errors=0 ask_sites=492/512 ask_edges=1078/1119"
                  " random_sites=161/167 random_edges=548/565 phrase_sites=243/256 phrase_edges=1353/1428"
                  " call_sites=0/0 call_edges=0/0"
                  "\nsubtype_overlap actor=2 order=prior/both/pairs ask_sites=0/454/38 ask_edges=0/999/79"
                  " random_sites=0/147/14 random_edges=0/481/67 phrase_sites=0/214/29 phrase_edges=0/1182/171"
                  " call_sites=0/0/0 call_edges=0/0/0")
        extended = ("\nTrait lessons actor 2 subtypes 81 groups 2 positive 1539 negative 1539 serial 162"
                    "\ntrait_sweep actor=2 first=0 roots=490 paths=43603 direct=43601 retry=0 retry_steps=0"
                    " refused=0 recovered=2 handlers=2 suffix_nil=0 suffix_preset=0 suffix_editor=0 menus=1188"
                    " labels=3690 timeout=1188 submitted=89 cancelled=89 draws=30589 lookups=12907 sampled_out=0"
                    " wide_sites=497 wide_values=29517 max_bound=401 targets=0 messages=4039 commands=64"
                    " planned=48552 unstarted=0 unreached=0 errors=0 ask_sites=497/512 ask_edges=1089/1119"
                    " random_sites=162/167 random_edges=550/565 phrase_sites=248/256 phrase_edges=1381/1428"
                    " call_sites=0/0 call_edges=0/0"
                    "\ntrait_overlap actor=2 order=prior/both/current ask_sites=0/492/5 ask_edges=0/1078/11"
                    " random_sites=0/161/1 random_edges=0/548/2 phrase_sites=0/243/5 phrase_edges=0/1353/28"
                    " call_sites=0/0/0 call_edges=0/0/0"
                    "\nRatings actor 2 recipes 81 lessons 405 answers 2052 0=4 1=2 2=0 3=8 4=16"
                    "\nratings_sweep actor=2 first=0 roots=490 paths=55077 direct=55075 retry=0 retry_steps=0"
                    " refused=0 recovered=2 handlers=2 suffix_nil=0 suffix_preset=0 suffix_editor=0 menus=1398"
                    " labels=4306 timeout=1398 submitted=95 cancelled=95 draws=30659 lookups=23715 sampled_out=0"
                    " wide_sites=620 wide_values=38941 max_bound=401 targets=0 messages=3993 commands=64"
                    " planned=60268 unstarted=0 unreached=0 errors=0 ask_sites=494/512 ask_edges=1082/1119"
                    " random_sites=161/167 random_edges=548/565 phrase_sites=245/256 phrase_edges=1364/1428"
                    " call_sites=0/0 call_edges=0/0"
                    "\nratings_overlap actor=2 order=prior/both/current ask_sites=5/492/2 ask_edges=11/1078/4"
                    " random_sites=1/161/0 random_edges=2/548/0 phrase_sites=5/243/2 phrase_edges=28/1353/11"
                    " call_sites=0/0/0 call_edges=0/0/0"
                    "\nTrait lessons actor 2 subtypes 81 groups 5 positive 3857 negative 3838 serial 405"
                    "\nAnswer replay actor 2 rank 153 resume 256958 answer 2 direct 1"
                    "\nrated_traits_sweep actor=2 first=0 roots=490 paths=56234 direct=56232 retry=0"
                    " retry_steps=0 refused=0 recovered=2 handlers=2 suffix_nil=0 suffix_preset=0"
                    " suffix_editor=0 menus=1317 labels=3964 timeout=1317 submitted=81 cancelled=81 draws=30476"
                    " lookups=25397 sampled_out=0 wide_sites=669 wide_values=40480 max_bound=401 targets=0"
                    " messages=4073 commands=64 planned=61316 unstarted=0 unreached=0 errors=0 ask_sites=500/512"
                    " ask_edges=1095/1119 random_sites=162/167 random_edges=550/565 phrase_sites=253/256"
                    " phrase_edges=1410/1428 call_sites=0/0 call_edges=0/0"
                    "\nrated_traits_overlap actor=2 order=prior/both/current ask_sites=0/499/1 ask_edges=0/1093/2"
                    " random_sites=0/162/0 random_edges=0/550/0 phrase_sites=0/250/3 phrase_edges=0/1392/18"
                    " call_sites=0/0/0 call_edges=0/0/0"
                    "\nquestion_map actor=2 sites=500/512 answers=1095/1119 direct_sites=500 direct_answers=1095"
                    " flags=7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f70707f7e7f7f7f68687e7e7e7f7f7c7f7f7f7f7f7e7e7e7e7e7e7"
                    "e7f7e7e7e7e7f7f7f7f7f7f7f7f7f7e7e0000007e7f7f7f7f7f7f7f7f7f7f7f7f7f7e7e7e7e7e7e7e7f7c7c7e7e7"
                    "e7e7f7e607e7e7e7e7f7f7f7f7e7f7f687f7e7f7f7e7e7f00007f7f7f7f7f7f7f7f7f7f7e7f7f007f7f7e007e7f7"
                    "f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7e7f7f7f7e7e7f7f7f7e7f7e7e7e7e7e7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7"
                    "f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7"
                    "e7f7f7f7f7c7c7f7f7f7f7f7f7f7f7c7c7e7f7f7f7f7c7e7f7f7f7f7f7f687c7e7c7c7c7c7c7c7f7f00007f7f7f7"
                    "c7f7f7f7c7c7c7e7e7f7f7e7e7f7f7f7f7f7f7f007f7f7c7c7e7e7e7e7f7f7f7f7f7f7f7e7f7f7e7e7e7f7c7c7f7"
                    "f7f7f7e7e7e7e7e7c7e7c7e7e7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7e7e7f7f7e7e7e7f7e7e7e7"
                    "e7e7e7e7e7f7c7c7c7c7c7c7c7c7c7f7f7f7f7f7f7f7f00007e7e7f7f7f7f7f7f7f7f7e7e7f7e7e7f7e7e7e7e7f7"
                    "f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f687f7f7f7f7f7f7e7e7f7f7"
                    "f7f7e7e7f7f7e7e7c7c7f7f7f7f7c7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7e7e7e7"
                    "c7f7f7f7f7f7f7f7f7f")
        for bad in ("", dispatch + "\n" + dispatch, dispatch.replace("16,17", "17,16"),
                    dispatch.replace("80,81", "188,81"), dispatch.replace("=2 ", "=4 "),
                    dispatch.replace("43807", "43809"), dispatch.replace("21,22", "21,22,23"),
                    dispatch.replace("4,9,10", "4,4,10")):
            with self.assertRaises(ValueError):
                measurements(name, log + "\n" + bad + learned + paired + extended)
        log += "\n" + dispatch + learned + paired + extended
        ranks = "1" * 153 + "5" + "1" * (490-154)
        profiles = [f"topic_outcomes actor=2 profile={i} accepted={n} declined=0 resumed=0 guarded=2 ranks={ranks}"
                    for i, n in enumerate((43807, 35337, 43289, 43601, 55075, 56232))]
        log += "\n" + "\n".join(profiles)
        counts = measurements(name, log)
        self.assertEqual((counts["topic_grid_0_9"] >> 27) & 7, 5)
        self.reject_changes(name, log, (profiles[0], ""), (profiles[4], profiles[5]),
                            ("actor=2 profile=3", "actor=1 profile=3"),
                            ("resumed=0", "resumed=1"), ("declined=0", "declined=2"),
                            ("guarded=2", "guarded=0"), ("accepted=35337", "accepted=35339"),
                            (ranks, ranks[1:]+"1"), (ranks, "1" * 490), (ranks, ranks+"1"),
                            (ranks, "0"+ranks[1:]), (ranks, "3"+ranks[1:]))
        self.assertEqual((counts["distinct_opcodes"], counts["distinct_builtins"],
                          counts["distinct_game_services"]), (64, 11, 2))
        self.assertEqual(counts["visited_opcodes_80"], 1)
        self.assertNotIn("visited_game_services_23", counts)
        self.assertEqual((counts["preparation_lessons"], counts["preparation_answers"],
                          counts["after_lessons_direct"], counts["after_lessons_recovered"]),
                         (18, 82, 35337, 2))
        self.assertEqual((counts["after_lessons_ask_sites"], counts["shared_ask_sites"],
                          counts["combined_ask_sites"], counts["combined_ask_edges"]), (454, 348, 454, 999))
        self.reject_changes(name, log, (learned, ""), (learned, learned + learned),
                            ("18 questions 82", "18 questions 81"), ("last 180", "last 179"),
                            ("first 163", "first 164"), ("taught_sweep actor=2", "taught_sweep actor=1"),
                            ("direct=35337", "direct=35339"), ("0/348/106", "1/347/107"),
                            ("0/775/224", "0/775/225"), ("0/873/309", "0/873/0"),
                            ("0/382/99", "99/382/0"))
        self.assertEqual((counts["subtype_pairs"], counts["subtype_lessons"], counts["subtype_answers"]),
                         (81, 162, 822))
        self.assertEqual((counts["subtype_direct"], counts["subtype_recovered"],
                          counts["subtype_shared_ask_sites"], counts["three_profiles_ask_sites"],
                          counts["three_profiles_ask_edges"]), (43289, 2, 454, 492, 1078))
        self.reject_changes(name, log, (paired, ""), (paired, paired + paired),
                            ("pairs 81", "pairs 80"), ("last 324", "last 323"), ("162 answers 822", "162 answers 821"),
                            ("19 alternatives 614", "19 alternatives 612"), ("homophones 19", "homophones 18"),
                            ("direct=43289", "direct=43291"), ("0/454/38", "1/453/39"),
                            ("0/999/79", "0/999/78"), ("0/1182/171", "0/1182/0"))
        self.assertEqual((counts["traits_positive"], counts["traits_negative"], counts["traits_direct"],
                          counts["four_profiles_ask_sites"], counts["four_profiles_ask_edges"]),
                         (1539, 1539, 43601, 497, 1089))
        self.assertEqual((counts["ratings_lessons"], counts["ratings_answers"], counts["ratings_direct"],
                          counts["five_profiles_ask_sites"], counts["five_profiles_ask_edges"]),
                         (405, 2052, 55075, 499, 1093))
        self.assertEqual((counts["rated_traits_positive"], counts["rated_traits_negative"],
                          counts["rated_traits_direct"], counts["rated_traits_recovered"], counts["replayed_replies"]),
                         (3857, 3838, 56232, 2, 1))
        self.assertEqual((counts["all_profiles_ask_sites"], counts["all_profiles_ask_edges"],
                          counts["direct_questions"], counts["direct_answers"]), (500, 1095, 500, 1095))
        self.assertEqual(counts["question_cells_0"], int.from_bytes(b"\x7f" * 6, "little"))
        self.assertTrue(all(0 <= n < 1 << 48 for k, n in counts.items() if k.startswith("question_cells_")))
        self.reject_changes(name, log, (extended, ""), (extended, extended + extended),
                            ("positive 1539", "positive 1538"), ("negative 3838", "negative 3839"),
                            ("0=4 1=2", "0=2 1=4"), ("405 answers 2052", "405 answers 2053"),
                            ("direct=56232", "direct=56234"), ("0/499/1", "1/498/2"),
                            ("rank 153 resume", "rank 154 resume"), ("answer 2 direct 1", "answer 2 direct 0"),
                            ("sites=500/512 answers", "sites=499/512 answers"), ("direct_answers=1095", "direct_answers=1094"),
                            ("flags=7f", "flags=ff"), ("flags=7f", "flags=3f"), ("flags=7f", "flags=7e"),
                            ("flags=7f", "flags=7"), ("flags=7f", "flags=7f7f"))
        self.assertEqual((counts["direct"], counts["recovered"], counts["ask_sites"],
                          counts["ask_sites_total"]), (43807, 2, 348, 512))
        self.reject_changes(name, log, ("direct=43807", "direct=43809"), ("handlers=2", "handlers=1"),
                            ("first=0", "first=1"), ("suffix_nil=0", "suffix_nil=1"), ("490", "489"),
                            ("timeout=2127", "timeout=2126"), ("submitted=340", "submitted=339"),
                            ("unreached=0", "unreached=1"), ("348/512", "348/348"),
                            ("sampled_out=0", "sampled_out=1"), ("planned=49881", "planned=49880"),
                            ("wide_sites=292", "wide_sites=291"), ("wide_values=24883", "wide_values=0"),
                            ("max_bound=401", "max_bound=16"),
                            ("382/565", "565/565"), ("errors=0", "errors=1"), (log, log + "\nroster_failure"))
        for other in ("game-robo-roster-sweep", "game-unknown-roster-sweep"):
            with self.assertRaises(ValueError):
                measurements(other, log)

    def test_per_rank_results_retain_declines_and_survive_word_boundaries(self):
        from native_verification import TOPIC_STATES, topic_states

        histories = [{}, {}]
        for i, prefix in enumerate(TOPIC_STATES):
            stats = histories[i == 6]
            for field, n in (("paths", 18), ("direct", 16), ("retry", 2), ("recovered", 0)):
                stats[prefix + field] = n
            stats[f"topic_grid_{i}_0"] = sum(1 << (3*bit) for bit in range(15)) + (3 << 45)
            stats[f"topic_grid_{i}_1"] = 2
        grids = topic_states("Robo", 17, *histories)
        self.assertEqual(grids, [[1]*15+[3, 2]]*7)
        for key, value in (("topic_grid_6_1", 10), ("topic_grid_6_1", 0), ("topic_grid_6_2", 1),
                           ("topic_grid_6_0", False), ("roles_retry", 0), ("roles_paths", 19)):
            with self.assertRaises(ValueError):
                topic_states("Robo", 17, histories[0], dict(histories[1], **{key: value}))
        incomplete = dict(histories[0])
        del incomplete["topic_grid_2_1"]
        with self.assertRaises(ValueError):
            topic_states("Robo", 17, incomplete, histories[1])

    def test_followup_identity_includes_empty_passes_and_late_roles(self):
        from test_room_text import question_profiles, report_questions, revisit_profiles
        from record_native_run import revisit_cells

        data = {17: (0, 3), 9: (1, 2), 50: (1, 2)}
        probes = {19: "9,2,1", 6: "17,3,7", 16: "9,2,2"}
        lines = [f"room_questions actor=1 profile={i} {probes.get(i, '')}".rstrip()
                 for i in revisit_profiles(1)]
        text = "\n".join(lines)
        output = question_profiles(1, data, text, revisit=True)
        self.assertEqual(output, [(0, 3, 1, 3), (1, 2, (1 << 13) | (1 << 10), 2), (1, 2, 0, 0)])
        summary = report_questions(1, output, revisit=True)
        # Three bytes per question. A zero flag still carries its label count.
        raw = revisit_cells(1, summary)
        self.assertEqual(raw.hex(), "01008c002488000008")
        for changed in (text.replace("profile=19", "profile=18"), "\n".join(lines[1:]),
                        text.replace("actor=1", "actor=0"), text + "\n" + lines[-1]):
            with self.assertRaises(ValueError):
                question_profiles(1, data, changed, revisit=True)
        for changed in (summary[:-2], summary.replace("actor=1", "actor=0"), summary.replace("01008c", "01000c"),
                        summary.replace("answers=5/7", "answers=5/6"), summary.replace("000008", "000000")):
            with self.assertRaises(ValueError):
                revisit_cells(1, changed)
        with self.assertRaises(ValueError):
            measurements("game-robo-roster-revisit", text + "\n" + summary)

    def test_readme_preserves_outcomes_across_topic_states(self):
        from render_native_status_images import topic_results
        rows = [[1, 2, 1, 4, 4] for _ in range(7)]
        rows[-1][2:4] = [2, 1]
        self.assertEqual(topic_results(rows), "ACBGH")
        for bad in (rows[:-1], [*rows[:6], [1]], [*rows[:6], [1, 1, 8, 1, 1]]):
            with self.assertRaises(ValueError):
                topic_results(bad)

    def test_readme_uses_the_same_question_and_procedure_counts(self):
        from render_native_status_images import dense_panels, procedure_states
        # The four conditions use the full cell, including high callback bits.
        states = procedure_states("".join(f"{n:07x}" for n in (
            1026 | (2 << 12) | (1 << 22), 1026 | (1 << 12) | (1 << 25) | (2 << 26), 1026, 2)))
        self.assertEqual(states, "ABC-")
        for group, size in (("question", 5), ("topic", 5), ("procedure", 4), ("decision", 4)):
            grid = dict(Toro=states*300, Robo="B"*530, Usagi="A"*499, Inu="C"*375, Kaeru="-"*478)
            tags = []
            bottom = dense_panels(tags, 14, 30, 902, 9, grid, dict.fromkeys(states, ("#fff", "cells")), size, group)
            image = ET.fromstring("<svg>"+"".join(tags)+"</svg>")
            seen = set()
            import re
            for path in image.iter("path"):
                self.assertEqual(path.attrib["data-series"], group)
                chunks = re.findall(r"M(\d+) ([0-9.]+)h(\d+)", path.attrib["d"])
                self.assertEqual(len(chunks), int(path.attrib["data-count"]))
                for left, y, length in chunks:
                    self.assertTrue(14 <= int(left) < 916 and 30 <= float(y) < bottom)
                    self.assertEqual(int(length), size-1)
                    self.assertNotIn((left, y), seen)
                    seen.add((left, y))
            self.assertEqual(len(seen), sum(map(len, grid.values())))

    def test_readme_distinguishes_two_way_partial_and_unseen_decisions(self):
        from render_native_status_images import decision_states, dense_panels
        states = decision_states("ABC-", ["13", "02", "0", "00"])
        self.assertEqual(states, "BACBC--")
        with self.assertRaises(ValueError):
            decision_states("A-", ["0", "1"])
        with self.assertRaises(ValueError):
            decision_states("AA", ["0"])
        svg = []
        dense_panels(svg, 14, 30, 902, 9, {"Toro": states}, dict.fromkeys(states, ("#fff", "cells")),
                     4, "decision")
        self.assertIn(">1/7<", "".join(svg))

    def test_readme_switch_squares_keep_each_default_separate(self):
        from render_native_status_images import dense_panels, switch_states
        states = switch_states("ABC-", ["101.11", "00.10", "", "000"])
        self.assertEqual(states, "ABAAACCAB---")
        self.assertEqual(switch_states("ABC-", ["101.11", "00.10", "", "000"], "00111"),
                         "ABAAACDAD--D")
        for flags in ("", "11", "x", "00"):
            with self.assertRaises(ValueError):
                switch_states("A", ["10"], flags)
        with self.assertRaises(ValueError):
            switch_states("A", ["11"], "1")
        for invalid in ("0..0", "10.0", "1", "0"*65, "2", "7"):
            with self.assertRaises(ValueError):
                switch_states("-", [invalid])
        with self.assertRaises(ValueError):
            switch_states("C", ["10"])
        svg = []
        dense_panels(svg, 14, 30, 902, 9, {"Toro": states}, dict.fromkeys(states, ("#fff", "cells")),
                     4, "switch")
        self.assertIn(">5/12<", "".join(svg))

    def test_readme_calls_keep_one_square_per_site(self):
        from render_native_status_images import call_states, dense_panels
        states = call_states("ABC-", ["1369ab", "024", "408", "84"])
        self.assertEqual(states, "AMBABMCBCCCC--")
        for proc, invalid in (("A", "0"), ("-", "9"), ("C", "1"), ("B", "5"),
                              ("A", "7"), ("A", "f")):
            with self.assertRaises(ValueError):
                call_states(proc, [invalid])
        with self.assertRaises(ValueError):
            call_states("AB", ["1"])
        svg = []
        dense_panels(svg, 14, 30, 902, 9, {"Toro": states}, dict.fromkeys(states, ("#fff", "cells")),
                     4, "call")
        self.assertIn(">7/14<", "".join(svg))
        self.assertEqual(sum(int(v) for v in re.findall(r'data-count="(\d+)"', "".join(svg))), 14)

    def test_decision_review_separates_lesson_paths_from_source_notes(self):
        from native_verification import TOPIC_CONDITIONS, rating_fields
        from render_native_coverage import decision_reviews

        def review(actor, owners, decisions, marks, passed=True):
            # Returns refer to procedure indices. Marks follow rank order instead.
            rows = ["000"] * (max(owners)+1)
            for rank, owner in owners.items():
                rows[rank] = f"{owner:03x}"
            sites = [entry for entry in TOPIC_CONDITIONS[actor] if entry[0] in owners]
            ratings = rating_fields(f"game-{actor.lower()}-lesson-categories") if passed else {}
            notes = decision_reviews(dict(review=sites, marks=marks),
                                     dict(returns=rows, decisions=decisions), ratings)
            return {r["pc"]: (r["owner"], r["n"], r["evidence"], r["control"], r["lesson"])
                    for r in notes}

        toro = ("Toro", {914: 2, 938: 1}, ["", "2", "3"])
        self.assertEqual(review(*toro, "3W"), {
            0x254f2: (2, 0, "paired", None, True),
            0x22f87: (1, 0, "separate", "W", True)})
        self.assertEqual(review(*toro, "3W", passed=False), {
            0x22f87: (1, 0, "separate", "W", False)})
        self.assertEqual(review(*toro, "32"), {0x254f2: (2, 0, "paired", None, True)})
        self.assertEqual([(n, pc, reason) for rank, n, pc, reason in TOPIC_CONDITIONS["Robo"] if rank == 2],
                         [(1, 0x57c27, "hour"), (3, 0x57c8f, "hour")])
        self.assertEqual(review("Robo", {2: 1}, ["", "11111"], "11111"), {
            0x57c27: (1, 1, "source", None, False), 0x57c8f: (1, 3, "source", None, False)})
        robo = ("Robo", {186: 1}, ["", "22"])
        source = (1, 1, "source", None, False)
        self.assertEqual(review(*robo, "W2"), {
            0x41a63: (1, 0, "separate", "W", True), 0x41b56: source})
        self.assertEqual(review(*robo, "22", passed=False), {0x41b56: source})
        self.assertEqual(review("Inu", {374: 1}, ["", "2"], "H"), {
            0x22584: (1, 0, "separate", "H", False)})

    def test_inu_backup_notes_follow_only_unseen_calls(self):
        from render_native_coverage import inu_backup_hints
        status = dict(stale=False, verified_targets=True, programs={"Inu": {"digits": 9}},
                      contact_endings={"Inu": ((68, 31, 2, 0), 0)}, topic_conditions={"Inu": {"marks": "H"*8}})
        # One unmounted procedure before the two owners shifts the public ordinals.
        words = [1025]*54 + [1, 1048, 1057]
        calls = [""]*55 + ["4000", "960"]
        run = {"script_coverage": {"Inu": {"procedures": "".join(f"{n:09x}" for n in words), "calls": calls}}}

        def hints():
            return [(owner, n) for owner, n, _ in inu_backup_hints(status, run)]

        self.assertEqual(hints(), [(55, 0), (55, 1), (55, 2), (55, 3), (56, 2)])
        calls[-2:] = ["6100", "961"]
        self.assertEqual(hints(), [(55, 2), (55, 3)])
        calls[-2:] = ["6132", "961"]
        self.assertEqual(hints(), [])
        calls[-2:] = ["0000", "960"]
        self.assertEqual(hints(), [])
        calls[-2] = "4000"
        self.assertEqual(inu_backup_hints(dict(status, stale=True), run), [])
        self.assertEqual(inu_backup_hints(dict(status, topic_conditions={}), run), [])

    def test_badges_count_dispatch_positions_and_distinct_outcomes(self):
        from render_native_coverage import script_totals
        from render_native_status_images import map_badge_svg
        a = dict(total=80, seen=20, conditionals=2, switches=1, arms=3, both=1,
                 jump_only=1, fall_only=0, selected_arms=1)
        b = dict(total=20, seen=18, conditionals=5, switches=1, arms=3, both=2,
                 jump_only=1, fall_only=1, selected_arms=2)
        stats = script_totals({"A": a, "B": b})
        self.assertEqual(stats, dict(script_positions=100, script_hits=38, branch_options=20, branch_hits=12))
        self.assertFalse(script_totals({}))
        self.assertFalse(script_totals({"A": a, "B": {"seen": 17}}))
        progress = dict(stats, implemented=6, exact=1, features=8, passed=2, checks=4, linked=7, commands=9,
                        stale=False, test_passes=17, tests=18)
        badge = map_badge_svg(progress)
        self.assertIn("Scripts 38%", badge)
        self.assertIn("Outcomes 60%", badge)
        self.assertIn("Basic+ 75%", badge)
        self.assertIn("Byte-exact 12.5%", badge)
        self.assertIn("Windows checks 50%", badge)
        stale = map_badge_svg(dict(progress, stale=True))
        self.assertNotIn("Scripts", stale)
        self.assertNotIn("Outcomes", stale)

    def test_flag_path_requires_taken_and_untaken_helper_edges(self):
        from test_room_text import guard_decisions
        from record_native_run import checked_guard
        code = {}
        def add(pc, target=None):
            code[pc] = dict(opcode=18 if target else 1, code_offset=pc, offset=pc+28,
                            end=pc+32, references=[dict(target=target)] if target else [])
            return str(pc*256+code[pc]["opcode"]).encode()
        begin = [add(0x1e58c, 0x138aa), add(0x138aa), add(0x138b6, 0x186a), add(0x186a), add(0x138bc, 0x138d0)]
        write = [add(0x138c0), add(0x138c7, 0x181a), add(0x181a), add(0x1850)]
        repeat = [add(0x138d0, 0x9bfe), add(0x9bfe)]
        after = [add(0x1e597, 0x186a), add(0x186a), add(0x1e59d, 0x1e6bc), add(0x1e6bc), add(0x1e762)]
        ask = add(0x1e5e0)

        def report(n, path):
            return b"guard_path "+str(n).encode()+b" "+b" ".join(path)
        a = report(0, begin+write+after)
        b = report(1, begin+repeat+after)
        guard_decisions(code.values(), [a, b])
        for bad in ([a], [b, a], [a, a], [a, b, b],
                    [report(0, begin+write[:-1]+after), b], [a, report(1, begin+write+after)],
                    [a, report(1, begin+repeat+after+[ask, after[-1]])],
                    [a, report(1, begin+repeat+after[1:])], [a+b" 0", b]):
            with self.assertRaises(ValueError):
                guard_decisions(code.values(), bad)
        receipt = "question_guard actor=0 ordinal=1130 labels=2 entries=2 writes=1 skips=2"
        self.assertEqual(checked_guard(0, receipt)["guard_ordinal"], 1130)
        self.assertEqual(checked_guard(1, ""), {})
        for actor, bad in ((0, ""), (1, receipt), (0, receipt+"\n"+receipt), (0, receipt[:-1]+"1")):
            with self.assertRaises(ValueError):
                checked_guard(actor, bad)

    def test_question_union_counts_both_suites_once_and_preserves_a_gap(self):
        from render_native_coverage import conversation_results, question_union

        def packed(hex_text):
            return int.from_bytes(bytes.fromhex(hex_text), "little")

        # Both tests complete question one. The second and third questions
        # are each in only one test. Question four was never shown.
        first = dict(ask_sites_total=4, ask_edges_total=11, direct_questions=2, direct_answers=6,
                     question_cells_0=packed("41006000"))
        later = dict(direct_questions=2, direct_answers=5, revisit_cells_0=packed("01008c002488"),
                     revisit_cells_1=packed("00000c00000c"))
        self.assertEqual(question_union(first, later),
                         dict(size=4, labels=11, sites=3, answers=8, initial=1, first_six=2, revisit=2, phases="ACB-"))
        guarded = dict(later, guard_ordinal=4, guard_entries=2, guard_writes=1, guard_skips=2,
                       revisit_cells_1=packed("00000c000008"))
        changed = dict(first, ask_edges_total=10)
        checked = question_union(changed, guarded)
        self.assertEqual((checked["phases"], checked["sites"], checked["answers"]), ("ACBG", 3, 8))
        for key, value in (("guard_ordinal", 2), ("guard_ordinal", 5), ("guard_skips", 1), ("guard_writes", 2)):
            with self.assertRaises(ValueError):
                question_union(changed, {**guarded, key: value})
        for key, value in (("direct_answers", 4), ("revisit_cells_0", 1 << 48),
                           ("revisit_cells_1", 0), ("revisit_cells_2", 0)):
            with self.assertRaises(ValueError):
                question_union(first, {**later, key: value})
        for key, value in (("question_cells_0", 1 << 32), ("question_cells_0", 1), ("ask_edges_total", 9)):
            with self.assertRaises(ValueError):
                question_union({**first, key: value}, later)
        tests = {f"game-{actor}-roster-{mode}": {"state": "passed", "observations": counters,
                 "programs": ["room-talk-state-tests.exe"]} for actor in ("toro", "robo", "usagi", "inu", "kaeru")
                 for mode, counters in (("sweep", first), ("revisit", later))}
        status = {"run": {"tests": tests}, "stale": []}
        self.assertEqual(len(conversation_results(status)), 5)
        self.assertIsNone(conversation_results({**status, "stale": ["changed"]}))
        tests["game-ino-roster-sweep"] = tests.pop("game-inu-roster-sweep")
        self.assertIsNone(conversation_results(status))

    def test_questions_join_by_actor_and_location_and_require_direct_return_per_answer(self):
        from test_room_text import question_profiles, report_questions

        questions = {17: (0, 3), 9: (1, 2), 50: (1, 2)}
        receipts = ["9,2,1 17,3,1", "9,2,0 17,3,2", "9,2,1", "9,2,1", "9,2,0", "17,3,4"]
        rows = [f"room_questions actor=1 profile={i} {entry}" for i, entry in enumerate(receipts)]
        log = "\n".join(rows)
        merged = question_profiles(1, questions, log)
        self.assertEqual(merged, [(0, 3, 35, 3), (1, 2, 31, 1), (1, 2, 0, 0)])
        self.assertEqual(report_questions(1, merged), "question_map actor=1 sites=2/3 answers=5/7 "
                         "direct_sites=1 direct_answers=4 flags=631f00")
        for before, after in (("actor=1", "actor=2"), ("profile=0", "profile=2"),
                              ("9,2,1", "10,2,1"), ("9,2,1", "9,2,1 9,2,1"), ("9,2,1", "9,2,4"),
                              ("9,2,1", "9,3,1"), ("9,2,1", "09,2,1"), ("9,2,1", "9,2,1,1"),
                              ("9,2,1", "9,2,-1"), ("9,2,1 17,3,1", "17,3,1 9,2,1"),
                              (rows[4], ""), (rows[0], rows[0] + "\n" + rows[0])):
            with self.subTest(replacement=after), self.assertRaises(ValueError):
                question_profiles(1, questions, log.replace(before, after, 1))

    def test_alternate_answers_bind_both_policies_to_their_own_actor(self):
        name = "game-robo-answers"
        zero = ("Actor 1 zero, entries 512, trials 1808, direct 1772, after retry 36, "
                "refusals 0, answers 2955, non-first 1788")
        seeded = ("Actor 1 seeded, entries 512, trials 1805, direct 1774, after retry 31, "
                  "refusals 0, answers 2950, non-first 1797")
        log = zero + "\n" + seeded
        self.assertEqual(measurements(name, log), {"paths": 3613, "direct": 3546, "retries": 67, "declined": 0,
                                                   "answers": 5905, "non_first": 3585})
        for other in ("game-inu-answers", "game-robo-catalog", "game-robo-invitation-answers"):
            with self.assertRaises(ValueError):
                measurements(other, log)
        self.reject_changes(name, log, ("Actor 1 seeded", "Actor 3 seeded"), ("entries 512", "entries 511"),
                            ("trials 1808, direct 1772", "trials 549, direct 513"),
                            ("after retry 36, refusals 0", "after retry 35, refusals 1"),
                            ("answers 2955", "answers 0"), ("non-first 1797", "non-first 1"),
                            (zero, seeded), (zero, seeded.replace("seeded", "zero")), (seeded, ""),
                            (zero, "Actor 1 zero, entries 512, trials 0, direct 0, after retry 0, "
                                   "refusals 0, answers 0, non-first 0"))

    def test_quizzes_require_each_product_and_all_answers_in_both_runs(self):
        first = "Quiz 1ccab, complete paths 294913"
        second = "Quiz 1c62b, complete paths 6145"
        for policy in ("zero", "seeded"):
            name = f"game-usagi-quiz-{policy}"
            row = (f"Actor 2 {policy}, entries 2, trials 301058, direct 301058, after retry 0, "
                   "refusals 0, answers 5093378, non-first 2569218")
            log = "\n".join((first, second, row))
            self.assertEqual(measurements(name, log), {"paths": 301058, "direct": 301058, "retries": 0,
                                                       "declined": 0, "answers": 5093378, "non_first": 2569218})
            self.reject_changes(name, log, (first, ""), (second, first), ("294913", "294912"),
                                ("Actor 2", "Actor 1"), (policy, "seeded" if policy == "zero" else "zero"),
                                ("trials 301058, direct 301058", "trials 0, direct 0"),
                                ("direct 301058, after retry 0", "direct 301057, after retry 1"),
                                ("answers 5093378", "answers 5093377"), ("2569218", "0"))
            with self.assertRaises(ValueError):
                measurements(f"game-inu-quiz-{policy}", log.replace("Actor 2", "Actor 3"))

    def test_calendar_keeps_toros_original_refusals_and_both_suffix_routes(self):
        name = "game-toro-catalog"
        cases = ("day 2 minute 1439 draws 2 shown 0 labels 1",
                 "day 3 minute 0 draws 1 shown 1 labels 2",
                 "day 3 minute 1439 draws 1 shown 1 labels 2",
                 "day 5 minute 0 draws 1 shown 1 labels 2",
                 "day 12 minute 0 draws 1 shown 1 labels 2")
        prefix = "".join(f"Elapsed rank {rank} {case}\n" for rank in (846, 847) for case in cases)
        log = prefix + ("Stay calendar checks 4864, penultimate callback returns 21\n"
               "Actor 0 zero, entries 141, trials 652, direct 646, after retry 0, "
               "refusals 6, answers 1605, non-first 1053\n"
               "Suffix outputs 3, cancelled 20, retry menus 120, split words 0\n"
               "Actor 0 seeded, entries 141, trials 720, direct 715, after retry 0, "
               "refusals 5, answers 1943, non-first 1332\n"
               "Suffix outputs 4, cancelled 0, retry menus 180, split words 4")
        actual = measurements(name, log)
        self.assertEqual((actual["paths"], actual["direct"], actual["retries"], actual["declined"]),
                         (1372, 1361, 0, 11))
        self.assertEqual((actual["elapsed_messages"], actual["elapsed_retries"]), (8, 2))
        self.reject_changes(name, log, (prefix, ""), (prefix, prefix + prefix),
                            ("rank 847", "rank 846"), (cases[2], cases[1]), ("draws 2", "draws 1"),
                            ("shown 0", "shown 1"), ("labels 2", "labels 1"))
        self.reject_changes(name, log, ("after retry 0, refusals 6", "after retry 6, refusals 0"),
                            ("trials 720, direct 715", "trials 146, direct 141"), ("cancelled 20", "cancelled 0"),
                            ("split words 4", "split words 0"), ("answers 1943", "answers 0"))

    def test_invitation_paths_require_all_eight_draws_and_actor_specific_totals(self):
        actors = ("toro", "robo", "usagi", "inu", "kaeru")
        for actor, (paths, answers, messages, editors) in enumerate((
                (16, 16, 10, 0), (24, 40, 27, 0), (22, 34, 18, 0), (50, 100, 104, 0), (63200, 692104, 62, 24300))):
            name = f"game-{actors[actor]}-invitation-answers"
            log = (f"Actor {actor} invitation paths {paths} errors 0 accepted answers {answers} "
                   f"messages {messages} editors {editors}")
            expected = {"paths": paths, "answers": answers, "messages": messages, "editors": editors}
            if actor == 0:
                with self.assertRaises(ValueError):
                    measurements(name, log)
                rounds = (("empty-pool", 10, 0, "891a4"), ("reply", 10, 164, "88cee"),
                          ("reply-n", 10, 164, "88ca0"), ("wrong-initial", 10, 0, "88f4d"),
                          ("player-n", 10, 0, "89102"), ("wrong-pool", 10, 0, "891a4"),
                          ("decline", 2, 0, "88dac"), ("cancel", 3, 0, "3f59"), ("used", 10, 0, "891a4"))
                games = [f"Local chain {mode} answers {count} editor {int(count>2)} opening {int(count>2)} "
                         f"reply {reply} outcome {site} restored 1 returned 1"
                         for mode, count, reply, site in rounds]
                endings = "Toro endings changed 4 revisits 40 initial 4 answers 120 cancel 4 retry 4 returned 48"
                log = "\n".join([*games, endings, log])
                expected.update(chain_rounds=9, chain_answers=75, chain_editors=8, chain_replies=2,
                                ending_choices=4, ending_revisits=40, ending_resets=4, ending_answers=120,
                                ending_returns=48)
                self.reject_changes(name, log, (endings, ""), ("revisits 40", "revisits 39"),
                                    ("answers 120", "answers 119"), ("initial 4", "initial 3"),
                                    ("returned 48", "returned 47"), ("retry 4", "retry 3"))
                self.reject_changes(name, log, (games[1], games[2]), ("reply 164", "reply 163"),
                                    ("outcome 891a4", "outcome 88cee"), ("restored 1", "restored 0"),
                                    ("editor 0", "editor 1"), ("returned 1", "returned 0"))
            elif actor == 1:
                news = "Robo news returned 248 selected 246 stories 63 phrases 216 previous 124 fallback 2"
                traits = "Trait lessons actor 1 subtypes 1 groups 1 positive 19 negative 0 serial 1"
                comparisons = [
                    "Robo comparison profile 0 filter 18874 row 163 field 13 answers 2 returned 2",
                    "Robo comparison profile 1 filter 18844 row 163 field 13 answers 2 returned 2",
                ]
                shows = [f"Robo show person {g} answers 13/19 title 164 learned 165 returned 2" for g in range(2)]
                puzzles = []
                for i, (row, keys, count) in enumerate(((-1, 8, 1), (-1, 14, 2), (164, 14, 2), (163, 6, 1))):
                    puzzles.extend((
                        f"Trait lessons actor 1 subtypes {count} groups 1 positive {19 * count} negative 0 serial {count}",
                        f"Robo puzzle variant {i} lesson answers {keys} row {row} answers 9 extra 3 returned 9"))
                log = "\n".join([traits, comparisons[0], traits, comparisons[1], *shows, *puzzles, news, log])
                expected.update(puzzle_traits=114, puzzle_lessons=6, puzzle_answers=36, puzzle_returns=36)
                self.reject_changes(name, log, (puzzles[-1], puzzles[-3]), (puzzles[2], traits),
                                    ("14 row -1", "14 row 164"), ("extra 3 returned 9", "extra 2 returned 9"))
                expected.update(show_lessons=6, show_answers=38, show_fallback=2, show_returns=4)
                self.reject_changes(name, log, (shows[1], shows[0]), ("13/19", "13/18"),
                                    ("title 164", "title 163"), ("learned 165", "learned 164"))
                expected.update(comparison_names=2, comparison_traits=38, comparison_answers=4,
                                comparison_returns=4)
                self.reject_changes(name, log, (comparisons[1], comparisons[0]), ("positive 19", "positive 18"),
                                    ("filter 18874", "filter 18844"), ("field 13", "field 1"),
                                    ("answers 2 returned 2", "answers 1 returned 1"))
                expected.update(news_shows=248, news_stories=6, news_selected=246, news_phrases=216,
                                news_previous=124, news_fallback=2)
                self.reject_changes(name, log, ("stories 63", "stories 62"), ("previous 124", "previous 0"),
                                    ("phrases 216", "phrases 214"), ("fallback 2", "fallback 1"),
                                    ("selected 246", "selected 245"), ("returned 248", "returned 247"))
            elif actor == 2:
                rankings = [f"Monthly ranking profile {gender} lessons 40 runs 102 player 60 answers 162 "
                            "places 32767 returned 102" for gender in (0, 1)]
                months = [f"Season month {m} phrases {n} answers {2*n} returned {2*n}"
                          for m, n in enumerate((5, 5, 5, 5, 5, 4, 4, 4, 5, 5, 5, 5), 1)]
                comparisons = [
                    "Usagi comparison profile 0 word -1 answers 8 returned 8",
                    "Usagi comparison profile 1 word -1 answers 8 returned 8",
                    "Comparison lesson profile 0 answers 9 returned 1",
                    "Usagi comparison profile 0 word 163 answers 8 returned 8",
                    "Comparison lesson profile 1 answers 9 returned 1",
                    "Usagi comparison profile 1 word 163 answers 8 returned 8",
                ]
                pairs = [f"Usagi month {m} season {s} lines 2 answers 0 returned 1"
                         for m, s in enumerate((0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 0), 1)]
                visits = [item for pair in zip(months, pairs) for item in pair]
                jobs = ["Usagi jobs profile 0 answers 12 rows 163/164 filter 21187 returned 1",
                        "Usagi jobs profile 1 answers 12 rows 163/164 filter 21169 returned 1"]
                lesson_log = "Usagi editors topics 5 returns 17 answers 82 learned 15 notes 12"
                hall = "Usagi showplace answers 3 row 163 queued 1 phrases 7 introductions 2 returned 14"
                ordered = [f"Stored draw actor 2 topic 472 pick {i} reply {j} arms {i+1} {i+1} rejected 1 returned 1"
                           for i in range(6) for j in (0, 1)]
                ordered += [f"Stored draw actor 2 topic 372 prefix {v} pick {i} reply {j} "
                            f"arms {i+1} {i+1} rejected 2 returned 1"
                            for v in range(5) for i in (0, 1) for j in (0, 1)]
                log = "\n".join([*rankings, *visits, hall, lesson_log, *ordered, *jobs, *comparisons, log])
                expected.update(stored_pairs=2, stored_returns=32, stored_arms=64, stored_refusals=52)
                self.reject_changes(name, log, (ordered[0], ""), (ordered[10], ordered[11]),
                                    (ordered[-2], ordered[-1]), ("prefix 3 pick 1", "prefix 4 pick 1"),
                                    ("arms 6 6", "arms 6 1"), ("rejected 2 returned 1", "rejected 1 returned 1"))
                expected.update(showplace_lesson=1, showplace_phrases=7, showplace_intros=2, showplace_returns=14)
                self.reject_changes(name, log, (hall, ""), ("queued 1 phrases 7", "queued 0 phrases 7"),
                                    ("phrases 7 introductions", "phrases 6 introductions"),
                                    ("introductions 2 returned 14", "introductions 2 returned 13"))
                expected.update(editor_topics=5, editor_returns=17, editor_answers=82, editor_words=15, editor_notes=12)
                self.reject_changes(name, log, (lesson_log, ""), ("topics 5 returns 17", "topics 5 returns 16"),
                                    ("answers 82 learned", "answers 81 learned"), ("learned 15", "learned 14"),
                                    ("notes 12", "notes 11"))
                expected.update(job_profiles=2, job_lessons=4, job_answers=24, job_returns=2)
                self.reject_changes(name, log, (jobs[1], jobs[0]), ("163/164", "163/163"),
                                    ("filter 21187", "filter 21169"), ("answers 12 rows", "answers 11 rows"))
                expected.update(season_lines=24, season_accounts=12)
                self.reject_changes(name, log, (pairs[3], pairs[6]), ("lines 2 answers 0", "lines 2 answers 1"))
                expected.update(comparison_profiles=2, comparison_lessons=2, comparison_lesson_answers=18,
                                comparison_returns=32, comparison_names=8)
                self.reject_changes(name, log, (comparisons[3], comparisons[1]),
                                    ("word 163", "word 164"), ("word -1", "word 163"),
                                    ("answers 9 returned 1", "answers 7 returned 1"))
                expected.update(season_months=12, season_phrases=14, season_answers=114, season_returns=114)
                self.reject_changes(name, log, (months[11], months[0]), (months[3], ""),
                                    ("month 7 phrases 4", "month 7 phrases 5"),
                                    ("answers 8 returned 8", "answers 8 returned 7"))
                expected.update(ranking_profiles=2, ranking_lessons=80, ranking_runs=204, ranking_appearances=120,
                                ranking_answers=324)
                self.reject_changes(name, log, (rankings[0], rankings[1]), ("player 60", "player 59"),
                                    ("places 32767", "places 32766"), ("answers 162", "answers 155"),
                                    ("lessons 40", "lessons 0"), ("returned 102", "returned 96"))
            elif actor == 3:
                ages = []
                for year in (2016, 2006, 1980, 1926):
                    for day in (20, 19, 18):
                        years = 2026-year-int(day > 19)
                        suffix = "1 answers 5 refused 1 returned 3" if years < 10 else "6 answers 25 refused 1 returned 13"
                        ages.append(f"Inu birthday {year}-11-{day} age {years} guesses {suffix}")
                pairs = "Inu paired topics 6 reactions 3 closings 12 entries 414 answers 1710 returned 207"
                profiles = [f"Inu profile {gender} topics 11 lessons 6 queued 4 answers 35 returned 15"
                            for gender in range(2)]
                places = ("Inu places 3 greetings 3 endings 20 numbers 6 answers 8 "
                          "references 162 returned 147")
                station = ("Inu station lessons 3 gap 100 titles 16 program draws 5 "
                           "answers 14 returned 24")
                market = "Inu market anonymous 3 named 3"
                log = "\n".join([*ages, pairs, places, market, station, *profiles, log])
                expected.update(market_named=3, market_anonymous=3)
                self.reject_changes(name, log, (market, ""), ("anonymous 3 named 3", "anonymous 2 named 4"),
                                    (market, market + "\n" + market))
                expected.update(station_draws=100, station_titles=16, station_answers=14,
                                station_returns=24)
                self.reject_changes(name, log, (station, ""), ("gap 100 titles", "gap 99 titles"),
                                    ("titles 16 program", "titles 15 program"))
                expected.update(place_lessons=3, place_endings=20, place_references=162, place_returns=147)
                self.reject_changes(name, log, (places, ""), ("references 162", "references 161"),
                                    ("numbers 6 answers 8", "numbers 5 answers 8"))
                expected.update(profile_topics=11, profile_lessons=12, profile_queued=8,
                                profile_answers=70, profile_returns=30)
                self.reject_changes(name, log, (profiles[1], profiles[0]), (profiles[0], ""),
                                    ("queued 4 answers 35", "queued 3 answers 34"))
                expected.update(paired_topics=6, paired_closings=12, paired_entries=414,
                                paired_answers=1710, paired_returns=207)
                self.reject_changes(name, log, (pairs, ""), ("entries 414", "entries 207"),
                                    ("closings 12", "closings 11"))
                expected.update(age_profiles=12, age_guesses=67, age_answers=280, age_refusals=12, age_returns=146)
                self.reject_changes(name, log, (ages[0], ages[1]), ("age 19", "age 20"), ("age 100", "age 0"),
                                    ("guesses 6", "guesses 5"), ("refused 1 returned 3", "refused 0 returned 2"))
            elif actor == 4:
                games = [
                    "Battle win match 1 answers 12 editors 1 repeated 0 row 163 reused 0 guard 1 returned 1",
                    "Battle win match 2 answers 13 editors 2 repeated 1 row 164 reused 5 guard 2 returned 1",
                    "Battle loss match 1 answers 14 editors 1 repeated 0 row 163 reused 0 guard 0 returned 1",
                    "Battle loss match 2 answers 15 editors 2 repeated 1 row 164 reused 3 guard 0 returned 1",
                ]
                traits = "Trait lessons actor 4 subtypes 2 groups 1 positive 38 negative 0 serial 2"
                gap = "Kaeru gap draws 100 returns 99 retries 1"
                places = ["Kaeru places city 163 country 164 lesson answers 10 classifications 2 comparisons 3",
                          "Kaeru places city 164 country 163 lesson answers 10 classifications 2 comparisons 3"]
                neighbors = [f"Kaeru neighbors city {row} answers 16 learned 6 returned 4" for row in (163, 164)]
                tv = "Kaeru TV lessons 2 titles 6 followups 18 names 48 answers 20 returned 20"
                area = "Kaeru area lessons 2 queued 2 classified 2 revisits 2 new 3 known 4 dishes 3 answers 29 returned 13"
                food = "Kaeru restaurant ratings 2 draws 200 revisits 2 answers 5 returned 5"
                friends = ["Kaeru player 0 friends 2 row 163 names 2 literals 1 answers 14 returned 3",
                           "Kaeru player 1 friends 2 row 164 names 1 literals 2 answers 14 returned 3"]
                sauces = "Kaeru condiments labels 3 rejected 3 defaults 0 returned 3"
                log = "\n".join([*friends, sauces, tv, area, food, traits, gap, places[0],
                                  neighbors[0], traits, gap, places[1], neighbors[1], *games, log])
                expected.update(condiment_labels=3, condiment_rejected=3, condiment_returns=3)
                self.reject_changes(name, log, (sauces, ""), ("defaults 0", "defaults 1"),
                                    ("labels 3 rejected 3", "labels 3 rejected 2"))
                expected.update(friend_names=3, friend_literals=3, friend_answers=28, friend_returns=6)
                self.reject_changes(name, log, (friends[1], friends[0]), ("164 names 1", "163 names 1"),
                                    ("2 literals 1", "1 literals 2"))
                expected.update(restaurant_ratings=2, restaurant_draws=200, restaurant_revisits=2,
                                restaurant_returns=5)
                self.reject_changes(name, log, (food, ""), ("draws 200", "draws 100"),
                                    ("revisits 2 answers 5", "revisits 1 answers 5"))
                expected.update(neighbor_lessons=6, neighbor_answers=32, neighbor_substitutions=12, neighbor_returns=8)
                expected.update(television_lessons=2, television_titles=6, television_replies=18,
                                television_names=48, television_answers=20, television_returns=20)
                self.reject_changes(name, log, (tv, ""), ("names 48", "names 46"), ("titles 6", "titles 5"))
                expected.update(area_lessons=2, area_classifications=2, area_revisits=2, area_new=3,
                                area_known=4, area_dishes=3, area_answers=29, area_returns=13)
                self.reject_changes(name, log, (area, ""), ("new 3 known 4", "new 4 known 3"),
                                    ("dishes 3", "dishes 2"))
                self.reject_changes(name, log, (neighbors[0], neighbors[1]), ("16 learned 6", "16 learned 5"),
                                    ("learned 6 returned 4", "learned 6 returned 3"))
                expected.update(place_words=4, place_traits=76, place_draws=200, place_intervening=198,
                                place_classifications=4, place_comparisons=6)
                self.reject_changes(name, log, (places[1], places[0]), ("positive 38", "positive 37"),
                                    ("returns 99", "returns 100"), ("draws 100", "draws 99"),
                                    ("country 164", "country 163"), ("comparisons 3", "comparisons 2"))
                expected.update(battle_matches=4, battle_answers=54, battle_editors=6, battle_duplicates=2,
                                battle_reuses=8)
                self.reject_changes(name, log, (games[1], games[3]), ("reused 5", "reused 3"),
                                    ("repeated 1", "repeated 0"), ("row 164", "row 163"),
                                    ("guard 2", "guard 1"), ("returned 1", "returned 0"))
            if actor == 0:
                traits = "Trait lessons actor 0 subtypes 1 groups 1 positive 19 negative 0 serial 1"
                actions = [
                    "Toro action profile 0 detail 18 row 163 field 1 answers 8 returned 4",
                    "Toro action profile 1 detail 34 row 163 field 1 answers 8 returned 4",
                ]
                free_time = "Toro free time replies 2 prep 12 answers 32 editor words 4 cancelled 2 returned 6"
                lottery = "Toro lottery greetings 3 draws 100 gap returns 99 retries 1 slot 1 notes 6 answers 31 returned 7"
                log = "\n".join([traits, actions[0], traits, actions[1], free_time, lottery, log])
                expected.update(lottery_returns=7, lottery_greetings=3, lottery_draws=100,
                                lottery_intervening=99, lottery_notes=6, lottery_answers=31)
                self.reject_changes(name, log, (lottery, ""), ("slot 1 notes 6", "slot 0 notes 6"))
                expected.update(free_time_preparation=12, free_time_answers=32, free_time_lessons=4,
                                free_time_cancels=2, free_time_returns=6)
                self.reject_changes(name, log, (free_time, ""), ("cancelled 2", "cancelled 1"),
                                    ("editor words 4", "editor words 2"))
                expected.update(action_words=2, action_traits=38, action_answers=16, action_returns=8)
                self.reject_changes(name, log, (actions[1], actions[0]), ("positive 19", "positive 18"),
                                    ("detail 18", "detail 34"), ("row 163 field 1 ", "row 163 field 2 "),
                                    ("answers 8 returned 4", "answers 4 returned 2"))
            if actor in (0, 1):
                count, visits = 14, 8
                year = [f"Calendar actor {actor} month {m} season {s} answers {count} returned {visits}"
                        for m, s in enumerate((0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 0), 1)]
                log = "\n".join([*year, log])
                expected.update(calendar_months=12, calendar_answers=count*12, calendar_returns=visits*12)
                self.reject_changes(name, log, (year[11], year[0]), ("season 2", "season 3"),
                                    (year[4], year[4].replace("returned", "missing")))
            if actor in (0, 3, 4):
                dates = [f"2026-{m}-{d}" for m in range(1, 13) for d in [9, 10, 20, 21]]
                dates.extend(["2024-2-29", "2026-2-28", "2026-3-1", "2026-12-31"])
                prompts = 2 if actor == 0 else 1
                rows = [f"Calendar date {date} prompts {prompts} answers {2*prompts} returned {2*prompts}"
                        for date in dates]
                if actor == 3:
                    rolls = [0]*18 + [2, 4, 6, 8, 8, 8]
                    clocks = [f"Inu clock {h} minute {(0, 7, 59)[h % 3]} wrapped {n} answers 8 returned 8"
                              for h, n in enumerate(rolls)]
                    log = "\n".join([*clocks, log])
                    expected.update(clock_hours=24, clock_answers=192, clock_returns=192, clock_rollovers=sum(rolls))
                if actor in (3, 4):
                    log = "\n".join([*rows, log])
                    if actor == 3:
                        self.reject_changes(name, log, (clocks[18], clocks[17]), ("wrapped 6", "wrapped 4"),
                                            ("answers 8 returned 8", "answers 8 returned 7"))
                    expected.update(date_profiles=52, date_prompts=52, date_answers=104, date_returns=104)
                    self.reject_changes(name, log, (rows[0], rows[2]), ("2024-2-29", "2024-2-28"),
                                        ("prompts 1 answers 2", "prompts 2 answers 2"))
            if actor == 0:
                clocks = [f"Clock {h} minute {(0, 7, 59)[h % 3]} answers 78 returned 58" for h in range(24)]
                log = "\n".join([*rows, *clocks, log])
                expected.update(date_profiles=52, date_prompts=104, date_answers=208, date_returns=208)
                expected.update(clock_hours=24, clock_answers=1872, clock_returns=1392)
                self.reject_changes(name, log, (clocks[0], clocks[23]), ("minute 59", "minute 58"),
                                    ("answers 78 returned 58", "answers 78 returned 57"))
                self.reject_changes(name, log, ("2024-2-29", "2024-2-28"), (rows[1], rows[2]),
                                    ("prompts 2 answers 4", "prompts 1 answers 4"))
            if actor == 1:
                clocks = [f"Robo clock {h} minute {(0, 7, 59)[h % 3]} answers 196 returned 102"
                          for h in range(24)]
                log = "\n".join([*clocks, log])
                expected.update(clock_hours=24, clock_answers=4704, clock_returns=2448)
                self.reject_changes(name, log, (clocks[23], clocks[0]), ("minute 0", "minute 59"),
                                    ("answers 196 returned 102", "answers 195 returned 102"))
            self.assertEqual(measurements(name, log), expected)
            self.reject_changes(name, log, (f"Actor {actor}", f"Actor {(actor + 1) % 5}"),
                                (f"paths {paths}", "paths 9"), ("errors 0", "errors 1"),
                                (f"answers {answers}", "answers 0"), (f"messages {messages}", "messages 0"),
                                (f"editors {editors}", "editors 1"))

    def test_room_invitations_require_three_distinct_continuations_and_saved_counts(self):
        for actor, species, first, count, answers, topic in ((0, "toro", "88ab7", 6, 1, "8dba"),
                                                            (3, "inu", "659c9", 17, 2, "8da4")):
            name = f"game-{species}-room-invitations"
            lines = [f"Actor {actor} separate lesson film, 3 follow-up questions, activity and memo verified"] if actor else []
            for route in ("ignore", "first", "second"):
                reply = int(route != "ignore")
                offset = 2 if route == "second" else 0
                lines.extend((f"Actor {actor} route {route}", f"Actor {actor} invited after activity 1 at 300"))
                for i in range(reply * count):
                    pc = f"{i:x}" if i else first
                    lines.append(f"Message {pc} at {400 + 20*i + (offset if i else 0)}")
                lines.append(f"scheduled-room-return 0 at {800 + offset}")
                if actor:
                    lines.append("room-control-request 162 at 900")
                lines.extend(("room-control-request 168 at 1100",
                              f"Reply {reply} messages {reply * count} answers {reply * answers} next activity 368"))
                if actor:
                    lines.append(f"Selection 2 site 6beb5 topic {topic} row -1")
                lines.extend((f"Contact 2 topic {topic} last 3f76 messages 2 answers 0 editors 1 completed 1 frame 2000",
                              "After contact 2 activity 3 command 346",
                              "Invitation, lesson cancellation and saved contact count verified"))
            log = "\n".join(lines)
            actual = measurements(name, log)
            self.assertEqual((actual["invitations"], actual["ignored"], actual["answers"], actual["saved_checks"]),
                             (3, 1, 2 * answers, 3))
            self.assertEqual(measurements(name, log.replace("368", "341").replace("168 at 1100", "171 at 1150")), actual)
            duplicate = log.split(f"Actor {actor} route second")[0].split(f"Actor {actor} route first")[1]
            with self.assertRaises(ValueError):
                measurements(name, log.split(f"Actor {actor} route second")[0] + f"Actor {actor} route second" + duplicate)
            self.reject_changes(name, log, (f"Actor {actor} invited", "Actor 4 invited"), ("route first", "route ignore"),
                                ("Message 1 at 420", ""), (f"Message {first}", "Message 0"),
                                ("Reply 0 messages 0", "Reply 1 messages 0"), ("Reply 1 messages", "Reply 0 messages"),
                                ("at 800", "at 350"), ("editors 1", "editors 0"), (f"topic {topic}", "topic aaa"),
                                ("completed 1", "completed 0"), ("activity 3 command", "activity 1 command"),
                                ("saved contact count verified", "missing"))


class MapTests(unittest.TestCase):
    def setUp(self):
        self.features = load_json(ROOT / "docs/native-coverage.json")
        self.plan = load_json(ROOT / "docs/native-acceptance.json")

    def test_xinput_software_evidence_leaves_physical_controller_open(self):
        tile = next(item for group in self.features["groups"] for item in group["items"]
                    if item["id"] == "input-gamepad")
        # The README implementation tile shows only the title. Device counts
        # stay local, and all five possible counts produce the same journal.
        self.assertIn("software", tile["title"].lower())
        self.assertNotIn("detected no physical device", tile["detail"].lower())
        ordered = check_plan(ROOT, self.plan, self.features)
        linked = {p["id"]: p for p in ordered if tile["id"] in p["tiles"]}
        self.assertIn("controller-input", linked["input-policy"]["tests"])
        self.assertIn("gap", linked["xinput-device"])
        tests = dict.fromkeys(plan_tests(self.plan), "passed")
        for result in ("passed", "failed"):
            tests["controller-input"] = result
            states = requirement_states(ordered, tests, True)
            self.assertEqual(states["input-policy"], result)
            self.assertEqual(states["xinput-device"], "blocked")

    def test_home_word_chain_and_two_player_board_have_separate_evidence(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        local = "room-word-chain"
        peer = "meet-shiritory-play"
        self.assertIn("src/gameplay/room_vocabulary.cpp", items[local]["sources"])
        self.assertIn("src/gameplay/room_shiritori_board.cpp", items[peer]["sources"])
        parts = [part for module in self.plan["modules"] for part in module["parts"]]
        for tile, linked in ((local, True), (peer, False)):
            checks = {name for part in parts if tile in part["tiles"] for name in part.get("tests", ())}
            self.assertTrue(checks)
            self.assertEqual("game-toro-invitation-answers" in checks, linked)

    def test_kaeru_home_battle_links_to_the_return_match_check(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        battle = items["room-battle"]
        self.assertIn("src/gameplay/room_vocabulary.cpp", battle["sources"])
        self.assertIn("src/gameplay/room_talk_state.cpp", battle["sources"])
        evidence = [check for group in self.plan["modules"] for part in group["parts"]
                    if battle["id"] in part["tiles"] for check in part.get("tests", ())]
        self.assertIn("game-kaeru-invitation-answers", evidence)

    def test_usagi_monthly_ranking_links_to_the_home_invitation(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        self.assertIn("src/gameplay/room_vocabulary.cpp", items["room-ranking"]["sources"])
        tests = {test for module in self.plan["modules"] for part in module["parts"]
                 if "room-ranking" in part["tiles"] for test in part.get("tests", ())}
        self.assertIn("game-usagi-invitation-answers", tests)

    def test_robo_news_tile_links_card_selection_to_the_script_and_invitation(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        news = items["room-news"]
        self.assertIn("src/gameplay/room_vocabulary.cpp", news["sources"])
        self.assertIn("src/gameplay/room_talk_state.cpp", news["sources"])
        tests = {test for module in self.plan["modules"] for part in module["parts"]
                 if news["id"] in part["tiles"] for test in part.get("tests", ())}
        self.assertIn("game-robo-invitation-answers", tests)

    def test_speech_ending_tile_checks_repeated_visits_with_both_companions(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        ending = items["room-speech-ending"]
        self.assertIn("src/gameplay/room_talk_state.cpp", ending["sources"])
        tests = {test for module in self.plan["modules"] for part in module["parts"]
                 if ending["id"] in part["tiles"] for test in part.get("tests", ())}
        self.assertIn("game-toro-invitation-answers", tests)
        self.assertIn("game-robo-roster-sweep", tests)

    def test_guest_quizzes_cover_each_companion_and_both_owners(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        quiz = items["meet-quizzes"]
        self.assertIn("src/gameplay/room_talk_state.cpp", quiz["sources"])
        self.assertIn("src/gameplay/room_vocabulary.cpp", quiz["sources"])
        tests = {test for module in self.plan["modules"] for part in module["parts"]
                 if quiz["id"] in part["tiles"] for test in part.get("tests", ())}
        for actor in ("toro", "robo", "usagi", "inu", "kaeru"):
            self.assertIn(f"game-{actor}-guest-topics", tests)

    def test_repeated_traits_require_every_companion(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        trait = items["words-trait-repeat"]
        self.assertIn("src/gameplay/room_word_traits.cpp", trait["sources"])
        tests = {test for module in self.plan["modules"] for part in module["parts"]
                 if trait["id"] in part["tiles"] for test in part.get("tests", ())}
        for actor in ("toro", "robo", "usagi", "inu", "kaeru"):
            self.assertIn(f"game-{actor}-lesson-categories", tests)

    def test_neighborhood_requires_the_live_kaeru_question(self):
        items = {item["id"]: item for group in self.features["groups"] for item in group["items"]}
        area = items["room-known-places"]
        self.assertIn("src/gameplay/room_talk_state.cpp", area["sources"])
        self.assertIn("src/gameplay/room_vocabulary.cpp", area["sources"])
        checks = [part for module in self.plan["modules"] for part in module["parts"]
                  if area["id"] in part["tiles"]]
        self.assertTrue(any("game-kaeru-invitation-answers" in check.get("tests", ()) for check in checks))

    def test_rating_and_grammar_probes_do_not_close_the_route_inventory(self):
        ordered = check_plan(ROOT, self.plan, self.features)
        checks = {part["id"]: part for part in ordered}
        self.assertIn("game-toro-lesson-categories", checks["lesson"]["tests"])
        self.assertIn("game-word-connections", checks["kana-nj"]["tests"])
        states = requirement_states(ordered, dict.fromkeys(plan_tests(self.plan), "passed"), True)
        self.assertEqual(states["lesson"], "passed")
        self.assertEqual(states["kana-nj"], "passed")
        for key in ("vm-branches", "model-completeness"):
            self.assertTrue(checks[key].get("gap"))
            self.assertEqual(states[key], "blocked")

    def test_missing_proof_never_preserves_passes(self):
        view = verification(ROOT, self.features, self.plan)
        self.assertTrue(view["stale"])
        self.assertNotIn("passed", view["states"].values())
        self.assertNotIn("passed", view["tests"].values())

    def test_rejects_bad_links(self):
        self.features["groups"][0]["items"][0]["sources"].append("src/unknown.cpp")
        with self.assertRaises(ValueError):
            check_plan(ROOT, self.plan, self.features)

    def test_requirement_links_are_known_unique_and_acyclic(self):
        key = "room-frame-input"
        for invalid in ("lesson", None, [3], [["lesson"]], ["unknown-check"], ["lesson", "lesson"], [key]):
            plan = deepcopy(self.plan)
            part = next(p for p in parts(plan) if p["id"] == key)
            part["requires"] = invalid
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                check_plan(ROOT, plan, self.features)
        checks = {p["id"]: p for p in parts(self.plan)}
        checks["actor-motion"]["requires"] = [key]
        with self.assertRaisesRegex(ValueError, "cycle"):
            check_plan(ROOT, self.plan, self.features)

    def test_each_failed_prerequisite_reaches_its_dependents(self):
        ordered = check_plan(ROOT, self.plan, self.features)
        tests = dict.fromkeys(plan_tests(self.plan), "passed")
        good = requirement_states(ordered, tests, True)
        for item in ordered:
            for key in item.get("requires", []):
                self.assertEqual(good[item["id"]], "passed")
                prior = next(p for p in ordered if p["id"] == key)
                labels = prior["tests"]
                name = next((t for t in labels if t not in item["tests"]), labels[0])
                with self.subTest(child=item["id"], parent=key, test=name):
                    states = requirement_states(ordered, {**tests, name: "failed"}, True)
                    self.assertEqual(states[key], "failed")
                    self.assertEqual(states[item["id"]], "failed")

    def test_transitive_failures_and_unmeasured_requirements(self):
        ordered = check_plan(ROOT, self.plan, self.features)
        tests = dict.fromkeys(plan_tests(self.plan), "passed")
        tests["game-room-timed-actions"] = "failed"
        states = requirement_states(ordered, tests, True)
        for key in ("clock-scheduler", "out-and-back", "destination-matrix"):
            self.assertEqual(states[key], "failed")
        self.assertEqual(states["lesson"], "passed")
        self.assertNotIn("passed", requirement_states(ordered, tests, False).values())
        next(p for p in parts(self.plan) if p["id"] == "lesson")["requires"] = ["windows-device"]
        ordered = check_plan(ROOT, self.plan, self.features)
        tests["game-room-timed-actions"] = "passed"
        states = requirement_states(ordered, tests, True)
        for key in ("windows-device", "lesson", "contact-to-save", "destination-matrix"):
            self.assertEqual(states[key], "blocked")

    def test_rejects_incomplete_criteria(self):
        for bad in ([], ["unknown name"], ["game-room-menus"] * 2):
            plan = deepcopy(self.plan)
            parts(plan)[0]["tests"] = bad
            with self.assertRaises(ValueError):
                check_plan(ROOT, plan, self.features)

    def test_missing_run_has_no_selectable_grids_in_the_html(self):
        import json
        with tempfile.TemporaryDirectory() as folder:
            page, _, _ = build(record=Path(folder) / "missing.json")
        payload = page.split('class="coverage-data">', 1)[1].split("</script>", 1)[0]
        view = json.loads(payload)["verification"]
        self.assertFalse(view["has_room_menus"])
        self.assertIsNone(view["effect_reference"])
        self.assertFalse(view["motion_sounds"])
        for key in ("programs", "topic_conditions", "calendar_decisions", "initial_calendar"):
            self.assertIsNone(view[key], key)

    def test_svg_counts_and_companion_matrix(self):
        _, _, data = build()
        layout = data["verification"]["layout"]
        cells = [t for group in layout["actors"] + layout["other"] for t in group["tests"]]
        self.assertCountEqual(cells, plan_tests(self.plan))
        svg = ET.fromstring(map_svg(data))
        # The last procedure's branch count must never resize later panels
        # or the whole diagram. Check geometry as well as tile counts.
        self.assertEqual(svg.get("width"), "930")
        height = int(svg.get("height"))
        self.assertEqual(svg.get("viewBox"), f"0 0 930 {height}")
        for box in svg.iter("{http://www.w3.org/2000/svg}rect"):
            x, y, w, h = (float(box.get(k, 0)) for k in ("x", "y", "width", "height"))
            if not (0 <= x < x+w <= 930 and 0 <= y < y+h <= height):
                self.fail(f"Rectangle outside the map: {box.attrib}")
        for layer, key in (("implementation", "features"), ("acceptance", "checks"), ("test", "tests")):
            self.assertEqual(len(svg.findall(f".//*[@data-layer='{layer}']")), data["progress"][key])


class ControllerMapTests(unittest.TestCase):
    def setUp(self):
        from native_code_inventory import collect_code
        self.code = collect_code(ROOT)
        self.owners = load_json(ROOT / "docs/native-owners.json")
        self.proof = self.owners["GAME17"]
        self.row = next(item for g in self.code["groups"] for item in g["items"] if item["label"] == "GAME17")
        metrics = {"actors": 5, "service_sites": 743, "service_ids": 66, "unresolved": 0}
        self.runner = {"observations": {"corner_approaches": 2}, "programs": ["cold-room-actor-tests.exe"]}
        runs = {"game-actor-script-index": {"observations": metrics}, "game-room-actor": self.runner}
        self.status = {"tests": dict.fromkeys(runs, "passed"), "stale": [],
                       "run": {"tests": runs}, "verified_targets": True}

    def link(self, proof=None, status=None):
        return link_controllers(ROOT, self.code, status or self.status,
                                {"GAME17": self.proof if proof is None else proof})

    def test_default_slots_need_current_complete_evidence_from_the_linked_test(self):
        from render_native_coverage import default_slots_verified

        name = "game-room-talk-state"
        probes = {f"ksc_default_slot_{op}": 1 for op in (8, 3, 0)}
        row = dict(state="passed", programs=["room-talk-state-tests.exe"], scripts=["test_room_text.py"],
                   observations=dict(probes, unrelated=5))
        status = dict(run={"tests": {name: row}}, stale=[], verified_targets=True, tests={name: "passed"})
        self.assertTrue(default_slots_verified(status))
        for change in (dict(run=None), dict(stale=["new source"]), dict(verified_targets=False),
                       dict(tests={name: "failed"})):
            self.assertFalse(default_slots_verified({**status, **change}))
        for change in (dict(observations={}), dict(observations={"ksc_default_slot_0": 1}),
                       dict(observations=dict(probes, ksc_default_slot_3=2)),
                       dict(observations=dict(probes, ksc_default_slot_5=1)),
                       dict(programs=["different.exe"]), dict(scripts=["test_room_script_index.py"])):
            self.assertFalse(default_slots_verified(dict(status, run={"tests": {name: {**row, **change}}})))

    def test_controller_credit_requires_one_scope_and_a_current_measurement(self):
        links = self.link()
        self.assertEqual((links["commands"], links["controllers"], links["indirect"]), (253, 1, 1))
        self.assertEqual(self.row["state"], "tested")
        self.assertNotIn("lines", self.row["measurement"])
        self.assertEqual(self.row["measurement"]["value"], 2)
        self.assertIn(self.proof["expression"], (ROOT / self.row["owner"]).read_text(
            encoding="utf-8").splitlines()[self.row["owner_line"] - 1])
        for path, replacement in (
                (("stale",), ["different build"]), (("verified_targets",), False),
                (("tests", "game-actor-script-index"), "failed"), (("tests", "game-room-actor"), "failed"),
                (("run", "tests", "game-actor-script-index", "observations", "service_sites"), 742),
                (("run", "tests", "game-actor-script-index", "observations", "unresolved"), 1),
                (("run", "tests", "game-room-actor", "programs"), ["other-tests.exe"]),
                (("run", "tests", "game-room-actor", "observations"), {}),
                (("run", "tests", "game-room-actor", "observations", "corner_approaches"), 1)):
            with self.subTest(path=path):
                status = deepcopy(self.status)
                target = status
                for field in path[:-1]:
                    target = target[field]
                target[path[-1]] = replacement
                self.assertEqual(self.link(status=status)["controllers"], 0)
                self.assertEqual(self.row["state"], "absent")

    def test_static_and_tested_link_count_once(self):
        links = self.link()
        self.row["lines"] = [5]
        paired = self.link()
        self.assertEqual((paired["linked"], paired["indirect"]), (links["linked"], 0))
        self.assertEqual(self.row["lines"], [5])
        self.runner["observations"].clear()
        self.assertEqual(self.link()["linked"], links["linked"])
        self.assertEqual(self.row["state"], "present")

    def test_controller_requires_a_real_compiled_symbol(self):
        for changes in ({"source": "tools/cold_room_actor_tests.cpp"}, {"function": "Missing"},
                        {"test": "game-actor-script-index"}, {"test": "missing"}, {"minimum": 0},
                        {"minimum": True}, {"extra": "result"}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                self.link(self.proof | changes)
        with self.assertRaises(ValueError):
            link_controllers(ROOT, self.code, self.status, {"GAME999": self.proof})

    def test_anchor_rejects_comments_literals_other_functions_and_duplicates(self):
        for code in ("// do_work();\n", "/* do_work(); */", '"do_work();";', "do_work(); do_work();"):
            with self.subTest(code=code), self.assertRaises(ValueError):
                owner_line("void f() {" + code + "}\nvoid other(){do_work();}", "f", "do_work();")
        self.assertEqual(owner_line("void f() { if (x) {\n do_work(); }}", "f", "do_work();"), 2)
        self.assertEqual(owner_line("void f() try {do_work();} catch (...) {}", "f", "do_work();"), 1)

    def test_direct_conversation_marks_require_all_five_measured_runs(self):
        names = ["game-" + actor + "-roster-sweep" for actor in ("toro", "robo", "usagi", "inu", "kaeru")]
        tests = self.status["run"]["tests"]
        for name in names:
            self.status["tests"][name] = "passed"
            tests[name] = {
                "programs": ["room-talk-state-tests.exe"], "state": "passed",
                "observations": {"direct": 3, "distinct_opcodes": 1, "visited_opcodes_139": 1,
                                 "distinct_builtins": 1, "visited_builtins_240": 1,
                                 "distinct_game_services": 1, "visited_game_services_21": 1},
            }
        self.assertEqual(self.link()["conversations"], {"visits": 3, "paths": 15})
        tile = next(item for g in self.code["groups"] for item in g["items"] if item["label"] == "GAME21")
        self.assertEqual(tile["conversations"], names)
        self.assertEqual(tile["state"], "present")
        stats = tests[names[2]]["observations"]
        for key in ("visited_opcodes_139", "distinct_builtins", "direct", "visited_game_services_21"):
            prior = stats.pop(key)
            self.assertIsNone(self.link()["conversations"])
            self.assertNotIn("conversations", tile)
            stats[key] = prior
        stats["visited_opcodes_511"] = 1
        self.assertIsNone(self.link()["conversations"])
        del stats["visited_opcodes_511"]
        tests[names[0]]["programs"] = ["other-tests.exe"]
        self.assertIsNone(self.link()["conversations"])
        tests[names[0]]["programs"] = ["room-talk-state-tests.exe"]
        self.status["stale"] = ["source"]
        self.assertIsNone(self.link()["conversations"])

    def test_controller_call_in_a_condition_is_not_a_definition(self):
        caller = "void open() { if (!fits(peer) || absent()) {reject();} }\n"
        with self.assertRaises(ValueError):
            owner_line(caller, "fits", "reject();")
        source = caller + "bool fits(const Row& msg) const {return msg.active;}"
        self.assertEqual(owner_line(source, "fits", "return msg.active;"), 2)

    def test_source_links_agree_in_svg_and_html(self):
        _, _, data = build()
        doc = ET.fromstring(map_svg(data))
        dispatch = doc.findall(".//*[@data-layer='dispatch']")
        self.assertEqual(len(dispatch), data["progress"]["commands"])
        self.assertEqual(sum(r.get("data-status") == "tested" for r in dispatch), data["progress"]["controllers"])
        self.assertEqual(sum(r.get("data-status") != "absent" for r in dispatch), data["progress"]["linked"])


@unittest.skipUnless(SUMMARY.is_file(), "No local Release summary")
class PublishedRunTests(unittest.TestCase):
    def setUp(self):
        self.plan = load_json(ROOT / "docs/native-acceptance.json")
        self.features = load_json(ROOT / "docs/native-coverage.json")
        self.run = load_json(SUMMARY)
        self.archived = self.run["source"] != source_stamp(ROOT)
        validate_record(self.run, archived=self.archived)

    def view(self, local=None):
        return verification(ROOT, self.features, self.plan, self.run, local)

    def test_published_default_classifications_follow_their_switches(self):
        from native_verification import program_summary
        maps = self.run.get("script_coverage", {})
        if not maps or not all(isinstance(row, dict) and "switches" in row for row in maps.values()):
            self.skipTest("Record predates individual switches")
        tests = self.run["tests"]
        before = program_summary(tests, maps, archived=self.archived)
        index = tests["game-actor-script-index"]["observations"]
        for actor, row in maps.items():
            n = sum(block.count(".")+1 for block in row["switches"] if block)
            flags = row.setdefault("draw_defaults", "0"*n)
            index.setdefault(actor.lower()+"_bounded_draws", flags.count("1"))
        after = program_summary(tests, maps, archived=self.archived)
        for actor, summary in after.items():
            self.assertEqual(summary["bounded_draws"], maps[actor]["draw_defaults"].count("1"))
            self.assertEqual(summary["selected_arms"], before[actor]["selected_arms"])
        maps["Toro"]["draw_defaults"] += "0"
        with self.assertRaises(ValueError):
            program_summary(tests, maps, archived=self.archived)

    def test_incomplete_or_altered_record_is_rejected(self):
        del self.run["tests"]["native-map-targets"]
        with self.assertRaises(ValueError):
            self.view()

    def test_source_or_plan_drift_invalidates_checkmarks(self):
        with patch("native_verification.source_stamp", return_value={"files": 1, "sha256": "0"*64}):
            self.assertNotIn("passed", self.view()["states"].values())
        parts(self.plan)[0]["expect"] += " Condition changed."
        self.assertNotEqual(plan_stamp(self.plan, self.features), self.run["plan_sha256"])
        self.assertNotIn("passed", self.view()["states"].values())

    def test_private_input_drift(self):
        local = {"commands": {name: {k: t[k] for k in ("scripts", "programs")} for name, t in self.run["tests"].items()},
                 "binaries": deepcopy(self.run["binaries"]), "inputs": deepcopy(self.run["inputs"])}
        for name in MEDIA_INPUTS:
            with self.subTest(name=name):
                changed = deepcopy(local)
                changed["inputs"][name]["sha256"] = "0"*64
                self.assertIn("Local inputs differ from the recorded run.", self.view(changed)["stale"])
        local["binaries"]["dokodemo-game.exe"] = "0"*64
        self.assertIn("Local binaries differ from the recorded run.", self.view(local)["stale"])

    def test_failed_target_and_menu_matrix_leave_independent_results_accessible(self):
        from native_verification import FOCUS_ROUTES
        if self.view()["stale"]:
            self.skipTest("Report already needs a fresh run")

        def read_report(path):
            return record if path == SUMMARY else load_json(path)

        for name in ("native-map-targets", "game-room-menu-matrix"):
            with self.subTest(test=name):
                record = deepcopy(self.run)
                record["tests"][name].update(state="failed", observations={})
                del record["record_sha256"]
                record["record_sha256"] = digest(record)
                with patch("render_native_coverage.load_json", side_effect=read_report):
                    page, _, data = build()
                view = data["verification"]
                self.assertFalse(view["stale"])
                self.assertEqual(view["tests"][name], "failed")
                self.assertFalse(view["menu_dispatch"])
                if name == "native-map-targets":
                    self.assertFalse(view["has_room_menus"])
                    self.assertNotIn("passed", view["states"].values())
                    for key in ("programs", "topic_conditions", "calendar_decisions", "initial_calendar"):
                        self.assertIsNone(view[key], key)
                else:
                    passed = {key for key in FOCUS_ROUTES if view["tests"][key] == "passed"}
                    self.assertEqual(view["has_room_menus"], bool(passed))
                    self.assertCountEqual([row["name"] for row in view["selection_focus"]], passed)
                    # Hide the matrix instructions and controls without hiding the focus panel.
                    block = re.search(r'<section id="menus".*?</section>', page, re.S)[0]
                    menu = ET.fromstring(block.replace(" hidden>", ' hidden="hidden">'))
                    self.assertIsNotNone(menu.find("./div[@id='selection-view']"))
                    for part in ("menus-grid", "menus-buttons", "menus-moves"):
                        self.assertIsNotNone(menu.find(f"./div[@id='menus-dispatch'][@hidden]//*[@id='{part}']"))

    def test_failure_follows_test_links(self):
        if self.view()["stale"]:
            self.skipTest("Report already needs a fresh run")
        name = "game-toro-resume-talk"
        self.run["tests"][name]["state"] = "failed"
        del self.run["record_sha256"]
        self.run["record_sha256"] = digest(self.run)
        view = self.view()
        for part in parts(self.plan):
            if name in part.get("tests", []):
                self.assertEqual(view["states"][part["id"]], "failed")
        self.run["tests"]["native-map-targets"]["state"] = "failed"
        del self.run["record_sha256"]
        self.run["record_sha256"] = digest(self.run)
        self.assertNotIn("passed", self.view()["states"].values())


if __name__ == "__main__":
    unittest.main()
