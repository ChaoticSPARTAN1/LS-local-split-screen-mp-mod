"""Tests for the cross-age gear layer (crossage.py). Synthetic data only: no game files. Credit: ChaoticSPARTAN1.

    python -m unittest puppet_pack.tests.test_crossage     (from tools/)
"""
import copy
import json
import os
import random
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import byml, crossage as ca, rstb, sarc  # noqa: E402

try:
    import zstandard
except ImportError:  # pragma: no cover - depends on the Python at hand
    zstandard = None


def entry(actor, adult=None, child=None):
    e = {"ActorShort": actor}
    if adult is not None:
        e["IsUsableAdult"] = adult
    if child is not None:
        e["IsUsableChild"] = child
    return e


def make_table():
    """Shaped as the game's pouch table: a missing flag is "no"."""
    return {
        "AutoRotateDegree": 1.5,
        "EquipmentArray": [
            {"Actor": [entry("Weapon_Sword_Biggoron", True), entry("Weapon_Sword_Giant", True),
                       entry("Weapon_Sword_BrokenGiant", True)], "BtnName": "Pa_Epuipment_00"},
            {"Actor": [entry("Weapon_Sword_Master", True)], "BtnName": "Pa_Epuipment_01"},
            {"Actor": [entry("Weapon_Sword_Kokiri", False, True)], "BtnName": "Pa_Epuipment_02"},
            {"Actor": [entry("Weapon_Shield_Mirror", True, False)], "BtnName": "Pa_Epuipment_03"},
            {"Actor": [entry("Weapon_Shield_Hylian", True, True)], "BtnName": "Pa_Epuipment_04"},
            {"Actor": [entry("Weapon_Shield_Deku", False, True)], "BtnName": "Pa_Epuipment_05"},
            {"Actor": [entry("Armor_Adult_Goron", True)], "BtnName": "Pa_Epuipment_07"},
            {"Actor": [entry("Armor_Child_Mask_Bunny", True, True), entry("Armor_Child_Mask_Truth", True, True)],
             "BtnName": "Pa_HeadEquip_02"},
            {"Actor": [entry("Armor_Adult_HeavyBoot", True)], "BtnName": "Pa_FootEquip_01"},
        ],
        "ItemArray": [],
    }


def flags(table):
    return {e["ActorShort"]: (e.get("IsUsableAdult") is True, e.get("IsUsableChild") is True)
            for row in table["EquipmentArray"] for e in row["Actor"]}


class TableTest(unittest.TestCase):
    def test_the_four_flags_and_nothing_else(self):
        t = make_table()
        before = flags(t)
        changed = ca.edit_table(t)
        self.assertEqual(sorted(changed), sorted(ca.FLAGS))
        after = flags(t)
        self.assertEqual(after["Weapon_Sword_Master"], (True, True))
        self.assertEqual(after["Weapon_Sword_Kokiri"], (True, True))
        self.assertEqual(after["Weapon_Shield_Mirror"], (True, True))
        self.assertEqual(after["Weapon_Shield_Deku"], (True, True))
        for actor in before:
            if actor not in dict(ca.FLAGS):
                self.assertEqual(after[actor], before[actor], actor)
        # the two-handed swords stay adult only, the tunic and the boots too
        self.assertEqual(after["Weapon_Sword_Biggoron"], (True, False))
        self.assertEqual(after["Armor_Adult_Goron"], (True, False))
        self.assertEqual(after["Armor_Adult_HeavyBoot"], (True, False))
        self.assertEqual(t["AutoRotateDegree"], 1.5)

    def test_twice_changes_nothing_more(self):
        t = make_table()
        ca.edit_table(t)
        again = copy.deepcopy(t)
        self.assertEqual(ca.edit_table(again), [])
        self.assertEqual(again, t)

    def test_two_handed_only_when_asked(self):
        t = make_table()
        changed = ca.edit_table(t, two_handed=True)
        self.assertEqual(len(changed), 7)
        self.assertEqual(flags(t)["Weapon_Sword_Giant"], (True, True))

    def test_another_game_is_refused(self):
        t = make_table()
        del t["EquipmentArray"][1]
        with self.assertRaises(ca.CrossAgeError):
            ca.edit_table(t)
        with self.assertRaises(ca.CrossAgeError):
            ca.edit_table({"ItemArray": []})

    def test_usable_lists_swords_shields_masks_only(self):
        t = make_table()
        u = ca.usable(t)
        self.assertNotIn("Armor_Adult_Goron", u)
        self.assertNotIn("Armor_Adult_HeavyBoot", u)
        self.assertEqual(u["Weapon_Sword_Kokiri"], {"Child"})
        self.assertEqual(u["Armor_Child_Mask_Bunny"], {"Adult", "Child"})
        ca.edit_table(t)
        self.assertEqual(ca.usable(t)["Weapon_Sword_Kokiri"], {"Adult", "Child"})

    def test_table_survives_the_writer(self):
        t = make_table()
        ca.edit_table(t)
        self.assertEqual(byml.loads(byml.dumps(t)), t)


