"""Split screen, a local Saria's own Ocarina (lichii/hook/coop_local_ocarina_staff.h): its pictures for the co-op HUD
pack, made from the player's own game files. Credit: ChaoticSPARTAN1 (stream rc2-auto-21).

    python -m puppet_pack.hud_ocarina --romfs <.nup or extracted romfs> --out <the pack's coop_hud folder>

Writes into <out>/ocarina/ (each optional: a missing one is logged and left out; the module then draws a plain look):
  staff.png                 the Ocarina screen's parchment (OcarinaBgLarge_01, layout Ocarina_00 P_OcarinaBG_00)
  key-l.png key-r.png key-a.png key-y.png key-x.png key-b.png
                            the note buttons (OcarinaButton<X>_00, layout PaOcarinaSingleNote_00)
  shadow.png                the round note button's shadow (OcarinaButtonSh_00)
  bar.png                   the prompt strip's own picture (CtrlGuideBG_00, layout Ocarina_00 W_Bg_00)
  key-dpad-left.png key-dpad-up.png key-dpad-right.png key-dpad-down.png
                            the d-pad key of her prompt: the HUD's own cross (DoCommandCrossBase_A_00 and _B_00, each
                            with three arms, laid over each other) with that one arm lit and the rest dimmed
It runs by itself (hud.py is not changed): the pack's other files stay as they are.

Nothing from the game is in this tool or in git: every picture comes from the files given.
"""
import argparse
import os
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import hud, nup, texture, zs  # noqa: E402

OUT_DIR = "ocarina"
# Out name -> the HUD's picture (UI/Layout2Archive/Common...bntx.zs).
TEXTURES = {"staff.png": "OcarinaBgLarge_01", "key-l.png": "OcarinaButtonL_00", "key-r.png": "OcarinaButtonR_00",
            "key-a.png": "OcarinaButtonA_00", "key-y.png": "OcarinaButtonY_00", "key-x.png": "OcarinaButtonX_00",
            "key-b.png": "OcarinaButtonB_00", "shadow.png": "OcarinaButtonSh_00", "bar.png": "CtrlGuideBG_00"}
# The HUD's cross, in two pictures of three arms each; together they are the whole cross.
CROSS = ("DoCommandCrossBase_A_00", "DoCommandCrossBase_B_00")
CROSS_FILES = {"left": "key-dpad-left.png", "up": "key-dpad-up.png", "right": "key-dpad-right.png",
               "down": "key-dpad-down.png"}
CROSS_DIM = 96  # the grey of the three arms that are not lit (the lit one is white)
CROSS_HUB = 0.06  # the middle (a fraction of the side) that no arm lights


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def cross_key(width, height, layers, arm):
    """The d-pad key with one arm lit: `layers` are RGBA pictures of the cross (same size), laid over each other by
    their alpha; the arm named (left, up, right, down) is white, the rest CROSS_DIM grey. Returns RGBA bytes."""
    out = bytearray(width * height * 4)
    for y in range(height):
        v = (y + 0.5) / height
        for x in range(width):
            u = (x + 0.5) / width
            i = (y * width + x) * 4
            alpha = max(layer[i + 3] for layer in layers)
            if alpha == 0:
                continue
            # (an arm: its quarter between the two diagonals, out of the hub, so the arm's whole round end is lit;
            # a straight cut at 40 % left a lit half circle next to a dim one)
            dx, dy = u - 0.5, v - 0.5
            hub = dx * dx + dy * dy < CROSS_HUB * CROSS_HUB
            lit = not hub and {"left": -dx >= abs(dy), "right": dx >= abs(dy), "up": -dy > abs(dx),
                               "down": dy > abs(dx)}[arm]
            c = 255 if lit else CROSS_DIM
            out[i] = out[i + 1] = out[i + 2] = c
            out[i + 3] = alpha
    return bytes(out)


def ocarina_art(tex, out_dir, log=print):
    """The pictures from `tex` (name -> texture, the HUD's pictures) into out_dir/ocarina. Returns the files written."""
    folder = os.path.join(out_dir, OUT_DIR)
    os.makedirs(folder, exist_ok=True)
    made = []
    for out_name, name in TEXTURES.items():
        if name not in tex:
            continue
        t = tex[name]
        _write(os.path.join(folder, out_name), texture.png(t.width, t.height, texture.decode(t)))
        made.append(f"{OUT_DIR}/{out_name}")
    cross = [tex[n] for n in CROSS if n in tex]
    if len(cross) == len(CROSS) and len({(t.width, t.height) for t in cross}) == 1:
        layers = [texture.decode(t) for t in cross]
        for arm, out_name in CROSS_FILES.items():
            _write(os.path.join(folder, out_name),
                   texture.png(cross[0].width, cross[0].height, cross_key(cross[0].width, cross[0].height, layers, arm)))
            made.append(f"{OUT_DIR}/{out_name}")
    else:
        log(f"co-op HUD: her own Ocarina has no d-pad key ({', '.join(CROSS)} not both there, or not one size): "
            "a plain look for it")
    missing = [n for n in TEXTURES if f"{OUT_DIR}/{n}" not in made]
    if missing:
        log(f"co-op HUD: her own Ocarina has no {', '.join(missing)} (left out: a plain look for them)")
    return made


def build(reader, out_dir, log=print):
    dicts = zs.Dicts(reader.read("Pack/ZsDic.pack.zs"))
    data = zs.maybe_decompress(dicts, reader.read(hud._one(reader, hud.BNTX)))
    made = ocarina_art(texture.read_bntx(data, set(TEXTURES.values()) | set(CROSS)), out_dir, log)
    log(f"co-op HUD: her own Ocarina: {len(made)} of {len(TEXTURES) + len(CROSS_FILES)} pictures in "
        f"{os.path.join(out_dir, OUT_DIR)}")
    return made


def build_any(romfs, out_dir, log=print):
    """build() from a .nup file or an extracted romfs folder."""
    if os.path.isfile(romfs) and nup.is_nup(romfs):
        with nup.Nup(romfs) as n:
            return build(hud.NupReader(n), out_dir, log)
    return build(hud.DirReader(romfs), out_dir, log)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--romfs", required=True, help="the game: a .nup file or an extracted romfs folder")
    ap.add_argument("--out", required=True, help="the HUD pack's folder (coop_hud); ocarina/ is made in it")
    a = ap.parse_args(argv)
    try:
        build_any(a.romfs, a.out)
    except (hud.HudError, texture.TextureError, nup.NupError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
