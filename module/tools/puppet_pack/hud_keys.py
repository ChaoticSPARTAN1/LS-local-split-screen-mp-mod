"""Split screen, player 2's dungeon HUD (lichii/hook/coop_local_dungeon_hud.h): her small-key / boss-key counter and
her own floor label. Its pictures and floor table for the co-op HUD pack (hud.py writes them beside player 2's other
HUD pictures). Credit: ChaoticSPARTAN1 (stream rc2hud-8).

Writes (each optional: a missing one is logged and left out):
  key-base.png, key-line.png   the game's number base under the key count (NumBaseSide_00, NumBaseSide_01 from the
                               HUD's own pictures), turned left to right: the HUD's right side has its point at the
                               right and fades out to the left [inference: the pane sits at the layout's right]
  icons/Item_Dungeon_SmallKey.png, icons/Item_Dungeon_BossKey.png
                               the keys' icons (UI/Tex/Icon)
  floors.txt                   the game's floor words (LayoutMsg/MapMenu_00 Floor_00..Floor_09) and each dungeon's
                               floors (Banc/BancBasedResource/MapParam: MinFloor and each floor's TransY):
                                 label <floor> <word>
                                 dungeon <name> <lowest floor> <TransY> ...   (lowest floor first)

Nothing from the game is in this tool or in git: every picture and number comes from the files given.
"""
import os
import re

from . import byml, nup, sarc, texture

# Out name -> the HUD's picture (UI/Layout2Archive/Common...bntx.zs, read by hud.build with the rest).
TEXTURES = {"key-base.png": "NumBaseSide_00", "key-line.png": "NumBaseSide_01"}
ICON_DIR = "UI/Tex/Icon"
ICONS = ("Item_Dungeon_SmallKey", "Item_Dungeon_BossKey")
MAP_PARAM = "Banc/BancBasedResource/MapParam.byml.zs"
FLOOR_WORDS = "LayoutMsg/MapMenu_00.msbt"
FLOOR_LABEL = re.compile(r"^Floor_(\d\d)$")
FLOOR_ZERO = 5   # Floor_05 is 1F (floor 0); Floor_01 is B4 (-4)


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def mirror(rgba, w, h):
    """A w x h RGBA picture turned left to right."""
    rows = []
    for y in range(h):
        row = rgba[y * w * 4:(y + 1) * w * 4]
        rows.append(b"".join(row[x * 4:x * 4 + 4] for x in range(w - 1, -1, -1)))
    return b"".join(rows)


def floor_words(msbt):
    """{floor: word} from MapMenu_00's labels (Floor_05 = 1F = 0)."""
    out = {}
    for label, word in (msbt or {}).items():
        m = FLOOR_LABEL.match(label)
        if m and word and "\n" not in word:
            out[int(m.group(1)) - FLOOR_ZERO] = word
    return out


def dungeon_floors(root):
    """{dungeon: (lowest, [TransY, ...])} from MapParam's root: the entries with floors, their heights rising."""
    out = {}
    for name, entry in (root or {}).items():
        if not isinstance(entry, dict):
            continue
        floors = entry.get("Floor") or []
        lowest = entry.get("MinFloor")
        if not floors or not isinstance(lowest, int):
            continue
        ys = [f.get("TransY") for f in floors if isinstance(f, dict)]
        if len(ys) != len(floors) or not all(isinstance(y, (int, float)) for y in ys):
            continue
        if any(b <= a for a, b in zip(ys, ys[1:])):
            continue
        out[str(name)] = (lowest, [float(y) for y in ys])
    return out


def floors_text(words, dungeons):
    lines = ["# floors.txt, made by tools/puppet_pack/hud_keys.py from this game's MapParam and MapMenu_00 text.",
             "# label <floor> <word> | dungeon <name> <lowest floor> <floor heights, lowest first>"]
    lines += [f"label {f} {w}" for f, w in sorted(words.items())]
    lines += [f"dungeon {n} {lo} " + " ".join(format(y, ".9g") for y in ys) for n, (lo, ys) in sorted(dungeons.items())]
    return "\n".join(lines) + "\n"


def text_of(reader, read, lang):
    """The text archive's files (Mals/<lang>.Product.*.sarc.zs, for the floor words), or None. Read here, not taken from
    hud.build's own read, so this stream's lines in hud.build stay away from the other streams' (review B2); hud.build
    reads it again later and stops there when it is missing."""
    try:
        hits = reader.glob(f"Mals/{lang}.Product.*.sarc.zs")
        return sarc.read(read(hits[-1])) if hits else None
    except (OSError, KeyError, ValueError, nup.NupError):
        return None


def keys_art(read, bntx, mals, out_dir, log=print, parse_msbt=None):
    """The pictures from the HUD's pictures (`bntx`: their romfs path), the icons and MapParam through `read` (a romfs
    path -> its bytes, decompressed), the floor words from `mals` (the text archive's files). The HUD's pictures are
    read here again (only these two kept), so hud.build's own list stays as it is. Returns the files written."""
    made = []
    try:
        tex = texture.read_bntx(read(bntx), set(TEXTURES.values()))
    except (OSError, KeyError, ValueError, nup.NupError) as e:
        log(f"co-op HUD: dungeon HUD: the HUD's pictures could not be read ({e})")
        tex = {}
    for out_name, name in TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, mirror(texture.decode(t), t.width, t.height)))
            made.append(out_name)
    icons = os.path.join(out_dir, "icons")
    os.makedirs(icons, exist_ok=True)
    for name in ICONS:
        try:
            one = texture.read_bntx(read(f"{ICON_DIR}/{name}.bntx.zs"))
        except (OSError, KeyError, ValueError, nup.NupError) as e:
            log(f"co-op HUD: dungeon HUD: no icon {name} ({e})")
            continue
        if not one:
            continue
        t = next(iter(one.values()))
        _write(os.path.join(icons, name + ".png"), texture.png(t.width, t.height, texture.decode(t)))
        made.append(f"icons/{name}.png")
    words = {}
    if parse_msbt is not None and FLOOR_WORDS in (mals or {}):
        words = floor_words(parse_msbt(mals[FLOOR_WORDS]))
    try:
        dungeons = dungeon_floors(byml.loads(read(MAP_PARAM)))
    except (OSError, KeyError, ValueError, nup.NupError, byml.BymlError) as e:
        log(f"co-op HUD: dungeon HUD: no {MAP_PARAM} ({e})")
        dungeons = {}
    if words and dungeons:
        _write(os.path.join(out_dir, "floors.txt"), floors_text(words, dungeons).encode("utf-8"))
        made.append("floors.txt")
    missing = [n for n in list(TEXTURES) + [f"icons/{n}.png" for n in ICONS] + ["floors.txt"] if n not in made]
    if missing:
        log(f"co-op HUD: player 2's dungeon HUD has no {', '.join(missing)} (left out)")
    return made
