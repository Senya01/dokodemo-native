"""Exercise the native Windows application's windowless verification modes."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory


PROBES = {
    "room": (("--verify-startup", b"title_frame=2"), ("--verify-startup-to-room", b"verified_first_room_activity")),
    "audio": (("--verify-audio", b"pcm_frames=8921024 pcm_sha256="),),
    "power": (("--verify-power-cycle", b"power_cycle=pass frame_before=2 frame_paused=2 frame_after=3 skipped_updates=0 null_audio=1"),),
    "media": (("--verify-startup", b"title_frame=2"),),
}


def check_media(root, launch):
    """The negative cases run on real copies so the original package cannot change."""
    module = root / "assets/iso/PSP_GAME/USRDIR/prx/ifhandle.prx"
    original = module.read_bytes()
    module.unlink()
    missing = launch("--verify-startup")
    if missing.returncode != 5 or b"Missing game module" not in missing.stdout:
        raise RuntimeError("Missing module did not fail before startup")
    module.write_bytes(original[:len(original) // 2])
    damaged = launch("--verify-startup")
    if damaged.returncode != 1 or b"title_frame=" in damaged.stdout:
        raise RuntimeError("Incomplete module did not stop the loader")
    module.write_bytes(original)
    decoder = root / "decoder"
    unavailable = root / "unavailable"
    decoder.rename(unavailable)
    absent = launch("--verify-audio")
    if absent.returncode != 1 or b"pcm_frames=" in absent.stdout:
        raise RuntimeError("Missing decoder did not fail the audio check")
    unavailable.rename(decoder)
    print("Missing module, partial module and missing decoder rejected", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("package", type=Path, help="locally prepared media and decoder")
    parser.add_argument("--probe", choices=PROBES, default="room")
    args = parser.parse_args()
    if os.name != "nt" or os.environ.get("DOKODEMO_TEST_AUDIO") != "null":
        parser.error("Windows and DOKODEMO_TEST_AUDIO=null are required")
    source = args.executable.resolve(strict=True)
    package = args.package.resolve(strict=True)
    binary = source.read_bytes()
    if b"DOKODEMO_NULL_PCM_V1" not in binary:
        parser.error("Missing silent test backend")
    digest = hashlib.sha256(binary).digest()
    probes = PROBES[args.probe]
    options = {mode for mode, _ in probes}
    if args.probe == "media":
        options.add("--verify-audio")
    if any(mode.encode("utf-16le") not in binary for mode in options):
        parser.error("The executable lacks the requested headless mode")
    with TemporaryDirectory(prefix="startup-to-room-", dir=package.parent) as directory:
        root = Path(directory)
        for entry in ("assets", "decoder"):
            shutil.copytree(package / entry, root / entry,
                            copy_function=shutil.copyfile if args.probe == "media" else os.link)
        executable = shutil.copy2(source, root / source.name)
        def launch(mode):
            if mode not in options or hashlib.sha256(executable.read_bytes()).digest() != digest:
                parser.error("Unapproved verification mode or changed test executable")
            run = subprocess.run([executable, mode], cwd=root, creationflags=subprocess.CREATE_NO_WINDOW,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=240)
            sys.stdout.buffer.write(run.stdout)
            sys.stdout.buffer.flush()
            return run

        if args.probe == "media":
            check_media(root, launch)
        for mode, evidence in probes:
            run = launch(mode)
            if run.returncode:
                print(f"{mode} exited with code 0x{run.returncode:08X}")
                return 1
            if b"DOKODEMO_NULL_PCM_V1" not in run.stdout or b"title_frame=2" not in run.stdout:
                print(f"{mode} did not report the null audio path and startup frame")
                return 1
            if evidence not in run.stdout:
                print(f"{mode} did not report a completed {args.probe} check")
                return 1
        if (root / "savedata").exists():
            print("Startup route unexpectedly wrote a slot")
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
