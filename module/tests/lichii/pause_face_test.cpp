// SPDX-License-Identifier: GPL-3.0-or-later
// The pause close-up's Saria: the bones that are hers, and her own face on them (lichii/hook/coop_pause_face.h).
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "coop_pause_face.h"

namespace {

namespace F = CoopPauseFace;
using CoopFace::Bone;

struct Skel {
    std::vector<Bone> bones;
    int Add(std::string name, int parent) {
        bones.push_back(Bone{std::move(name), parent, {}, {0, 0, 0, 1}});
        return static_cast<int>(bones.size()) - 1;
    }
    int At(const std::string& n) const {
        for (std::size_t i = 0; i < bones.size(); ++i)
            if (bones[i].name == n) return static_cast<int>(i);
        return -1;
    }
};

// Her skeleton's shape (Npc_Kokiri_WC_Saria): the face under Head, the lips straight under Face_Root, the lids' edge
// bones under their helper roots.
Skel SariaLike() {
    Skel s;
    const int root = s.Add("Root", -1);
    const int skl = s.Add("Skl_Root", root);
    const int spine = s.Add("Spine_1", skl);
    const int head = s.Add("Head", spine);
    s.Add("Hair_Root", head);
    s.Add("Ear_L", head);
    s.Add("Ear_R", head);
    const int face = s.Add("Face_Root", head);
    const int lid = s.Add("Eyelid_Up_L", face);
    const int ph = s.Add("Ph_Eyelid_Up_L", lid);
    s.Add("Eyelid_Up_Mid_L", ph);
    s.Add("Eyelid_Down_L", face);
    const int socket = s.Add("Eyeball_Root_L", face);
    s.Add("Eyeball_L", socket);
    const int socket_r = s.Add("Eyeball_Root_R", face);
    s.Add("Eyeball_R", socket_r);
    const int brow = s.Add("Eyebrow_In_L", face);
    s.Add("Ph_Eyebrow_In_L", brow);
    s.Add("Lip_Up", face);
    s.Add("SmileLine_1_L", face);
    s.Add("Chin", face);
    s.Add("Arm_1_L", spine);
    s.Add("Ph_Knee_L", skl);
    s.Add("Weapon_R", spine);
    return s;
}

bool Has(const std::vector<int>& v, int i) { return std::find(v.begin(), v.end(), i) != v.end(); }

}  // namespace

TEST_CASE("pause face: the switch, her own face by default, each step back by name, hair only when off") {
    CHECK(F::KeepFrom(nullptr) == F::Keep::own);
    CHECK(F::KeepFrom("") == F::Keep::own);
    CHECK(F::KeepFrom("1") == F::Keep::own);
    CHECK(F::KeepFrom("on") == F::Keep::own);
    CHECK(F::KeepFrom("own") == F::Keep::own);
    CHECK(F::KeepFrom("blink") == F::Keep::blink);
    CHECK(F::KeepFrom("rest") == F::Keep::rest);
    CHECK(F::KeepFrom("bind") == F::Keep::face);
    CHECK(F::KeepFrom("0") == F::Keep::hair);
    CHECK(F::KeepFrom("off") == F::Keep::hair);
    CHECK(F::KeepFrom("link") == F::Keep::hair);
    CHECK(F::KeepFrom("eyes") == F::Keep::face_eyes_free);
    CHECK(std::string(F::KeepName(F::Keep::hair)) == "hair");
    CHECK(std::string(F::KeepName(F::Keep::face)) == "bind");
    CHECK(std::string(F::KeepName(F::Keep::face_eyes_free)) == "bind, eyes free");
    CHECK(std::string(F::KeepName(F::Keep::rest)) == "rest");
    CHECK(std::string(F::KeepName(F::Keep::blink)) == "blink");
    CHECK(std::string(F::KeepName(F::Keep::own)) == "own");
}

