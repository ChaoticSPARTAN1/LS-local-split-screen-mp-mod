"""Tests for the d-pad up / down slot pictures (hud_dpad_ud.py, through hud.build). Synthetic data only: no game files.
Credit: ChaoticSPARTAN1 (stream rc2hud-2).

    python -m unittest puppet_pack.tests.test_hud_dpad_ud
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud, hud_dpad_ud  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


class SlotArtTest(unittest.TestCase):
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
        self.assertEqual(made["dpad_ud"], [])
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("up / down slots have no" in s for s in said))

    def test_the_badge_and_the_icons_are_written(self):
        self.make_game()
        names = list(hud.TEXTURES) + list(hud_dpad_ud.TEXTURES.values())
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        for n in hud_dpad_ud.ICONS:
            self.write(f"{hud_dpad_ud.ICON_DIR}/{n}.bntx.zs", th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2))]))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["dpad_ud"], ["dpad-slot-base.png", "dpad-slot-rim.png", "dpad-slot-glow.png"]
                         + [f"icons/{n}.png" for n in hud_dpad_ud.ICONS])
        for f in made["dpad_ud"]:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 40, f)
        # (the row's and player 2's other pictures are unchanged: none of theirs were given)
        self.assertEqual(made["dpad"], [])
        self.assertEqual(made["p2hud"], [])

    def test_one_icon_missing_is_left_out(self):
        self.make_game()
        n = hud_dpad_ud.ICONS[0]
        self.write(f"{hud_dpad_ud.ICON_DIR}/{n}.bntx.zs", th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2))]))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["dpad_ud"], [f"icons/{n}.png"])

    def test_every_piece_a_slot_shows_has_an_icon_in_the_pack(self):
        have = set(hud_dpad_ud.ICONS) | set(hud.P2_ICONS)
        self.assertEqual([p for p in hud_dpad_ud.PIECES if p not in have], [])
        self.assertEqual(len(set(hud_dpad_ud.ICONS) & set(hud.P2_ICONS)), 0)   # (no icon written twice)


if __name__ == "__main__":
    unittest.main()
