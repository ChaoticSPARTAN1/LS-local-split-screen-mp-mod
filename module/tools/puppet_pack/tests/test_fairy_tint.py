"""Tests for the Kokiri colour of Saria's own fairy (puppet_pack/fairy_tint.py): only CoopFairy_Saria's two rows
change, with the game's own values from Npc_Fairy_Saria's rows. Credit: ChaoticSPARTAN1."""
import copy
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
from puppet_pack import fairy_tint as ft  # noqa: E402

FMAB = "Work/Model/Npc/Npc_Navi/output/Npc_Navi_Color.fmab"


def actor_rows():
    return [
        {"__RowId": "Npc_Navi", "ELinkUserName": "Npc_Navi", "FmdbName": "Npc_Navi", "ModelVariationFmabName": "Npc_Navi_Color"},
        {"__RowId": "Dm_Npc_Navi", "ELinkUserName": "Dm_Npc_Navi", "ModelVariationFmabName": "Npc_Navi_Color"},
        {"__RowId": "Npc_Fairy_Saria", "ELinkUserName": "Npc_Fairy", "FmdbName": "Npc_Navi",
         "ModelProjectName": "Npc_Navi", "ModelVariationFmabFrame": 1.0,
         "ModelVariationFmabName": "Npc_Navi_Color", "SLinkUserName": "Npc_Fairy_Saria"},
        {"__RowId": "CoopFairy_Saria", "ELinkUserName": "Dm_Npc_Navi", "FmdbName": "Dm_Npc_Navi",
         "InstanceHeapSize": 6291456, "ModelProjectName": "Npc_Navi", "ModelVariationFmabName": "Npc_Navi_Color",
         "SLinkUserName": "Dm_Npc_Navi"},
        {"__RowId": "CoopSaria_Child", "FmdbName": "Npc_Kokiri_WC_Saria"},
    ]


def game_rows():
    return [
        {"__RowId": "Npc_Navi", "ModelVariationAnims": [{"Fmab": FMAB, "Frame": 0.0, "IsPlay": True}]},
        {"__RowId": "Dm_Npc_Navi", "MainRigidBodyLayer": "Character",
         "ModelVariationAnims": [{"Fmab": FMAB, "Frame": 0.0, "IsPlay": True}]},
        {"__RowId": "Npc_Fairy_Saria", "DefaultAffiliation": "Friendly",
         "ModelVariationAnims": [{"Fmab": FMAB, "Frame": 1.0, "IsPlay": True}]},
        {"__RowId": "CoopFairy_Saria"},
        {"__RowId": "CoopSaria_Child"},
    ]


