// SPDX-License-Identifier: GPL-3.0-or-later
// Saria's stand-in for Link's bone Head_2 (the masks' bone: lichii/hook/coop_saria_outfit.h, a renamed spare leaf of
// hers, far from her head) must not change her face: the face map's frame is the Head_2 the face hangs under, else
// the Head (lichii/hook/coop_face.cpp). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

#include "coop_face.h"

namespace {

using CoopFace::Bone;
using CoopFace::Quat;
using CoopFace::Vec3;

Quat About(Vec3 axis, float deg) {
    const float n = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    const float h = std::sin(deg * 3.14159265f / 360.0f) / n;
    return {axis[0] * h, axis[1] * h, axis[2] * h, std::cos(deg * 3.14159265f / 360.0f)};
}

int Add(std::vector<Bone>& s, std::string name, int parent, Vec3 t = {}, Quat q = {0, 0, 0, 1}) {
    s.push_back(Bone{std::move(name), parent, t, q});
    return static_cast<int>(s.size()) - 1;
}

// A face: the two eyeballs and a brow under Face_Root.
void AddFace(std::vector<Bone>& s, int under) {
    const int face = Add(s, "Face_Root", under);
    Add(s, "Eyeball_L", Add(s, "Eyeball_Root_L", face, {0.06f, 0.05f, 0.04f}));
    Add(s, "Eyeball_R", Add(s, "Eyeball_Root_R", face, {0.06f, 0.05f, -0.04f}));
    Add(s, "Eyebrow_In_L", face, {0.08f, 0.1f, 0.02f});
}

// Link: Head_2 between his Head and his face, turned from the Head.
std::vector<Bone> Link() {
    std::vector<Bone> s;
    const int root = Add(s, "Root", -1);
    const int head = Add(s, "Head", root, {0, 0.9f, 0}, About({0, 0, 1}, 90));
    AddFace(s, Add(s, "Head_2", head, {}, About({1, 0, 0}, 30)));
    return s;
}

// Saria: her face under her Head. `stand_in`: the newer pack's Head_2, the end of a lace under her foot, turned
// every which way from her head.
std::vector<Bone> Saria(bool stand_in) {
    std::vector<Bone> s;
    const int root = Add(s, "Root", -1);
    const int head = Add(s, "Head", root, {0, 0.94f, 0}, About({0, 0, 1}, 90));
    AddFace(s, head);
    const int foot = Add(s, "Ankle_L", root, {0.1f, 0.05f, 0}, About({1, 0, 0}, 70));
    const int lace = Add(s, "Ph_Boots_Rope_0_L", foot, {0.02f, 0, 0}, About({0, 1, 0}, 55));
    Add(s, stand_in ? "Head_2" : "Ph_Boots_Rope_1_L", lace, {0.078f, 0, 0}, About({0, 0, 1}, -40));
    return s;
}

void Same(const Vec3& a, const Vec3& b) {
    for (int i = 0; i < 3; ++i) CHECK(a[i] == doctest::Approx(b[i]).epsilon(1e-5));
}

}  // namespace

TEST_CASE("saria mask bone: her face's frame is her Head with or without the stand-in") {
    const CoopFace::Map before(Link(), Saria(false));
    const CoopFace::Map after(Link(), Saria(true));
    REQUIRE_FALSE(before.Empty());
    CHECK(after.Mapped() == before.Mapped());
    Same(after.PuppetUp(), before.PuppetUp());
    Same(after.SourceUp(), before.SourceUp());
    CHECK(after.SizeRatio() == doctest::Approx(before.SizeRatio()));
    // Her Head is turned 90 degrees about z: the model's up (+y) is her head's +x.
    Same(before.PuppetUp(), Vec3{1, 0, 0});
    CHECK(after.Missing() == before.Missing());
}

TEST_CASE("saria mask bone: Link's frame is still his Head_2, the one his face hangs under") {
    // His Head is turned 90 degrees about z (up = its +x), his Head_2 a further 45 about y: in Head_2's frame the
    // model's up is half along x and half along z. With the Head as the frame it would be +x alone.
    std::vector<Bone> link = Link();
    for (Bone& b : link)
        if (b.name == "Head_2") b.q = About({0, 1, 0}, 45);
    const CoopFace::Map map(link, Saria(true));
    const Vec3 up = map.SourceUp();
    CHECK(up[0] == doctest::Approx(0.70711f).epsilon(1e-3));
    CHECK(up[1] == doctest::Approx(0.0f).scale(1.0).epsilon(1e-4));
    CHECK(std::fabs(up[2]) == doctest::Approx(0.70711f).epsilon(1e-3));
    const CoopFace::Map as_puppet(Saria(false), link);         // (and as a puppet's skeleton: the same rule)
    Same(as_puppet.PuppetUp(), up);
    Same(as_puppet.SourceUp(), Vec3{1, 0, 0});
}
