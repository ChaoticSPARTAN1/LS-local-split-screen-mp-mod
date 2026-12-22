"""Tests for player 2's fairy icon pictures, rest and hint looks (hud_navi_hint.py, through hud.build). Synthetic data
only: no game files. Credit: ChaoticSPARTAN1 (stream rc2hud-3).

    python -m unittest puppet_pack.tests.test_hud_navi_hint
"""
import math
import os
import struct
import sys
import unittest
import zlib

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud, hud_dpad, hud_navi_hint  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


def read_png(path):
    """(width, height, rgba) of an 8-bit RGBA PNG as texture.png writes it (filter 0 rows)."""
    with open(path, "rb") as f:
        d = f.read()
    w, h = struct.unpack(">II", d[16:24])
    o, idat = 8, b""
    while o < len(d):
        n = struct.unpack(">I", d[o:o + 4])[0]
        if d[o + 4:o + 8] == b"IDAT":
            idat += d[o + 8:o + 8 + n]
        o += 12 + n
    raw = zlib.decompress(idat)
    rows = [raw[y * (w * 4 + 1) + 1:(y + 1) * (w * 4 + 1)] for y in range(h)]
    return w, h, b"".join(rows)


class NaviArtTest(unittest.TestCase):
    setUp = th.BuildTest.setUp
    tearDown = th.BuildTest.tearDown
    write = th.BuildTest.write
    make_game = th.BuildTest.make_game

    def full(self):
        return th.swizzle(b"".join(th.bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)

    def half(self):
        # (BC4 value 128 everywhere: the body's colour channels then read 128, not white)
        return th.swizzle(b"".join(th.bc4(128, 128, [0] * 16) for _ in range(4)), 16, 2, 0)

    def test_without_the_pictures_nothing_is_made_and_the_rest_is(self):
        self.make_game()
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["navi"], [])
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("fairy icon has no" in s for s in said))

    def test_every_picture_is_written(self):
        self.make_game()
        data = {n: self.full() for n in list(hud.TEXTURES) + list(hud_dpad.TEXTURES.values())}
        data.update({n: self.half() for n in hud_navi_hint.names()})   # (the body is both rows' and this file's)
        tex = [(n, 0x1D01, 8, 8, 0, d, (2, 2, 2, 2)) for n, d in sorted(data.items())]
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs", th.make_bntx(tex))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        want = (["fairy-rest.png"] + list(hud_navi_hint.TEXTURES)
                + [f"fairy-rays-{k:02d}.png" for k in range(hud_navi_hint.RAY_FRAMES)])
        self.assertEqual(made["navi"], want)
        for f in want:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 40, f)
        # the rest look is the body's shape in white (the module tints it the flat lavender)
        w, h, rgba = read_png(os.path.join(self.out, "fairy-rest.png"))
        self.assertEqual((w, h), (8, 8))
        self.assertTrue(all(rgba[i] == 255 for i in range(0, len(rgba), 4)))
        self.assertTrue(all(rgba[i + 3] == 128 for i in range(0, len(rgba), 4)))
        # (the dpad row's own pictures are unchanged: its body and flare come first, as before)
        self.assertEqual(made["dpad"][:2], ["fairy-body.png", "fairy-flare.png"])
        # (with rc2hud-1, hud_dpad also writes fairy-rest.png / fairy-shadow.png for player 1's row: the same files in
        # the same folder, so both writers must make the very same bytes from the very same game picture)
        shared = set(made["dpad"]) & set(made["navi"])
        self.assertTrue(shared <= {"fairy-rest.png", "fairy-shadow.png"}, shared)
        mine = {hud_navi_hint.REST[0]: hud_navi_hint.REST[1], **hud_navi_hint.TEXTURES}
        theirs = {**hud_dpad.TEXTURES, **getattr(hud_dpad, "SHAPES", {})}
        for f in shared:
            self.assertEqual(theirs[f], mine[f], f)
        if "fairy-rest.png" in shared:
            pic = bytes(range(256)) * 4
            self.assertEqual(hud_dpad.silhouette(pic), hud_navi_hint.silhouette(pic))

    def test_one_missing_is_left_out(self):
        self.make_game()
        names = list(hud.TEXTURES) + ["HUDNaviIcon_Body_00"]
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["navi"], ["fairy-rest.png"])
        self.assertTrue(any("fairy-rays-00.png" in s for s in said))


class TurnTest(unittest.TestCase):
    @staticmethod
    def dot(w, h, x, y):
        rgba = bytearray(w * h * 4)
        rgba[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes((255, 255, 255, 255))
        return bytes(rgba)

    @staticmethod
    def heaviest(rgba, w, h):
        best = max(range(w * h), key=lambda i: rgba[i * 4 + 3])
        return best % w, best // w

    def test_no_turn_is_the_same_picture(self):
        pic = self.dot(9, 9, 6, 4)
        self.assertEqual(hud_navi_hint.turned(pic, 9, 9, 0.0), pic)

    def test_a_quarter_turn_is_clockwise_on_the_screen(self):
        # a dot right of the middle (4, 4) goes below it: clockwise with y down
        out = hud_navi_hint.turned(self.dot(9, 9, 7, 4), 9, 9, math.pi / 2)
        self.assertEqual(self.heaviest(out, 9, 9), (4, 7))

    def test_outside_stays_clear(self):
        out = hud_navi_hint.turned(self.dot(9, 9, 8, 0), 9, 9, math.pi / 4)
        self.assertEqual(out[3], 0)   # (the top-left corner has no source)


if __name__ == "__main__":
    unittest.main()
