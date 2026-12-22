// Tests for a face of another model on a puppet (lichii/hook/coop_face.cpp, PLAN-saria-face.md).
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <map>
#include <string>
#include <vector>

#include "coop_face.h"

using CoopFace::Bone;
using CoopFace::Group;
using CoopFace::LidMode;
using CoopFace::Local;
using CoopFace::Map;
using CoopFace::Quat;
using CoopFace::Settings;
using CoopFace::Vec3;
using CoopFace::Write;

namespace {

constexpr float kDeg = 3.14159265f / 180.0f;

Quat Mul(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat Inv(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Quat About(Vec3 axis, float deg) {
    const float n = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    const float h = std::sin(deg * kDeg / 2) / n;
    return {axis[0] * h, axis[1] * h, axis[2] * h, std::cos(deg * kDeg / 2)};
}
Vec3 Rot(const Quat& q, const Vec3& v) {
    const Quat p = Mul(Mul(q, Quat{v[0], v[1], v[2], 0}), Inv(q));
    return {p[0], p[1], p[2]};
}
float AngleDeg(const Quat& a, const Quat& b) {
    const float d = std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return 2 * std::acos(std::min(1.0f, d)) / kDeg;
}
float Dist(const Vec3& a, const Vec3& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// The face's frame as the game's heads have it: x up the head, y forward, z to the left.
const Vec3 kSide{0, 0, 1};

struct Skel {
    std::vector<Bone> bones;
    int Add(std::string name, int parent, Vec3 t = {}, Quat q = {0, 0, 0, 1}) {
        bones.push_back(Bone{std::move(name), parent, t, q});
        return static_cast<int>(bones.size()) - 1;
    }
    int At(const std::string& n) const {
        for (std::size_t i = 0; i < bones.size(); ++i)
            if (bones[i].name == n) return static_cast<int>(i);
        return -1;
    }
};

// A lid: its root at the eye's centre, turned `bind`, its edge `deg` up from straight ahead, `r` out.
void AddLid(Skel& s, int face, const std::string& which, const std::string& side, Vec3 centre, Quat bind, float deg,
            float r, bool helper) {
    const int root = s.Add("Eyelid_" + which + "_" + side, face, centre, bind);
    int parent = root;
    if (helper) parent = s.Add("Ph_Eyelid_" + which + "_" + side, root);
    const Vec3 edge{r * std::sin(deg * kDeg), r * std::cos(deg * kDeg), 0.0f};
    s.Add("Eyelid_" + which + "_Mid_" + side, parent, Rot(Inv(bind), edge));
}

// Link-like: Head_2 between Head and the face, the lips under Mouth_Root, the brows one bone further down
// (Eyebrow_In_1_L under a helper), the lid roots turned 79 degrees from hers. `up`/`down`: the lids' edges.
Skel LinkLike(float up = 12, float down = -38, float eye_r = 0.015f, Quat head_q = {0, 0, 0, 1}) {
    Skel s;
    const int root = s.Add("Root", -1);
    const int head = s.Add("Head", root, {0, 0.9f, 0}, head_q);
    const int head2 = s.Add("Head_2", head);
    const int face = s.Add("Face_Root", head2);
    s.Add("Ear_L", head2, {0.05f, -0.01f, 0.09f});
    for (const auto& [side, z] : {std::pair{std::string("L"), 0.039f}, std::pair{std::string("R"), -0.039f}}) {
        const Vec3 c{0.063f, 0.046f, z};
        const int er = s.Add("Eyeball_Root_" + side, face, c, About({0, 1, 0}, -90));
        s.Add("Eyeball_" + side, er);
        AddLid(s, face, "Up", side, c, About({1, 0.3f, 0.2f}, 79), up, eye_r, true);
        AddLid(s, face, "Down", side, c, About({0.2f, 1, 0}, 71), down, eye_r, true);
    }
    const int mouth = s.Add("Mouth_Root", face);
    s.Add("Lip_Down", mouth, {-0.013f, 0.104f, 0}, About({0, 0, 1}, 40));
    s.Add("Eyebrow_1", face, {0.08f, 0.103f, 0});
    const int in = s.Add("Eyebrow_In_L", face, {0.08f, 0.103f, 0.021f}, About({1, 0, 0}, -84));
    const int ph = s.Add("Ph_Eyebrow_In_L", in);
    s.Add("Eyebrow_In_1_L", ph);
    const int mid = s.Add("Eyebrow_Mid_L", face, {0.093f, 0.096f, 0.045f}, About({1, 0.3f, 0}, -60));
    s.Add("Eyebrow_Mid_1_L", s.Add("Ph_Eyebrow_Mid_L", mid));
    s.Add("Eyebrow_Out_L", face, {0.099f, 0.071f, 0.078f}, About({0.2f, 1, 0}, -40));
    return s;
}

// Saria-like: no Head_2 or Mouth_Root, other binds, a few millimetres elsewhere, her hair under Head. `head`: the
// Head's bind turn (About(kSide, 90): the head's x up the model's y, as the game's).
Skel SariaLike(float up = 15, float down = -37, float eye_r = 0.016f, Quat head_q = {0, 0, 0, 1}) {
    Skel s;
    const int root = s.Add("Root", -1);
    const int head = s.Add("Head", root, {0, 0.94f, 0}, head_q);
    const int face = s.Add("Face_Root", head);
    s.Add("Ear_L", head, {0.055f, -0.013f, 0.092f});
    for (const auto& [side, z] : {std::pair{std::string("L"), 0.039f}, std::pair{std::string("R"), -0.039f}}) {
        const Vec3 c{0.061f, 0.055f, z};
        const int er = s.Add("Eyeball_Root_" + side, face, c, About({0, 1, 0}, -90));
        s.Add("Eyeball_" + side, er);
        AddLid(s, face, "Up", side, c, About({0, 1, 0}, -90), up, eye_r, true);
        AddLid(s, face, "Down", side, c, About({0, 1, 0}, -88), down, eye_r, true);
    }
    s.Add("Lip_Down", face, {-0.017f, 0.109f, 0}, About({0, 0, 1}, 34));
    s.Add("Eyebrow", face, {0.085f, 0.108f, 0});
    const int in = s.Add("Eyebrow_In_L", face, {0.085f, 0.108f, 0.019f}, About({1, 0.2f, 0}, -76));
    s.Add("Ph_Eyebrow_In_L", in);
    s.Add("Ph_Eyebrow_Mid_L", s.Add("Eyebrow_Mid_L", face, {0.093f, 0.103f, 0.040f}, About({1, 0.2f, 0}, -50)));
    s.Add("Eyebrow_Out_L", face, {0.083f, 0.077f, 0.077f}, About({0.3f, 1, 0}, -35));
    s.Add("Eyebrow_Out_1_R", face);   // (hers only: never written)
    s.Add("Hair_Root", head, {0.14f, 0, 0});
    return s;
}

struct World {
    Quat q{0, 0, 0, 1};
    Vec3 p{};
};

// Every bone's world from its bind with `locals` over it (model space).
std::vector<World> Worlds(const Skel& s, const std::map<int, std::pair<Quat, Vec3>>& locals = {}) {
    std::vector<World> w(s.bones.size());
    for (std::size_t i = 0; i < s.bones.size(); ++i) {
        const Bone& b = s.bones[i];
        Quat q = b.q;
        Vec3 t = b.t;
        if (const auto it = locals.find(static_cast<int>(i)); it != locals.end()) {
            q = it->second.first;
            t = it->second.second;
        }
        if (b.parent < 0) {
            w[i] = {q, t};
        } else {
            const World& p = w[b.parent];
            const Vec3 r = Rot(p.q, t);
            w[i] = {Mul(p.q, q), {p.p[0] + r[0], p.p[1] + r[1], p.p[2] + r[2]}};
        }
    }
    return w;
}

std::map<int, std::pair<Quat, Vec3>> AsLocals(const std::vector<Write>& writes) {
    std::map<int, std::pair<Quat, Vec3>> out;
    for (const Write& w : writes) out[w.bone] = {w.q, w.t};
    return out;
}

// The source's bones now: name -> local.
struct Pose {
    const Skel& skel;
    std::map<int, Local> at;
    Local& operator[](const std::string& name) { return at[skel.At(name)]; }
    std::function<const Local*(int)> Fn() const {
        return [this](int i) -> const Local* {
            const auto it = at.find(i);
            return it == at.end() ? nullptr : &it->second;
        };
    }
};

// Her bone's turn from its bind, in the model's frame.
Quat TurnOf(const Skel& s, const std::vector<Write>& writes, const std::string& name) {
    const auto bind = Worlds(s), now = Worlds(s, AsLocals(writes));
    const int i = s.At(name);
    return Mul(now[i].q, Inv(bind[i].q));
}

const Write* Find(const std::vector<Write>& writes, int bone) {
    for (const Write& w : writes)
        if (w.bone == bone) return &w;
    return nullptr;
}

Settings Env(std::map<std::string, std::string> vars) {
    return CoopFace::SettingsFrom([vars = std::move(vars)](const char* n) -> const char* {
        const auto it = vars.find(n);
        return it == vars.end() ? nullptr : it->second.c_str();
    });
}

}  // namespace

TEST_CASE("face: the face is Face_Root's subtree and the ears, the sender's mask leaves out the helpers") {
    const Skel link = LinkLike();
    const auto set = CoopFace::FaceSet(link.bones);
    const auto mask = CoopFace::FaceMask(link.bones);
    CHECK(set[link.At("Lip_Down")]);
    CHECK(set[link.At("Ear_L")]);
    CHECK(set[link.At("Ph_Eyelid_Up_L")]);
    CHECK_FALSE(mask[link.At("Ph_Eyelid_Up_L")]);
    CHECK(mask[link.At("Eyelid_Up_Mid_L")]);
    CHECK_FALSE(set[link.At("Head_2")]);
    const Skel saria = SariaLike();
    CHECK_FALSE(CoopFace::FaceSet(saria.bones)[saria.At("Hair_Root")]);
    CHECK(CoopFace::GroupOf("Lip_Sticky_Up_L") == Group::mouth);
    CHECK(CoopFace::GroupOf("Eyelid_Down_Mid_R") == Group::lids_down);
}

TEST_CASE("face: her bones find his by name, child Link's brows by their moving bones, helpers are not mapped") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    CHECK(map.SourceOf(saria.At("Eyebrow")) == link.At("Eyebrow_1"));
    CHECK(map.SourceOf(saria.At("Eyebrow_In_L")) == link.At("Eyebrow_In_1_L"));
    CHECK(map.SourceOf(saria.At("Lip_Down")) == link.At("Lip_Down"));
    CHECK(map.SourceOf(saria.At("Ph_Eyelid_Up_L")) == -1);
    CHECK(map.SourceOf(saria.At("Hair_Root")) == -1);
    REQUIRE(map.Missing().size() == 1);
    CHECK(map.Missing()[0] == "Eyebrow_Out_1_R");
}

TEST_CASE("face: his face at bind puts hers at her bind") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    const auto writes = map.Apply([](int) { return nullptr; }, Settings{});
    CHECK(writes.size() == map.Mapped() - 0);
    for (const Write& w : writes) {
        const Bone& b = saria.bones[w.bone];
        INFO(b.name);
        CHECK(AngleDeg(w.q, b.q) < 0.01f);
        CHECK(Dist(w.t, b.t) < 1e-5f);
        CHECK(w.s == Vec3{1, 1, 1});
    }
}

TEST_CASE("face: a turn of his bone is the same turn of hers in the face's frame, whatever the binds and parents") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    Pose pose{link, {}};
    // his lower lip down 20 degrees about the head's side axis (under Mouth_Root, at its bind: the face's frame)
    const Bone& lip = link.bones[link.At("Lip_Down")];
    pose["Lip_Down"].q = Mul(About(kSide, -20), lip.q);
    // his upper lid's root (79 degrees from hers at bind) 30 degrees closed
    const Bone& lid = link.bones[link.At("Eyelid_Up_L")];
    pose["Eyelid_Up_L"].q = Mul(About(kSide, -30), lid.q);
    const auto writes = map.Apply(pose.Fn(), Settings{});
    REQUIRE(map.Lids() == LidMode::bones);
    CHECK(AngleDeg(TurnOf(saria, writes, "Lip_Down"), About(kSide, -20)) < 0.05f);
    CHECK(AngleDeg(TurnOf(saria, writes, "Eyelid_Up_L"), About(kSide, -30)) < 0.05f);
    // (the lid's edge swings with it, round her eye's centre)
    CHECK(AngleDeg(TurnOf(saria, writes, "Eyelid_Up_Mid_L"), About(kSide, -30)) < 0.05f);
    // the other side untouched
    CHECK(AngleDeg(TurnOf(saria, writes, "Eyelid_Up_R"), Quat{0, 0, 0, 1}) < 0.05f);
}

