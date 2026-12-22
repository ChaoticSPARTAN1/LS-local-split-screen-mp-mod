"""Split screen, player 2's dungeon minimap (lichii/hook/coop_local_dungeon_map.h): the game's own floor pictures and
the rooms' minimap centres, for the co-op HUD pack (hud.py writes them beside player 2's field minimap pictures).
Credit: ChaoticSPARTAN1 (stream rc2-b023).

Writes (optional: a dungeon or floor that cannot be read is logged and left out):
  maps/dungeon/<Dungeon>_<Floor>.png   each floor's picture (UI/CustomTex/Map/Dungeon/<Dungeon>_<Floor>[...]_Main, over
                                       its _Back), made at most MAX_W pixels wide. The module reads it on the CPU and
                                       draws it clipped to her minimap's window: it is never an overlay picture.
  maps/dungeon.txt                     the table (Banc/BancBasedResource/MapParam):
                                         floors <dungeon> <lowest floor> <TransY> ...    (lowest first, rising)
                                         picture <dungeon> <floor> <file under maps/>
                                         room <dungeon> <index> <CenterTrans x> <z> <ZoomScale> <IsInvisibleMiniMap 0|1>
                                              <floor,floor,...>
Floors count as the game's (1F 0, B1 -1), as MapParam's Room[].Floor already does (the Deku Tree's main hall: 0, 1, 2).
The picture of a floor with game states (State00.., the Water Temple's Lv1..Lv3) is the first state [guess: the
dungeon's first look; the Water Temple's highest water, Lv3, as it starts]: PICK_ORDER.

Nothing from the game is in this tool or in git: every picture and number comes from the files given.
"""
import os
import re

from . import byml, nup, texture

MAP_PARAM = "Banc/BancBasedResource/MapParam.byml.zs"
PIC_DIR = "UI/CustomTex/Map/Dungeon"
OUT_DIR = "maps/dungeon"
TABLE = "maps/dungeon.txt"
MAX_W = 768   # her window shows 552 / 1300 of a floor's width, about 140 px at 1080 lines (280 px at 2160)
LABELS = {-4: "B4", -3: "B3", -2: "B2", -1: "B1", 0: "1F", 1: "2F", 2: "3F", 3: "4F", 4: "5F"}
# Which of a floor's pictures, by the part between the floor and _Main ("" = <Dungeon>_<Floor>_Main), first found wins.
PICK_ORDER = ("", "State00", "Lv3_State00", "Lv3", "Lv1_State00", "Lv1")
_MAIN = re.compile(r"^(?P<d>[A-Za-z]+)_(?P<f>B[1-4]|[1-5]F)(?:_(?P<s>[A-Za-z0-9_]+?))?_Main\.bntx\.zs$")


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def _num(v):
    try:
        return float(v)
    except (TypeError, ValueError):
        return None


def floor_pictures(files):
    """{(dungeon, floor label): (main file, back file or None)} from the picture folder's file names (PICK_ORDER)."""
    found = {}
    for f in files:
        m = _MAIN.match(f)
        if m:
            found.setdefault((m.group("d"), m.group("f")), {})[m.group("s") or ""] = f
    names = set(files)
    out = {}
    for key, states in found.items():
        pick = next((s for s in PICK_ORDER if s in states), sorted(states)[0])
        main = states[pick]
        d, fl = key
        back = None
        for cand in ([f"{d}_{fl}_{pick}_Back.bntx.zs"] if pick else []) + [f"{d}_{fl}_Back.bntx.zs"] + \
                [f"{d}_{fl}_{s}_Back.bntx.zs" for s in ("State00", "State01")]:
            if cand in names:
                back = cand
                break
        out[key] = (main, back)
    return out


