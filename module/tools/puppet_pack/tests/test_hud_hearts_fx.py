"""Tests for the pictures of the game's effects on player 2's split-screen hearts (hud_hearts_fx.py, through
hud.build). Synthetic data only: no game files. Credit: ChaoticSPARTAN1 (stream rc2hud-0).

    python -m unittest puppet_pack.tests.test_hud_hearts_fx
"""
import os
import sys
import unittest
import zlib

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud, hud_hearts_fx  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402

BNTX = "UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs"


def png_rgba(path):
    """The RGBA bytes of a PNG that texture.png wrote (8-bit RGBA, filter 0 rows)."""
    with open(path, "rb") as f:
        d = f.read()
    pos, idat, w = 8, b"", 0
    while pos < len(d):
        n = int.from_bytes(d[pos:pos + 4], "big")
        kind = d[pos + 4:pos + 8]
        body = d[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w = int.from_bytes(body[0:4], "big")
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    row = w * 4
    out = bytearray()
    for y in range(len(raw) // (row + 1)):
        line = raw[y * (row + 1):(y + 1) * (row + 1)]
        assert line[0] == 0
        out += line[1:]
    return bytes(out)


class HeartsFxTest(unittest.TestCase):
    setUp = th.BuildTest.setUp
    tearDown = th.BuildTest.tearDown
    write = th.BuildTest.write
    make_game = th.BuildTest.make_game

    def full(self):
        return th.swizzle(b"".join(th.bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)

    def test_without_the_pictures_nothing_is_made_and_the_rest_is_as_before(self):
        self.make_game()
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["hearts_fx"], [])
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("heart effects have no" in s for s in said))

    def test_every_picture_is_written_when_the_game_has_it(self):
        self.make_game()
        names = list(hud.TEXTURES) + list(hud_hearts_fx.TEXTURES)
        self.write(BNTX, th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["hearts_fx"], list(hud_hearts_fx.AS_IS) + list(hud_hearts_fx.MASKS))
        for f in made["hearts_fx"]:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 40, f)
        # (the hearts themselves are still the pack's own, unchanged in name; no heart picture is made here)
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertFalse(any(n.startswith(("split-heart", "heart-game")) for n in os.listdir(self.out)))
        # The low-life ring is a white mask (the module tints it with the game's colour).
        px = png_rgba(os.path.join(self.out, "heart-pinch.png"))
        self.assertEqual(px[0:4], bytes((255, 255, 255, 255)))

    def test_some_pictures_missing_writes_the_rest(self):
        self.make_game()
        names = list(hud.TEXTURES) + ["HeartFrame_00", "HeartFrame_01"]
        self.write(BNTX, th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["hearts_fx"], ["heart-rim.png", "heart-pinch.png"])
        self.assertTrue(any("heart-born-glow-base.png" in s for s in said))

    def test_grow_widens_a_thin_line_by_one_each_way(self):
        w, h = 5, 1
        line = [0.0, 0.0, 0.5, 0.0, 0.0]
        self.assertEqual(hud_hearts_fx.grow(line, w, h, 1), [0.0, 0.5, 0.5, 0.5, 0.0])
        self.assertEqual(hud_hearts_fx.grow(line, w, h, 0), line)
        sq = [0.0] * 9
        sq[4] = 1.0
        self.assertEqual(hud_hearts_fx.grow(sq, 3, 3, 1), [1.0] * 9)

    def test_white_mask_keeps_the_coverage_as_alpha(self):
        self.assertEqual(hud_hearts_fx.white_mask([1.0, 0.0, 0.2]),
                         bytes((255, 255, 255, 255, 255, 255, 255, 0, 255, 255, 255, 51)))

    def test_mask_of_reads_alpha_or_red(self):
        self.assertEqual(hud_hearts_fx.mask_of(bytes((9, 9, 9, 51, 9, 9, 9, 0)), 2, 1), [0.2, 0.0])
        self.assertEqual(hud_hearts_fx.mask_of(bytes((255, 0, 0, 255, 0, 0, 0, 255)), 2, 1), [1.0, 0.0])

    def test_no_file_name_is_shared_with_the_heart_look_stream(self):
        # (rc2-auto-11 owns hud_hearts.py, heart-game-<q>.png and heart-ring.png: none of them is made here)
        for n in list(hud_hearts_fx.AS_IS) + list(hud_hearts_fx.MASKS):
            self.assertFalse(n.startswith("heart-game-") or n == "heart-ring.png", n)


if __name__ == "__main__":
    unittest.main()
