"""Tests for the shared screens' copies: pictures and words (hud_mirror.py, through hud.build). Synthetic data only: no
game files. Credit: ChaoticSPARTAN1 (stream rc2hud-10-b).

    python -m unittest puppet_pack.tests.test_hud_mirror
"""
import json
import os
import re
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import hud, hud_mirror, sarc  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
MODULE_H = os.path.join(HERE, "..", "..", "..", "lichii", "hook", "coop_local_mirror.h")
DRAW_H = os.path.join(HERE, "..", "..", "..", "hookshot", "src", "coop_local_mirror_draw.h")


class MirrorTest(unittest.TestCase):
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
        self.assertEqual(made["mirror"], [])
        self.assertEqual(made["mirror_words"], 0)
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("shared screens' copies have no" in s for s in said))
        self.assertFalse(os.path.exists(os.path.join(self.out, hud_mirror.WORDS_OUT)))

    def test_the_pictures_and_the_words_are_written(self):
        self.make_game()
        names = list(hud.TEXTURES) + list(hud_mirror.TEXTURES.values())
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        self.write("Mals/USen.Product.110.sarc.zs", sarc.write({
            hud.LOCATIONS: th.make_msbt({"FieldA": "Field A", "Rush": "Hall"}),
            "LayoutMsg/SaveLoadIcon_00.msbt": th.make_msbt({"T_Text_00": "Saving..."}),
            "LayoutMsg/ReadyGo_00.msbt": th.make_msbt({"L_00-T_Ready_00": "Ready...", "L_00-T_Go_00": "Go!"}),
            "LayoutMsg/MiniGameFinish_00.msbt": th.make_msbt({"T_Good_00": "New Record!", "T_Finish_00": "Finished!",
                                                               "T_Clear_01": "Cleared!"}),
            "LayoutMsg/NumDisplayMiniGame_00.msbt": th.make_msbt({"T_Slash_00": "/", "T_Cm_00": "cm"})}))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["mirror"], list(hud_mirror.TEXTURES))
        self.assertEqual(made["mirror_words"], 7)
        for f in hud_mirror.TEXTURES:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 60)
        with open(os.path.join(self.out, hud_mirror.WORDS_OUT), encoding="utf-8") as f:
            self.assertEqual(json.load(f), {"saving": "Saving...", "ready": "Ready...", "go": "Go!",
                                            "finished": "Finished!", "cleared": "Cleared!", "record": "New Record!",
                                            "slash": "/"})

    def test_some_words_missing_the_others_are_written(self):
        self.make_game()
        self.write("Mals/USen.Product.110.sarc.zs", sarc.write({
            hud.LOCATIONS: th.make_msbt({"FieldA": "Field A", "Rush": "Hall"}),
            "LayoutMsg/ReadyGo_00.msbt": th.make_msbt({"L_00-T_Ready_00": "Ready...", "L_00-T_Go_00": ""})}))
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["mirror_words"], 1)
        self.assertTrue(any("no word for" in s and "go" in s for s in said))
        with open(os.path.join(self.out, hud_mirror.WORDS_OUT), encoding="utf-8") as f:
            self.assertEqual(json.load(f), {"ready": "Ready..."})

    def test_the_names_match_the_module(self):
        # (every picture the module's table names is one this tool writes, and the words file is the draw side's)
        with open(MODULE_H, encoding="utf-8") as f:
            files = set(re.findall(r'"(mirror-[a-z-]+\.png)"', f.read()))
        self.assertEqual(files, set(hud_mirror.TEXTURES))
        with open(DRAW_H, encoding="utf-8") as f:
            draw = f.read()
        self.assertIn('"mirror.json"', draw)
        for key in hud_mirror.WORDS:
            self.assertIn(f'get("{key}")', draw)


if __name__ == "__main__":
    unittest.main()
