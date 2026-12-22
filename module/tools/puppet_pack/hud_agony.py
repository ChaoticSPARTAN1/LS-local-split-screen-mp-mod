"""Split screen, player 2's Stone of Agony indicator (lichii/hook/coop_local_agony.h): its pictures for the co-op HUD
pack (hud.py writes them beside player 2's other HUD pictures). Credit: ChaoticSPARTAN1 (stream rc2hud-4).

Writes (each optional: a missing one is logged and left out):
  agony-base.png      the indicator's hexagon (AgonyStoneBase_00, a grey mask: the module draws it dark)
  agony-outline.png   its outline (AgonyStoneBase_01): the module's pulse
  agony-halo.png      its halo (AgonyStoneRing_00)
  agony-glow.png      the stone's glow (AgonyStoneGlow_00)
  icons/Item_AgonyStone.png
                      the stone's icon (UI/Tex/Icon), inside the hexagon

Nothing from the game is in this tool or in git: every picture comes from the files given.
"""
import os

from . import nup, texture

# Out name -> the HUD's picture (UI/Layout2Archive/Common...bntx.zs, read by hud.build with the rest).
TEXTURES = {"agony-base.png": "AgonyStoneBase_00", "agony-outline.png": "AgonyStoneBase_01",
            "agony-halo.png": "AgonyStoneRing_00", "agony-glow.png": "AgonyStoneGlow_00"}
ICON_DIR = "UI/Tex/Icon"
ICON = "Item_AgonyStone"


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def agony_art(read, tex, out_dir, log=print):
    """The indicator's pictures from `tex` (name -> texture, the HUD's pictures hud.build read) and the icon through
    `read` (a romfs path -> its bytes, decompressed). Returns the files written."""
    made = []
    for out_name, name in TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    icons = os.path.join(out_dir, "icons")
    os.makedirs(icons, exist_ok=True)
    try:
        one = texture.read_bntx(read(f"{ICON_DIR}/{ICON}.bntx.zs"))
    except (OSError, KeyError, ValueError, nup.NupError) as e:
        log(f"co-op HUD: Stone of Agony: no icon {ICON} ({e})")
        one = {}
    if one:
        t = next(iter(one.values()))
        _write(os.path.join(icons, ICON + ".png"), texture.png(t.width, t.height, texture.decode(t)))
        made.append(f"icons/{ICON}.png")
    missing = [n for n in list(TEXTURES) + [f"icons/{ICON}.png"] if n not in made]
    if missing:
        log(f"co-op HUD: player 2's Stone of Agony indicator has no {', '.join(missing)} (left out)")
    return made
