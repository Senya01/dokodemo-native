"""Exercise a new adoption from a locally supplied completed Toro slot."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from test_slot_recovery import FILES, SLOT, require, snapshot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", type=Path, help="freshly built room-readoption-tests or post-profile-tests")
    parser.add_argument("--title-clock", action="store_true", help="Exercise the title clock notice and Continue")
    parser.add_argument("package", type=Path, help="locally prepared Windows game package")
    parser.add_argument("slot", type=Path, help="completed Toro save directory with a learned word")
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    test = args.test.resolve(strict=True)
    package = args.package.resolve(strict=True)
    slot = args.slot.resolve(strict=True)
    if not (slot / "PARAM.SFO").is_file() or not (slot / "DATA.BIN").is_file():
        parser.error("The input must be a protected slot directory")

    if args.title_clock:
        original = snapshot(slot)
        require(original.keys() == set(FILES), "The completed slot needs six files")
        with TemporaryDirectory(prefix="title-clock-", dir=package.parent) as directory:
            install = Path(directory)
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
            shutil.copytree(slot, install / "savedata" / SLOT)
            # A second disposable mount for changes between the two title reads.
            # Only assets are linked. The native test moves a copy it creates.
            volume = install / "menu-volume"
            shutil.copytree(package / "assets", volume / "assets", copy_function=os.link)
            result = subprocess.run([test, install, "--title-clock"], creationflags=subprocess.CREATE_NO_WINDOW,
                                    timeout=480, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            sys.stdout.buffer.write(result.stdout)
            sys.stdout.buffer.flush()
            require(snapshot(slot) == original, "The original completed slot changed")
            if result.returncode == 0:
                require(snapshot(volume / "held" / SLOT) == original and not any((volume / "savedata").iterdir()),
                        "Changed title slot or unexpected new save")
            return result.returncode

    for extra in (("--return-fade", package / "decoder"), ()):
        with TemporaryDirectory(prefix="readoption-", dir=package.parent) as directory:
            install = Path(directory)
            shutil.copytree(package / "assets", install / "assets", copy_function=os.link)
            result = subprocess.run(
                [test, install, slot, *extra],
                creationflags=subprocess.CREATE_NO_WINDOW, timeout=480,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            )
        sys.stdout.buffer.write(result.stdout)
        sys.stdout.buffer.flush()
        if result.returncode:
            print(f"room-readoption-tests exited with 0x{result.returncode:08X}")
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