def over(top, bottom):
    """RGBA `top` over `bottom` (same size, straight alpha)."""
    out = bytearray(len(top))
    for i in range(0, len(top), 4):
        ta, ba = top[i + 3], bottom[i + 3]
        if ta == 255 or ba == 0:
            out[i:i + 4] = top[i:i + 4]
            continue
        wb = ba * (255 - ta)   # the bottom's weight, x 255
        a = ta * 255 + wb      # the alpha, x 255
        if a == 0:
            continue
        for c in range(3):
            out[i + c] = min(255, (top[i + c] * ta * 255 + bottom[i + c] * wb + a // 2) // a)
        out[i + 3] = min(255, (a + 127) // 255)
    return bytes(out)


def table_text(root, pictures):
    """dungeon.txt from MapParam's root and {(dungeon, floor): file under maps/}. Dungeons with rooms and floors only."""
    lines = ["# dungeon.txt, made by tools/puppet_pack/hud_dungeonmap.py from this game's MapParam.",
             "# floors <d> <lowest> <y>... | picture <d> <floor> <file> | room <d> <i> <x> <z> <zoom> <hidden> <floors>"]
    for name in sorted(root):
        v = root[name]
        if not isinstance(v, dict) or not isinstance(v.get("Floor"), list) or not isinstance(v.get("Room"), list):
            continue
        lowest = v.get("MinFloor")
        ys = [_num(f.get("TransY")) if isinstance(f, dict) else None for f in v["Floor"]]
        if not isinstance(lowest, int) or not ys or any(y is None for y in ys) or any(b <= a for a, b in zip(ys, ys[1:])):
            continue
        mine = {fl: f for (d, fl), f in pictures.items() if d == name}
        if not mine:
            continue
        lines.append(f"floors {name} {lowest} " + " ".join(f"{y:.6g}" for y in ys))
        for floor in sorted(mine):
            lines.append(f"picture {name} {floor} {mine[floor]}")
        for i, room in enumerate(v["Room"]):
            if not isinstance(room, dict):
                continue
            c = room.get("CenterTrans")
            if not isinstance(c, list) or len(c) != 3 or any(_num(x) is None for x in c):
                continue
            zoom = _num(room.get("ZoomScale"))
            zoom = zoom if zoom and zoom > 0 else 1.0
            floors = [f for f in room.get("Floor", []) if isinstance(f, int)]   # (already the game's count)
            lines.append(f"room {name} {i} {_num(c[0]):.6g} {_num(c[2]):.6g} {zoom:.6g} "
                         f"{1 if room.get('IsInvisibleMiniMap') else 0} {','.join(str(f) for f in floors) or '-'}")
    return "\n".join(lines) + "\n"


def dungeon_maps(reader, read, out_dir, log=print, shrink=None):
    """Writes maps/dungeon/*.png and maps/dungeon.txt (module doc). `shrink(rgba, w, h, max) -> (rgba, w, h)`: hud.shrink.
    Returns the files written."""
    made = []
    try:
        root = byml.loads(read(MAP_PARAM))
    except (OSError, KeyError, ValueError, nup.NupError) as e:
        log(f"co-op HUD: no dungeon minimap ({MAP_PARAM}: {e})")
        return made
    if not isinstance(root, dict):
        return made
    picks = floor_pictures(reader.files(PIC_DIR))
    floor_of = {v: k for k, v in LABELS.items()}
    os.makedirs(os.path.join(out_dir, OUT_DIR), exist_ok=True)
    pictures = {}
    for (d, label), (main, back) in sorted(picks.items()):
        if d not in root or label not in floor_of:
            continue
        try:
            t = next(iter(texture.read_bntx(read(f"{PIC_DIR}/{main}")).values()))
            rgba, w, h = texture.decode(t), t.width, t.height
            if shrink:
                rgba, w, h = shrink(rgba, w, h, MAX_W)
            if back:
                b = next(iter(texture.read_bntx(read(f"{PIC_DIR}/{back}")).values()))
                if (b.width, b.height) == (t.width, t.height):
                    brgba, bw, bh = texture.decode(b), b.width, b.height
                    if shrink:
                        brgba, bw, bh = shrink(brgba, bw, bh, MAX_W)
                    if (bw, bh) == (w, h):
                        rgba = over(rgba, brgba)
        except (OSError, KeyError, ValueError, StopIteration, nup.NupError, texture.TextureError) as e:
            log(f"co-op HUD: no dungeon minimap picture {main} ({e})")
            continue
        rel = f"dungeon/{d}_{label}.png"
        _write(os.path.join(out_dir, "maps", rel), texture.png(w, h, rgba))
        pictures[(d, floor_of[label])] = rel
        made.append("maps/" + rel)
    _write(os.path.join(out_dir, TABLE), table_text(root, pictures).encode("utf-8"))
    made.append(TABLE)
    log(f"co-op HUD: {len(pictures)} dungeon floor pictures for player 2's dungeon minimap")
    return made
