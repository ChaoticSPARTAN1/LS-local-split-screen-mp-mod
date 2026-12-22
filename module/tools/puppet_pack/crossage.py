"""Cross-age gear, as an optional data layer that is OFF unless installed. Credit: ChaoticSPARTAN1.

With the layer in the co-op mod folder an adult can equip the Kokiri Sword and the Deku Shield and wear the masks,
and a child can equip the Master Sword and the Mirror Shield. The two-handed swords stay adult only unless asked
for (`--two-handed`): a child has no animations for them in the game.

The idea, and which of the game's switches it takes (the pouch table's per-age "usable" flags and each item's
per-age equipment actor), were first shown in Playable Saria Mod 1.0 by Kurosu169. No file of that mod is read,
copied or shipped here: every file of the layer is made on the player's PC from the player's own game files.

What is changed, all of it read from the game's own data:
  UI/Pouch/PouchTable/PouchTable.game__ui__PouchTable.bgyml
      EquipmentArray[*].Actor[*] has IsUsableAdult / IsUsableChild (a missing key is "no"). FLAGS below are set.
  Pack/Actor/Item_<item>.pack.zs, member GameParameter/PlayerEquipmentActor/Item_<item>...bgyml
      {Adult: <actor param path>, Child: <actor param path>}: the actor a player of that age wears for the item.
      For every sword, shield and mask the table (after the edit) calls usable at an age, an item that has no entry
      for that age gets the other age's entry (the same piece: the Kokiri Sword and the eight masks have a Child
      entry only).
  The size table rows of the files that grew (rows.json; applied to the mod folder's own table by `install`).

It changes player 1's Link too (the pouch and the items are one for the save). Nothing is written into the game,
the kit or a mod folder by `build`: it writes a layer folder. `install` puts the layer into ONE mod folder's romfs
and `remove` takes it out again, file by file and row by row (crossage-installed.json remembers what was there).

    python -m puppet_pack.crossage build   --romfs <game romfs> --out <layer folder> [--two-handed]
    python -m puppet_pack.crossage install --romfs <game romfs> --layer <layer folder> --mod <mod romfs>
    python -m puppet_pack.crossage remove  --romfs <game romfs> --mod <mod romfs>
    python -m puppet_pack.crossage status  --mod <mod romfs>
"""
import argparse
import glob
import hashlib
import json
import os
import shutil
import sys

from . import byml, rstb, sarc, zs

TABLE_REL = "UI/Pouch/PouchTable/PouchTable.game__ui__PouchTable.bgyml"
EQUIP_DIR = "GameParameter/PlayerEquipmentActor/"
PACK_DICT = "pack.zsdic"
SIZE_MARGIN = 0x1000            # (build.py PACK_SIZE_MARGIN)
MARK = "crossage-installed.json"
LAYER_MARK = "crossage-layer.json"
AGES = ("Adult", "Child")

# (the piece's actor, the flag to set). One-handed swords and the shields: no new animation is needed.
FLAGS = (
    ("Weapon_Sword_Master", "IsUsableChild"),
    ("Weapon_Sword_Kokiri", "IsUsableAdult"),
    ("Weapon_Shield_Mirror", "IsUsableChild"),
    ("Weapon_Shield_Deku", "IsUsableAdult"),
)
# Only with --two-handed: a child has no two-handed sword animations in the game.
TWO_HANDED = (
    ("Weapon_Sword_Biggoron", "IsUsableChild"),
    ("Weapon_Sword_Giant", "IsUsableChild"),
    ("Weapon_Sword_BrokenGiant", "IsUsableChild"),
)
# The pieces whose per-age equipment actor is filled in: swords, shields, masks. Tunics, boots and gauntlets are
# cut for one age and stay as they are.
KINDS = ("Weapon_Sword_", "Weapon_Shield_", "Armor_Child_Mask_")


class CrossAgeError(ValueError):
    pass


