"""Run the Windows meeting tests on loopback, with private installations and logs."""
import argparse
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
from tempfile import TemporaryDirectory


def private_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as reservation:
        reservation.bind(("127.0.0.1", 0))
        return reservation.getsockname()[1]


def run_group(binary, cases, seconds):
    processes = []
    try:
        for folder, arguments in cases:
            folder.mkdir(parents=True, exist_ok=True)
            log = folder / "test.log"
            with log.open("xb") as stream:
                process = subprocess.Popen(
                    [binary, *map(str, arguments)],
                    creationflags=subprocess.CREATE_NO_WINDOW,
                    stdout=stream,
                    stderr=subprocess.STDOUT,
                )
            processes.append((process, folder))
        exits = []
        for process, folder in processes:
            code = process.wait(timeout=seconds)
            (folder / "exit.txt").write_text(str(code), encoding="ascii")
            print(folder.name, code, flush=True)
            sys.stdout.buffer.write((folder / "test.log").read_bytes())
            sys.stdout.buffer.flush()
            exits.append(code)
        return all(code == 0 for code in exits)
    finally:
        for process, _ in processes:
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=5)


def test_channel(binary, output):
    # Exercise each venue in each of the three room activities through
    # discovery, two-way delivery and disconnect. Only use loopback here.
    pairs = [(f"pair-{mode}-{venue}", ((venue, mode, 1), (venue, mode, 2)))
             for mode in range(3) for venue in range(4)]
    for label, parameters in (
        *pairs,
        ("different-venues", ((1, 0, 0), (2, 0, 0))),
        ("different-modes", ((1, 0, 0), (1, 2, 0))),
    ):
        port = private_port()
        if not run_group(binary, ((output / label / str(index), (port, *spec))
                                  for index, spec in enumerate(parameters)), 12):
            return False
    return True


def prepare_room_install(install, package, source, donor):
    shutil.copytree(source, donor)
    shutil.copytree(package / "assets", install / "assets", copy_function=os.link)


def test_room_exchange(binary, output, package, source, operation, paired_cancel=False):
    port = private_port()
    cancel_port = private_port()
    while cancel_port == port:
        cancel_port = private_port()
    cases = []
    sides = (1, 2) if paired_cancel else (1, 2, 0)
    gate = output / "ready"
    if paired_cancel:
        gate.mkdir(parents=True)
    for side in sides:
        install = output / str(side)
        donor = output / "inputs" / str(side) / source.name
        prepare_room_install(install, package, source, donor)
        request = (install, operation, donor, port if side else cancel_port, side)
        cases.append((install, request + (gate,) if paired_cancel else request))
    if not run_group(binary, cases, 350):
        return False
    if operation == "--card-exchange-slot":
        return check_saved_cards(binary, output)
    if operation == "--gift-exchange-slot":
        return check_saved_gifts(binary, output, sides)
    return True


def test_shiritori_invalid_words(binary, output, package, source):
    cases = []
    for move in ("wrong-link", "repeat", "terminal-n"):
        install = output / move
        donor = output / "inputs" / move / source.name
        prepare_room_install(install, package, source, donor)
        cases.append((install, (install, "--shiritori-slot", donor, private_port(), 1, move)))
    return run_group(binary, cases, 350)


def slot_files(install):
    slot = install / "savedata" / "UCJS10002000"
    contents = {file.name: file.read_bytes() for file in slot.iterdir()}
    if contents.keys() != {"DATA.BIN", "PARAM.SFO", "ICON0.PNG", "ICON1.PMF", "PIC1.PNG", "SND0.AT3"}:
        raise ValueError("Meeting did not produce a six-file slot")
    return contents


def check_saved_cards(binary, output):
    original = [slot_files(output / str(side)) for side in (1, 2)]
    cases = [(output / "cold" / str(side), (output / str(side), "--cold-meeting-card", side))
             for side in (1, 2)]
    if not run_group(binary, cases, 120):
        return False
    if (not verify_reciprocal_cards(folder for folder, _ in cases) or
            original != [slot_files(output / str(side)) for side in (1, 2)]):
        raise ValueError("Cold cards differ from the other player's own card or the slot changed")
    print("Both cold processes opened their peer's card and preserved all six files")
    return True


