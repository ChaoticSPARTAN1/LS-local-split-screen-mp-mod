"""The warp effects' carriers (lichii/hook/coop_warp_fx.h, PLAN-teleport-fx.md).

Where another player's puppet appears or goes, the hook makes one of these at that place and plays
one key of its ELink user there with the game's own search and emit (the spawn director's
Copy::effect, as for a landed seed's spark), then deletes it.

Each carrier is built like the game's own FaroreWindWarpPoint (the actor Link's Farore's Wind leaves
at its point, made by the game itself): no model, AI, physics, sensor, attack, life or sound
component; the shared defaults that actor uses (LOD, PreActorSetting ActorOnly, the actor system
setting, world info, the ActorBasic XLink param); and the game's own ELink param file of the user
(FaroreWindWarpPoint's, Player_Child's, Player_Adult's, Item_DekuNut's: same path, same bytes, so the
game's own size-table row sizes it). Its ActorParam's size row is FaroreWindWarpPoint's. Its EventMember
(an event's effect locator) and its SLink user (the point's hum, SE_Player_Magic_Farore_WarpPointLoop00,
an always-trigger) are left out. The ActorInfo row is the point's (no instance heap, nothing drawn)
with the user named and the puppets' INFO_OVERRIDES. The users and keys were read from the romfs's
ELink2/elink2.Product.110.belnk and Effect/EffectFileInfo.Product.110 (2026-11-15):

- FaroreWindWarpPoint (its own Effect/FaroreWindWarpPoint.vsetb): Farore_WarpMarker (the green
  marker, its always-trigger), Farore_WarpMarker_Set, Farore_WarpMarker_Arrive. No bones.
- Player / Player_Adult (Effect/static.vsetb, always loaded): FaroreWind_Warp (Spine_1 and Root),
  FaroreWind_Marking, FaroreTrigger. The Link carriers take the player's own XLink param, whose
  property tables the Player user's properties are read from.
- ExpandLightField (the Deku Nut's ELink user, Effect/ExpandLightField.vsetb): Flash_00, Flash_01.
  Only the effect: the nut's stun is its own actor's code, which a carrier has none of.
"""
import os

from . import byml, sarc

# (carrier, ELink user, the game actor whose ELink param it takes, the player actor whose XLink param it takes or None)
# Every carrier names the game's OWN ELink param file (its path and bytes, from that actor's pack), never a file of
# its own: the game sizes the heap it parses a component param in from that path's ResourceSizeTable row, and a new
# path has none (or one we would have to guess). Round 2 (2026-11-16): CoopWarpFx_Point with its own
# Component/ELink/CoopWarpFx_Point param and a small ActorParam row was "request dropped" on every create, while
# the game's FaroreWindWarpPoint made with the same create request was made.
CARRIERS = (
    ("CoopWarpFx_Point", "FaroreWindWarpPoint", "FaroreWindWarpPoint", None),
    ("CoopWarpFx_Link", "Player", "Player_Child", "Player_Child"),
    ("CoopWarpFx_LinkAdult", "Player_Adult", "Player_Adult", "Player_Adult"),
    ("CoopWarpFx_Flash", "ExpandLightField", "Item_DekuNut", None),
)
# The game's actor the carriers are copied from: its ActorInfo row, and its ActorParam's size-table row, which the
# carriers' ActorParam rows are sized from (issue 111: the game parses an ActorParam in a heap of its row's size;
# FaroreWindWarpPoint's 880-byte ActorParam has 6,424, about 5.5 KB over the file, while a carrier's 664-byte one
# had 664 + 4,096 = 4,760).
ROW_SOURCE = "FaroreWindWarpPoint"
# FaroreWindWarpPoint's own ActorParam (romfs Pack/Actor/FaroreWindWarpPoint.pack.zs), less its
# ELinkRef (each carrier has its source's), SLinkRef and EventMemberRef. These files are the engine's.
COMPONENTS = {
    "LODRef": "?Component/LODParam/Default.engine__component__LODParam.bgyml",
    "PreActorSettingRef": "?ActorSystem/PreActorSetting/ActorOnly.game__actor__PreActorSetting.bgyml",
    "SystemSetting": "?ActorSystem/ActorSystemSetting/GameActorDefault.engine__actor__ActorSystemSetting.bgyml",
    "WorldInfoRef": "?Component/WorldInfoParam/Default.game__component__WorldInfoParam.bgyml",
    "XLinkRef": "?Component/XLink/ActorBasic.engine__component__XLinkParam.bgyml",
}
# Row fields of the point that belong to its own users.
DROP_INFO = ("ActorName", "ELinkUserName", "SLinkUserName")


