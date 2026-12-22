"""Split screen, player 2's minimap icons (lichii/hook/coop_local_map_icons.h): the game's own map icons for each area
(entrances, shops and other places, heart-piece and Gold Skulltula marks), for the co-op HUD pack (hud.py writes them
beside player 2's minimap pictures). Credit: ChaoticSPARTAN1 (stream rc2hud-7).

Writes (each optional: a missing picture is logged and its icons are left out):
  maps/icons/<MapIcon...>.png   each icon the areas use: the game's icon (UI/Layout2Archive's MapIcon* pictures) over
                                its shadow (the same name with "Sh", black at SHADOW_ALPHA as the HUD's hearts), made
                                at most 64 pixels across
  maps/icons.txt                every area's icons, one per line (below), from the area's own placements
                                (Banc/<Area>/<scene>_Static|Dynamic.bcett.byml)

icons.txt:
  # coop map icons 1
  scene <scene>                              (the Banc scene name, e.g. KakarikoVillage_Child)
  i <kind> <picture> <x> <z> <turn> <slot> <when>
    kind     e: an area exit (MapIconEntranceAnchor, IconType 0: the game's double arrow at the exit)
             d: a dungeon's door from outside (IconType 1)   x: a dungeon's way out (IconType 2)
             f: a place (MapIconFacilityAnchor: a shop, a minigame, a Great Fairy...)
             h: a heart piece taken (HeartPieceAnchor)       fh: a heart piece of a place, taken (drawn by the place)
             s: a Gold Skulltula taken (Enemy_Skulltula_Gold)
    x z      the placement, world metres
    turn     the icon's turn, degrees (IconRotate: 0 points up the map, counter-clockwise)
    slot     a place's heart: 0 or 1 (its order in the place's links); else 0
    when     "-" (always) or terms joined by "&", all true: b:<Bool flag name> | k:<64-bit key, 16 hex digits>

How the game's layout decides (UI/Layout2Archive, read for this tool):
  - PaMapIconFacility_00's Type: a step curve over MapIconAnchorType (keys FACILITY_KEYS) choosing one of its 31
    pictures (FACILITY_PICTURES, in that order); a type between keys keeps the key below's picture (17 Kakariko's
    potion shop = 16 the Market's). MapIconFacilityIsOpen names the Bool flag that shows it.
  - PaMapIconEntrance_00 has only the double arrow (MapIconArrow_00); IsVisible false hides one.
  - PaMapIconCollect_00 has only the "taken" pictures (...Check_00).
  - Game/MapMenuInfo's IsInvisibleMapIcon (the Lost Woods, the Haunted Wasteland: mazes) leaves an area's scenes out.

Nothing from the game is in this tool or in git: every picture and place comes from the files given.
"""
import os
import re

from . import byml, nup, texture

FORMAT = "# coop map icons 1"
ARROW = "MapIconArrow_00"
HEART = "MapIconCollectHeartPieceCheck_00"
SKULL = "MapIconCollectSkullSignCheck_00"
# PaMapIconFacility_00: the Type curve's keys and the picture each key chooses (read from the layout's animation).
FACILITY_KEYS = (1, 3, 4, 5, 6, 7, 8, 9, 11, 13, 14, 15, 16, 18, 20, 22, 23, 24, 26, 27, 28, 29, 30, 31, 32, 33, 34,
                 35, 36, 37, 38)
FACILITY_PICTURES = (
    "MapIconShopMask_00", "MapIconTraining_00", "MapIconShopBombchu_00", "MapIconMiniGameDampe_01",
    "MapIconMiniGameFrog_00", "MapIconMiniGameArchery_00", "MapIconMiniGameCocco_00", "MapIconMiniGameEpona_00",
    "MapIconGreatFairy_00", "MapIconKokiriShop_00", "MapIconGoronShop_00", "MapIconZolaShop_00",
    "MapIconShopMedicine_00", "MapIconShopGeneral_00", "MapIconMiniGameTarget_00", "MapIconMiniGameBowling_00",
    "MapIconShopTreasure_00", "MapIconSign_00", "MapIconMiniGameDampe_00", "MapIconMiniGameDiving_00",
    "MapIconMiniGameFishing_00", "MapIconObaba_00", "MapIconGhostShop_00", "MapIconSkullKid_00",
    "MapIconRunningRace_00", "MapIconSurfaceFair_00", "MapIconMagicBean_00", "MapIconCarpenter_00",
    "MapIconCarpenter_01", "MapIconCarpenter_02", "MapIconCarpenter_03")