def verify_reciprocal_cards(folders):
    records = [
        re.findall(rb"^cold_card own=\w+ peer=\w+ sent=([0-9a-f]{64}) received=([0-9a-f]{64})\r?$",
                   (folder / "test.log").read_bytes(), re.MULTILINE)
        for folder in folders
    ]
    return all(len(record) == 1 for record in records) and records[0][0] == records[1][0][::-1]


def inventory_receipt(folder, checkpoint):
    log = (folder / "test.log").read_bytes()
    records = re.findall(rb"^" + checkpoint + rb" inventory=([0-9a-f]{64})\r?$", log, re.MULTILINE)
    if len(records) != 1:
        raise ValueError("Missing inventory receipt")
    return records[0]


def check_saved_gifts(binary, output, sides):
    installs = [output / str(side) for side in sides]
    original = [slot_files(install) for install in installs]
    cases = [(output / "cold" / install.name, (install, "--cold-meeting-gift")) for install in installs]
    if not run_group(binary, cases, 120):
        return False
    for install, (cold, _) in zip(installs, cases):
        if inventory_receipt(install, b"saved_gift") != inventory_receipt(cold, b"cold_gift"):
            raise ValueError("The cold gift inventory differs from System Save")
    if original != [slot_files(install) for install in installs]:
        raise ValueError("A cold gift session changed its slot")
    print(f"Cold gift bags matched all 170 inventory rows and six files for {len(sides)} slots")
    return True


def test_remove_card(binary, output, package, source):
    installs = [output / "players" / str(side) for side in (1, 2)]
    donors = [output / "inputs" / install.name / source.name for install in installs]
    for install, donor in zip(installs, donors):
        prepare_room_install(install, package, source, donor)
    port = private_port()
    cases = [(output / "first" / p.name, (p, "--card-exchange-slot", donor, port, p.name))
             for p, donor in zip(installs, donors)]
    if not run_group(binary, cases, 350):
        return False

    def identities():
        return [(p / "savedata" / "dokodemo-card-id.bin").read_bytes() for p in installs]

    ids = identities()
    if (ids[0] == ids[1] or any(len(identity) != 8 for identity in ids)):
        raise ValueError("Missing or repeated local card ID")
    for option in ("forget", "cold-forget"):
        current = [slot_files(p) for p in installs]
        pairs = [(output / option / p.name, (p, "--" + option + "-friend", p.name)) for p in installs]
        if not run_group(binary, pairs, 160):
            return False
        if option.startswith("cold") and current != [slot_files(p) for p in installs]:
            raise ValueError("Cold notebook modified an existing slot")
        if identities() != ids:
            raise ValueError("Forgetting a friend changed the installation identity")

    # The first side has a new relationship and the second has a second
    # visit. The received phone values change without replacing either ID.
    port = private_port()
    pairs = [(output / "again" / p.name, (p, "--new-after-forget" if i == 0 else "--repeat-cards",
                                          donors[i], port, p.name)) for i, p in enumerate(installs)]
    if not run_group(binary, pairs, 350):
        return False
    current = [slot_files(p) for p in installs]
    cold = [(output / "again-cold" / p.name,
             (p, "--cold-after-forget" if i == 0 else "--cold-repeat-cards", p.name))
            for i, p in enumerate(installs)]
    if not run_group(binary, cold, 160):
        return False
    if (not verify_reciprocal_cards(folder for folder, _ in cold) or identities() != ids or
            current != [slot_files(p) for p in installs]):
        raise ValueError("A restarted notebook lost the second visit")
    print("Returned after deletion reciprocal 2 ids 2 slots 2 first 1 repeat 1")
    return True


def card_identities(installs):
    values = [(install / "savedata" / "dokodemo-card-id.bin").read_bytes() for install in installs]
    if (values[0] == values[1] or
            any(len(value) != 8 or value[:4] != b"DID\x01" or value[4] > 15 for value in values)):
        raise ValueError("Invalid or colliding test installation IDs")
    return values


