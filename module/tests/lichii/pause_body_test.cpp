// SPDX-License-Identifier: GPL-3.0-or-later
// The pause close-up's Saria: her body as her in-play puppet's (lichii/hook/coop_pause_body.h, CoopPose::PauseBodyOf).
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "coop_pause_body.h"
#include "coop_pose.h"
#include "coop_puppet.h"

namespace {

namespace B = CoopPauseBody;
using CoopPose::Quat;
using CoopPose::Vec3;

// ---------------------------------------------------------------------------------------------- the pure parts

TEST_CASE("pause body: the switches, adult by default, a kid's only when asked, off") {
    const B::Switches d = B::Switches::From(nullptr, nullptr);
    CHECK(d.on);
    CHECK_FALSE(d.kid);
    CHECK(d.draw == B::Draw::root);
    CHECK(d.Name() == "adult, drawn bigger at her Root");
    for (const char* off : {"0", "off", "link"}) CHECK_FALSE(B::Switches::From(off, nullptr).on);
    for (const char* on : {"1", "on", "adult", "nonsense"}) {
        CHECK(B::Switches::From(on, nullptr).on);
        CHECK_FALSE(B::Switches::From(on, nullptr).kid);
    }
    CHECK(B::Switches::From("all", nullptr).kid);
    CHECK(B::Switches::From(nullptr, "root").draw == B::Draw::root);
    CHECK(B::Switches::From(nullptr, "none").draw == B::Draw::none);
    CHECK(B::Switches::From(nullptr, "none").Name() == "adult, not drawn bigger");
    CHECK(B::Switches::From(nullptr, "off").on);   // (a body word in the draw variable is not taken)
    CHECK(B::Switches::From("none", nullptr).draw == B::Draw::root);
    CHECK(B::Switches::From("0", nullptr).Name() == "off");
}

TEST_CASE("pause body: the debug file's words, in any order, the last of a kind wins") {
    B::Switches s;
    s.TakeAll("off\n");
    CHECK_FALSE(s.on);
    s.TakeAll(" all, none \r\n");
    CHECK(s.on);
    CHECK(s.kid);
    CHECK(s.draw == B::Draw::none);
    s.TakeAll("adult none root what");
    CHECK_FALSE(s.kid);
    CHECK(s.draw == B::Draw::root);
    s.TakeAll("");
    CHECK(s == B::Switches{});
}

B::Parts P(float r0, float tx, float sx) {
    B::Parts p;
    p.rows = {r0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    p.t = {tx, 0, 0};
    p.s = {sx, sx, sx};
    return p;
}

TEST_CASE("pause body: the tracker takes every value for the animation's at first, then only what is not ours") {
    B::Tracker t;
    t.Reset(2);
    std::vector<B::Parts> now{P(1.0f, 0.3f, 1.0f), P(0.5f, 0.2f, 1.0f)};
    CHECK(t.See(now));
    CHECK(t.Source()[0].t[0] == 0.3f);
    // mapped: bone 0's offset shortened and its scale set, bone 1 as it is
    std::vector<B::Parts> out = now;
    out[0].t[0] = 0.24f;
    out[0].s = {0.82f, 0.82f, 0.82f};
    const auto changes = t.Wrote(now, out);
    REQUIRE(changes.size() == 1);
    CHECK(changes[0].bone == 0);
    CHECK(changes[0].parts == (B::part::kT | B::part::kS));
    // read back as written: nothing new, the source is still the animation's
    CHECK_FALSE(t.See(out));
    CHECK(t.Source()[0].t[0] == 0.3f);
    CHECK(t.Source()[0].s[0] == 1.0f);
}

TEST_CASE("pause body: a part the animation wrote again is new, the parts it left are still ours, never mapped twice") {
    B::Tracker t;
    t.Reset(1);
    std::vector<B::Parts> now{P(1.0f, 0.3f, 1.0f)};
    REQUIRE(t.See(now));
    std::vector<B::Parts> out = now;
    out[0].t[0] = 0.24f;
    out[0].rows[0] = 0.9f;
    t.Wrote(now, out);
    // the animation writes the rotation only: the offset on the skeleton is still ours (0.24)
    std::vector<B::Parts> next = out;
    next[0].rows[0] = 0.7f;
    CHECK(t.See(next));
    CHECK(t.Source()[0].rows[0] == 0.7f);
    CHECK(t.Source()[0].t[0] == 0.3f);   // (not 0.24: it would be divided again)
    // the animation writes the same offset it always does: new again, the same source
    std::vector<B::Parts> again = out;
    again[0].t[0] = 0.3f;
    CHECK(t.See(again));
    CHECK(t.Source()[0].t[0] == 0.3f);
}

TEST_CASE("pause body: our values are found again to take them off, the animation's are left") {
    B::Tracker t;
    t.Reset(2);
    std::vector<B::Parts> now{P(1.0f, 0.3f, 1.0f), P(1.0f, 0.5f, 1.0f)};
    REQUIRE(t.See(now));
    std::vector<B::Parts> out = now;
    out[0].t[0] = 0.24f;
    out[1].s = {1.175f, 1.175f, 1.175f};
    t.Wrote(now, out);
    CHECK(t.Ours(now).empty());   // (the animation wrote everything again: nothing of ours is on it)
    const auto ours = t.Ours(out);
    REQUIRE(ours.size() == 2);
    CHECK(ours[0].parts == B::part::kT);
    CHECK(ours[1].parts == B::part::kS);
    CHECK(t.Source()[ours[0].bone].t[0] == 0.3f);
    B::Tracker fresh;
    fresh.Reset(2);
    CHECK(fresh.Ours(out).empty());
}

TEST_CASE("pause body: another bone count starts the tracker over") {
    B::Tracker t;
    t.Reset(1);
    std::vector<B::Parts> one{P(1, 0.3f, 1)};
    t.See(one);
    t.Wrote(one, one);
    std::vector<B::Parts> two{P(1, 0.3f, 1), P(1, 0.4f, 1)};
    CHECK(t.See(two));
    CHECK(t.Size() == 2);
    CHECK(t.Wrote(one, two).empty());   // (sizes that do not match: nothing to write)
}

TEST_CASE("pause body: the bigger draw on her Root's world matrix, whatever its size was, its place kept") {
    const B::World root{0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 7.5f, 3.25f, 0.5f, 1};
    const B::World big = B::RootAtDraw(root, 1.175f);
    CHECK(big[2] == doctest::Approx(1.175f));
    CHECK(big[5] == doctest::Approx(1.175f));
    CHECK(big[8] == doctest::Approx(-1.175f));
    CHECK(big[12] == 7.5f);
    CHECK(big[13] == 3.25f);
    CHECK(big[15] == 1.0f);
    const B::World again = B::RootAtDraw(big, 1.175f);   // (never grows)
    for (int i = 0; i < 16; ++i) CHECK(again[i] == doctest::Approx(big[i]));
    const B::World off = B::RootAtDraw(big, 1.0f);   // (and comes off again)
    for (int i = 0; i < 16; ++i) CHECK(off[i] == doctest::Approx(root[i]));
    const B::World zero{};
    CHECK(B::RootAtDraw(zero, 1.175f) == zero);
    CHECK(B::HasDraw(big, 1.175f));
    CHECK_FALSE(B::HasDraw(root, 1.175f));
    CHECK(B::HasDraw(root, 1.0f));
    CHECK_FALSE(B::HasDraw(zero, 1.0f));
}

TEST_CASE("pause body: a bone the update built without the draw is scaled about the Root's place") {
    const B::World root{1.175f, 0, 0, 0, 0, 1.175f, 0, 0, 0, 0, 1.175f, 0, 7.5f, 3.25f, 0.5f, 1};
    const B::World hips{0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 7.5f, 3.25f + 0.72f, 0.5f, 1};   // (0.72 over the Root)
    const B::World fixed = B::BoneAtDraw(hips, root, 1.175f);
    CHECK(fixed[1] == doctest::Approx(1.175f));
    CHECK(fixed[4] == doctest::Approx(-1.175f));
    CHECK(fixed[12] == doctest::Approx(7.5f));
    CHECK(fixed[13] == doctest::Approx(3.25f + 0.72f * 1.175f));   // (her in-play hips: Link's 0.906 / 1.25 x 1.175)
    CHECK(fixed[14] == doctest::Approx(0.5f));
    CHECK(B::HasDraw(fixed, 1.175f));
}

// ------------------------------------------------------------- against the retarget her in-play puppet is written with

// Guest memory as a few flat regions.
class FakeGuest : public CoopPuppet::Guest {
public:
    void Map(std::uint64_t at, std::size_t size) { regions_[at].assign(size, 0); }
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        auto* p = Find(address, size);
        if (p == nullptr) return false;
        std::memcpy(out, p, size);
        return true;
    }
    bool Write(std::uint64_t address, const void* in, std::size_t size) override {
        auto* p = Find(address, size);
        if (p == nullptr) return false;
        std::memcpy(p, in, size);
        return true;
    }
    template <typename T>
    void Put(std::uint64_t at, T value) { REQUIRE(Write(at, &value, sizeof(T))); }
    template <typename T>
    T Get(std::uint64_t at) {
        T value{};
        REQUIRE(Read(at, &value, sizeof(T)));
        return value;
    }

private:
    std::uint8_t* Find(std::uint64_t address, std::size_t size) {
        auto it = regions_.upper_bound(address);
        if (it == regions_.begin()) return nullptr;
        --it;
        if (address + size > it->first + it->second.size()) return nullptr;
        return it->second.data() + (address - it->first);
    }
    std::map<std::uint64_t, std::vector<std::uint8_t>> regions_;
};

namespace paddr = CoopPose::addr;

struct Bone {
    std::string name;
    int parent = -1;
    Vec3 t{};
    Quat q{0, 0, 0, 1};   // the bind turn (maths form)
};
Quat QMul(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat Conj(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Quat Turn(int axis, float degrees) {
    Quat q{0, 0, 0, std::cos(degrees / 114.59156f)};
    q[static_cast<std::size_t>(axis)] = std::sin(degrees / 114.59156f);
    return q;
}

// Adult Link's shape, small: his bone lengths (saria-tools/skel.py), his clavicle and leg binds turned against hers.
std::vector<Bone> LinkAdult() {
    return {
        {"Root", -1, {}, {0, 0, 0, 1}},
        {"Skl_Root", 0, {0, 0.906f, 0}, {0, 0, 0, 1}},
        {"Waist", 1, {}, {0, 0, 0, 1}},
        {"Spine_1", 1, {}, Turn(2, 90)},
        {"Spine_2", 3, {0.183f, 0, 0}, {0, 0, 0, 1}},
        {"Neck", 4, {0.181f, 0, 0}, {0, 0, 0, 1}},
        {"Head", 5, {0.155f, 0, 0}, {0, 0, 0, 1}},
        {"Clavicle_L", 4, {0.19f, 0.02f, 0.04f}, Turn(2, 20)},
        {"Arm_1_L", 7, {0.142f, 0, 0}, Turn(1, 15)},
        {"Arm_2_L", 8, {0.236f, 0, 0}, {0, 0, 0, 1}},
        {"Wrist_L", 9, {0.245f, 0, 0}, {0, 0, 0, 1}},
        {"Leg_1_L", 2, {0.1f, -0.1f, 0}, Turn(0, 10)},
        {"Leg_2_L", 11, {0.371f, 0, 0}, {0, 0, 0, 1}},
        {"Ankle_L", 12, {0.328f, 0, 0}, Turn(2, 30)},
        {"Pod_A", 4, {0.05f, -0.1f, 0}, Turn(1, 30)},
        {"Hair_Root", 6, {0.1f, 0, 0}, {0, 0, 0, 1}},
        {"Eyeball_L", 6, {0.05f, 0.05f, 0.03f}, {0, 0, 0, 1}},
        {"Eyeball_R", 6, {0.05f, 0.05f, -0.03f}, {0, 0, 0, 1}},
        {"Sheath", 6, {0.3f, 0, 0}, {0, 0, 0, 1}},
    };
}
// Kid Link: the same bones at a kid's hip height.
std::vector<Bone> LinkChild() {
    auto b = LinkAdult();
    b[1].t = {0, 0.584f, 0};
    return b;
}
// Saria's shape: her own lengths, other bone numbers, her hair's root turned over, a skirt bone of her own, her back
// mount off her Waist.
std::vector<Bone> Saria() {
    return {
        {"Root", -1, {}, {0, 0, 0, 1}},
        {"Skl_Root", 0, {0, 0.599f, 0}, {0, 0, 0, 1}},
        {"Waist", 1, {}, {0, 0, 0, 1}},
        {"Spine_1", 1, {}, Turn(2, 90)},
        {"Spine_2", 3, {0.121f, 0, 0}, {0, 0, 0, 1}},
        {"Neck", 4, {0.118f, 0, 0}, {0, 0, 0, 1}},
        {"Head", 5, {0.107f, 0, 0}, {0, 0, 0, 1}},
        {"Hair_Root", 6, {0.14f, 0, 0}, Turn(1, 180)},
        {"Eyeball_L", 6, {0.04f, 0.05f, 0.03f}, {0, 0, 0, 1}},
        {"Eyeball_R", 6, {0.04f, 0.05f, -0.03f}, {0, 0, 0, 1}},
        {"Clavicle_L", 4, {0.114f, 0.01f, 0.03f}, Turn(2, 10)},
        {"Arm_1_L", 10, {0.074f, 0, 0}, Turn(1, 15)},
        {"Arm_2_L", 11, {0.168f, 0, 0}, {0, 0, 0, 1}},
        {"Wrist_L", 12, {0.139f, 0, 0}, {0, 0, 0, 1}},
        {"Leg_1_L", 2, {0.067f, -0.05f, 0}, Turn(0, 5)},
        {"Leg_2_L", 14, {0.242f, 0, 0}, {0, 0, 0, 1}},
        {"Ankle_L", 15, {0.245f, 0, 0}, Turn(2, 30)},
        {"Ph_Skirt", 2, {0.1f, 0, 0}, Turn(2, 40)},
        {"Pod_A", 2, {0, -0.05f, 0}, {0, 0, 0, 1}},
    };
}

struct Local {
    std::array<float, 12> rows{};
    Vec3 t{};
    Vec3 s{1, 1, 1};
};
std::array<float, 12> GameRows(const Quat& maths) {   // (the game keeps the maths' matrix transposed)
    const CoopPose::Rows r = CoopPose::QuatToRows(Conj(maths));
    return {r[0], r[1], r[2], 0, r[3], r[4], r[5], 0, r[6], r[7], r[8], 0};
}

struct Made {
    std::uint64_t actor = 0, local = 0, object = 0;
    std::uint64_t World(int bone) const { return actor + 0xb000 + 0x40ull * static_cast<std::uint64_t>(bone); }
    std::vector<Bone> bones;
    int At(std::string_view name) const {
        for (std::size_t i = 0; i < bones.size(); ++i)
            if (bones[i].name == name) return static_cast<int>(i);
        return -1;
    }
};
void PutLocal(FakeGuest& g, const Made& m, int bone, const Local& l) {
    const std::uint64_t at = m.local + static_cast<std::uint64_t>(bone) * paddr::kLocalStride;
    g.Put(at + 0x10, l.s);
    g.Put(at + 0x20, l.rows);
    g.Put(at + 0x50, l.t);
}
Local GetLocal(FakeGuest& g, const Made& m, int bone) {
    const std::uint64_t at = m.local + static_cast<std::uint64_t>(bone) * paddr::kLocalStride;
    return Local{g.Get<std::array<float, 12>>(at + 0x20), g.Get<Vec3>(at + 0x50), g.Get<Vec3>(at + 0x10)};
}

// An actor with a model, a skeleton with its FSKL (names, parents, binds) and its locals at the bind.
Made MakeActor(FakeGuest& g, std::uint64_t actor, std::string_view model, std::vector<Bone> bones) {
    const std::uint64_t parts = actor + 0x1000, first = actor + 0x2000, second = actor + 0x3000, holder = actor + 0x4000,
                        skel = actor + 0x5000, local = actor + 0x6000, res = actor + 0x7000, fskl = actor + 0x8000,
                        array = actor + 0x9000, names = actor + 0xa000, world = actor + 0xb000;
    for (std::uint64_t at : {actor, parts, first, second, holder, skel, res, fskl}) g.Map(at, 0x400);
    g.Map(local, 0x1000);
    g.Map(array, 0x1000);
    g.Map(names, 0x1000);
    g.Map(world, 0x1000);
    g.Put(skel + 0x20, world);
    for (std::size_t i = 0; i < bones.size(); ++i)   // (world matrices as an update leaves them with no draw: unit axes)
        g.Put(world + 0x40 * i, B::World{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5.0f, 2.0f + 0.1f * static_cast<float>(i), 1.0f, 1});
    REQUIRE(bones.size() * paddr::kLocalStride <= 0x1000);
    g.Put(actor + 0x2c, std::uint32_t{4});
    g.Put(actor + CoopPuppet::addr::kActorRotation, std::array<float, 9>{0, 0, 1, 0, 1, 0, -1, 0, 0});
    g.Put(actor + CoopPuppet::addr::kActorRotationRequest, std::array<float, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1});
    g.Put(actor + paddr::kSkeletonPath[0], parts);
    g.Put(parts + paddr::kSkeletonPath[1], first);
    g.Put(first + paddr::kSkeletonPath[2], second);
    g.Put(second + paddr::kSkeletonPath[3], holder);
    g.Put(holder + paddr::kSkeletonPath[4], skel);
    g.Put(holder + paddr::kModelResource, res);
    g.Put(res, std::array<char, 4>{'F', 'M', 'D', 'L'});
    g.Put(res + paddr::kModelName, res + 0x100);
    g.Put(res + 0x100, static_cast<std::uint16_t>(model.size()));
    REQUIRE(g.Write(res + 0x102, model.data(), model.size()));
    g.Put(skel, fskl);
    g.Put(skel + paddr::kBoneCount, static_cast<std::uint16_t>(bones.size()));
    g.Put(skel + paddr::kLocalArray, local);
    g.Put(fskl, std::array<char, 4>{'F', 'S', 'K', 'L'});
    g.Put(fskl + 0x10, array);
    Made m{actor, local, skel, std::move(bones)};
    for (std::size_t i = 0; i < m.bones.size(); ++i) {
        const Bone& b = m.bones[i];
        const std::uint64_t at = array + 88 * i, name = names + 0x40 * i;
        g.Put(at, name);
        g.Put(name, static_cast<std::uint16_t>(b.name.size()));
        REQUIRE(g.Write(name + 2, b.name.data(), b.name.size()));
        g.Put(at + 0x22, static_cast<std::int16_t>(b.parent));
        g.Put(at + 0x3c, b.q);
        g.Put(at + 0x4c, b.t);
        PutLocal(g, m, static_cast<int>(i), Local{GameRows(b.q), b.t, {1, 1, 1}});
    }
    return m;
}

// A pose of Link's: every bone turned off its bind (by `degrees`, more down the list), the hips moved.
std::vector<Local> LinkPose(const std::vector<Bone>& bones, float degrees) {
    std::vector<Local> out;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        const Quat q = QMul(bones[i].q, QMul(Turn(static_cast<int>(i % 3), degrees + static_cast<float>(i)), Turn(static_cast<int>((i + 1) % 3), 7)));
        Local l{GameRows(q), bones[i].t, {1, 1, 1}};
        if (bones[i].name == "Skl_Root") l.t = {0.01f, bones[i].t[1] + 0.04f, 0.02f};
        out.push_back(l);
    }
    return out;
}
// Link's pose on Link's own skeleton.
void SetPose(FakeGuest& g, const Made& link, const std::vector<Local>& pose) {
    for (std::size_t i = 0; i < pose.size(); ++i) PutLocal(g, link, static_cast<int>(i), pose[i]);
}
// What her pouch actor's animation does: Link's locals onto her bones of the same names, as they are. `parts`: which.
void Animate(FakeGuest& g, const Made& hers, const std::vector<Bone>& link, const std::vector<Local>& pose,
             std::uint8_t parts = B::part::kRows | B::part::kT | B::part::kS) {
    for (std::size_t i = 0; i < link.size(); ++i) {
        const int d = hers.At(link[i].name);
        if (d < 0) continue;
        Local l = GetLocal(g, hers, d);
        if (parts & B::part::kRows) l.rows = pose[i].rows;
        if (parts & B::part::kT) l.t = pose[i].t;
        if (parts & B::part::kS) l.s = pose[i].s;
        PutLocal(g, hers, d, l);
    }
}
bool Near(const Local& a, const Local& b, float eps = 2e-5f) {
    for (std::size_t i = 0; i < 12; ++i)
        if (std::fabs(a.rows[i] - b.rows[i]) > eps) return false;
    for (std::size_t i = 0; i < 3; ++i)
        if (std::fabs(a.t[i] - b.t[i]) > eps || std::fabs(a.s[i] - b.s[i]) > eps) return false;
    return true;
}
float Length(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// Her in-play puppet for this pose of Link's: the retarget itself (a local Player's pose onto its puppet, as local
// split's player 2), two frames so every bone has moved off the first read.
void InPlay(FakeGuest& g, const Made& link, const Made& puppet, std::uint8_t number, const std::vector<Local>& pose) {
    CoopPose::OnCalcFrame(g, 0, {{number, puppet.actor}}, 1000, {{number, link.actor}});
    SetPose(g, link, pose);
    CoopPose::OnCalcFrame(g, 0, {{number, puppet.actor}}, 1016, {{number, link.actor}});
}
// The game's skeleton update of hers as wrap 22 calls us: before it, then (after it) AfterSkeletonUpdate and again.
// `built`: called where the game builds her world matrices from her locals.
void Update(FakeGuest& g, const Made& m, const std::function<void()>& built = {}) {
    const auto read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };
    const auto write = [&g](std::uint64_t a, const void* in, std::size_t n) { return g.Write(a, in, n); };
    CoopPose::AfterSkeletonCopy(m.object, 1, static_cast<int>(m.bones.size()), read, write);
    if (built) built();
    CoopPose::AfterSkeletonUpdate(m.object, 1, static_cast<int>(m.bones.size()), read);
    CoopPose::AfterSkeletonCopy(m.object, 1, static_cast<int>(m.bones.size()), read, write);
}

TEST_CASE("pause body: an adult's close-up has her in-play puppet's skeleton, bone for bone") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x1100000000, "Player_Adult", LinkAdult());
    const Made puppet = MakeActor(g, 0x1200000000, "Npc_Kokiri_WC_Saria", Saria());
    const Made pouch_link = MakeActor(g, 0x1300000000, "Player_Adult", LinkAdult());
    const Made pouch = MakeActor(g, 0x1400000000, "Npc_Kokiri_WC_Saria", Saria());
    const std::vector<Local> pose = LinkPose(link.bones, 12);
    InPlay(g, link, puppet, 21, pose);
    REQUIRE(CoopPose::DrawScaleFor(puppet.actor) == doctest::Approx(1.175f));   // (the look in play: 1.25 x 0.94)

    Animate(g, pouch, link.bones, pose);
    B::Switches sw;
    sw.draw = B::Draw::none;
    const CoopPose::PauseBody b = CoopPose::PauseBodyOf(g, pouch.actor, pouch_link.actor, sw);
    CHECK(b.made);
    CHECK(b.adult);
    CHECK(b.local == pouch.local);
    CHECK(b.mapped == 16);   // (every bone of hers but her skirt's, her hair's root and her back mount)
    CHECK(b.corrected >= 4);   // (clavicle and leg, and the bones under them)
    CHECK(b.draw == doctest::Approx(1.175f));
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
        CAPTURE(pouch.bones[i].name);
        CHECK(Near(GetLocal(g, pouch, static_cast<int>(i)), GetLocal(g, puppet, static_cast<int>(i))));
    }
    // and what that is: Link's bone lengths over 1.25, the head 0.82, the eyes 0.78, her hair's root her own
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f / 1.25f));
    CHECK(Length(GetLocal(g, pouch, pouch.At("Arm_2_L")).t) == doctest::Approx(0.236f / 1.25f));
    CHECK(GetLocal(g, pouch, pouch.At("Skl_Root")).t[1] == doctest::Approx(0.946f / 1.25f));
    CHECK(GetLocal(g, pouch, pouch.At("Head")).s[0] == doctest::Approx(0.82f));
    CHECK(GetLocal(g, pouch, pouch.At("Eyeball_L")).s[1] == doctest::Approx(0.78f));
    CHECK(GetLocal(g, pouch, pouch.At("Hair_Root")).t[0] == doctest::Approx(0.14f));
    CHECK(GetLocal(g, pouch, pouch.At("Ph_Skirt")).t[0] == doctest::Approx(0.1f));   // (her own bone: never written)
    // not Link's lanky lengths on her (what the animation alone leaves, round PD6)
    CHECK(Length(pose[static_cast<std::size_t>(link.At("Leg_2_L"))].t) == doctest::Approx(0.371f));
    CoopPose::ForgetPauseBodyOf(pouch.local);
    CHECK(CoopPose::DrawScaleFor(pouch.actor) == 1.0f);
}