ICON_MAX = 64
SHADOW_ALPHA = 0.55   # (hud.py's for the hearts' HeartSh_00: the game's "Sh" pictures are dark shadows)
MENU = "Game/MapMenuInfo/*.bgyml"
SCENE_FILE = re.compile(r"(.+?)_(Static|Dynamic)\.bcett\.byml(\.zs)?$")


def shadow_of(name):
    """The icon's white rim picture: "Sh" before the number (MapIconArrow_00 -> MapIconArrowSh_00)."""
    m = re.match(r"(.*?)(_\d+)$", name)
    return f"{m.group(1)}Sh{m.group(2)}" if m else name + "Sh"


def facility_picture(kind):
    """The place icon for a MapIconAnchorType (the layout's step curve), or None below the first key."""
    if not isinstance(kind, int) or kind < FACILITY_KEYS[0]:
        return None
    pick = None
    for key, pic in zip(FACILITY_KEYS, FACILITY_PICTURES):
        if key <= kind:
            pick = pic
    return pick


ICONS = (ARROW, HEART, SKULL) + FACILITY_PICTURES
TEXTURES = frozenset(ICONS) | frozenset(shadow_of(n) for n in ICONS)


def _num(v):
    return v.v if isinstance(v, byml._Num) else v


def _hash(a):
    h = _num(a.get("Hash"))
    return h if isinstance(h, int) else None


def _xz(a):
    t = a.get("Translate") or [0.0, 0.0, 0.0]
    return float(_num(t[0])), float(_num(t[2]))


def _links(a):
    out = []
    for link in a.get("Links") or []:
        d = _num(link.get("Dst")) if isinstance(link, dict) else None
        if isinstance(d, int):
            out.append(d)
    return out


def _flag(name):
    return f"b:{name}" if isinstance(name, str) and name and " " not in name else None


def _key(h):
    return f"k:{h:016x}"


def _both(*terms):
    terms = [t for t in terms if t]
    return "&".join(terms) if terms else "-"


def scene_icons(actors):
    """[(kind, picture, x, z, turn, slot, when)] for one scene's placements (Static and Dynamic together)."""
    by_hash = {}
    for a in actors:
        h = _hash(a)
        if h is not None:
            by_hash[h] = a
    out = []
    linked = {}   # heart anchor hash -> (place's icon index, slot)
    for a in actors:
        g = a.get("Gyaml", "")
        dy = a.get("Dynamic") or {}
        x, z = _xz(a)
        if g == "MapIconEntranceAnchor":
            if dy.get("IsVisible") is False:
                continue
            kind = {1: "d", 2: "x"}.get(_num(dy.get("IconType", 0)), "e")
            out.append([kind, ARROW, x, z, float(_num(dy.get("IconRotate", 0))) % 360.0, 0, "-"])
        elif g == "MapIconFacilityAnchor":
            pic = facility_picture(_num(dy.get("MapIconAnchorType")))
            if pic is None:
                continue
            when = _flag(dy.get("MapIconFacilityIsOpen"))
            out.append(["f", pic, x, z, 0.0, 0, when or "-"])
            for slot, d in enumerate(h for h in _links(a) if by_hash.get(h, {}).get("Gyaml") == "HeartPieceAnchor"):
                linked.setdefault(d, (len(out) - 1, slot))
    for a in actors:
        g = a.get("Gyaml", "")
        if g == "HeartPieceAnchor":
            dy = a.get("Dynamic") or {}
            taken = _flag(dy.get("HeartPieceAnchor_GameDataPath"))
            if taken is None:
                pieces = [d for d in _links(a) if "Heart_Piece" in by_hash.get(d, {}).get("Gyaml", "")]
                taken = _key(pieces[0]) if pieces else None
            if taken is None:
                continue
            h = _hash(a)
            if h in linked:
                i, slot = linked[h]
                place = out[i]
                out.append(["fh", HEART, place[2], place[3], 0.0, slot, _both(place[6] if place[6] != "-" else None, taken)])
            else:
                x, z = _xz(a)
                out.append(["h", HEART, x, z, 0.0, 0, taken])
        elif g == "Enemy_Skulltula_Gold":
            h = _hash(a)
            if h is not None:
                x, z = _xz(a)
                out.append(["s", SKULL, x, z, 0.0, 0, _key(h)])
    seen, unique = set(), []
    for icon in out:
        k = (icon[0], icon[1], round(icon[2], 1), round(icon[3], 1), icon[5], icon[6])
        if k not in seen:
            seen.add(k)
            unique.append(tuple(icon))
    return unique


