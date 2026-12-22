"""Split screen, the game's effects on player 2's hearts (lichii/hook/coop_local_hearts_fx.h): their pictures for the
co-op HUD pack (hud.build calls it). Credit: ChaoticSPARTAN1 (stream rc2hud-0).

The game's heart (layout PaHeartGaugeChildGauge_00 / ChildNoGauge_00, romfs UI/Layout2Archive/Common) has over its
heart picture P_DoubleDefense_00 (HeartFrame_00, the gold double-defence frame) and P_Pinch_00 (HeartFrame_01, the
low-life ring). A new heart container plays PaHeartGaugeChildBorn_00 "Born" with HeartGlowBase_00, HeartGlowW_00 and
HeartKiraKira_00. The heart picture itself (the look of an empty heart at rest) is not made here: stream rc2-auto-11's
hud_hearts.py makes it (heart-game-<q>.png).

Writes (each optional: a missing one is logged and left out, and the module then leaves that part out):
  heart-rim.png                             HeartFrame_00, as it is
  heart-pinch.png                           HeartFrame_01 as a WHITE mask, its line grown by PINCH_GROW texels; the
                                            module tints it with the game's orange-brown (kPinchRgb 154, 73, 48)
  heart-born-glow-base.png, heart-born-glow.png, heart-kira.png
                                            HeartGlowBase_00, HeartGlowW_00, HeartKiraKira_00, as they are

Nothing from the game is in this tool or in git: every picture comes from the files given.
"""
import os

from . import texture

# Out name -> the game's picture, drawn as it is.
AS_IS = {"heart-rim.png": "HeartFrame_00", "heart-born-glow-base.png": "HeartGlowBase_00",
         "heart-born-glow.png": "HeartGlowW_00", "heart-kira.png": "HeartKiraKira_00"}
# Out name -> the game's single-channel picture, written white with it as alpha.
MASKS = {"heart-pinch.png": "HeartFrame_01"}
TEXTURES = tuple(AS_IS.values()) + tuple(MASKS.values())
# HeartFrame_01's line is about 3.5 texels of its 96: about 1.2 px at player 2's 33.75 px heart, where the game's ring
# is about 2 px wide (saa6 p1-2, measured by stream rc2-auto-11). Grown by this many texels each way it matches.
PINCH_GROW = 1


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def mask_of(rgba, w, h):
    """A single-channel picture's coverage, 0..1 per pixel: its alpha, or its red when the alpha is all 255 (a BC4
    picture whose channel the bntx maps to colour only)."""
    n = w * h
    alpha = [rgba[i * 4 + 3] for i in range(n)]
    if all(a == 255 for a in alpha):
        return [rgba[i * 4] / 255.0 for i in range(n)]
    return [a / 255.0 for a in alpha]


def grow(cover, w, h, by):
    """Each pixel's largest coverage within `by` pixels (a square), so a thin line gets 2 * by pixels wider."""
    if by <= 0:
        return list(cover)
    out = [0.0] * (w * h)
    for y in range(h):
        for x in range(w):
            m = 0.0
            for yy in range(max(0, y - by), min(h, y + by + 1)):
                row = yy * w
                for xx in range(max(0, x - by), min(w, x + by + 1)):
                    if cover[row + xx] > m:
                        m = cover[row + xx]
            out[y * w + x] = m
    return out


def white_mask(cover):
    """RGBA bytes: white, with the coverage as alpha."""
    return b"".join(bytes((255, 255, 255, int(c * 255 + 0.5))) for c in cover)


def hearts_fx_art(read, bntx_rel, out_dir, log=print):
    """The hearts' effect pictures from the HUD's pictures (`bntx_rel` through `read`, a romfs path -> its bytes,
    decompressed). Returns the files written."""
    made = []
    try:
        tex = texture.read_bntx(read(bntx_rel), set(TEXTURES))
    except (OSError, KeyError, ValueError) as e:
        log(f"co-op HUD: player 2's heart effects: the HUD's pictures could not be read ({e}): left out")
        return made
    for out_name, name in AS_IS.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    for out_name, name in MASKS.items():
        if name in tex:
            t = tex[name]
            cover = grow(mask_of(texture.decode(t), t.width, t.height), t.width, t.height, PINCH_GROW)
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, white_mask(cover)))
            made.append(out_name)
    missing = [n for n in list(AS_IS) + list(MASKS) if n not in made]
    if missing:
        log(f"co-op HUD: player 2's heart effects have no {', '.join(missing)} (left out)")
    return made
