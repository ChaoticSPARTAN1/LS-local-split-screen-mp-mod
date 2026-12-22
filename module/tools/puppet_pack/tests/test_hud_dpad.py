"""Tests for player 2's d-pad row pictures (hud_dpad.py, through hud.build). Synthetic data only: no game files.
Credit: ChaoticSPARTAN1 (stream rc2ui-hud2).

    python -m unittest puppet_pack.tests.test_hud_dpad
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud, hud_dpad  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


class DpadArtTest(unittest.TestCase):
    setUp = th.BuildTest.setUp
    tearDown = th.BuildTest.tearDown
    write = th.BuildTest.write
    make_game = th.BuildTest.make_game

    def full(self):
        return th.swizzle(b"".join(th.bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)

    def test_without_the_pictures_nothing_is_made_and_the_rest_is(self):
        self.make_game()
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["dpad"], [])
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("d-pad row has no" in s for s in said))

    def test_the_fairy_and_the_ocarinas_are_written(self):
        self.make_game()
        names = list(hud.TEXTURES) + list(hud_dpad.TEXTURES.values())
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        for n in hud_dpad.ICONS:
            self.write(f"{hud_dpad.ICON_DIR}/{n}.bntx.zs", th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2))]))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["dpad"], ["fairy-body.png", "fairy-flare.png", "fairy-shadow.png", "fairy-rest.png",
                                        "icons/Item_Ocarina_Fairy.png", "icons/Item_Ocarina_Time.png"])
        for f in made["dpad"]:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 40, f)
        # (player 2's other pictures are unchanged by the row's: none of hers were given)
        self.assertEqual(made["p2hud"], [])

    def test_navi_rest_shape_is_white_with_the_pictures_alpha(self):
        # (rc2hud-1 review round 1, B4: player 1's Navi in the game's rest look, a flat silhouette the module tints)
        rgba = bytes([10, 20, 30, 0, 200, 100, 50, 128, 1, 2, 3, 255])
        self.assertEqual(hud_dpad.silhouette(rgba), bytes([255, 255, 255, 0, 255, 255, 255, 128, 255, 255, 255, 255]))
        self.assertEqual(hud_dpad.SHAPES["fairy-rest.png"], hud_dpad.TEXTURES["fairy-body.png"])
        self.assertEqual(hud_dpad.TEXTURES["fairy-shadow.png"], "HUDNaviIconSh_00")

    def test_one_ocarina_missing_is_left_out(self):
        self.make_game()
        n = hud_dpad.ICONS[0]
        self.write(f"{hud_dpad.ICON_DIR}/{n}.bntx.zs", th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2))]))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["dpad"], [f"icons/{n}.png"])


if __name__ == "__main__":
    unittest.main()