TEST_CASE("pause body: the bigger draw goes on her Root's world matrix in the update (the default), her bones as in play") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x2100000000, "Player_Adult", LinkAdult());
    const Made puppet = MakeActor(g, 0x2200000000, "Npc_Kokiri_WC_Saria", Saria());
    const Made pouch = MakeActor(g, 0x2400000000, "Npc_Kokiri_WC_Saria", Saria());
    const std::vector<Local> pose = LinkPose(link.bones, 9);
    InPlay(g, link, puppet, 22, pose);
    Animate(g, pouch, link.bones, pose);
    const CoopPose::PauseBody b = CoopPose::PauseBodyOf(g, pouch.actor, link.actor, B::Switches{});
    REQUIRE(b.local == pouch.local);
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) {   // (every bone, the hips too: no scale on a bone)
        CAPTURE(pouch.bones[i].name);
        CHECK(Near(GetLocal(g, pouch, static_cast<int>(i)), GetLocal(g, puppet, static_cast<int>(i))));
    }
    // her actor's own matrix is the pouch manager's: not touched
    CHECK(g.Get<std::array<float, 9>>(pouch.actor + CoopPuppet::addr::kActorRotation)[2] == 1.0f);
    // the puppet step does not touch the world matrices (the update's)
    CHECK(g.Get<B::World>(pouch.World(0))[0] == 1.0f);
    // the update: her Root's gets the draw, its place kept; the range's bones built without it are scaled about it
    Update(g, pouch);
    const B::World root = g.Get<B::World>(pouch.World(0));
    CHECK(root[0] == doctest::Approx(1.175f));
    CHECK(root[5] == doctest::Approx(1.175f));
    CHECK(root[13] == doctest::Approx(2.0f));
    const B::World hips = g.Get<B::World>(pouch.World(1));
    CHECK(hips[0] == doctest::Approx(1.175f));
    CHECK(hips[13] == doctest::Approx(2.0f + 0.1f * 1.175f));
    const B::World last = g.Get<B::World>(pouch.World(18));
    CHECK(last[10] == doctest::Approx(1.175f));
    CHECK(last[13] == doctest::Approx(2.0f + 1.8f * 1.175f));
    // again with nothing rebuilt: nothing grows
    Update(g, pouch);
    CHECK(g.Get<B::World>(pouch.World(1))[13] == doctest::Approx(2.0f + 0.1f * 1.175f));
    CHECK(g.Get<B::World>(pouch.World(0))[0] == doctest::Approx(1.175f));
    // the game writes her Root's again (a new frame) and the update builds the bones from the scaled Root: only the
    // Root is touched
    g.Put(pouch.World(0), B::World{0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 5.0f, 2.0f, 1.0f, 1});
    const B::World built{0, 0, 1.175f, 0, 0, 1.175f, 0, 0, -1.175f, 0, 0, 0, 5.5f, 3.0f, 1.0f, 1};
    g.Put(pouch.World(7), built);
    Update(g, pouch);
    CHECK(g.Get<B::World>(pouch.World(0))[2] == doctest::Approx(1.175f));
    CHECK(g.Get<B::World>(pouch.World(7)) == built);
    CHECK(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, B::Switches{}).root_sized == 2);
    // not drawn bigger: the Root's comes back to its own size, the update leaves it
    B::Switches none;
    none.draw = B::Draw::none;
    REQUIRE(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, none).local == pouch.local);
    CHECK(g.Get<B::World>(pouch.World(0))[2] == doctest::Approx(1.0f));
    Update(g, pouch);
    CHECK(g.Get<B::World>(pouch.World(0))[2] == doctest::Approx(1.0f));
    CoopPose::ForgetPauseBodyOf(pouch.local);
}

