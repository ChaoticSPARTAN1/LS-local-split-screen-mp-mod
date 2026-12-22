"""Saria as a puppet (CoopSaria_Child): the child puppet's pack (Link's AS, equipment, bone binds and sounds) with
Saria's model and her cloth physics (the skirt, hair and accessories are simulated cloth with collision capsules on
her body, PhysicsRef -> ControllerSet -> Cloth). Her NPC AI is left out, so nothing of hers animates the body: the
module copies the other player's pose onto it by bone name (lichii/hook/coop_pose.cpp, retarget; the body bones of
Player_Child and Npc_Kokiri_WC_Saria have the same names and bind orientations).

Everything here is read from the player's own game files when the pack is built, as the rest of the pack.
"""
import os
import struct

from . import byml, sarc, tunic, tunic_extra

SOURCE = "Npc_Kokiri_Saria_Child"     # Saria's actor: her model and physics come from its pack
ACTOR = "CoopSaria_Child"             # not CoopPuppet_Child_<x>: the module takes that for a tunic colour
TAKE = ("ModelInfoRef", "PhysicsRef")
# Her model as a project of the puppet's own (Model/CoopSaria.Npc_Kokiri_WC_Saria.bfres): her waist mount Pod_B
# renamed Pod_A, so the sheaths (SheathParam BindBoneName Pod_A, shared by every sheath) and the sheathed shield
# (EquipmentUser ShieldSheathedBoneName Pod_A) have their bone; no mesh is weighted to it, and the module holds it
# where Link's Pod_A is on his back (coop_pose.cpp, the back mount). NPC Saria keeps her own model.
MODEL_SRC = "Model/Npc_Kokiri_WC_Saria.Npc_Kokiri_WC_Saria.bfres.zs"
MODEL_PROJECT = "CoopSaria"
# Bones Link's equipment finds on its wearer by code that her skeleton lacks, each given the name of a spare bone of
# hers (no mesh weighted to it, a leaf no animation of the puppet moves); the module holds it where Link's is
# (coop_pose.cpp, mounts). Ph_ArmStrap: a shield's strap (its bone ArmStrap, IsForProgrammer) is put on the wearer's
# Ph_ArmStrap; without one the strap's vertices went to the world's origin (long lines from her shield, 2026-11-15).
# Head_2: every mask but the Bunny Hood is one rigid piece on Link's Head_2 (the game's Armor_Child_Mask_* models);
# her stand-in is the loose end of her left boot's lace, held on her Head and sized with it (coop_pose.cpp, mounts;
# lichii/hook/coop_saria_outfit.h). The Bunny Hood's ears are skinned to two more bones of Link's: not worn on her.
SPARE_BONES = (("Skirt_3_Front", "Ph_ArmStrap"), ("Ph_Boots_Rope_1_L", "Head_2"))
PLAIN = "CoopSaria_Child_Plain"
ADULT = "CoopSaria_Adult"             # the same actors for an adult player's puppet: her grown-up voice (add)
# Her own outfit in the Goron and Zora tunics' colours (CoopSaria_Child_Goron / _Zora): Link's tunic models are his
# cut with his cap, bound to ~100 bones she does not have (they looked broken on her, 2026-11-15), so the module wears
# none of them on her and picks one of these instead (coop_puppet.cpp, DressSaria). Only the green of her outfit
# textures changes (tunic_extra: block end colours, in place), to the cloth colour of the game's own tunic texture
# (Mt_Angin_Armor_Adult_*_Alb, measured from its blocks), every texture against one shared green average so her
# vest, shorts and trim keep their shades against each other. The copies are named as long as hers (Saria -> SarGo).
OUTFITS = {"Goron": ("SarGo", (95, 24, 27)), "Zora": ("SarZo", (62, 92, 143))}
OUTFIT_TEX = ("Mt_Vest_Npc_Kokiri_WC_Saria_Alb", "Mt_ClothParts_Npc_Kokiri_WC_Saria_Alb",
              "Mt_AnginParts_Npc_Kokiri_WC_Saria_Alb", "Npc_Kokiri_WC_Saria_Angin_Tile_A_Dark_Alb",
              "Npc_Kokiri_WC_Saria_Angin_Tile_A_Light_Alb")


# The vest's other maps, one copy per outfit (written by saria-tools/texture: texmaps.py + install_v2.py): her
# chest curls are moved and new raised thread is added on the outfits, so their normal, roughness and AO must
# change with the colour (ChaoticSPARTAN1, 2026-11-15: the old curls would show in the lighting). Here: renamed copies.
OUTFIT_MAPS = ("Mt_Vest_Npc_Kokiri_WC_Saria_Nrm", "Mt_Vest_Npc_Kokiri_WC_Saria_Rgh", "Mt_Vest_Npc_Kokiri_WC_Saria_AO")