def actor_param_path(actor):
    return f"Work/Actor/{actor}.engine__actor__ActorParam.gyml"


def edit_table(table, two_handed=False):
    """Sets the flags in a parsed pouch table, in place. Returns [(actor, flag)] actually changed.
    A wanted piece the table does not have is an error: the game is not the one this was written for."""
    want = dict.fromkeys(FLAGS + (TWO_HANDED if two_handed else ()))
    seen, changed = set(), []
    rows = table.get("EquipmentArray") if isinstance(table, dict) else None
    if not isinstance(rows, list):
        raise CrossAgeError("the pouch table has no EquipmentArray")
    for row in rows:
        for entry in row.get("Actor", []) if isinstance(row, dict) else []:
            name = entry.get("ActorShort")
            for actor, flag in want:
                if actor != name:
                    continue
                seen.add(actor)
                if entry.get(flag) is not True:
                    entry[flag] = True
                    changed.append((actor, flag))
    missing = sorted({a for a, _ in want} - seen)
    if missing:
        raise CrossAgeError("the pouch table has no " + ", ".join(missing))
    return changed


def usable(table):
    """{actor: set of ages} for the swords, shields and masks of a parsed pouch table."""
    out = {}
    for row in table.get("EquipmentArray", []):
        for entry in row.get("Actor", []) if isinstance(row, dict) else []:
            name = entry.get("ActorShort", "")
            if not name.startswith(KINDS):
                continue
            ages = out.setdefault(name, set())
            for age in AGES:
                if entry.get("IsUsable" + age) is True:
                    ages.add(age)
    return out


def edit_equipment_actor(doc, need):
    """`doc`: a parsed PlayerEquipmentActor ({Adult: path, Child: path}, either may be missing). `need`:
    {actor: ages} from usable(). An age the piece is usable at and has no entry for gets the entry of the age
    that has it, when that entry is the piece itself. Returns the ages added."""
    added = []
    if not isinstance(doc, dict):
        return added
    for actor, ages in need.items():
        path = actor_param_path(actor)
        have = [a for a in AGES if doc.get(a) == path]
        if not have:
            continue
        for age in AGES:
            if age in ages and age not in doc:
                doc[age] = path
                added.append(age)
    return added


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def _write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def _md5(data):
    return hashlib.md5(data).hexdigest()


def _game_table(romfs, dicts):
    found = sorted(glob.glob(os.path.join(romfs, "System", "Resource", "ResourceSizeTable.Product.*.rsizetable.zs")))
    if len(found) != 1:
        raise CrossAgeError(f"expected one size table under {romfs}/System/Resource, found {len(found)}")
    return found[0], rstb.Rstb.loads(dicts.decompress(_read(found[0])))


def grown_row(table, path, old_len, new_len):
    """The size table row for a game file that changed: nothing when it did not grow or the game has no row for
    it, else the game's row + the growth + a margin (as build.py does for the tables it rewrites)."""
    old = table.get(path)
    if old is None or new_len <= old_len:
        return None
    return {"path": path, "old": old, "new": old + (new_len - old_len) + SIZE_MARGIN}