def text(scenes):
    """icons.txt from {scene: [icons]} (scenes with none left out)."""
    lines = [FORMAT]
    for scene in sorted(scenes):
        icons = scenes[scene]
        if not icons:
            continue
        lines.append(f"scene {scene}")
        for kind, pic, x, z, turn, slot, when in icons:
            lines.append(f"i {kind} {pic} {x:.2f} {z:.2f} {turn:.1f} {slot} {when}")
    return "\n".join(lines) + "\n"


def hidden_scenes(menu_root):
    """The scenes of the areas whose map shows no icons (MapMenuInfo's IsInvisibleMapIcon): their BancName and
    ChangeBancInfo scenes."""
    out = set()
    for e in (menu_root or {}).get("MapMenuParamArray") or []:
        if not isinstance(e, dict) or e.get("IsInvisibleMapIcon") is not True:
            continue
        out.update(s for s in e.get("BancName") or [] if isinstance(s, str) and s)
        out.update(c["BancName"] for c in e.get("ChangeBancInfo") or [] if isinstance(c, dict) and isinstance(c.get("BancName"), str))
    return out


def icon_picture(main, rim):
    """The icon over its shadow (both RGBA, same size; the shadow's alpha drawn black at SHADOW_ALPHA), as (rgba, w, h)
    made at most ICON_MAX across."""
    from . import hud
    w, h, top = main
    rw, rh, under = rim if rim else (w, h, None)
    if under is None or (rw, rh) != (w, h):
        px = top
    else:
        out = bytearray(w * h * 4)
        for i in range(w * h):
            t, u = top[i * 4:i * 4 + 4], under[i * 4:i * 4 + 4]
            r, g, b, a = hud._over((t[0], t[1], t[2], t[3] / 255.0), (0, 0, 0, u[3] / 255.0 * SHADOW_ALPHA))
            out[i * 4:i * 4 + 4] = bytes((int(r + 0.5), int(g + 0.5), int(b + 0.5), int(a * 255 + 0.5)))
        px = bytes(out)
    return hud.shrink(px, w, h, ICON_MAX)


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def map_icons(reader, read, tex, out_dir, log=print):
    """maps/icons.txt and maps/icons/*.png from the areas' placements (`reader`: hud's DirReader/NupReader; `read`: a
    romfs path -> its bytes, decompressed) and the HUD's pictures `tex` (name -> texture, read by hud.build). Returns
    the files written."""
    made = []
    pics = {}
    for name in ICONS:
        if name not in tex:
            continue
        t = tex[name]
        try:
            main = (t.width, t.height, texture.decode(t))
            r = tex.get(shadow_of(name))
            rim = (r.width, r.height, texture.decode(r)) if r is not None else None
        except texture.TextureError as e:
            log(f"co-op HUD: map icons: no picture {name} ({e})")
            continue
        pics[name] = icon_picture(main, rim)
    hidden = set()
    for rel in reader.glob(MENU):
        try:
            hidden |= hidden_scenes(byml.loads(read(rel)))
        except (OSError, KeyError, ValueError, nup.NupError) as e:
            log(f"co-op HUD: map icons: {rel} not read ({e})")
    scenes = {}
    for d in reader.dirs("Banc"):
        files = {}
        for f in reader.files(f"Banc/{d}"):
            m = SCENE_FILE.match(f)
            if m:
                files.setdefault(m.group(1), []).append(f"Banc/{d}/{f}")
        for scene, paths in files.items():
            if scene in hidden:
                continue
            actors = []
            for p in sorted(paths):
                try:
                    root = byml.loads(read(p))
                except (OSError, KeyError, ValueError, nup.NupError) as e:
                    log(f"co-op HUD: map icons: {p} not read ({e})")
                    continue
                actors.extend(a for a in (root.get("Actors") or []) if isinstance(a, dict))
            icons = [i for i in scene_icons(actors) if i[1] in pics]
            if icons:
                scenes[scene] = icons
    if not scenes:
        log("co-op HUD: map icons: none (no icon pictures or no placements): player 2's minimap has none")
        return made
    os.makedirs(os.path.join(out_dir, "maps", "icons"), exist_ok=True)
    used = sorted({i[1] for icons in scenes.values() for i in icons})
    for name in used:
        rgba, w, h = pics[name]
        _write(os.path.join(out_dir, "maps", "icons", name + ".png"), texture.png(w, h, rgba))
        made.append(f"maps/icons/{name}.png")
    _write(os.path.join(out_dir, "maps", "icons.txt"), text(scenes).encode("utf-8"))
    made.append("maps/icons.txt")
    log(f"co-op HUD: map icons: {sum(len(v) for v in scenes.values())} in {len(scenes)} scenes, {len(used)} pictures"
        f"{f' (none in {len(hidden)} scenes the game shows none in)' if hidden else ''}")
    return made
