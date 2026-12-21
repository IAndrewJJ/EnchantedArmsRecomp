"""Synthetic fixtures only. The full disc check is opt-in and read-only."""
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ps3_content as content
from ps3_clips import extract_audio, checksum
from ps3_tables import merge_rows, rows, merge_strings, strings


def parameters(items):
    header = bytearray(48)
    count = len(items)
    struct.pack_into(">IH4xH", header, 0, 48+count*4, 48+count*8, count)
    for i, key in enumerate(items):
        header.extend(struct.pack(">II", key, 48+count*8+i*4))
    return header + b"".join(items.values())


def names(items):
    index = bytearray(struct.pack(">I12x", len(items)))
    text = bytearray()
    for key, value in items.items():
        index.extend(struct.pack(">II", key, 16+len(items)*8+len(text)))
        text.extend((value + "\0").encode("utf-16be"))
    return index + text


class ImportTests(unittest.TestCase):
    def test_view_requires_original_file_identity(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp)/"original"
            source.write_bytes(b"test")
            view = Path(tmp)/"view"
            view.mkdir()
            mapping = {"file": ("file", source)}
            with self.assertRaises(ValueError):
                content.verify_view(view, mapping)
            copy = view/"file"
            copy.write_bytes(source.read_bytes())
            with self.assertRaises(ValueError):
                content.verify_view(view, mapping)
            copy.unlink()
            os.link(source, copy)
            content.verify_view(view, mapping)

    def test_reject_directory_redirect(self):
        with tempfile.TemporaryDirectory() as tmp:
            view = Path(tmp)/"view"
            view.mkdir()
            try:
                (view/"loop").symlink_to(view, target_is_directory=True)
            except OSError:
                self.skipTest("symlink unavailable")
            with self.assertRaises(ValueError):
                list(content.game_files(view))

    def test_merge_only_new_rows(self):
        base = parameters({2:b"base", 1:b"last"})
        donor = parameters({2:b"diff", 8:b"omit", 5:b"plus", 1:b"edit"})
        out = merge_rows(base, donor, 4, {5})
        self.assertEqual(list(rows(out, 4).items()), [(2,b"base"), (5,b"plus"), (1,b"last")])
        with self.assertRaises(ValueError):
            merge_rows(base, donor, 4, {2})
        with self.assertRaises(ValueError):
            rows(out[:-1], 4)

    def test_text_relocation(self):
        a = names({1:"one", 0:"", 9:"end"})
        b = names({1:"replace", 0:"", 7:"seven", 9:"other"})
        self.assertEqual(merge_strings(a, b, 8, {7}), names({1:"one", 0:"", 7:"seven", 9:"end"}))
        struct.pack_into(">I", a, 20, 0)
        with self.assertRaises(ValueError):
            strings(a, 8)

    def test_reject_wrong_discs_and_scripts(self):
        with tempfile.TemporaryFile() as f:
            f.write(bytes(2048*19))
            f.flush()
            with self.assertRaises(ValueError):
                content.joliet(f)
        with self.assertRaises(ValueError):
            content.splice("m01_01_00", bytes(38000), bytes(38000))
        with self.assertRaises(ValueError):
            extract_audio(b"PAMF0041" + bytes(4096-8))

    def test_isolation_and_changed_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            base = root / ".local/game"
            base.mkdir(parents=True)
            token = "a"*32
            pack = root / ".local/ps3-content" / token
            clips = pack/"clips"
            clips.mkdir(parents=True)
            (base/"default.xex").write_bytes(b"fake")
            (base/"story").write_bytes(b"original")
            (clips/"story").write_bytes(b"extra")
            (pack/"offline").mkdir()
            (pack/"offline/golem").write_bytes(b"private")
            digest = checksum(clips/"story")
            (pack/"report.json").write_text(json.dumps({"version":1, "files":{"story":digest}}))
            with patch.multiple(content, SCENES={}, PAYLOAD={"story":digest}, MOVIES={},
                                XEX_SHA256=checksum(base/"default.xex")):
                with self.assertRaises(ValueError):
                    content.prepare(root, "../bad")
                # A failed background check must never create the playable view.
                (clips/"story").write_bytes(b"wrong")
                with self.assertRaisesRegex(ValueError, "Scene pack changed"):
                    content.prepare(root, token)
                self.assertFalse((pack/"view-original").exists())
                (clips/"story").write_bytes(b"extra")
                folder = Path(content.prepare(root, token)["game_root"])
                self.assertEqual(content.prepare(root, token)["game_root"], str(folder))
                self.assertEqual((folder/"story").read_bytes(), b"extra")
                self.assertEqual((base/"story").read_bytes(), b"original")
                self.assertFalse((folder/"offline").exists())
                (folder/"unexpected").write_bytes(b"unknown")
                with self.assertRaises(ValueError):
                    content.prepare(root, token)
                (folder/"unexpected").unlink()
                (clips/"story").write_bytes(b"wrong")
                with self.assertRaises(ValueError):
                    content.prepare(root, token)

    @unittest.skipUnless(os.getenv("EA_PS3_PREVIEW"), "local disc integration only")
    def test_real_pair(self):
        root = Path(os.environ["EA_PS3_PREVIEW"]).resolve()
        settings = json.loads((root/".local/launcher.json").read_text(encoding="utf-8-sig"))
        with Path(settings["Ps3Iso"]).open("rb") as stream:
            files = content.joliet(stream)
            for key in content.SCENES:
                name = "event/lua/" + key + ".out"
                pos, length = files[name]
                stream.seek(pos)
                merged = content.splice(key, (root/".local/game"/name).read_bytes(), stream.read(length))
                view = root/".local/ps3-content"/settings["ScenePack"]/"view-original"
                self.assertEqual((view/name).read_bytes(), merged)
        self.assertEqual(content.prepare(root, settings["ScenePack"])["game_root"], str(view))


if __name__ == "__main__":
    unittest.main()