TEST_CASE("pause face: her hair's root and her whole face keep her bind, helpers and her body do not") {
    const Skel s = SariaLike();
    const auto own = F::OwnBindBones(s.bones, F::Keep::face);
    for (const char* n : {"Hair_Root", "Ear_L", "Ear_R", "Face_Root", "Eyelid_Up_L", "Eyelid_Up_Mid_L", "Eyelid_Down_L",
                          "Eyeball_Root_L", "Eyeball_L", "Eyeball_Root_R", "Eyeball_R", "Eyebrow_In_L", "Lip_Up",
                          "SmileLine_1_L", "Chin"}) {
        CAPTURE(n);
        CHECK(Has(own, s.At(n)));
    }
    for (const char* n : {"Root", "Skl_Root", "Spine_1", "Head", "Ph_Eyelid_Up_L", "Ph_Eyebrow_In_L", "Arm_1_L",
                          "Ph_Knee_L", "Weapon_R"}) {
        CAPTURE(n);
        CHECK_FALSE(Has(own, s.At(n)));
    }
    CHECK(own.size() == 15);
    CHECK(std::is_sorted(own.begin(), own.end()));
    CHECK(std::adjacent_find(own.begin(), own.end()) == own.end());
}

TEST_CASE("pause face: off keeps only her hair's root, as before") {
    const Skel s = SariaLike();
    const auto own = F::OwnBindBones(s.bones, F::Keep::hair);
    REQUIRE(own.size() == 1);
    CHECK(own[0] == s.At("Hair_Root"));
}

TEST_CASE("pause face: eyes free leaves the eyeballs to the animation, their sockets stay hers") {
    const Skel s = SariaLike();
    const auto own = F::OwnBindBones(s.bones, F::Keep::face_eyes_free);
    CHECK_FALSE(Has(own, s.At("Eyeball_L")));
    CHECK_FALSE(Has(own, s.At("Eyeball_R")));
    CHECK(Has(own, s.At("Eyeball_Root_L")));
    CHECK(Has(own, s.At("Eyeball_Root_R")));
    CHECK(Has(own, s.At("Eyelid_Up_Mid_L")));
    CHECK(Has(own, s.At("Hair_Root")));
    CHECK(own.size() == 13);
}

TEST_CASE("pause face: a skeleton with no face or no hair root gives what it has, an empty one nothing") {
    Skel s;
    const int root = s.Add("Root", -1);
    s.Add("Head", root);
    CHECK(F::OwnBindBones(s.bones, F::Keep::face).empty());
    const int hair = s.Add("Hair_Root", 1);
    const auto own = F::OwnBindBones(s.bones, F::Keep::face);
    REQUIRE(own.size() == 1);
    CHECK(own[0] == hair);
    CHECK(F::OwnBindBones({}, F::Keep::face).empty());
    CHECK(F::OwnBindBones({}, F::Keep::hair).empty());
}

// --- her own face on those bones (Face) ---------------------------------------------------------------------------

namespace {

constexpr float kDeg = 3.14159265f / 180.0f;
CoopFace::Quat AboutZ(float deg) { return {0, 0, std::sin(deg * kDeg / 2), std::cos(deg * kDeg / 2)}; }
float AngleDeg(const CoopFace::Quat& a, const CoopFace::Quat& b) {
    const float d = std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return 2 * std::acos(std::min(1.0f, d)) / kDeg;
}
std::string Row(float deg, float s = 1) {
    const CoopFace::Quat q = AboutZ(deg);
    char t[160];
    std::snprintf(t, sizeof t, "%.7f %.7f %.7f %.7f 0.01 0.02 0.03 %.3f 1 1", q[0], q[1], q[2], q[3], s);
    return t;
}

// Her own face for SariaLike: her lip 7 degrees off her bind at rest (scale 0.9), her lid's root 3; her wait holds
// both; her blink shuts her lid's root 40 degrees at frame 4 of 16. A bone of the file she has not is ignored.
std::shared_ptr<const CoopFaceOwn::Data> Own(bool clips = true) {
    std::string t = "open 51.5\nrest Lip_Up " + Row(7, 0.9f) + "\nrest Eyelid_Up_L " + Row(3) + "\nrest Eyeball_L " + Row(0) +
                    "\nrest Eyeball_R " + Row(0) + "\nrest Chin " + Row(0) + "\nrest SmileLine_1_L " + Row(0) + "\nrest Eyelid_Down_L " +
                    Row(0) + "\nrest Eyebrow_In_L " + Row(0) + "\nrest Not_Hers " + Row(50) + "\n";
    if (clips) {
        t += "clip wait 100 30 1\nbone 0 Lip_Up\nat 0\nk 0 " + Row(7, 0.9f) + "\nat 100\nk 0 " + Row(7, 0.9f) + "\n";
        t += "clip blink 16 30 0\nbone 0 Eyelid_Up_L\nat 0\nk 0 " + Row(3) + "\nat 4\nk 0 " + Row(40) + "\nat 16\nk 0 " + Row(3) + "\n";
    }
    auto d = CoopFaceOwn::Parse(t);
    REQUIRE(d.has_value());
    return std::make_shared<const CoopFaceOwn::Data>(std::move(*d));
}

const F::BoneWrite* Find(const std::vector<F::BoneWrite>& w, int bone) {
    for (const F::BoneWrite& x : w)
        if (x.bone == bone) return &x;
    return nullptr;
}

}  // namespace

