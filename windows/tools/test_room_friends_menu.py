"""Exercise local friends actions in an actor's script and in a resumed room."""

import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from stay_installations import installation
from test_room_reading_slots import copy_slot, run
from test_room_text import check, original_questions, trace_masks
from test_slot_recovery import FILES, SLOT, require, snapshot


def questions(room, package, root, previous, actor):
    # The first three stages form the measured save chain. The last stage
    # uses its own copy for the duplicate-name check.
    modes = ("question", "question-keep", "question-cleared", "question-duplicate")
    with ExitStack() as session:
        parent = None
        for stage, mode in enumerate(modes):
            lease = session.enter_context(ExitStack())
            current = lease.enter_context(installation(root, package, mode + "-"))
            source, slot, before = copy_slot(previous, current/"input"/SLOT)
            result = run(room, current, "--session-"+mode, slot)
            if mode == "question-duplicate":
                line = f"Visitor fixture actor {actor} unchanged cards 100"
            else:
                line = (f"Question slot actor {actor} stage {stage} prepared {int(stage == 0)} "
                        "fields 140 unchanged cards 100")
            require(result.splitlines().count(line.encode()) == 1, f"Missing result for {mode}")
            require(before == snapshot(slot) == snapshot(source), f"{mode} changed its input slot")
            require(snapshot(current/"savedata"/SLOT).keys() == set(FILES), f"Missing save after {mode}")
            if parent is not None:
                parent.close()
            previous, parent = current, lease
            if mode == "question-cleared":
                print(f"Verified actor {actor} birthday question across three saves and two restarts", flush=True)