TEST_CASE("pause body: each frame's animation is mapped once, in the game's update too, and never what we wrote") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x3100000000, "Player_Adult", LinkAdult());
    const Made puppet = MakeActor(g, 0x3200000000, "Npc_Kokiri_WC_Saria", Saria());
    const Made pouch = MakeActor(g, 0x3400000000, "Npc_Kokiri_WC_Saria", Saria());
    B::Switches sw;
    sw.draw = B::Draw::none;
    const std::vector<Local> first = LinkPose(link.bones, 5);
    Animate(g, pouch, link.bones, first);
    REQUIRE(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw).local == pouch.local);
    const Local leg = GetLocal(g, pouch, pouch.At("Leg_2_L"));
    // nothing new on her: the step and the update leave every bone as it is, bit for bit
    CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
    Update(g, pouch);
    Update(g, pouch);
    const Local leg2 = GetLocal(g, pouch, pouch.At("Leg_2_L"));
    CHECK(std::memcmp(&leg, &leg2, sizeof leg) == 0);
    CHECK(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw).times == 1);

    // the next frame's animation writes the turns only (the offsets on her are still ours): mapped in the update,
    // and equal to her in-play puppet for that pose: no offset divided twice
    const std::vector<Local> second = LinkPose(link.bones, 31);
    Animate(g, pouch, link.bones, second, B::part::kRows);
    Update(g, pouch);
    InPlay(g, link, puppet, 23, second);
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
        CAPTURE(pouch.bones[i].name);
        CHECK(Near(GetLocal(g, pouch, static_cast<int>(i)), GetLocal(g, puppet, static_cast<int>(i))));
    }
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f / 1.25f));
    // a whole frame written again, twenty times: still her in-play puppet's
    for (int frame = 0; frame < 20; ++frame) {
        Animate(g, pouch, link.bones, second);
        if (frame % 2 == 0) CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
        Update(g, pouch);
    }
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
        CAPTURE(pouch.bones[i].name);
        CHECK(Near(GetLocal(g, pouch, static_cast<int>(i)), GetLocal(g, puppet, static_cast<int>(i))));
    }
    const CoopPose::PauseBody b = CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
    CHECK(b.times == 22);
    CHECK(b.in_update == 11);   // (the frames the step did not see first)
    CoopPose::ForgetPauseBodyOf(pouch.local);
    // forgotten: the update leaves her to the animation
    Animate(g, pouch, link.bones, second);
    Update(g, pouch);
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f));
}

