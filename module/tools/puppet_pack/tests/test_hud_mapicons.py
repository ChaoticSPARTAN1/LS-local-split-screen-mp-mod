"""Tests for player 2's minimap icons in the HUD pack (hud_mapicons.py, through hud.build). Synthetic data only: no game
files. Credit: ChaoticSPARTAN1 (stream rc2hud-7).

    python -m unittest puppet_pack.tests.test_hud_mapicons
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import byml, hud, hud_mapicons  # noqa: E402
from puppet_pack.tests import test_hud as th  # noqa: E402


def actor(gyaml, x, z, h, dynamic=None, links=()):
    a = {"Gyaml": gyaml, "Translate": [float(x), 100.0, float(z)], "Hash": byml.UInt64(h)}
    if dynamic:
        a["Dynamic"] = dynamic
    if links:
        a["Links"] = [{"Dst": byml.UInt64(d), "Gyaml": "Reference", "Name": "Reference", "Src": byml.UInt64(h)} for d in links]
    return a


# A kid village like Kakariko: three exits, a well door, a hidden exit, the House of Skulltula with its prize, a lone
# heart piece (its own key), a prize heart (a flag), a Gold Skulltula, and a place of no known type.
VILLAGE = [
    actor("MapIconEntranceAnchor", -127.76, 56.57, 1, {"IconRotate": 66, "Location": "HyruleField"}),
    actor("MapIconEntranceAnchor", 24.51, 68.2, 2, {"IconRotate": 270, "Location": "Graveyard"}),
    actor("MapIconEntranceAnchor", -29.0, 44.2, 3, {"IconRotate": 240, "IconType": 1, "Location": "BottomOfTheWell"}),
    actor("MapIconEntranceAnchor", 0.0, 0.0, 4, {"IsVisible": False, "Location": "LostWood"}),
    actor("MapIconFacilityAnchor", -25.44, 75.59, 5, {"MapIconAnchorType": 24, "MapIconFacilityIsOpen": "GatheringTokenGold_FirstTalk"},
          links=(6,)),
    actor("HeartPieceAnchor", -27.8, 80.6, 6, {"HeartPieceAnchor_GameDataPath": "KakarikoVillage_IsAfterSave_Npc_Hylia_025",
                                                "MapIconHeartPieceAnchorType": 2}),
    actor("HeartPieceAnchor", 1.48, 37.52, 7, links=(0xb9d0070b468f26d2,)),
    actor("Obj_Heart_Piece", 1.48, 37.52, 0xb9d0070b468f26d2),
    actor("HeartPieceAnchor", -36.1, 28.97, 9, {"HeartPieceAnchor_GameDataPath": "Npc_Hylia_001_IsGetHeartPiece",
                                                 "MapIconHeartPieceAnchorType": 2}),
    actor("Enemy_Skulltula_Gold", -73.6, 43.48, 0x6a8d9b2373d08fcb),
    actor("MapIconFacilityAnchor", 5.0, 5.0, 10, {}),
    actor("HeartPieceAnchor", 9.0, 9.0, 11),   # (nothing says when it is taken: left out)
]


class MapIconsTest(unittest.TestCase):
    setUp = th.BuildTest.setUp
    tearDown = th.BuildTest.tearDown
    write = th.BuildTest.write
    make_game = th.BuildTest.make_game

    def full(self):
        return th.swizzle(b"".join(th.bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)

    def test_facility_pictures_follow_the_layouts_type_curve(self):
        self.assertEqual(len(hud_mapicons.FACILITY_KEYS), len(hud_mapicons.FACILITY_PICTURES))
        self.assertEqual(hud_mapicons.facility_picture(24), "MapIconSign_00")        # the House of Skulltula's web
        self.assertEqual(hud_mapicons.facility_picture(13), "MapIconKokiriShop_00")
        self.assertEqual(hud_mapicons.facility_picture(17), "MapIconShopMedicine_00")  # (between keys: the key below)
        self.assertEqual(hud_mapicons.facility_picture(38), "MapIconCarpenter_03")
        self.assertEqual(hud_mapicons.facility_picture(99), "MapIconCarpenter_03")
        self.assertIsNone(hud_mapicons.facility_picture(0))
        self.assertIsNone(hud_mapicons.facility_picture(None))
        self.assertEqual(hud_mapicons.shadow_of("MapIconArrow_00"), "MapIconArrowSh_00")
        self.assertEqual(hud_mapicons.shadow_of("MapIconMiniGameDampe_01"), "MapIconMiniGameDampeSh_01")
        self.assertIn("MapIconSignSh_00", hud_mapicons.TEXTURES)

    def test_scene_icons_from_the_placements(self):
        icons = hud_mapicons.scene_icons(VILLAGE)
        kinds = [(i[0], i[1]) for i in icons]
        self.assertEqual(kinds, [("e", "MapIconArrow_00"), ("e", "MapIconArrow_00"), ("d", "MapIconArrow_00"),
                                 ("f", "MapIconSign_00"),
                                 ("fh", "MapIconCollectHeartPieceCheck_00"), ("h", "MapIconCollectHeartPieceCheck_00"),
                                 ("h", "MapIconCollectHeartPieceCheck_00"), ("s", "MapIconCollectSkullSignCheck_00")])
        exit_left = icons[0]
        self.assertAlmostEqual(exit_left[2], -127.76, places=2)
        self.assertAlmostEqual(exit_left[3], 56.57, places=2)
        self.assertEqual(exit_left[4], 66.0)
        self.assertEqual(exit_left[6], "-")
        web = icons[3]
        self.assertEqual(web[6], "b:GatheringTokenGold_FirstTalk")
        prize = icons[4]
        # (drawn by its place: at the place, when the place is open AND the prize is taken)
        self.assertAlmostEqual(prize[2], -25.44, places=2)
        self.assertEqual(prize[5], 0)
        self.assertEqual(prize[6], "b:GatheringTokenGold_FirstTalk&b:KakarikoVillage_IsAfterSave_Npc_Hylia_025")
        self.assertEqual(icons[5][6], "k:b9d0070b468f26d2")          # (the linked heart piece's own key)
        self.assertEqual(icons[6][6], "b:Npc_Hylia_001_IsGetHeartPiece")
        self.assertEqual(icons[7][6], "k:6a8d9b2373d08fcb")          # (the Skulltula's placement key)
        # The same placement twice (a Static and a Dynamic file): once.
        self.assertEqual(len(hud_mapicons.scene_icons(VILLAGE + VILLAGE[:2])), len(icons))

    def test_text_format(self):
        text = hud_mapicons.text({"Village_Child": hud_mapicons.scene_icons(VILLAGE[:2]), "Empty_Child": []})
        self.assertEqual(text.splitlines(), [
            hud_mapicons.FORMAT, "scene Village_Child",
            "i e MapIconArrow_00 -127.76 56.57 66.0 0 -",
            "i e MapIconArrow_00 24.51 68.20 270.0 0 -"])

    def test_build_writes_the_icons_and_their_pictures(self):
        self.make_game()
        names = list(hud.TEXTURES) + ["MapIconArrow_00", "MapIconArrowSh_00", "MapIconSign_00", "MapIconCollectHeartPieceCheck_00"]
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs",
                   th.make_bntx([(n, 0x1D01, 8, 8, 0, self.full(), (2, 2, 2, 2)) for n in names]))
        self.write("Banc/Village/Village_Child_Static.bcett.byml.zs", byml.dumps({"Actors": VILLAGE[:6]}))
        self.write("Banc/Village/Village_Child_Dynamic.bcett.byml.zs", byml.dumps({"Actors": VILLAGE[6:]}))
        # (a maze: the game shows no icons there, MapMenuInfo IsInvisibleMapIcon)
        self.write("Banc/Maze/Maze_Child_Static.bcett.byml.zs", byml.dumps({"Actors": VILLAGE[:2]}))
        self.write("Game/MapMenuInfo/MapMenuInfo.game__ui__MapMenuInfo.bgyml", byml.dumps({"MapMenuParamArray": [
            {"LocationName": "Village", "BancName": ["Village_Child"]},
            {"LocationName": "Maze", "BancName": ["Maze_Child"], "IsInvisibleMapIcon": True}]}))
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["map_icons"], ["maps/icons/MapIconArrow_00.png", "maps/icons/MapIconCollectHeartPieceCheck_00.png",
                                             "maps/icons/MapIconSign_00.png", "maps/icons.txt"])
        with open(os.path.join(self.out, "maps", "icons.txt"), encoding="utf-8") as f:
            lines = f.read().splitlines()
        self.assertEqual(lines[0], hud_mapicons.FORMAT)
        self.assertIn("scene Village_Child", lines)
        self.assertNotIn("scene Maze_Child", lines)
        # (the Skulltula's picture is not in the game files given: its mark is left out; across both files the heart
        # piece's link is found)
        self.assertFalse(any(" s " in line for line in lines))
        self.assertIn("i h MapIconCollectHeartPieceCheck_00 1.48 37.52 0.0 0 k:b9d0070b468f26d2", lines)
        for f in made["map_icons"][:-1]:
            with open(os.path.join(self.out, f), "rb") as fh:
                self.assertEqual(fh.read(8), b"\x89PNG\r\n\x1a\n")
        self.assertTrue(any("map icons:" in s for s in said))

    def test_without_pictures_or_with_no_maps_nothing_is_written(self):
        self.make_game()
        said = []
        made = hud.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made["map_icons"], [])
        self.assertTrue(any("map icons: none" in s for s in said))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None, maps=False)
        self.assertEqual(made["map_icons"], [])

    def test_icon_picture_lays_the_icon_over_its_shadow_and_shrinks(self):
        w = h = 128
        top = bytes((200, 100, 50, 255)) * (w * h // 2) + bytes(4) * (w * h // 2)
        rim = bytes((255, 255, 255, 255)) * (w * h)
        px, nw, nh = hud_mapicons.icon_picture((w, h, top), (w, h, rim))
        self.assertEqual((nw, nh), (64, 64))
        self.assertEqual(px[0:4], bytes((200, 100, 50, 255)))      # (the icon over its shadow)
        self.assertEqual(px[-4:], bytes((0, 0, 0, 140)))           # (the shadow alone: black at 0.55)
        px, nw, nh = hud_mapicons.icon_picture((w, h, top), None)
        self.assertEqual(px[-4:], bytes(4))


if __name__ == "__main__":
    unittest.main()
