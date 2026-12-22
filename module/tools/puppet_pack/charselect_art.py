"""The character selector's pictures, made from the player's own game files (Coop/PLAN-local-splitscreen.md,
"Character selector"; hookshot/src/coop_charselect_live.cpp).

    python -m puppet_pack.charselect_art --romfs <.nup or extracted romfs> --out <coop_hud folder>

Writes into `<out>/charselect/` (beside the HUD pack's font and hearts, outside `romfs/`, so the game never sees it):
  panel.png      the game's menu panel (MenuBgB_00), a grey mask the module tints
  window.png     the game's system message window (MessageWindowSystemBase_00): the heading strip
  cursor.png     the game's option cursor line (OptionBtnCursorLine_00): the chosen row
  arrow.png      the game's menu arrow (MenuArrow_00): beside a value that Left and Right change
  key-a.png, key-b.png   the game's A and B key letters (KeyTexFontA_00, KeyTexFontB_00)
  badge.png      the game's small number plate (NumBaseAutoSave_00): the "Co-op" badge on the title
  link.png       the Kokiri Tunic's icon (UI/Tex/Icon Obj_Armor_Child_Normal): Link, recoloured by the module
  saria.png      the Fairy Ocarina's icon (Item_Ocarina_Fairy): Saria's own
  charselect.json  what was made

Every picture is optional for the module: a missing one is drawn plainly in the game's colours (and logged).
Nothing from the game is in this tool or in git. It writes nothing but these files: never the puppet pack's romfs.
"""
import argparse
import json
import os
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import hud, nup, texture, zs  # noqa: E402

OUT_DIR = "charselect"
FORMAT = 1
COMMON = "UI/Layout2Archive/Common.Product.*.bntx.zs"
ICONS = "UI/Tex/Icon/{}.bntx.zs"
# out file -> the game's texture in Common's bntx
COMMON_PICTURES = {
    "panel.png": "MenuBgB_00",
    "window.png": "MessageWindowSystemBase_00",
    "cursor.png": "OptionBtnCursorLine_00",
    "arrow.png": "MenuArrow_00",
    "key-a.png": "KeyTexFontA_00",
    "key-b.png": "KeyTexFontB_00",
    "badge.png": "NumBaseAutoSave_00",
}
# out file -> the icon's file (and texture) name in UI/Tex/Icon
ICON_PICTURES = {
    "link.png": "Obj_Armor_Child_Normal",
    "saria.png": "Item_Ocarina_Fairy",
}


def _decode_one(raw, wanted=None):
    """{name: (w, h, rgba)} of a bntx's textures (only `wanted` when given) that texture.decode reads."""
    out = {}
    for name, tex in texture.read_bntx(raw, wanted).items():
        try:
            out[name] = (tex.width, tex.height, texture.decode(tex))
        except texture.TextureError:
            continue
    return out


def make(read, glob, log=print):
    """{file name: png bytes} and the list of pictures that could not be made. `read(rel)` gives a file's bytes
    unpacked, `glob(pattern)` the romfs paths that match."""
    files, missing = {}, []
    common = glob(COMMON)
    pics = _decode_one(read(common[-1]), set(COMMON_PICTURES.values())) if common else {}
    for out, name in COMMON_PICTURES.items():
        if name in pics:
            w, h, rgba = pics[name]
            files[out] = texture.png(w, h, rgba)
        else:
            missing.append(out)
    for out, icon in ICON_PICTURES.items():
        hits = glob(ICONS.format(icon))
        got = _decode_one(read(hits[-1])) if hits else {}
        # (an icon file holds the icon under its own name; else its first texture)
        pick = got.get(icon) or (next(iter(got.values())) if got else None)
        if pick:
            w, h, rgba = pick
            files[out] = texture.png(w, h, rgba)
        else:
            missing.append(out)
    if missing:
        log("character selector: not made from this game (drawn plainly): " + ", ".join(missing))
    return files, missing


def build(reader, out_dir, log=print):
    dicts = zs.Dicts(reader.read("Pack/ZsDic.pack.zs"))

    def read(rel):
        return zs.maybe_decompress(dicts, reader.read(rel))

    files, missing = make(read, reader.glob, log)
    folder = os.path.join(out_dir, OUT_DIR)
    os.makedirs(folder, exist_ok=True)
    for name, data in files.items():
        hud._write(os.path.join(folder, name), data)
    made = {"format": FORMAT, "pictures": sorted(files), "missing": sorted(missing)}
    hud._write(os.path.join(folder, "charselect.json"), json.dumps(made, indent=1).encode("utf-8"))
    log(f"character selector: {len(files)} pictures in {folder}")
    return made


def build_any(romfs, out_dir, log=print):
    if os.path.isfile(romfs) and nup.is_nup(romfs):
        with nup.Nup(romfs) as n:
            return build(hud.NupReader(n), out_dir, log)
    return build(hud.DirReader(romfs), out_dir, log)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--romfs", required=True, help="the game's .nup file, or its extracted romfs folder")
    ap.add_argument("--out", required=True, help="the coop_hud folder (charselect/ is made in it)")
    a = ap.parse_args(argv)
    try:
        build_any(a.romfs, a.out)
    except (texture.TextureError, nup.NupError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