TEST_CASE("pause body: turned off, our values come off and the animation's are back, bit for bit") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x4100000000, "Player_Adult", LinkAdult());
    const Made pouch = MakeActor(g, 0x4400000000, "Npc_Kokiri_WC_Saria", Saria());
    const std::vector<Local> pose = LinkPose(link.bones, 14);
    Animate(g, pouch, link.bones, pose);
    std::vector<Local> before;
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) before.push_back(GetLocal(g, pouch, static_cast<int>(i)));
    REQUIRE(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, B::Switches{}).local == pouch.local);
    Update(g, pouch);
    CHECK(GetLocal(g, pouch, pouch.At("Skl_Root")).t[1] == doctest::Approx(0.946f / 1.25f));
    CHECK(g.Get<B::World>(pouch.World(0))[0] == doctest::Approx(1.175f));
    B::Switches off;
    off.on = false;
    CHECK(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, off).local == 0);
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
        CAPTURE(pouch.bones[i].name);
        const Local now = GetLocal(g, pouch, static_cast<int>(i));
        CHECK(std::memcmp(&now, &before[i], sizeof now) == 0);
    }
    CHECK(CoopPose::DrawScaleFor(pouch.actor) == 1.0f);
    CHECK(g.Get<B::World>(pouch.World(0))[0] == doctest::Approx(1.0f));
    g.Put(pouch.World(3), B::World{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5.0f, 2.5f, 1.0f, 1});
    Update(g, pouch);
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f));
    CHECK(g.Get<B::World>(pouch.World(0))[0] == doctest::Approx(1.0f));
    CHECK(g.Get<B::World>(pouch.World(3))[13] == 2.5f);
}

