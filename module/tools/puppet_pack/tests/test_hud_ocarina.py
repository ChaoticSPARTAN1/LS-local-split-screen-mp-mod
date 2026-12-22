"""Tests for a local Saria's own Ocarina pictures (hud_ocarina.py). Synthetic data only: no game files.

    python tools/puppet_pack/tests/test_hud_ocarina.py
"""
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud_ocarina, texture  # noqa: E402


class Tex:
    def __init__(self, w, h):
        self.width, self.height = w, h


class OcarinaArt(unittest.TestCase):
    def setUp(self):
        # (TMPDIR decides where: tools/check.sh pytest points it at the stream's scratch folder, never /tmp)
        self.out = tempfile.mkdtemp(prefix="hud-ocarina-")
        self.decode = texture.decode
        texture.decode = lambda t: bytes([255, 255, 255, 255]) * (t.width * t.height)

    def tearDown(self):
        texture.decode = self.decode
        shutil.rmtree(self.out, ignore_errors=True)

    def test_every_picture_the_module_draws_is_named(self):
        # (lichii/hook/coop_local_ocarina_staff.h ArtFile: keep the two lists equal)
        self.assertEqual(sorted(hud_ocarina.TEXTURES),
                         ["bar.png", "key-a.png", "key-b.png", "key-l.png", "key-r.png", "key-x.png", "key-y.png",
                          "shadow.png", "staff.png"])
        self.assertEqual(hud_ocarina.TEXTURES["staff.png"], "OcarinaBgLarge_01")
        self.assertEqual(hud_ocarina.TEXTURES["key-x.png"], "OcarinaButtonX_00")
        self.assertEqual(hud_ocarina.TEXTURES["bar.png"], "CtrlGuideBG_00")
        self.assertEqual(sorted(hud_ocarina.CROSS_FILES.values()),
                         ["key-dpad-down.png", "key-dpad-left.png", "key-dpad-right.png", "key-dpad-up.png"])

    def test_writes_png_files_under_ocarina(self):
        tex = {name: Tex(4, 3) for name in list(hud_ocarina.TEXTURES.values()) + list(hud_ocarina.CROSS)}
        lines = []
        made = hud_ocarina.ocarina_art(tex, self.out, lines.append)
        self.assertEqual(len(made), 13)
        self.assertEqual(lines, [])
        for rel in made:
            with open(os.path.join(self.out, rel), "rb") as f:
                self.assertEqual(f.read(8), b"\x89PNG\r\n\x1a\n")
        self.assertFalse([n for n in os.listdir(os.path.join(self.out, "ocarina")) if n.endswith(".tmp")])

    def test_a_missing_picture_is_left_out_and_said(self):
        tex = {name: Tex(2, 2) for name in list(hud_ocarina.TEXTURES.values()) + list(hud_ocarina.CROSS)
               if name != "OcarinaButtonSh_00"}
        lines = []
        made = hud_ocarina.ocarina_art(tex, self.out, lines.append)
        self.assertEqual(len(made), 12)
        self.assertNotIn("ocarina/shadow.png", made)
        self.assertEqual(len(lines), 1)
        self.assertIn("shadow.png", lines[0])
        self.assertFalse(os.path.exists(os.path.join(self.out, "ocarina", "shadow.png")))

    def test_one_cross_picture_missing_means_no_d_pad_key_and_it_is_said(self):
        tex = {name: Tex(2, 2) for name in list(hud_ocarina.TEXTURES.values()) + [hud_ocarina.CROSS[0]]}
        lines = []
        made = hud_ocarina.ocarina_art(tex, self.out, lines.append)
        self.assertEqual(len(made), 9)
        self.assertEqual(len(lines), 1)
        self.assertIn("d-pad key", lines[0])
        self.assertFalse(os.path.exists(os.path.join(self.out, "ocarina", "key-dpad-left.png")))

    def test_the_cross_key_is_both_pictures_together_with_one_arm_lit(self):
        # a 10 x 10 cross in two layers: A has the up, left and down arms, B the up, left and right arms
        w = h = 10

        def layer(arms):
            px = bytearray(w * h * 4)
            for y in range(h):
                for x in range(w):
                    inside = {"left": x < 4 and 4 <= y < 6, "right": x >= 6 and 4 <= y < 6, "up": y < 4 and 4 <= x < 6,
                              "down": y >= 6 and 4 <= x < 6}
                    if (4 <= x < 6 and 4 <= y < 6) or any(inside[a] for a in arms):
                        px[(y * w + x) * 4:(y * w + x) * 4 + 4] = b"\xff\xff\xff\xc8"
            return bytes(px)

        a, b = layer(("up", "left", "down")), layer(("up", "left", "right"))
        key = hud_ocarina.cross_key(w, h, [a, b], "left")

        def at(x, y):
            return tuple(key[(y * w + x) * 4:(y * w + x) * 4 + 4])

        self.assertEqual(at(1, 4), (255, 255, 255, 200))                       # the left arm: lit
        self.assertEqual(at(8, 5), (hud_ocarina.CROSS_DIM,) * 3 + (200,))      # the right arm (only in B): there, dim
        self.assertEqual(at(4, 8), (hud_ocarina.CROSS_DIM,) * 3 + (200,))      # the down arm (only in A): there, dim
        self.assertEqual(at(5, 1), (hud_ocarina.CROSS_DIM,) * 3 + (200,))      # the up arm: dim
        self.assertEqual(at(0, 0), (0, 0, 0, 0))                               # outside the cross: nothing
        right = hud_ocarina.cross_key(w, h, [a, b], "right")
        self.assertEqual(tuple(right[(5 * w + 8) * 4:(5 * w + 8) * 4 + 3]), (255, 255, 255))
        self.assertEqual(tuple(right[(4 * w + 1) * 4:(4 * w + 1) * 4 + 3]), (hud_ocarina.CROSS_DIM,) * 3)

    def test_the_lit_arm_is_its_whole_round_end_not_a_straight_cut(self):
        # the game's cross is four round ends around a hub: a round left end reaching past 40 % of the width is lit
        # all over, the round up end next to it all dim
        w = h = 100
        px = bytearray(w * h * 4)
        for y in range(h):
            for x in range(w):
                u, v = (x + 0.5) / w, (y + 0.5) / h
                if (u - 0.24) ** 2 + (v - 0.5) ** 2 < 0.2 ** 2 or (u - 0.5) ** 2 + (v - 0.24) ** 2 < 0.2 ** 2:
                    px[(y * w + x) * 4:(y * w + x) * 4 + 4] = b"\xff\xff\xff\xff"
        key = hud_ocarina.cross_key(w, h, [bytes(px)], "left")
        lit = dim = 0
        for y in range(h):
            for x in range(w):
                i = (y * w + x) * 4
                if key[i + 3] == 0:
                    continue
                u, v = (x + 0.5) / w, (y + 0.5) / h
                in_left = (u - 0.24) ** 2 + (v - 0.5) ** 2 < 0.2 ** 2 and abs(v - 0.5) < 0.5 - u
                if in_left and (u - 0.5) ** 2 + (v - 0.5) ** 2 >= hud_ocarina.CROSS_HUB ** 2:
                    lit += key[i] == 255
                    dim += key[i] != 255
                elif (u - 0.5) ** 2 + (v - 0.24) ** 2 < 0.2 ** 2 and v < 0.5 - abs(u - 0.5):
                    self.assertEqual(key[i], hud_ocarina.CROSS_DIM)
        self.assertGreater(lit, 1000)
        self.assertEqual(dim, 0)
        # (the left end's pixels past 40 % of the width are lit too)
        self.assertEqual(tuple(key[(50 * w + 42) * 4:(50 * w + 42) * 4 + 3]), (255, 255, 255))


if __name__ == "__main__":
    unittest.main()
