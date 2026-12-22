"""The co-op HUD's look, made from the player's own game files (docs/overlay.md).

    python -m puppet_pack.hud --romfs <.nup or extracted romfs> --out <folder>

make-puppet-pack runs it after the puppets (build.py) and writes into the puppet mod's
folder, `coop_hud/` beside `coop_puppet.json` (outside `romfs/`, so the game never sees
it). The emulator's co-op window loads it at start; when a file is missing it keeps its
plain look and logs why.

Writes:
  font-regular.otf, font-medium.otf  the game's HUD font (Normal.buif's Latin font)
  heart-0.png ... heart-4.png        a heart with 0 to 4 quarters filled, 96 x 96
  places.json                        {scene: the game's own place name}
  mp-base.png, mp-fill.png, rupee.png, item-base.png, key-b.png, target.png, icons/<item>.png
                                     split screen, player 2's HUD (optional)
  slot-bg.png, slot-deco.png, slot-shadow.png
                                     split screen, player 2's item slot frame (optional; rc2hud-5)
  key-a.png, key-x.png, key-y.png, guide-bg.png, guides.json
                                     split screen, each player's own control guide (optional; rc2ui-hud)
  maps/Mini_<Location>_<Child|Adult>_00.png
                                     split screen, player 2's minimap: the game's minimap pictures,
                                     made smaller (optional; --no-maps leaves them out)
  maps/icons.txt, maps/icons/MapIcon*.png
                                     split screen, player 2's minimap icons (hud_mapicons.py; optional, with the maps)
  hud.json                           what was made, and the language

Nothing from the game is in this tool or in git: every picture, the font and the names
come from the files given.

(rc2hud-8) Also written, for split screen (optional; hud_keys.py):
  key-base.png, key-line.png, icons/Item_Dungeon_{SmallKey,BossKey}.png, floors.txt
                                     player 2's key counter and floor label
"""
import argparse
import json
import os
import re
import struct
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import nup, sarc, texture, zs  # noqa: E402
from . import hud_dpad  # noqa: E402  (rc2ui-hud2: player 2's d-pad row pictures)
from . import hud_mapicons  # noqa: E402  (rc2hud-7: player 2's minimap icons)
from . import hud_agony  # noqa: E402  (rc2hud-4: player 2's Stone of Agony indicator pictures)
from . import hud_dpad_ud  # noqa: E402  (rc2hud-2: the d-pad's up / down slot pictures)

HUD_DIR = "coop_hud"
FORMAT = 1
DEFAULT_LANG = "USen"
FONT_DIR = "Font2/Scalable"
FONTS = {"font-regular.otf": "CetraDisplayPro-Regular", "font-medium.otf": "CetraDisplayPro-Medium"}
BNTX = "UI/Layout2Archive/Common.Product.*.bntx.zs"
HEART_FULL = "HeartW_00_ASTC4x4"     # the red heart
HEART_BASE = "HeartBase_00"          # the heart's shape, grey: drawn dark for an empty one
HEART_SHADOW = "HeartSh_00"
HEART_QUARTERS = ("HeartGlowBase_01", "HeartGlowBase_02", "HeartGlowBase_03")  # 1/4, 2/4, 3/4
TEXTURES = (HEART_FULL, HEART_BASE, HEART_SHADOW) + HEART_QUARTERS
# Split screen, player 2's HUD (lichii/hook/coop_local_hud.h): optional pictures; the module draws what is there.
P2_TEXTURES = {"mp-base.png": "MpGaugeBase_00", "rupee.png": "Nt_RupeeIconNew_00",
               "item-base.png": "MinigameSubItemBase_00", "key-b.png": "KeyTexFontB_00",
               # (coop_local_fairy_aim.h) the marker over player 2's own Z-target: the game's small down arrow
               "target.png": "Nt_ArrowS_01",
               # (rc2ui-hud, lichii/hook/coop_local_guides.h) each player's own control guide: the game's key letters
               # and the guide's backdrop (CtrlGuide_00)
               "key-a.png": "KeyTexFontA_00", "key-x.png": "KeyTexFontX_00", "key-y.png": "KeyTexFontY_00",
               "guide-bg.png": "CtrlGuideBG_00",
               # (rc2hud-5, lichii/hook/coop_local_item_slot.h) player 2's item slot as the game's own PaItemBtn_00:
               # its dark frame, the ornament and the soft shadow (the module tints them as the game shows them)
               "slot-bg.png": "SelectItemBase_00", "slot-deco.png": "SelectItemBase_01",
               "slot-shadow.png": "SelectItemBaseGlow_00"}
