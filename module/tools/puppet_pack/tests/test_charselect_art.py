"""Tests for the character selector's pictures (charselect_art.py). Synthetic data only: no game files.

    python tools/puppet_pack/tests/test_charselect_art.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from puppet_pack import charselect_art as ca  # noqa: E402
from test_hud import bc4, make_bntx, swizzle  # noqa: E402

COMMON = "UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs"


def mask(name):
    """An 8 x 8 BC4 mask texture under `name`."""
    data = swizzle(b"".join(bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)
    return (name, 0x1D01, 8, 8, 0, data, (1, 1, 1, 2))


class FakeGame:
    def __init__(self, files):
        self.files = files

    def read(self, rel):
        return self.files[rel]

    def glob(self, pattern):
        import fnmatch
        return sorted(k for k in self.files if fnmatch.fnmatchcase(k, pattern))


class MakeTest(unittest.TestCase):
    def test_every_picture_made_from_the_game(self):
        game = FakeGame({
            COMMON: make_bntx([mask(n) for n in ca.COMMON_PICTURES.values()] + [mask("SomethingElse_00")]),
            "UI/Tex/Icon/Obj_Armor_Child_Normal.bntx.zs": make_bntx([mask("Obj_Armor_Child_Normal")]),
            "UI/Tex/Icon/Item_Ocarina_Fairy.bntx.zs": make_bntx([mask("AnotherName")]),   # (first texture taken)
        })
        logs = []
        files, missing = ca.make(game.read, game.glob, logs.append)
        self.assertEqual(missing, [])
        self.assertEqual(sorted(files), sorted(list(ca.COMMON_PICTURES) + list(ca.ICON_PICTURES)))
        for data in files.values():
            self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(logs, [])

    def test_missing_pictures_are_listed_not_fatal(self):
        game = FakeGame({COMMON: make_bntx([mask("MenuBgB_00")])})
        logs = []
        files, missing = ca.make(game.read, game.glob, logs.append)
        self.assertEqual(list(files), ["panel.png"])
        self.assertIn("saria.png", missing)
        self.assertIn("window.png", missing)
        self.assertEqual(len(logs), 1)

    def test_no_common_archive(self):
        files, missing = ca.make(FakeGame({}).read, FakeGame({}).glob, lambda s: None)
        self.assertEqual(files, {})
        self.assertEqual(len(missing), len(ca.COMMON_PICTURES) + len(ca.ICON_PICTURES))

    def test_writes_only_its_own_folder(self):
        import tempfile
        game = FakeGame({COMMON: make_bntx([mask("MenuBgB_00")]), "Pack/ZsDic.pack.zs": b""})
        with tempfile.TemporaryDirectory() as d:
            orig = ca.zs.Dicts, ca.zs.maybe_decompress
            ca.zs.Dicts = lambda raw: None
            ca.zs.maybe_decompress = lambda dicts, raw: raw
            try:
                made = ca.build(game, d, log=lambda s: None)
            finally:
                ca.zs.Dicts, ca.zs.maybe_decompress = orig
            self.assertEqual(os.listdir(d), [ca.OUT_DIR])
            self.assertEqual(sorted(os.listdir(os.path.join(d, ca.OUT_DIR))), ["charselect.json", "panel.png"])
            self.assertEqual(made["pictures"], ["panel.png"])


if __name__ == "__main__":
    unittest.main()