def build(romfs, out, two_handed=False, log=print):
    """Writes the layer into `out` (must be empty or not there). Returns its manifest."""
    if not os.path.isfile(os.path.join(romfs, "Pack", "ZsDic.pack.zs")):
        raise CrossAgeError(f"{romfs} does not look like the game's romfs (no Pack/ZsDic.pack.zs)")
    if os.path.isdir(out) and os.listdir(out):
        raise CrossAgeError(f"{out} is not empty")
    dicts = zs.Dicts.from_romfs(romfs)
    _, table = _game_table(romfs, dicts)
    rows, files = [], []

    src = os.path.join(romfs, TABLE_REL)
    old = _read(src)
    packed = old[:4] == zs.ZSTD_MAGIC
    plain = dicts.decompress(old) if packed else old
    doc = byml.loads(plain)
    if byml.dumps(byml.loads(plain)) != plain:
        log("note: the pouch table is not byte-for-byte what this writer makes of it (same values, other layout)")
    changed = edit_table(doc, two_handed)
    need = usable(doc)
    new = byml.dumps(doc)
    if byml.loads(new) != doc:
        raise CrossAgeError("the pouch table does not read back as written")
    if changed:
        _write(os.path.join(out, "romfs", TABLE_REL), dicts.compress(new) if packed else new)
        files.append(TABLE_REL)
        row = grown_row(table, TABLE_REL, len(plain), len(new))
        if row:
            rows.append(row)
    for actor, flag in changed:
        log(f"pouch table: {actor} {flag} = true")

    items = []
    for pack_path in sorted(glob.glob(os.path.join(romfs, "Pack", "Actor", "Item_*.pack.zs"))):
        raw = _read(pack_path)
        members = sarc.read(dicts.decompress(raw))
        touched = {}
        for name, data in members.items():
            if not name.startswith(EQUIP_DIR):
                continue
            eq = byml.loads(data)
            added = edit_equipment_actor(eq, need)
            if added:
                touched[name] = (byml.dumps(eq), added)
        if not touched:
            continue
        old_plain = sarc.write(members)
        for name, (data, added) in touched.items():
            row = grown_row(table, name, len(members[name]), len(data))
            if row:
                rows.append(row)
            members[name] = data
        new_plain = sarc.write(members)
        rel = "Pack/Actor/" + os.path.basename(pack_path)
        _write(os.path.join(out, "romfs", rel), dicts.compress(new_plain, PACK_DICT))
        files.append(rel)
        row = grown_row(table, rel[:-3], len(old_plain), len(new_plain))
        if row:
            rows.append(row)
        item = os.path.basename(pack_path)[:-len(".pack.zs")]
        items.append(item)
        log(f"{item}: " + ", ".join(f"{a} entry added" for _, (_, added) in touched.items() for a in added))
    manifest = {
        "what": "cross-age gear layer (puppet_pack.crossage), made from the player's own game files",
        "credit": "ChaoticSPARTAN1; cross-age gear flags first shown in Playable Saria Mod 1.0 by Kurosu169",
        "two_handed": bool(two_handed),
        "flags": [list(c) for c in changed],
        "items": items,
        "files": {rel: _md5(_read(os.path.join(out, "romfs", rel))) for rel in files},
        "rows": rows,
    }
    _write(os.path.join(out, LAYER_MARK), json.dumps(manifest, indent=1).encode())
    log(f"layer: {len(files)} files, {len(rows)} size table rows -> {out}")
    return manifest


def _mod_table(mod):
    found = sorted(glob.glob(os.path.join(mod, "System", "Resource", "ResourceSizeTable.Product.*.rsizetable.zs")))
    if len(found) != 1:
        raise CrossAgeError(f"the mod folder must have its own size table (found {len(found)} under {mod})")
    return found[0]


def status(mod):
    mark = os.path.join(mod, MARK)
    return json.loads(_read(mark)) if os.path.isfile(mark) else None