def test_card_mail(binary, output, package, source):
    installs = [output / "players" / str(side) for side in (1, 2)]
    donors = [output / "inputs" / install.name / source.name for install in installs]
    for install, donor in zip(installs, donors):
        prepare_room_install(install, package, source, donor)

    def receipt(folder, expected):
        lines = (folder / "test.log").read_bytes().splitlines()
        if lines.count(expected.encode("ascii")) != 1:
            raise ValueError(f"{folder.name} missing unique receipt for {expected}")

    ids = previous = None
    phases = (("first", "--card-exchange-slot"), ("prepare", "--prepare-mail"),
              ("answer", "--mail-answer"), ("report", "--mail-report"))
    for stage, (phase, operation) in enumerate(phases):
        port = private_port() if stage != 1 else None
        cases = [(output / phase / p.name,
                  (p, operation, p.name) if stage == 1 else (p, operation, donor, port, p.name))
                 for p, donor in zip(installs, donors)]
        if not run_group(binary, cases, 350):
            return False
        for side, (folder, _) in enumerate(cases, 1):
            if stage == 1:
                receipt(folder, f"Mail prepared side {side} row 601 menu {4 + side} choices {9 + side} "
                                f"editors {side} fields 140")
            else:
                receipt(folder, "Received and acknowledged friend row 601")
                if stage == 2:
                    receipt(folder, f"Mail answered side {side} row 601 prompts 3 lines 2 fields 140")
                if stage == 3:
                    receipt(folder, f"Mail reported side {side} row 601 prompts {side} lines {1 + side} fields 140")
        if ids is None:
            ids = card_identities(installs)
        current = [slot_files(p) for p in installs]
        if previous and any(a["DATA.BIN"] == b["DATA.BIN"] for a, b in zip(previous, current)):
            raise ValueError(f"Missing new mail save after {phase}")
        cold = [(output / (phase + "-cold") / p.name,
                 (p, "--cold-mail", p.name, stage) if stage else (p, "--cold-meeting-card", p.name))
                for p in installs]
        if not run_group(binary, cold, 160):
            return False
        if stage:
            for side, (folder, _) in enumerate(cold, 1):
                receipt(folder, f"Cold mail side {side} stage {stage} pending {int(stage < 3)} fields 140")
        if (not verify_reciprocal_cards(folder for folder, _ in cold) or card_identities(installs) != ids or
                current != [slot_files(p) for p in installs]):
            raise ValueError(f"Mail restart after {phase} changed the slots, identities or card transfers")
        previous = current
    print("Peer mail visits 3 peers 2 editors 3 prepared 2 answered 2 reported 2 pending 0 cold loads 8")
    return True


def test_repeat_cards(binary, output, package, source):
    installs = [output / "players" / str(side) for side in (1, 2)]
    donors = [output / "inputs" / install.name / source.name for install in installs]
    for install, donor in zip(installs, donors):
        prepare_room_install(install, package, source, donor)

    before = None
    for phase, option, cold in (("first", "--card-exchange-slot", "--cold-meeting-card"),
                                ("repeat", "--repeat-cards", "--cold-repeat-cards")):
        port = private_port()
        cases = [(output / phase / install.name, (install, option, donor, port, install.name))
                 for install, donor in zip(installs, donors)]
        if not run_group(binary, cases, 350):
            return False
        if before is None:
            before = card_identities(installs)
        snapshots = [slot_files(install) for install in installs]
        cases = [(output / (phase + "-cold") / install.name, (install, cold, install.name))
                 for install in installs]
        if not run_group(binary, cases, 120):
            return False
        if (not verify_reciprocal_cards(folder for folder, _ in cases) or
                snapshots != [slot_files(install) for install in installs] or card_identities(installs) != before):
            raise ValueError("Peer, disclosure, identity or slot mismatch on restart")
        print(f"Reciprocal {phase} identical ids 2 cold peers 2 slots 2")

    # Use isolated copies. A damaged ID must not be replaced and must not
    # reach the channel. The cancel case starts with no identity at all.
    cases = []
    failures = (("bad-tag", b"?" + before[0][1:]), ("high-bit", before[0][:4] + b"\x10" + before[0][5:]),
                ("short", before[0][:-1]), ("trailing", before[0] + b"\0"), ("cancel", None))
    for label, identity in failures:
        install = output / "refused" / label
        donor = output / "inputs" / label / source.name
        prepare_room_install(install, package, source, donor)
        if identity is not None:
            shutil.copytree(installs[0] / "savedata" / "UCJS10002000", install / "savedata" / "UCJS10002000")
            (install / "savedata" / "dokodemo-card-id.bin").write_bytes(identity)
        arg = "--cancel-card-id" if identity is None else "--invalid-card-id"
        cases.append((install, (install, arg, donor, private_port(), 1)))
    if not run_group(binary, cases, 250):
        return False
    for (install, _), (label, identity) in zip(cases, failures):
        path = install / "savedata" / "dokodemo-card-id.bin"
        if identity is None:
            if path.exists():
                raise ValueError("Cancellation allocated an identity")
        elif path.read_bytes() != identity or slot_files(install) != snapshots[0]:
            raise ValueError("A refused visit modified its local identity or saved game")
        print(f"Refused {label} identity preserved")
    return True