class EquipmentActorTest(unittest.TestCase):
    def setUp(self):
        t = make_table()
        ca.edit_table(t)
        self.need = ca.usable(t)

    def test_kokiri_sword_gets_the_adult_entry(self):
        p = ca.actor_param_path("Weapon_Sword_Kokiri")
        doc = {"Child": p}
        self.assertEqual(ca.edit_equipment_actor(doc, self.need), ["Adult"])
        self.assertEqual(doc, {"Child": p, "Adult": p})
        self.assertEqual(ca.edit_equipment_actor(doc, self.need), [])

    def test_a_mask_gets_the_adult_entry_with_the_same_piece(self):
        p = ca.actor_param_path("Armor_Child_Mask_Bunny")
        doc = {"Child": p}
        ca.edit_equipment_actor(doc, self.need)
        self.assertEqual(doc["Adult"], p)

    def test_an_item_with_both_entries_is_left_alone(self):
        p = ca.actor_param_path("Weapon_Shield_Mirror")
        doc = {"Adult": p, "Child": p}
        self.assertEqual(ca.edit_equipment_actor(doc, self.need), [])

    def test_an_entry_of_another_age_is_never_replaced(self):
        # (the tunic: the child's entry is another actor; not one of our kinds, and never overwritten)
        doc = {"Adult": ca.actor_param_path("Armor_Adult_Normal"), "Child": ca.actor_param_path("Obj_Armor_Child_Normal")}
        before = dict(doc)
        self.assertEqual(ca.edit_equipment_actor(doc, self.need), [])
        self.assertEqual(doc, before)

    def test_adult_only_pieces_get_nothing(self):
        p = ca.actor_param_path("Weapon_Sword_Biggoron")
        doc = {"Adult": p}
        self.assertEqual(ca.edit_equipment_actor(doc, self.need), [])   # not usable as a child: no Child entry
        self.assertEqual(ca.edit_equipment_actor({"Adult": ca.actor_param_path("Item_Other")}, self.need), [])
        self.assertEqual(ca.edit_equipment_actor([], self.need), [])


class RowTest(unittest.TestCase):
    def test_a_grown_file_gets_the_games_row_plus_growth_plus_margin(self):
        t = rstb.Rstb()
        t.set("a/file.bgyml", 0x2000)
        self.assertEqual(ca.grown_row(t, "a/file.bgyml", 100, 148),
                         {"path": "a/file.bgyml", "old": 0x2000, "new": 0x2000 + 48 + ca.SIZE_MARGIN})
        self.assertIsNone(ca.grown_row(t, "a/file.bgyml", 100, 100))   # not grown
        self.assertIsNone(ca.grown_row(t, "a/file.bgyml", 100, 90))
        self.assertIsNone(ca.grown_row(t, "no/row.bgyml", 100, 148))   # the game has no row: none is made


def make_dictionary():
    rng = random.Random(7)
    words = [b"Actor", b"Weapon", b"Sword", b"Shield", b"Adult", b"Child", b"Work", b"gyml", b"engine", b"param"]
    samples = [b" ".join(rng.choice(words) for _ in range(120)) for _ in range(400)]
    return zstandard.train_dictionary(2048, samples).as_bytes()