def outfit_maps(romfs, dicts, out_romfs, table, build, outfit, log=print):
    tag = OUTFITS[outfit][0]; names = {}
    for name in OUTFIT_MAPS:
        path = os.path.join(romfs, "Tex", f"{name}.bntx.zs")
        if not os.path.isfile(path):
            log(f"Saria {outfit} outfit: no Tex/{name}.bntx.zs in this romfs, her own {name[-3:]} map kept")
            continue
        raw = build.read(path); data = dicts.decompress(raw)
        new = name.replace("Saria", tag, 1)
        dst = f"Tex/{new}.bntx.zs"
        build.write(os.path.join(out_romfs, dst), build.recompress(dicts, raw, tunic.rename(data, name, new, at_least=1)))
        table.add_new(build.strip_zs(dst), table.get(f"Tex/{name}.bntx") or len(data))
        names[name] = new
    return names


def _green_ends(data):
    fmt, start, end = tunic._brti(data)
    if tunic_extra.ASTC_FIRST <= fmt <= tunic_extra.ASTC_LAST:
        ends = []
        for p in range(start, end - 15, 16):
            ends += tunic_extra._astc_ends(int.from_bytes(data[p:p + 16], "little"))
        return ends
    got = tunic_extra._bc_blocks(data)
    if got is None:
        raise ValueError(f"texture format 0x{fmt:02x} is not BC1, BC3 or ASTC")
    ends = []
    for q in got[1]:
        c0, c1 = struct.unpack_from("<HH", data, q)
        if c0 or c1:
            ends += [tunic.unpack565(c0), tunic.unpack565(c1)]
    return ends


def outfit_textures(romfs, dicts, out_romfs, table, build, outfit, log=print):
    """Writes her outfit textures recoloured for `outfit` as Tex/<name with Saria -> SarGo>.bntx.zs; returns
    {her name: the copy's name}, or None when this romfs lacks one of them."""
    tag, target = OUTFITS[outfit]
    raws, datas = {}, {}
    for name in OUTFIT_TEX:
        path = os.path.join(romfs, "Tex", f"{name}.bntx.zs")
        if not os.path.isfile(path):
            log(f"Saria {outfit} outfit: no Tex/{name}.bntx.zs in this romfs, left out")
            return None
        raws[name] = build.read(path)
        datas[name] = dicts.decompress(raws[name])
    greens = []
    for data in datas.values():
        greens += _green_ends(data)
    base = tunic_extra._green_luma(greens)
    names = {}
    for name, data in datas.items():
        fmt = tunic._brti(data)[0]
        if tunic_extra.ASTC_FIRST <= fmt <= tunic_extra.ASTC_LAST:
            out = tunic_extra._astc_recolor(data, target, base)
        else:
            out = tunic_extra._bc_recolor(data, target, base)
        new = name.replace("Saria", tag, 1)
        out = tunic.rename(out, name, new, at_least=1)
        dst = f"Tex/{new}.bntx.zs"
        build.write(os.path.join(out_romfs, dst), build.recompress(dicts, raws[name], out))
        table.add_new(build.strip_zs(dst), table.get(f"Tex/{name}.bntx") or len(out))
        names[name] = new
    return names   # (research) the same without physics: does her gear attach then?
# Her physics set as the puppet's own: only CLOTH_KEYS (cloth, cloth reactions, helper bones). Her full set (character
# body, sensors, foot and look IK) drew her turned by the body, not where the puppet faced, and reset her pose.
CLOTH_KEYS = ("Cloth", "ClothAdvandecOption", "ClothList", "ClothReaction", "HelperBoneControlBoneGroup",
              "HelperBoneList")


