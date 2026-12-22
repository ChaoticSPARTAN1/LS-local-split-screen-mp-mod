"""Saria's face on the co-op puppet: the reference for lichii/hook/coop_face.cpp, and a check of the player's dump.

Link's face is a skeleton face (PLAN-saria-face.md): about 60 bones under Face_Root (eyelids, eyebrows, lips, cheeks,
smile lines, chin, nose, teeth, tongue) and the eyeballs, moved by the animations themselves. His AS plays a face
layer (Face_* and Ocarina_*_Face_* animations, EyeScroll_* for the eyes, Voice_* mouth shapes while he speaks), and
most full-body animations carry face tracks too (the Ocarina's closed eyes, the attacks' shouts). No material or
texture-pattern animation is involved. The pose copy already reads every one of those bones from the player's own
skeleton; the face map turns them into Saria's.

Saria's face (Npc_Kokiri_WC_Saria) has the same bones by name, with three differences:
  * parents: Link's lips, cheeks, chin, nose, teeth and tongue hang off Mouth_Root and his whole face off Head_2;
    hers hang off Face_Root, and her Face_Root off Head;
  * bind orientations: child Link's eyelid roots are 71 to 79 degrees from hers (adult Link's match hers), the
    others 0 to 25 degrees, and every bone sits a few millimetres elsewhere;
  * names: child Link's middle brow bone is Eyebrow_1 (adult Link's and hers: Eyebrow), and child Link's brows move
    one bone further down (Eyebrow_In_1_L under Ph_Eyebrow_In_L; she has no such bone).
So the map does not copy locals: for each of her face bones it takes the matching bone of Link's, measures how far
that bone has turned and moved from its own bind in the face's frame (Head_2 for Link, Head for her), and turns and
moves hers as far from her bind in her face's frame. Ph_* bones (driven by the model's helper bones from the
eyeballs and brows) are held at their bind on both sides and never written: her own helper bones drive hers.

Run as a check: python -m puppet_pack.saria_face ROMFS   (prints the map for child and adult Link onto Saria;
exits 1 when the dump lacks a bone the map needs).
Her lid poses alone: python -m puppet_pack.saria_face --poses ROMFS OUT_DIR   (writes OUT_DIR/coop_face.txt, the file
the pack build writes beside coop_puppet.json; copy it into the pack's mod folder without building the pack).
"""
import math
import os
import struct
import sys

# --- quaternions (x, y, z, w), Hamilton product, v' = q v q^-1 -------------------------------------------------

IDENTITY = (0.0, 0.0, 0.0, 1.0)


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def qinv(q):
    return (-q[0], -q[1], -q[2], q[3])


def qnorm(q):
    n = math.sqrt(sum(c * c for c in q))
    return IDENTITY if n < 1e-12 else tuple(c / n for c in q)


def qrot(q, v):
    p = qmul(qmul(q, (v[0], v[1], v[2], 0.0)), qinv(q))
    return (p[0], p[1], p[2])


def euler_xyz(x, y, z):
    """R = Rz * Ry * Rx, as the game's FSKL euler bones."""
    qx = (math.sin(x / 2), 0.0, 0.0, math.cos(x / 2))
    qy = (0.0, math.sin(y / 2), 0.0, math.cos(y / 2))
    qz = (0.0, 0.0, math.sin(z / 2), math.cos(z / 2))
    return qmul(qz, qmul(qy, qx))


def angle_deg(a, b):
    d = abs(sum(x * y for x, y in zip(a, b)))
    return math.degrees(2 * math.acos(min(1.0, d)))


def slerp_identity(q, t):
    """The turn q taken t of the way (t may exceed 1: more of it)."""
    q = qnorm(q)
    if q[3] < 0:
        q = tuple(-c for c in q)
    w = max(-1.0, min(1.0, q[3]))
    half = math.acos(w)
    s = math.sin(half)
    if s < 1e-9:
        return IDENTITY
    k = math.sin(half * t) / s
    return qnorm((q[0] * k, q[1] * k, q[2] * k, math.cos(half * t)))


def qslerp(a, b, t):
    """From a toward b, t of the way (0..1)."""
    if t <= 0:
        return a
    if dot4(a, b) < 0:
        b = tuple(-c for c in b)
    return qnorm(qmul(a, slerp_identity(qmul(qinv(a), b), t)))


def dot4(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]