def test_linked_visits(binary, output, package, source):
    installs = [output / "players" / str(side) for side in (1, 2)]
    donors = [output / "inputs" / install.name / source.name for install in installs]
    for install, donor in zip(installs, donors):
        prepare_room_install(install, package, source, donor)

    phases = (("cards", "cards"), ("cancel", "gifts"), ("gifts", "gifts"), ("shiritori", "shiritori"))
    for phase, mode in phases:
        port = private_port()
        gate = output / "prepared"
        if phase == "cancel":
            gate.mkdir()
        cases = []
        for install, donor in zip(installs, donors):
            request = (install, "--linked-meeting", donor, port, install.name, mode)
            arguments = request + (gate,) if phase == "cancel" else request
            cases.append((output / phase / install.name, arguments))
        print(f"Linked visit: {phase}", flush=True)
        if not run_group(binary, cases, 350):
            return False

    original = [slot_files(install) for install in installs]
    cases = [(output / "cold" / install.name, (install, "--cold-meeting-links", install.name))
             for install in installs]
    if not run_group(binary, cases, 180):
        return False
    if not verify_reciprocal_cards(folder for folder, _ in cases):
        raise ValueError("Linked visits changed the reciprocal cards")
    for folder, _ in cases:
        expected = inventory_receipt(output / "gifts" / folder.name, b"saved_gift")
        if (inventory_receipt(output / "shiritori" / folder.name, b"linked_inventory") != expected or
                inventory_receipt(folder, b"cold_gift") != expected):
            raise ValueError("The bag changed between exchange, shiritori and cold load")
    if original != [slot_files(install) for install in installs]:
        raise ValueError("A cold linked visit modified its saved slot")
    print("Linked visit finished all four stages and both cold loads on the same two slots")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("channel", "cards", "gifts", "shiritori", "linked", "repeat", "removal", "mail"))
    parser.add_argument("binary", type=Path)
    parser.add_argument("output", type=Path, nargs="?", help="keep the logs in a fresh directory")
    parser.add_argument("--package", type=Path)
    parser.add_argument("--source", type=Path)
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Tests need Windows and DOKODEMO_TEST_AUDIO=null before launch")
    if args.mode != "channel" and (not args.package or not args.source):
        parser.error("Room tests need a built game package and a private Toro slot")
    binary = args.binary.resolve(strict=True)
    package = args.package.resolve(strict=True) if args.package else None

    def run(output):
        if args.mode == "channel":
            return int(not test_channel(binary, output))
        source = args.source.resolve(strict=True)
        if args.mode == "mail":
            return int(not test_card_mail(binary, output, package, source))
        if args.mode == "removal":
            return int(not test_remove_card(binary, output, package, source))
        if args.mode == "repeat":
            return int(not test_repeat_cards(binary, output, package, source))
        if args.mode == "linked":
            return int(not test_linked_visits(binary, output, package, source))
        operation = {"cards": "--card-exchange-slot", "gifts": "--gift-exchange-slot",
                     "shiritori": "--shiritori-slot"}[args.mode]
        if not test_room_exchange(binary, output, package, source, operation):
            return 1
        if args.mode == "cards":
            print("Local story review", flush=True)
            if not test_room_exchange(binary, output / "stories", package, source, "--story-cards"):
                return 1
        if args.mode == "gifts" and not test_room_exchange(
                binary, output / "cancel-pair", package, source, operation, paired_cancel=True):
            return 1
        if args.mode == "shiritori" and not test_shiritori_invalid_words(
                binary, output / "invalid-words", package, source):
            return 1
        return 0

    if args.output:
        output = args.output.resolve()
        output.mkdir(parents=True)
        return run(output)
    with TemporaryDirectory(prefix="room-meeting-", dir=package.parent if package else None) as directory:
        return run(Path(directory))


if __name__ == "__main__":
    raise SystemExit(main())