def add(build, romfs, out_romfs, dicts, table, ai_rows, sound, sound_user, basic_xlink, log=print, gai_rows=None):
    """Both actors: [(made, row, grow)] (CoopSaria_Child with her cloth, CoopSaria_Child_Plain without)."""
    out = []
    # Her own voice (saria_voice.py): SLink users of hers, Link's users with every voice clip made from Saria's own
    # recorded voice: CoopSaria_Child (her girl's voice, for a child Link's sounds) and CoopSaria_Adult (grown up, for
    # an adult Link's). Each Saria actor is made twice, CoopSaria_Child* and CoopSaria_Adult* (ADULT), the same but for
    # the user; the module wears the adult one for a player who is adult (coop_puppet.cpp, DressSaria). Only with the
    # puppets' sounds on and no test user named; on any trouble she keeps Link's voice and there are no adult actors.
    voices = None
    if sound and not sound_user and os.path.isfile(os.path.join(romfs, "Pack", "Actor", f"{SOURCE}.pack.zs")):
        try:   # (numpy: a builder Python without it builds the pack as before)
            from . import saria_voice
        except ImportError as e:
            log(f"saria voice: left out ({e}); the Saria puppets keep Link's voice")
        else:
            voices = saria_voice.write(build, romfs, out_romfs, dicts, table, log)
    jobs = [(ACTOR, TAKE, True, None), (PLAIN, ("ModelInfoRef",), False, None)]   # (her cloth only: her full physics set turned her body)
    jobs += [(f"{ACTOR}_{o}", TAKE, True, o) for o in OUTFITS]
    jobs = [(actor, take, cloth, outfit, sound_user or (voices or {}).get("Child")) for actor, take, cloth, outfit in jobs]
    if voices:
        jobs += [(ADULT + actor[len(ACTOR):], take, cloth, outfit, voices["Adult"]) for actor, take, cloth, outfit, _ in jobs]
    for actor, take, cloth, outfit, user in jobs:
        got = add_one(build, romfs, out_romfs, dicts, table, ai_rows, sound, user, basic_xlink, log,
                      actor, take, cloth, outfit)
        if got:
            got[0]["sound_user"] = user
            # (GameActorInfo: Saria's collision layer for a puppet with her physics; not her NPC fields, which would
            # make the puppet someone to talk to)
            src_g = (gai_rows or {}).get(SOURCE, {})
            if "PhysicsRef" in take and "MainRigidBodyLayer" in src_g:
                got[2]["MainRigidBodyLayer"] = src_g["MainRigidBodyLayer"]
            out.append(got)
    fairy = add_fairy(build, romfs, out_romfs, dicts, table, ai_rows, log, gai_rows)
    if fairy:
        out.append(fairy)
    return out


# Link's EquipmentUserParam chain binds accessories to bones her skeleton does not have (Pod_B, Link's waist mount,
# which her model copy has renamed Pod_A; Ph_Bangle, child Link's bracelet bone). A gear bone her model lacks left
# all of her gear unattached (the shield on the ground under her, no sword), so the puppet has its own
# EquipmentUserParam, a child of Link's, with those binds moved to the bone each hangs off on Link.
# (Ph_Bangle sits 0.113 m down Link's forearm from the elbow; on Arm_2_L the bracelet sat at her elbow, 2026-11-15.
# Her Ph_Wrist_Assist_B_L is 0.126 m down hers, turned as Link's bangle at bind, and follows the forearm's twist.)
BONE_SWAP = {"Pod_B": "Waist", "Ph_Bangle": "Ph_Wrist_Assist_B_L"}


def own_equipment(build, files, doc, actor, log=print):
    """An EquipmentUserParam of the actor's own: Link's, with every bone bind in BONE_SWAP moved."""
    ref = doc["Components"].get("EquipmentUserRef")
    member = build.ref_to_member(ref)
    if not member or member not in files:
        return
    merged, chain, p = {}, [], member
    while p and p in files:
        d = byml.loads(files[p]); chain.append(d); p = build.ref_to_member(d.get("$parent"))
    for d in reversed(chain):
        merged.update(d)
    own = dict(chain[0])
    moved = []
    for k, v in merged.items():
        if k.endswith("BoneName") or "BoneName" in k:
            if isinstance(v, str) and v in BONE_SWAP:
                own[k] = BONE_SWAP[v]; moved.append(f"{k} {v}->{BONE_SWAP[v]}")
    if not moved:
        return
    own_member = f"Component/EquipmentUserParam/{actor}.game__component__EquipmentUserParam.bgyml"
    files[own_member] = byml.dumps(own)   # (no size-table row: a pack member)
    doc["Components"]["EquipmentUserRef"] = "?" + own_member
    log(f"{actor}: gear binds moved to her bones: {', '.join(moved)}")


# --- the skeleton's name dictionary ---
# A bfres finds a bone by name through a crit-bit trie (ResDic) whose bits count from the END of the name; renaming
# Pod_B to Pod_A in place changes a bit the trie tests, so the game's own lookup found neither name and every piece of
# gear bound to the mount lay at her feet (2026-11-15). After the rename the trie is built again over the same names,
# in the same order (built from the game's own files this gives back their dictionaries exactly).

def _dic_bit(b, ref):
    i = ref >> 3
    return (b[len(b) - 1 - i] >> (ref & 7)) & 1 if i < len(b) else 0


