"""Player 2's aim reticle pictures for split screen (stream rc2ui-aim; lichii/hook/coop_local_aim.h Reticle).

The game's own aim pointer (its UIPointerScreen, layout Pointer_00: N_Arrow / N_Boomerang / N_Hookshot) is drawn from
four textures of UI/Layout2Archive/Common.Product.*.bntx.zs: BowPointer_00 (a short upright bar), BowPointerTen_00
(the point) and their shadows. They go into the HUD pack's folder as aim-*.png; the bar is written a second time turned
a quarter (aim-line-h*.png), since the overlay draws pictures upright only. Nothing else is written, and no other file
of the pack is touched. Credit: ChaoticSPARTAN1.

    python3 -I -m puppet_pack.aim_art --romfs <the game's .nup or romfs folder> --out <the HUD pack folder (coop_hud)>
"""
import argparse
import os
import sys

from . import hud, nup, texture, zs

# The pack's file -> (the game's texture, turned a quarter). The names are coop_local_aim.h PicFile's.
PICTURES = {
    "aim-line-v.png": ("BowPointer_00", False),
    "aim-line-h.png": ("BowPointer_00", True),
    "aim-dot.png": ("BowPointerTen_00", False),
    "aim-line-v-sh.png": ("BowPointerSh_00", False),
    "aim-line-h-sh.png": ("BowPointerSh_00", True),
    "aim-dot-sh.png": ("BowPointerTenSh_00", False),
}


def turned(rgba, width, height):
    """The picture turned a quarter clockwise: (pixels, width, height) of the result (rows top down, 4 bytes a pixel)."""
    if len(rgba) != width * height * 4:
        raise ValueError("the picture is not width x height x 4 bytes")
    out = bytearray(len(rgba))
    for y in range(height):
        for x in range(width):
            # (x, y) goes to (height - 1 - y, x) of a height-wide picture
            o = (x * height + (height - 1 - y)) * 4
            i = (y * width + x) * 4
            out[o:o + 4] = rgba[i:i + 4]
    return bytes(out), height, width


def pictures(tex, log=print):
    """{pack file: png bytes} from decoded-on-demand textures {name: texture.Texture}. A missing texture is said and left out."""
    made = {}
    for out_name, (name, turn) in PICTURES.items():
        t = tex.get(name)
        if t is None:
            log(f"aim_art: the game's textures have no {name}: {out_name} left out")
            continue
        px, w, h = texture.decode(t), t.width, t.height
        if turn:
            px, w, h = turned(px, w, h)
        made[out_name] = texture.png(w, h, px)
    return made


def build(reader, out_dir, log=print):
    """Writes the aim pictures into out_dir (made if missing). Returns the files written."""
    dicts = zs.Dicts(reader.read("Pack/ZsDic.pack.zs"))
    data = zs.maybe_decompress(dicts, reader.read(hud._one(reader, hud.BNTX)))
    tex = texture.read_bntx(data, {name for name, _ in PICTURES.values()})
    made = pictures(tex, log)
    os.makedirs(out_dir, exist_ok=True)
    for out_name, png in made.items():
        with open(os.path.join(out_dir, out_name), "wb") as f:
            f.write(png)
    log(f"aim_art: {len(made)} of {len(PICTURES)} pictures written to {out_dir}")
    return sorted(made)


def build_any(romfs, out_dir, log=print):
    """build() from a .nup file or an extracted romfs folder."""
    if os.path.isfile(romfs) and nup.is_nup(romfs):
        with nup.Nup(romfs) as n:
            return build(hud.NupReader(n), out_dir, log)
    return build(hud.DirReader(romfs), out_dir, log)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--romfs", required=True, help="the game's .nup file, or its extracted romfs folder")
    ap.add_argument("--out", required=True, help="the HUD pack folder to write the aim-*.png into")
    a = ap.parse_args(argv)
    try:
        build_any(a.romfs, a.out)
    except (hud.HudError, texture.TextureError, nup.NupError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
