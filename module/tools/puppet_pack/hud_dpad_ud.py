"""Split screen, the d-pad's up (mask) and down (boots) slots (lichii/hook/coop_local_dpad_ud.h): their pictures for
the co-op HUD pack (hud.py writes them beside player 2's other HUD pictures). Credit: ChaoticSPARTAN1 (stream rc2hud-2).

Writes (each optional: a missing one is logged and left out):
  dpad-slot-base.png, dpad-slot-rim.png, dpad-slot-glow.png
                                     the game's slot badge (SelectEquipBase_00), its outline (SelectEquipBase_01) and
                                     glow (SelectEquipBaseGlow_00), from the HUD's own pictures (PaGuideCrossItem_00)
  icons/Armor_Adult_HoverBoot.png, icons/Armor_Adult_HeavyBoot.png, icons/Armor_Child_Mask_Amiibo0.png,
  icons/Armor_Child_Mask_Amiibo1.png the pieces' icons (UI/Tex/Icon) that player 2's item icons (hud.P2_ICONS) do not
                                     already hold; the eight other masks come from there

Nothing from the game is in this tool or in git: every picture comes from the files given.
"""
import os

from . import nup, texture

# Out name -> the HUD's picture (UI/Layout2Archive/Common...bntx.zs, read by hud.build with the rest).
TEXTURES = {"dpad-slot-base.png": "SelectEquipBase_00", "dpad-slot-rim.png": "SelectEquipBase_01",
            "dpad-slot-glow.png": "SelectEquipBaseGlow_00"}
ICON_DIR = "UI/Tex/Icon"
ICONS = ("Armor_Adult_HoverBoot", "Armor_Adult_HeavyBoot", "Armor_Child_Mask_Amiibo0", "Armor_Child_Mask_Amiibo1")
# Every piece a slot can show (coop_local_dpad_ud.h IsMask / IsBoot: keep them equal); ICONS + hud.P2_ICONS hold them.
PIECES = ("Armor_Child_Mask_Bunny", "Armor_Child_Mask_Gerudo", "Armor_Child_Mask_Goron", "Armor_Child_Mask_Keaton",
          "Armor_Child_Mask_Skull", "Armor_Child_Mask_Spooky", "Armor_Child_Mask_Truth", "Armor_Child_Mask_Zora",
          "Armor_Child_Mask_Amiibo0", "Armor_Child_Mask_Amiibo1", "Armor_Adult_HoverBoot", "Armor_Adult_HeavyBoot")


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def slot_art(read, tex, out_dir, log=print):
    """The slots' pictures from `tex` (name -> texture, the HUD's pictures hud.build read) and the icons through `read`
    (a romfs path -> its bytes, decompressed). Returns the files written."""
    made = []
    for out_name, name in TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    icons = os.path.join(out_dir, "icons")
    os.makedirs(icons, exist_ok=True)
    for name in ICONS:
        try:
            one = texture.read_bntx(read(f"{ICON_DIR}/{name}.bntx.zs"))
        except (OSError, KeyError, ValueError, nup.NupError) as e:
            log(f"co-op HUD: d-pad slots: no icon {name} ({e})")
            continue
        if not one:
            continue
        t = next(iter(one.values()))
        _write(os.path.join(icons, name + ".png"), texture.png(t.width, t.height, texture.decode(t)))
        made.append(f"icons/{name}.png")
    missing = [n for n in list(TEXTURES) + [f"icons/{n}.png" for n in ICONS] if n not in made]
    if missing:
        log(f"co-op HUD: the d-pad's up / down slots have no {', '.join(missing)} (left out)")
    return made
