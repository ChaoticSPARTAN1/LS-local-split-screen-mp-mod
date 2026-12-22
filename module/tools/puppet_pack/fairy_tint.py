"""Saria's own fairy (CoopFairy_Saria) in the Kokiri fairies' colour, from the player's own game files.

The game's own Kokiri fairy of Saria, Npc_Fairy_Saria, is Navi's model (Npc_Navi) with the colour animation
Npc_Navi_Color held at frame 1: its ActorInfo row says ModelVariationFmabFrame 1.0, its GameActorInfo row says
ModelVariationAnims [... Frame 1.0], and its glow is the effect user Npc_Fairy. CoopFairy_Saria was made from the
cutscene Navi's rows, which have neither (frame 0, Navi's own colour) and Navi's glow, so in a game it looked as
white as Navi (seen 2026-11-20). Here its two rows take the game's own values from Npc_Fairy_Saria's rows, and
with glow "kokiri" its pack takes that actor's effect user.

Which model she is (found 2026-11-20 in the game's own model files, tools/bfres_names.py): the colour animation
Npc_Navi_Color names the materials Mt_Body, Mt_Body_AlphaMask and Mt_Wings. The gameplay model Npc_Navi (what
Npc_Fairy_Saria shows) has all three. The cutscene model Dm_Npc_Navi, which CoopFairy_Saria was made with, has
Mt_Body_Dm, Mt_Hair_Dm and Mt_Wings: only its wings can take the colour, its body stays Navi's. So with model "npc"
her ActorInfo row and her pack's own ModelInfo take the Kokiri fairy's model name (FmdbName Npc_Navi, the same model
project); with "dm" (as before) the model stays the cutscene one.

Navi is not touched: no row but CoopFairy_Saria's changes (checked: rows_differ_only_in), and no model, texture,
animation or effect file is written. The colour frame is each actor's own: the game shows Navi (frame 0) and the
Kokiri's fairies (frame 1) from the one model at the same time.

Credit: ChaoticSPARTAN1.

As a tool, on a COPY of an installed pack's tables, into a folder of its own (never into a kit or a mod folder):
  python3 -m puppet_pack.fairy_tint --game-romfs <romfs> --pack-romfs <the pack's romfs> --out <new folder>
                                    [--glow navi|kokiri] [--model dm|npc]
"""
import argparse
import glob
import hashlib
import os
import sys

FAIRY = "CoopFairy_Saria"
KOKIRI = "Npc_Fairy_Saria"
FRAME_KEY = "ModelVariationFmabFrame"
FMAB_KEY = "ModelVariationFmabName"
ANIMS_KEY = "ModelVariationAnims"
GLOWS = ("navi", "kokiri")
MODELS = ("dm", "npc")
MODEL_KEY = "FmdbName"
PROJECT_KEY = "ModelProjectName"
# The tables' entries in the size table were made with this much room over their size (build.PACK_SIZE_MARGIN);
# the tool leaves the size table alone, so the tables may grow by half of it at most.
ROOM = 0x800


class TintError(ValueError):
    pass


def glow_from(text):
    """COOP_FAIRY_GLOW: "" or "navi": Navi's glow, as before; "kokiri": the Kokiri fairies' own."""
    glow = text or "navi"
    if glow not in GLOWS:
        raise TintError(f"COOP_FAIRY_GLOW is {text!r}: one of {GLOWS}")
    return glow


def model_from(text):
    """COOP_FAIRY_MODEL: "" or "dm": the cutscene Navi's model, as before; "npc": the Kokiri fairies' own model."""
    model = text or "dm"
    if model not in MODELS:
        raise TintError(f"COOP_FAIRY_MODEL is {text!r}: one of {MODELS}")
    return model


def kokiri_model(row, kokiri_row):
    """The Kokiri fairy's model name, for a fairy of the same model project; refused when the two do not fit."""
    name = kokiri_row.get(MODEL_KEY)
    if not name:
        raise TintError(f"{KOKIRI}'s ActorInfo row has no {MODEL_KEY}")
    if row.get(PROJECT_KEY) != kokiri_row.get(PROJECT_KEY):
        raise TintError(f"{FAIRY} and {KOKIRI} are not of one model project "
                        f"({row.get(PROJECT_KEY)!r}, {kokiri_row.get(PROJECT_KEY)!r})")
    return name