TEST_CASE("face: his Mouth_Root's turn reaches her lips, which hang off her Face_Root") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    Pose pose{link, {}};
    pose["Mouth_Root"].q = About(kSide, -10);
    const auto writes = map.Apply(pose.Fn(), Settings{});
    CHECK(AngleDeg(TurnOf(saria, writes, "Lip_Down"), About(kSide, -10)) < 0.05f);
    // his lip swung round his Mouth_Root: hers moves as far (times the faces' size)
    const auto lb = Worlds(link), ln = Worlds(link, {{link.At("Mouth_Root"), {About(kSide, -10), {}}}});
    const int li = link.At("Lip_Down"), si = saria.At("Lip_Down");
    const Vec3 his{ln[li].p[0] - lb[li].p[0], ln[li].p[1] - lb[li].p[1], ln[li].p[2] - lb[li].p[2]};
    const auto sb = Worlds(saria), sn = Worlds(saria, AsLocals(writes));
    const Vec3 hers{sn[si].p[0] - sb[si].p[0], sn[si].p[1] - sb[si].p[1], sn[si].p[2] - sb[si].p[2]};
    CHECK(Dist(hers, {his[0] * map.SizeRatio(), his[1] * map.SizeRatio(), his[2] * map.SizeRatio()}) < 1e-5f);
}