def dic_nodes(keys):
    """[(ref, left, right)] for a ResDic's nodes 0..n over `keys` (bytes), in order."""
    ref, child, key = [-1], [[0, 0]], [b""]
    for k in keys:
        cur, nxt = 0, child[0][0]
        while ref[cur] < ref[nxt]:
            cur, nxt = nxt, child[nxt][_dic_bit(k, ref[nxt])]
        r = next((i for i in range(max(len(k), len(key[nxt])) * 8)
                  if _dic_bit(k, i) != _dic_bit(key[nxt], i)), None)
        if r is None:
            raise ValueError(f"name {k!r} twice in one dictionary")
        cur, nxt = 0, child[0][0]
        while ref[cur] < ref[nxt] and ref[nxt] < r:
            cur, nxt = nxt, child[nxt][_dic_bit(k, ref[nxt])]
        new = len(ref)
        ref.append(r); key.append(k)
        c = [0, 0]; c[_dic_bit(k, r)] = new; c[1 - _dic_bit(k, r)] = nxt
        child.append(c)
        child[cur][0 if cur == 0 else _dic_bit(k, ref[cur])] = new
    return [(r & 0xFFFFFFFF, c[0], c[1]) for r, c in zip(ref, child)]


def dic_find(data, off, name):
    """The node index the game's lookup reaches for `name` in the ResDic at `off`, or None."""
    k = name.encode()
    def node(i):
        r, l, rt, ko = struct.unpack_from("<IHHQ", data, off + 8 + 16 * i)
        return (-1 if r == 0xFFFFFFFF else r), l, rt, ko
    prev, cur = 0, node(0)[1]
    while node(prev)[0] < node(cur)[0]:
        prev, cur = cur, (node(cur)[2] if _dic_bit(k, node(cur)[0]) else node(cur)[1])
    ko = node(cur)[3]
    n = struct.unpack_from("<H", data, ko)[0] if ko else 0
    return cur if ko and data[ko + 2:ko + 2 + n] == k else None


def rename_shorter(data, old, new):
    """`data` with the one length-prefixed name `old` (u16 length, the name, NUL) renamed `new`, no longer than `old`,
    in place (the rest of its old room zeroed; nothing moves). Rebuild the dictionary after (rebuild_bone_dic)."""
    if len(new) > len(old):
        raise ValueError(f"{new} is longer than {old}")
    a = struct.pack("<H", len(old)) + old.encode() + b"\0"
    if data.count(a) != 1:
        raise ValueError(f"expected one '{old}' name, found {data.count(a)}")
    b = struct.pack("<H", len(new)) + new.encode() + b"\0"
    return data.replace(a, b + b"\0" * (len(a) - len(b)))


def material_cutout(data, material):
    """`data` with `material` drawn as a cut-out (render mode "mask", alpha test on) instead of "opaque": its texture's
    zero alpha is then a hole, as in her hair and AnginParts, not black. In place: the two render-info values are
    pointed at the "mask" and "true" strings the file already has (2026-11-15: the outfits' fringe drew black)."""
    out = bytearray(data)
    mo = out.index(b"FMDL")
    mat = struct.unpack_from("<Q", out, mo + 0x38)[0]; nm = struct.unpack_from("<H", out, mo + 0x6C)[0]
    def sat(o):
        n = struct.unpack_from("<H", out, o)[0]
        return bytes(out[o + 2:o + 2 + n]).decode("utf8", "replace")
    def string_at(word):
        pat = struct.pack("<H", len(word)) + word.encode() + b"\0"
        at = bytes(out).find(pat)
        if at < 0:
            raise ValueError(f"no '{word}' string in the model")
        return at
    stride = bytes(out).find(b"FMAT", mat + 4) - mat
    for i in range(nm):
        f = mat + stride * i
        if out[f:f + 4] != b"FMAT" or sat(struct.unpack_from("<Q", out, f + 8)[0]) != material:
            continue
        blk = struct.unpack_from("<Q", out, f + 0x40)[0]
        vals = [struct.unpack_from("<Q", out, blk + 8 * k)[0] for k in range(20)]
        names = [sat(v) if 0 < v < len(out) - 2 else "" for v in vals]
        if "opaque" not in names:
            raise ValueError(f"{material}: no 'opaque' render mode ({names})")
        k = names.index("opaque")
        if names[k + 4] != "false" or names[k + 3] != "lequal":
            raise ValueError(f"{material}: render info not laid out as expected ({names})")
        struct.pack_into("<Q", out, blk + 8 * k, string_at("mask"))
        struct.pack_into("<Q", out, blk + 8 * (k + 4), string_at("true"))
        return bytes(out)
    raise ValueError(f"no material {material}")


