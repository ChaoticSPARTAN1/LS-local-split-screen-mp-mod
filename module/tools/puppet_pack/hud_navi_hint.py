"""Split screen, the fairy icon of each half's d-pad row (player 2's fairy; player 1's Navi with rc2hud-1's row) in
the game's two looks, at rest and with a hint (lichii/hook/coop_local_navi_hint.h): its pictures for the co-op HUD
pack (hud.py writes them beside player 2's other HUD pictures). Credit: ChaoticSPARTAN1 (stream rc2hud-3).

The game's layout PaGuideCross_00 draws its Navi icon from these HUD pictures (read from the layout's texture
references, 2026-11-21):
  fairy-rest.png       HUDNaviIcon_Body_00's shape, white (the rest look is a flat colour: the module tints it)
  fairy-shadow.png     HUDNaviIconSh_00       the rest look's soft rim
  fairy-bodysh.png     HUDNaviIcon_BodySh_00  the hint look's body rim
  fairy-wingglow.png   HUDNaviIcon_Flare_03   the hint look's wing glow
  fairy-core.png       HUDNaviIcon_Flare_02   the hint look's core ring
  fairy-rays-00..05.png HUDNaviIcon_Flare_01  the ring of rays, turned clockwise 0 to 75 degrees in 6 steps (the
                       game turns it a quarter turn a loop; the module's draw table has no turned pictures)
(fairy-body.png and fairy-flare.png, the full-colour body and the soft disc, are hud_dpad.py's.)
Each is optional: a missing one is logged and left out (the module then keeps rc2ui-hud2's look).

Nothing from the game is in this tool or in git: every picture comes from the files given.
"""
import math
import os

from . import texture

TEXTURES = {"fairy-shadow.png": "HUDNaviIconSh_00", "fairy-bodysh.png": "HUDNaviIcon_BodySh_00",
            "fairy-wingglow.png": "HUDNaviIcon_Flare_03", "fairy-core.png": "HUDNaviIcon_Flare_02"}
REST = ("fairy-rest.png", "HUDNaviIcon_Body_00")
RAYS = "HUDNaviIcon_Flare_01"
RAY_FRAMES = 6           # coop_local_navi_hint.h kRayFrames
QUARTER = math.pi / 2


def names():
    """Every game picture this file reads (for hud.build's one read of the HUD's pictures)."""
    return set(TEXTURES.values()) | {REST[1], RAYS}


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def silhouette(rgba):
    """The picture's shape alone: white, its own alpha."""
    out = bytearray(rgba)
    for i in range(0, len(out), 4):
        out[i] = out[i + 1] = out[i + 2] = 255
    return bytes(out)


def turned(rgba, w, h, radians):
    """The picture turned about its middle by `radians` (clockwise on the screen for > 0), bilinear, on premultiplied
    colour so the edges stay clean; outside: clear."""
    cx, cy = (w - 1) / 2.0, (h - 1) / 2.0
    c, s = math.cos(radians), math.sin(radians)
    out = bytearray(w * h * 4)

    def px(x, y):
        if 0 <= x < w and 0 <= y < h:
            o = (y * w + x) * 4
            a = rgba[o + 3]
            return (rgba[o] * a, rgba[o + 1] * a, rgba[o + 2] * a, a)
        return (0, 0, 0, 0)

    for y in range(h):
        for x in range(w):
            # (the source of this pixel: turned back)
            dx, dy = x - cx, y - cy
            sx, sy = cx + c * dx + s * dy, cy - s * dx + c * dy
            x0, y0 = math.floor(sx), math.floor(sy)
            fx, fy = sx - x0, sy - y0
            acc = [0.0, 0.0, 0.0, 0.0]
            for (ox, oy, wgt) in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)), (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
                if wgt:
                    p = px(x0 + ox, y0 + oy)
                    for k in range(4):
                        acc[k] += p[k] * wgt
            a = acc[3]
            o = (y * w + x) * 4
            if a > 0.5:
                out[o:o + 4] = bytes((min(255, int(acc[0] / a + 0.5)), min(255, int(acc[1] / a + 0.5)),
                                      min(255, int(acc[2] / a + 0.5)), min(255, int(a + 0.5))))
    return bytes(out)


def navi_art(tex, out_dir, log=print):
    """The icon's pictures from `tex` (name -> texture, the HUD's pictures hud.build read). Returns the files written."""
    made = []
    if REST[1] in tex:
        t = tex[REST[1]]
        _write(os.path.join(out_dir, REST[0]), texture.png(t.width, t.height, silhouette(texture.decode(t))))
        made.append(REST[0])
    for out_name, name in TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    if RAYS in tex:
        t = tex[RAYS]
        rgba = texture.decode(t)
        for k in range(RAY_FRAMES):
            name = f"fairy-rays-{k:02d}.png"
            pic = rgba if k == 0 else turned(rgba, t.width, t.height, QUARTER * k / RAY_FRAMES)
            _write(os.path.join(out_dir, name), texture.png(t.width, t.height, pic))
            made.append(name)
    wanted = [REST[0]] + list(TEXTURES) + [f"fairy-rays-{k:02d}.png" for k in range(RAY_FRAMES)]
    missing = [n for n in wanted if n not in made]
    if missing:
        log(f"co-op HUD: player 2's fairy icon has no {', '.join(missing)} (left out)")
    return made


def navi_art_from(bntx, out_dir, log=print):
    """navi_art from the HUD's .bntx bytes (its own read of only these pictures: hud.build calls it in one line, so
    this stream's hook in hud.py stays apart from the other HUD streams' lines there)."""
    return navi_art(texture.read_bntx(bntx, names()), out_dir, log)