TEST_CASE("pause body: a kid's close-up is left to Link's animation unless asked, then it is her in-play kid") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x5100000000, "Player_Child", LinkChild());
    const Made puppet = MakeActor(g, 0x5200000000, "Npc_Kokiri_WC_Saria", Saria());
    const Made pouch = MakeActor(g, 0x5400000000, "Npc_Kokiri_WC_Saria", Saria());
    const std::vector<Local> pose = LinkPose(link.bones, 12);
    Animate(g, pouch, link.bones, pose);
    std::vector<Local> before;
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) before.push_back(GetLocal(g, pouch, static_cast<int>(i)));
    const CoopPose::PauseBody b = CoopPose::PauseBodyOf(g, pouch.actor, link.actor, B::Switches{});
    CHECK(b.local == 0);
    CHECK_FALSE(b.adult);
    Update(g, pouch);
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
        const Local now = GetLocal(g, pouch, static_cast<int>(i));
        CHECK(std::memcmp(&now, &before[i], sizeof now) == 0);
    }
    B::Switches all;
    all.kid = true;
    InPlay(g, link, puppet, 24, pose);
    REQUIRE(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, all).local == pouch.local);
    CHECK(CoopPose::DrawScaleFor(pouch.actor) == 1.0f);
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
        CAPTURE(pouch.bones[i].name);
        CHECK(Near(GetLocal(g, pouch, static_cast<int>(i)), GetLocal(g, puppet, static_cast<int>(i))));
    }
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.242f));   // (her own leg)
    CHECK(GetLocal(g, pouch, pouch.At("Head")).s[0] == doctest::Approx(1.0f));
    CoopPose::ForgetPauseBodyOf(pouch.local);
}

