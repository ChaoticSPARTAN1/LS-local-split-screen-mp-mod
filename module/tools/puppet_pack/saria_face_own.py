"""Saria's own face for the co-op game: her resting face, her own expressions and her own face animations, read from
the player's game files (her Npc_Kokiri_WC_Saria_Animation set) and written as OWN_FILE beside coop_face.txt.

The reference for lichii/hook/coop_face_own.{h,cpp}. Nothing here is drawn or invented: every number is a value of
one of her own skeletal animations (FSKA) at one of its frames.

Her animations' curves. A bone animation has base values (scale, rotation as euler xyz, offset) and a curve for each
channel that moves. These files pack a curve as key frames (u8, or u16 in 1/32 frame for the long clips) and, after two floats
(the slopes' step and their lowest value), two unsigned numbers a key (u8 or u16): its value and its slope a frame,
each a step count over the curve's (or the slopes') lowest value. Between two keys the value is the cubic Hermite
through both with both slopes; two keys on one frame are a corner (slope in, slope out).
Checked on her Face_Def_Normal_Blink: a curve's first key is the channel's base value, and her lids at the blink's
lowest frame are her closed lids.

File (text, one row a line):
  rest <bone> qx qy qz qw tx ty tz sx sy sz        her resting face: Face_Def_Normal_Wait's first frame
  pose <name> <bone> qx qy qz qw tx ty tz sx sy sz  one of her expressions (a frame of one of her animations)
  clip <name> <frames> <fps> <loop 0|1>             one of her animations, sampled; then its bones and frames:
  bone <index> <bone>                               (a bone the clip moves)
  at <frame>                                        (a sample; frames between are blended)
  k <index> qx qy qz qw tx ty tz sx sy sz           (that bone at that frame)

Run: python -m puppet_pack.saria_face_own ROMFS OUT_DIR   (writes OUT_DIR/coop_face_own.txt; never overwrites)
     python -m puppet_pack.saria_face_own --report ROMFS  (what her animations do, for a look)
"""
import math
import os
import struct
import sys

from . import saria_face as sf

OWN_FILE = "coop_face_own.txt"
ANIMS = sf.POSE_ANIMS
FPS = 30
REST_ANIM = "Face_Def_Normal_Wait"

# Target offsets of a bone animation's curves: scale, offset, rotation (euler).
_CHANNEL = {0x4: ("s", 0), 0x8: ("s", 1), 0xC: ("s", 2), 0x10: ("t", 0), 0x14: ("t", 1), 0x18: ("t", 2),
            0x20: ("r", 0), 0x24: ("r", 1), 0x28: ("r", 2)}


class Curve:
    __slots__ = ("frames", "values", "slopes")

    def __init__(self, frames, values, slopes):
        self.frames, self.values, self.slopes = list(frames), list(values), list(slopes)

    def at(self, f):
        fr = self.frames
        if f <= fr[0]:
            return self.values[0]
        if f >= fr[-1]:
            return self.values[-1]
        lo, hi = 0, len(fr) - 1          # the last key at or before f
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if fr[mid] <= f:
                lo = mid
            else:
                hi = mid - 1
        i = lo
        d = fr[i + 1] - fr[i]
        if d <= 0:
            return self.values[i + 1]
        t = (f - fr[i]) / d
        t2, t3 = t * t, t * t * t
        return ((2 * t3 - 3 * t2 + 1) * self.values[i] + (t3 - 2 * t2 + t) * d * self.slopes[i] +
                (-2 * t3 + 3 * t2) * self.values[i + 1] + (t3 - t2) * d * self.slopes[i + 1])


class BoneAnim:
    __slots__ = ("name", "s", "r", "t", "curves")

    def __init__(self, name):
        self.name, self.s, self.r, self.t, self.curves = name, None, None, None, {}

    def local(self, f, bind):
        """(q, t, s) at frame f; a part the animation lacks is the bind bone's."""
        def part(kind, base):
            if base is None:
                return None
            v = list(base)
            for (k, axis), c in self.curves.items():
                if k == kind:
                    v[axis] = c.at(f)
            return tuple(v)
        r, t, s = part("r", self.r), part("t", self.t), part("s", self.s)
        return (sf.euler_xyz(*r) if r is not None else bind.q, t if t is not None else bind.t,
                s if s is not None else bind.s)


class Clip:
    def __init__(self, name, frames, bones):
        self.name, self.frames, self.bones = name, frames, bones   # bones: {name: BoneAnim}


def _name_at(data, o):
    n = struct.unpack_from("<H", data, o)[0]
    return data[o + 2:o + 2 + n].decode("utf8", "replace")


