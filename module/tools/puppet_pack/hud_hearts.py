"""Split screen, player 2's hearts with the game's own empty-heart look (bug #11, stream rc2-auto-11).

The HUD pack's heart-0..4.png (hud.compose_hearts) draw an empty heart as the heart's shape filled flat dark red-black.
The game's empty heart (player 1's, saa6 stills p1-2 / p1one-2 / zd-both-1) is three of its own pictures:
  HeartSh_00        the soft shadow under it (black)
  HeartBase_00      the heart's inside, grey: drawn lerp(EMPTY_LIGHT, EMPTY_DARK, its grey), so light in the middle
                    and dark near the edge
  HeartBaseFrame_00 the thin rim round it, dark brown (RIM_RGB)
and, while the player's health is low, a pulsing orange outline round every heart (HeartFrame_01, RING_RGB).
The colours are fitted to player 1's game-drawn hearts (least squares over the stills: the inside 50 -> 6.6 grey, the
rim 62,48,36, the shadow about 0.7; the outline's brightest pixels 154,73,48 over a dark ground).

Writes (all optional for the module: with any of them missing player 2 keeps heart-0..4.png and no outline):
  heart-game-0.png ... heart-game-4.png   a heart with 0 to 4 quarters filled, the game's empty look, 96 x 96
  heart-ring.png                          the low-health outline in its colour (the module fades it in and out)
heart-0..4.png stay as they are (the network co-op hearts row under the game's hearts uses them).

Credit: ChaoticSPARTAN1.
"""
from . import texture

HEART_FULL = "HeartW_00_ASTC4x4"
HEART_BASE = "HeartBase_00"
HEART_RIM = "HeartBaseFrame_00"
HEART_SHADOW = "HeartSh_00"
HEART_RING = "HeartFrame_01"
HEART_QUARTERS = ("HeartGlowBase_01", "HeartGlowBase_02", "HeartGlowBase_03")  # 1/4, 2/4, 3/4 (as hud.py)
TEXTURES = (HEART_FULL, HEART_BASE, HEART_RIM, HEART_SHADOW, HEART_RING) + HEART_QUARTERS

EMPTY_LIGHT = (50.0, 50.0, 49.0)   # the inside where HeartBase_00 is black (its middle)
EMPTY_DARK = (6.5, 6.6, 6.8)       # the inside where HeartBase_00 is white (near its edge)
RIM_RGB = (62.0, 48.0, 36.0)
SHADOW_ALPHA = 0.7
RING_RGB = (154, 73, 48)
# HeartFrame_01's line is about 3.5 texels: 1.2 px at player 2's 33.75 px heart, where the game's outline is about 2 px
# (p1-2: two nearly full pixels each side). Grown by this many texels each way (the largest alpha around) it matches.
RING_GROW = 1

GAME_NAMES = tuple(f"heart-game-{q}.png" for q in range(5))
RING_NAME = "heart-ring.png"


def _over(top, under):
    tr, tg, tb, ta = top
    ur, ug, ub, ua = under
    a = ta + ua * (1 - ta)
    if a <= 0:
        return 0.0, 0.0, 0.0, 0.0
    return ((tr * ta + ur * ua * (1 - ta)) / a, (tg * ta + ug * ua * (1 - ta)) / a,
            (tb * ta + ub * ua * (1 - ta)) / a, a)


def _byte(v):
    return max(0, min(255, int(v + 0.5)))


def compose_game_hearts(px, w, h):
    """[heart with 0..4 quarters filled] as RGBA bytes with the game's empty look, from the decoded game pictures
    {name: rgba} (all w x h): shadow, the inside, the rim, then the filled part over them."""
    full, base, rim, shadow = px[HEART_FULL], px[HEART_BASE], px[HEART_RIM], px[HEART_SHADOW]
    masks = [None] + [px[n] for n in HEART_QUARTERS] + [None]
    out = []
    for quarters in range(5):
        img = bytearray(w * h * 4)
        for i in range(w * h):
            o = i * 4
            r, g, b, a = 0.0, 0.0, 0.0, min(1.0, shadow[o + 3] / 255.0 * SHADOW_ALPHA)
            ba = base[o + 3] / 255.0
            if ba > 0:
                t = base[o] / 255.0
                inside = tuple(lo + (hi - lo) * t for lo, hi in zip(EMPTY_LIGHT, EMPTY_DARK))
                r, g, b, a = _over(inside + (ba,), (r, g, b, a))
            fa = rim[o + 3] / 255.0
            if fa > 0:
                r, g, b, a = _over(RIM_RGB + (fa,), (r, g, b, a))
            cover = 1.0 if quarters == 4 else 0.0 if quarters == 0 else masks[quarters][o + 3] / 255.0
            wa = full[o + 3] / 255.0 * cover
            if wa > 0:
                r, g, b, a = _over((full[o], full[o + 1], full[o + 2], wa), (r, g, b, a))
            img[o:o + 4] = bytes((_byte(r), _byte(g), _byte(b), _byte(a * 255)))
        out.append(bytes(img))
    return out


def compose_ring(px, w, h):
    """The low-health outline: RING_RGB with HeartFrame_01's alpha, grown by RING_GROW texels."""
    ring = px[HEART_RING]
    img = bytearray(w * h * 4)
    for y in range(h):
        for x in range(w):
            a = 0
            for yy in range(max(0, y - RING_GROW), min(h, y + RING_GROW + 1)):
                for xx in range(max(0, x - RING_GROW), min(w, x + RING_GROW + 1)):
                    a = max(a, ring[(yy * w + xx) * 4 + 3])
            img[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes(RING_RGB + (a,))
    return bytes(img)


def heart_art(read, bntx_rel, out_dir, log=print, write=None):
    """Reads the hearts' pictures from the game's Common bntx (`read(bntx_rel)`, decompressed) and writes GAME_NAMES and
    RING_NAME into out_dir. Optional: a missing picture is logged and nothing is written. Returns the files written."""
    import os
    if write is None:
        from .hud import _write as write
    try:
        tex = texture.read_bntx(read(bntx_rel), set(TEXTURES))
    except (OSError, KeyError, ValueError) as e:
        log(f"co-op HUD: player 2's game-look hearts left out ({e})")
        return []
    missing = [n for n in TEXTURES if n not in tex]
    if missing:
        log(f"co-op HUD: player 2's game-look hearts left out (no {', '.join(missing)})")
        return []
    w, h = tex[HEART_FULL].width, tex[HEART_FULL].height
    if any((t.width, t.height) != (w, h) for t in tex.values()):
        log("co-op HUD: player 2's game-look hearts left out (the heart pictures are not all the same size)")
        return []
    px = {n: texture.decode(t) for n, t in tex.items()}
    made = []
    for name, rgba in zip(GAME_NAMES, compose_game_hearts(px, w, h)):
        write(os.path.join(out_dir, name), texture.png(w, h, rgba))
        made.append(name)
    write(os.path.join(out_dir, RING_NAME), texture.png(w, h, compose_ring(px, w, h)))
    made.append(RING_NAME)
    return made