TEST_CASE("pause body: no skeleton, no source or another actor, nothing is done and nothing is left behind") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x6100000000, "Player_Adult", LinkAdult());
    const Made pouch = MakeActor(g, 0x6400000000, "Npc_Kokiri_WC_Saria", Saria());
    const Made other = MakeActor(g, 0x6500000000, "Npc_Kokiri_WC_Saria", Saria());
    g.Map(0x6600000000, 0x400);
    CHECK(CoopPose::PauseBodyOf(g, 0, link.actor, B::Switches{}).local == 0);
    CHECK(CoopPose::PauseBodyOf(g, pouch.actor, 0, B::Switches{}).local == 0);
    CHECK(CoopPose::PauseBodyOf(g, 0x6600000000, link.actor, B::Switches{}).local == 0);
    const std::vector<Local> pose = LinkPose(link.bones, 12);
    Animate(g, pouch, link.bones, pose);
    Animate(g, other, link.bones, pose);
    REQUIRE(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, B::Switches{}).local == pouch.local);
    // she is made again (another actor): the new one is mapped, the old one's update is left alone
    const CoopPose::PauseBody b = CoopPose::PauseBodyOf(g, other.actor, link.actor, B::Switches{});
    CHECK(b.made);
    CHECK(b.local == other.local);
    CHECK(CoopPose::DrawScaleFor(pouch.actor) == 1.0f);
    Animate(g, pouch, link.bones, pose);
    Update(g, pouch);
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f));
    CoopPose::ForgetPauseBodyOf(pouch.local);   // (not the one mapped now: kept)
    CHECK(CoopPose::DrawScaleFor(other.actor) == doctest::Approx(1.175f));
    CoopPose::ForgetPauseBodyOf(other.local);
    CHECK(CoopPose::DrawScaleFor(other.actor) == 1.0f);
}