def tint_actor_row(row, kokiri_row, glow="navi", model="dm"):
    """CoopFairy_Saria's ActorInfo row with the Kokiri fairy's colour frame (and, glow "kokiri", its effect user;
    model "npc", its model name)."""
    if FRAME_KEY not in kokiri_row:
        raise TintError(f"{KOKIRI}'s ActorInfo row has no {FRAME_KEY}")
    if row.get(FMAB_KEY) != kokiri_row.get(FMAB_KEY):
        raise TintError(f"{FAIRY} and {KOKIRI} do not share a colour animation "
                        f"({row.get(FMAB_KEY)!r}, {kokiri_row.get(FMAB_KEY)!r})")
    out = dict(row)
    out[FRAME_KEY] = kokiri_row[FRAME_KEY]
    if model_from(model) == "npc":
        out[MODEL_KEY] = kokiri_model(row, kokiri_row)
    if glow_from(glow) == "kokiri":
        if not kokiri_row.get("ELinkUserName"):
            raise TintError(f"{KOKIRI}'s ActorInfo row has no ELinkUserName")
        out["ELinkUserName"] = kokiri_row["ELinkUserName"]
    return out


def tint_game_row(grow, kokiri_grow):
    """CoopFairy_Saria's GameActorInfo row with the Kokiri fairy's own colour animation list."""
    anims = (kokiri_grow or {}).get(ANIMS_KEY)
    if not anims:
        raise TintError(f"{KOKIRI}'s GameActorInfo row has no {ANIMS_KEY}")
    out = dict(grow)
    out[ANIMS_KEY] = [dict(a) for a in anims]
    return out


def kokiri_glow_members(files, doc, kokiri_members):
    """Glow "kokiri": the pack's files and its actor param `doc` take the Kokiri fairy's own ELink and XLink params
    (the members of Npc_Fairy_Saria's pack). Returns the member names taken."""
    taken = []
    for key, folder in (("ELinkRef", "Component/ELink/"), ("XLinkRef", "Component/XLink/")):
        names = sorted(n for n in kokiri_members if n.startswith(folder))
        if len(names) != 1:
            raise TintError(f"{KOKIRI}'s pack has {len(names)} members under {folder}, wanted one")
        files[names[0]] = kokiri_members[names[0]]
        doc.setdefault("Components", {})[key] = "?" + names[0]
        taken.append(names[0])
    return taken


def npc_model_members(files, doc, model_name):
    """Model "npc": her pack's own ModelInfo (the one her actor param `doc` names) takes the model name. Returns the
    member's name. Only that one member's FmdbName changes."""
    from . import byml
    ref = str(doc.get("Components", {}).get("ModelInfoRef", ""))
    member = ref[1:] if ref.startswith("?") else ref
    if not member or member not in files or FAIRY not in member:
        raise TintError(f"{FAIRY}'s pack has no ModelInfo of its own ({ref!r})")
    info = byml.loads(files[member])
    if MODEL_KEY not in info:
        raise TintError(f"{member} has no {MODEL_KEY}")
    info = dict(info)
    info[MODEL_KEY] = model_name
    files[member] = byml.dumps(info)
    return member


def tint_rows(rows, grows, glow="navi", model="dm"):
    """The two tables' rows (lists of dicts with __RowId) with CoopFairy_Saria's rows tinted. New lists; every other
    row is the same object as before."""
    by = {r["__RowId"]: r for r in rows}
    gby = {r["__RowId"]: r for r in grows}
    for name, table in ((FAIRY, by), (KOKIRI, by), (FAIRY, gby), (KOKIRI, gby)):
        if name not in table:
            raise TintError(f"no row {name} in {'ActorInfo' if table is by else 'GameActorInfo'}")
    new_rows = [tint_actor_row(r, by[KOKIRI], glow, model) if r["__RowId"] == FAIRY else r for r in rows]
    new_grows = [tint_game_row(r, gby[KOKIRI]) if r["__RowId"] == FAIRY else r for r in grows]
    return new_rows, new_grows


def rows_differ_only_in(old, new, name=FAIRY):
    """Whether two row lists are the same rows in the same order but for the row `name`."""
    return len(old) == len(new) and all(a == b or (a.get("__RowId") == name and b.get("__RowId") == name)
                                        for a, b in zip(old, new))


def _md5(data):
    return hashlib.md5(data).hexdigest()


