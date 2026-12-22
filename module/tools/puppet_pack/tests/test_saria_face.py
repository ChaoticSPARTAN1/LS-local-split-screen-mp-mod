"""Tests for Saria's face map (tools/puppet_pack/saria_face.py, the reference for lichii/hook/coop_face.cpp).
Synthetic skeletons only: no game files.

    python tools/puppet_pack/tests/test_saria_face.py
"""
import math
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import saria_face as F  # noqa: E402

SIDE = (0.0, 0.0, 1.0)   # the heads' side axis (x up the head, y forward, z to the left)


def about(axis, deg):
    return F.axis_angle(axis, math.radians(deg))


class Skel:
    def __init__(self):
        self.bones = []

    def add(self, name, parent, t=(0.0, 0.0, 0.0), q=F.IDENTITY):
        self.bones.append(F.Bone(name, parent, t, q))
        return len(self.bones) - 1

    def at(self, name):
        return [b.name for b in self.bones].index(name)


def add_lid(s, face, which, side, centre, bind, deg, r):
    root = s.add(f"Eyelid_{which}_{side}", face, centre, bind)
    ph = s.add(f"Ph_Eyelid_{which}_{side}", root)
    edge = (r * math.sin(math.radians(deg)), r * math.cos(math.radians(deg)), 0.0)
    s.add(f"Eyelid_{which}_Mid_{side}", ph, F.qrot(F.qinv(bind), edge))


def link_like(up=12, down=-38, head_q=F.IDENTITY):
    s = Skel()
    head = s.add("Head", s.add("Root", -1), (0, 0.9, 0), head_q)
    head2 = s.add("Head_2", head)
    face = s.add("Face_Root", head2)
    s.add("Ear_L", head2, (0.05, -0.01, 0.09))
    for side, z in (("L", 0.039), ("R", -0.039)):
        c = (0.063, 0.046, z)
        s.add("Eyeball_" + side, s.add("Eyeball_Root_" + side, face, c, about((0, 1, 0), -90)))
        add_lid(s, face, "Up", side, c, about((1, 0.3, 0.2), 79), up, 0.015)
        add_lid(s, face, "Down", side, c, about((0.2, 1, 0), 71), down, 0.015)
    mouth = s.add("Mouth_Root", face)
    s.add("Lip_Down", mouth, (-0.013, 0.104, 0), about(SIDE, 40))
    s.add("Eyebrow_1", face, (0.08, 0.103, 0))
    brow = s.add("Eyebrow_In_L", face, (0.08, 0.103, 0.021), about((1, 0, 0), -84))
    s.add("Eyebrow_In_1_L", s.add("Ph_Eyebrow_In_L", brow))
    mid = s.add("Eyebrow_Mid_L", face, (0.093, 0.096, 0.045), about((1, 0.3, 0), -60))
    s.add("Eyebrow_Mid_1_L", s.add("Ph_Eyebrow_Mid_L", mid))
    s.add("Eyebrow_Out_L", face, (0.099, 0.071, 0.078), about((0.2, 1, 0), -40))
    return s


def saria_like(up=15, down=-37, head_q=F.IDENTITY):
    s = Skel()
    head = s.add("Head", s.add("Root", -1), (0, 0.94, 0), head_q)
    face = s.add("Face_Root", head)
    s.add("Ear_L", head, (0.055, -0.013, 0.092))
    for side, z in (("L", 0.039), ("R", -0.039)):
        c = (0.061, 0.055, z)
        s.add("Eyeball_" + side, s.add("Eyeball_Root_" + side, face, c, about((0, 1, 0), -90)))
        add_lid(s, face, "Up", side, c, about((0, 1, 0), -90), up, 0.016)
        add_lid(s, face, "Down", side, c, about((0, 1, 0), -88), down, 0.016)
    s.add("Lip_Down", face, (-0.017, 0.109, 0), about(SIDE, 34))
    s.add("Eyebrow", face, (0.085, 0.108, 0))
    s.add("Ph_Eyebrow_In_L", s.add("Eyebrow_In_L", face, (0.085, 0.108, 0.019), about((1, 0.2, 0), -76)))
    s.add("Ph_Eyebrow_Mid_L", s.add("Eyebrow_Mid_L", face, (0.093, 0.103, 0.040), about((1, 0.2, 0), -50)))
    s.add("Eyebrow_Out_L", face, (0.083, 0.077, 0.077), about((0.3, 1, 0), -35))
    s.add("Eyebrow_Out_1_R", face)
    s.add("Hair_Root", head, (0.14, 0, 0))
    return s


def worlds(s, locals_=None):
    out = []
    for i, b in enumerate(s.bones):
        q, t = (locals_ or {}).get(i, (b.q, b.t))
        if b.parent < 0:
            out.append((q, t))
        else:
            pq, pp = out[b.parent]
            out.append((F.qmul(pq, q), F.add(pp, F.qrot(pq, t))))
    return out


