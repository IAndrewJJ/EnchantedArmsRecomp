"""Synthetic texture tests and optional local two-disc installation checks."""
import os
from pathlib import Path
import struct
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from golem_models import texture
from golem_preview import IDS, cpm_records, recruit, cafeteria_reload
from ps3_tables import entries, rows, strings, u32


class TextureTest(unittest.TestCase):
    def test_block_order_and_endianness(self):
        for kind, size in ((0, 8), (5, 16)):
            t = bytearray(128)
            t[:4] = b"TPF\0"
            struct.pack_into(">I", t, 8, 1)
            struct.pack_into(">IIBBBxHH", t, 16, 128, size*1024, kind, 0, 1, 128, 128)
            for i in range(1024):
                t.extend(struct.pack("<H", i)*(size//2))
            body = bytearray()
            descriptor = texture(t, body)
            self.assertEqual(len(body), size*1024)
            self.assertEqual(u32(descriptor, 24), 127 | (127 << 13))
            self.assertEqual(sorted(struct.unpack_from(">H", body, i)[0]
                                    for i in range(0, len(body), size)), list(range(1024)))
            self.assertEqual(body[16:18], b"\x00\x20")
            with self.assertRaises(ValueError):
                texture(t[:-1], bytearray())


@unittest.skipUnless(os.getenv("GOLEM_TEST_ROOT"), "requires local test installation")
class InstallationTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(os.environ["GOLEM_TEST_ROOT"])
        self.game = self.root/".local/game"
        self.original = Path(os.environ["GOLEM_BASE_ROOT"])/".local/game"
        self.assertFalse(self.game.samefile(self.original))

    def test_roster(self):
        name = "param/newgameparam.bin"
        before = (self.original/name).read_bytes()
        after = (self.game/name).read_bytes()
        self.assertEqual(before[6:10], after[6:10])
        old, new = rows(before, 16), rows(after, 16)
        self.assertTrue(old.items() <= new.items())
        self.assertEqual([u32(v, 4) for k, v in new.items() if k not in old],
                         [i+9 for i in IDS])
        init = entries((self.game/"param/initparam.bnd").read_bytes())
        self.assertEqual(init["newgameparam.bin"][2], after)
        faces = (self.game/"menu/facemap.dat").read_bytes()
        self.assertEqual(init["facemap.dat"][2], faces)
        self.assertEqual([u32(faces, 4+i*16) for i in range(149, u32(faces, 0))], list(IDS))
        self.assertEqual(strings(init["namelist.txt"][2], 8)[7200][0].decode("utf-16be").strip("\0"),
                         "Chimera")
        event = "event/lua/m00_00_00.out"
        mode = (self.root/".local/golem-test.txt").read_text()
        original = (self.original/event).read_bytes()
        expected = (original if mode=="Campaign" else cafeteria_reload(original) if mode=="Cafeteria reload" else
                    recruit(original, IDS[:1] if mode=="Chimera" else IDS))
        self.assertEqual((self.game/event).read_bytes(), expected)

    def test_effects(self):
        from golem_effects import unpack, MODEL, INDEX, DATA, TEX
        for header, body, count in ((MODEL, MODEL, 4), (INDEX, DATA, 278)):
            def items(root):
                return list(unpack((root/header).read_bytes(), (root/body).read_bytes()).items())
            old, new = items(self.original), items(self.game)
            self.assertEqual(len(new), len(old)+count)
            self.assertTrue(new[:len(old)] == old)
        old, new = ((root/TEX).read_bytes() for root in (self.original, self.game))
        self.assertEqual(u32(new,12), u32(old,12)+7)
        self.assertTrue(new[12+u32(new,4):].startswith(old[12+u32(old,4):]))
        def records(data):
            for i in range(u32(data,12)):
                start, length, at = struct.unpack_from(">III",data,20+16*i)
                yield data[12+at:data.index(0,12+at)],data[12+start:12+start+length]
        self.assertEqual(list(records(old)), list(records(new))[:u32(old,12)])

    def test_battle_and_models(self):
        battle = entries((self.game/"battle/battleinitparam.bnd").read_bytes())
        def table(name, width):
            data = (self.game/"battle"/name).read_bytes()
            self.assertEqual(data, battle[name][2])
            return rows(data, width)
        units = table("unitparam.bin", 208)
        stats = table("unitbattleparam.bin", 48)
        skills = table("skillparam3.bin", 80)
        scales = {u32(v, 0) for v in cpm_records((self.game/"chr/chrprmcnv.cpm").read_bytes())}
        count = 0
        for key in IDS:
            self.assertIn(key, scales)
            self.assertIn(key+9, stats)
            unit = units[key+9]
            self.assertEqual(u32(unit, 4), key)
            self.assertTrue(all(not s or s in skills for s in struct.unpack_from(">9I", unit, 64)))
            data = (self.game/f"chr/c{key}comp.bnd").read_bytes()
            raw = zlib.decompress(data[2048:])
            self.assertEqual(len(raw), u32(data, 52))
            items = entries(raw)
            self.assertEqual(list(items), [f"c{key}.{ext}" for ext in ("xpr","mdl","smd","m2a","cma","anc")])
            xpr = items[f"c{key}.xpr"][2]
            self.assertEqual(xpr[:4], b"XPR2")
            self.assertEqual(len(xpr), 12+u32(xpr, 4)+u32(xpr, 8))
            count += u32(xpr, 12)
        self.assertEqual(count, 215)


if __name__ == "__main__":
    unittest.main()