def make_romfs(root):
    """A game romfs with what the tool reads: the dictionaries, the size table, the pouch table, three item packs."""
    zsdic = sarc.write({"pack.zsdic": make_dictionary()})
    os.makedirs(os.path.join(root, "Pack", "Actor"))
    with open(os.path.join(root, "Pack", "ZsDic.pack.zs"), "wb") as f:
        f.write(zstandard.ZstdCompressor().compress(zsdic))
    from puppet_pack import zs
    dicts = zs.Dicts.from_romfs(root)
    table = rstb.Rstb()
    plain = byml.dumps(make_table())
    os.makedirs(os.path.join(root, os.path.dirname(ca.TABLE_REL)))
    with open(os.path.join(root, ca.TABLE_REL), "wb") as f:
        f.write(plain)
    table.set(ca.TABLE_REL, len(plain) + 0x300)
    items = {
        "Item_Sword_Kokiri": {"Child": ca.actor_param_path("Weapon_Sword_Kokiri")},
        "Item_Mask_Bunny": {"Child": ca.actor_param_path("Armor_Child_Mask_Bunny")},
        "Item_Shield_Mirror": {"Adult": ca.actor_param_path("Weapon_Shield_Mirror"),
                               "Child": ca.actor_param_path("Weapon_Shield_Mirror")},
    }
    for item, doc in items.items():
        member = f"{ca.EQUIP_DIR}{item}.game__actor__PlayerEquipmentActor.bgyml"
        members = {member: byml.dumps(doc), f"Actor/{item}.engine__actor__ActorParam.bgyml": byml.dumps({"x": 1})}
        pack = sarc.write(members)
        with open(os.path.join(root, "Pack", "Actor", item + ".pack.zs"), "wb") as f:
            f.write(dicts.compress(pack, "pack.zsdic"))
        table.set(f"Pack/Actor/{item}.pack", len(pack) + 0x100)
        table.set(member, len(members[member]) + 0x80)
    os.makedirs(os.path.join(root, "System", "Resource"))
    name = "ResourceSizeTable.Product.111.Test.rsizetable.zs"
    with open(os.path.join(root, "System", "Resource", name), "wb") as f:
        f.write(dicts.compress(table.dumps()))
    return dicts, table, name