def source_ref(build, romfs, dicts, actor, key):
    """(ref, {member: bytes}) of a game actor's own component `key` (ELinkRef, XLinkRef): its path as the game names
    it and the files of its pack it pulls in, unchanged. None when the pack or the component is missing."""
    src = os.path.join(romfs, "Pack", "Actor", f"{actor}.pack.zs")
    if not os.path.isfile(src):
        return None
    members = sarc.read(dicts.decompress(build.read(src)))
    try:
        ref = build.flatten_actor_param(members, actor).get(key)
    except build.BuildError:
        return None
    if not isinstance(ref, str) or build.ref_to_member(ref) not in members:
        return None
    return ref, build.collect_members(members, {key: ref})


def player_xlink(build, romfs, dicts, actor):
    """(XLinkRef, {member: bytes}) of a player pack's own XLink param, or None."""
    return source_ref(build, romfs, dicts, actor, "XLinkRef")


def carrier_files(build, name, elink, xlink=None):
    """{member path: bytes} of one carrier's pack (its ActorParam last). `elink`: (ELinkRef, {member: bytes}) of the
    source actor's own ELink param; `xlink` the same for a player's own XLink param, in place of ActorBasic."""
    comps = dict(COMPONENTS)
    files = dict(elink[1])
    comps["ELinkRef"] = elink[0]
    if xlink is not None:
        comps["XLinkRef"] = xlink[0]
        files.update(xlink[1])
    files[build.actor_param_path(name)] = byml.dumps({"Components": comps})
    return files


def actor_param_size(source_row, source_len, length):
    """The size-table row of a carrier's ActorParam of `length` bytes: the source's row, or more by as much as the
    file is longer than the source's (`source_len` bytes; the game keeps about 5.5 KB over the file)."""
    return max(source_row, length + max(0, source_row - source_len))


def carrier_row(build, source_row, name, user):
    row = {k: v for k, v in source_row.items() if k not in DROP_INFO}
    row["ELinkUserName"] = user
    row.update(build.INFO_OVERRIDES)  # calculated wherever it is, as the puppet
    row["__RowId"] = name
    return row


def add(build, romfs, out_romfs, dicts, table, ai_rows, log=print):
    """Writes the carriers' packs; returns ([manifest entry], [ActorInfo row], [GameActorInfo row]).
    A romfs without FaroreWindWarpPoint's row (the tests' made-up one) gets none."""
    if ROW_SOURCE not in ai_rows:
        log(f"warp fx: no {ROW_SOURCE} row in this romfs, the carriers are left out")
        return [], [], []
    src_ap = build.actor_param_path(ROW_SOURCE)
    point = source_ref(build, romfs, dicts, ROW_SOURCE, "ELinkRef")
    src_row = table.get(src_ap)
    if point is None or not src_row:
        log(f"warp fx: no {ROW_SOURCE} pack or size row in this romfs, the carriers are left out")
        return [], [], []
    src_len = len(sarc.read(dicts.decompress(build.read(
        os.path.join(romfs, "Pack", "Actor", f"{ROW_SOURCE}.pack.zs"))))[src_ap])
    made, rows, grows = [], [], []
    for name, user, source, player in CARRIERS:
        elink = point if source == ROW_SOURCE else source_ref(build, romfs, dicts, source, "ELinkRef")
        if elink is None:
            log(f"{name}: no {source} ELink param in this romfs, left out")
            continue
        if byml.loads(elink[1][build.ref_to_member(elink[0])]).get("UserName") != user:
            log(f"{name}: {source}'s ELink param does not name {user}, left out")
            continue
        xlink = None
        if player is not None:
            xlink = player_xlink(build, romfs, dicts, player)
            if xlink is None:
                log(f"{name}: no {player} XLink param in this romfs, left out")
                continue
        files = carrier_files(build, name, elink, xlink)
        pack = sarc.write(files)
        dst_rel = f"Pack/Actor/{name}.pack.zs"
        build.write(os.path.join(out_romfs, dst_rel), dicts.compress(pack, build.PACK_DICT))
        rows.append(carrier_row(build, ai_rows[ROW_SOURCE], name, user))
        grows.append({"__RowId": name})
        table.add_new(build.strip_zs(dst_rel), ((len(pack) + 0x1F) & ~0x1F) + build.PACK_SIZE_MARGIN)
        # Size rows for the pack and the ActorParam only. Every other member is the game's own file under its own
        # path, whose own row stands (never add_new over it: that would replace the game's size with ours).
        ap_path = build.actor_param_path(name)
        ap_size = actor_param_size(src_row, src_len, len(files[ap_path]))
        table.add_new(ap_path, ap_size)
        made.append({"actor": name, "elink": user, "elink_param": build.ref_to_member(elink[0]), "pack": dst_rel,
                     "pack_bytes": len(pack), "param_size": ap_size, "members": sorted(files)})
        log(f"{name}: ELink user {user} ({build.ref_to_member(elink[0])}), {len(pack)} bytes, ActorParam row "
            f"{ap_size} -> {dst_rel}")
    return made, rows, grows
