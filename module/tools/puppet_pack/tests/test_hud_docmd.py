"""Tests for the action prompt's pictures and words (hud_docmd.py, through hud.build). Synthetic data only: no game files.
Credit: ChaoticSPARTAN1 (stream rc2hud-10).

    python -m unittest puppet_pack.tests.test_hud_docmd
"""
import json
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud, hud_docmd, sarc  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


class DocmdTest(unittest.TestCase):
    setUp = th.BuildTest.setUp
    tearDown = th.BuildTest.tearDown
    write = th.BuildTest.write
    make_game = th.BuildTest.make_game

    def full(self):
        return th.swizzle(b"".join(th.bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)

    def test_without_the_pictures_and_words_nothing_is_made_and_the_rest_is(self):
        self.make_game()
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["docmd"], [])
        self.assertEqual(made["docmd_words"], 0)
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("action prompt has no" in s for s in said))
        self.assertFalse(os.path.exists(os.path.join(self.out, hud_docmd.WORDS_OUT)))

    def test_the_bar_the_button_and_the_words_are_written(self):
        self.make_game()
        names = list(hud.TEXTURES) + list(hud_docmd.TEXTURES.values())
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        self.write("Mals/USen.Product.110.sarc.zs", sarc.write({
            hud.LOCATIONS: th.make_msbt({"FieldA": "Field A", "Rush": "Hall"}),
            hud_docmd.WORDS: th.make_msbt({"Talk": "Talk", "Have": "Pick Up", "Hang": "Climb Down", "T_KeyA_00": "",
                                           "T_Plus_00": "+"})}))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["docmd"], list(hud_docmd.TEXTURES))
        self.assertEqual(made["docmd_words"], 3)
        for f in hud_docmd.TEXTURES:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 60)
        with open(os.path.join(self.out, hud_docmd.WORDS_OUT), encoding="utf-8") as f:
            self.assertEqual(json.load(f), {"Talk": "Talk", "Have": "Pick Up", "Hang": "Climb Down"})

    def test_the_names_match_the_module(self):
        # (lichii/hook/coop_local_docommand.h kBarFile, kButtonFile, kWordsFile)
        self.assertEqual(set(hud_docmd.TEXTURES), {"docmd-bar.png", "docmd-button.png"})
        self.assertEqual(hud_docmd.WORDS_OUT, "docommand.json")
        self.assertEqual(hud.P2_TEXTURES.get("key-a.png"), "KeyTexFontA_00")


if __name__ == "__main__":
    unittest.main()