def lerp(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def scale(a, k):
    return (a[0] * k, a[1] * k, a[2] * k)


# --- skeletons ---------------------------------------------------------------------------------------------------

class Bone:
    __slots__ = ("name", "parent", "t", "q", "s")

    def __init__(self, name, parent, t=(0.0, 0.0, 0.0), q=IDENTITY, s=(1.0, 1.0, 1.0)):
        self.name, self.parent, self.t, self.q, self.s = name, parent, tuple(t), tuple(q), tuple(s)


def read_fskl(data):
    """The bind skeleton of a bfres's first model: [Bone] (local bind, parents before children)."""
    mo = data.index(b"FMDL")
    sk = struct.unpack_from("<Q", data, mo + 0x18)[0]
    if data[sk:sk + 4] != b"FSKL":
        raise ValueError("no skeleton where the model says")
    bones_at = struct.unpack_from("<Q", data, sk + 0x10)[0]
    count = struct.unpack_from("<H", data, sk + 0x38)[0]

    def name_at(o):
        n = struct.unpack_from("<H", data, o)[0]
        return data[o + 2:o + 2 + n].decode("utf8")
    out = []
    for i in range(count):
        o = bones_at + 88 * i
        name = name_at(struct.unpack_from("<Q", data, o)[0])
        parent = struct.unpack_from("<h", data, o + 0x22)[0]
        flags = struct.unpack_from("<I", data, o + 0x2C)[0]
        s = struct.unpack_from("<3f", data, o + 0x30)
        r = struct.unpack_from("<4f", data, o + 0x3C)
        t = struct.unpack_from("<3f", data, o + 0x4C)
        q = euler_xyz(*r[:3]) if (flags >> 12) & 7 == 1 else qnorm(r)
        out.append(Bone(name, parent, t, q, s))
    return out


# --- which bones are the face ---------------------------------------------------------------------------------

FACE_ROOT = "Face_Root"
EARS = ("Ear_L", "Ear_R")
# Her bone <- Link's, first found (child Link's brows: the moving bone under the helper; his middle brow's name).
ALIASES = {
    "Eyebrow": ("Eyebrow", "Eyebrow_1"),
    "Eyebrow_In_L": ("Eyebrow_In_1_L", "Eyebrow_In_L"),
    "Eyebrow_In_R": ("Eyebrow_In_1_R", "Eyebrow_In_R"),
    "Eyebrow_Mid_L": ("Eyebrow_Mid_1_L", "Eyebrow_Mid_L"),
    "Eyebrow_Mid_R": ("Eyebrow_Mid_1_R", "Eyebrow_Mid_R"),
}
# Groups, for the settings (one gain and one off switch each).
GROUPS = (("lids_up", ("Eyelid_Up",)), ("lids_down", ("Eyelid_Down",)), ("eyes", ("Eyeball_",)), ("brows", ("Eyebrow",)),
          ("ears", ("Ear_",)), ("mouth", ("Lip_", "Chin", "Cheek_", "SmileLine_", "Nose", "Teeth_", "Tongue_")))


def group_of(name):
    for g, prefixes in GROUPS:
        if name.startswith(prefixes):
            return g
    return "other"


def frame_root(bones):
    """The bone the face is measured in: Head_2 when the skeleton has one (Link), else Head."""
    names = [b.name for b in bones]
    for n in ("Head_2", "Head"):
        if n in names:
            return names.index(n)
    raise ValueError("no Head bone")


def face_set(bones):
    """Indices of the face bones: Face_Root and everything under it, and the ears."""
    names = [b.name for b in bones]
    if FACE_ROOT not in names:
        return set()
    root = names.index(FACE_ROOT)
    out = set()
    for i, b in enumerate(bones):
        j = i
        while j >= 0 and j != root:
            j = bones[j].parent
        if j == root or b.name in EARS:
            out.add(i)
    return out


def is_helper(name):
    return name.startswith("Ph_")


# --- the map ---------------------------------------------------------------------------------------------------

def _rel_worlds(bones, members, frame, local):
    """{index: (q, p)} of `members` in the frame bone's space, through `local(i)` -> (q, t); a parent that is neither a
    member nor the frame is taken at the frame (the face's bones hang off the frame directly or through members)."""
    out = {}
    for i in sorted(members):
        p = bones[i].parent
        q, t = local(i)
        if p in out:
            pq, pp = out[p]
            out[i] = (qnorm(qmul(pq, q)), add(pp, qrot(pq, t)))
        else:
            out[i] = (qnorm(q), tuple(t))
    return out


def _compose(a, b):
    """a then b's local: (q, p) of b in a's parent space."""
    return (qnorm(qmul(a[0], b[0])), add(a[1], qrot(a[0], b[1])))


def _relative(a, b):
    """b in a's space: a^-1 b."""
    ia = qinv(a[0])
    return (qnorm(qmul(ia, b[0])), qrot(ia, sub(b[1], a[1])))


FRAME = (IDENTITY, (0.0, 0.0, 0.0))


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(a):
    n = math.sqrt(dot(a, a))
    return (0.0, 0.0, 0.0) if n < 1e-12 else scale(a, 1.0 / n)


def axis_angle(axis, rad):
    a = unit(axis)
    h = math.sin(rad / 2)
    return qnorm((a[0] * h, a[1] * h, a[2] * h, math.cos(rad / 2)))


def angle_about(axis, v0, v1):
    """The signed angle (radians) about `axis` from v0 to v1, both seen along the axis."""
    a = unit(axis)
    p0, p1 = sub(v0, scale(a, dot(v0, a))), sub(v1, scale(a, dot(v1, a)))
    return math.atan2(dot(cross(p0, p1), a), dot(p0, p1))


# The eyelids, eye by eye: the root that swings the lid round the eyeball and the bone in the middle of its edge.
LIDS = {side: {"centre": f"Eyeball_Root_{side}", "up": (f"Eyelid_Up_{side}", f"Eyelid_Up_Mid_{side}"),
               "down": (f"Eyelid_Down_{side}", f"Eyelid_Down_Mid_{side}")} for side in ("L", "R")}

# The brow tilt (LICHII_COOP_FACE_BROW_TILT, coop_face.h). Link's brows rest in a 20-degree V (inner end low) and his
# battle face mostly drops them, turning them only 1 or 2 degrees more; hers rest level, so the same drop on her read
# as no expression at all (offline sheet face-brows-v3). With the tilt, each of her brows also turns, square to her
# face, about a point halfway between its middle and outer bones, by BROW_TILT_DEG_PER_MM per millimetre her brow
# bones dropped on average (up to BROW_TILT_MAX_DEG): dropped brows (battle, effort, pain) frown with the inner end low, raised ones (fright) lift it,
# as her own angry and surprised faces do; a brow his face already tilts (worry: inner end up, outer down) barely
# moves on average and keeps his tilt. Her own sad face turns her brows 13 degrees.
BROWS = {side: (f"Eyebrow_In_{side}", f"Eyebrow_Mid_{side}", f"Eyebrow_Out_{side}") for side in ("L", "R")}
BROW_TILT_DEG_PER_MM = 6.0
BROW_TILT_MAX_DEG = 16.0
BROW_TILT_PIVOT = 0.5      # (the turn's centre: from the middle bone (0) toward the outer one (1))

# Her own lids (LICHII_COOP_FACE_LIDS=own, the default when the pack has her poses; PLAN-saria-face.md section 10).
# Remapping Link's lid bones (bone by bone or swung round her eye) shut her eyes with his eyes' slant and left an iris
# sliver; instead each of her lid bones goes from her open bind toward her own closed pose (Face_Act_Playing_Ocarina,
# lids constant: her own closed line, no sliver) by how far his eye is shut: the gap up the face between his upper and
# lower lids' edge bones, from his bind's (0) to his own shut pose's (1, Ocarina_<Age>_Close_Rest). (Not the angle
# between the edges about the eye: his squeezed hurt face, eyes shut and no iris showing, keeps 31 of his 49 degrees
# there, its edges pushed out and its lower lid up, but its gap is past his shut pose's.) Her poses come from the player's game
# files at pack build (POSES_FILE beside coop_puppet.json), never from this repository. Angry lids
# (LICHII_COOP_FACE_ANGRY_LIDS): her own angry face's lids (Face_Def_Angry_Wait: her lower lids up, a squint), by how
# far her brows dropped (ANGRY_LIDS_DROP_MM: full), times the knob (default off: ChaoticSPARTAN1 wants only what her rig has, A/B
# first; her angry lids raise her lower lids, her upper lids get no inner-corner-down angle there).
POSES_FILE = "coop_face.txt"
POSE_CLOSED_ANIM = "Face_Act_Playing_Ocarina"
POSE_ANGRY_ANIM = "Face_Def_Angry_Wait"
POSE_ANIMS = "Model/Npc_Kokiri_WC_Saria_Animation.anim.bfres.zs"
LINK_SHUT = {"Child": ("Model/Player_Child_Demo_Animation.anim.bfres.zs", "Ocarina_Child_Close_Rest"),
             "Adult": ("Model/Player_Adult_Demo_Animation.anim.bfres.zs", "Ocarina_Adult_Close_Rest")}
FSKA_QUAT = 0x100000     # (a bone animation's flag: its base rotation is a quaternion, else euler xyz)
POSE_MATCH_DEG = 1.5       # (a pose file is this skeleton's when its openings match within this)
ANGRY_LIDS_DROP_MM = 2.0
LID_SHUT_AT = 0.95         # (his iris is gone this far from his bind's lid gap to his shut pose's: her lids shut from here)


class FaceMap:
    """Link's face bones onto hers. Each of her mapped bones is measured against its anchor (its nearest mapped
    ancestor, or the face's frame) and the matching bone of Link's against the anchor's match: the turn it made from
    its bind there is made by hers from her bind (turned into her anchor's frame), and its move from its bind is made
    by hers, scaled by the faces' size ratio. Measured from the anchor, a child's offset swings with her own anchor:
    the adult's eyelid bones, 15 mm moves on his narrower eyes, stay on her rounder ones."""

    def __init__(self, src, dst):
        self.src, self.dst = src, dst
        self.src_frame, self.dst_frame = frame_root(src), frame_root(dst)
        self.src_face, self.dst_face = face_set(src), face_set(dst)
        src_at = {src[i].name: i for i in self.src_face}
        self.pairs = []        # (dst index, src index), dst order
        self.missing = []      # her face bones with no bone of Link's
        for d in sorted(self.dst_face):
            name = dst[d].name
            if is_helper(name):
                continue
            for cand in ALIASES.get(name, (name,)):
                if cand in src_at and not is_helper(cand):
                    self.pairs.append((d, src_at[cand]))
                    break
            else:
                self.missing.append(name)
        self.src_bind = _rel_worlds(src, self.src_face, self.src_frame, lambda i: (src[i].q, src[i].t))
        self.dst_bind = _rel_worlds(dst, self.dst_face, self.dst_frame, lambda i: (dst[i].q, dst[i].t))
        self.ratio = self.size_ratio()
        self.pair_of = dict(self.pairs)
        self.src_lids, self.dst_lids = self.lids(src, self.src_bind), self.lids(dst, self.dst_bind)
        # How the eyelids go across: "bones" (each lid bone's own turn and move, as every other face bone) when the
        # two faces' eyes open as wide (child Link and Saria: 49 and 52 degrees of eyeball between the lids' edges),
        # else "swing": the lid's edge swings round her eyeball as far, for her eye's opening, as his does for his
        # (adult Link's eyes open 42 degrees: his lids close by moving their edge bones 15 mm, which on her rounder
        # eyes went through the eyeball).
        a, b = self.aperture(self.src_lids), self.aperture(self.dst_lids)
        self.lid_ratio = b / a if a and b else 1.0
        self.lid_mode = "bones" if a and b and abs(b - a) / b < 0.08 else "swing"
        self.up = self.model_up(dst, self.dst_frame)
        self.brows = self.find_brows()
        self.lid_mode_old = self.lid_mode     # (without her own poses)
        self.lid_poses = {}                   # set_lid_poses: {"closed": {d: (q, t)}, "angry": {...}, "shut": m}
        self.src_up = self.model_up(src, self.src_frame)

    def set_lid_poses(self, poses):
        """Her own lid poses (parse_poses), when they are hers (her lids' opening at bind) and name his lids' gap shut
        (by his lids' opening at bind): the lids then go "own". Returns whether they were taken."""
        mine, his = self.aperture(self.dst_lids), self.aperture(self.src_lids)
        if not poses or not mine or not his or abs(math.degrees(mine) - poses.get("open", -99)) > POSE_MATCH_DEG:
            return False
        shut = [c / 1000.0 for b, c in poses.get("sources", ()) if abs(math.degrees(his) - b) <= POSE_MATCH_DEG]
        if not shut or min(self.lid_gap(self.src_bind, side) for side in LIDS) - shut[0] < 0.002:
            return False
        at = {self.dst[d].name: d for d in self.dst_face}
        pick = {k: {at[n]: v for n, v in poses.get(k, {}).items() if n in at and group_of(n).startswith("lids_")}
                for k in ("closed", "angry")}
        if not pick["closed"]:
            return False
        self.lid_poses = dict(pick, shut=shut[0])
        self.lid_mode = "own"
        return True

    def lid_gap(self, worlds, side):
        """His lids' gap on one side (metres): up his face (the model's up, at bind), from his lower lid's edge bone to
        his upper one's."""
        e = self.src_lids[side]
        return dot(sub(worlds[e["up"][1]][1], worlds[e["down"][1]][1]), self.src_up)

    def closing(self, now, gains):
        """{(side, "up"|"down"): how far his eye is shut, 0 (his lids' gap at bind) to 1 (his shut pose's), times the
        lid gain, clamped}."""
        out = {}
        if not self.src_lids:
            return out
        for side in self.src_lids:
            bind = self.lid_gap(self.src_bind, side)
            f = (bind - self.lid_gap(now, side)) / max(1e-6, (bind - self.lid_poses["shut"]) * LID_SHUT_AT)
            for lid in ("up", "down"):
                out[(side, lid)] = max(0.0, min(1.0, f * gains.get("lids_" + lid, 1.0)))
        return out

    def own_lids(self, closing, mood, off):
        """{her lid bone: (q, t)}: her bind local, toward her angry pose by `mood`, then toward her closed pose by
        how far his eye on that side is shut."""
        out = {}
        for d in sorted(set(self.lid_poses["closed"]) | set(self.lid_poses["angry"])):
            n = self.dst[d].name
            g = group_of(n)
            if g in off:
                continue
            side = "L" if n.endswith("_L") else "R"
            b = self.dst[d]
            q, t = b.q, b.t
            if mood and d in self.lid_poses["angry"]:
                aq, at_ = self.lid_poses["angry"][d]
                q, t = qslerp(q, aq, mood), lerp(t, at_, mood)
            if d in self.lid_poses["closed"]:
                cq, ct = self.lid_poses["closed"][d]
                f = closing.get((side, g[5:]), 0.0)
                q, t = qslerp(q, cq, f), lerp(t, ct, f)
            out[d] = (q, t)
        return out

    def brow_drop_mm(self, new):
        """How far her brow bones dropped (mm, both brows' average), as the brow tilt measures it."""
        drops = [dot(sub(self.dst_bind[d][1], new[d][1]), self.up) for (i, m, o, _) in self.brows.values()
                 for d in (i, m, o) if d in new]
        return sum(drops) / len(drops) * 1000.0 if drops else 0.0

    @staticmethod
    def model_up(bones, frame):
        """The model's up (+y) in the frame bone's space, at bind: her face's up while she stands."""
        chain = []
        i = frame
        while i >= 0:
            chain.append(i)
            i = bones[i].parent
        q = IDENTITY
        for i in reversed(chain):
            q = qnorm(qmul(q, bones[i].q))
        return unit(qrot(qinv(q), (0.0, 1.0, 0.0)))

    def find_brows(self):
        """Per side: her brow's inner, middle and outer bones (all mapped) and the brow's direction from its inner end
        to its outer end, square to her face's up. The brow tilt turns these."""
        at = {self.dst[d].name: d for d in self.pair_of}
        out = {}
        for side, names in BROWS.items():
            if not all(n in at for n in names):
                continue
            i, m, o = (at[n] for n in names)
            along = sub(self.dst_bind[o][1], self.dst_bind[i][1])
            along = unit(sub(along, scale(self.up, dot(along, self.up))))
            if dot(along, along) > 0.5:
                out[side] = (i, m, o, along)
        return out

    @staticmethod
    def lids(bones, worlds):
        """Per eye: the eyelids' axis and, per lid, its root, its edge's bind direction from the eye's centre and the
        sign of closing; None when the skeleton lacks a lid bone."""
        at = {bones[i].name: i for i in worlds}
        need = [n for side in LIDS.values() for n in (side["centre"],) + side["up"] + side["down"]]
        if any(n not in at for n in need):
            return None
        axis = unit(sub(worlds[at["Eyeball_Root_L"]][1], worlds[at["Eyeball_Root_R"]][1]))
        out = {}
        for side, names in LIDS.items():
            c = worlds[at[names["centre"]]][1]
            v = {k: sub(worlds[at[names[k][1]]][1], c) for k in ("up", "down")}
            span = angle_about(axis, v["up"], v["down"])
            out[side] = {"axis": axis, "centre": c, "span": abs(span),
                         "up": (at[names["up"][0]], at[names["up"][1]], v["up"], 1.0 if span > 0 else -1.0),
                         "down": (at[names["down"][0]], at[names["down"][1]], v["down"], -1.0 if span > 0 else 1.0)}
        return out

    @staticmethod
    def aperture(lids):
        return None if not lids else sum(e["span"] for e in lids.values()) / len(lids)

    def size_ratio(self):
        """Her face against his: the eyes' distance apart (1 when either lacks eyes)."""
        def iod(bones, worlds):
            at = {bones[i].name: i for i in worlds}
            if "Eyeball_L" not in at or "Eyeball_R" not in at:
                return None
            a, b = worlds[at["Eyeball_L"]][1], worlds[at["Eyeball_R"]][1]
            return math.dist(a, b)
        s, d = iod(self.src, self.src_bind), iod(self.dst, self.dst_bind)
        return d / s if s and d else 1.0

    def anchor(self, d, off=()):
        """Her bone's anchor: its nearest ancestor that is written (mapped, its group on), -1 for the face's frame."""
        p = self.dst[d].parent
        while p in self.dst_face:
            if p in self.pair_of and group_of(self.dst[p].name) not in off:
                return p
            p = self.dst[p].parent
        return -1

    def brow_tilts(self, new, tilt):
        """{her brow bone: (pivot, turn)} for the brow tilt, from her brows' first pass (`new`): per side, the turn
        about the brow's pivot that lowers its inner end by the tilt for the millimetres her brow bones dropped."""
        out = {}
        for side, (i, m, o, along) in self.brows.items():
            if any(d not in new for d in (i, m, o)):
                continue
            drop_mm = sum(dot(sub(self.dst_bind[d][1], new[d][1]), self.up) for d in (i, m, o)) / 3 * 1000.0
            deg = max(-BROW_TILT_MAX_DEG, min(BROW_TILT_MAX_DEG, BROW_TILT_DEG_PER_MM * tilt * drop_mm))
            if abs(deg) < 1e-4:
                continue
            turn = axis_angle(cross(along, self.up), math.radians(deg))
            pivot = add(new[m][1], scale(sub(new[o][1], new[m][1]), BROW_TILT_PIVOT))
            for d in (i, m, o):
                out[d] = (pivot, turn)
        return out

    def apply(self, src_local, gains=None, move=1.0, off=(), lid_mode=None, tilt=0.0, angry=0.0):
        """src_local(i) -> (q, t, s) or None (at bind) for Link's bones; returns [(dst index, q, t, s)] of her face
        bones as locals. gains: {group: gain on its turns and moves}; move: gain on all moves (times the size ratio); off: groups left
        alone (not written); lid_mode: "bones", "swing" or "own" (None: the map's own choice); tilt: the brow tilt's gain
        (0: none); angry: the angry lids' gain ("own" lids with her angry pose; 0: none)."""
        gains = gains or {}

        def src_l(i):
            b = self.src[i]
            got = None if is_helper(b.name) else src_local(i)
            if not got:
                return (b.q, b.t)
            return (got[0] if got[0] is not None else b.q, got[1] if got[1] is not None else b.t)
        now = _rel_worlds(self.src, self.src_face, self.src_frame, src_l)
        if lid_mode is None:
            lid_mode = self.lid_mode
        if lid_mode == "own" and not self.lid_poses:
            lid_mode = self.lid_mode_old
        closing = self.closing(now, gains) if lid_mode == "own" else {}
        own = self.own_lids(closing, 0.0, off) if lid_mode == "own" else {}
        out, new = self._apply(now, src_local, gains, move, off, lid_mode, {}, own)
        tilts = self.brow_tilts(new, tilt) if tilt and "brows" not in off and self.brows else {}
        mood = 0.0
        if lid_mode == "own" and angry and self.lid_poses.get("angry") and "brows" not in off and self.brows:
            mood = max(0.0, min(1.0, self.brow_drop_mm(new) / ANGRY_LIDS_DROP_MM)) * min(angry, 1.0)
            own = self.own_lids(closing, mood, off)
        if tilts or mood:
            out, _ = self._apply(now, src_local, gains, move, off, lid_mode, tilts, own)
        return out

    def _apply(self, now, src_local, gains, move, off, lid_mode, tilts, own):
        new = {}            # her face bones' new worlds (frame space)
        written = {}
        swing = {}          # (swing) her lid roots -> their turn round the eye; their other bones -> None
        if lid_mode == "swing" and self.src_lids and self.dst_lids:
            for side in LIDS:
                se, de = self.src_lids[side], self.dst_lids[side]
                for lid in ("up", "down"):
                    g = "lids_" + lid
                    if g in off:
                        continue
                    s_root, s_mid, s_v0, s_sign = se[lid]
                    d_root, d_mid, _, d_sign = de[lid]
                    travel = angle_about(se["axis"], s_v0, sub(now[s_mid][1], se["centre"])) * s_sign
                    turn = travel * self.lid_ratio * gains.get(g, 1.0)
                    # (about the axis his lid's root turned about, when it turned: a closing lid's axis leans with
                    # the eye's slant, and about the eyes' line alone her inner corners stayed open; else that line)
                    axis = scale(de["axis"], d_sign)
                    his = qnorm(qmul(now[s_root][0], qinv(self.src_bind[s_root][0])))
                    if abs(his[3]) < math.cos(math.radians(3) / 2):
                        lean = unit(his[:3])
                        if dot(lean, axis) < 0:
                            lean = scale(lean, -1.0)
                        if dot(lean, axis) > 0.7:     # (not a turn some other way: a squint's roll, a look)
                            axis = lean
                    swing[d_root] = axis_angle(axis, turn)
                    for d in self.dst_face:
                        n = self.dst[d].name
                        if d != d_root and d in self.pair_of and n.startswith(f"Eyelid_{lid.capitalize()}_") and n.endswith("_" + side):
                            swing.setdefault(d, None)
        for d in sorted(self.dst_face):
            b = self.dst[d]
            parent_now = new.get(b.parent, FRAME)
            g = group_of(b.name)
            if d in own:                  # (her own lids: her local between her open and closed poses)
                lq, lt = own[d]
                written[d] = (lq, lt, b.s)
                new[d] = _compose(parent_now, (lq, lt))
            elif d in swing:
                if swing[d] is None:      # (a lid's other bones: swung with the root; turned as his, not moved)
                    s = self.pair_of[d]
                    a = self.anchor(d, off)
                    sa = self.pair_of[a] if a >= 0 else -1
                    s_bind = _relative(self.src_bind[sa] if sa >= 0 else FRAME, self.src_bind[s])
                    s_now = _relative(now[sa] if sa >= 0 else FRAME, now[s])
                    d_bind = _relative(self.dst_bind[a] if a >= 0 else FRAME, self.dst_bind[d])
                    align = qmul(qinv((self.dst_bind[a] if a >= 0 else FRAME)[0]),
                                 (self.src_bind[sa] if sa >= 0 else FRAME)[0])
                    turn = qnorm(qmul(s_now[0], qinv(s_bind[0])))
                    turn = qnorm(qmul(qmul(align, turn), qinv(align)))
                    world = _compose(new[a] if a >= 0 else FRAME, (qnorm(qmul(turn, d_bind[0])), d_bind[1]))
                else:                     # (the root: turned round the eye's centre, where it sits)
                    q0, p0 = self.dst_bind[d]
                    world = (qnorm(qmul(swing[d], q0)), p0)
                lq, lt = _relative(parent_now, world)
                written[d] = (lq, lt, b.s)
                new[d] = world
            elif d in self.pair_of and g not in off:
                s = self.pair_of[d]
                a = self.anchor(d, off)
                sa = self.pair_of[a] if a >= 0 else -1
                s_bind = _relative(self.src_bind[sa] if sa >= 0 else FRAME, self.src_bind[s])
                s_now = _relative(now[sa] if sa >= 0 else FRAME, now[s])
                d_bind = _relative(self.dst_bind[a] if a >= 0 else FRAME, self.dst_bind[d])
                # (the source anchor's frame into hers, at bind)
                align = qmul(qinv((self.dst_bind[a] if a >= 0 else FRAME)[0]), (self.src_bind[sa] if sa >= 0 else FRAME)[0])
                turn = qnorm(qmul(s_now[0], qinv(s_bind[0])))
                gain = gains.get(g, 1.0)
                if gain != 1.0:
                    turn = slerp_identity(turn, gain)
                turn = qnorm(qmul(qmul(align, turn), qinv(align)))
                rel_q = qnorm(qmul(turn, d_bind[0]))
                rel_p = add(d_bind[1], scale(qrot(align, sub(s_now[1], s_bind[1])), self.ratio * move * gain))
                world = _compose(new[a] if a >= 0 else FRAME, (rel_q, rel_p))
                if d in tilts and a not in tilts:     # (the brow tilt: turned about the brow's pivot)
                    pivot, tq = tilts[d]
                    world = (qnorm(qmul(tq, world[0])), add(pivot, qrot(tq, sub(world[1], pivot))))
                lq, lt = _relative(parent_now, world)
                got = src_local(s)
                ls = tuple(got[2]) if got and got[2] is not None else b.s
                written[d] = (lq, lt, ls)
                new[d] = world
            else:
                new[d] = _compose(parent_now, (b.q, b.t))
        return [(d,) + written[d] for d in sorted(written)], new


# --- her own poses, from the player's game files (pack build) ---------------------------------------------------

def read_fska_bases(data, names):
    """{animation: {bone: (q, t)}} for the named skeletal animations (FSKA) of a bfres: each bone's base values, its
    pose where no curve moves it (the start of its curve where one does). A bone's rotation is euler unless its
    flags have FSKA_QUAT (these files' shoulders, for one)."""
    want = set(names)
    out = {}

    def name_at(o):
        n = struct.unpack_from("<H", data, o)[0]
        return data[o + 2:o + 2 + n].decode("utf8", "replace")
    at = data.find(b"FSKA")
    while at >= 0 and want - set(out):
        try:
            name = name_at(struct.unpack_from("<Q", data, at + 8)[0])
        except (struct.error, UnicodeDecodeError):
            name = None
        if name in want:
            bones_at = struct.unpack_from("<Q", data, at + 0x28)[0]
            count = struct.unpack_from("<H", data, at + 0x4C)[0]
            pose = {}
            for k in range(count):
                o = bones_at + 0x38 * k
                bone = name_at(struct.unpack_from("<Q", data, o)[0])
                base = struct.unpack_from("<Q", data, o + 0x10)[0]
                flags = struct.unpack_from("<I", data, o + 0x28)[0]
                q = t = None
                if flags & 8:
                    base += 12
                if flags & 16:
                    r = struct.unpack_from("<4f", data, base)
                    if flags & FSKA_QUAT:
                        q = qnorm(r)
                    elif abs(r[3] - 1.0) > 1e-6:
                        raise ValueError(f"{name}: {bone}'s euler rotation has w {r[3]}")
                    else:
                        q = euler_xyz(*r[:3])
                    base += 16
                if flags & 32:
                    t = struct.unpack_from("<3f", data, base)
                pose[bone] = (q, t)
            out[name] = pose
        at = data.find(b"FSKA", at + 4)
    missing = want - set(out)
    if missing:
        raise ValueError("no animation " + ", ".join(sorted(missing)))
    return out


def lid_opening(bones, pose=None):
    """The angle (degrees) between the lids' edges about the eye, both eyes' average, with `pose` ({bone: (q, t)},
    None parts at bind) over the bind; None without lids."""
    pose = pose or {}
    frame, face = frame_root(bones), face_set(bones)

    def local(i):
        q, t = pose.get(bones[i].name, (None, None))
        return (q if q is not None and not is_helper(bones[i].name) else bones[i].q,
                t if t is not None and not is_helper(bones[i].name) else bones[i].t)
    lids = FaceMap.lids(bones, _rel_worlds(bones, face, frame, local))
    return math.degrees(FaceMap.aperture(lids)) if lids else None


def lid_gap_mm(bones, pose=None):
    """FaceMap.lid_gap's gap (mm, both eyes' average) of a skeleton with `pose` ({bone: (q, t)}) over its bind."""
    pose = pose or {}
    frame, face = frame_root(bones), face_set(bones)

    def local(i):
        q, t = pose.get(bones[i].name, (None, None))
        return (q if q is not None and not is_helper(bones[i].name) else bones[i].q,
                t if t is not None and not is_helper(bones[i].name) else bones[i].t)
    worlds = _rel_worlds(bones, face, frame, local)
    at = {bones[i].name: i for i in worlds}
    up = FaceMap.model_up(bones, frame)
    gaps = [dot(sub(worlds[at[f"Eyelid_Up_Mid_{s}"]][1], worlds[at[f"Eyelid_Down_Mid_{s}"]][1]), up) for s in LIDS]
    return sum(gaps) / len(gaps) * 1000.0


def pack_poses(romfs, dicts):
    """POSES_FILE's text from the player's romfs: her open lids' opening, her closed (and angry) lid locals, and for
    each Link his opening at bind and his lids' gap shut."""
    def load(rel):
        with open(os.path.join(romfs, rel), "rb") as f:
            return dicts.decompress(f.read())
    saria = read_fskl(load(MODELS["Saria"]))
    names = {b.name for b in saria}
    poses = read_fska_bases(load(POSE_ANIMS), (POSE_CLOSED_ANIM, POSE_ANGRY_ANIM))
    lines = ["# Saria's own lid poses for the co-op face map (lichii/hook/coop_face.h), made from your game files by",
             "# puppet_pack.saria_face. open: her lids' opening at bind (deg); shut: a Link's lids' opening at bind",
             "# (deg) and their gap shut (mm); closed/angry: bone, rotation (x y z w), offset (x y z), her local.",
             f"open {lid_opening(saria):.3f}"]
    for age, (rel, anim) in LINK_SHUT.items():
        link = read_fskl(load(MODELS[age]))
        shut = read_fska_bases(load(rel), (anim,))[anim]
        lines.append(f"shut {lid_opening(link):.3f} {lid_gap_mm(link, shut):.3f}")
    for kind, anim in (("closed", POSE_CLOSED_ANIM), ("angry", POSE_ANGRY_ANIM)):
        for bone, (q, t) in sorted(poses[anim].items()):
            if not bone.startswith("Eyelid_") or bone not in names:
                continue
            b = saria[[x.name for x in saria].index(bone)]
            q, t = q if q is not None else b.q, t if t is not None else b.t
            lines.append(f"{kind} {bone} " + " ".join(f"{v:.7g}" for v in tuple(q) + tuple(t)))
    shut_her = lid_opening(saria, poses[POSE_CLOSED_ANIM])
    if shut_her is None or shut_her > 10:
        raise ValueError(f"her {POSE_CLOSED_ANIM} does not shut her eyes ({shut_her} deg)")
    return "\n".join(lines) + "\n"


def parse_poses(text):
    """POSES_FILE's text -> {"open": deg, "sources": [(his opening at bind deg, his lids' gap shut mm)], "closed": {bone: (q, t)},
    "angry": {bone: (q, t)}}; None when it has no open line or no closed bone."""
    out = {"sources": [], "closed": {}, "angry": {}}
    for line in text.splitlines():
        f = line.split()
        if not f or f[0].startswith("#"):
            continue
        try:
            if f[0] == "open" and len(f) == 2:
                out["open"] = float(f[1])
            elif f[0] == "shut" and len(f) == 3:
                out["sources"].append((float(f[1]), float(f[2])))
            elif f[0] in ("closed", "angry") and len(f) == 9:
                v = [float(x) for x in f[2:]]
                out[f[0]][f[1]] = (qnorm(tuple(v[:4])), tuple(v[4:]))
        except ValueError:
            continue
    return out if "open" in out and out["closed"] else None


# --- the check ---------------------------------------------------------------------------------------------------

MODELS = {"Saria": "Model/Npc_Kokiri_WC_Saria.Npc_Kokiri_WC_Saria.bfres.zs",
          "Child": "Model/Player_Child.Player_Child.bfres.zs",
          "Adult": "Model/Player_Adult.Player_Adult.bfres.zs"}
# Her face bones the map must find a bone of Link's for (the eyelids, eyeballs and mouth: without them she does not
# blink, look or speak).
REQUIRED = ("Eyelid_Up_L", "Eyelid_Up_R", "Eyelid_Down_L", "Eyelid_Down_R", "Eyeball_L", "Eyeball_R", "Lip_Up",
            "Lip_Down", "Chin")


def report(fm, log=print):
    log(f"  {len(fm.pairs)} of her face bones mapped, size ratio {fm.ratio:.3f}, "
        f"frames {fm.src[fm.src_frame].name} -> {fm.dst[fm.dst_frame].name}")
    a, b = fm.aperture(fm.src_lids), fm.aperture(fm.dst_lids)
    if a and b:
        log(f"  eyes open {math.degrees(a):.1f} deg (his) and {math.degrees(b):.1f} deg (hers): lids by {fm.lid_mode}")
    for d, s in fm.pairs:
        a = angle_deg(fm.src_bind[s][0], fm.dst_bind[d][0])
        mm = math.dist(fm.src_bind[s][1], fm.dst_bind[d][1]) * 1000
        alias = "" if fm.src[s].name == fm.dst[d].name else f" <- {fm.src[s].name}"
        if a > 15 or alias:
            log(f"    {fm.dst[d].name}{alias}: binds {a:.1f} deg, {mm:.1f} mm apart")
    if fm.missing:
        log(f"    not moved (no bone of Link's): {', '.join(fm.missing)}")
    return [n for n in REQUIRED if n not in {fm.dst[d].name for d, _ in fm.pairs}]


def write_poses(romfs, out_dir, log=print):
    """POSES_FILE alone into out_dir (made from romfs), without building a pack. Returns its path."""
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    from puppet_pack import zs
    text = pack_poses(romfs, zs.Dicts.from_romfs(romfs))
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, POSES_FILE)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    lines = text.splitlines()
    log(f"{path}: her own lid poses ({sum(1 for x in lines if x.startswith('closed '))} closed, "
        f"{sum(1 for x in lines if x.startswith('angry '))} angry bones)")
    return path


def main(argv):
    if len(argv) == 4 and argv[1] == "--poses":
        write_poses(argv[2], argv[3])
        return 0
    if len(argv) < 2:
        print(__doc__)
        return 2
    romfs = argv[1]
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    from puppet_pack import zs
    dicts = zs.Dicts.from_romfs(romfs)
    sk = {}
    for k, rel in MODELS.items():
        with open(os.path.join(romfs, rel), "rb") as f:
            sk[k] = read_fskl(dicts.decompress(f.read()))
    bad = []
    for age in ("Child", "Adult"):
        print(f"{age} Link -> Saria:")
        bad += report(FaceMap(sk[age], sk["Saria"]))
    if bad:
        print("missing: " + ", ".join(sorted(set(bad))))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