MP_FILL = "MpGaugeCenter_00"   # the magic bar's green fill: a strip of 16 segments
MP_FILL_SEGMENT = 64           # one segment's width in it (mp-fill.png; the module tiles it)
ICON_DIR = "UI/Tex/Icon"       # one .bntx.zs per item, named as the item's actor
# The swords (the B button) and the item button's items (coop_local_hud.h kItemIcons: keep the two lists equal).
BOTTLE_ICONS = tuple("Item_Bottle_" + name for name in (
    "BigPoe", "BlueFire", "BluePotion", "Bug", "Fairy", "Fish", "GreenPotion",
    "HalfMilk", "Letter", "Milk", "Poe", "RedPotion"))
P2_ICONS = ("Weapon_Sword_Kokiri", "Weapon_Sword_Master", "Weapon_Sword_Giant", "Weapon_Sword_Biggoron",
            "Weapon_Sword_BrokenGiant", "Weapon_Range_Bow", "Pouch_Range_BowAndArrow_Fire",
            "Pouch_Range_BowAndArrow_Ice", "Pouch_Range_BowAndArrow_Light", "Weapon_Range_SlingShot",
            "Item_Hookshot", "Item_Longshot", "Item_Hammer", "Item_Boomerang", "Item_Bomb", "Item_Bombchu",
            "Item_DekuStick", "Item_DekuNut", "Item_MagicBean", "Item_DinFire", "Item_FaroreWind", "Item_NayruLove",
            "Armor_GlassTruth", "Item_FishingRod", "Item_PocketEgg", "Item_PocketCucco", "Item_WeirdEgg",
            "Item_CojiroCucco", "Armor_Child_Mask_Bunny", "Armor_Child_Mask_Gerudo", "Armor_Child_Mask_Goron",
            "Armor_Child_Mask_Keaton", "Armor_Child_Mask_Skull", "Armor_Child_Mask_Spooky",
            "Armor_Child_Mask_Truth", "Armor_Child_Mask_Zora", "Item_Bottle") + BOTTLE_ICONS
LOCATIONS = "LocationMsg/Location.msbt"
# (rc2ui-hud) The control guide's words (every label of CtrlGuide_00, "Accelerate" = "Dash", "Dive" = "Dive", ...) and
# the game's word "Hold" for "Dive (Hold)" (the guide layout's own "(Hold)" is no message: the options' lock-on "Hold").
GUIDE_WORDS = "LayoutMsg/CtrlGuide_00.msbt"
HOLD_WORD = ("LayoutMsg/SystemOption_00.msbt", "LockOnType_00")
# (rc2ui-hud, lichii/hook/coop_local_minimap.h) The areas' minimap pictures (Mini_<Location>_<era>_00: square, ASTC
# 5x5; the full Map-page pictures beside them are not used): made at most MAP_MAX pixels across for player 2's minimap
# (it is drawn about 250 px across at 1080 lines).
MAP_DIR = "UI/CustomTex/Map/Field"
MAP_MAX = 512
# The scene name's age or variant suffix: KokiriForest_Child -> KokiriForest.
SCENE_SUFFIX = re.compile(r"_(Child|Adult)(_Alternative)?$|_Alternative$")

# An empty heart: the base shape, darkened (the game draws its empty hearts dark).
EMPTY_RGB = (30, 22, 22)
EMPTY_ALPHA = 0.85
SHADOW_ALPHA = 0.55

# The obfuscated font files (.bfotf/.bfttf): 8 header bytes, then the font XORed with this
# 4-byte key (the same for every font of the game; checked on all 29).
FONT_KEY = bytes.fromhex("a6018502")
FONT_HEADER = 8