def visitors(room, package, root, previous, actor, lessons=False):
    traces = []

    def report():
        _, code = original_questions(package/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP", actor)
        print(trace_masks(actor, code, traces, route=45 if lessons else 44), flush=True)

    with ExitStack() as runs:
        pending = {}

        def launch(label, parent, mode, *args, keep_parent=False, leaf=False):
            # A fork still needs its parent's original files. Every other
            # parent can be retired after checking both copies and the output.
            lease = runs.enter_context(ExitStack())
            target = lease.enter_context(installation(root, package, label + "-"))
            source, slot, before = copy_slot(parent, target/"input"/SLOT)
            # Exclude setup, duplicate-name probes and read-only notebook visits.
            measured = mode not in ("question", "visitor-return") and not mode.startswith("visitor-memo-")
            log = run(room, target, "--session-"+mode, slot, *args,
                      visitor_traces=traces if measured else None).splitlines()
            require(before == snapshot(slot) == snapshot(source), f"{label} changed its input slot")
            require(snapshot(target/"savedata"/SLOT).keys() == set(FILES), f"Incomplete save after {label}")
            if parent != previous and not keep_parent:
                pending.pop(parent).close()
            if leaf:
                lease.close()
                return None, log
            pending[target] = lease
            return target, log

        visit_paths(launch, previous, actor, lessons)
        require(not pending, "Unconsumed visitor installation")
    report()


def visit_paths(launch, previous, actor, lessons):

    if lessons:
        recap, visit = launch("visitor-report", previous, "first-visitor", "report")
        require(sum(line.startswith(f"Visitor handoff actor {actor} row 601 ".encode())
                    for line in visit) == 1, "Missing handoff from the guest to the player")
        _, cold = launch("read-report", recap, "visitor-memo-report", leaf=True)
        require(sum(line.startswith(f"Visitor readback actor {actor} row 601 ".encode())
                    for line in cold) == 1, "Missing the restored guest word after the handoff")
        print(f"Verified actor {actor} returning player via six files", flush=True)
        learned, lines = launch("new-word", previous, "first-visitor", "lesson")
        require(sum(line.startswith(f"First visitor actor {actor} reply lesson choices 12 ".encode())
                    for line in lines) == 1, "Missing first lesson")
        # Each choice starts from exactly the same six files. Reopen the
        # result once more to read both entries in the notebook.
        for option, name in enumerate(("keep", "replace"), 1):
            saved, branch = launch("word-"+name, learned, "visitor-lesson-"+name, keep_parent=option == 1)
            require(sum(line.startswith(f"Visitor lesson actor {actor} row 601 choice {option} ".encode())
                        for line in branch) == 1, "Missing the second guest word")
            reader, memo = launch("read-"+name, saved, "visitor-memo-"+name, leaf=option == 2)
            require(sum(line.startswith(f"Visitor memo actor {actor} row 601 saying {(163 if actor else 162)+option} ".encode())
                        for line in memo) == 1, "Missing a restored visitor memo")
            print(f"Verified actor {actor} guest lesson {name} via six files", flush=True)
            if option == 1:
                follow = reader
                for visit in (3, 4):
                    follow, lines = launch(f"teacher-{visit}", follow, "visitor-topic")
                    require(sum(line.startswith(f"Visitor follow-up save actor {actor} visit {visit} ".encode())
                                for line in lines) == 1, "Missing a later visit from the same guest")
                checked, final = launch("check-teacher", follow, "visitor-memo-again")
                require(sum(line.startswith(f"Visitor memo actor {actor} row 601 ".encode()) and
                            b" visits 4 ASC " in line for line in final) == 1, "Missing both words after four visits")
                print(f"Verified actor {actor} guest lesson after four visits via six files", flush=True)
                _, lesson = launch("recognize-teacher", checked, "visitor-retell", leaf=True)
                require(sum(line.startswith(f"Visitor repeat actor {actor} row ".encode()) for line in lesson) == 1,
                        "Guest teacher was not recognized after restarting")
        return

    ready, lines = launch("prepared", previous, "question")
    require(lines.count(f"Question slot actor {actor} stage 0 prepared 1 fields 140 unchanged cards 100".encode()) == 1,
            "Missing birthday request")
    # Fork the same pending question. Each answer runs in a separate process,
    # and only its six saved files reach the corresponding name retry.
    for reply in ("already", "date", "private"):
        first, lines = launch(reply, ready, "first-visitor", reply, keep_parent=reply != "private")
        prefix = f"First visitor actor {actor} reply {reply} ".encode()
        require(sum(line.startswith(prefix) for line in lines) == 1, "Missing visitor reply")
        _, lines = launch("retry-"+reply, first, "visitor-return", reply, keep_parent=reply == "date", leaf=True)
        require(lines.count(f"Restored guest actor {actor} unchanged cards 100".encode()) == 1,
                "Missing restored visitor")
        print(f"Verified actor {actor} visitor reply {reply} across two six-file saves", flush=True)
        if reply == "date":
            _, cancel = launch("list-cancel", first, "visitor-cancel", keep_parent=True, leaf=True)
            require(sum(line.startswith(f"Visitor list actor {actor} ".encode()) for line in cancel) == 1,
                    "Missing list cancellation")
            print(f"Verified actor {actor} cancelled a visit from the date save", flush=True)
            _, visit = launch("list-select", first, "visitor-select", leaf=True)
            require(sum(line.startswith(f"Second visit actor {actor} ".encode()) for line in visit) == 1,
                    "Missing repeat guest")
            print(f"Verified actor {actor} met the same guest twice from the date save", flush=True)

    saved, automatic = launch("no-request", previous, "visitor-auto")
    require(sum(line.startswith(f"Guest question actor {actor} ".encode()) for line in automatic) == 1,
            "Missing guest question without a request")
    print(f"Verified actor {actor} asked a guest without a pending question", flush=True)
    saved, contact = launch("visitor-contact", saved, "visitor-contact")
    require(sum(line.startswith(f"Guest report actor {actor} ".encode()) for line in contact) == 1,
            "Missing saved guest reply")
    print(f"Verified actor {actor} discussed a visitor and returned to the room", flush=True)
    exchange = saved
    second = None
    for visit in (2, 3, 4):
        saved, repeat = launch(f"repeat-{visit}", saved, "visitor-again", keep_parent=visit <= 3)
        if visit == 2:
            second = saved
        marker = f"Follow-up visit actor {actor} row 601 count {visit} ".encode()
        require(sum(line.startswith(marker) for line in repeat) == 1, "Missing a returning guest")
    _, frequent = launch("frequent", saved, "visitor-late", leaf=True)
    require(sum(line.startswith(f"Frequent guest actor {actor} ".encode()) for line in frequent) == 1,
            "Missing a new question after the fourth visit")
    print(f"Verified actor {actor} saved an answer after four visits", flush=True)
    # The local exchange branches from the same first-visit report.
    entered, composed = launch("visitor-template", exchange, "visitor-template")
    answered, confirmed = launch("visitor-reply", entered, "visitor-reply")
    _, delivered = launch("visitor-delivery", answered, "visitor-template", leaf=True)
    for record, marker in ((composed, f"Guest template actor {actor} row 601 visit 2 "),
                           (confirmed, f"Guest reply actor {actor} row 601 visit 2 "),
                           (delivered, f"Guest template actor {actor} row 601 visit 3 ")):
        require(sum(line.startswith(marker.encode()) for line in record) == 1, "Missing guest exchange")
    print(f"Verified actor {actor} delivered the answer across three saves", flush=True)

    # Branch from the second visit without changing any of the earlier slots.
    # Each answer gets its own copy of this exact composed comparison.
    comparison, _ = launch("visitor-comparison", second, "visitor-comparison")
    for choice in (1, 2):
        response, _ = launch(f"visitor-answer-{choice}", comparison, "visitor-choose", str(choice),
                             keep_parent=choice == 1)
        _, shown = launch(f"visitor-handed-{choice}", response, "visitor-comparison", leaf=True)
        require(sum(line.startswith(f"Guest comparison actor {actor} row 601 visit 4 ".encode())
                    and f" selected {choice} ".encode() in line for line in shown) == 1,
                "The next visit lost the selected alternative")
    print(f"Verified actor {actor} delivered both comparison answers independently", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("room", type=Path)
    parser.add_argument("talk", type=Path, nargs="?", help="component runner for the combined checks")
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    parser.add_argument("--toro", type=Path)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--questions", action="store_true", help="Prepare, keep, withdraw and check a question")
    action.add_argument("--lessons", action="store_true", help="Teach words as a new and returning guest")
    action.add_argument("--visitors", action="store_true", help="Register a guest and try the same name after a restart")
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    if (args.actor == 0) != bool(args.toro):
        parser.error("--toro applies exactly to actor 0")
    room, package = args.room.resolve(strict=True), args.package.resolve(strict=True)
    if not args.visitors and not args.lessons:
        if args.talk is None:
            parser.error("The combined check requires the component runner")
        check(package, args.talk.resolve(strict=True), False, meetings=args.actor, questions=args.questions)
    with TemporaryDirectory(prefix="friends-menu-", dir=package.parent) as directory:
        root = Path(directory)
        first, second = root/"first", root/"second"
        for game in ((first,) if args.questions or args.visitors or args.lessons else (first, second)):
            shutil.copytree(package/"assets", game/"assets", copy_function=os.link)
        if args.toro:
            run(args.toro.resolve(strict=True), first, "lesson", "before")
        else:
            run(room, first, "--contact-save-write", args.actor)
        if args.questions:
            return questions(room, package, root, first, args.actor)
        if args.visitors or args.lessons:
            return visitors(room, package, root, first, args.actor, args.lessons)
        source, slot, before = copy_slot(first, root/"input"/SLOT)
        run(room, second, "--session-meetings", slot)
        require(before == snapshot(slot) == snapshot(source), "Friends test changed its input save")
        require(snapshot(second/"savedata"/SLOT).keys() == set(FILES), "Missing post-meeting save")
        print(f"Verified actor {args.actor} friends menus with six saved files", flush=True)


if __name__ == "__main__":
    main()