TEST_CASE("pause face: without her own file, or with bind asked, her face bones are written at her bind, never her hair or body") {
    const Skel s = SariaLike();
    for (const F::Keep keep : {F::Keep::own, F::Keep::blink, F::Keep::rest, F::Keep::face}) {
        F::Face face(s.bones, keep, nullptr);
        CHECK(face.Does() == F::Keep::face);
        CHECK(face.FaceBones() == 14);   // (the 15 own bones less her hair's root)
        const auto& w = face.Step(1.0f, true);
        REQUIRE(w.size() == 14);
        for (const F::BoneWrite& x : w) {
            CHECK(x.local);
            CHECK(x.q == s.bones[static_cast<std::size_t>(x.bone)].q);
            CHECK(x.s == CoopFace::Vec3{1, 1, 1});
        }
        CHECK(Find(w, s.At("Hair_Root")) == nullptr);
        CHECK(Find(w, s.At("Head")) == nullptr);
        CHECK(Find(w, s.At("Ph_Eyelid_Up_L")) == nullptr);
        CHECK(Find(w, s.At("Arm_1_L")) == nullptr);
    }
    F::Face with_file(s.bones, F::Keep::face, Own());
    CHECK(with_file.Does() == F::Keep::face);   // (bind asked: her file is not used)
    CHECK(AngleDeg(Find(with_file.Step(0, false), s.At("Lip_Up"))->q, {0, 0, 0, 1}) < 0.01f);
    CHECK(with_file.Describe() == "her own face on 14 bones (bind): her bind, still");
}

TEST_CASE("pause face: off writes nothing, a skeleton with no face nothing, eyes free leaves the eyeballs out") {
    const Skel s = SariaLike();
    F::Face off(s.bones, F::Keep::hair, Own());
    CHECK(off.Empty());
    CHECK(off.Step(1.0f, true).empty());
    CHECK(off.Describe() == "her face is left to Link's animation (hair)");
    Skel body;
    body.Add("Root", -1);
    body.Add("Head", 0);
    body.Add("Hair_Root", 1);
    F::Face none(body.bones, F::Keep::own, Own(), 0.82f, 0.78f);
    CHECK(none.Empty());   // (not even the head's scale: another model's pouch actor is left as it was)
    CHECK(none.Does() == F::Keep::hair);
    F::Face eyes(s.bones, F::Keep::face_eyes_free, Own());
    CHECK(eyes.FaceBones() == 12);
    CHECK(Find(eyes.Step(0, false), s.At("Eyeball_L")) == nullptr);
    CHECK(Find(eyes.Step(0, false), s.At("Eyeball_Root_L")) != nullptr);
}

TEST_CASE("pause face: with her own file her face rests at her own rest, a bone the file lacks at her bind") {
    const Skel s = SariaLike();
    F::Face face(s.bones, F::Keep::rest, Own());
    CHECK(face.Does() == F::Keep::rest);
    const auto& w = face.Step(3.0f, true);
    REQUIRE(w.size() == 14);
    const F::BoneWrite* lip = Find(w, s.At("Lip_Up"));
    REQUIRE(lip != nullptr);
    CHECK(AngleDeg(lip->q, AboutZ(7)) < 0.01f);
    CHECK(lip->t[1] == doctest::Approx(0.02f));
    CHECK(lip->s[0] == doctest::Approx(0.9f));
    CHECK(AngleDeg(Find(w, s.At("Eyelid_Up_L"))->q, AboutZ(3)) < 0.01f);
    CHECK(AngleDeg(Find(w, s.At("Face_Root"))->q, {0, 0, 0, 1}) < 0.01f);   // (not in the file: her bind)
    CHECK(face.Describe() == "her own face on 14 bones (rest): her resting face, still");
    // a file that is not her skeleton's (under half her face bones found) is not used
    auto other = CoopFaceOwn::Parse("open 40\nrest Lip_Up " + Row(7) + "\nrest A " + Row(1) + "\nrest B " + Row(1) + "\n");
    REQUIRE(other.has_value());
    CHECK(F::Face(s.bones, F::Keep::own, std::make_shared<const CoopFaceOwn::Data>(*other)).Does() == F::Keep::face);
    // asked for more than the file has: what it has
    CHECK(F::Face(s.bones, F::Keep::own, Own(false)).Does() == F::Keep::rest);
    CHECK(F::Face(s.bones, F::Keep::own, Own()).Does() == F::Keep::blink);   // (no random waits in this file)
}