@unittest.skipIf(zstandard is None, "needs the zstandard package (the build container has it)")
class LayerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.romfs = os.path.join(self.tmp.name, "romfs")
        self.layer = os.path.join(self.tmp.name, "layer")
        self.mod = os.path.join(self.tmp.name, "mod")
        self.dicts, self.table, self.table_name = make_romfs(self.romfs)
        # the mod folder: its own size table (the game's rows plus one of its own) and one file of its own
        os.makedirs(os.path.join(self.mod, "System", "Resource"))
        mod_table = rstb.Rstb.loads(self.table.dumps())
        mod_table.add_new("Pack/Actor/CoopSaria_Adult.pack", 0x5000)
        with open(os.path.join(self.mod, "System", "Resource", self.table_name), "wb") as f:
            f.write(self.dicts.compress(mod_table.dumps()))
        os.makedirs(os.path.join(self.mod, "Pack", "Actor"))
        with open(os.path.join(self.mod, "Pack", "Actor", "CoopSaria_Adult.pack.zs"), "wb") as f:
            f.write(b"ours")
        self.log = []

    def tearDown(self):
        self.tmp.cleanup()

    def tree(self, root):
        out = {}
        for d, _, names in os.walk(root):
            for n in names:
                with open(os.path.join(d, n), "rb") as f:
                    out[os.path.relpath(os.path.join(d, n), root)] = f.read()
        return out

    def mod_table(self):
        with open(os.path.join(self.mod, "System", "Resource", self.table_name), "rb") as f:
            return rstb.Rstb.loads(self.dicts.decompress(f.read()))

    def test_build_writes_only_the_layer_and_only_what_changes(self):
        game_before = self.tree(self.romfs)
        m = ca.build(self.romfs, self.layer, log=self.log.append)
        self.assertEqual(self.tree(self.romfs), game_before)           # the game is never written
        self.assertEqual(sorted(m["files"]), sorted([ca.TABLE_REL, "Pack/Actor/Item_Mask_Bunny.pack.zs",
                                                     "Pack/Actor/Item_Sword_Kokiri.pack.zs"]))
        self.assertEqual(m["items"], ["Item_Mask_Bunny", "Item_Sword_Kokiri"])   # the Mirror Shield has both
        self.assertEqual(len(m["flags"]), 4)
        self.assertFalse(m["two_handed"])
        # the layer's pouch table and packs hold the edit
        with open(os.path.join(self.layer, "romfs", ca.TABLE_REL), "rb") as f:
            t = byml.loads(f.read())
        self.assertEqual(flags(t)["Weapon_Sword_Kokiri"], (True, True))
        with open(os.path.join(self.layer, "romfs", "Pack/Actor/Item_Sword_Kokiri.pack.zs"), "rb") as f:
            members = sarc.read(self.dicts.decompress(f.read()))
        eq = byml.loads(members[ca.EQUIP_DIR + "Item_Sword_Kokiri.game__actor__PlayerEquipmentActor.bgyml"])
        p = ca.actor_param_path("Weapon_Sword_Kokiri")
        self.assertEqual(eq, {"Adult": p, "Child": p})
        self.assertEqual(byml.loads(members["Actor/Item_Sword_Kokiri.engine__actor__ActorParam.bgyml"]), {"x": 1})
        # every row is a game row, grown
        for row in m["rows"]:
            self.assertEqual(self.table.get(row["path"]), row["old"])
            self.assertGreater(row["new"], row["old"])
        self.assertTrue(any(r["path"] == "Pack/Actor/Item_Sword_Kokiri.pack" for r in m["rows"]))
        with self.assertRaises(ca.CrossAgeError):
            ca.build(self.romfs, self.layer, log=self.log.append)      # not over an old layer

    def test_install_then_remove_leaves_the_mod_folder_as_it_was(self):
        ca.build(self.romfs, self.layer, log=self.log.append)
        before = self.tree(self.mod)
        rows_before = self.mod_table()
        self.assertIsNone(ca.status(self.mod))
        done = ca.install(self.romfs, self.layer, self.mod, log=self.log.append)
        self.assertIsNotNone(ca.status(self.mod))
        now = self.tree(self.mod)
        self.assertEqual(now["Pack/Actor/CoopSaria_Adult.pack.zs"], b"ours")
        self.assertIn(ca.TABLE_REL, now)
        t = self.mod_table()
        self.assertEqual(t.get("Pack/Actor/CoopSaria_Adult.pack"), 0x5000)          # the mod's own row kept
        for row in done["rows"]:
            self.assertEqual(t.get(row["path"]), row["set"])
            self.assertGreater(row["set"], row["was"])
        with self.assertRaises(ca.CrossAgeError):
            ca.install(self.romfs, self.layer, self.mod, log=self.log.append)       # not twice
        self.assertEqual(ca.remove(self.romfs, self.mod, log=self.log.append), [])
        after = self.tree(self.mod)
        self.assertEqual(sorted(after), sorted(before))
        self.assertEqual(self.mod_table().by_crc, rows_before.by_crc)
        self.assertEqual(self.mod_table().by_name, rows_before.by_name)
        self.assertIsNone(ca.remove(self.romfs, self.mod, log=self.log.append))     # off already: nothing

    def test_install_never_replaces_a_file_the_mod_folder_has(self):
        ca.build(self.romfs, self.layer, log=self.log.append)
        with open(os.path.join(self.mod, "Pack", "Actor", "Item_Sword_Kokiri.pack.zs"), "wb") as f:
            f.write(b"someone else's")
        before = self.tree(self.mod)
        with self.assertRaises(ca.CrossAgeError):
            ca.install(self.romfs, self.layer, self.mod, log=self.log.append)
        self.assertEqual(self.tree(self.mod), before)

    def test_remove_keeps_a_file_changed_since_and_a_row_changed_since(self):
        ca.build(self.romfs, self.layer, log=self.log.append)
        done = ca.install(self.romfs, self.layer, self.mod, log=self.log.append)
        with open(os.path.join(self.mod, ca.TABLE_REL), "wb") as f:
            f.write(b"edited by hand")
        t = self.mod_table()
        row = done["rows"][0]
        t.set(row["path"], row["set"] + 0x40)          # a later tool grew it again
        with open(os.path.join(self.mod, "System", "Resource", self.table_name), "wb") as f:
            f.write(self.dicts.compress(t.dumps()))
        kept = ca.remove(self.romfs, self.mod, log=self.log.append)
        self.assertEqual(kept, [ca.TABLE_REL])
        self.assertTrue(os.path.isfile(os.path.join(self.mod, ca.TABLE_REL)))
        self.assertEqual(self.mod_table().get(row["path"]), row["set"] + 0x40)
        self.assertFalse(os.path.isfile(os.path.join(self.mod, "Pack", "Actor", "Item_Sword_Kokiri.pack.zs")))

    def test_two_handed_layer_says_so(self):
        m = ca.build(self.romfs, self.layer, two_handed=True, log=self.log.append)
        self.assertTrue(m["two_handed"])
        self.assertEqual(len(m["flags"]), 7)
        with open(os.path.join(self.layer, ca.LAYER_MARK), "rb") as f:
            self.assertEqual(json.loads(f.read())["flags"], m["flags"])


if __name__ == "__main__":
    unittest.main()
