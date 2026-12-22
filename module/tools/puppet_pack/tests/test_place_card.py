"""Tests for puppet_pack.place_card (player 2's copy of the place-name card: font and line art). Credit: ChaoticSPARTAN1."""
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from puppet_pack import hud, place_card, sarc  # noqa: E402
from test_hud import bc4, make_bntx, obfuscate_font, swizzle  # noqa: E402

W, H = 280, 64   # a line picture's size, in whole 4 x 4 blocks (the game's is 277 x 64)


def line_texture(name):
    blocks = (W // 4) * (H // 4)
    data = swizzle(b"".join(bc4(255, 255, [0] * 16) for _ in range(blocks)), (W // 4) * 8, H // 4, 0)
    return (name, 0x1D01, W, H, 0, data, (2, 2, 2, 2))


class PlaceCardTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="place-card-test-")
        self.romfs = os.path.join(self.tmp, "romfs")
        self.out = os.path.join(self.tmp, "out")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def write(self, rel, data):
        p = os.path.join(self.romfs, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)

    def make_game(self, lines=True, font=True):
        self.write("Pack/ZsDic.pack.zs", sarc.write({}))
        if font:
            self.write(f"{hud.FONT_DIR}/{place_card.PLACE_FONT[1]}.Nin_Ounce_NVN2.bfotf.zs",
                       obfuscate_font(b"OTTO" + b"deco"))
        tex = [line_texture(n) for pair in place_card.LINES.values() for n in pair] if lines else []
        tex.append(line_texture("Other_00"))
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs", make_bntx(tex))

    def test_writes_the_font_and_every_line_part(self):
        self.make_game()
        made = place_card.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made, place_card.files())
        with open(os.path.join(self.out, "font-place.otf"), "rb") as f:
            self.assertEqual(f.read(), b"OTTO" + b"deco")
        for name in made[1:]:
            self.assertTrue(os.path.getsize(os.path.join(self.out, name)) > 40, name)

    def test_the_parts_are_cut_at_the_flourish(self):
        self.make_game()
        place_card.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        import struct
        for part, width in (("bar", place_card.SPLIT_X), ("end", W - place_card.SPLIT_X)):
            with open(os.path.join(self.out, f"place-line-0-{part}.png"), "rb") as f:
                head = f.read(24)
            self.assertEqual(struct.unpack(">II", head[16:24]), (width, H))

    def test_everything_is_optional(self):
        self.make_game(lines=False, font=False)
        said = []
        made = place_card.build(hud.DirReader(self.romfs), self.out, log=said.append)
        self.assertEqual(made, [])
        self.assertTrue(any("no font" in s for s in said))
        self.assertTrue(any("left out" in s for s in said))

    def test_no_layout_pictures_at_all_is_no_error(self):
        self.write("Pack/ZsDic.pack.zs", sarc.write({}))
        made = place_card.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made, [])

    def test_split_takes_both_sides(self):
        rgba = bytes(range(4 * 5 * 2))  # 5 x 2
        (left, lw), (right, rw) = place_card.split(rgba, 5, 2, 3)
        self.assertEqual((lw, rw), (3, 2))
        self.assertEqual(left, rgba[0:12] + rgba[20:32])
        self.assertEqual(right, rgba[12:20] + rgba[32:40])
        self.assertEqual(place_card.split(rgba, 5, 2, 9)[1][1], 0)

    def test_the_file_list_matches_the_module(self):
        # (coop_local_place_card_draw.h asks for these names)
        self.assertIn("place-line-0-bar.png", place_card.files())
        self.assertIn("place-line-1-sh-end.png", place_card.files())
        self.assertEqual(place_card.PLACE_FONT[0], "font-place.otf")
        self.assertEqual(place_card.SPLIT_X, 185)

    def test_hud_build_includes_the_card(self):
        self.make_game()
        # (hud.build's own needs: its fonts, hearts and place names)
        for font in hud.FONTS.values():
            self.write(f"{hud.FONT_DIR}/{font}.Nin_Ounce_NVN2.bfotf.zs", obfuscate_font(b"OTTO" + font.encode()))
        full = swizzle(b"".join(bc4(255, 255, [0] * 16) for _ in range(4)), 16, 2, 0)
        tex = [(n, 0x1D01, 8, 8, 0, full, (2, 2, 2, 2)) for n in hud.TEXTURES]
        tex += [line_texture(n) for pair in place_card.LINES.values() for n in pair]
        self.write("UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs", make_bntx(tex))
        from test_hud import make_msbt
        self.write("Mals/USen.Product.110.sarc.zs", sarc.write({hud.LOCATIONS: make_msbt({"FieldA": "Field A"})}))
        made = hud.build(hud.DirReader(self.romfs), self.out, log=lambda *_: None)
        self.assertEqual(made["place_card"], place_card.files())
        self.assertEqual(made["hearts"], [f"heart-{q}.png" for q in range(5)])


if __name__ == "__main__":
    unittest.main()
