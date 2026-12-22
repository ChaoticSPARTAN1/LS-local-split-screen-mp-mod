"""Tests for player 2's aim reticle pictures (aim_art.py). Synthetic data only: no game files.

    python tools/puppet_pack/tests/test_aim_art.py
"""
import os
import re
import sys
import struct
import unittest
import zlib

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import aim_art, texture  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))


def png_size(b):
    assert b[:8] == b"\x89PNG\r\n\x1a\n"
    return struct.unpack(">II", b[16:24])


class Turned(unittest.TestCase):
    def test_a_quarter_clockwise(self):
        # 3 wide, 2 tall: pixels numbered 0..5 in their red byte
        px = bytes(sum(([i, 0, 0, 255] for i in range(6)), []))
        out, w, h = aim_art.turned(px, 3, 2)
        self.assertEqual((w, h), (2, 3))
        reds = [out[i * 4] for i in range(6)]
        # row 0 (top) of the result is the source's first column, bottom to top
        self.assertEqual(reds, [3, 0, 4, 1, 5, 2])

    def test_four_turns_give_it_back(self):
        px = bytes(range(4 * 5 * 4))
        p, w, h = px, 4, 5
        for _ in range(4):
            p, w, h = aim_art.turned(p, w, h)
        self.assertEqual((p, w, h), (px, 4, 5))

    def test_wrong_size(self):
        with self.assertRaises(ValueError):
            aim_art.turned(b"\0" * 7, 1, 2)


class Pictures(unittest.TestCase):
    def test_names_are_the_modules(self):
        """Every picture the module's Reticle draws (coop_local_aim.h PicFile) is one this tool writes."""
        with open(os.path.join(ROOT, "lichii/hook/coop_local_aim.h"), encoding="utf-8") as f:
            names = set(re.findall(r'return "(aim-[a-z\-]+\.png)";', f.read()))
        self.assertEqual(names, set(aim_art.PICTURES))

    def test_made_from_textures_and_turned(self):
        class FakeTex:
            def __init__(self, w, h):
                self.width, self.height = w, h

        decoded = {}
        real_decode = texture.decode
        texture.decode = lambda t: decoded.setdefault(id(t), bytes(t.width * t.height * 4))
        try:
            said = []
            tex = {"BowPointer_00": FakeTex(32, 64), "BowPointerTen_00": FakeTex(32, 32)}
            made = aim_art.pictures(tex, said.append)
        finally:
            texture.decode = real_decode
        self.assertEqual(set(made), {"aim-line-v.png", "aim-line-h.png", "aim-dot.png"})
        self.assertEqual(png_size(made["aim-line-v.png"]), (32, 64))
        self.assertEqual(png_size(made["aim-line-h.png"]), (64, 32))
        self.assertEqual(png_size(made["aim-dot.png"]), (32, 32))
        self.assertEqual(len(said), 3)   # the three shadow pictures (two from one texture) missing, each said
        self.assertTrue(all("left out" in s for s in said))


if __name__ == "__main__":
    unittest.main()