class FairyTintTest(unittest.TestCase):
    def test_her_rows_take_the_kokiri_fairys_colour_frame(self):
        rows, grows = actor_rows(), game_rows()
        new_rows, new_grows = ft.tint_rows(rows, grows)
        her = {r["__RowId"]: r for r in new_rows}["CoopFairy_Saria"]
        self.assertEqual(her["ModelVariationFmabFrame"], 1.0)
        self.assertEqual(her["ELinkUserName"], "Dm_Npc_Navi")      # glow "navi": as before
        self.assertEqual(her["InstanceHeapSize"], 6291456)         # the rest of her row is kept
        hers = {r["__RowId"]: r for r in new_grows}["CoopFairy_Saria"]
        self.assertEqual(hers["ModelVariationAnims"], [{"Fmab": FMAB, "Frame": 1.0, "IsPlay": True}])

    def test_navi_and_every_other_row_are_untouched(self):
        rows, grows = actor_rows(), game_rows()
        before, gbefore = copy.deepcopy(rows), copy.deepcopy(grows)
        for glow in ft.GLOWS:
            new_rows, new_grows = ft.tint_rows(rows, grows, glow)
            self.assertEqual(rows, before)       # the input lists are not changed
            self.assertEqual(grows, gbefore)
            for old, new in ((rows, new_rows), (grows, new_grows)):
                self.assertTrue(ft.rows_differ_only_in(old, new))
                for a, b in zip(old, new):
                    if a["__RowId"] != "CoopFairy_Saria":
                        self.assertIs(a, b)
            for name in ("Npc_Navi", "Dm_Npc_Navi", "Npc_Fairy_Saria"):
                self.assertEqual({r["__RowId"]: r for r in new_rows}[name], {r["__RowId"]: r for r in before}[name])
                self.assertEqual({r["__RowId"]: r for r in new_grows}[name], {r["__RowId"]: r for r in gbefore}[name])
        # The copied list is her own: changing it does not change the Kokiri fairy's.
        new_grows[3]["ModelVariationAnims"][0]["Frame"] = 5.0
        self.assertEqual(grows[2]["ModelVariationAnims"][0]["Frame"], 1.0)

    def test_the_kokiri_glow_is_its_own_choice(self):
        new_rows, _ = ft.tint_rows(actor_rows(), game_rows(), "kokiri")
        her = {r["__RowId"]: r for r in new_rows}["CoopFairy_Saria"]
        self.assertEqual(her["ELinkUserName"], "Npc_Fairy")
        self.assertEqual(her["SLinkUserName"], "Dm_Npc_Navi")      # her sounds stay the co-op fairy's
        self.assertEqual(ft.glow_from(""), "navi")
        self.assertEqual(ft.glow_from("kokiri"), "kokiri")
        with self.assertRaises(ft.TintError):
            ft.glow_from("green")

    def test_refused_when_the_game_files_do_not_fit(self):
        rows, grows = actor_rows(), game_rows()
        del rows[2]["ModelVariationFmabFrame"]
        with self.assertRaises(ft.TintError):
            ft.tint_rows(rows, grows)
        rows = actor_rows()
        rows[2]["ModelVariationFmabName"] = "Another"
        with self.assertRaises(ft.TintError):
            ft.tint_rows(rows, grows)
        rows = actor_rows()
        grows[2].pop("ModelVariationAnims")
        with self.assertRaises(ft.TintError):
            ft.tint_rows(rows, grows)
        with self.assertRaises(ft.TintError):
            ft.tint_rows([r for r in actor_rows() if r["__RowId"] != "CoopFairy_Saria"], game_rows())
        with self.assertRaises(ft.TintError):
            ft.tint_rows(actor_rows(), [r for r in game_rows() if r["__RowId"] != "Npc_Fairy_Saria"])

    def test_rows_differ_only_in_sees_another_rows_change(self):
        rows = actor_rows()
        other = copy.deepcopy(rows)
        other[0]["ELinkUserName"] = "Npc_Fairy"     # Navi's row changed
        self.assertFalse(ft.rows_differ_only_in(rows, other))
        self.assertFalse(ft.rows_differ_only_in(rows, rows[:-1]))
        self.assertTrue(ft.rows_differ_only_in(rows, copy.deepcopy(rows)))

    def test_the_kokiri_glow_members_go_into_her_pack(self):
        files = {"Component/ELink/Dm_Npc_Navi.engine__component__ELinkParam.bgyml": b"navi"}
        doc = {"Components": {"ELinkRef": "?Component/ELink/Dm_Npc_Navi.engine__component__ELinkParam.bgyml",
                              "XLinkRef": "?Component/XLink/Npc_Navi.engine__component__XLinkParam.bgyml",
                              "ModelInfoRef": "?Component/ModelInfo/CoopFairy_Saria.engine__component__ModelInfo.bgyml"}}
        kokiri = {"Component/ELink/Npc_Fairy.engine__component__ELinkParam.bgyml": b"E",
                  "Component/XLink/Fairy.engine__component__XLinkParam.bgyml": b"X",
                  "Component/SLink/Npc_Fairy_Saria.engine__component__SLinkParam.bgyml": b"S"}
        taken = ft.kokiri_glow_members(files, doc, kokiri)
        self.assertEqual(len(taken), 2)
        self.assertEqual(doc["Components"]["ELinkRef"], "?Component/ELink/Npc_Fairy.engine__component__ELinkParam.bgyml")
        self.assertEqual(doc["Components"]["XLinkRef"], "?Component/XLink/Fairy.engine__component__XLinkParam.bgyml")
        self.assertEqual(files["Component/ELink/Npc_Fairy.engine__component__ELinkParam.bgyml"], b"E")
        self.assertEqual(files["Component/ELink/Dm_Npc_Navi.engine__component__ELinkParam.bgyml"], b"navi")
        self.assertNotIn("Component/SLink/Npc_Fairy_Saria.engine__component__SLinkParam.bgyml", files)
        self.assertEqual(doc["Components"]["ModelInfoRef"],
                         "?Component/ModelInfo/CoopFairy_Saria.engine__component__ModelInfo.bgyml")
        with self.assertRaises(ft.TintError):
            ft.kokiri_glow_members({}, {}, {})

    def test_the_kokiri_model_is_its_own_choice(self):
        rows, grows = actor_rows(), game_rows()
        self.assertEqual(ft.model_from(""), "dm")
        self.assertEqual(ft.model_from("npc"), "npc")
        with self.assertRaises(ft.TintError):
            ft.model_from("big")
        # As before: the cutscene model stays.
        new_rows, _ = ft.tint_rows(rows, grows)
        self.assertEqual({r["__RowId"]: r for r in new_rows}["CoopFairy_Saria"]["FmdbName"], "Dm_Npc_Navi")
        # "npc": the model the game's own Kokiri fairy shows, whose body the colour animation reaches.
        new_rows, new_grows = ft.tint_rows(rows, grows, "navi", "npc")
        her = {r["__RowId"]: r for r in new_rows}["CoopFairy_Saria"]
        self.assertEqual(her["FmdbName"], "Npc_Navi")
        self.assertEqual(her["ModelProjectName"], "Npc_Navi")
        self.assertEqual(her["ModelVariationFmabFrame"], 1.0)
        self.assertEqual(her["ELinkUserName"], "Dm_Npc_Navi")       # (the glow is its own choice)
        self.assertEqual(her["InstanceHeapSize"], 6291456)
        # Nothing of Navi's, the cutscene Navi's or the Kokiri fairy's own rows changes, and the input is not edited.
        self.assertTrue(ft.rows_differ_only_in(rows, new_rows))
        self.assertTrue(ft.rows_differ_only_in(grows, new_grows))
        self.assertEqual(rows, actor_rows())
        for a, b in zip(rows, new_rows):
            if a["__RowId"] != "CoopFairy_Saria":
                self.assertIs(a, b)

    def test_the_kokiri_model_is_refused_when_the_rows_do_not_fit(self):
        rows = actor_rows()
        by = {r["__RowId"]: r for r in rows}
        other_project = dict(by["CoopFairy_Saria"], ModelProjectName="Npc_Other")
        with self.assertRaises(ft.TintError):
            ft.tint_actor_row(other_project, by["Npc_Fairy_Saria"], "navi", "npc")
        no_name = {k: v for k, v in by["Npc_Fairy_Saria"].items() if k != "FmdbName"}
        with self.assertRaises(ft.TintError):
            ft.tint_actor_row(by["CoopFairy_Saria"], no_name, "navi", "npc")
        # "dm" does not ask for either.
        self.assertEqual(ft.tint_actor_row(other_project, no_name)["FmdbName"], "Dm_Npc_Navi")

    def test_the_kokiri_model_goes_into_her_packs_own_model_info_only(self):
        from puppet_pack import byml
        own = "Component/ModelInfo/CoopFairy_Saria.engine__component__ModelInfo.bgyml"
        base = "Component/ModelInfo/Dm_Npc_Navi.engine__component__ModelInfo.bgyml"
        info = {"FmdbName": "Dm_Npc_Navi", "ModelProjectName": "Npc_Navi",
                "ModelVariationAnims": [{"Fmab": FMAB, "Frame": 1.0, "IsPlay": True}]}
        files = {own: byml.dumps(info), base: byml.dumps(dict(info, ModelVariationAnims=[{"Fmab": FMAB}])),
                 "Component/ELink/Dm_Npc_Navi.engine__component__ELinkParam.bgyml": b"navi"}
        before = dict(files)
        doc = {"Components": {"ModelInfoRef": "?" + own}}
        self.assertEqual(ft.npc_model_members(files, doc, "Npc_Navi"), own)
        got = byml.loads(files[own])
        self.assertEqual(got["FmdbName"], "Npc_Navi")
        self.assertEqual(got["ModelProjectName"], "Npc_Navi")
        self.assertEqual(got["ModelVariationAnims"], info["ModelVariationAnims"])
        for name in files:
            if name != own:
                self.assertEqual(files[name], before[name])
        self.assertEqual(doc, {"Components": {"ModelInfoRef": "?" + own}})
        # A pack whose actor param names another actor's ModelInfo (the cutscene Navi's own) is not edited.
        with self.assertRaises(ft.TintError):
            ft.npc_model_members(dict(before), {"Components": {"ModelInfoRef": "?" + base}}, "Npc_Navi")
        with self.assertRaises(ft.TintError):
            ft.npc_model_members({}, {}, "Npc_Navi")


if __name__ == "__main__":
    unittest.main()
