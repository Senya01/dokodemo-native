"""Check cold and in-session letter events using locally supplied protected slots."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from test_slot_recovery import FILES, SLOT, require, snapshot


ACTORS = ("toro", "robo", "usagi", "inu", "kaeru")


def run_letter(test, media, source, index, live, report=None, *, trial=None, traces=None):
    """Run one controlled sender/recipient event against a private copy of a slot."""
    require(os.name == "nt" and os.environ.get("DOKODEMO_TEST_AUDIO") == "null",
            "A silent Windows launch is required for letter tests")
    require((trial is None) == (traces is None), "A measured letter needs an explicit owner and choice")
    name = ACTORS[index]
    mode = "live" if live else "cold"
    operation = "--return-letter-live" if live else "--return-letter-slot"
    answer = (index + int(live)) % 2
    extra = []
    if trial is not None:
        sender, answer = trial
        require(0 <= sender < len(ACTORS) and answer in (0, 1) and not report,
                "Invalid return-letter case")
        extra = [str(sender)]
    expected = snapshot(source)
    require(expected.keys() == set(FILES), "The letter source slot is incomplete")
    with TemporaryDirectory(prefix=f"letter-{name}-", dir=media.parent) as directory:
        install = Path(directory)
        shutil.copytree(media / "assets", install / "assets", copy_function=os.link)
        donor = install / "input" / SLOT
        shutil.copytree(source, donor)
        result = subprocess.run([test, install, operation, donor, str(answer), *extra], timeout=900,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        lines = result.stdout.splitlines(keepends=True)
        raw = [line.rstrip(b"\r\n") for line in lines if line.startswith(b"room_trace ")]
        output = b"".join(line for line in lines if not line.startswith(b"room_trace "))
        if report:
            (report / f"{name}-{mode}.log").write_bytes(output)
        else:
            sys.stdout.buffer.write(output)
            sys.stdout.buffer.flush()
        if trial is not None:
            prefix = f"Letter route reader {index} sender {sender} mode {mode} choice {answer+1} ".encode()
            require(len(raw) == 1 and raw[0].startswith(f"room_trace {index} 61 ".encode()) and
                    output.count(prefix) == 1, "Missing letter script or wrong reader, sender or choice")
            traces.extend(raw)
        else:
            require(not raw, "Unexpected return-letter trace")
        require(snapshot(donor) == snapshot(source) == expected, "Letter test changed its input")
        prefix = f"Letter actor {index} {mode} choice {answer+1} descriptor ".encode()
        passed = (result.returncode == 0 and result.stdout.count(prefix) == 1 and
                  b" saved and cold-resumed without replay" in result.stdout and
                  snapshot(install / "savedata" / SLOT).keys() == set(FILES))
    print(f"{name} {mode} {'PASS' if passed else 'FAIL'}", flush=True)
    return passed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path, help="freshly built post-profile-tests")
    parser.add_argument("media", type=Path, help="package with locally generated assets")
    parser.add_argument("slots", type=Path, nargs=5, metavar="SLOT",
                        help="protected save directories in Toro, Robo, Usagi, Inu, Kaeru order")
    parser.add_argument("--report", type=Path, required=True, help="new directory for the logs")
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    if os.environ.get("DOKODEMO_TEST_AUDIO") != "null" or args.jobs < 1:
        parser.error("Set DOKODEMO_TEST_AUDIO=null and use a positive job count.")
    test = args.test.resolve(strict=True)
    media = args.media.resolve(strict=True)
    slots = [path.resolve(strict=True) for path in args.slots]
    if not (media / "assets/game/post-profile/room-return-letters.bin").is_file():
        parser.error("Regenerate the package media before testing return letters.")
    args.report.mkdir()

    def run(case):
        index, live = case
        return run_letter(test, media, slots[index], index, live, args.report)

    cases = [(i, live) for live in (False, True) for i in range(len(ACTORS))]
    with ThreadPoolExecutor(max_workers=args.jobs) as workers:
        results = list(workers.map(run, cases))
    print(f"{sum(results)}/{len(results)} return-letter routes passed", flush=True)
    return 0 if all(results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