def turn_of(s, writes, name):
    i = s.at(name)
    now = worlds(s, {d: (q, t) for d, q, t, _ in writes})[i][0]
    return F.qmul(now, F.qinv(worlds(s)[i][0]))


class FaceMapTest(unittest.TestCase):
    def test_names_and_helpers(self):
        link, saria = link_like(), saria_like()
        fm = F.FaceMap(link.bones, saria.bones)
        pairs = {saria.bones[d].name: link.bones[s].name for d, s in fm.pairs}
        self.assertEqual(pairs["Eyebrow"], "Eyebrow_1")
        self.assertEqual(pairs["Eyebrow_In_L"], "Eyebrow_In_1_L")
        self.assertNotIn("Ph_Eyelid_Up_L", pairs)
        self.assertNotIn("Hair_Root", pairs)
        self.assertEqual(fm.missing, ["Eyebrow_Out_1_R"])

    def test_bind_gives_bind(self):
        link, saria = link_like(), saria_like()
        for d, q, t, s in F.FaceMap(link.bones, saria.bones).apply(lambda i: None):
            self.assertLess(F.angle_deg(q, saria.bones[d].q), 0.01, saria.bones[d].name)
            self.assertLess(math.dist(t, saria.bones[d].t), 1e-6)

    def test_same_turn_in_the_face(self):
        link, saria = link_like(), saria_like()
        fm = F.FaceMap(link.bones, saria.bones)
        self.assertEqual(fm.lid_mode, "bones")
        lip, lid = link.bones[link.at("Lip_Down")], link.bones[link.at("Eyelid_Up_L")]
        pose = {link.at("Lip_Down"): (F.qmul(about(SIDE, -20), lip.q), None, None),
                link.at("Eyelid_Up_L"): (F.qmul(about(SIDE, 30), lid.q), None, None),
                link.at("Ph_Eyelid_Up_L"): (about((1, 0, 0), 40), None, None)}   # (a helper: ignored)
        w = fm.apply(lambda i: pose.get(i))
        self.assertLess(F.angle_deg(turn_of(saria, w, "Lip_Down"), about(SIDE, -20)), 0.05)
        self.assertLess(F.angle_deg(turn_of(saria, w, "Eyelid_Up_L"), about(SIDE, 30)), 0.05)
        self.assertLess(F.angle_deg(turn_of(saria, w, "Eyelid_Up_Mid_L"), about(SIDE, 30)), 0.05)

    def test_mouth_root_reaches_her_lips(self):
        link, saria = link_like(), saria_like()
        w = F.FaceMap(link.bones, saria.bones).apply(
            lambda i: (about(SIDE, -10), (0, 0, 0), None) if i == link.at("Mouth_Root") else None)
        self.assertLess(F.angle_deg(turn_of(saria, w, "Lip_Down"), about(SIDE, -10)), 0.05)

    def test_groups_off_and_gains(self):
        link, saria = link_like(), saria_like()
        fm = F.FaceMap(link.bones, saria.bones)
        lip = link.bones[link.at("Lip_Down")]
        pose = {link.at("Lip_Down"): (F.qmul(about(SIDE, -20), lip.q), None, None)}
        w = fm.apply(lambda i: pose.get(i), off=("mouth",))
        self.assertNotIn(saria.at("Lip_Down"), [d for d, *_ in w])
        w = fm.apply(lambda i: pose.get(i), gains={"mouth": 1.5})
        self.assertLess(F.angle_deg(turn_of(saria, w, "Lip_Down"), about(SIDE, -30)), 0.05)

    def test_group_gain_scales_moves_too(self):
        link, saria = link_like(), saria_like()
        fm = F.FaceMap(link.bones, saria.bones)
        lip = link.bones[link.at("Lip_Down")]
        pose = {link.at("Lip_Down"): (None, (lip.t[0] - 0.01, lip.t[1], lip.t[2]), None)}
        i = saria.at("Lip_Down")
        for g in (1.0, 0.5, 0.0):
            w = fm.apply(lambda k: pose.get(k), gains={"mouth": g})
            moved = worlds(saria)[i][1][0] - worlds(saria, {d: (q, t) for d, q, t, _ in w})[i][1][0]
            self.assertAlmostEqual(moved, 0.01 * fm.ratio * g, places=6)

    def test_narrow_eyes_swing_hers_in_proportion(self):
        link, saria = link_like(12, -30), saria_like()
        fm = F.FaceMap(link.bones, saria.bones)
        self.assertEqual(fm.lid_mode, "swing")
        self.assertAlmostEqual(fm.lid_ratio, 52 / 42, places=3)
        lid = link.bones[link.at("Eyelid_Up_L")]
        w = fm.apply(lambda i: (F.qmul(about(SIDE, 20), lid.q), None, None) if i == link.at("Eyelid_Up_L") else None)
        self.assertLess(F.angle_deg(turn_of(saria, w, "Eyelid_Up_L"), about(SIDE, 20 * fm.lid_ratio)), 0.1)

    def test_brow_tilt(self):
        """Dropped brows turn about a point halfway between the middle and outer bones, inner end down, by
        BROW_TILT_DEG_PER_MM per millimetre (up to the limit); raised ones the other way; 0 is no tilt."""
        link, saria = link_like(), saria_like(head_q=about(SIDE, 90))
        fm = F.FaceMap(link.bones, saria.bones)
        self.assertEqual(sorted(fm.brows), ["L"])
        self.assertLess(math.dist(fm.up, (1.0, 0.0, 0.0)), 1e-6)

        def down(mm):
            out = {}
            for n in ("Eyebrow_In_L", "Eyebrow_Mid_L", "Eyebrow_Out_L"):
                b = link.bones[link.at(n)]
                out[link.at(n)] = (None, (b.t[0] - mm / 1000.0, b.t[1], b.t[2]), None)
            return out
        names = [saria.at(n) for n in ("Eyebrow_In_L", "Eyebrow_Mid_L", "Eyebrow_Out_L")]
        bind = worlds(saria)

        def pose(mm, tilt):
            p = down(mm)
            return worlds(saria, {d: (q, t) for d, q, t, _ in fm.apply(lambda i: p.get(i), tilt=tilt)})
        flat, tilted = pose(2.0, 0.0), pose(2.0, 1.0)
        drop = 0.002 * fm.ratio
        for i in names:
            self.assertAlmostEqual(bind[i][1][1] - flat[i][1][1], drop, places=6)
        i, m, o = names
        self.assertLess(tilted[i][1][1], flat[i][1][1] - 0.001)
        self.assertGreater(tilted[o][1][1], flat[o][1][1] + 0.0005)
        want = F.BROW_TILT_DEG_PER_MM * drop * 1000
        for k in names:
            self.assertAlmostEqual(F.angle_deg(tilted[k][0], flat[k][0]), want, places=2)
        pivot = tuple((a + b) / 2 for a, b in zip(flat[m][1], flat[o][1]))
        self.assertAlmostEqual(math.dist(pivot, tilted[i][1]), math.dist(pivot, flat[i][1]), places=6)
        raised_flat, raised = pose(-2.0, 0.0), pose(-2.0, 1.0)
        self.assertGreater(raised[i][1][1], raised_flat[i][1][1] + 0.001)
        self.assertAlmostEqual(F.angle_deg(pose(10.0, 1.0)[m][0], pose(10.0, 0.0)[m][0]), F.BROW_TILT_MAX_DEG, places=2)
        self.assertAlmostEqual(F.angle_deg(pose(2.0, 0.5)[m][0], flat[m][0]), want / 2, places=2)
        off = fm.apply(lambda k: down(2.0).get(k), tilt=1.0, off=("brows",))
        self.assertNotIn(i, [d for d, *_ in off])

    def poses(self, fm, saria, deg=40, angry_deg=10, shut=0.0):
        up, down = saria.bones[saria.at("Eyelid_Up_L")], saria.bones[saria.at("Eyelid_Down_L")]
        c, a = F.qmul(about(SIDE, deg), up.q), F.qmul(about(SIDE, angry_deg), down.q)
        fmt = lambda q, t: " ".join(f"{v:.7f}" for v in tuple(q) + tuple(t))
        return F.parse_poses(f"# x\nopen {math.degrees(fm.aperture(fm.dst_lids)):.4f}\nshut 99 1\n"
                             f"shut {math.degrees(fm.aperture(fm.src_lids)):.4f} {shut}\n"
                             f"closed Eyelid_Up_L {fmt(c, up.t)}\nclosed Not_A_Bone 0 0 0 1 0 0 0\nbroken\n"
                             f"angry Eyelid_Down_L {fmt(a, down.t)}\n")

    def test_own_lids(self):
        """Her lids from her bind toward her own closed pose by how far his eye is shut (his lids' gap up his face,
        from his bind's to his shut pose's), clamped; taken only for her skeleton and a Link the poses name; angry lids
        by her brows."""
        link, saria = link_like(head_q=about(SIDE, 90)), saria_like(head_q=about(SIDE, 90))
        fm = F.FaceMap(link.bones, saria.bones)
        p = self.poses(fm, saria)
        self.assertEqual(sorted(p["closed"]), ["Eyelid_Up_L", "Not_A_Bone"])
        self.assertFalse(fm.set_lid_poses(dict(p, open=p["open"] + 5)))
        self.assertFalse(fm.set_lid_poses(dict(p, sources=[(99, 1)])))
        self.assertEqual(fm.lid_mode, "bones")
        self.assertTrue(fm.set_lid_poses(p))
        self.assertEqual(fm.lid_mode, "own")
        lid = link.bones[link.at("Eyelid_Up_L")]
        i = saria.at("Eyelid_Up_L")
        up_mid, down_mid = link.at("Eyelid_Up_Mid_L"), link.at("Eyelid_Down_Mid_L")

        def gap(deg):   # (his left lids' gap, up the model, with his upper lid's root turned deg)
            w = worlds(link, {link.at("Eyelid_Up_L"): (F.qmul(about(SIDE, deg), lid.q), lid.t)})
            return w[up_mid][1][1] - w[down_mid][1][1]

        def frac(deg):
            return max(0.0, min(1.0, (gap(0) - gap(deg)) / (gap(0) * F.LID_SHUT_AT)))   # (shut: a gap of 0)
        self.assertAlmostEqual(fm.lid_gap(fm.src_bind, "L"), gap(0), places=6)

        def turn(deg, **kw):
            pose = {link.at("Eyelid_Up_L"): (F.qmul(about(SIDE, deg), lid.q), None, None)}
            w = {d: q for d, q, t, s in fm.apply(lambda k: pose.get(k), **kw)}
            return F.angle_deg(w[i], saria.bones[i].q)
        self.assertAlmostEqual(turn(20), 40 * frac(20), places=2)
        self.assertGreater(frac(20), 0.2)
        self.assertAlmostEqual(turn(50), 40, places=3)       # (his upper edge below his lower one: past shut)
        self.assertLess(turn(-10), 0.01)
        self.assertAlmostEqual(turn(20, gains={"lids_up": 0.5}), 40 * 0.5 * frac(20), places=2)
        self.assertAlmostEqual(turn(20, lid_mode="bones"), 20, places=1)
        # angry lids: her lower lid toward her angry pose by how far her brows dropped
        j = saria.at("Eyelid_Down_L")
        brows = {}
        for n in ("Eyebrow_In_L", "Eyebrow_Mid_L", "Eyebrow_Out_L"):
            b = link.bones[link.at(n)]
            brows[link.at(n)] = (None, (b.t[0] - 0.001, b.t[1], b.t[2]), None)
        w = {d: q for d, q, t, s in fm.apply(lambda k: brows.get(k), angry=1.0)}
        self.assertAlmostEqual(F.angle_deg(w[j], saria.bones[j].q), 10 * min(1.0, fm.ratio / F.ANGRY_LIDS_DROP_MM), places=1)
        w = {d: q for d, q, t, s in fm.apply(lambda k: brows.get(k), angry=0.0)}
        self.assertLess(F.angle_deg(w[j], saria.bones[j].q), 0.01)

    def test_read_fskl(self):
        """A minimal FMDL/FSKL with two bones, one euler: names, parents, binds."""
        data = bytearray(0x400)
        data[0x10:0x14] = b"FMDL"
        struct.pack_into("<Q", data, 0x10 + 0x18, 0x40)
        data[0x40:0x44] = b"FSKL"
        struct.pack_into("<Q", data, 0x40 + 0x10, 0x100)
        struct.pack_into("<H", data, 0x40 + 0x38, 2)
        names = {0x300: b"Head", 0x310: b"Face_Root"}
        for at, n in names.items():
            struct.pack_into("<H", data, at, len(n))
            data[at + 2:at + 2 + len(n)] = n
        for i, (name_at, parent, euler) in enumerate(((0x300, -1, False), (0x310, 0, True))):
            o = 0x100 + 88 * i
            struct.pack_into("<Q", data, o, name_at)
            struct.pack_into("<h", data, o + 0x22, parent)
            struct.pack_into("<I", data, o + 0x2C, (1 << 12) if euler else 0)
            struct.pack_into("<3f", data, o + 0x30, 1, 1, 1)
            struct.pack_into("<4f", data, o + 0x3C, *((0.0, 0.0, math.pi / 2, 0.0) if euler else (0, 0, 0, 1)))
            struct.pack_into("<3f", data, o + 0x4C, 0.1 * i, 0, 0)
        bones = F.read_fskl(bytes(data))
        self.assertEqual([b.name for b in bones], ["Head", "Face_Root"])
        self.assertEqual(bones[1].parent, 0)
        self.assertLess(F.angle_deg(bones[1].q, about(SIDE, 90)), 1e-3)
        self.assertAlmostEqual(bones[1].t[0], 0.1, places=6)


if __name__ == "__main__":
    unittest.main()
