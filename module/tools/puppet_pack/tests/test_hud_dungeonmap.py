"""Tests for player 2's dungeon minimap pack files (hud_dungeonmap.py, alone and through hud.build). Synthetic data only:
no game files. Credit: ChaoticSPARTAN1 (stream rc2-b023).

    python -m unittest puppet_pack.tests.test_hud_dungeonmap
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import byml, hud, hud_dungeonmap as dm, texture  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


def map_param():
    return {
        "DodongoCavern": {"MinFloor": 0, "FloorNum": 2, "Floor": [{"TransY": 90.36}, {"TransY": 108.25}],
                          "Room": [{"CenterTrans": [0.0, 101.75, 28.0], "Floor": [0], "IsInvisibleMiniMap": False,
                                    "ZoomScale": 1.0},
                                   {"CenterTrans": [0.0, 100.0, -23.5], "Floor": [0, 1], "IsInvisibleMiniMap": False,
                                    "ZoomScale": 1.0},
                                   {"CenterTrans": [24.0, 92.4, -78.0], "Floor": [0], "IsInvisibleMiniMap": True}]},
        "ShadowTemple": {"MinFloor": -4, "FloorNum": 2, "Floor": [{"TransY": -47.1}, {"TransY": 49.3}],
                         "Room": [{"CenterTrans": [1.0, 2.0, 3.0], "Floor": [-3], "ZoomScale": 0.25}]},
        "KokiriForest_Child": {"MapMode": 0, "Facility": []},                       # (an area: no rooms)
        "Broken": {"MinFloor": 0, "Floor": [{"TransY": 9.0}, {"TransY": 3.0}], "Room": []},   # (not rising)
    }


class PureTest(unittest.TestCase):
    def test_floor_pictures_pick_the_first_state_and_its_back(self):
        files = ["DodongoCavern_1F_Main.bntx.zs", "DodongoCavern_1F_Back.bntx.zs", "DodongoCavern_1F_Alpha.bntx.zs",
                 "InsideTheDekuTree_B1_State01_Main.bntx.zs", "InsideTheDekuTree_B1_State00_Main.bntx.zs",
                 "InsideTheDekuTree_B1_Back.bntx.zs",
                 "WaterTemple_1F_Lv1_State00_Main.bntx.zs", "WaterTemple_1F_Lv3_State00_Main.bntx.zs",
                 "WaterTemple_2F_Lv2_Main.bntx.zs", "WaterTemple_2F_Lv3_Main.bntx.zs",
                 "SpiritTemple_3F_State00_Main.bntx.zs", "SpiritTemple_3F_State00_Back.bntx.zs",
                 "SpiritTemple_3F_Back.bntx.zs", "DodongoCavern_All.bntx.zs", "SpiritTemple_State00_All.bntx.zs"]
        p = dm.floor_pictures(files)
        self.assertEqual(p[("DodongoCavern", "1F")], ("DodongoCavern_1F_Main.bntx.zs", "DodongoCavern_1F_Back.bntx.zs"))
        self.assertEqual(p[("InsideTheDekuTree", "B1")],
                         ("InsideTheDekuTree_B1_State00_Main.bntx.zs", "InsideTheDekuTree_B1_Back.bntx.zs"))
        self.assertEqual(p[("WaterTemple", "1F")], ("WaterTemple_1F_Lv3_State00_Main.bntx.zs", None))
        self.assertEqual(p[("WaterTemple", "2F")], ("WaterTemple_2F_Lv3_Main.bntx.zs", None))
        # (the state's own back first)
        self.assertEqual(p[("SpiritTemple", "3F")][1], "SpiritTemple_3F_State00_Back.bntx.zs")
        self.assertEqual(len(p), 5)   # (the _All shadows are no floor)

    def test_over_blends_straight_alpha(self):
        top = bytes([255, 0, 0, 255, 255, 0, 0, 0, 255, 0, 0, 128, 0, 0, 0, 0])
        bottom = bytes([0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 0, 0])
        out = dm.over(top, bottom)
        self.assertEqual(out[0:4], bytes([255, 0, 0, 255]))   # opaque top
        self.assertEqual(out[4:8], bytes([0, 0, 255, 255]))   # clear top: the bottom
        r, g, b, a = out[8:12]
        self.assertEqual(a, 255)
        self.assertTrue(abs(r - 128) <= 1 and abs(b - 127) <= 1, out[8:12])
        self.assertEqual(out[12:16], bytes([0, 0, 0, 0]))
        # never out of a byte's range, whatever the alphas
        for ta in (1, 7, 128, 254):
            for ba in (1, 3, 200, 255):
                o = dm.over(bytes([255, 255, 255, ta]), bytes([255, 255, 255, ba]))
                self.assertTrue(all(0 <= v <= 255 for v in o))
                self.assertEqual(o[0:3], bytes([255, 255, 255]))

    def test_table_text(self):
        text = dm.table_text(map_param(), {("DodongoCavern", 0): "dungeon/DodongoCavern_1F.png",
                                           ("DodongoCavern", 1): "dungeon/DodongoCavern_2F.png",
                                           ("ShadowTemple", -3): "dungeon/ShadowTemple_B3.png"})
        self.assertIn("floors DodongoCavern 0 90.36 108.25\n", text)
        self.assertIn("picture DodongoCavern 0 dungeon/DodongoCavern_1F.png\n", text)
        self.assertIn("picture DodongoCavern 1 dungeon/DodongoCavern_2F.png\n", text)
        self.assertIn("room DodongoCavern 0 0 28 1 0 0\n", text)
        self.assertIn("room DodongoCavern 1 0 -23.5 1 0 0,1\n", text)
        self.assertIn("room DodongoCavern 2 24 -78 1 1 0\n", text)   # (no ZoomScale: 1; invisible)
        # floors as the game counts them (Room[].Floor is already that count)
        self.assertIn("floors ShadowTemple -4 -47.1 49.3\n", text)
        self.assertIn("room ShadowTemple 0 1 3 0.25 0 -3\n", text)
        self.assertNotIn("Broken", text)
        self.assertNotIn("KokiriForest", text)
        # a dungeon without pictures is left out
        self.assertNotIn("DodongoCavern", dm.table_text(map_param(), {}))


class BuildTest(unittest.TestCase):
    setUp = th.BuildTest.setUp
    tearDown = th.BuildTest.tearDown
    write = th.BuildTest.write
    make_game = th.BuildTest.make_game

    def tex(self, name):
        data = th.swizzle(b"".join(th.bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)
        return th.make_bntx([(name, 0x1D01, 8, 8, 0, data, (2, 2, 2, 2))])

    def test_written_through_hud_build(self):
        self.make_game()
        self.write(dm.MAP_PARAM, byml.dumps(map_param()))
        for n in ("DodongoCavern_1F_Main", "DodongoCavern_1F_Back", "DodongoCavern_2F_Main", "IceCavern_1F_Main"):
            self.write(f"{dm.PIC_DIR}/{n}.bntx.zs", self.tex(n))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["dungeon_maps"], ["maps/dungeon/DodongoCavern_1F.png", "maps/dungeon/DodongoCavern_2F.png",
                                                "maps/dungeon.txt"])   # (IceCavern: not in this MapParam)
        for f in made["dungeon_maps"]:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 40, f)
        with open(os.path.join(self.out, "maps/dungeon.txt"), encoding="utf-8") as f:
            text = f.read()
        self.assertIn("picture DodongoCavern 1 dungeon/DodongoCavern_2F.png\n", text)

    def test_no_maps_no_dungeon_maps(self):
        self.make_game()
        self.write(dm.MAP_PARAM, byml.dumps(map_param()))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None, maps=False)
        self.assertEqual(made["dungeon_maps"], [])

    def test_without_map_param_nothing_is_made(self):
        said = []
        self.assertEqual(dm.dungeon_maps(hud.DirReader(self.tmp), lambda rel: (_ for _ in ()).throw(OSError("none")),
                                         self.tmp, said.append), [])
        self.assertTrue(any("no dungeon minimap" in s for s in said))


if __name__ == "__main__":
    unittest.main()