TEST_CASE("face: a move of his bone moves hers as far, scaled by the faces' size and the move gain") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    Pose pose{link, {}};
    const Bone& lip = link.bones[link.At("Lip_Down")];
    pose["Lip_Down"].t = Vec3{lip.t[0] - 0.01f, lip.t[1], lip.t[2]};   // 1 cm down the head
    for (const float move : {1.0f, 0.5f}) {
        Settings s;
        s.move = move;
        const auto writes = map.Apply(pose.Fn(), s);
        const int si = saria.At("Lip_Down");
        const auto sb = Worlds(saria), sn = Worlds(saria, AsLocals(writes));
        CHECK(sb[si].p[0] - sn[si].p[0] == doctest::Approx(0.01f * map.SizeRatio() * move).epsilon(1e-3));
        CHECK(sn[si].p[1] == doctest::Approx(sb[si].p[1]).epsilon(1e-4));
    }
}

TEST_CASE("face: helper bones are held at bind on his side and never written on hers") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    Pose pose{link, {}};
    pose["Ph_Eyelid_Up_L"].q = About({1, 0, 0}, 40);
    pose["Ph_Eyebrow_In_L"].q = About({0, 1, 0}, 30);
    const auto writes = map.Apply(pose.Fn(), Settings{});
    const auto bind = map.Apply([](int) { return nullptr; }, Settings{});
    REQUIRE(writes.size() == bind.size());
    for (std::size_t i = 0; i < writes.size(); ++i) {
        CHECK(AngleDeg(writes[i].q, bind[i].q) < 0.01f);
        CHECK_FALSE(CoopFace::IsHelper(saria.bones[writes[i].bone].name));
    }
}