// ---------------------------------------------------------------------------------------------- steady (round M16b)

TEST_CASE("pause body: steady, the launch's switch and the debug file's words") {
    B::Switches none;
    CHECK_FALSE(none.restore);   // (a Switches{}: the body as first delivered)
    CHECK_FALSE(none.noscale);
    CHECK_FALSE(none.noface);
    for (const char* on : {static_cast<const char*>(nullptr), "", "1", "on", "steady", "nonsense"}) {
        B::Switches s;
        s.TakeSteady(on);
        CHECK(s.restore);
        CHECK_FALSE(s.noscale);
    }
    for (const char* off : {"0", "off", "jumpy"}) {
        B::Switches s;
        s.restore = s.noscale = true;
        s.TakeSteady(off);
        CHECK(s == B::Switches{});
    }
    B::Switches s;
    s.TakeSteady("all");
    CHECK(s.restore);
    CHECK(s.noscale);
    s.TakeSteady("noscale");
    CHECK_FALSE(s.restore);
    CHECK(s.noscale);
    s.TakeSteady(nullptr);
    CHECK(s.Name() == "adult, drawn bigger at her Root, steady");
    s.TakeAll("jumpy");
    CHECK(s == B::Switches{});
    s.TakeAll("steady noscale noface");
    CHECK(s.restore);
    CHECK(s.noscale);
    CHECK(s.noface);
    CHECK(s.Name() == "adult, drawn bigger at her Root, steady, no head or eye scale, her face off");
    s.TakeAll("norestore, scale, face");
    CHECK(s == B::Switches{});
    s.TakeAll("restore off");
    CHECK(s.restore);
    CHECK_FALSE(s.on);
    CHECK(s.Name() == "off");
}

// What the game's animation does when its Wait loops or changes (the cause taken for round M16b's jump): each bone a
// blend out of the pose it finds on her bones into its own next one, `w` of the new.
void BlendFromHeld(FakeGuest& g, const Made& hers, const std::vector<Bone>& link, const std::vector<Local>& pose, float w) {
    for (std::size_t i = 0; i < link.size(); ++i) {
        const int d = hers.At(link[i].name);
        if (d < 0) continue;
        Local l = GetLocal(g, hers, d);
        for (std::size_t k = 0; k < 3; ++k) l.t[k] += (pose[i].t[k] - l.t[k]) * w;
        for (std::size_t k = 0; k < 3; ++k) l.s[k] += (pose[i].s[k] - l.s[k]) * w;
        PutLocal(g, hers, d, l);
    }
}