def _curve(data, co):
    frames_at, keys_at = struct.unpack_from("<QQ", data, co)
    flags, count, target = struct.unpack_from("<HHI", data, co + 0x10)
    step, low = struct.unpack_from("<2f", data, co + 0x24)
    if (flags >> 4) & 7 != 0:
        raise ValueError(f"a curve that is no cubic (flags {flags:#x})")
    ftype, ktype = flags & 3, (flags >> 2) & 3
    if ftype == 2:
        frames = list(data[frames_at:frames_at + count])
    elif ftype == 1:
        frames = [f / 32.0 for f in struct.unpack_from(f"<{count}H", data, frames_at)]   # (fixed point, 1/32 frame)
    else:
        raise ValueError(f"a curve with frames of type {ftype}")
    s_step, s_low = struct.unpack_from("<2f", data, keys_at)
    if ktype == 2:
        raw = struct.unpack_from(f"<{2 * count}B", data, keys_at + 8)
    elif ktype == 1:
        raw = struct.unpack_from(f"<{2 * count}H", data, keys_at + 8)
    else:
        raise ValueError(f"a curve with keys of type {ktype}")
    if target not in _CHANNEL:
        raise ValueError(f"a curve on {target:#x}")
    return _CHANNEL[target], Curve(frames, [low + step * v for v in raw[0::2]], [s_low + s_step * v for v in raw[1::2]])


def read_clips(data, names):
    """{name: Clip} for the named skeletal animations of an animation bfres."""
    want, out = set(names), {}
    at = data.find(b"FSKA")
    while at >= 0 and want - set(out):
        try:
            name = _name_at(data, struct.unpack_from("<Q", data, at + 8)[0])
        except (struct.error, UnicodeDecodeError):
            name = None
        if name in want:
            bones_at = struct.unpack_from("<Q", data, at + 0x28)[0]
            frames = struct.unpack_from("<i", data, at + 0x40)[0]
            count = struct.unpack_from("<H", data, at + 0x4C)[0]
            bones = {}
            for k in range(count):
                o = bones_at + 0x38 * k
                b = BoneAnim(_name_at(data, struct.unpack_from("<Q", data, o)[0]))
                curves_at, base = struct.unpack_from("<QQ", data, o + 8)
                flags = struct.unpack_from("<I", data, o + 0x28)[0]
                if flags & sf.FSKA_QUAT:
                    raise ValueError(f"{name}: {b.name} turns by a quaternion")
                if flags & 8:
                    b.s = struct.unpack_from("<3f", data, base)
                    base += 12
                if flags & 16:
                    b.r = struct.unpack_from("<3f", data, base)
                    base += 16
                if flags & 32:
                    b.t = struct.unpack_from("<3f", data, base)
                for c in range(data[o + 0x2E]):
                    channel, curve = _curve(data, curves_at + 0x30 * c)
                    b.curves[channel] = curve
                bones[b.name] = b
            out[name] = Clip(name, frames, bones)
        at = data.find(b"FSKA", at + 4)
    if want - set(out):
        raise ValueError("no animation " + ", ".join(sorted(want - set(out))))
    return out


# --- the file ----------------------------------------------------------------------------------------------------

# name in the file -> (her animation, frame)
POSES = {"angry": ("Face_Def_Angry_Wait", 0), "surprise": ("Face_Def_Surprise_Wait", 0), "hurt": ("Face_Damage", 0)}
# name in the file -> (her animation, loops)
CLIPS = {"wait": (REST_ANIM, True), "blink": ("Face_Def_Normal_Blink", False),
         "random_a": ("Face_Def_Wait_Random_A", True), "random_b": ("Face_Def_Wait_Random_B", True)}
# A clip's samples: as few frames as blend to every whole frame within these.
TOL_DEG, TOL_M, TOL_SCALE = 0.05, 0.00002, 0.002
MOVES_DEG, MOVES_M, MOVES_SCALE = 0.01, 0.000005, 0.0005


def _differs(a, b, deg, m, sc):
    return (sf.angle_deg(a[0], b[0]) > deg or math.dist(a[1], b[1]) > m or
            max(abs(a[2][i] - b[2][i]) for i in range(3)) > sc)


def _blend(a, b, t):
    return (sf.qslerp(a[0], b[0], t), sf.lerp(a[1], b[1], t), sf.lerp(a[2], b[2], t))


def face_bones(skeleton):
    """Her face bones the animations move: Face_Root's subtree without the helpers (their names, in bone order)."""
    face = sf.face_set(skeleton)
    return [skeleton[i].name for i in sorted(face) if not sf.is_helper(skeleton[i].name) and skeleton[i].name not in sf.EARS]


def pose_at(clip, frame, skeleton, names):
    by = {b.name: b for b in skeleton}
    out = {}
    for n in names:
        anim = clip.bones.get(n)
        out[n] = anim.local(frame, by[n]) if anim is not None else (by[n].q, by[n].t, by[n].s)
    return out


def sample_clip(clip, skeleton, names, rest):
    """(bones, [(frame, {bone: local})]): the bones the clip holds away from `rest` at any frame, and the fewest whole
    frames that blend to every whole frame within the tolerances."""
    frames = [pose_at(clip, f, skeleton, names) for f in range(clip.frames + 1)]
    bones = [n for n in names if any(_differs(p[n], rest[n], MOVES_DEG, MOVES_M, MOVES_SCALE) for p in frames)]
    keep = [0]
    i = 0
    while i < clip.frames:
        j = i + 1
        while j < clip.frames:
            n = j + 1   # may i..n stand for the frames between?
            if any(_differs(_blend(frames[i][b], frames[n][b], (k - i) / (n - i)), frames[k][b], TOL_DEG, TOL_M, TOL_SCALE)
                   for k in range(i + 1, n) for b in bones):
                break
            j = n
        keep.append(j)
        i = j
    return bones, [(f, {b: frames[f][b] for b in bones}) for f in keep]


