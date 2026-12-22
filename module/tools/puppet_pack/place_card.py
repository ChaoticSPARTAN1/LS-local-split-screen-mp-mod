"""Split screen: the font and line art of player 2's copy of the game's place-name card, from the player's own game
files (lichii/hook/coop_local_place_card.h). Credit: ChaoticSPARTAN1.

    python -m puppet_pack.place_card --romfs <.nup or extracted romfs> --out <folder>

hud.py's build() calls art() too, so a new HUD pack has them. Run alone, it writes only these files (into a scratch
folder, to be copied into the HUD pack's coop_hud/ folder). Each file is optional: the module draws the words in the
HUD font without font-place.otf, and the words alone without the line pictures.

Writes:
  font-place.otf                       the card's font (Font2/ZeldaGlyphDeco.buif: Nin-ZeldaGlyphs-v3-Deco)
  place-line-0-bar.png, -0-end.png     the field card's line (LocationDecoLine_00): the bar, stretched to the words,
                                       and the flourish at its right end
  place-line-0-sh-bar.png, -sh-end.png its shadow (LocationDecoLineSh_00)
  place-line-1-...                     the same for a dungeon (LocationDecoLine_01, LocationDecoLineSh_01)

Nothing from the game is in this tool or in git.
"""
import argparse
import os
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import hud, nup, texture, zs  # noqa: E402

PLACE_FONT = ("font-place.otf", "Nin-ZeldaGlyphs-v3-Deco")
# region -> (the line, its shadow); 0 field, 1 dungeon (coop_local_place_card.h RegionOf)
LINES = {0: ("LocationDecoLine_00", "LocationDecoLineSh_00"), 1: ("LocationDecoLine_01", "LocationDecoLineSh_01")}
SPLIT_X = 185   # the flourish starts here (coop_local_place_card.h kLineSplit)


def files():
    """Every file art() may write, in its order."""
    out = [PLACE_FONT[0]]
    for region in sorted(LINES):
        for sh in ("", "-sh"):
            out += [f"place-line-{region}{sh}-bar.png", f"place-line-{region}{sh}-end.png"]
    return out


def split(rgba, w, h, x):
    """A w x h RGBA picture cut at column x: (left, left width), (right, right width)."""
    x = max(0, min(x, w))
    return hud.crop(rgba, w, h, 0, x), hud.crop(rgba, w, h, x, w - x)


def art(read, reader, out_dir, log=print):
    """Writes the card's font and line pictures into out_dir. Never raises for a missing or unreadable game file (it is
    logged and left out). Returns the files written."""
    made = []
    os.makedirs(out_dir, exist_ok=True)
    out_name, font = PLACE_FONT
    try:
        rel = hud._one(reader, f"{hud.FONT_DIR}/{font}.*.bf?tf.zs")
        hud._write(os.path.join(out_dir, out_name), hud.deobfuscate_font(read(rel)))
        made.append(out_name)
    except (hud.HudError, OSError, KeyError, ValueError, nup.NupError) as e:
        log(f"co-op HUD: place card: no font ({e})")
    names = {n for pair in LINES.values() for n in pair}
    try:
        tex = texture.read_bntx(read(hud._one(reader, hud.BNTX)), names)
    except (hud.HudError, texture.TextureError, OSError, KeyError, ValueError, nup.NupError) as e:
        log(f"co-op HUD: place card: no line pictures ({e})")
        tex = {}
    for region in sorted(LINES):
        for sh, name in zip(("", "-sh"), LINES[region]):
            t = tex.get(name)
            if t is None:
                continue
            (bar, bw), (end, ew) = split(texture.decode(t), t.width, t.height, SPLIT_X)
            if bw <= 0 or ew <= 0:
                continue
            for part, px, w in (("bar", bar, bw), ("end", end, ew)):
                fn = f"place-line-{region}{sh}-{part}.png"
                hud._write(os.path.join(out_dir, fn), texture.png(w, t.height, px))
                made.append(fn)
    missing = [f for f in files() if f not in made]
    if missing:
        log(f"co-op HUD: place card: no {', '.join(missing)} (left out)")
    return made


def build(reader, out_dir, log=print):
    dicts = zs.Dicts(reader.read("Pack/ZsDic.pack.zs"))
    return art(lambda rel: zs.maybe_decompress(dicts, reader.read(rel)), reader, out_dir, log)


def build_any(romfs, out_dir, log=print):
    """build() from a .nup file or an extracted romfs folder."""
    if os.path.isfile(romfs) and nup.is_nup(romfs):
        with nup.Nup(romfs) as n:
            return build(hud.NupReader(n), out_dir, log)
    return build(hud.DirReader(romfs), out_dir, log)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--romfs", required=True, help="the game's .nup file, or its extracted romfs folder")
    ap.add_argument("--out", required=True, help="the folder to write (made if missing)")
    a = ap.parse_args(argv)
    try:
        made = build_any(a.romfs, a.out)
    except (hud.HudError, texture.TextureError, nup.NupError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    print(f"place card: {len(made)} files in {a.out}: {', '.join(made)}")
    return 0 if made else 1


if __name__ == "__main__":
    sys.exit(main())