def reparent_bone(data, bone_name, parent_name):
    """Reparent `bone_name` directly under `parent_name` with zero local translation and identity rotation,
    matching Player_Child's Head_2 under Head so all masks bind cleanly with zero boot-lace cloth interference."""
    out = bytearray(data)
    mo = out.index(b"FMDL")
    sk = struct.unpack_from("<Q", out, mo + 0x18)[0]
    dic_off = struct.unpack_from("<Q", out, sk + 0x08)[0]
    boff = struct.unpack_from("<Q", out, sk + 0x10)[0]
    bcnt = struct.unpack_from("<i", out, dic_off + 4)[0]
    idx_map = {}
    for i in range(bcnt):
        no = struct.unpack_from("<Q", out, boff + i * 0x58)[0]
        nl = struct.unpack_from("<H", out, no)[0]
        idx_map[bytes(out[no + 2:no + 2 + nl]).decode("utf8", "replace")] = i
    if bone_name not in idx_map or parent_name not in idx_map:
        return bytes(out)
    bi, pi = idx_map[bone_name], idx_map[parent_name]
    b = boff + bi * 0x58
    struct.pack_into("<h", out, b + 0x22, pi)
    struct.pack_into("<I", out, b + 0x2c, 0x0f801001)
    struct.pack_into("<3f", out, b + 0x30, 1.0, 1.0, 1.0)
    struct.pack_into("<4f", out, b + 0x3c, 0.0, 0.0, 0.0, 1.0)
    struct.pack_into("<3f", out, b + 0x4c, 0.0, 0.0, 0.0)
    return bytes(out)


def rebuild_bone_dic(data):
    """`data` (a bfres with one model) with its skeleton's bone dictionary built again for the names it now has."""
    out = bytearray(data)
    mo = out.index(b"FMDL")
    sk = struct.unpack_from("<Q", out, mo + 0x18)[0]
    if out[sk:sk + 4] != b"FSKL":
        raise ValueError("no skeleton where the model says")
    off = struct.unpack_from("<Q", out, sk + 8)[0]
    count = struct.unpack_from("<i", out, off + 4)[0]
    keys = []
    for i in range(1, count + 1):
        ko = struct.unpack_from("<Q", out, off + 8 + 16 * i + 8)[0]
        n = struct.unpack_from("<H", out, ko)[0]
        keys.append(bytes(out[ko + 2:ko + 2 + n]))
    for i, (r, l, rt) in enumerate(dic_nodes(keys)):
        struct.pack_into("<IHH", out, off + 8 + 16 * i, r, l, rt)
    for i, k in enumerate(keys):   # every bone found again by its name
        if dic_find(out, off, k.decode()) != i + 1:
            raise ValueError(f"the bone dictionary does not find {k.decode()} after the rename")
    return bytes(out)


def member_of(work_path):
    """Work/<x>.gyml -> the pack member <x>.bgyml"""
    p = work_path[len("Work/"):] if work_path.startswith("Work/") else work_path
    return p[:-len(".gyml")] + ".bgyml" if p.endswith(".gyml") else p


def cloth_only(build, files, saria, table, actor):
    """A PhysicsParam and ControllerSet of the actor's own with only CLOTH_KEYS of Saria's set (merged with its
    parents in the pack); returns the ActorParam ref of the new PhysicsParam."""
    set_path = "Phive/ControllerSetParam/Npc_Kokiri_WC_Saria.phive__ControllerSetParam.bgyml"
    merged = {}
    chain, p = [], set_path
    while p and p in saria:
        d = byml.loads(saria[p]); chain.append(d); p = member_of(d["$parent"]) if d.get("$parent") else None
    for d in reversed(chain):
        merged.update(d)
    own_set = {k: merged[k] for k in CLOTH_KEYS if k in merged}   # (her cloth only: no body, sensors or IK)
    set_member = f"Phive/ControllerSetParam/{actor}.phive__ControllerSetParam.bgyml"
    phys_member = f"Component/Physics/{actor}.engine__component__PhysicsParam.bgyml"
    base = byml.loads(saria["Component/Physics/Npc_Kokiri_WC.engine__component__PhysicsParam.bgyml"])
    phys = {k: v for k, v in base.items() if k != "$parent"}
    phys["ControllerSetPath"] = "Work/" + set_member[:-len(".bgyml")] + ".gyml"
    for member, doc in ((set_member, own_set), (phys_member, phys)):
        data = byml.dumps(doc)
        files[member] = data   # (no size-table row: a row for a pack member makes the game drop the create)
    return "?" + phys_member


