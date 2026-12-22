"""Tests for player 2's dungeon HUD pack files (hud_keys.py, through hud.build). Synthetic data only: no game files.
Credit: ChaoticSPARTAN1 (stream rc2hud-8).

    python -m unittest puppet_pack.tests.test_hud_keys
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import byml, hud, hud_keys, sarc  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


def map_param():
    return {
        "ForestTemple": {"MinFloor": -2, "FloorNum": 3,
                         "Floor": [{"TransY": 55.5}, {"TransY": 69.25}, {"TransY": 94.5}]},
        "WaterTemple": {"MinFloor": -1, "FloorNum": 2, "Floor": [{"TransY": 85.0}, {"TransY": 97.0}]},
        "KokiriForest_Child": {"MapMode": 0, "Facility": []},           # (an area: no floors)
        "Broken": {"MinFloor": 0, "Floor": [{"TransY": 9.0}, {"TransY": 3.0}]},   # (not rising: left out)
    }


class KeysPureTest(unittest.TestCase):
    def test_mirror_turns_rows(self):
        rgba = bytes([1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0,
                      4, 0, 0, 0, 5, 0, 0, 0, 6, 0, 0, 0])
        out = hud_keys.mirror(rgba, 3, 2)
        self.assertEqual(out[0::4], bytes([3, 2, 1, 6, 5, 4]))
        self.assertEqual(hud_keys.mirror(out, 3, 2), rgba)

    def test_floor_words_by_label(self):
        words = hud_keys.floor_words({"Floor_01": "B4", "Floor_05": "1F", "Floor_09": "5F", "Guide_ChangeFloor": "x",
                                      "Floor_06": "", "SmallKeyNum": ""})
        self.assertEqual(words, {-4: "B4", 0: "1F", 4: "5F"})

    def test_dungeon_floors_keep_rising_dungeons_only(self):
        d = hud_keys.dungeon_floors(map_param())
        self.assertEqual(d, {"ForestTemple": (-2, [55.5, 69.25, 94.5]), "WaterTemple": (-1, [85.0, 97.0])})

    def test_floors_text(self):
        text = hud_keys.floors_text({-1: "B1", 0: "1F"}, {"WaterTemple": (-1, [85.0, 97.0])})
        self.assertIn("label -1 B1\nlabel 0 1F\n", text)
        self.assertIn("dungeon WaterTemple -1 85 97\n", text)


class KeysArtTest(unittest.TestCase):
    setUp = th.BuildTest.setUp
    tearDown = th.BuildTest.tearDown
    write = th.BuildTest.write
    make_game = th.BuildTest.make_game

    def full(self):
        return th.swizzle(b"".join(th.bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)

    def test_without_the_files_nothing_is_made_and_the_rest_is(self):
        self.make_game()
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["keys"], [])
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])
        self.assertTrue(any("dungeon HUD has no" in s for s in said))

    def test_everything_is_written(self):
        self.make_game()
        names = list(hud.TEXTURES) + list(hud_keys.TEXTURES.values())
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        for n in hud_keys.ICONS:
            self.write(f"{hud_keys.ICON_DIR}/{n}.bntx.zs", th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2))]))
        self.write(hud_keys.MAP_PARAM, byml.dumps(map_param()))
        mals = sarc.write({hud.LOCATIONS: th.make_msbt({"FieldA": "Field A", "Rush": "Hall"}),
                           hud_keys.FLOOR_WORDS: th.make_msbt({"Floor_04": "B1", "Floor_05": "1F", "Floor_06": "2F"})})
        self.write("Mals/USen.Product.110.sarc.zs", mals)
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["keys"], ["key-base.png", "key-line.png", "icons/Item_Dungeon_SmallKey.png",
                                        "icons/Item_Dungeon_BossKey.png", "floors.txt"])
        for f in made["keys"]:
            self.assertTrue(os.path.getsize(os.path.join(self.out, f)) > 40, f)
        with open(os.path.join(self.out, "floors.txt"), encoding="utf-8") as f:
            text = f.read()
        self.assertIn("label -1 B1\n", text)
        self.assertIn("dungeon ForestTemple -2 55.5 69.25 94.5\n", text)
        self.assertNotIn("Broken", text)
        # (player 2's other pictures are unchanged: none of hers were given)
        self.assertEqual(made["p2hud"], [])
        self.assertEqual(made["dpad"], [])

    def test_no_floor_words_no_floors_txt(self):
        self.make_game()
        self.write(hud_keys.MAP_PARAM, byml.dumps(map_param()))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertNotIn("floors.txt", made["keys"])


if __name__ == "__main__":
    unittest.main()
