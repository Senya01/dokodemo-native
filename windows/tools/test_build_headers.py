"""Run with python -B tools/test_build_headers.py. No ISO or decoder required."""
from contextlib import redirect_stderr
from importlib import import_module
from io import StringIO
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

from audio_prepare import music_timing
from package_room_music import clip_fields

headers = import_module("generate-user-headers")


class TimingTests(unittest.TestCase):
    def setUp(self):
        self.wave = dict(sample_count=100, loop_start=1, loop_end=100)
        self.chunks = {"fmt ": struct.pack("<HHIII", 0x270, 2, 44100, 0, 0),
                       "fact": struct.pack("<II", 100, 4), "smpl": bytearray(60)}
        for index, value in ((28, 1), (44, 5), (48, 103)):
            struct.pack_into("<I", self.chunks["smpl"], index, value)

    def test_disc_format_and_icon_format_are_distinct(self):
        self.assertEqual(clip_fields("theme", self.chunks)["frames"], 100)
        with self.assertRaises(ValueError):
            clip_fields("SND0", self.chunks)
        self.chunks["fmt "] = struct.pack("<HHIII", 0xfffe, 2, 44100, 0, 0)
        self.assertEqual(clip_fields("SND0", self.chunks)["channels"], 2)
        with self.assertRaises(ValueError):
            clip_fields("theme", self.chunks)

    def test_loop_uses_encoder_delay_and_inclusive_riff_end(self):
        self.assertEqual(music_timing(self.wave, self.chunks, "song"), (100, 4))
        for index in (28, 44, 48):
            sample = bytearray(self.chunks["smpl"])
            sample[index] += 1
            with self.subTest(index=index), self.assertRaises(ValueError):
                music_timing(self.wave, dict(self.chunks, smpl=sample), "song")

    def test_missing_loop_only_permitted_for_single_play(self):
        del self.chunks["smpl"]
        with self.assertRaises(ValueError):
            music_timing(self.wave, self.chunks, "song")
        single = dict(self.wave, loop_start=-1, loop_end=-1)
        self.assertEqual(music_timing(single, self.chunks, "ending"), (100, 4))

    def test_missing_or_inconsistent_sample_count(self):
        for fact in (b"", struct.pack("<I", 100), struct.pack("<II", 101, 4)):
            with self.subTest(fact=fact), self.assertRaises(ValueError):
                music_timing(self.wave, dict(self.chunks, fact=fact), "song")


class HeaderTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        for mod in (headers, import_module("extract_game")):
            override = patch.object(mod, "ROOT", self.root)
            override.start()
            self.addCleanup(override.stop)

    def test_arguments_keep_explicit_inputs_separate(self):
        for args in (["--from-iso"], ["--boot", "boot"],
                     ["--from-iso", "--boot", "boot", "--output-dir", "dst"],
                     ["--from-iso", "--output-dir", "dst", "--audio-manifest", "manifest"]):
            with self.subTest(args=args), patch.object(sys, "argv", ["tool"] + args):
                with self.assertRaises(SystemExit) as exc, redirect_stderr(StringIO()):
                    headers.main()
                self.assertEqual(exc.exception.code, 2)
        self.assertEqual(list(self.root.iterdir()), [])

    def test_bad_image_does_not_create_headers(self):
        (self.root / "example.iso").write_bytes(b"short")
        (self.root / "source-iso.json").write_text(json.dumps({
            "relative_path": "example.iso", "size_bytes": 6, "sha256": headers.ISO_SHA
        }), encoding="utf-8")
        with self.assertRaises(ValueError):
            headers.generate_from_iso("new")
        self.assertFalse((self.root / "new").exists())
        self.assertEqual((self.root / "example.iso").read_bytes(), b"short")

    def test_existing_or_external_destination_refused_before_disc_access(self):
        kept = self.root / "kept"
        kept.mkdir()
        (kept / "first").write_text("untouched", encoding="utf-8")
        for dest in ("kept", "../elsewhere", ".git/data", str(self.root / "abs")):
            with self.subTest(dest=dest), self.assertRaises(ValueError):
                headers.generate_from_iso(dest)
        self.assertEqual((kept / "first").read_text(encoding="utf-8"), "untouched")
        self.assertEqual(list(self.root.iterdir()), [kept])

    def test_staged_pair_removed_on_recheck_failure(self):
        def changed():
            raise ValueError("input changed")
        with self.assertRaisesRegex(ValueError, "input changed"):
            headers.publish_bundle("tables", "a", "b", changed)
        self.assertEqual(list(self.root.iterdir()), [])

    def test_destination_created_during_validation_is_preserved(self):
        dst = self.root / "tables"
        def occupied():
            dst.mkdir()
            (dst / "keep").write_text("original", encoding="utf-8")
        with self.assertRaises(ValueError):
            headers.publish_bundle("tables", "a", "b", occupied)
        self.assertEqual(list(self.root.iterdir()), [dst])
        self.assertEqual(list(dst.iterdir()), [dst / "keep"])
        self.assertEqual((dst / "keep").read_text(encoding="utf-8"), "original")

    def test_published_pair_is_complete(self):
        target = headers.publish_bundle("tables", "a", "b", lambda: None)
        self.assertEqual(target, self.root / "tables")
        self.assertEqual((target / "audio_catalog.h").read_bytes(), b"b")
        self.assertEqual((target / "recovered/ksc_dispatch_addresses.h").read_bytes(), b"a")
        self.assertEqual(list(self.root.iterdir()), [target])


if __name__ == "__main__":
    unittest.main()
