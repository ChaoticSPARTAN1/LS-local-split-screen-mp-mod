"""Split screen, player 2's d-pad shortcut row (lichii/hook/coop_local_dpad_row.h): its pictures for the co-op HUD
pack (hud.py writes them beside player 2's other HUD pictures). Credit: ChaoticSPARTAN1 (stream rc2ui-hud2).

Writes (each optional: a missing one is logged and left out):
  fairy-body.png, fairy-flare.png    the game's d-pad row fairy (HUDNaviIcon_Body_00, HUDNaviIcon_Flare_00 from the
                                     HUD's own pictures); the module tints them with Saria's fairy colour
  fairy-shadow.png, fairy-rest.png   Navi's REST look for player 1's module row (stream rc2hud-1, review round 1 B4):
                                     the soft rim HUDNaviIconSh_00, and HUDNaviIcon_Body_00's shape alone (white, its
                                     own alpha; the module tints it the photos' pale lavender). The same files, made the
                                     same way, as stream rc2hud-3's hud_navi_hint.py (either may write them)
  icons/Item_Ocarina_Fairy.png, icons/Item_Ocarina_Time.png
                                     the Ocarinas' icons (UI/Tex/Icon), the row's d-pad left

Nothing from the game is in this tool or in git: every picture comes from the files given.
"""
import os

from . import nup, texture

# Out name -> the HUD's picture (UI/Layout2Archive/Common...bntx.zs, read by hud.build with the rest).
TEXTURES = {"fairy-body.png": "HUDNaviIcon_Body_00", "fairy-flare.png": "HUDNaviIcon_Flare_00",
            "fairy-shadow.png": "HUDNaviIconSh_00"}
# Out name -> the HUD's picture written as its shape alone (silhouette).
SHAPES = {"fairy-rest.png": "HUDNaviIcon_Body_00"}
ICON_DIR = "UI/Tex/Icon"
ICONS = ("Item_Ocarina_Fairy", "Item_Ocarina_Time")


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def silhouette(rgba):
    """The picture's shape alone: white, its own alpha (as hud_navi_hint.silhouette)."""
    out = bytearray(rgba)
    for i in range(0, len(out), 4):
        out[i] = out[i + 1] = out[i + 2] = 255
    return bytes(out)


def dpad_art(read, tex, out_dir, log=print):
    """The row's pictures from `tex` (name -> texture, the HUD's pictures hud.build read) and the icons through `read`
    (a romfs path -> its bytes, decompressed). Returns the files written."""
    made = []
    for out_name, name in TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    for out_name, name in SHAPES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, silhouette(texture.decode(t))))
            made.append(out_name)
    icons = os.path.join(out_dir, "icons")
    os.makedirs(icons, exist_ok=True)
    for name in ICONS:
        try:
            one = texture.read_bntx(read(f"{ICON_DIR}/{name}.bntx.zs"))
        except (OSError, KeyError, ValueError, nup.NupError) as e:
            log(f"co-op HUD: d-pad row: no icon {name} ({e})")
            continue
        if not one:
            continue
        t = next(iter(one.values()))
        _write(os.path.join(icons, name + ".png"), texture.png(t.width, t.height, texture.decode(t)))
        made.append(f"icons/{name}.png")
    missing = [n for n in list(TEXTURES) + list(SHAPES) + [f"icons/{n}.png" for n in ICONS] if n not in made]
    if missing:
        log(f"co-op HUD: player 2's d-pad row has no {', '.join(missing)} (left out)")
    return made