class HudError(RuntimeError):
    pass


# ---- reading the game ----

class DirReader:
    """An extracted romfs folder."""

    def __init__(self, root):
        self.root = root

    def glob(self, pattern):
        d, _, name = pattern.rpartition("/")
        try:
            names = os.listdir(os.path.join(self.root, d))
        except OSError:
            return []
        import fnmatch
        return sorted(f"{d}/{n}" for n in names if fnmatch.fnmatchcase(n, name)
                      and os.path.isfile(os.path.join(self.root, d, n)))

    def dirs(self, d):
        try:
            return sorted(n for n in os.listdir(os.path.join(self.root, d))
                          if os.path.isdir(os.path.join(self.root, d, n)))
        except OSError:
            return []

    def files(self, d):
        try:
            return sorted(n for n in os.listdir(os.path.join(self.root, d))
                          if os.path.isfile(os.path.join(self.root, d, n)))
        except OSError:
            return []

    def read(self, rel):
        with open(os.path.join(self.root, rel), "rb") as f:
            return f.read()


class NupReader:
    """A .nup game file, open."""

    def __init__(self, n):
        self.n = n

    def glob(self, pattern):
        try:
            return self.n.glob(pattern)
        except (nup.NupError, KeyError):
            return []

    def _list(self, d):
        try:
            return self.n.listdir(d)
        except (nup.NupError, KeyError):
            return {}

    def dirs(self, d):
        return sorted(k for k, (kind, _i) in self._list(d).items() if kind != "f")

    def files(self, d):
        return sorted(k for k, (kind, _i) in self._list(d).items() if kind == "f")

    def read(self, rel):
        return self.n.read(rel)


def _one(reader, pattern):
    hits = reader.glob(pattern)
    if not hits:
        raise HudError(f"the game files have no {pattern}")
    return hits[-1]


# ---- fonts ----