def add_one(build, romfs, out_romfs, dicts, table, ai_rows, sound, sound_user, basic_xlink, log, ACTOR, TAKE,
            cloth=False, outfit=None):
    """Writes Pack/Actor/CoopSaria_Child.pack.zs; returns (made entry, ActorInfo row, GameActorInfo row), or None
    when this romfs has no Saria."""
    src = os.path.join(romfs, "Pack", "Actor", f"{SOURCE}.pack.zs")
    link_src = os.path.join(romfs, "Pack", "Actor", "Player_Child.pack.zs")
    if not os.path.isfile(src) or SOURCE not in ai_rows or "Player_Child" not in ai_rows:
        log(f"{ACTOR}: no {SOURCE} in this romfs, left out")
        return None
    link_members = sarc.read(dicts.decompress(build.read(link_src)))
    pack, ap, names, keys = build.build_pack(link_members, "Child", sound, False, sound_user, ACTOR, None,
                                             basic_xlink=basic_xlink)
    files = sarc.read(pack)
    saria = sarc.read(dicts.decompress(build.read(src)))
    comps = build.flatten_actor_param(saria, SOURCE)
    ap_path = build.actor_param_path(ACTOR)
    doc = byml.loads(files[ap_path])
    for key in TAKE:
        ref = comps.get(key)
        if not ref:
            raise build.BuildError(f"{SOURCE} has no {key}")
        doc["Components"][key] = ref
        for path, data in build.collect_members(saria, {key: ref}).items():
            files.setdefault(path, data)
    own_equipment(build, files, doc, ACTOR, log)
    if cloth:
        doc["Components"]["PhysicsRef"] = cloth_only(build, files, saria, table, ACTOR)
    project = None
    m_path = os.path.join(romfs, MODEL_SRC)
    mi_key = comps.get("ModelInfoRef")
    if os.path.isfile(m_path) and mi_key and build.ref_to_member(mi_key) in files:
        m_raw = build.read(m_path)
        try:
            data = tunic.rename(dicts.decompress(m_raw), "Pod_B", "Pod_A", at_least=1, at_most=1)
            for spare, mount in SPARE_BONES:
                data = rename_shorter(data, spare, mount)
            data = rebuild_bone_dic(data)
            data = reparent_bone(data, "Head_2", "Head")
            if outfit:
                names = outfit_textures(romfs, dicts, out_romfs, table, build, outfit, log)
                if names is None:
                    return None
                names.update(outfit_maps(romfs, dicts, out_romfs, table, build, outfit, log))
                for old_name, new_name in names.items():
                    data = tunic.rename(data, old_name, new_name, at_least=1)
                # (material_cutout(data, "Mt_Vest") made her vest draw flat and unshaded in the game, 2026-11-15:
                # its shader has no cut-out path. The fringe's notches are painted, not cut: fringe.py NOTCH)
        except (tunic.TunicError, ValueError, struct.error) as e:
            raise build.BuildError(f"{MODEL_SRC}: {e}")
        project_name = MODEL_PROJECT + (OUTFITS[outfit][0][-2:] if outfit else "")
        dst = f"Model/{project_name}.Npc_Kokiri_WC_Saria.bfres.zs"
        build.write(os.path.join(out_romfs, dst), build.recompress(dicts, m_raw, data, level=3))
        table.add_new(build.strip_zs(dst), table.get(build.strip_zs(MODEL_SRC)) or len(data) + build.PACK_SIZE_MARGIN)
        mi = dict(byml.loads(files[build.ref_to_member(mi_key)]))
        mi["ModelProjectName"] = project_name
        mi_member = f"Component/ModelInfo/{ACTOR}.engine__component__ModelInfo.bgyml"
        files[mi_member] = byml.dumps(mi)   # (no size-table row: a pack member)
        doc["Components"]["ModelInfoRef"] = "?" + mi_member
        project = project_name
    else:
        log(f"{ACTOR}: no {MODEL_SRC} here: her own model, without a back mount (no sheathed sword or shield)")
    ap = byml.dumps(doc)
    files[ap_path] = ap
    pack = sarc.write(files)
    dst_rel = f"Pack/Actor/{ACTOR}.pack.zs"
    build.write(os.path.join(out_romfs, dst_rel), dicts.compress(pack, build.PACK_DICT))

    row = build.info_row(ai_rows["Player_Child"], ACTOR, None, sound, sound_user)
    srow = ai_rows[SOURCE]
    # (the row names the model the game finds the wearer's bones in: Saria's, not the player's it was copied from;
    # with Player_Child here no piece of equipment found its bone and each fell to the ground)
    if "FmdbName" in srow or "FmdbName" in row:
        row["FmdbName"] = srow.get("FmdbName", "Npc_Kokiri_WC_Saria")
    for key in ("ModelAabbMax", "ModelAabbMin"):
        if key in srow:
            row[key] = srow[key]
    if project:
        row["ModelProjectName"] = project
    elif "ModelProjectName" in srow:
        row["ModelProjectName"] = srow["ModelProjectName"]
    else:
        row.pop("ModelProjectName", None)
    a, b = row.get("InstanceHeapSize"), srow.get("InstanceHeapSize")
    if a is not None and b is not None and build._num(b) > build._num(a):
        row["InstanceHeapSize"] = type(a)(build._num(a) + build._num(b)) if isinstance(a, byml._Num) else build._num(a) + build._num(b)

    pack_size = ((len(pack) + 0x1F) & ~0x1F) + build.PACK_SIZE_MARGIN
    table.add_new(build.strip_zs(dst_rel), pack_size)
    chain = 0
    for path, _ in build.actor_param_chain(link_members, "Player_Child"):
        chain += table.get(path) or 0
    ap_size = max(chain, len(ap) + build.PACK_SIZE_MARGIN)
    table.add_new(ap_path, ap_size)
    member_names = sorted(files)
    log(f"{ACTOR}: {len(member_names)} files, {len(pack)} bytes, Saria's model and cloth on the child puppet -> {dst_rel}")
    made = {"actor": ACTOR, "from": "Player_Child", "model": srow.get("ModelProjectName"), "pack": dst_rel,
            "pack_bytes": len(pack), "instance_heap": build._num(row.get("InstanceHeapSize", 0)), "param_size": ap_size,
            "members": member_names, "equipment_keys": keys, "footstep": None}
    return made, row, {"__RowId": ACTOR}


