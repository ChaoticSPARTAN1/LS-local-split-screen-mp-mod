"""Tests for player 2's game-look hearts (hud_hearts.py, through hud.build). Synthetic data only: no game files.
Credit: ChaoticSPARTAN1 (stream rc2-auto-11, bug #11).

    python tools/puppet_pack/tests/test_hud_hearts.py
"""
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from puppet_pack import hud, hud_hearts, sarc  # noqa: E402
from test_hud import bc4, make_bntx, make_msbt, obfuscate_font, swizzle  # noqa: E402

W = H = 3


def solid(r, g, b, a):
    return bytes((r, g, b, a)) * (W * H)


def one_texel(i, r, g, b, a):
    px = bytearray(W * H * 4)
    px[i * 4:i * 4 + 4] = bytes((r, g, b, a))
    return bytes(px)


def pictures(**over):
    """3 x 3 pictures: the full heart red everywhere, the inside white (dark) everywhere but texel 4 (black: light),
    the rim only on texel 0, no shadow, the ring only on texel 8, quarter masks on the left column."""
    left = b"".join(bytes((0, 0, 0, 255 if x == 0 else 0)) for _ in range(H) for x in range(W))
    base = bytearray(solid(255, 255, 255, 255))
    base[16:20] = bytes((0, 0, 0, 255))
    px = {hud_hearts.HEART_FULL: solid(200, 10, 10, 255), hud_hearts.HEART_BASE: bytes(base),
          hud_hearts.HEART_RIM: one_texel(0, 255, 255, 255, 255), hud_hearts.HEART_SHADOW: solid(0, 0, 0, 0),
          hud_hearts.HEART_RING: one_texel(8, 255, 255, 255, 255)}
    for n in hud_hearts.HEART_QUARTERS:
        px[n] = left
    px.update(over)
    return px


def texel(img, i):
    return tuple(img[i * 4:i * 4 + 4])


class ComposeTest(unittest.TestCase):
    def test_empty_heart_is_the_games_look_not_a_flat_blob(self):
        empty = hud_hearts.compose_game_hearts(pictures(), W, H)[0]
        # the rim: its brown, opaque
        self.assertEqual(texel(empty, 0), tuple(round(c) for c in hud_hearts.RIM_RGB) + (255,))
        # the inside: opaque grey, light where the base picture is black, dark where it is white
        self.assertEqual(texel(empty, 4), tuple(round(c) for c in hud_hearts.EMPTY_LIGHT) + (255,))
        self.assertEqual(texel(empty, 5), tuple(hud_hearts._byte(c) for c in hud_hearts.EMPTY_DARK) + (255,))
        r, g, b, _ = texel(empty, 4)
        self.assertLessEqual(max(r, g, b) - min(r, g, b), 2)   # grey, not the old red-black

    def test_quarters_fill_from_the_full_heart(self):
        hearts = hud_hearts.compose_game_hearts(pictures(), W, H)
        self.assertEqual(len(hearts), 5)
        self.assertEqual(texel(hearts[4], 4), (200, 10, 10, 255))
        self.assertEqual(texel(hearts[2], 3), (200, 10, 10, 255))     # left column filled
        self.assertEqual(texel(hearts[2], 4), texel(hearts[0], 4))    # the rest still empty

    def test_shadow_under_an_empty_texel(self):
        px = pictures(**{hud_hearts.HEART_BASE: solid(0, 0, 0, 0), hud_hearts.HEART_RIM: solid(0, 0, 0, 0),
                         hud_hearts.HEART_SHADOW: solid(0, 0, 0, 255)})
        self.assertEqual(texel(hud_hearts.compose_game_hearts(px, W, H)[0], 4),
                         (0, 0, 0, hud_hearts._byte(255 * hud_hearts.SHADOW_ALPHA)))

    def test_ring_is_its_colour_grown_by_a_texel(self):
        ring = hud_hearts.compose_ring(pictures(), W, H)
        self.assertEqual(texel(ring, 8), hud_hearts.RING_RGB + (255,))
        self.assertEqual(texel(ring, 4), hud_hearts.RING_RGB + (255,))   # one texel from 8: grown
        self.assertEqual(texel(ring, 0), hud_hearts.RING_RGB + (0,))     # two away: not


class BuildTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="hud-hearts-test-")
        self.romfs = os.path.join(self.tmp, "romfs")
        self.out = os.path.join(self.tmp, "out")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def write(self, rel, data):
        p = os.path.join(self.romfs, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)

    def make_game(self, names):
        self.write("Pack/ZsDic.pack.zs", sarc.write({}))
        for font in hud.FONTS.values():
            self.write(f"{hud.FONT_DIR}/{font}.Nin_Ounce_NVN2.bfotf.zs", obfuscate_font(b"OTTO" + font.encode()))
        full = swizzle(b"".join(bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   make_bntx([(n, 0x1D01, 8, 8, 0, full, (2, 2, 2, 2)) for n in names]))
        self.write("Mals/USen.Product.110.sarc.zs", sarc.write({hud.LOCATIONS: make_msbt({"FieldA": "Field A"})}))
        self.write("Banc/FieldA/FieldA_Child_Static.bcett.byml.zs", b"")

    def read_out(self, name):
        with open(os.path.join(self.out, name), "rb") as f:
            return f.read()

    def test_written_when_the_game_has_the_pictures(self):
        self.make_game(sorted(set(hud.TEXTURES) | set(hud_hearts.TEXTURES)))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["p2hearts"], list(hud_hearts.GAME_NAMES) + [hud_hearts.RING_NAME])
        for name in made["p2hearts"]:
            self.assertTrue(self.read_out(name).startswith(b"\x89PNG"))
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])   # the old ones still there

    def test_optional_and_old_hearts_unchanged(self):
        self.make_game(list(hud.TEXTURES))   # no rim, no ring picture
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["p2hearts"], [])
        self.assertFalse(os.path.exists(os.path.join(self.out, "heart-game-0.png")))
        self.assertTrue(any("game-look hearts left out" in s for s in said))
        old = self.read_out("heart-0.png")
        # with the extra pictures the old heart-0.png is byte for byte the same (network co-op keeps its look)
        shutil.rmtree(self.out)
        self.make_game(sorted(set(hud.TEXTURES) | set(hud_hearts.TEXTURES)))
        hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(self.read_out("heart-0.png"), old)


if __name__ == "__main__":
    unittest.main()