TEST_CASE("pause face: her face moves on only while a menu is open, and her blink shuts her lid on her own pose") {
    const Skel s = SariaLike();
    F::Face face(s.bones, F::Keep::blink, Own());
    REQUIRE(face.Does() == F::Keep::blink);
    const int lid = s.At("Eyelid_Up_L");
    for (int i = 0; i < 200; ++i) face.Step(1.0f / 30.0f, false);   // (no menu: asleep, nothing moves on)
    CHECK(AngleDeg(Find(face.Step(0, false), lid)->q, AboutZ(3)) < 0.01f);
    CHECK(face.Now() == "wait frame 0, blink -1.0");
    for (int i = 0; i < 64; ++i) face.Step(1.0f / 30.0f, true);     // (60 frames, then 4 of her blink)
    CHECK(AngleDeg(Find(face.Step(0, true), lid)->q, AboutZ(40)) < 0.05f);
    CHECK(face.Now() == "wait frame 64, blink 4.0");
    for (int i = 0; i < 12; ++i) face.Step(1.0f / 30.0f, true);
    CHECK(AngleDeg(Find(face.Step(0, true), lid)->q, AboutZ(3)) < 0.01f);
    CHECK(AngleDeg(Find(face.Step(0, true), s.At("Lip_Up"))->q, AboutZ(7)) < 0.01f);
}

TEST_CASE("pause face: the adult's head is scaled without its turn, her eyeballs scaled over her own face") {
    const Skel s = SariaLike();
    F::Face face(s.bones, F::Keep::blink, Own(), 0.82f, 0.78f);
    const auto& w = face.Step(0.5f, true);
    REQUIRE(w.size() == 15);
    const F::BoneWrite* head = Find(w, s.At("Head"));
    REQUIRE(head != nullptr);
    CHECK_FALSE(head->local);   // (its scale only: Link's animation keeps turning it)
    CHECK(head->s == CoopFace::Vec3{0.82f, 0.82f, 0.82f});
    for (const char* n : {"Eyeball_L", "Eyeball_R"}) {
        const F::BoneWrite* eye = Find(w, s.At(n));
        REQUIRE(eye != nullptr);
        CHECK(eye->local);
        CHECK(eye->scale);
        CHECK(eye->s[0] == doctest::Approx(0.78f));
        CHECK(eye->s[2] == doctest::Approx(0.78f));
    }
    CHECK(Find(w, s.At("Lip_Up"))->s[0] == doctest::Approx(0.9f));   // (the others: her own scale)
    CHECK(face.Describe() == "her own face on 14 bones (blink): her resting face, her wait, her blink, adult head x0.82 eyes x0.78");
    // at her bind too (no file): the same two scales
    F::Face bind(s.bones, F::Keep::face, nullptr, 0.82f, 0.78f);
    CHECK(Find(bind.Step(0, false), s.At("Eyeball_L"))->s[1] == doctest::Approx(0.78f));
    CHECK_FALSE(Find(bind.Step(0, false), s.At("Head"))->local);
    // the child, or the adult's look off (1, 1): no head write at all, and her eyeballs' scale is not ours to write
    // (Link's animation's, or the close-up body's): only their turn and place
    F::Face child(s.bones, F::Keep::blink, Own());
    CHECK(Find(child.Step(0, false), s.At("Head")) == nullptr);
    CHECK_FALSE(Find(child.Step(0, false), s.At("Eyeball_L"))->scale);
    CHECK(Find(child.Step(0, false), s.At("Eyeball_L"))->local);
    CHECK(Find(child.Step(0, false), s.At("Lip_Up"))->scale);
}