def install(romfs, layer, mod, log=print):
    """The layer's files into `mod` (a mod folder's romfs) and its rows into that folder's size table."""
    if status(mod) is not None:
        raise CrossAgeError("already installed here (remove first)")
    manifest = json.loads(_read(os.path.join(layer, LAYER_MARK)))
    for rel, md5 in manifest["files"].items():
        if _md5(_read(os.path.join(layer, "romfs", rel))) != md5:
            raise CrossAgeError(f"the layer's {rel} is not the file it was built with")
        if os.path.exists(os.path.join(mod, rel)):
            raise CrossAgeError(f"the mod folder already has {rel}: not replaced (nothing was changed)")
    dicts = zs.Dicts.from_romfs(romfs)
    table_path = _mod_table(mod)
    raw = _read(table_path)
    table = rstb.Rstb.loads(dicts.decompress(raw))
    before = []
    for row in manifest["rows"]:
        was = table.get(row["path"])
        before.append({"path": row["path"], "was": was, "set": max(row["new"], was or 0)})
        table.set(row["path"], max(row["new"], was or 0))
    did = zs.frame_dict_id(raw)
    name = next((n for n, d in dicts.by_name.items() if d.dict_id() == did), None) if did else None
    done = {"files": dict(manifest["files"]), "rows": before, "table": os.path.basename(table_path),
            "table_md5_before": _md5(raw)}
    _write(os.path.join(mod, MARK), json.dumps(done, indent=1).encode())   # (first: a half-done install can be removed)
    for rel in manifest["files"]:
        os.makedirs(os.path.dirname(os.path.join(mod, rel)), exist_ok=True)
        shutil.copyfile(os.path.join(layer, "romfs", rel), os.path.join(mod, rel))
    if before:
        _write(table_path, dicts.compress(table.dumps(), name))
    log(f"cross-age gear ON in {mod}: {len(manifest['files'])} files, {len(before)} rows")
    return done


def remove(romfs, mod, log=print):
    """Takes out what install put in: our files (only while they are still ours), our rows (only while they still
    hold the value we set)."""
    done = status(mod)
    if done is None:
        log("cross-age gear is not installed here: nothing to do")
        return None
    kept = []
    for rel, md5 in done["files"].items():
        p = os.path.join(mod, rel)
        if not os.path.isfile(p):
            continue
        if _md5(_read(p)) != md5:
            kept.append(rel)
            continue
        os.remove(p)
        d = os.path.dirname(p)
        while d != mod and os.path.isdir(d) and not os.listdir(d):
            os.rmdir(d)
            d = os.path.dirname(d)
    if done["rows"]:
        dicts = zs.Dicts.from_romfs(romfs)
        table_path = os.path.join(mod, "System", "Resource", done["table"])
        raw = _read(table_path)
        table = rstb.Rstb.loads(dicts.decompress(raw))
        for row in done["rows"]:
            if row["was"] is not None and table.get(row["path"]) == row["set"]:
                table.set(row["path"], row["was"])
        did = zs.frame_dict_id(raw)
        name = next((n for n, d in dicts.by_name.items() if d.dict_id() == did), None) if did else None
        _write(table_path, dicts.compress(table.dumps(), name))
    os.remove(os.path.join(mod, MARK))
    for rel in kept:
        log(f"left in place (changed since the install): {rel}")
    log(f"cross-age gear OFF in {mod}")
    return kept


def main(argv=None):
    ap = argparse.ArgumentParser(prog="puppet_pack.crossage", description="Cross-age gear layer (off unless installed).")
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--romfs", required=True)
    b.add_argument("--out", required=True)
    b.add_argument("--two-handed", action="store_true")
    i = sub.add_parser("install")
    i.add_argument("--romfs", required=True)
    i.add_argument("--layer", required=True)
    i.add_argument("--mod", required=True)
    r = sub.add_parser("remove")
    r.add_argument("--romfs", required=True)
    r.add_argument("--mod", required=True)
    s = sub.add_parser("status")
    s.add_argument("--mod", required=True)
    a = ap.parse_args(argv)
    try:
        if a.cmd == "build":
            build(a.romfs, a.out, a.two_handed)
        elif a.cmd == "install":
            install(a.romfs, a.layer, a.mod)
        elif a.cmd == "remove":
            remove(a.romfs, a.mod)
        else:
            done = status(a.mod)
            print("cross-age gear: " + ("ON (%d files, %d rows)" % (len(done["files"]), len(done["rows"])) if done else "OFF"))
    except (CrossAgeError, OSError, ValueError, KeyError) as e:
        print(f"cross-age gear: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