def deobfuscate_font(b):
    """The plain OpenType/TrueType font in a .bfotf/.bfttf (already decompressed)."""
    if len(b) < FONT_HEADER + 4:
        raise HudError("font file too short")
    size = int.from_bytes(bytes(x ^ k for x, k in zip(b[4:8], FONT_KEY)), "big")
    body = b[FONT_HEADER:]
    if size != len(body):
        raise HudError(f"font size {size} does not match the file ({len(body)})")
    key = FONT_KEY * ((len(body) + 3) // 4)
    plain = bytes(x ^ k for x, k in zip(body, key))
    if plain[:4] not in (b"OTTO", b"\0\1\0\0", b"true"):
        raise HudError("not a font after unpacking")
    return plain


# ---- place names ----

def parse_msbt(b):
    """{label: text} of an MSBT file (UTF-8 or UTF-16; tags are dropped)."""
    if b[:8] != b"MsgStdBn":
        raise HudError("not an MSBT file")
    e = "<" if b[8:10] == b"\xff\xfe" else ">"
    enc = b[0x0C]
    nsec = struct.unpack_from(e + "H", b, 0x0E)[0]
    off, sec = 0x20, {}
    for _ in range(nsec):
        magic, size = b[off:off + 4], struct.unpack_from(e + "I", b, off + 4)[0]
        sec[magic] = b[off + 16:off + 16 + size]
        off = (off + 16 + size + 15) & ~15
    lbl, txt = sec.get(b"LBL1"), sec.get(b"TXT2")
    if lbl is None or txt is None:
        raise HudError("MSBT without labels or text")
    labels = {}
    for i in range(struct.unpack_from(e + "I", lbl, 0)[0]):
        count, o = struct.unpack_from(e + "II", lbl, 4 + 8 * i)
        for _ in range(count):
            n = lbl[o]
            labels[lbl[o + 1:o + 1 + n].decode("utf-8")] = struct.unpack_from(e + "I", lbl, o + 1 + n)[0]
            o += 5 + n
    tn = struct.unpack_from(e + "I", txt, 0)[0]
    offs = [struct.unpack_from(e + "I", txt, 4 + 4 * i)[0] for i in range(tn)] + [len(txt)]
    out = {}
    for label, idx in labels.items():
        raw = txt[offs[idx]:offs[idx + 1]]
        out[label] = _msbt_text(raw, enc, e)
    return out


def _msbt_text(raw, enc, e):
    if enc == 0:  # UTF-8; tags start with 0x0E
        s = raw.split(b"\0", 1)[0]
        if b"\x0e" in s:
            s = s.split(b"\x0e", 1)[0]
        return s.decode("utf-8", "replace").strip()
    units = [struct.unpack_from(e + "H", raw, i)[0] for i in range(0, len(raw) - 1, 2)]
    chars = []
    i = 0
    while i < len(units):
        u = units[i]
        if u == 0:
            break
        if u == 0x0E:  # tag: group, type, size in bytes, then the parameters
            if i + 3 >= len(units):
                break
            i += 4 + units[i + 3] // 2
            continue
        if u == 0x0F:  # closing tag
            i += 3
            continue
        chars.append(u)
        i += 1
    return struct.pack("<" + "H" * len(chars), *chars).decode("utf-16-le", "replace").strip()


def scene_base(scene):
    return SCENE_SUFFIX.sub("", scene)


def place_names(locations, banc_dirs):
    """{scene base or Banc folder name: place name}: each location label as it is, and every
    scene of a Banc folder that has a label under that folder's name (the boss rush's
    `GohmaStage` is in `Banc/DreamWorld`)."""
    out = {k: v for k, v in locations.items() if v}
    for folder, scenes in banc_dirs.items():
        name = locations.get(folder)
        if not name:
            continue
        for s in scenes:
            out.setdefault(scene_base(s), name)
    return out


def banc_scenes(reader):
    """{Banc folder: [scene names]} from the files `<scene>_Static.bcett.byml.zs`."""
    out = {}
    for d in reader.dirs("Banc"):
        scenes = set()
        for f in reader.files(f"Banc/{d}"):
            m = re.match(r"(.+?)_(Static|Dynamic)\.bcett\.byml", f)
            if m:
                scenes.add(m.group(1))
        out[d] = sorted(scenes)
    return out


# ---- hearts ----

def _alpha(rgba, i):
    return rgba[i * 4 + 3]


def compose_hearts(px, w, h):
    """[heart with 0..4 quarters filled] as RGBA bytes, from the decoded game pictures
    {name: rgba} (all w x h)."""
    full, base, shadow = px[HEART_FULL], px[HEART_BASE], px[HEART_SHADOW]
    masks = [None] + [px[n] for n in HEART_QUARTERS] + [None]
    out = []
    for quarters in range(5):
        img = bytearray(w * h * 4)
        for i in range(w * h):
            # Shadow, then the empty heart, then the filled part over it.
            sa = shadow[i * 4 + 3] * SHADOW_ALPHA / 255.0
            r, g, b, a = 0.0, 0.0, 0.0, sa
            ba = base[i * 4 + 3] / 255.0 * EMPTY_ALPHA
            shade = base[i * 4] / 255.0
            er, eg, eb = (c * (0.6 + 0.4 * shade) for c in EMPTY_RGB)
            r, g, b, a = _over((er, eg, eb, ba), (r, g, b, a))
            if quarters == 4:
                cover = 1.0
            elif quarters == 0:
                cover = 0.0
            else:
                cover = masks[quarters][i * 4 + 3] / 255.0
            fa = full[i * 4 + 3] / 255.0 * cover
            if fa > 0:
                r, g, b, a = _over((full[i * 4], full[i * 4 + 1], full[i * 4 + 2], fa), (r, g, b, a))
            img[i * 4:i * 4 + 4] = bytes((int(r + 0.5), int(g + 0.5), int(b + 0.5), int(a * 255 + 0.5)))
        out.append(bytes(img))
    return out


def _over(top, under):
    tr, tg, tb, ta = top
    ur, ug, ub, ua = under
    a = ta + ua * (1 - ta)
    if a <= 0:
        return 0.0, 0.0, 0.0, 0.0
    return ((tr * ta + ur * ua * (1 - ta)) / a, (tg * ta + ug * ua * (1 - ta)) / a,
            (tb * ta + ub * ua * (1 - ta)) / a, a)


# ---- the whole thing ----

def build(reader, out_dir, lang=DEFAULT_LANG, log=print, maps=True):
    """Writes the HUD files into out_dir. Raises HudError when a needed file is missing."""
    dicts = zs.Dicts(reader.read("Pack/ZsDic.pack.zs"))

    def read(rel):
        return zs.maybe_decompress(dicts, reader.read(rel))

    os.makedirs(out_dir, exist_ok=True)
    made = {"format": FORMAT, "language": lang, "fonts": [], "hearts": [], "places": 0}
    from . import hud_hearts_fx  # (rc2hud-0: the game's rim, low-life ring and "Born" for player 2's hearts; optional)
    made["hearts_fx"] = hud_hearts_fx.hearts_fx_art(read, _one(reader, BNTX), out_dir, log)
    for out_name, font in FONTS.items():
        rel = _one(reader, f"{FONT_DIR}/{font}.*.bf?tf.zs")
        _write(os.path.join(out_dir, out_name), deobfuscate_font(read(rel)))
        made["fonts"].append(out_name)
    tex = texture.read_bntx(read(_one(reader, BNTX)),
                            set(TEXTURES) | set(P2_TEXTURES.values()) | {MP_FILL} | set(hud_dpad.TEXTURES.values())
                            | set(hud_dpad_ud.TEXTURES.values())
                            | set(hud_agony.TEXTURES.values())
                            | (hud_mapicons.TEXTURES if maps else frozenset()))
    p2 = {n: tex.pop(n) for n in list(tex) if n not in TEXTURES}
    missing = [n for n in TEXTURES if n not in tex]
    if missing:
        raise HudError(f"the game's HUD pictures have no {', '.join(missing)}")
    from . import place_card  # (rc2-auto-10) player 2's copy of the place-name card: its font and line art
    made["place_card"] = place_card.art(read, reader, out_dir, log)
    w, h = tex[HEART_FULL].width, tex[HEART_FULL].height
    if any((t.width, t.height) != (w, h) for t in tex.values()):
        raise HudError("the heart pictures are not all the same size")
    px = {n: texture.decode(t) for n, t in tex.items()}
    from . import hud_keys  # (rc2hud-8: player 2's key counter and floor label; reads its own text, review B2)
    made["keys"] = hud_keys.keys_art(read, _one(reader, BNTX), hud_keys.text_of(reader, read, lang), out_dir, log, parse_msbt)
    for q, rgba in enumerate(compose_hearts(px, w, h)):
        name = f"heart-{q}.png"
        _write(os.path.join(out_dir, name), texture.png(w, h, rgba))
        made["hearts"].append(name)
    from . import hud_hearts  # (rc2-auto-11) player 2's hearts with the game's empty look + low-health outline
    made["p2hearts"] = hud_hearts.heart_art(read, _one(reader, BNTX), out_dir, log)
    made["p2hud"] = p2_art(read, p2, out_dir, log)
    made["dpad"] = hud_dpad.dpad_art(read, p2, out_dir, log)
    made["agony"] = hud_agony.agony_art(read, p2, out_dir, log)
    made["dpad_ud"] = hud_dpad_ud.slot_art(read, p2, out_dir, log)
    mals = sarc.read(read(_one(reader, f"Mals/{lang}.Product.*.sarc.zs")))
    if LOCATIONS not in mals:
        raise HudError(f"the {lang} text has no {LOCATIONS}")
    places = place_names(parse_msbt(mals[LOCATIONS]), banc_scenes(reader))
    from . import hud_navi_hint  # (rc2hud-3: the rows' fairy icon, rest and hint looks; its own read of the pictures)
    made["navi"] = hud_navi_hint.navi_art_from(read(_one(reader, BNTX)), out_dir, log)
    _write(os.path.join(out_dir, "places.json"),
           json.dumps(places, ensure_ascii=False, indent=1, sort_keys=True).encode("utf-8"))
    made["places"] = len(places)
    made["guides"] = guide_words(mals, out_dir, log)
    from . import hud_docmd  # (rc2hud-10: each player's own action prompt, its pictures and words)
    made["docmd"] = hud_docmd.docmd_art(texture.read_bntx(read(_one(reader, BNTX)), set(hud_docmd.TEXTURES.values())),
                                        out_dir, log)
    made["docmd_words"] = hud_docmd.docmd_words(mals, out_dir, parse_msbt, log)
    from . import hud_mirror  # (rc2hud-10-b: the shared screens' copies in the other half, their pictures and words)
    made["mirror"] = hud_mirror.mirror_art(texture.read_bntx(read(_one(reader, BNTX)), set(hud_mirror.TEXTURES.values())), out_dir, log)
    made["mirror_words"] = hud_mirror.mirror_words(mals, out_dir, parse_msbt, log)
    made["maps"] = map_pictures(reader, read, out_dir, log) if maps else []
    made["map_icons"] = hud_mapicons.map_icons(reader, read, p2, out_dir, log) if maps else []   # (rc2hud-7)
    from . import hud_dungeonmap  # (rc2-b023: player 2's dungeon minimap, the game's floor pictures and room centres)
    made["dungeon_maps"] = hud_dungeonmap.dungeon_maps(reader, read, out_dir, log, shrink) if maps else []
    _write(os.path.join(out_dir, "hud.json"), json.dumps(made, indent=1).encode("utf-8"))
    log(f"co-op HUD: font, {len(made['hearts'])} hearts and {len(places)} place names "
        f"({lang}) in {out_dir}")
    return made


def guide_words(mals, out_dir, log=print):
    """guides.json: {CtrlGuide_00 label: the game's word, "Hold": its word} (each player's own control guide in split
    screen). Optional: without the guide's text nothing is written. Returns how many words."""
    if GUIDE_WORDS not in mals:
        log(f"co-op HUD: no {GUIDE_WORDS}: no control guide words (left out)")
        return 0
    words = {k: v for k, v in parse_msbt(mals[GUIDE_WORDS]).items() if v}
    hold_file, hold_label = HOLD_WORD
    if hold_file in mals:
        hold = parse_msbt(mals[hold_file]).get(hold_label)
        if hold:
            words["Hold"] = hold
    _write(os.path.join(out_dir, "guides.json"),
           json.dumps(words, ensure_ascii=False, indent=1, sort_keys=True).encode("utf-8"))
    return len(words)


def shrink(rgba, w, h, most):
    """The picture made at most `most` pixels across (and as many down, keeping its shape), each new pixel the mean
    of the whole pixels under it (alpha-weighted colour). Returns (rgba, w, h)."""
    k = max(1, -(-max(w, h) // most))
    if k == 1:
        return rgba, w, h
    nw, nh = w // k, h // k
    out = bytearray(nw * nh * 4)
    for y in range(nh):
        for x in range(nw):
            r = g = b = a = 0
            for yy in range(y * k, y * k + k):
                row = (yy * w + x * k) * 4
                for i in range(row, row + 4 * k, 4):
                    pa = rgba[i + 3]
                    r += rgba[i] * pa
                    g += rgba[i + 1] * pa
                    b += rgba[i + 2] * pa
                    a += pa
            o = (y * nw + x) * 4
            if a:
                out[o:o + 4] = bytes((r // a, g // a, b // a, a // (k * k)))
    return bytes(out), nw, nh


def map_pictures(reader, read, out_dir, log=print):
    """maps/<name>.png for every area's first minimap picture (MAP_DIR/Mini_<Location>_<Child|Adult>_00), made smaller.
    Optional: one that cannot be read is logged and left out. Returns the files."""
    made = []
    names = [f for f in reader.files(MAP_DIR) if f.startswith("Mini_") and f.endswith("_00.bntx.zs")]
    if not names:
        return made
    os.makedirs(os.path.join(out_dir, "maps"), exist_ok=True)
    for f in names:
        stem = f[:-len(".bntx.zs")]
        try:
            one = texture.read_bntx(read(f"{MAP_DIR}/{f}"))
            if not one:
                continue
            t = next(iter(one.values()))
            rgba, w, h = shrink(texture.decode(t), t.width, t.height, MAP_MAX)
        except (OSError, KeyError, ValueError, nup.NupError, texture.TextureError) as e:
            log(f"co-op HUD: no map picture {stem} ({e})")
            continue
        _write(os.path.join(out_dir, "maps", stem + ".png"), texture.png(w, h, rgba))
        made.append(f"maps/{stem}.png")
    log(f"co-op HUD: {len(made)} map pictures for player 2's minimap")
    return made


def crop(rgba, w, h, x0, width):
    """Columns x0 .. x0 + width of a w x h RGBA picture."""
    width = max(0, min(width, w - x0))
    return b"".join(rgba[(y * w + x0) * 4:(y * w + x0 + width) * 4] for y in range(h)), width


def p2_art(read, tex, out_dir, log=print):
    """Split screen, player 2's HUD: the magic bar, the rupee, the round button base, the B key and the item icons
    (P2_TEXTURES, MP_FILL, P2_ICONS). Each one is optional: a missing one is logged and left out. Returns the files."""
    made = []
    for out_name, name in P2_TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    if MP_FILL in tex:
        t = tex[MP_FILL]
        seg, w = crop(texture.decode(t), t.width, t.height, 0, MP_FILL_SEGMENT)
        if w > 0:
            _write(os.path.join(out_dir, "mp-fill.png"), texture.png(w, t.height, seg))
            made.append("mp-fill.png")
    made.extend(write_icons(read, out_dir, P2_ICONS, log))
    missing = [n for n in list(P2_TEXTURES) + ["mp-fill.png"] if n not in made]
    if missing:
        log(f"co-op HUD: player 2's HUD has no {', '.join(missing)} (left out)")
    return made


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def build_any(romfs, out_dir, lang=DEFAULT_LANG, log=print, maps=True):
    """build() from a .nup file or an extracted romfs folder."""
    if os.path.isfile(romfs) and nup.is_nup(romfs):
        with nup.Nup(romfs) as n:
            return build(NupReader(n), out_dir, lang, log, maps)
    return build(DirReader(romfs), out_dir, lang, log, maps)


def write_icons(read, out_dir, names, log=print):
    made = []
    icons = os.path.join(out_dir, "icons")
    os.makedirs(icons, exist_ok=True)
    for name in names:
        try:
            one = texture.read_bntx(read(f"{ICON_DIR}/{name}.bntx.zs"))
        except (OSError, KeyError, ValueError, nup.NupError) as e:
            log(f"co-op HUD: no icon {name} ({e})")
            continue
        if not one:
            continue
        t = next(iter(one.values()))
        _write(os.path.join(icons, name + ".png"), texture.png(t.width, t.height, texture.decode(t)))
        made.append(f"icons/{name}.png")
    return made


def bottle_icons(romfs, out_dir):
    # The local assembly already has a HUD pack. Update only these icons.
    reader = DirReader(romfs)
    try:
        from compression import zstd
    except ImportError:
        zstd = zs._zstd()
    # These particular UI textures do not use the game dictionary.
    made = write_icons(lambda path: zstd.decompress(reader.read(path)), out_dir, BOTTLE_ICONS)
    if len(made) != len(BOTTLE_ICONS):
        raise HudError("Incomplete bottle icon pack")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--romfs", required=True, help="the game's .nup file, or its extracted romfs folder")
    ap.add_argument("--out", required=True, help="the folder to write (made if missing)")
    ap.add_argument("--lang", default=DEFAULT_LANG, help="the game text language, e.g. USen, EUen, EUfr")
    ap.add_argument("--no-maps", action="store_true", help="leave out player 2's minimap pictures (maps/)")
    ap.add_argument("--bottles-only", action="store_true", help="update bottle icons from extracted romfs")
    a = ap.parse_args(argv)
    try:
        if a.bottles_only:
            bottle_icons(a.romfs, a.out)
            return 0
        build_any(a.romfs, a.out, a.lang, maps=not a.no_maps)
    except (HudError, texture.TextureError, nup.NupError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