TEST_CASE("face: groups switch off and turn by their gain") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    Pose pose{link, {}};
    const Bone& lip = link.bones[link.At("Lip_Down")];
    pose["Lip_Down"].q = Mul(About(kSide, -20), lip.q);
    {
        const auto writes = map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_OFF", "ears,mouth"}}));
        CHECK(Find(writes, saria.At("Lip_Down")) == nullptr);
        CHECK(Find(writes, saria.At("Ear_L")) == nullptr);
        CHECK(Find(writes, saria.At("Eyelid_Up_L")) != nullptr);
    }
    CHECK(map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE", "0"}})).empty());
    {
        const auto writes = map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_OFF", "lids"}}));
        CHECK(Find(writes, saria.At("Eyelid_Up_L")) == nullptr);
        CHECK(Find(writes, saria.At("Eyelid_Down_Mid_R")) == nullptr);
    }
    CHECK(AngleDeg(TurnOf(saria, map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_MOUTH_GAIN", "0"}})), "Lip_Down"),
                   Quat{0, 0, 0, 1}) < 0.05f);
    CHECK(AngleDeg(TurnOf(saria, map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_MOUTH_GAIN", "1.5"}})), "Lip_Down"),
                   About(kSide, -30)) < 0.05f);
}

TEST_CASE("face: a group's gain scales its moves as well as its turns (a brow is mostly moved)") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    Pose pose{link, {}};
    const Bone& lip = link.bones[link.At("Lip_Down")];
    pose["Lip_Down"].t = Vec3{lip.t[0] - 0.01f, lip.t[1], lip.t[2]};   // 1 cm down the head
    const int si = saria.At("Lip_Down");
    const auto bind = Worlds(saria);
    for (const char* g : {"1", "0.5", "0"}) {
        const auto writes = map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_MOUTH_GAIN", g}}));
        const auto now = Worlds(saria, AsLocals(writes));
        CHECK(bind[si].p[0] - now[si].p[0] == doctest::Approx(0.01f * map.SizeRatio() * std::strtof(g, nullptr)).epsilon(1e-3));
    }
    // (another group's gain leaves it: the mouth at its default, soft)
    const auto writes = map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_BROW_GAIN", "0"}}));
    CHECK(bind[si].p[0] - Worlds(saria, AsLocals(writes))[si].p[0] ==
          doctest::Approx(0.01f * map.SizeRatio() * CoopFace::kSoftGain).epsilon(1e-3));
}

TEST_CASE("face: settings from the environment") {
    const Settings d = Env({});
    CHECK(d.on);
    CHECK(d.lids == LidMode::automatic);
    // (the game's defaults: ChaoticSPARTAN1's soft brows and mouth, the brow tilt on, the rest as his)
    CHECK(d.gain[static_cast<std::size_t>(Group::brows)] == doctest::Approx(0.7f));
    CHECK(d.gain[static_cast<std::size_t>(Group::mouth)] == doctest::Approx(0.7f));
    CHECK(d.gain[static_cast<std::size_t>(Group::lids_up)] == doctest::Approx(1.0f));
    CHECK(d.gain[static_cast<std::size_t>(Group::eyes)] == doctest::Approx(1.0f));
    CHECK(d.brow_tilt == doctest::Approx(1.0f));
    CHECK(Settings{}.brow_tilt == 0.0f);   // (Settings{}: the map alone)
    CHECK(Env({{"LICHII_COOP_FACE_BROW_TILT", "0"}}).brow_tilt == 0.0f);
    CHECK(Env({{"LICHII_COOP_FACE_BROW_TILT", "1.5"}}).brow_tilt == doctest::Approx(1.5f));
    CHECK(Env({{"LICHII_COOP_FACE_BROW_TILT", "3"}}).brow_tilt == doctest::Approx(1.0f));   // (out of range: ignored)
    CHECK(Env({{"LICHII_COOP_FACE_BROW_GAIN", "1"}, {"LICHII_COOP_FACE_MOUTH_GAIN", "1"}})
              .gain[static_cast<std::size_t>(Group::mouth)] == doctest::Approx(1.0f));
    const Settings s = Env({{"LICHII_COOP_FACE_LIDS", "swing"}, {"LICHII_COOP_FACE_LID_GAIN", "1.2"},
                            {"LICHII_COOP_FACE_BROW_GAIN", "7"}, {"LICHII_COOP_FACE_MOVE", "0.5"},
                            {"LICHII_COOP_FACE_OFF", "eyes"}});
    CHECK(s.lids == LidMode::swing);
    CHECK(s.gain[static_cast<std::size_t>(Group::lids_up)] == doctest::Approx(1.2f));
    CHECK(s.gain[static_cast<std::size_t>(Group::lids_down)] == doctest::Approx(1.2f));
    CHECK(s.gain[static_cast<std::size_t>(Group::brows)] == doctest::Approx(0.7f));   // (out of range: ignored)
    CHECK(s.move == doctest::Approx(0.5f));
    CHECK_FALSE(s.group_on[static_cast<std::size_t>(Group::eyes)]);
    CHECK(s.group_on[static_cast<std::size_t>(Group::mouth)]);
}

TEST_CASE("face: eyes that open as wide take the lids bone by bone, narrower ones swing hers round her eyes") {
    const Skel saria = SariaLike();
    CHECK(Map(LinkLike().bones, saria.bones).Lids() == LidMode::bones);           // (50 and 52 degrees)
    const Map adult(LinkLike(12, -30).bones, saria.bones);                         // (42 against 52)
    CHECK(adult.Lids() == LidMode::swing);
    CHECK(adult.LidRatio() == doctest::Approx(52.0f / 42.0f).epsilon(1e-3));
}

TEST_CASE("face: a swung lid closes her eye as far, for her opening, as his edge closes his") {
    const Skel link = LinkLike(12, -30), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    REQUIRE(map.Lids() == LidMode::swing);
    Pose pose{link, {}};
    // his upper lid's edge 20 degrees down round his eye (its root turned about the eyes' line: closing)
    const Bone& lid = link.bones[link.At("Eyelid_Up_L")];
    pose["Eyelid_Up_L"].q = Mul(About(kSide, 20), lid.q);
    const auto writes = map.Apply(pose.Fn(), Settings{});
    const float want = 20.0f * map.LidRatio();
    CHECK(AngleDeg(TurnOf(saria, writes, "Eyelid_Up_L"), About(kSide, want)) < 0.1f);
    // her edge went round her eye's centre, as far
    const auto sb = Worlds(saria), sn = Worlds(saria, AsLocals(writes));
    const int c = saria.At("Eyeball_Root_L"), e = saria.At("Eyelid_Up_Mid_L");
    const Vec3 v0{sb[e].p[0] - sb[c].p[0], sb[e].p[1] - sb[c].p[1], sb[e].p[2] - sb[c].p[2]};
    const Vec3 v1{sn[e].p[0] - sn[c].p[0], sn[e].p[1] - sn[c].p[1], sn[e].p[2] - sn[c].p[2]};
    const float a0 = std::atan2(v0[0], v0[1]) / kDeg, a1 = std::atan2(v1[0], v1[1]) / kDeg;
    CHECK(a0 - a1 == doctest::Approx(want).epsilon(1e-2));
    // with a gain, more of it; the other eye untouched
    Settings more;
    more.gain[static_cast<std::size_t>(Group::lids_up)] = 1.1f;
    CHECK(AngleDeg(TurnOf(saria, map.Apply(pose.Fn(), more), "Eyelid_Up_L"), About(kSide, want * 1.1f)) < 0.1f);
    CHECK(AngleDeg(TurnOf(saria, writes, "Eyelid_Up_R"), Quat{0, 0, 0, 1}) < 0.05f);
    // forced bone by bone, his lid's edge bone would not be swung: the mode is a setting
    CHECK(Find(map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_LIDS", "bones"}})), saria.At("Eyelid_Up_Mid_L")) != nullptr);
}

TEST_CASE("face: his scale reaches her bone") {
    const Skel link = LinkLike(), saria = SariaLike();
    const Map map(link.bones, saria.bones);
    Pose pose{link, {}};
    pose["Lip_Down"].s = Vec3{1.2f, 1.0f, 0.9f};
    const auto writes = map.Apply(pose.Fn(), Settings{});
    const Write* w = Find(writes, saria.At("Lip_Down"));
    REQUIRE(w != nullptr);
    CHECK(w->s == Vec3{1.2f, 1.0f, 0.9f});
}

namespace {

// His three left brow bones moved `mm` millimetres down the head (child Link's move one level down, under a helper:
// moving their parents moves them).
Pose BrowsDown(const Skel& link, float mm) {
    Pose pose{link, {}};
    for (const char* n : {"Eyebrow_In_L", "Eyebrow_Mid_L", "Eyebrow_Out_L"}) {
        const Bone& b = link.bones[link.At(n)];
        pose[n].t = Vec3{b.t[0] - mm / 1000.0f, b.t[1], b.t[2]};
    }
    return pose;
}

float Up(const std::vector<World>& w, int i) { return w[i].p[1]; }   // (her model's up: her head's x)

}  // namespace

TEST_CASE("face: the brow tilt turns her dropped brow about a point between its middle and outer bones, inner end down") {
    const Skel link = LinkLike(), saria = SariaLike(15, -37, 0.016f, About(kSide, 90));
    const Map map(link.bones, saria.bones);
    REQUIRE(map.Brows());
    const Pose pose = BrowsDown(link, 2.0f);
    const int in = saria.At("Eyebrow_In_L"), mid = saria.At("Eyebrow_Mid_L"), out = saria.At("Eyebrow_Out_L");
    const auto bind = Worlds(saria);
    Settings flat;   // (gain 1, no tilt: the brow only drops, as his)
    const auto w0 = Worlds(saria, AsLocals(map.Apply(pose.Fn(), flat)));
    const float drop = 0.002f * map.SizeRatio();
    for (const int i : {in, mid, out}) CHECK(Up(bind, i) - Up(w0, i) == doctest::Approx(drop).epsilon(1e-3));
    Settings tilted = flat;
    tilted.brow_tilt = 1.0f;
    const auto w1 = Worlds(saria, AsLocals(map.Apply(pose.Fn(), tilted)));
    // the inner end lower than the drop alone, the outer end higher: a frown
    CHECK(Up(w1, in) < Up(w0, in) - 0.001f);
    CHECK(Up(w1, out) > Up(w0, out) + 0.0005f);
    // each brow bone turned by the tilt: kBrowTiltDegPerMm per millimetre dropped
    const float want = CoopFace::kBrowTiltDegPerMm * drop * 1000.0f;
    for (const int i : {in, mid, out}) CHECK(AngleDeg(w1[i].q, w0[i].q) == doctest::Approx(want).epsilon(1e-2));
    // the pivot halfway between the middle and outer bones stays where the drop put it
    const auto half = [](const World& a, const World& b) {
        return Vec3{(a.p[0] + b.p[0]) / 2, (a.p[1] + b.p[1]) / 2, (a.p[2] + b.p[2]) / 2};
    };
    const Vec3 pivot0 = half(w0[mid], w0[out]);
    const float r0 = Dist(pivot0, w0[in].p), r1 = Dist(pivot0, w1[in].p);
    CHECK(r1 == doctest::Approx(r0).epsilon(1e-3));
    // the gain scales the turn, raised brows tilt the other way, and the turn has a limit
    tilted.brow_tilt = 0.5f;
    const auto wh = Worlds(saria, AsLocals(map.Apply(pose.Fn(), tilted)));
    CHECK(AngleDeg(wh[mid].q, w0[mid].q) == doctest::Approx(want / 2).epsilon(1e-2));
    tilted.brow_tilt = 1.0f;
    const Pose raised = BrowsDown(link, -2.0f);
    const auto r0w = Worlds(saria, AsLocals(map.Apply(raised.Fn(), flat)));
    const auto r1w = Worlds(saria, AsLocals(map.Apply(raised.Fn(), tilted)));
    CHECK(Up(r1w, in) > Up(r0w, in) + 0.001f);
    CHECK(Up(r1w, out) < Up(r0w, out) - 0.0005f);
    const Pose far = BrowsDown(link, 10.0f);
    const auto f0 = Worlds(saria, AsLocals(map.Apply(far.Fn(), flat)));
    const auto f1 = Worlds(saria, AsLocals(map.Apply(far.Fn(), tilted)));
    CHECK(AngleDeg(f1[mid].q, f0[mid].q) == doctest::Approx(CoopFace::kBrowTiltMaxDeg).epsilon(1e-2));
}

TEST_CASE("face: the brow tilt is off at 0 or with the brows off, and his face at bind leaves hers at bind with the defaults") {
    const Skel link = LinkLike(), saria = SariaLike(15, -37, 0.016f, About(kSide, 90));
    const Map map(link.bones, saria.bones);
    const Pose pose = BrowsDown(link, 2.0f);
    const auto off = map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_BROW_TILT", "0"}}));
    Settings soft;   // (what LICHII_COOP_FACE_BROW_TILT=0 gives: today's soft brows, dropped, not turned)
    soft.gain[static_cast<std::size_t>(Group::brows)] = CoopFace::kSoftGain;
    soft.gain[static_cast<std::size_t>(Group::mouth)] = CoopFace::kSoftGain;
    const auto plain = map.Apply(pose.Fn(), soft);
    REQUIRE(off.size() == plain.size());
    for (std::size_t i = 0; i < off.size(); ++i) {
        CHECK(AngleDeg(off[i].q, plain[i].q) < 0.01f);
        CHECK(Dist(off[i].t, plain[i].t) < 1e-6f);
    }
    CHECK(Find(map.Apply(pose.Fn(), Env({{"LICHII_COOP_FACE_OFF", "brows"}})), saria.At("Eyebrow_In_L")) == nullptr);
    for (const Write& w : map.Apply([](int) { return nullptr; }, Env({}))) {
        const Bone& b = saria.bones[w.bone];
        INFO(b.name);
        CHECK(AngleDeg(w.q, b.q) < 0.01f);
        CHECK(Dist(w.t, b.t) < 1e-5f);
    }
    // (a puppet without all three of a brow's bones has nothing to turn)
    Skel no_out = saria;
    no_out.bones[no_out.At("Eyebrow_Out_L")].name = "Brow_Out_L";
    CHECK(map.Brows());
    CHECK_FALSE(Map(link.bones, no_out.bones).Brows());
}

namespace {

// Her own lid poses for the synthetic skeletons: her upper left lid's root `deg` further about the side axis when
// shut, her lower left lid's root `angry_deg` when angry; his lids' gap shut `shut` mm.
std::string PosesText(const Map& map, const Skel& saria, float deg, float angry_deg, float shut) {
    const Bone& up = saria.bones[saria.At("Eyelid_Up_L")];
    const Bone& down = saria.bones[saria.At("Eyelid_Down_L")];
    const Quat c = Mul(About(kSide, deg), up.q), a = Mul(About(kSide, angry_deg), down.q);
    char text[1024];
    std::snprintf(text, sizeof text,
                  "# a comment\nopen %.4f\nshut 99 1\nshut %.4f %.4f\nclosed Eyelid_Up_L %.7f %.7f %.7f %.7f %.7f %.7f %.7f\n"
                  "closed Not_A_Bone 0 0 0 1 0 0 0\nbroken line\nangry Eyelid_Down_L %.7f %.7f %.7f %.7f %.7f %.7f %.7f\n",
                  map.PuppetOpening() / kDeg, map.SourceOpening() / kDeg, shut, c[0], c[1], c[2], c[3], up.t[0], up.t[1],
                  up.t[2], a[0], a[1], a[2], a[3], down.t[0], down.t[1], down.t[2]);
    return text;
}

// His upper left lid's root turned `deg` about the side axis (closing his left eye that far).
Pose LidClosed(const Skel& link, float deg) {
    Pose pose{link, {}};
    pose["Eyelid_Up_L"].q = Mul(About(kSide, deg), link.bones[link.At("Eyelid_Up_L")].q);
    return pose;
}

float TurnFromBind(const Skel& s, const std::vector<Write>& writes, const char* name) {
    const Write* w = Find(writes, s.At(name));
    return w ? AngleDeg(w->q, s.bones[s.At(name)].q) : -1.0f;
}

}  // namespace

TEST_CASE("face: lid poses parse, comments and broken lines skipped, and none without an open line or a closed bone") {
    const auto p = CoopFace::ParseLidPoses("# x\nopen 51.5\nshut 49.4 -8.0\nshut 41.6 -6.4\nclosed Eyelid_Up_L 0 0 0 2 1 2 3\n"
                                           "closed Eyelid_Up_R 1 2\nangry Eyelid_Down_L 0 0 0 1 0 0 0\n");
    REQUIRE(p.has_value());
    CHECK(p->open == doctest::Approx(51.5f));
    REQUIRE(p->sources.size() == 2);
    CHECK(p->sources[1].second == doctest::Approx(-6.4f));
    REQUIRE(p->closed.size() == 1);
    CHECK(p->closed[0].bone == "Eyelid_Up_L");
    CHECK(p->closed[0].q[3] == doctest::Approx(1.0f));   // (normalised)
    CHECK(p->closed[0].t == Vec3{1, 2, 3});
    CHECK(p->angry.size() == 1);
    CHECK_FALSE(CoopFace::ParseLidPoses("closed Eyelid_Up_L 0 0 0 1 0 0 0\n").has_value());
    CHECK_FALSE(CoopFace::ParseLidPoses("open 50\n").has_value());
    CHECK(CoopFace::LidModeName(LidMode::own) == "own");
}

TEST_CASE("face: her own lid poses are taken only for her skeleton and a Link they name, and the lids then go own") {
    const Skel link = LinkLike(), saria = SariaLike();
    Map map(link.bones, saria.bones);
    REQUIRE(map.Lids() == LidMode::bones);
    auto p = CoopFace::ParseLidPoses(PosesText(map, saria, 40, 10, 0));
    REQUIRE(p.has_value());
    auto wrong = *p;
    wrong.open += 5;   // (another puppet's)
    CHECK_FALSE(map.SetLidPoses(wrong));
    wrong = *p;
    wrong.sources = {{99, 1}};   // (no line for this Link)
    CHECK_FALSE(map.SetLidPoses(wrong));
    CHECK(map.Lids() == LidMode::bones);
    CHECK(map.SetLidPoses(*p));
    CHECK(map.Lids() == LidMode::own);
    CHECK(map.OwnLids());
    CHECK(map.AngryLids());
    // (a Map made after the pack's poses are set takes them itself)
    CoopFace::SetPackLidPoses(p);
    CHECK(Map(link.bones, saria.bones).Lids() == LidMode::own);
    CoopFace::SetPackLidPoses(std::nullopt);
    CHECK(Map(link.bones, saria.bones).Lids() == LidMode::bones);
}

TEST_CASE("face: own lids go from her bind toward her closed pose by how far his eye is shut, clamped, eye by eye") {
    // (his lids' gap up his face, from his bind's to shut (0 mm here): the heads' x up the model's y, as the game's)
    const Skel link = LinkLike(12, -38, 0.015f, About(kSide, 90)), saria = SariaLike(15, -37, 0.016f, About(kSide, 90));
    Map map(link.bones, saria.bones);
    REQUIRE(map.SetLidPoses(*CoopFace::ParseLidPoses(PosesText(map, saria, 40, 10, 0))));
    const int um = link.At("Eyelid_Up_Mid_L"), dm = link.At("Eyelid_Down_Mid_L"), root = link.At("Eyelid_Up_L");
    const auto gap = [&](float deg) {   // (his left lids' gap, up the model, his upper lid's root turned deg)
        const Bone& b = link.bones[root];
        const auto w = Worlds(link, {{root, {Mul(About(kSide, deg), b.q), b.t}}});
        return w[um].p[1] - w[dm].p[1];
    };
    const auto frac = [&](float deg) { return std::clamp((gap(0) - gap(deg)) / (gap(0) * CoopFace::kLidShutAt), 0.0f, 1.0f); };
    Settings s;
    const auto half = map.Apply(LidClosed(link, 20).Fn(), s);
    REQUIRE(frac(20) > 0.2f);
    CHECK(TurnFromBind(saria, half, "Eyelid_Up_L") == doctest::Approx(40.0f * frac(20)).epsilon(1e-2));
    CHECK(TurnFromBind(saria, half, "Eyelid_Up_R") < 0.05f);   // (no closed pose for it here: mapped, his right eye open)
    // shut (his edges level) and past it: all the way to her closed pose, no further
    CHECK(TurnFromBind(saria, map.Apply(LidClosed(link, 50).Fn(), s), "Eyelid_Up_L") == doctest::Approx(40.0f).epsilon(1e-3));
    const auto more = map.Apply(LidClosed(link, 60).Fn(), s);
    CHECK(TurnFromBind(saria, more, "Eyelid_Up_L") == doctest::Approx(40.0f).epsilon(1e-3));
    // wider than his bind: her bind
    CHECK(TurnFromBind(saria, map.Apply(LidClosed(link, -10).Fn(), s), "Eyelid_Up_L") < 0.1f);   // (float acos noise)
    // the lid gain scales the closing; her lid's offset stays hers (her pose's own)
    s.gain[static_cast<std::size_t>(Group::lids_up)] = 0.5f;
    CHECK(TurnFromBind(saria, map.Apply(LidClosed(link, 20).Fn(), s), "Eyelid_Up_L") ==
          doctest::Approx(20.0f * frac(20)).epsilon(1e-2));
    const Write* w = Find(more, saria.At("Eyelid_Up_L"));
    REQUIRE(w != nullptr);
    CHECK(Dist(w->t, saria.bones[saria.At("Eyelid_Up_L")].t) < 1e-6f);
    // LICHII_COOP_FACE_LIDS picks the other ways for an A/B, and the lids' off switch still holds
    CHECK(TurnFromBind(saria, map.Apply(LidClosed(link, 20).Fn(), Env({{"LICHII_COOP_FACE_LIDS", "bones"}})), "Eyelid_Up_L") ==
          doctest::Approx(20.0f).epsilon(1e-2));
    CHECK(Find(map.Apply(LidClosed(link, 20).Fn(), Env({{"LICHII_COOP_FACE_OFF", "lids_up"}})), saria.At("Eyelid_Up_L")) == nullptr);
}

TEST_CASE("face: angry lids are her own angry pose by how far her brows dropped, and off at 0") {
    const Skel link = LinkLike(), saria = SariaLike(15, -37, 0.016f, About(kSide, 90));
    Map map(link.bones, saria.bones);
    REQUIRE(map.SetLidPoses(*CoopFace::ParseLidPoses(PosesText(map, saria, 40, 10, 0))));
    Settings s;
    s.angry_lids = 1.0f;
    // his brows at rest: her lower lid at her bind
    CHECK(TurnFromBind(saria, map.Apply([](int) { return nullptr; }, s), "Eyelid_Down_L") < 0.01f);
    // his brows down 1 mm (half of kAngryLidsDropMm on her, times the faces' size): half way to her angry pose
    Pose brows = BrowsDown(link, 1.0f);
    const float want = 10.0f * std::min(1.0f, 1.0f * map.SizeRatio() / CoopFace::kAngryLidsDropMm);
    CHECK(TurnFromBind(saria, map.Apply(brows.Fn(), s), "Eyelid_Down_L") == doctest::Approx(want).epsilon(2e-2));
    s.angry_lids = 0.0f;
    CHECK(TurnFromBind(saria, map.Apply(brows.Fn(), s), "Eyelid_Down_L") < 0.01f);
    CHECK(Env({}).angry_lids == 0.0f);   // (off by default)
    CHECK(Env({{"LICHII_COOP_FACE_ANGRY_LIDS", "0.7"}}).angry_lids == doctest::Approx(0.7f));
}

// --- her own resting face and expressions (coop_face_own.h, Map::SetOwn) ---------------------------------------------
#include "coop_face_own.h"

namespace {

// Her own face for the synthetic skeleton: her lip 10 degrees and 2 mm off her bind at rest, her inner brow 4 degrees
// and 1 mm, her upper left lid's root 5 degrees. Angry: her inner brow 12 degrees and 3 mm off her rest, her lip 8
// degrees. Surprise: her inner brow the other way.
CoopFaceOwn::Data OwnFace(const Map& map, const Skel& saria) {
    CoopFaceOwn::Data d;
    d.open = map.PuppetOpening() / kDeg;
    const auto local = [&](const char* name, float deg, float mm) {
        const Bone& b = saria.bones[saria.At(name)];
        return CoopFaceOwn::Named{name, {Mul(About(kSide, deg), b.q), Vec3{b.t[0] + mm / 1000.0f, b.t[1], b.t[2]}, Vec3{1, 1, 1}}};
    };
    d.rest = {local("Lip_Down", 10, 2), local("Eyebrow_In_L", 4, 1), local("Eyelid_Up_L", 5, 0),
              CoopFaceOwn::Named{"Not_A_Bone", {}}, CoopFaceOwn::Named{"Ph_Eyebrow_In_L", {About(kSide, 30), {}, {1, 1, 1}}}};
    d.rest[0].l.s = {1, 1, 0.9f};
    d.poses["angry"] = {local("Eyebrow_In_L", 16, 4), local("Lip_Down", 18, 2)};
    d.poses["surprise"] = {local("Eyebrow_In_L", -8, -2)};
    return d;
}

const CoopFaceOwn::Local& RestOf(const CoopFaceOwn::Data& d, const char* name) {
    for (const auto& n : d.rest)
        if (n.bone == name) return n.l;
    return d.rest.front().l;
}

}  // namespace

TEST_CASE("face: her own resting face is taken only for her skeleton, and the switches are rest on, expressions his") {
    const Skel link = LinkLike(), saria = SariaLike();
    Map map(link.bones, saria.bones);
    CoopFaceOwn::Data own = OwnFace(map, saria);
    CHECK_FALSE(map.OwnRest());
    CoopFaceOwn::Data wrong = own;
    wrong.open += 5;   // (another puppet's)
    CHECK_FALSE(map.SetOwn(wrong));
    wrong = own;
    wrong.rest = {CoopFaceOwn::Named{"Not_A_Bone", {}}};
    CHECK_FALSE(map.SetOwn(wrong));
    CHECK_FALSE(map.OwnRest());
    CHECK(map.SetOwn(own));
    CHECK(map.OwnRest());
    CHECK(map.OwnExpressions());
    own.poses.erase("angry");
    CHECK(map.SetOwn(own));
    CHECK_FALSE(map.OwnExpressions());   // (no angry face of hers: his moves stay)
    CHECK(Env({}).rest);
    CHECK_FALSE(Env({}).own_expr);
    CHECK_FALSE(Env({{"LICHII_COOP_FACE_REST", "0"}}).rest);
    CHECK(Env({{"LICHII_COOP_FACE_MODE", "own"}}).own_expr);
    CHECK_FALSE(Env({{"LICHII_COOP_FACE_MODE", "delta"}}).own_expr);
}

TEST_CASE("face: his face at bind puts hers at her own rest, with its scale, and at her bind with the rest off or unset") {
    const Skel link = LinkLike(), saria = SariaLike();
    Map map(link.bones, saria.bones);
    const CoopFaceOwn::Data own = OwnFace(map, saria);
    const auto none = [](int) { return nullptr; };
    const auto before = map.Apply(none, Env({}));
    REQUIRE(map.SetOwn(own));
    const auto at_rest = map.Apply(none, Env({}));
    CHECK(at_rest.size() == before.size());   // (the same bones written)
    for (const char* name : {"Lip_Down", "Eyebrow_In_L", "Eyelid_Up_L"}) {
        CAPTURE(name);
        const Write* w = Find(at_rest, saria.At(name));
        REQUIRE(w != nullptr);
        CHECK(AngleDeg(w->q, RestOf(own, name).q) < 0.02f);
        CHECK(Dist(w->t, RestOf(own, name).t) < 1e-6f);
        CHECK(AngleDeg(w->q, saria.bones[saria.At(name)].q) > 3.0f);
    }
    CHECK(Find(at_rest, saria.At("Lip_Down"))->s[2] == doctest::Approx(0.9f));
    CHECK(Find(at_rest, saria.At("Ph_Eyebrow_In_L")) == nullptr);   // (a helper is never written, whatever the file says)
    // every other bone: her bind, as before
    for (const Write& w : at_rest) {
        const std::string& n = saria.bones[w.bone].name;
        if (n == "Lip_Down" || n == "Eyebrow_In_L" || n == "Eyelid_Up_L") continue;
        CAPTURE(n);
        const Write* b = Find(before, w.bone);
        REQUIRE(b != nullptr);
        CHECK(AngleDeg(w.q, b->q) < 0.02f);
        CHECK(Dist(w.t, b->t) < 1e-6f);
    }
    // off: exactly what it wrote before her rest was set
    const auto off = map.Apply(none, Env({{"LICHII_COOP_FACE_REST", "0"}}));
    REQUIRE(off.size() == before.size());
    for (std::size_t i = 0; i < off.size(); ++i) {
        CHECK(off[i].bone == before[i].bone);
        CHECK(AngleDeg(off[i].q, before[i].q) < 1e-3f);
        CHECK(Dist(off[i].t, before[i].t) < 1e-7f);
        CHECK(off[i].s == before[i].s);
    }
}

TEST_CASE("face: his bone's turn and move are made from her rest as they were from her bind") {
    const Skel link = LinkLike(), saria = SariaLike();
    Map plain(link.bones, saria.bones), rested(link.bones, saria.bones);
    const CoopFaceOwn::Data own = OwnFace(rested, saria);
    REQUIRE(rested.SetOwn(own));
    Pose pose{link, {}};
    const Bone& lip = link.bones[link.At("Lip_Down")];
    pose["Lip_Down"].q = Mul(About({0.3f, 1, 0.2f}, 25), lip.q);
    pose["Lip_Down"].t = Vec3{lip.t[0] - 0.004f, lip.t[1] + 0.001f, lip.t[2]};
    Settings s;   // (the map alone: every gain 1)
    const auto plain_writes = plain.Apply(pose.Fn(), s);
    const Write* a = Find(plain_writes, saria.At("Lip_Down"));
    const auto rested_writes = rested.Apply(pose.Fn(), s);
    const Write* b = Find(rested_writes, saria.At("Lip_Down"));
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    const Bone& hers = saria.bones[saria.At("Lip_Down")];
    const CoopFaceOwn::Local& rest = RestOf(own, "Lip_Down");
    // (her lip hangs off her Face_Root, at its bind either way: the turn in its parent's frame is the same turn)
    const Quat turn_bind = Mul(a->q, Inv(hers.q)), turn_rest = Mul(b->q, Inv(rest.q));
    CHECK(AngleDeg(turn_bind, turn_rest) < 0.05f);
    CHECK(AngleDeg(turn_bind, Quat{0, 0, 0, 1}) == doctest::Approx(25.0f).epsilon(1e-2));
    const Vec3 move_bind{a->t[0] - hers.t[0], a->t[1] - hers.t[1], a->t[2] - hers.t[2]};
    const Vec3 move_rest{b->t[0] - rest.t[0], b->t[1] - rest.t[1], b->t[2] - rest.t[2]};
    CHECK(Dist(move_bind, move_rest) < 1e-5f);
    CHECK(b->s[2] == doctest::Approx(0.9f));   // (her rest's scale stays under his)
}

TEST_CASE("face: her own lids close from her resting lids to her closed pose") {
    const Skel link = LinkLike(12, -38, 0.015f, About(kSide, 90)), saria = SariaLike(15, -37, 0.016f, About(kSide, 90));
    Map map(link.bones, saria.bones);
    REQUIRE(map.SetLidPoses(*CoopFace::ParseLidPoses(PosesText(map, saria, 40, 10, 0))));
    const CoopFaceOwn::Data own = OwnFace(map, saria);
    REQUIRE(map.SetOwn(own));
    Settings s;
    const auto at_rest = map.Apply([](int) { return nullptr; }, s);
    const Write* open = Find(at_rest, saria.At("Eyelid_Up_L"));
    REQUIRE(open != nullptr);
    CHECK(AngleDeg(open->q, RestOf(own, "Eyelid_Up_L").q) < 0.02f);   // (5 degrees off her bind: her rest)
    CHECK(TurnFromBind(saria, map.Apply(LidClosed(link, 50).Fn(), s), "Eyelid_Up_L") == doctest::Approx(40.0f).epsilon(1e-3));
    const float half = TurnFromBind(saria, map.Apply(LidClosed(link, 20).Fn(), s), "Eyelid_Up_L");
    CHECK(half > 5.0f);
    CHECK(half < 40.0f);
}

TEST_CASE("face: her own expressions, her brows go to her angry face by how far his dropped, to her surprised one as they rise") {
    const Skel link = LinkLike(12, -38, 0.015f, About(kSide, 90)), saria = SariaLike(15, -37, 0.016f, About(kSide, 90));
    Map map(link.bones, saria.bones);
    const CoopFaceOwn::Data own = OwnFace(map, saria);
    REQUIRE(map.SetOwn(own));
    const Settings s = Env({{"LICHII_COOP_FACE_MODE", "own"}});
    const int brow = saria.At("Eyebrow_In_L"), lip = saria.At("Lip_Down");
    const CoopFaceOwn::Local& rest = RestOf(own, "Eyebrow_In_L");
    const CoopFaceOwn::Local& angry = own.poses.at("angry")[0].l;
    const CoopFaceOwn::Local& surprise = own.poses.at("surprise")[0].l;
    // his brows at rest: her rest, no expression
    auto w = map.Apply([](int) { return nullptr; }, s);
    CHECK(AngleDeg(Find(w, brow)->q, rest.q) < 0.02f);
    CHECK(map.LastExpression() == std::array<float, 3>{0, 0, 0});
    // half of kExprDropMm: half way to her angry face, her brow as her pose has it (not his move, no tilt)
    w = map.Apply(BrowsDown(link, CoopFace::kExprDropMm / 2).Fn(), s);
    CHECK(map.LastExpression()[0] == doctest::Approx(0.5f).epsilon(1e-2));
    CHECK(AngleDeg(Find(w, brow)->q, rest.q) == doctest::Approx(6.0f).epsilon(2e-2));
    CHECK(AngleDeg(Find(w, brow)->q, angry.q) == doctest::Approx(6.0f).epsilon(2e-2));
    CHECK(Find(w, brow)->t[0] == doctest::Approx((rest.t[0] + angry.t[0]) / 2).epsilon(1e-4));
    CHECK(AngleDeg(Find(w, lip)->q, RestOf(own, "Lip_Down").q) == doctest::Approx(4.0f).epsilon(2e-2));   // (her angry mouth, half)
    // all of it and past it: her angry face, no further
    w = map.Apply(BrowsDown(link, CoopFace::kExprDropMm * 2).Fn(), s);
    CHECK(map.LastExpression()[0] == doctest::Approx(1.0f));
    CHECK(AngleDeg(Find(w, brow)->q, angry.q) < 0.02f);
    CHECK(Dist(Find(w, brow)->t, angry.t) < 1e-6f);
    // raised: her surprised face
    w = map.Apply(BrowsDown(link, -CoopFace::kExprRiseMm).Fn(), s);
    CHECK(map.LastExpression()[1] == doctest::Approx(1.0f));
    CHECK(AngleDeg(Find(w, brow)->q, surprise.q) < 0.02f);
    // his mouth still moves hers on top of her expression
    Pose pose = BrowsDown(link, CoopFace::kExprDropMm * 2);
    pose["Lip_Down"].q = Mul(About(kSide, 20), link.bones[link.At("Lip_Down")].q);
    w = map.Apply(pose.Fn(), s);
    CHECK(AngleDeg(Find(w, lip)->q, own.poses.at("angry")[1].l.q) > 5.0f);
    // the default (his moves): her brow is not her pose, and nothing is counted
    w = map.Apply(BrowsDown(link, CoopFace::kExprDropMm * 2).Fn(), Env({}));
    CHECK(AngleDeg(Find(w, brow)->q, angry.q) > 1.0f);
    CHECK(map.LastExpression() == std::array<float, 3>{0, 0, 0});
    // and with her rest off there is no expression of hers either
    w = map.Apply(BrowsDown(link, CoopFace::kExprDropMm * 2).Fn(), Env({{"LICHII_COOP_FACE_MODE", "own"}, {"LICHII_COOP_FACE_REST", "0"}}));
    CHECK(map.LastExpression() == std::array<float, 3>{0, 0, 0});
}

TEST_CASE("face: her own expressions, his eyes shut with his brows down is her hurt face, in place of her angry one") {
    const Skel link = LinkLike(12, -38, 0.015f, About(kSide, 90)), saria = SariaLike(15, -37, 0.016f, About(kSide, 90));
    Map map(link.bones, saria.bones);
    REQUIRE(map.SetLidPoses(*CoopFace::ParseLidPoses(PosesText(map, saria, 40, 10, 0))));
    CoopFaceOwn::Data own = OwnFace(map, saria);
    const Bone& b = saria.bones[saria.At("Lip_Down")];
    own.poses["hurt"] = {CoopFaceOwn::Named{"Lip_Down", {Mul(About(kSide, 40), b.q), b.t, {1, 1, 1}}}};
    REQUIRE(map.SetOwn(own));
    const Settings s = Env({{"LICHII_COOP_FACE_MODE", "own"}});
    Pose pose = BrowsDown(link, CoopFace::kExprDropMm * 2);
    for (const char* side : {"L", "R"}) {   // (both his eyes shut)
        const std::string n = std::string("Eyelid_Up_") + side;
        pose[n].q = Mul(About(kSide, 50), link.bones[link.At(n)].q);
    }
    const auto w = map.Apply(pose.Fn(), s);
    CHECK(map.LastExpression()[2] == doctest::Approx(1.0f));
    CHECK(map.LastExpression()[0] == doctest::Approx(0.0f));
    CHECK(AngleDeg(Find(w, saria.At("Lip_Down"))->q, own.poses.at("hurt")[0].l.q) < 0.05f);
    // one eye open: no hurt face, her angry one
    Pose wink = BrowsDown(link, CoopFace::kExprDropMm * 2);
    wink["Eyelid_Up_L"].q = Mul(About(kSide, 50), link.bones[link.At("Eyelid_Up_L")].q);
    map.Apply(wink.Fn(), s);
    CHECK(map.LastExpression()[2] == doctest::Approx(0.0f));
    CHECK(map.LastExpression()[0] == doctest::Approx(1.0f));
}
