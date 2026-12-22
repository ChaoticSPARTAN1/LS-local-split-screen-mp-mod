"""Tests for player 2's Stone of Agony indicator pictures (hud_agony.py, through hud.build). Synthetic data only: no
game files. Credit: ChaoticSPARTAN1 (stream rc2hud-4).

    python -m unittest puppet_pack.tests.test_hud_agony
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud, hud_agony, hud_dpad  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


class AgonyArtTest(unittest.TestCase):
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
        self.assertEqual(made["agony"], [])
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("Stone of Agony indicator has no" in s for s in said))

    def test_the_hexagon_and_the_icon_are_written(self):
        self.make_game()
        names = list(hud.TEXTURES) + list(hud_agony.TEXTURES.values())
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        n = hud_agony.ICON
        self.write(f"{hud_agony.ICON_DIR}/{n}.bntx.zs", th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2))]))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["agony"], ["agony-base.png", "agony-outline.png", "agony-halo.png", "agony-glow.png",
                                         "icons/Item_AgonyStone.png"])
        for f in made["agony"]:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 40, f)
        # (player 2's other pictures and the d-pad row's are unchanged by the indicator's: none of theirs were given)
        self.assertEqual(made["p2hud"], [])
        self.assertEqual(made["dpad"], [])

    def test_the_icon_alone(self):
        self.make_game()
        n = hud_agony.ICON
        self.write(f"{hud_agony.ICON_DIR}/{n}.bntx.zs", th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2))]))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["agony"], [f"icons/{n}.png"])

    def test_names_do_not_meet_the_d_pad_rows(self):
        self.assertFalse(set(hud_agony.TEXTURES) & set(hud_dpad.TEXTURES))
        self.assertFalse(set(hud_agony.TEXTURES.values()) & set(hud.TEXTURES))


if __name__ == "__main__":
    unittest.main()