TEST_CASE("pause body: a pose the game blends out of ours is mapped twice (the jump), steady it never finds ours") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x7100000000, "Player_Adult", LinkAdult());
    const Made puppet = MakeActor(g, 0x7200000000, "Npc_Kokiri_WC_Saria", Saria());
    const Made pouch = MakeActor(g, 0x7400000000, "Npc_Kokiri_WC_Saria", Saria());
    const std::vector<Local> pose = LinkPose(link.bones, 12);
    InPlay(g, link, puppet, 24, pose);
    const int leg = pouch.At("Leg_2_L"), hips = pouch.At("Skl_Root"), head = pouch.At("Head");
    const float right = 0.371f / 1.25f;
    for (const bool steady : {false, true}) {
        CAPTURE(steady);
        B::Switches sw;
        sw.draw = B::Draw::none;
        sw.restore = steady;
        Animate(g, pouch, link.bones, pose);
        float drawn = 0, drawn_hips = 0, drawn_head = 0;   // (what the game's update builds her world matrices from)
        const auto built = [&] {
            drawn = Length(GetLocal(g, pouch, leg).t);
            drawn_hips = GetLocal(g, pouch, hips).t[1];
            drawn_head = GetLocal(g, pouch, head).s[0];
        };
        REQUIRE(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw).local == pouch.local);
        for (int frame = 0; frame < 3; ++frame) {   // (plain frames: the animation writes its own values)
            Animate(g, pouch, link.bones, pose);
            CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
            Update(g, pouch, built);
            CHECK(drawn == doctest::Approx(right));
        }
        // the frame its Wait loops: a blend out of what is on her bones, a tenth of the new pose
        BlendFromHeld(g, pouch, link.bones, pose, 0.1f);
        CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
        Update(g, pouch, built);
        if (!steady) {
            // ours were on her bones: the blend is neither the animation's nor ours, and is mapped again: her shin
            // 0.82 of its length, her hips down, her head's scale off 0.82 for the game to read
            CHECK(drawn < right * 0.85f);
            CHECK(drawn > right * 0.79f);
            CHECK(drawn_hips < 0.946f / 1.25f * 0.85f);
        } else {
            // the animation's own were on her bones: the blend is the animation's pose, mapped once
            CHECK(drawn == doctest::Approx(right));
            CHECK(drawn_hips == doctest::Approx(0.946f / 1.25f));
            CHECK(drawn_head == doctest::Approx(0.82f));
        }
        Animate(g, pouch, link.bones, pose);
        Update(g, pouch, built);
        CHECK(drawn == doctest::Approx(right));
        CoopPose::ForgetPauseBodyOf(pouch.local);
    }
}

TEST_CASE("pause body: steady, ours are on her bones only inside the update, the animation's bit for bit outside") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x8100000000, "Player_Adult", LinkAdult());
    const Made puppet = MakeActor(g, 0x8200000000, "Npc_Kokiri_WC_Saria", Saria());
    const Made pouch = MakeActor(g, 0x8400000000, "Npc_Kokiri_WC_Saria", Saria());
    const std::vector<Local> pose = LinkPose(link.bones, 17);
    InPlay(g, link, puppet, 25, pose);
    B::Switches sw;
    sw.restore = true;
    Animate(g, pouch, link.bones, pose);
    std::vector<Local> raw;
    for (std::size_t i = 0; i < pouch.bones.size(); ++i) raw.push_back(GetLocal(g, pouch, static_cast<int>(i)));
    const auto is_raw = [&] {
        for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
            const Local l = GetLocal(g, pouch, static_cast<int>(i));
            if (pouch.bones[i].name == "Hair_Root") continue;   // (hers: no part of Link's animation)
            if (std::memcmp(&l, &raw[i], sizeof l) != 0) return false;
        }
        return true;
    };
    // the puppet step writes nothing
    const CoopPose::PauseBody b = CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
    REQUIRE(b.local == pouch.local);
    CHECK(b.times == 0);
    CHECK(is_raw());
    int builds = 0;
    for (int frame = 0; frame < 5; ++frame) {
        if (frame == 2 || frame == 3) Animate(g, pouch, link.bones, pose);   // (or left as it is: no new frame of its)
        CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
        CHECK(is_raw());
        Update(g, pouch, [&] {
            ++builds;   // inside: her in-play puppet, bone for bone, and the draw on her Root
            for (std::size_t i = 0; i < pouch.bones.size(); ++i) {
                CAPTURE(pouch.bones[i].name);
                CHECK(Near(GetLocal(g, pouch, static_cast<int>(i)), GetLocal(g, puppet, static_cast<int>(i))));
            }
            CHECK(g.Get<B::World>(pouch.World(0))[0] == doctest::Approx(1.175f));
        });
        CHECK(is_raw());
    }
    CHECK(builds == 5);
    const CoopPose::PauseBody after = CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
    CHECK(after.times == 5);
    CHECK(after.in_update == 5);
    CHECK(after.restored == 5);
    // turned off at run time (the debug file's jumpy): ours stay on her bones again, as first delivered
    B::Switches jumpy;
    CoopPose::PauseBodyOf(g, pouch.actor, link.actor, jumpy);
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f / 1.25f));
    Update(g, pouch);
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f / 1.25f));
    // and on again: they come off with the next update
    CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
    Update(g, pouch);
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f));
    CoopPose::ForgetPauseBodyOf(pouch.local);
}

TEST_CASE("pause body: noscale leaves her Head's and eyeballs' scales to the animation, the rest as in play") {
    FakeGuest g;
    const Made link = MakeActor(g, 0x9100000000, "Player_Adult", LinkAdult());
    const Made pouch = MakeActor(g, 0x9400000000, "Npc_Kokiri_WC_Saria", Saria());
    const std::vector<Local> pose = LinkPose(link.bones, 12);
    Animate(g, pouch, link.bones, pose);
    B::Switches sw;
    sw.noscale = true;
    REQUIRE(CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw).local == pouch.local);
    CHECK(GetLocal(g, pouch, pouch.At("Head")).s[0] == 1.0f);
    CHECK(GetLocal(g, pouch, pouch.At("Eyeball_L")).s[1] == 1.0f);
    CHECK(Length(GetLocal(g, pouch, pouch.At("Leg_2_L")).t) == doctest::Approx(0.371f / 1.25f));
    sw.noscale = false;
    CoopPose::PauseBodyOf(g, pouch.actor, link.actor, sw);
    CHECK(GetLocal(g, pouch, pouch.At("Head")).s[0] == doctest::Approx(0.82f));
    CoopPose::ForgetPauseBodyOf(pouch.local);
}

}  // namespace