def _row(local):
    q, t, s = local
    return " ".join(f"{v:.7g}" for v in tuple(q) + tuple(t) + tuple(s))


def own_text(skeleton, clips):
    """OWN_FILE's text from her skeleton and her animations ({her animation's name: Clip})."""
    names = face_bones(skeleton)
    rest = pose_at(clips[REST_ANIM], 0, skeleton, names)
    lines = ["# Saria's own face for the co-op game (lichii/hook/coop_face_own.h), made from your game files by",
             "# puppet_pack.saria_face_own: her resting face, her expressions and her face animations, each a frame of",
             "# one of her own animations. Rotations x y z w, offsets x y z (metres), scales x y z, all her locals.",
             f"open {sf.lid_opening(skeleton):.3f}"]
    for n in names:
        lines.append(f"rest {n} {_row(rest[n])}")
    for name, (anim, frame) in POSES.items():
        pose = pose_at(clips[anim], frame, skeleton, names)
        for n in names:
            if _differs(pose[n], rest[n], MOVES_DEG, MOVES_M, MOVES_SCALE):
                lines.append(f"pose {name} {n} {_row(pose[n])}")
    for name, (anim, loop) in CLIPS.items():
        bones, samples = sample_clip(clips[anim], skeleton, names, rest)
        lines.append(f"clip {name} {clips[anim].frames} {FPS} {1 if loop else 0}")
        for i, b in enumerate(bones):
            lines.append(f"bone {i} {b}")
        for frame, pose in samples:
            lines.append(f"at {frame}")
            for i, b in enumerate(bones):
                lines.append(f"k {i} {_row(pose[b])}")
    return "\n".join(lines) + "\n"


def anim_names():
    return sorted({REST_ANIM} | {a for a, _ in POSES.values()} | {a for a, _ in CLIPS.values()})


def build(romfs):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    from puppet_pack import zs
    dicts = zs.Dicts.from_romfs(romfs)

    def load(rel):
        with open(os.path.join(romfs, rel), "rb") as f:
            return dicts.decompress(f.read())
    skeleton = sf.read_fskl(load(sf.MODELS["Saria"]))
    clips = read_clips(load(ANIMS), anim_names())
    # the check: her own blink shuts her lids on her closed pose (the pose coop_face.txt has from another animation)
    closed = sf.read_fska_bases(load(ANIMS), (sf.POSE_CLOSED_ANIM,))[sf.POSE_CLOSED_ANIM]
    by = {b.name: b for b in skeleton}
    blink = clips[CLIPS["blink"][0]]
    for lid in ("Eyelid_Up_Mid_L", "Eyelid_Up_Mid_R"):
        best = min(sf.angle_deg(closed[lid][0], blink.bones[lid].local(f, by[lid])[0]) for f in range(blink.frames + 1))
        if best > 0.5:
            raise ValueError(f"her blink does not reach her closed {lid} ({best:.2f} deg off): curves not read right")
    return skeleton, clips


def write_own(romfs, out_dir, log=print):
    """OWN_FILE into out_dir (made from romfs). Never overwrites: an existing file is an error."""
    skeleton, clips = build(romfs)
    text = own_text(skeleton, clips)
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, OWN_FILE)
    with open(path, "x", encoding="utf-8", newline="\n") as f:
        f.write(text)
    lines = text.splitlines()
    log(f"{path}: her own face ({sum(1 for x in lines if x.startswith('rest '))} rest bones, "
        f"{len(POSES)} expressions, {len(CLIPS)} animations, {sum(1 for x in lines if x.startswith('at '))} samples, "
        f"{len(text)} bytes)")
    return path


def report(romfs, log=print):
    skeleton, clips = build(romfs)
    names = face_bones(skeleton)
    rest = pose_at(clips[REST_ANIM], 0, skeleton, names)
    by = {b.name: b for b in skeleton}
    moved = [n for n in names if _differs(rest[n], (by[n].q, by[n].t, by[n].s), 0.5, 0.0003, 0.01)]
    log(f"her resting face ({REST_ANIM}, frame 0) differs from her bind on {len(moved)} of {len(names)} bones")
    for name, (anim, loop) in CLIPS.items():
        bones, samples = sample_clip(clips[anim], skeleton, names, rest)
        end = pose_at(clips[anim], clips[anim].frames, skeleton, names)
        start = pose_at(clips[anim], 0, skeleton, names)
        seam = max(sf.angle_deg(end[n][0], start[n][0]) for n in names)
        log(f"{name}: {anim}, {clips[anim].frames} frames, {len(bones)} bones moved, {len(samples)} samples, "
            f"end against start {seam:.2f} deg")


def main(argv):
    if len(argv) == 3 and argv[1] == "--report":
        report(argv[2])
        return 0
    if len(argv) != 3:
        print(__doc__)
        return 2
    write_own(argv[1], argv[2])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