def main(argv=None):
    from . import build, byml, sarc, zs
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game-romfs", required=True)
    ap.add_argument("--pack-romfs", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--glow", default="navi", choices=GLOWS)
    ap.add_argument("--model", default="dm", choices=MODELS)
    a = ap.parse_args(argv)
    out, pack_romfs = os.path.realpath(a.out), os.path.realpath(a.pack_romfs)
    if out == pack_romfs or out.startswith(pack_romfs + os.sep) or os.path.exists(out) and os.listdir(out):
        raise TintError("--out must be a new, empty folder outside the pack")
    dicts = zs.Dicts.from_romfs(a.game_romfs)

    def one(pattern):
        got = glob.glob(os.path.join(pack_romfs, pattern))
        if len(got) != 1:
            raise TintError(f"{len(got)} files match {pattern} in the pack")
        return got[0]

    ai_path, gai_path = one("RSDB/ActorInfo.Product.*.rstbl.byml.zs"), one("RSDB/GameActorInfo.Product.*.rstbl.byml.zs")
    ai_raw, gai_raw = build.read(ai_path), build.read(gai_path)
    ai_old, gai_old = dicts.decompress(ai_raw), dicts.decompress(gai_raw)
    rows, grows = byml.loads(ai_old), byml.loads(gai_old)
    new_rows, new_grows = tint_rows(rows, grows, a.glow, a.model)
    if not (rows_differ_only_in(rows, new_rows) and rows_differ_only_in(grows, new_grows)):
        raise TintError("a row other than CoopFairy_Saria's would change")
    written = []
    for path, raw, old, new in ((ai_path, ai_raw, ai_old, byml.dumps(new_rows)),
                                (gai_path, gai_raw, gai_old, byml.dumps(new_grows))):
        if len(new) - len(old) > ROOM:
            raise TintError(f"{os.path.basename(path)} grows by {len(new) - len(old)} bytes: make the pack again")
        back = byml.loads(new)
        if not rows_differ_only_in(byml.loads(old), back):
            raise TintError(f"{os.path.basename(path)} does not read back as written")
        dst = os.path.join(out, os.path.relpath(path, pack_romfs))
        build.write(dst, build.recompress(dicts, raw, new))
        written.append((dst, raw, build.read(dst), len(old), len(new)))
    if a.glow == "kokiri" or a.model == "npc":
        pack_path = os.path.join(pack_romfs, "Pack", "Actor", f"{FAIRY}.pack.zs")
        raw = build.read(pack_path)
        files = dict(sarc.read(dicts.decompress(raw)))
        old_size = len(sarc.write(files))
        ap_path = build.actor_param_path(FAIRY)
        doc = byml.loads(files[ap_path])
        taken = []
        if a.glow == "kokiri":
            kokiri = sarc.read(dicts.decompress(build.read(os.path.join(a.game_romfs, "Pack", "Actor", f"{KOKIRI}.pack.zs"))))
            taken = kokiri_glow_members(files, doc, kokiri)
        if a.model == "npc":
            by_old = {r["__RowId"]: r for r in rows}
            member = npc_model_members(files, doc, kokiri_model(by_old[FAIRY], by_old[KOKIRI]))
            print(f"{FAIRY}.pack: {member} names the model {by_old[KOKIRI][MODEL_KEY]}")
        files[ap_path] = byml.dumps(doc)
        pack = sarc.write(files)
        if len(pack) - old_size > ROOM:
            raise TintError(f"the pack grows by {len(pack) - old_size} bytes: make the pack again")
        dst = os.path.join(out, "Pack", "Actor", f"{FAIRY}.pack.zs")
        build.write(dst, dicts.compress(pack, build.PACK_DICT))
        written.append((dst, raw, build.read(dst), old_size, len(pack)))
        if taken:
            print(f"{FAIRY}.pack: glow members {taken}")
    by, gby = {r['__RowId']: r for r in new_rows}, {r['__RowId']: r for r in new_grows}
    print(f"{FAIRY} ActorInfo: {FRAME_KEY} {by[FAIRY][FRAME_KEY]!r}, ELinkUserName {by[FAIRY].get('ELinkUserName')!r}, "
          f"{MODEL_KEY} {by[FAIRY].get(MODEL_KEY)!r}")
    print(f"{FAIRY} GameActorInfo: {ANIMS_KEY} {gby[FAIRY][ANIMS_KEY]!r}")
    print(f"every other row unchanged: {len(rows) - 1} ActorInfo rows, {len(grows) - 1} GameActorInfo rows "
          f"(Npc_Navi, Dm_Npc_Navi and {KOKIRI} among them)")
    for dst, before, after, old_size, new_size in written:
        print(f"wrote {dst}: {old_size} -> {new_size} bytes unpacked, md5 {_md5(before)} -> {_md5(after)}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except TintError as e:
        print(f"fairy tint: {e}", file=sys.stderr)
        sys.exit(1)