FAIRY_SOURCE = "Dm_Npc_Navi"           # the co-op fairy (coop_fairy.h): its own model and glow, a simple actor
FAIRY = "CoopFairy_Saria"              # as it, in the Kokiri fairies' colour


def add_fairy(build, romfs, out_romfs, dicts, table, ai_rows, log=print, gai_rows=None):
    """CoopFairy_Saria: Dm_Npc_Navi with its colour animation (Npc_Navi_Color.fmab, the body's and wings' textures)
    held at frame 1, the frame the Kokiri fairies' own ModelInfo (Animal_Insect_F, Npc_Fairy_Saria's) plays, so
    Saria's fairy in co-op is a Kokiri fairy's colour with the co-op fairy's glow. (made, row, grow) or None."""
    src = os.path.join(romfs, "Pack", "Actor", f"{FAIRY_SOURCE}.pack.zs")
    if not os.path.isfile(src) or FAIRY_SOURCE not in ai_rows:
        log(f"{FAIRY}: no {FAIRY_SOURCE} in this romfs, left out")
        return None
    members = sarc.read(dicts.decompress(build.read(src)))
    ap_src = build.actor_param_path(FAIRY_SOURCE)
    # Built as the pack's stand-ins are (build.make_stand_in_param): the model, LOD, effects, sounds and links, the
    # shared defaults, no AI or physics (the game drops creates of a copied actor with them)
    doc = build.make_stand_in_param(build.flatten_actor_param(members, FAIRY_SOURCE),
                                    ("ELinkRef", "SLinkRef", "XLinkRef", "LocalDepthShadowRef", "ASRef", "ASInfoRef"))
    files = build.collect_members(members, doc)
    mi_member = f"Component/ModelInfo/{FAIRY}.engine__component__ModelInfo.bgyml"
    base_mi = byml.loads(members["Component/ModelInfo/Dm_Npc_Navi.engine__component__ModelInfo.bgyml"])
    mi = dict(base_mi)
    mi["ModelVariationAnims"] = [dict(a, Frame=1.0, IsPlay=True) if str(a.get("Fmab", "")).endswith("Npc_Navi_Color.fmab")
                                 else a for a in base_mi.get("ModelVariationAnims", [])]
    mi_data = byml.dumps(mi)
    files[mi_member] = mi_data
    doc["Components"]["ModelInfoRef"] = "?" + mi_member
    # (fairy_tint.py) The Kokiri fairies' colour, from the game's own Npc_Fairy_Saria rows: only with COOP_FAIRY_TINT=1
    # (off by default: her rows as the pack always had them, until a round has shown the tint in a game).
    # COOP_FAIRY_GLOW=kokiri: also that actor's own glow (its effect user) in place of Navi's. COOP_FAIRY_MODEL=npc:
    # the Kokiri fairies' own model (the gameplay Navi's, whose body the colour animation reaches) in place of the
    # cutscene one.
    from . import fairy_tint
    tint = os.environ.get("COOP_FAIRY_TINT") == "1" and fairy_tint.KOKIRI in ai_rows
    glow = fairy_tint.glow_from(os.environ.get("COOP_FAIRY_GLOW", "")) if tint else "navi"
    model = fairy_tint.model_from(os.environ.get("COOP_FAIRY_MODEL", "")) if tint else "dm"
    if model == "npc":
        try:
            fairy_tint.npc_model_members(files, doc, fairy_tint.kokiri_model(ai_rows[FAIRY_SOURCE], ai_rows[fairy_tint.KOKIRI]))
        except fairy_tint.TintError as e:
            model = "dm"
            log(f"{FAIRY}: the cutscene model as before ({e})")
    if glow == "kokiri":
        kokiri_pack = os.path.join(romfs, "Pack", "Actor", f"{fairy_tint.KOKIRI}.pack.zs")
        fairy_tint.kokiri_glow_members(files, doc, sarc.read(dicts.decompress(build.read(kokiri_pack))))
    ap_path = build.actor_param_path(FAIRY)
    ap = byml.dumps(doc)
    files[ap_path] = ap
    pack = sarc.write(files)
    dst_rel = f"Pack/Actor/{FAIRY}.pack.zs"
    build.write(os.path.join(out_romfs, dst_rel), dicts.compress(pack, build.PACK_DICT))
    row = build.stand_in_row(ai_rows[FAIRY_SOURCE], FAIRY, True)   # (its ELink and SLink user names kept)
    for key in ("FmdbName", "ModelProjectName", "ModelVariationFmabName", "ELinkUserName", "SLinkUserName"):
        if key in ai_rows[FAIRY_SOURCE]:
            row[key] = ai_rows[FAIRY_SOURCE][key]
    # (the cutscene Navi's row has no heap sizes, 0: its class sizes them; a plain actor of its own needs them, as the
    # player's own Navi has)
    navi = ai_rows.get("Npc_Navi", {})
    for key in ("InstanceHeapSize", "PreActorRenderInfoHeapSize"):
        if build._num(row.get(key, 0)) == 0 and build._num(navi.get(key, 0)) > 0:
            row[key] = navi[key]
    # (the cutscene Navi's model is the big one, 1.7 MB packed: the gameplay Navi's 656 KB heap is too small for it)
    for key, least in (("InstanceHeapSize", 6 << 20), ("PreActorRenderInfoHeapSize", 256 << 10)):
        v = row.get(key)
        if v is not None and build._num(v) < least:
            row[key] = type(v)(least) if isinstance(v, byml._Num) else least
    if tint:
        try:
            row = fairy_tint.tint_actor_row(row, ai_rows[fairy_tint.KOKIRI], glow, model)
        except fairy_tint.TintError as e:
            tint = False
            log(f"{FAIRY}: not tinted ({e}), Navi's colour as before")
    table.add_new(build.strip_zs(dst_rel), ((len(pack) + 0x1F) & ~0x1F) + build.PACK_SIZE_MARGIN)
    table.add_new(ap_path, max(table.get(ap_src) or 0, len(ap) + build.PACK_SIZE_MARGIN))
    # (no size-table row for the ModelInfo: the colour puppets' own ModelInfo has none either, and loads from the pack)
    log(f"{FAIRY}: {len(files)} files, {len(pack)} bytes, the co-op fairy in the Kokiri fairies' colour -> {dst_rel}")
    made = {"actor": FAIRY, "from": FAIRY_SOURCE, "model": row.get("ModelProjectName"), "pack": dst_rel,
            "pack_bytes": len(pack), "instance_heap": build._num(row.get("InstanceHeapSize", 0)), "param_size": len(ap),
            "members": sorted(files), "equipment_keys": [], "footstep": None}
    # GameActorInfo: the source's row (its rigid body layer, and its colour frame, which the game takes from here)
    import os as _os
    grow = dict((gai_rows or {}).get(FAIRY_SOURCE, {})) if _os.environ.get("COOP_FAIRY_GAI") == "1" else {}
    grow["__RowId"] = FAIRY
    grow.pop("MainRigidBodyLayer", None)   # (no physics in the stand-in)
    if grow and "ModelVariationAnims" in grow:
        grow["ModelVariationAnims"] = [dict(a, Frame=1.0, IsPlay=True) if str(a.get("Fmab", "")).endswith("Npc_Navi_Color.fmab")
                                       else a for a in grow["ModelVariationAnims"]]
    if tint:
        try:
            grow = fairy_tint.tint_game_row(grow, (gai_rows or {}).get(fairy_tint.KOKIRI))
            log(f"{FAIRY}: the Kokiri fairies' colour frame from {fairy_tint.KOKIRI}'s own rows, glow {glow}, model {model}")
        except fairy_tint.TintError as e:
            log(f"{FAIRY}: its GameActorInfo row is not tinted ({e})")
    return made, row, grow
