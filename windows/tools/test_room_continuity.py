"""Follow one actor through sustained room use, two saves, a new day and a cold boot."""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from room_series import first_series, long_series
from stay_installations import installation, stay_installations
from test_room_contact_save import check
from test_room_return_letters import run_letter
from test_slot_recovery import FILES, SLOT, require, snapshot


def session(test, install, previous, next_day, minutes, actor=None, live=False, extended=False, diary=False):
    source = previous / "savedata" / SLOT
    saved = snapshot(source)
    require(saved.keys() == set(FILES), "Missing a file in the source slot")
    donor = install / "input" / SLOT
    shutil.copytree(source, donor)
    number = 10 if diary else 30 if extended else 1 if next_day else 12
    mode = "--session-next-day" if next_day else "--session-repeat"
    if live:
        require(next_day and not minutes, "Live rollover requires the next-day route")
        mode = "--session-live-day"
    result = subprocess.run([test, install, mode, donor, str(number), "-1", str(minutes)],
                            creationflags=subprocess.CREATE_NO_WINDOW, timeout=4200 if extended else 1800,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    sys.stdout.buffer.write(result.stdout)
    sys.stdout.buffer.flush()
    require(result.returncode == 0, f"{mode} exited 0x{result.returncode:08X}")
    require(snapshot(donor) == snapshot(source) == saved, f"{mode} changed its source slot")
    activity = re.findall(rb"^After contact (\d+) activity \d+ command \d+\r?$", result.stdout, re.M)
    expected = list(range(1, number + 2))
    if extended and actor == 4:
        # Kaeru returns home automatically just before the thirtieth input.
        require(result.stdout.splitlines().count(b"Automatic return 30 before input 30") == 1,
                "Missing trip return between requests")
        expected[-2:] = [31, 32]
    require(list(map(int, activity)) == expected, "Missing activity after contact or cancelled lesson")
    require(b"After save day %d " % (2 if next_day else 1) in result.stdout, "Missing saved day")
    if live:
        require(result.stdout.count(b"Live 23:59 to 00:00 activity ") == 1, "Missing live midnight")
    if not next_day:
        verify = long_series if extended else first_series
        verify(result.stdout.decode("utf-8", errors="replace"), actor)
    require(snapshot(install / "savedata" / SLOT).keys() == set(FILES), "Incomplete destination slot")


def invitations(test, package, temporary, previous, actor):
    """Run three independent continuations of a real first-day System save."""
    source = previous / "savedata" / SLOT
    expected = snapshot(source)
    require(expected.keys() == set(FILES), "Missing initial invitation slot")
    for route, reply, answer in (("ignore", 0, 0), ("first", 1, 0), ("second", 1, 1)):
        with installation(temporary, package, route + "-") as install:
            donor = install / "input" / SLOT
            shutil.copytree(source, donor)
            print(f"Actor {actor} route {route}", flush=True)
            result = subprocess.run([test, install, "--session-invitation", donor, str(reply), str(answer)],
                                    creationflags=subprocess.CREATE_NO_WINDOW, timeout=900,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            sys.stdout.buffer.write(result.stdout)
            sys.stdout.buffer.flush()
            require(result.returncode == 0, f"{route} exited 0x{result.returncode:08X}")
            require(snapshot(donor) == snapshot(source) == expected, f"{route} changed the donor")
            require(snapshot(install / "savedata" / SLOT).keys() == set(FILES), f"{route} incomplete slot")
            require(result.stdout.count(f"Actor {actor} invited after activity ".encode()) == 1 and
                    result.stdout.count(b"Invitation, lesson cancellation and saved contact count verified") == 1,
                    f"Missing return from {route}")


def night(test, package, temporary, previous, actor, wake):
    source = previous / "savedata" / SLOT
    expected = snapshot(source)
    require(expected.keys() == set(FILES), "Missing original first-day save")
    for route in (("talk", "lesson") if wake else ("morning",)):
        with installation(temporary, package, route + "-") as install:
            donor = install / "input" / SLOT
            shutil.copytree(source, donor)
            if wake:
                command = ["--session-wake", donor, route]
                count = int(route == "talk")
                message = (f"Actor {actor} stayed asleep then woke for {route}"
                           f" prompts {count} saved contacts delta {count}")
            else:
                command = ["--session-night", donor]
                message = f"Actor {actor} woke, cancelled a lesson and saved day 2"
            result = subprocess.run([test, install, *command], creationflags=subprocess.CREATE_NO_WINDOW,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=1200)
            sys.stdout.buffer.write(result.stdout)
            sys.stdout.buffer.flush()
            require(result.returncode == 0, f"Night session {route} exited 0x{result.returncode:08X}")
            require(snapshot(donor) == snapshot(source) == expected, "Overnight play changed the donor")
            require(snapshot(install / "savedata" / SLOT).keys() == set(FILES), "Missing night save")
            require(result.stdout.splitlines().count(message.encode()) == 1, f"Missing {route} result")


def midnight_contact(test, package, temp, start, actor):
    """Use one unmodified donor for independent changes of day during an approach."""
    source = start / "savedata" / SLOT
    initial = snapshot(source)
    require(initial.keys() == set(FILES), "Missing initial contact slot")
    for day in (1, 12):
        with installation(temp, package, f"midnight-{day}-") as install:
            donor = install / "input" / SLOT
            shutil.copytree(source, donor)
            result = subprocess.run([test, install, "--midnight-contact", donor, str(day)],
                                    creationflags=subprocess.CREATE_NO_WINDOW, timeout=900,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            sys.stdout.buffer.write(result.stdout)
            sys.stdout.buffer.flush()
            require(result.returncode == 0, f"Contact across midnight failed, actor {actor}, day {day}")
            require(snapshot(donor) == snapshot(source) == initial, "Midnight contact changed the donor")
            published = snapshot(install / "savedata" / SLOT)
            require(published.keys() == set(FILES) and published != initial, "Midnight save missing or unchanged")
            marker = f"Midnight contact actor {actor} day {day}->{day+1} topics ".encode()
            require(result.stdout.count(marker) == 1, "Missing or duplicate midnight return")


def sustained(test, start, fresh, actor):
    """Continue the same six files with a new headless room after three in-game hours."""
    previous = start
    for cold in (False, True):
        source = previous / "savedata" / SLOT
        before = snapshot(source)
        require(before.keys() == set(FILES), "Missing a file in the sustained-play input")
        install = fresh(1, True)
        donor = install / "input" / SLOT
        shutil.copytree(source, donor)
        require(snapshot(donor) == before and not (install / "savedata").exists(),
                "The next room needs a private copy and an empty output slot")
        flag = "--session-sustained-reload" if cold else "--session-sustained"
        print(f"Sustained actor {actor} resume {int(cold)} input 6", flush=True)
        result = subprocess.run([test, install, flag, donor], stdin=subprocess.DEVNULL,
                                stdout=sys.stdout.buffer, stderr=subprocess.STDOUT,
                                creationflags=subprocess.CREATE_NO_WINDOW, timeout=1200 if cold else 8500)
        require(result.returncode == 0, f"{flag} exited 0x{result.returncode:08X}")
        require(snapshot(source) == snapshot(donor) == before, "Sustained play changed its donor")
        written = snapshot(install / "savedata" / SLOT)
        require(written.keys() == set(FILES) and written["DATA.BIN"] != before["DATA.BIN"],
                "Missing or stale output after sustained play")
        print(f"Sustained actor {actor} resume {int(cold)} output 6 unchanged 6", flush=True)
        previous = install


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("actor", type=int, choices=range(5))
    parser.add_argument("--toro", type=Path, help="Toro's separate title and room test executable")
    route = parser.add_mutually_exclusive_group()
    route.add_argument("--midnight-contact", action="store_true", help="Change day after Circle and before the topic")
    route.add_argument("--diary", action="store_true", help="Write a second-day entry and read both pages")
    route.add_argument("--sustained", action="store_true", help="Play 180 contacts, reload and play one more")
    route.add_argument("--long-session", action="store_true", help="Continue for 30 contacts and reload the saved slot")
    route.add_argument("--invitations", action="store_true", help="Check prompted, timed contacts")
    route.add_argument("--letters", action="store_true", help="Check cold and live return letters")
    route.add_argument("--night", action="store_true", help="Check sleep, midnight and a natural wake-up")
    route.add_argument("--wake", action="store_true", help="Decline a wake-up, then talk or cancel a lesson")
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    if (args.actor == 0) != bool(args.toro):
        parser.error("--toro applies exactly to actor 0")
    test, package = (p.resolve(strict=True) for p in (args.test, args.package))
    with TemporaryDirectory(prefix="room-continuity-", dir=package.parent) as temp, \
            stay_installations(Path(temp), package) as fresh:
        start = fresh(1, False)
        if args.toro:
            subprocess.run([args.toro, start, "lesson", "before"], check=True, timeout=600,
                           creationflags=subprocess.CREATE_NO_WINDOW)
        else:
            word = check(test, start, "--contact-save-write", b"saved_contact_word", args.actor)
        if args.sustained:
            return sustained(test, start, fresh, args.actor)
        if args.midnight_contact:
            return midnight_contact(test, package, temp, start, args.actor)
        if args.diary:
            same = fresh(2, False)
            session(test, same, start, True, 10, actor=args.actor, diary=True)
            boot = fresh(2, True)
            source = same / "savedata" / SLOT
            before = snapshot(source)
            donor = boot / "input" / SLOT
            shutil.copytree(source, donor)
            require(snapshot(donor) == before, "The evening load needs the original six files")
            result = subprocess.run([test, boot, "--session-diary-open", donor],
                                    creationflags=subprocess.CREATE_NO_WINDOW, timeout=600,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            sys.stdout.buffer.write(result.stdout)
            sys.stdout.buffer.flush()
            require(result.returncode == 0 and result.stdout.count(b"Evening diary actor %d " % args.actor) == 1,
                    "The second day did not survive the evening reload")
            require(snapshot(source) == snapshot(donor) == before and not (boot / "savedata").exists(),
                    "Diary inspection changed the source or wrote another slot")
            print(f"Diary transfer actor {args.actor} day 2 files 6 unchanged 6")
            return
        if args.night or args.wake:
            return night(test, package, temp, start, args.actor, args.wake)
        if args.letters:
            from test_room_text import original_questions, trace_masks
            traces = []
            for sender in range(5):
                for in_room in (False, True):
                    for choice in (0, 1):
                        require(run_letter(test, package, start / "savedata" / SLOT, args.actor, in_room,
                                           trial=(sender, choice), traces=traces),
                                "The saved letter did not return to activity")
            _, code = original_questions(package / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP", args.actor)
            print(trace_masks(args.actor, code, traces, route=61))
            return
        if args.invitations:
            return invitations(test, package, temp, start, args.actor)
        same = fresh(1, True)
        if args.long_session:
            session(test, same, start, False, 30, args.actor, extended=True)
        else:
            session(test, same, start, False, 12 if args.actor else 0, args.actor)
            # Only the six unmodified first-day files are needed for the independent midnight branch.
            initial = Path(temp) / "initial"
            original = start / "savedata" / SLOT
            retained = initial / "savedata" / SLOT
            shutil.copytree(original, retained)
            require(snapshot(retained) == snapshot(original), "Initial save was not retained intact")
            later = fresh(2, False)
            session(test, later, same, True, 0)
        source = (same if args.long_session else later) / "savedata" / SLOT
        boot = fresh(1 if args.long_session else 2, True)
        before = snapshot(source)
        restored = boot / "savedata" / SLOT
        shutil.copytree(source, restored)
        if args.toro:
            resume = "reload-long" if args.long_session else "reload"
            subprocess.run([args.toro, boot, "lesson", resume], check=True, timeout=600,
                           creationflags=subprocess.CREATE_NO_WINDOW)
        else:
            require(check(test, boot, "--contact-save-read", b"loaded_contact_word", args.actor) == word,
                    "The word did not survive the room session")
        require(snapshot(restored) == snapshot(source) == before, "Cold memo verification changed the slot")
        if args.long_session:
            print(f"Verified actor {args.actor} after 30 contacts, one cancelled lesson and a cold reload")
            return
        print("Verified 12 room contacts, diary timer, next-day contact, System saves and cold lesson")
        # Independent branch from the same first-day save. No reload between
        # the two clock readings or before the two contacts.
        live = fresh(1, True)
        session(test, live, initial, True, 0, live=True)
        print("Verified live midnight, a second-day contact, a cancelled lesson and System save")


if __name__ == "__main__":
    main()
