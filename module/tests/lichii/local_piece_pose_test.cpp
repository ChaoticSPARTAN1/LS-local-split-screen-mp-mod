// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: Saria's bow posed as her Player's inside the game's skeleton update (lichii/hook/coop_local_piece_pose.h,
// coop_local_piece_pose_game.h). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "coop_local_piece_pose.h"
#include "coop_local_piece_pose_game.h"

namespace {

namespace PP = CoopLocalPiecePose;
using PP::M4;
using PP::V3;

// ------------------------------------------------------------------------------------------------- the pure parts

TEST_CASE("piece pose: the switches, the bow by default, off, range and all, the world fallback and the probe") {
    const PP::Switches d = PP::Switches::From(nullptr, nullptr, nullptr);
    CHECK(d.scope == PP::Scope::range);
    CHECK(d.On());
    CHECK_FALSE(d.world);   // (the world fallback trusts unmeasured matrices: off unless asked for, as the after shape)
    CHECK(d.write);         // (the update's write: only a test round's file turns it off)
    CHECK_FALSE(d.probe);
    CHECK(PP::Switches::From("0", nullptr, nullptr).scope == PP::Scope::off);
    CHECK_FALSE(PP::Switches::From("off", nullptr, nullptr).On());
    CHECK(PP::Switches::From("range", nullptr, nullptr).scope == PP::Scope::range);
    CHECK(PP::Switches::From("all", nullptr, nullptr).scope == PP::Scope::all);
    CHECK(PP::Switches::From("bow", nullptr, nullptr).scope == PP::Scope::bow);
    CHECK(PP::Switches::From("nonsense", nullptr, nullptr).scope == PP::Scope::range);
    CHECK_FALSE(PP::Switches::From(nullptr, "0", nullptr).world);
    CHECK(PP::Switches::From(nullptr, "1", nullptr).world);
    CHECK_FALSE(PP::Switches::From(nullptr, "on", nullptr).world);   // (only `1` turns an extra on)
    CHECK_FALSE(PP::Switches::From(nullptr, "", nullptr).world);
    CHECK(PP::Switches::From(nullptr, nullptr, "1").probe);
    CHECK_FALSE(PP::Switches::From(nullptr, nullptr, "0").probe);
    CHECK_FALSE(d.after);   // (the after-call shape: a second candidate, off unless asked for)
    CHECK(PP::Switches::From(nullptr, nullptr, nullptr, "1").after);
    CHECK_FALSE(PP::Switches::From(nullptr, nullptr, nullptr, "0").after);
    CHECK(PP::Switches::From("0", nullptr, nullptr, "1").scope == PP::Scope::off);   // (off is off, whatever else is set)
    CHECK(std::string(PP::Name(PP::Scope::range)) == "range");
}

TEST_CASE("piece pose: which pieces are paired at each scope, never the hookshot or longshot") {
    using PP::InScope;
    using PP::Scope;
    CHECK(InScope(Scope::bow, "Weapon_Range_Bow"));
    CHECK_FALSE(InScope(Scope::bow, "Weapon_Range_SlingShot"));
    CHECK_FALSE(InScope(Scope::bow, "Weapon_Bottle"));
    CHECK(InScope(Scope::range, "Weapon_Range_Bow"));
    CHECK(InScope(Scope::range, "Weapon_Range_SlingShot"));
    CHECK_FALSE(InScope(Scope::range, "Weapon_Hammer"));
    CHECK(InScope(Scope::all, "Weapon_Hammer"));
    CHECK(InScope(Scope::all, "Weapon_Bottle"));
    for (Scope s : {Scope::bow, Scope::range, Scope::all}) {
        CHECK_FALSE(InScope(s, "Weapon_Range_Hookshot"));
        CHECK_FALSE(InScope(s, "Weapon_Range_Longshot"));
        CHECK_FALSE(InScope(s, ""));
    }
    CHECK_FALSE(InScope(Scope::off, "Weapon_Range_Bow"));
}

M4 At(float x, float y, float z, float size = 1.0f) { return {size, 0, 0, 0, 0, size, 0, 0, 0, 0, size, 0, x, y, z, 1}; }

TEST_CASE("piece pose: the bow's bind string is straight (pull 0), a drawn one is pulled by its draw") {
    // (romfs Weapon_Range_Bow's bind, bone places: String_1 at the tips, String_2 at their midpoint)
    const M4 tip_l = At(0.13f, 0, -0.547f), tip_r = At(0.13f, 0, 0.547f);
    CHECK(PP::Pull(tip_l, tip_r, At(0.131f, 0, 0), At(0.131f, 0, 0)) == doctest::Approx(0.001f).epsilon(0.01));
    CHECK(PP::Pull(tip_l, tip_r, At(-0.42f, 0, 0), At(-0.42f, 0, 0)) == doctest::Approx(0.55f));
    // the worse of the two halves
    CHECK(PP::Pull(tip_l, tip_r, At(0.13f, 0, 0), At(0.13f, 0.3f, 0)) == doctest::Approx(0.3f));
    // a world array: by the bones' numbers, none without all four
    std::vector<M4> w(10, At(0, 0, 0));
    w[4] = tip_l, w[8] = tip_r, w[5] = At(-0.2f, 0, 0), w[9] = At(-0.2f, 0, 0);
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == doctest::Approx(0.33f));
    CHECK(PP::PullOf(w, {4, 8, 5, -1}) == -1.0f);
    CHECK(PP::PullOf(w, {4, 8, 5, 12}) == -1.0f);
    w[5][12] = NAN;
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == -1.0f);
    w[5][12] = -0.2f, w[9][13] = NAN;   // (either half)
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == -1.0f);
}

TEST_CASE("piece pose: her Player's bow's shape on her copy's root keeps her place, turn and size") {
    // her Player's bow: its root at (1, 2, 3), a string middle drawn 0.5 behind its grip
    const std::vector<M4> source{At(1, 2, 3), At(1.087f, 2, 3), At(1.13f, 2, 2.453f), At(0.6f, 2, 3)};
    // her copy: elsewhere, turned 90 degrees about y, drawn bigger (x1.175), its string middle wherever its own
    // animation left it
    const float k = 1.175f;
    const M4 root{0, 0, -k, 0, 0, k, 0, 0, k, 0, 0, 0, 5, 1, 7, 1};
    const auto out = PP::ShapeLike(source, root);
    REQUIRE(out.has_value());
    REQUIRE(out->size() == source.size());
    CHECK((*out)[0] == root);
    // each bone against the root as on her Player's bow, in her copy's frame: the offset turned and sized
    const auto offset = [&](std::size_t i) {
        return V3{(*out)[i][12] - root[12], (*out)[i][13] - root[13], (*out)[i][14] - root[14]};
    };
    // source offset (-0.4, 0, 0) along its x, which her root turns to -z, times 1.175
    CHECK(offset(3)[0] == doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(offset(3)[2] == doctest::Approx(0.4f * k));
    CHECK(offset(1)[2] == doctest::Approx(-0.087f * k));
    // the rows too: her root's
    CHECK((*out)[3][0] == doctest::Approx(root[0]));
    CHECK((*out)[3][2] == doctest::Approx(root[2]));
    CHECK((*out)[3][15] == 1.0f);
    // a flat root of her Player's bow, an empty array, a non-number: nothing
    std::vector<M4> flat = source;
    flat[0] = M4{};
    CHECK_FALSE(PP::ShapeLike(flat, root).has_value());
    CHECK_FALSE(PP::ShapeLike({}, root).has_value());
    std::vector<M4> bad = source;
    bad[2][13] = INFINITY;
    CHECK_FALSE(PP::ShapeLike(bad, root).has_value());
}

TEST_CASE("piece pose: the update's span never takes the Root, nor bones past the skeleton") {
    PP::Span s = PP::SpanOf(0, 10, 10);
    CHECK(s.from == 1);
    CHECK(s.to == 10);
    s = PP::SpanOf(1, 4, 10);
    CHECK(s.from == 1);
    CHECK(s.to == 4);
    s = PP::SpanOf(5, 300, 10);
    CHECK(s.from == 5);
    CHECK(s.to == 10);
    CHECK(PP::SpanOf(0, 1, 10).Empty());
    CHECK(PP::SpanOf(10, 20, 10).Empty());
    CHECK(PP::SpanOf(1, 100, 100).to == 64);   // (never past a piece's most bones)
}

TEST_CASE("piece pose: Take copies the rotation, translation, scale and the pose flag bits, nothing else") {
    PP::Local dst, src;
    dst.flags = 0x0000000fu | (0x11u << 23);
    dst.unused[1] = 7;
    dst.scale[3] = 9.0f;
    dst.t[3] = 8.0f;
    src.flags = 0x00000030u | (0x42u << 23);
    for (int i = 0; i < 12; ++i) src.rows[i] = static_cast<float>(i) * 0.5f;
    src.scale[0] = src.scale[1] = src.scale[2] = 1.25f;
    src.t[0] = 0.1f, src.t[1] = 0.2f, src.t[2] = 0.3f;
    PP::Take(dst, src);
    CHECK(dst.flags == (0x0000000fu | (0x42u << 23)));
    CHECK(dst.unused[1] == 7);
    CHECK(dst.scale[0] == 1.25f);
    CHECK(dst.scale[3] == 9.0f);
    CHECK(dst.rows[11] == 5.5f);
    CHECK(dst.t[2] == 0.3f);
    CHECK(dst.t[3] == 8.0f);
    CHECK(PP::Finite(src));
    src.rows[4] = NAN;
    CHECK_FALSE(PP::Finite(src));
}

TEST_CASE("piece pose: the world fallback waits a second for an update write, from the pairing or the last write") {
    CHECK_FALSE(PP::UseWorld(true, 1000, 1000, 0));
    CHECK_FALSE(PP::UseWorld(true, 1999, 1000, 0));
    CHECK(PP::UseWorld(true, 2000, 1000, 0));
    CHECK_FALSE(PP::UseWorld(true, 2500, 1000, 1600));
    CHECK(PP::UseWorld(true, 2600, 1000, 1600));
    CHECK_FALSE(PP::UseWorld(false, 9000, 1000, 0));
    CHECK_FALSE(PP::UseWorld(true, 500, 1000, 0));   // (a clock behind the pairing: no)
}

TEST_CASE("piece pose: the probe line, the game's build or our own world write") {
    PP::ProbeIn in;
    in.player = 2;
    in.piece = "Weapon_Range_Bow";
    in.slot = 3;
    in.her = 0.0123f;
    in.src = 0.01f;
    in.seen.writes = 40, in.seen.readbacks = 39, in.seen.refused = 0;
    in.seen.changed = 3;
    // (tools/b061-verdict.py reads this line: its self-test holds the same text)
    CHECK(PP::ProbeLine(in) == "coop: piece pose: P2 'Weapon_Range_Bow' slot 3 pull her 0.012 src 0.010 from update (the "
                               "game's build); update writes 40 (changed 3) readbacks 39 refused 0");
    in.world = true;
    CHECK(PP::ProbeLine(in).find("from world (our write, not proof)") != std::string::npos);
    CHECK(PP::ProbeLine(in).find("String_2_L") == std::string::npos);   // (not measured: not said)
    in.seen.mids = true;
    in.seen.own_mid = {-0.5f, 0.0f, 0.25f};
    in.seen.src_mid = {0.0f, 0.0f, 0.125f};
    in.seen.own_flags = 0x01000005u;
    in.seen.src_flags = 0x03800005u;
    CHECK(PP::ProbeLine(in).ends_with("refused 0; String_2_L local own (-0.500 0.000 0.250) src (0.000 0.000 0.125) flags own "
                                      "0x1000005 src 0x3800005"));
    in.seen.shaped = 7;
    CHECK(PP::ProbeLine(in).ends_with("src 0x3800005; after-call shape writes 7 (our write, not proof)"));
    // a test round's watch-only control: what the update saw and would have changed, said last
    PP::ProbeIn watch;
    watch.player = 2;
    watch.piece = "Weapon_Range_Bow";
    watch.slot = 3;
    watch.her = 0.55f;
    watch.src = 0.0f;
    watch.seen.readbacks = 12;
    watch.seen.watched = 12;
    watch.seen.would = 12;
    CHECK(PP::ProbeLine(watch) == "coop: piece pose: P2 'Weapon_Range_Bow' slot 3 pull her 0.550 src 0.000 from update (the "
                                  "game's build); update writes 0 (changed 0) readbacks 12 refused 0; watch only: 12 updates "
                                  "seen, 12 would have changed it");
    // the longest names and numbers still fit the line
    PP::ProbeIn big = in;
    big.piece = std::string(64, 'W');
    big.seen.writes = big.seen.changed = big.seen.readbacks = big.seen.refused = big.seen.shaped = big.seen.watched =
        big.seen.would = 18446744073709551615ull;
    CHECK(PP::ProbeLine(big).ends_with("18446744073709551615 would have changed it"));
    CHECK(PP::ProbeLine(big).find("refused 18446744073709551615; String_2_L") != std::string::npos);
}

// ----------------------------------------------------------------------------------------- the book against memory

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
        ++writes;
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
    PP::Read R() { return [this](std::uint64_t a, void* o, std::size_t n) { return Read(a, o, n); }; }
    PP::Write W() { return [this](std::uint64_t a, const void* i, std::size_t n) { return Write(a, i, n); }; }
    unsigned writes = 0;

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

namespace sa = CoopPose::addr;
namespace pa = CoopPuppet::addr;

const std::vector<std::string> kBowBones{"Root",       "Skl_Root", "Bow_1_L", "Bow_2_L",    "String_1_L",
                                         "String_2_L", "Bow_1_R",  "Bow_2_R", "String_1_R", "String_2_R"};

// A piece actor (or a body: no skeleton) with its name, state, EquipmentUser and, for a piece, a skeleton with its
// FMDL, FSKL (names), locals and world matrices.
struct Made {
    std::uint64_t actor = 0, eu = 0, object = 0, local = 0, world = 0;
};
Made MakeActor(FakeGuest& g, std::uint64_t actor, std::string_view name, const std::vector<std::string>& bones = {},
               std::string_view model = "Weapon_Range_Bow") {
    Made m;
    m.actor = actor;
    const std::uint64_t parts = actor + 0x1000, first = actor + 0x2000, second = actor + 0x3000, holder = actor + 0x4000,
                        skel = actor + 0x5000, local = actor + 0x6000, res = actor + 0x7000, fskl = actor + 0x8000,
                        array = actor + 0x9000, names = actor + 0xa000, world = actor + 0xb000, eu = actor + 0xc000,
                        text = actor + 0xd000;
    for (std::uint64_t at : {actor, parts, first, second, holder, skel, res, fskl, eu, text}) g.Map(at, 0x400);
    g.Map(local, 0x1800);
    g.Map(array, 0x1000);
    g.Map(names, 0x1000);
    g.Map(world, 0x1000);
    g.Put(actor + pa::kActorState, std::uint32_t{4});
    g.Put(actor + 0x260, text);
    REQUIRE(g.Write(text, name.data(), name.size()));
    g.Put(actor + pa::kActorParts, parts);   // (also the skeleton path's first step: the same pointer)
    g.Put(parts + pa::kPartsEquipmentUser, eu);
    for (std::uint32_t s = 0; s < 8; ++s) g.Put(eu + pa::kEquipSlots + pa::kEquipSlotStride * s + pa::kEquipSlotId, 0xFFFFFFFFu);
    m.eu = eu;
    if (bones.empty()) return m;
    g.Put(parts + sa::kSkeletonPath[1], first);
    g.Put(first + sa::kSkeletonPath[2], second);
    g.Put(second + sa::kSkeletonPath[3], holder);
    g.Put(holder + sa::kSkeletonPath[4], skel);
    g.Put(holder + sa::kModelResource, res);
    g.Put(res, std::array<char, 4>{'F', 'M', 'D', 'L'});
    g.Put(res + sa::kModelName, res + 0x100);
    g.Put(res + 0x100, static_cast<std::uint16_t>(model.size()));
    REQUIRE(g.Write(res + 0x102, model.data(), model.size()));
    g.Put(skel, fskl);
    g.Put(skel + sa::kBoneCount, static_cast<std::uint16_t>(bones.size()));
    g.Put(skel + sa::kLocalArray, local);
    g.Put(skel + PP::kObjectWorld, world);
    g.Put(fskl, std::array<char, 4>{'F', 'S', 'K', 'L'});
    g.Put(fskl + 0x10, array);
    for (std::size_t i = 0; i < bones.size(); ++i) {
        const std::uint64_t at = array + 88 * i, n = names + 0x40 * i;
        g.Put(at, n);
        g.Put(n, static_cast<std::uint16_t>(bones[i].size()));
        REQUIRE(g.Write(n + 2, bones[i].data(), bones[i].size()));
    }
    m.object = skel, m.local = local, m.world = world;
    return m;
}
// Puts `piece` in hand slot `slot` of `owner`.
void Hold(FakeGuest& g, const Made& owner, std::uint32_t slot, const Made& piece, std::uint32_t id = 7) {
    const std::uint64_t link = owner.eu + pa::kEquipSlots + pa::kEquipSlotStride * slot;
    const std::uint64_t holder = owner.actor + 0xe000 + 0x100 * slot;
    g.Map(holder, 0x100);
    g.Put(link + pa::kEquipSlotId, id);
    g.Put(link + pa::kEquipSlotHolder, holder);
    g.Put(holder + pa::kHolderActor, piece.actor);
}

// A bow pose: every bone's local at `v` (rotation diagonal, translation and scale), flags with pose bits `bits`.
void Pose(FakeGuest& g, const Made& m, float v, std::uint32_t bits = 0x01) {
    for (std::size_t i = 0; i < kBowBones.size(); ++i) {
        PP::Local l = g.Get<PP::Local>(m.local + PP::kLocalStride * i);
        l.flags = (l.flags & ~PP::kFlagMask) | (bits << 23) | 0x5u;
        for (int r = 0; r < 12; ++r) l.rows[r] = (r % 5 == 0) ? v : 0.0f;
        l.scale[0] = l.scale[1] = l.scale[2] = 1.0f;
        l.t[0] = v * static_cast<float>(i), l.t[1] = 0.01f, l.t[2] = 0.0f;
        g.Put(m.local + PP::kLocalStride * i, l);
    }
}
PP::Local LocalOf(FakeGuest& g, const Made& m, std::size_t bone) { return g.Get<PP::Local>(m.local + PP::kLocalStride * bone); }
bool SamePose(FakeGuest& g, const Made& a, const Made& b, std::size_t bone) {
    const PP::Local x = LocalOf(g, a, bone), y = LocalOf(g, b, bone);
    return std::memcmp(x.rows, y.rows, sizeof x.rows) == 0 && std::memcmp(x.t, y.t, 3 * sizeof(float)) == 0 &&
           std::memcmp(x.scale, y.scale, 3 * sizeof(float)) == 0 && (x.flags & PP::kFlagMask) == (y.flags & PP::kFlagMask);
}
// World matrices of a bow: its root at `root`, the tips across, both string middles `pull` behind the grip.
void BowWorld(FakeGuest& g, const Made& m, const V3& root, float pull) {
    std::vector<M4> w(kBowBones.size(), At(root[0], root[1], root[2]));
    w[4] = At(root[0] + 0.13f, root[1], root[2] - 0.547f);
    w[8] = At(root[0] + 0.13f, root[1], root[2] + 0.547f);
    w[5] = w[9] = At(root[0] + 0.13f - pull, root[1], root[2]);
    REQUIRE(g.Write(m.world, w.data(), w.size() * sizeof(M4)));
}

struct Clock {
    std::uint64_t ms = 10000;
    PP::Book::Clock F() { return [this] { return ms; }; }
};

TEST_CASE("piece pose: in the update's before call the copy takes her Player's bow pose, bones 1 on, never the Root") {
    FakeGuest g;
    Clock c;
    PP::Book book(c.F());
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    Pose(g, src, 0.5f, 0x02);    // her Player's bow: at rest this frame
    Pose(g, copy, 0.9f, 0x07);   // her copy: its own animation's drawn values
    const PP::Local root_before = LocalOf(g, copy, 0);
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}}});
    REQUIRE(book.Size() == 1);
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    for (std::size_t b = 1; b < kBowBones.size(); ++b) CHECK(SamePose(g, copy, src, b));
    const PP::Local root_after = LocalOf(g, copy, 0);
    CHECK(std::memcmp(&root_before, &root_after, sizeof root_before) == 0);   // (the Root: its own)
    CHECK((LocalOf(g, copy, 3).flags & 0x7u) == 0x5u);                                // (other flag bits: its own)
    CHECK(book.SeenOf(copy.local)->writes == 1);
    CHECK(book.SeenOf(copy.local)->changed == 1);   // (the copy was not at her Player's pose: the write did something)
    {   // (the cause, measured: String_2_L's local translation, the copy's own before the write and her Player's)
        const PP::Seen seen = *book.SeenOf(copy.local);
        REQUIRE(seen.mids);
        CHECK(seen.own_mid[0] == doctest::Approx(0.9f * 5));
        CHECK(seen.src_mid[0] == doctest::Approx(0.5f * 5));
        CHECK(seen.own_mid[1] == doctest::Approx(0.01f));
    }
    // the animation writes its drawn values again next frame; the update takes them off again
    Pose(g, copy, 0.9f, 0x07);
    book.InUpdate(copy.object, copy.local, copy.world, 1, 10, false, g.R(), g.W());
    CHECK(SamePose(g, copy, src, 5));
    CHECK(book.SeenOf(copy.local)->writes == 2);
    CHECK(book.SeenOf(copy.local)->changed == 2);
    // nothing moved the copy since (RC2's own copy, or nothing at all, left her Player's pose on it): the update
    // writes the same pose again and the changed count stands still. That is the round's sign that this write was
    // not needed there
    for (int f = 0; f < 5; ++f) book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    CHECK(book.SeenOf(copy.local)->writes == 7);
    CHECK(book.SeenOf(copy.local)->changed == 2);
    {   // (and String_2_L's own value before the write is then her Player's)
        const PP::Seen seen = *book.SeenOf(copy.local);
        CHECK(seen.own_mid[0] == doctest::Approx(seen.src_mid[0]));
    }
    // her Player's bow moves (she draws): changed again
    Pose(g, src, 0.7f, 0x02);
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    CHECK(book.SeenOf(copy.local)->changed == 3);
    // only a pose flag bit of her Player's bow differs: changed too
    Pose(g, src, 0.7f, 0x03);
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    CHECK(book.SeenOf(copy.local)->changed == 4);
    CHECK(book.SeenOf(copy.local)->writes == 9);
}

TEST_CASE("piece pose: Differs tells a pose bit, a number past a rounding step or a non-number, nothing less") {
    PP::Local a, b;
    for (int i = 0; i < 12; ++i) a.rows[i] = b.rows[i] = static_cast<float>(i) * 0.25f;
    a.scale[0] = b.scale[0] = 1.0f;
    a.t[1] = b.t[1] = 0.5f;
    CHECK_FALSE(PP::Differs(a, b));
    b.flags = 0x7u;            // (other flag bits: not the pose's)
    b.unused[0] = 9;
    b.scale[3] = 3.0f;         // (the fourth numbers are padding: Take leaves them)
    b.t[3] = 3.0f;
    CHECK_FALSE(PP::Differs(a, b));
    b.t[1] = 0.5f + 0.5f * PP::kSameEps;   // (a rounding step)
    CHECK_FALSE(PP::Differs(a, b));
    b.t[1] = 0.5f + 3.0f * PP::kSameEps;
    CHECK(PP::Differs(a, b));
    b.t[1] = 0.5f;
    b.rows[11] += 0.01f;
    CHECK(PP::Differs(a, b));
    b.rows[11] = a.rows[11];
    b.scale[2] = 0.01f;
    CHECK(PP::Differs(a, b));
    b.scale[2] = 0.0f;
    b.flags = 1u << 23;
    CHECK(PP::Differs(a, b));
    b.flags = 0;
    CHECK_FALSE(PP::Differs(a, b));
    a.rows[3] = NAN;           // (the copy's own entry not a number: taking the source's changes it)
    CHECK(PP::Differs(a, b));
}

TEST_CASE("piece pose: watch only, the update measures the copy and writes nothing") {
    FakeGuest g;
    Clock c;
    PP::Book book(c.F());
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    Pose(g, src, 0.5f, 0x02);
    Pose(g, copy, 0.9f, 0x07);
    BowWorld(g, copy, {3, 1, 2}, 0.5f);
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}, src.world, false, false}});
    const unsigned writes = g.writes;
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    CHECK(g.writes == writes);                       // (nothing written)
    CHECK_FALSE(SamePose(g, copy, src, 5));          // (the copy as the game and RC2 left it)
    PP::Seen seen = *book.SeenOf(copy.local);
    CHECK(seen.writes == 0);
    CHECK(seen.changed == 0);
    CHECK(seen.watched == 1);
    CHECK(seen.would == 1);
    CHECK(seen.Reached() == 1);
    REQUIRE(seen.mids);                              // (the cause is still measured)
    CHECK(seen.own_mid[0] == doctest::Approx(4.5f));
    CHECK(seen.src_mid[0] == doctest::Approx(2.5f));
    // the after call still reads the pull the game built
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W()));
    CHECK(g.writes == writes);
    CHECK(book.SeenOf(copy.local)->pull == doctest::Approx(0.5f));
    // the copy already at her Player's pose (RC2's own copy put it there): seen, would not change
    Pose(g, copy, 0.5f, 0x02);
    const unsigned posed = g.writes;
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    CHECK(g.writes == posed);
    seen = *book.SeenOf(copy.local);
    CHECK(seen.watched == 2);
    CHECK(seen.would == 1);
    // the write switched on again for the same pair: what was seen stays, and it writes
    Pose(g, copy, 0.9f, 0x07);
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}, src.world, false, true}});
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    CHECK(SamePose(g, copy, src, 5));
    seen = *book.SeenOf(copy.local);
    CHECK(seen.writes == 1);
    CHECK(seen.changed == 1);
    CHECK(seen.watched == 2);
    CHECK(seen.Reached() == 3);
}

TEST_CASE("piece pose: asked for, the update's after call puts her Player's bow's shape on the copy the game built") {
    FakeGuest g;
    Clock c;
    PP::Book book(c.F());
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    const auto world_of = [&](const Made& m) {
        std::vector<M4> w(10);
        REQUIRE(g.Read(m.world, w.data(), w.size() * sizeof(M4)));
        return w;
    };
    BowWorld(g, src, {1, 2, 3}, 0.0f);    // her Player's bow as the game built it: straight
    BowWorld(g, copy, {3, 1, 2}, 0.5f);   // her copy as the game built it: drawn
    const std::vector<M4> source_before = world_of(src);
    // not asked for (the default): nothing written, whatever the two look like
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}, src.world, false}});
    unsigned writes = g.writes;
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W()));
    CHECK(g.writes == writes);
    CHECK(book.SeenOf(copy.local)->shaped == 0);
    // asked for: the pull is the game's build (read first), then her Player's shape goes on, her copy's root kept
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}, src.world, true}});
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W()));
    CHECK(book.SeenOf(copy.local)->pull == doctest::Approx(0.5f));
    CHECK(book.SeenOf(copy.local)->shaped == 1);
    std::vector<M4> w = world_of(copy);
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == doctest::Approx(0.0f));
    CHECK(PP::PlaceOf(w[0]) == V3{3, 1, 2});                                     // (the Root: never written)
    CHECK(PP::PlaceOf(w[4])[0] == doctest::Approx(3.13f));                       // (a tip: on her copy's root)
    CHECK(PP::PlaceOf(w[4])[2] == doctest::Approx(2 - 0.547f));
    CHECK(world_of(src) == source_before);                                       // (her Player's bow: read only)
    // only the bones of the update's range
    BowWorld(g, copy, {3, 1, 2}, 0.5f);
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 6, 10, true, g.R(), g.W()));
    w = world_of(copy);
    CHECK(PP::PlaceOf(w[5])[0] == doctest::Approx(3.13f - 0.5f));   // (String_2_L, bone 5: outside the range, the game's)
    CHECK(PP::PlaceOf(w[9])[0] == doctest::Approx(3.13f));          // (String_2_R, bone 9: her Player's)
    // her Player's bow's world matrices not usable (not a number, or a flat root): the game's build stays
    BowWorld(g, copy, {3, 1, 2}, 0.5f);
    M4 bad = At(1, 2, 3);
    bad[13] = std::nanf("");
    g.Put(src.world + 5 * sizeof(M4), bad);
    writes = g.writes;
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W()));
    CHECK(g.writes == writes);
    BowWorld(g, src, {1, 2, 3}, 0.0f);
    g.Put(src.world, At(1, 2, 3, 0.0f));
    writes = g.writes;
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W()));
    CHECK(g.writes == writes);
    CHECK(PP::PullOf(world_of(copy), {4, 8, 5, 9}) == doctest::Approx(0.5f));
    CHECK(book.SeenOf(copy.local)->shaped == 2);   // (the two good ones above, no more)
    // no world array of her Player's piece: nothing
    BowWorld(g, src, {1, 2, 3}, 0.0f);
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}, 0, true}});
    writes = g.writes;
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W()));
    CHECK(g.writes == writes);
}

TEST_CASE("piece pose: the string's middle is measured only in an update range that holds it, or never without string bones") {
    FakeGuest g;
    Clock c;
    PP::Book book(c.F());
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    Pose(g, src, 0.5f);
    Pose(g, copy, 0.9f);
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}}});
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 6, 10, false, g.R(), g.W()));   // (bones 6 to 9: not String_2_L)
    CHECK(book.SeenOf(copy.local)->writes == 1);
    CHECK_FALSE(book.SeenOf(copy.local)->mids);
    CHECK_FALSE(SamePose(g, copy, src, 5));   // (outside the update's range: not written)
    CHECK(SamePose(g, copy, src, 6));
    Pose(g, copy, 0.9f);
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 5, 6, false, g.R(), g.W()));    // (String_2_L alone)
    CHECK(book.SeenOf(copy.local)->mids);
    CHECK(book.SeenOf(copy.local)->own_mid[0] == doctest::Approx(4.5f));
    // a piece without string bones (the pair's strings -1): written, never measured
    PP::Book other(c.F());
    Pose(g, copy, 0.9f);
    other.Frame({PP::Pair{copy.local, src.local, 10, {-1, -1, -1, -1}}});
    CHECK(other.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    CHECK(other.SeenOf(copy.local)->writes == 1);
    CHECK_FALSE(other.SeenOf(copy.local)->mids);
    CHECK(SamePose(g, copy, src, 5));
}

TEST_CASE("piece pose: the update's after call reads the pull the game built, and writes nothing") {
    FakeGuest g;
    Clock c;
    PP::Book book(c.F());
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    BowWorld(g, copy, {3, 1, 2}, 0.5f);
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}}});
    const unsigned writes = g.writes;
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W()));
    CHECK(g.writes == writes);
    CHECK(book.SeenOf(copy.local)->pull == doctest::Approx(0.5f));
    CHECK(book.SeenOf(copy.local)->readbacks == 1);
    BowWorld(g, copy, {3, 1, 2}, 0.0f);
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, g.R(), g.W());
    CHECK(book.SeenOf(copy.local)->pull == doctest::Approx(0.0f));
    // what the update saw stays while the same pair is put again
    book.Frame({PP::Pair{copy.local, src.local, 10, {4, 8, 5, 9}}});
    CHECK(book.SeenOf(copy.local)->readbacks == 2);
    // another source for that copy: seen anew
    book.Frame({PP::Pair{copy.local, src.local + 0x10, 10, {4, 8, 5, 9}}});
    CHECK(book.SeenOf(copy.local)->readbacks == 0);
}

TEST_CASE("piece pose: every other skeleton, a stale pair, another bone count, an unreadable source: left alone") {
    FakeGuest g;
    Clock c;
    PP::Book book(c.F());
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    const Made other = MakeActor(g, 0x300000000, "Weapon_Range_Bow", kBowBones);
    Pose(g, src, 0.5f);
    Pose(g, copy, 0.9f);
    Pose(g, other, 0.9f);
    // nothing paired: not even read
    CHECK_FALSE(book.InUpdate(other.object, other.local, other.world, 0, 10, false, g.R(), g.W()));
    book.Frame({PP::Pair{copy.local, src.local, 10, {}}});
    const unsigned writes = g.writes;
    CHECK_FALSE(book.InUpdate(other.object, other.local, other.world, 0, 10, false, g.R(), g.W()));
    CHECK(g.writes == writes);
    // the skeleton at that array has another bone count now (another actor took the memory)
    g.Put(copy.object + PP::kObjectCount, std::uint16_t{12});
    CHECK_FALSE(book.InUpdate(copy.object, copy.local, copy.world, 0, 12, false, g.R(), g.W()));
    CHECK(g.writes == writes + 1);   // (only the Put)
    CHECK(book.SeenOf(copy.local)->refused == 1);
    g.Put(copy.object + PP::kObjectCount, std::uint16_t{10});
    // not paired again for longer than kFreshMs (the split ended): left alone
    c.ms += PP::kFreshMs + 1;
    CHECK_FALSE(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    CHECK_FALSE(SamePose(g, copy, src, 5));
    // paired again: written
    book.Frame({PP::Pair{copy.local, src.local, 10, {}}});
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    CHECK(SamePose(g, copy, src, 5));
    // a bone of the source that is not a number keeps the copy's own value
    Pose(g, copy, 0.9f);
    PP::Local bad = LocalOf(g, src, 6);
    bad.rows[0] = NAN;
    g.Put(src.local + PP::kLocalStride * 6, bad);
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    CHECK(SamePose(g, copy, src, 5));
    CHECK(LocalOf(g, copy, 6).rows[0] == 0.9f);
    // an empty frame forgets every pair
    book.Frame({});
    CHECK(book.Size() == 0);
    CHECK_FALSE(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
}

TEST_CASE("piece pose: the book takes no pair that could write the wrong thing") {
    Clock c;
    PP::Book book(c.F());
    book.Frame({PP::Pair{0, 0x10, 10, {}}, PP::Pair{0x10, 0, 10, {}}, PP::Pair{0x20, 0x20, 10, {}}, PP::Pair{0x30, 0x40, 1, {}},
                PP::Pair{0x50, 0x60, 65, {}}, PP::Pair{0x70, 0x80, 10, {}}});
    CHECK(book.Size() == 1);
    CHECK(book.SeenOf(0x70).has_value());
    std::vector<PP::Pair> many;
    for (std::uint64_t i = 1; i <= 20; ++i) many.push_back(PP::Pair{0x1000 * i, 0x100000 * i, 10, {}});
    book.Frame(many);
    CHECK(book.Size() == PP::Book::kMaxPairs);
}

// ------------------------------------------------------------------------------- the calc thread's frame (game side)

struct Scene {
    FakeGuest g;
    Clock c;
    PP::Book book{c.F()};
    PP::Frames st;
    Made player, puppet, src, copy;
    std::vector<std::string> lines;
    Scene(std::string_view piece = "Weapon_Range_Bow") {
        player = MakeActor(g, 0x1000000000, "Player_Adult");
        puppet = MakeActor(g, 0x2000000000, "CoopSaria_Adult");
        src = MakeActor(g, 0x3000000000, piece, kBowBones);
        copy = MakeActor(g, 0x4000000000, piece, kBowBones);
        Hold(g, player, 3, src);
        Hold(g, puppet, 3, copy);
        Pose(g, src, 0.5f);
        Pose(g, copy, 0.9f);
        BowWorld(g, src, {1, 2, 3}, 0.0f);   // her Player's bow: straight
        BowWorld(g, copy, {1.05f, 2, 3}, 0.5f);   // her copy: drawn
    }
    CoopLocalSaria::Driven Seat(bool live = true, bool shown = true) const {
        CoopLocalSaria::Driven d;
        d.number = CoopLocalSaria::NumberFor(1);
        d.source = player.actor;
        d.puppet = puppet.actor;
        d.block = 0x5000000000;
        d.live = live;
        d.shown = shown;
        return d;
    }
    void Frame(const PP::Switches& sw, std::vector<CoopLocalSaria::Driven> driven = {}, std::vector<std::uint64_t> players = {},
               const PP::AimingFn& aiming = {}) {
        if (driven.empty()) driven = {Seat()};
        if (players.empty()) players = {player.actor};
        PP::CaveFrameWith(sw, book, st, g, driven, players, c.ms, [this](const std::string& l) { lines.push_back(l); }, aiming);
    }
    // the update's before call of her copy, as the game's skeleton update makes it
    bool Update(int first = 0, int end = 10) { return book.InUpdate(copy.object, copy.local, copy.world, first, end, false, g.R(), g.W()); }
    PP::Seen Seen() const { return book.SeenOf(copy.local).value_or(PP::Seen{}); }
    bool Said(std::string_view part) const {
        for (const std::string& l : lines)
            if (l.find(part) != std::string::npos) return true;
        return false;
    }
};

TEST_CASE("piece pose: a Saria seat's bow is paired with her Player's, its string bones found by name") {
    Scene s;
    s.Frame(PP::Switches{});
    REQUIRE(s.book.Size() == 1);
    REQUIRE(s.book.SeenOf(s.copy.local).has_value());
    CHECK(s.Said("coop: puppet: piece pose: player 2's 'Weapon_Range_Bow' (slot 3) paired with her Player's (10 bones, "
                 "model Weapon_Range_Bow, scope range, a string)"));
    // the update then poses it (the copy's drawn values gone), and the frame after says so once
    CHECK(s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, false, s.g.R(), s.g.W()));
    for (std::size_t b = 1; b < kBowBones.size(); ++b) CHECK(SamePose(s.g, s.copy, s.src, b));
    s.c.ms += 16;
    s.Frame(PP::Switches{});
    CHECK(s.Said("takes her Player's pose in the game's skeleton update"));
    const std::size_t n = s.lines.size();
    s.c.ms += 16;
    s.Frame(PP::Switches{});
    CHECK(s.lines.size() == n);   // (no line again)
}

TEST_CASE("piece pose: nothing is paired off, for a hidden or parked seat, a Player not live, another piece or a hook") {
    {
        Scene s;
        s.Frame(PP::Switches::From("0", nullptr, nullptr));
        CHECK(s.book.Size() == 0);
        CHECK(s.lines.empty());
    }
    {
        Scene s;
        s.Frame(PP::Switches{}, {s.Seat(true, false)});
        CHECK(s.book.Size() == 0);
        s.Frame(PP::Switches{}, {s.Seat(false, true)});
        CHECK(s.book.Size() == 0);
        s.Frame(PP::Switches{}, {s.Seat()}, {0x9999});   // (her Player is not one of the live local Players)
        CHECK(s.book.Size() == 0);
        CoopLocalSaria::Driven p1 = s.Seat();
        p1.number = 1;   // (a network player's puppet: no Saria seat)
        s.Frame(PP::Switches{}, {p1});
        CHECK(s.book.Size() == 0);
    }
    {
        Scene s("Weapon_Range_SlingShot");
        s.Frame(PP::Switches::From("bow", nullptr, nullptr));   // (explicit bow scope skips slingshot)
        CHECK(s.book.Size() == 0);
        s.Frame(PP::Switches{});                                // (default range scope pairs slingshot!)
        CHECK(s.book.Size() == 1);
    }
    {
        Scene s("Weapon_Range_Hookshot");
        s.Frame(PP::Switches::From("all", nullptr, nullptr));
        CHECK(s.book.Size() == 0);
    }
    {
        Scene s;
        const Made other = MakeActor(s.g, 0x6000000000, "Weapon_Hammer", kBowBones);
        Hold(s.g, s.puppet, 3, other);   // (her copy is another piece than her Player's)
        s.Frame(PP::Switches::From("all", nullptr, nullptr));
        CHECK(s.book.Size() == 0);
    }
    {
        Scene s;
        s.g.Put(s.copy.actor + pa::kActorState, std::uint32_t{6});   // (her copy put away)
        s.Frame(PP::Switches{});
        CHECK(s.book.Size() == 0);
    }
    {
        Scene s;
        s.g.Put(s.copy.object + sa::kBoneCount, std::uint16_t{9});   // (not the same skeleton)
        s.Frame(PP::Switches{});
        CHECK(s.book.Size() == 0);
    }
    {
        Scene s;   // (the same actor name and bone count, another model: its bones are not her Player's bow's)
        const Made other = MakeActor(s.g, 0x6000000000, "Weapon_Range_Bow", kBowBones, "Weapon_Range_Bow_B");
        Hold(s.g, s.puppet, 3, other);
        s.Frame(PP::Switches{});
        CHECK(s.book.Size() == 0);
    }
}

TEST_CASE("piece pose: asked for, with no update for a second, her Player's bow's shape goes on the copy's world matrices") {
    Scene s;
    const PP::Switches sw = PP::Switches::From(nullptr, "1", "1");
    s.Frame(sw);
    std::vector<M4> before(10);
    REQUIRE(s.g.Read(s.copy.world, before.data(), before.size() * sizeof(M4)));
    s.c.ms += 500;
    s.Frame(sw);
    std::vector<M4> w(10);
    REQUIRE(s.g.Read(s.copy.world, w.data(), w.size() * sizeof(M4)));
    CHECK(w == before);   // (half a second: still waiting for the update)
    CHECK(s.Said("coop: piece pose: P2 'Weapon_Range_Bow' slot 3 pull her -1.000 src 0.000 from update"));
    s.c.ms += 600;
    s.Frame(sw);
    REQUIRE(s.g.Read(s.copy.world, w.data(), w.size() * sizeof(M4)));
    CHECK(w[0] == before[0]);   // (its root: its own)
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == doctest::Approx(0.0f).epsilon(1e-5));   // (straight, as her Player's)
    CHECK(w[4][12] == doctest::Approx(1.05f + 0.13f));
    CHECK(s.Said("her Player's piece's shape put on its world matrices instead"));
    CHECK(s.Said("from world (our write, not proof)"));
    // not asked for (the default), or switched off: left as it was, no write at all
    for (const char* word : {static_cast<const char*>(nullptr), "0"}) {
        Scene t;
        const PP::Switches off = PP::Switches::From(nullptr, word, "1");
        t.Frame(off);
        const unsigned writes = t.g.writes;
        t.c.ms += 5000;
        t.Frame(off);
        std::vector<M4> u(10);
        REQUIRE(t.g.Read(t.copy.world, u.data(), u.size() * sizeof(M4)));
        CHECK(PP::PullOf(u, {4, 8, 5, 9}) == doctest::Approx(0.5f));
        CHECK(t.g.writes == writes);
        CHECK_FALSE(t.Said("put on its world matrices instead"));
        CHECK(t.Said("update writes 0 (changed 0) readbacks 0 refused 0"));   // (the probe names the case all the same)
    }
    // watch only: an update that reaches the copy counts as seen, so the fallback does not act over it
    Scene v;
    PP::Switches watch = PP::Switches::From(nullptr, "1", "1");
    watch.write = false;
    v.Frame(watch);
    CHECK(v.Said("watch only: the update writes nothing)"));
    for (int f = 0; f < 120; ++f) {
        v.c.ms += 16;
        v.book.InUpdate(v.copy.object, v.copy.local, v.copy.world, 0, 10, false, v.g.R(), v.g.W());
        v.book.InUpdate(v.copy.object, v.copy.local, v.copy.world, 0, 10, true, v.g.R(), v.g.W());
        v.Frame(watch);
    }
    CHECK_FALSE(v.Said("put on its world matrices instead"));
    CHECK(v.Said("is reached by the game's skeleton update (watch only: nothing is written)"));
    CHECK_FALSE(v.Said("takes her Player's pose"));
    CHECK(v.Said("pull her 0.500 src 0.000 from update (the game's build); update writes 0 (changed 0) readbacks 112 "
                 "refused 0; String_2_L local own (4.500 0.010 0.000) src (2.500 0.010 0.000)"));
    CHECK(v.Said("; watch only: 112 updates seen, 112 would have changed it"));
    CHECK_FALSE(SamePose(v.g, v.copy, v.src, 5));   // (her copy: never written)
}

TEST_CASE("piece pose: while the update writes the copy, no world fallback, and the probe reports the game's build") {
    Scene s;
    const PP::Switches sw = PP::Switches::From(nullptr, nullptr, "1");
    s.Frame(sw);
    for (int f = 0; f < 120; ++f) {   // two seconds of frames, each with the copy's update
        s.c.ms += 16;
        Pose(s.g, s.copy, 0.9f, 0x07);   // (its own animation, drawn)
        s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, false, s.g.R(), s.g.W());
        BowWorld(s.g, s.copy, {1.05f, 2, 3}, 0.0f);   // (the game builds it from the written locals: straight)
        s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, true, s.g.R(), s.g.W());
        s.Frame(sw);
    }
    CHECK_FALSE(s.Said("put on its world matrices instead"));
    // (the last probe line: frame 112, four a second)
    CHECK(s.Said("pull her 0.000 src 0.000 from update (the game's build); update writes 112 (changed 112) readbacks 112 "
                 "refused 0"));
    CHECK(s.Said("; String_2_L local own (4.500 0.010 0.000) src ("));   // (the copy's own drawn middle, before the write)
    CHECK(SamePose(s.g, s.copy, s.src, 5));
    CHECK_FALSE(s.Said("after-call shape"));
}

TEST_CASE("piece pose: with the after switch a seat's pair carries her Player's bow's world array, and the line says so") {
    Scene s;
    const PP::Switches sw = PP::Switches::From(nullptr, nullptr, "1", "1");
    s.Frame(sw);
    CHECK(s.Said("the shape in the update's after call too"));
    s.c.ms += 16;
    // (the copy's update: the game builds it drawn although its locals were her Player's; the after call shapes it)
    s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, false, s.g.R(), s.g.W());
    s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, true, s.g.R(), s.g.W());
    std::vector<M4> w(10);
    REQUIRE(s.g.Read(s.copy.world, w.data(), w.size() * sizeof(M4)));
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == doctest::Approx(0.0f));
    CHECK(PP::PlaceOf(w[0])[0] == doctest::Approx(1.05f));   // (her copy's own root)
    s.c.ms += 300;
    s.Frame(sw);
    CHECK(s.Said("pull her 0.500 src 0.000 from update (the game's build); update writes 1 (changed 1) readbacks 1 refused 0"));
    CHECK(s.Said("; after-call shape writes 1 (our write, not proof)"));
    // without the switch (the default) the same frames write no world matrix
    Scene d;
    const PP::Switches plain = PP::Switches::From(nullptr, nullptr, "1");
    d.Frame(plain);
    d.book.InUpdate(d.copy.object, d.copy.local, d.copy.world, 0, 10, true, d.g.R(), d.g.W());
    REQUIRE(d.g.Read(d.copy.world, w.data(), w.size() * sizeof(M4)));
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == doctest::Approx(0.5f));
    CHECK_FALSE(d.Said("the shape in the update's after call too"));
}

// ------------------------------------------------------------------------------- a test round's switch file

TEST_CASE("piece pose: the file's words are taken on the start's switches, unknown words skipped") {
    const PP::Switches start = PP::Switches::From(nullptr, nullptr, "1");   // (bow, write, no world, no after, probe)
    CHECK(PP::Same(PP::WithWords(start, ""), start));
    CHECK(PP::Same(PP::WithWords(start, "\n"), start));
    CHECK(PP::Same(PP::WithWords(start, "nonsense world=2 after= write"), start));
    CHECK(PP::WithWords(start, "0").scope == PP::Scope::off);
    CHECK(PP::WithWords(start, "off\n").scope == PP::Scope::off);
    CHECK(PP::WithWords(start, " range\r\n").scope == PP::Scope::range);
    CHECK(PP::WithWords(start, "all").scope == PP::Scope::all);
    PP::Switches s = PP::WithWords(start, "bow write=0\tworld=1  after=1\n");
    CHECK(s.scope == PP::Scope::bow);
    CHECK_FALSE(s.write);
    CHECK(s.world);
    CHECK(s.after);
    CHECK(s.probe);   // (the probe: always the start's)
    // on a start that had them on, the file's 0 takes them off, the last word of a kind wins
    const PP::Switches on = PP::Switches::From("range", "1", nullptr, "1");
    s = PP::WithWords(on, "world=0 after=0 all bow");
    CHECK(s.scope == PP::Scope::bow);
    CHECK_FALSE(s.world);
    CHECK_FALSE(s.after);
    CHECK_FALSE(s.probe);
    CHECK(PP::WithWords(on, "write=0 write=1").write);
    // bytes after a NUL, and a word cut by the read's end, are not taken as another word
    CHECK(PP::Same(PP::WithWords(start, std::string_view("\0", 1)), start));
    CHECK(PP::WithWords(start, "ran").scope == PP::Scope::range);
    CHECK(PP::Text(start) == "scope range, write 1, world 0, after 0, rest 0");
    CHECK(PP::Text(PP::WithWords(start, "0 write=0 world=1 after=1")) == "scope off, write 0, world 1, after 1, rest 0");
    CHECK_FALSE(PP::Same(start, PP::WithWords(start, "write=0")));
    CHECK(PP::Same(start, PP::WithWords(start, "range write=1 world=0 after=0")));
}

TEST_CASE("piece pose: the file is read twice a second, a missing or empty one gives the start's switches back") {
    const PP::Switches start = PP::Switches::From(nullptr, nullptr, nullptr);
    PP::Live live;
    std::optional<std::string> file;   // (nullopt: not there)
    unsigned reads = 0;
    const auto read = [&]() -> std::optional<std::string> {
        ++reads;
        return file;
    };
    std::string line;
    // the first frame reads; no file: the start's, nothing said
    CHECK(PP::Same(PP::LiveFrame(live, start, 1000, read, &line), start));
    CHECK(reads == 1);
    CHECK(line.empty());
    // within half a second: not read again
    file = "0";
    CHECK(PP::LiveFrame(live, start, 1499, read, &line).On());
    CHECK(reads == 1);
    // then read: switched off, said once
    CHECK_FALSE(PP::LiveFrame(live, start, 1500, read, &line).On());
    CHECK(reads == 2);
    CHECK(line == "switches now scope off, write 1, world 0, after 0, rest 0 (the test round's file "
                  "LICHII_COOP_LOCAL_PIECE_POSE_FILE; the start's: scope range, write 1, world 0, after 0, rest 0)");
    line.clear();
    CHECK_FALSE(PP::LiveFrame(live, start, 2000, read, &line).On());
    CHECK(reads == 3);
    CHECK(line.empty());   // (no change: no line)
    // the measured control, then P5 too
    file = "bow write=0";
    CHECK_FALSE(PP::LiveFrame(live, start, 2500, read, &line).write);
    CHECK(line.find("scope bow, write 0, world 0, after 0, rest 0") != std::string::npos);
    line.clear();
    file = "bow after=1\n";
    const PP::Switches now = PP::LiveFrame(live, start, 3000, read, &line);
    CHECK(now.write);
    CHECK(now.after);
    CHECK_FALSE(line.empty());
    line.clear();
    // emptied, or gone: the start's again
    file = "";
    CHECK(PP::Same(PP::LiveFrame(live, start, 3500, read, &line), start));
    CHECK_FALSE(line.empty());
    line.clear();
    file = "range";
    CHECK(PP::LiveFrame(live, start, 4000, read, &line).scope == PP::Scope::range);
    file.reset();
    CHECK(PP::Same(PP::LiveFrame(live, start, 4500, read, &line), start));
    // a clock that went back reads at once; no reader at all: the start's
    file = "all";
    line.clear();
    CHECK(PP::LiveFrame(live, start, 100, read, &line).scope == PP::Scope::all);
    PP::Live bare;
    CHECK(PP::Same(PP::LiveFrame(bare, start, 5, {}, nullptr), start));
    // the very first frame takes the START's switches and reads at once, however early the clock is
    const PP::Switches off = PP::Switches::From("0", "1", nullptr, "1");
    PP::Live early;
    file.reset();
    CHECK(PP::Same(PP::LiveFrame(early, off, 5, read, nullptr), off));
    PP::Live early_file;
    file = "range";
    reads = 0;
    CHECK(PP::LiveFrame(early_file, off, 5, read, nullptr).scope == PP::Scope::range);
    CHECK(reads == 1);
    // the lines about changes are capped; the switches still follow the file
    PP::Live flap;
    std::uint64_t t = 0;
    unsigned said = 0;
    for (int i = 0; i < 300; ++i) {
        file = (i % 2 == 0) ? "0" : "bow";
        std::string l;
        const bool on = PP::LiveFrame(flap, start, t += PP::kFileMs, read, &l).On();
        CHECK(on == (i % 2 != 0));
        if (!l.empty()) ++said;
    }
    CHECK(said == PP::kMostSwitchLines);
}

TEST_CASE("piece pose: wrap 22 asks the book only when the switch is on at the start or a test file is named") {
    const PP::Switches on = PP::Switches::From(nullptr, nullptr, nullptr), off = PP::Switches::From("0", nullptr, nullptr);
    CHECK(PP::UpdateAsks(on, false));
    CHECK(PP::UpdateAsks(on, true));
    CHECK_FALSE(PP::UpdateAsks(off, false));   // (RC2 as it is: not even the book's first test)
    CHECK(PP::UpdateAsks(off, true));          // (a test round may switch it on later)
}

TEST_CASE("piece pose: the calc thread's frames and switch changes against the update on another thread") {
    FakeGuest g;   // (only the update's thread touches the game's memory, as in the game)
    PP::Book book;
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    Pose(g, src, 0.5f, 0x02);
    Pose(g, copy, 0.9f, 0x07);
    BowWorld(g, src, {1, 2, 3}, 0.0f);
    BowWorld(g, copy, {3, 1, 2}, 0.5f);
    const std::uint64_t copy_local = copy.local, src_local = src.local, src_world = src.world;
    std::vector<PP::Local> rest(10);   // (P6's rest pose: her Player's bow as it is now, read before the threads start)
    REQUIRE(g.Read(src.local, rest.data(), rest.size() * sizeof(PP::Local)));
    std::atomic<bool> stop{false};
    std::thread calc([&] {
        for (unsigned i = 0; !stop.load(); ++i) {
            // (paired, watch only, with the after shape, P6's rest pose, unpaired: what a test round's file can ask for)
            if (i % 7 == 3) {
                book.Frame({});
            } else {
                PP::Pair p{copy_local, src_local, 10, {4, 8, 5, 9}, src_world, i % 5 == 0, i % 3 != 0};
                if (i % 4 == 1) p.rest_now = true, p.rest = rest;
                book.Frame({p});
            }
            (void)book.SeenOf(copy_local);   // (the calc thread's read of what the update saw)
        }
    });
    const PP::Read read = g.R();
    const PP::Write write = g.W();
    for (int i = 0; i < 20000; ++i) {
        book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, read, write);
        book.InUpdate(copy.object, copy.local, copy.world, 0, 10, true, read, write);
    }
    stop.store(true);
    calc.join();
    // whatever the order was: the Root never written, every entry still a number
    CHECK(LocalOf(g, copy, 0).rows[0] == 0.9f);
    for (std::size_t b = 0; b < kBowBones.size(); ++b) CHECK(PP::Finite(LocalOf(g, copy, b)));
    std::vector<M4> w(10);
    REQUIRE(g.Read(copy.world, w.data(), w.size() * sizeof(M4)));
    CHECK(PP::PlaceOf(w[0]) == V3{3, 1, 2});
    for (const M4& m : w) CHECK(CoopLocalHeld::Finite(m));
}

// ------------------------------------------------------------------- P6: the bow's own rest pose while she does not aim

TEST_CASE("piece pose: P6, the bow's rest pose, is off unless asked for, with its file words and its text") {
    const PP::Switches d = PP::Switches::From(nullptr, nullptr, nullptr);
    CHECK_FALSE(d.rest);
    CHECK(PP::Switches::From(nullptr, nullptr, nullptr, nullptr, "1").rest);
    for (const char* w : {"0", "on", "", "true", "11"}) CHECK_FALSE(PP::Switches::From(nullptr, nullptr, nullptr, nullptr, w).rest);
    CHECK(PP::Switches::From("0", nullptr, nullptr, nullptr, "1").scope == PP::Scope::off);   // (off is off)
    const PP::Switches on = PP::WithWords(d, "rest=1");
    CHECK(on.rest);
    CHECK(on.write);
    CHECK_FALSE(PP::Same(on, d));
    CHECK_FALSE(PP::WithWords(on, "rest=0").rest);
    CHECK(PP::WithWords(on, "rest=2 rest rest=").rest);   // (unknown words: skipped)
    CHECK(PP::Text(on) == "scope range, write 1, world 0, after 0, rest 1");
    PP::Live live;
    std::string line;
    const PP::Switches got = PP::LiveFrame(live, d, 1000, [] { return std::optional<std::string>("bow rest=1\n"); }, &line);
    CHECK(got.rest);
    CHECK(line.starts_with("switches now scope bow, write 1, world 0, after 0, rest 1 (the test round's file"));
}

TEST_CASE("piece pose: P6 looks only while she is known not to aim, takes only a straight bow, and writes only then") {
    using PP::LearnDue;
    const std::optional<bool> no = false, yes = true, unknown = std::nullopt;
    CHECK(LearnDue(true, false, no, std::nullopt, 1000));          // (never looked: at once)
    CHECK(LearnDue(false, true, no, std::nullopt, 1000));          // (the probe alone looks too: the round's lines)
    CHECK_FALSE(LearnDue(false, false, no, std::nullopt, 1000));   // (neither: no read at all)
    CHECK_FALSE(LearnDue(true, true, yes, std::nullopt, 1000));    // (she aims)
    CHECK_FALSE(LearnDue(true, true, unknown, std::nullopt, 1000));   // (not known)
    CHECK_FALSE(LearnDue(true, false, no, std::uint64_t{900}, 1000));   // (looked 100 ms ago)
    CHECK(LearnDue(true, false, no, std::uint64_t{750}, 1000));         // (250 ms ago)
    CHECK(LearnDue(true, false, no, std::uint64_t{5000}, 1000));        // (a clock that went back)
    CHECK(PP::Straight(0.0f));
    CHECK(PP::Straight(PP::kRestPull));
    CHECK_FALSE(PP::Straight(PP::kRestPull + 0.001f));
    CHECK_FALSE(PP::Straight(0.5f));
    CHECK_FALSE(PP::Straight(-1.0f));   // (not measured)
    CHECK_FALSE(PP::Straight(std::nanf("")));
    CHECK(PP::RestNow(true, true, no, 10, 10));
    CHECK_FALSE(PP::RestNow(false, true, no, 10, 10));     // (P6 off: the default)
    CHECK_FALSE(PP::RestNow(true, false, no, 10, 10));     // (watch only: nothing written)
    CHECK_FALSE(PP::RestNow(true, true, yes, 10, 10));     // (she aims: her Player's pose, the string pulls)
    CHECK_FALSE(PP::RestNow(true, true, unknown, 10, 10));
    CHECK_FALSE(PP::RestNow(true, true, no, 0, 10));       // (no rest pose known)
    CHECK_FALSE(PP::RestNow(true, true, no, 9, 10));       // (a rest pose of another bone count)
    CHECK_FALSE(PP::RestNow(true, true, no, 1, 1));        // (no bone but the Root)
    std::vector<PP::Local> l(3);
    CHECK(PP::AllFinite(l));
    CHECK_FALSE(PP::AllFinite({}));
    l[2].t[1] = std::nanf("");
    CHECK_FALSE(PP::AllFinite(l));
}

TEST_CASE("piece pose: P6 in the update puts the bow's rest pose on her copy, bones 1 on, never the Root, apart from P2") {
    FakeGuest g;
    Clock c;
    PP::Book book(c.F());
    const Made src = MakeActor(g, 0x100000000, "Weapon_Range_Bow", kBowBones);
    const Made copy = MakeActor(g, 0x200000000, "Weapon_Range_Bow", kBowBones);
    const Made rest_bow = MakeActor(g, 0x300000000, "Weapon_Range_Bow", kBowBones);
    Pose(g, rest_bow, 0.25f, 0x01);   // (the rest pose, as it was learned)
    Pose(g, src, 0.7f, 0x02);         // her Player's bow: stuck in its aim pose
    Pose(g, copy, 0.9f, 0x07);
    std::vector<PP::Local> rest(10);
    REQUIRE(g.Read(rest_bow.local, rest.data(), rest.size() * sizeof(PP::Local)));
    const PP::Local root_before = LocalOf(g, copy, 0);
    PP::Pair p{copy.local, src.local, 10, {4, 8, 5, 9}};
    p.rest_now = true;
    p.rest = rest;
    book.Frame({p});
    CHECK(book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W()));
    for (std::size_t b = 1; b < kBowBones.size(); ++b) CHECK(SamePose(g, copy, rest_bow, b));
    const PP::Local root_after = LocalOf(g, copy, 0);
    CHECK(std::memcmp(&root_before, &root_after, sizeof root_before) == 0);   // (the Root: its own)
    PP::Seen seen = *book.SeenOf(copy.local);
    CHECK(seen.rested == 1);
    CHECK(seen.rest_changed == 1);
    CHECK(seen.writes == 0);   // (P2's own count stays P2's)
    CHECK(seen.changed == 0);
    REQUIRE(seen.mids);        // (the cause is still measured on her Player's bow)
    CHECK(seen.src_mid[0] == doctest::Approx(0.7f * 5));
    CHECK(seen.own_mid[0] == doctest::Approx(0.9f * 5));
    // again: already at the rest pose, so its changed count stands still
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    seen = *book.SeenOf(copy.local);
    CHECK(seen.rested == 2);
    CHECK(seen.rest_changed == 1);
    // the update's own range: bones 3 to 5 only
    Pose(g, copy, 0.9f, 0x07);
    book.InUpdate(copy.object, copy.local, copy.world, 3, 6, false, g.R(), g.W());
    CHECK_FALSE(SamePose(g, copy, rest_bow, 2));
    CHECK(SamePose(g, copy, rest_bow, 3));
    CHECK(SamePose(g, copy, rest_bow, 5));
    CHECK_FALSE(SamePose(g, copy, rest_bow, 6));
    // she aims (the calc thread's next frame has no rest_now): her Player's pose again (P2), the string pulled
    p.rest_now = false;
    book.Frame({p});
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    for (std::size_t b = 1; b < kBowBones.size(); ++b) CHECK(SamePose(g, copy, src, b));
    CHECK(book.SeenOf(copy.local)->writes == 1);
    CHECK(book.SeenOf(copy.local)->rested == 3);
    // watch only (the control) with rest_now: nothing is written at all
    p.rest_now = true;
    p.write = false;
    book.Frame({p});
    Pose(g, copy, 0.9f, 0x07);
    const unsigned w0 = g.writes;
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    CHECK(g.writes == w0);
    CHECK(book.SeenOf(copy.local)->watched == 1);
    CHECK(book.SeenOf(copy.local)->rested == 3);
    // a rest pose of another bone count is never used: her Player's pose (P2)
    p.write = true;
    p.rest.resize(9);
    book.Frame({p});
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    for (std::size_t b = 1; b < kBowBones.size(); ++b) CHECK(SamePose(g, copy, src, b));
    CHECK(book.SeenOf(copy.local)->writes == 2);
    CHECK(book.SeenOf(copy.local)->rested == 3);
    // a rest entry that is not a number leaves that bone as it was; the others take the rest pose
    p.rest = rest;
    p.rest[4].t[0] = std::nanf("");
    book.Frame({p});
    Pose(g, copy, 0.9f, 0x07);
    book.InUpdate(copy.object, copy.local, copy.world, 0, 10, false, g.R(), g.W());
    CHECK(LocalOf(g, copy, 4).t[0] == doctest::Approx(0.9f * 4));
    CHECK(SamePose(g, copy, rest_bow, 5));
    CHECK(book.SeenOf(copy.local)->rested == 4);
}

TEST_CASE("piece pose: P6 on the calc thread learns her Player's straight bow while she does not aim, then rests her copy") {
    Scene s;   // her Player's bow straight (pull 0, locals 0.5), her copy drawn
    const PP::Switches sw = PP::Switches::From(nullptr, nullptr, "1", nullptr, "1");   // (P6 and the probe)
    std::optional<bool> aim = false;
    const PP::AimingFn aiming = [&aim](int player) { return player == 2 ? aim : std::nullopt; };
    const std::string key = "Weapon_Range_Bow#10";
    s.Frame(sw, {}, {}, aiming);
    REQUIRE(s.st.rest.count(key) == 1);   // (learned: she does not aim, her Player's bow is straight)
    CHECK(s.Update());
    for (std::size_t b = 1; b < kBowBones.size(); ++b) CHECK(SamePose(s.g, s.copy, s.src, b));
    CHECK(s.Seen().rested == 1);
    CHECK(s.Seen().writes == 0);
    // she aims with an empty quiver: her Player's bow is drawn, and while she aims her copy takes its pose (P2)
    aim = true;
    Pose(s.g, s.src, 0.7f, 0x02);
    BowWorld(s.g, s.src, {1, 2, 3}, 0.5f);
    s.c.ms += 300;
    s.Frame(sw, {}, {}, aiming);
    s.Update();
    for (std::size_t b = 1; b < kBowBones.size(); ++b) CHECK(SamePose(s.g, s.copy, s.src, b));
    CHECK(s.Seen().writes == 1);
    // she lowers the bow and her Player's bow STAYS drawn (B061): never taken as a rest pose; her copy rests
    aim = false;
    s.c.ms += 300;
    s.Frame(sw, {}, {}, aiming);
    s.Update();
    CHECK(LocalOf(s.g, s.copy, 5).t[0] == doctest::Approx(0.5f * 5));   // (the rest pose seen before, not the drawn 0.7)
    CHECK_FALSE(SamePose(s.g, s.copy, s.src, 5));
    CHECK(s.st.rest[key][5].t[0] == doctest::Approx(0.5f * 5));
    CHECK(s.Seen().rested == 2);
    CHECK(s.Seen().rest_changed == 2);
    s.c.ms += 300;
    s.Frame(sw, {}, {}, aiming);
    CHECK(s.Said("scope range, a string, the bow's own rest pose while she does not aim (P6))"));
    CHECK(s.Said("takes the bow's rest pose in the game's skeleton update (P6)"));
    CHECK(s.Said("her copy takes the bow's own rest pose (P6;"));
    CHECK(s.Said("; rest on writes 2 (changed 2) learned 1 aiming 0 (our write, not proof)"));
    CHECK(s.Said("; rest on writes 0 (changed 0) learned 1 aiming 0 (our write, not proof)"));   // (the first frame's line)
    // a new pairing (the bow put away and out again, her Player's bow still drawn) keeps the rest pose: the bow's, by model
    s.Frame(sw, {s.Seat(true, false)}, {}, aiming);
    CHECK(s.book.Size() == 0);
    Pose(s.g, s.copy, 0.9f, 0x07);   // (her copy's own values meanwhile)
    s.c.ms += 300;
    s.Frame(sw, {}, {}, aiming);
    REQUIRE(s.book.Size() == 1);
    CHECK(s.Seen().rested == 0);   // (a new pairing: new counts)
    s.Update();
    CHECK(LocalOf(s.g, s.copy, 5).t[0] == doctest::Approx(0.5f * 5));   // (neither her copy's 0.9 nor the drawn 0.7)
    CHECK(s.Seen().rested == 1);
    {   // not known whether she aims (rc2ui-aim off, outside split): nothing learned, nothing rested, P2 as before
        Scene t;
        const PP::AimingFn none = [](int) { return std::optional<bool>(); };
        t.Frame(sw, {}, {}, none);
        CHECK(t.st.rest.empty());
        t.Update();
        CHECK(t.Seen().rested == 0);
        CHECK(t.Seen().writes == 1);
        t.c.ms += 300;
        t.Frame(sw, {}, {}, none);
        CHECK(t.Said("learned 0 aiming - (our write, not proof)"));
        Scene u;   // (no function at all: the same)
        u.Frame(sw);
        CHECK(u.st.rest.empty());
        u.Update();
        CHECK(u.Seen().rested == 0);
    }
    const PP::AimingFn not_aiming = [](int) { return std::optional<bool>(false); };
    {   // P6 off (the default) with the probe: learned (the round's lines say so), never written
        Scene t;
        t.Frame(PP::Switches::From(nullptr, nullptr, "1"), {}, {}, not_aiming);
        CHECK(t.st.rest.count(key) == 1);
        t.Update();
        CHECK(t.Seen().rested == 0);
        CHECK(t.Seen().writes == 1);
        CHECK_FALSE(t.Said("; rest "));   // (P6 off and never acted: no P6 part in the line)
    }
    {   // neither P6 nor the probe: nothing read for it, nothing learned
        Scene t;
        t.Frame(PP::Switches{}, {}, {}, not_aiming);
        CHECK(t.st.rest.empty());
    }
    {   // her Player's bow drawn from the start (taken out by aiming): nothing to learn, nothing rested
        Scene t;
        BowWorld(t.g, t.src, {1, 2, 3}, 0.5f);
        t.Frame(sw, {}, {}, not_aiming);
        CHECK(t.st.rest.empty());
        t.Update();
        CHECK(t.Seen().rested == 0);
        t.c.ms += 300;
        t.Frame(sw, {}, {}, not_aiming);
        CHECK(t.Said("learned 0 aiming 0"));
    }
    {   // a pose of her Player's bow with a bone that is not a number (read half-way) is never taken
        Scene t;
        PP::Local bad = LocalOf(t.g, t.src, 6);
        bad.rows[0] = std::nanf("");
        t.g.Put(t.src.local + PP::kLocalStride * 6, bad);
        t.Frame(sw, {}, {}, not_aiming);
        CHECK(t.st.rest.empty());
        t.Update();
        CHECK(t.Seen().rested == 0);
        Pose(t.g, t.src, 0.5f);   // (read whole again, 250 ms later: taken)
        t.c.ms += 250;
        t.Frame(sw, {}, {}, not_aiming);
        CHECK(t.st.rest.count(key) == 1);
        t.c.ms += 100;   // (and not looked at again before 250 ms have passed)
        Pose(t.g, t.src, 0.6f);
        t.Frame(sw, {}, {}, not_aiming);
        CHECK(t.st.rest[key][5].t[0] == doctest::Approx(0.5f * 5));
        t.c.ms += 150;
        t.Frame(sw, {}, {}, not_aiming);
        CHECK(t.st.rest[key][5].t[0] == doctest::Approx(0.6f * 5));   // (a newer straight pose replaces it)
    }
    {   // watch only (the control) with P6 on: the rest pose is learned, nothing is written
        Scene t;
        PP::Switches watch = sw;
        watch.write = false;
        t.Frame(watch, {}, {}, not_aiming);
        CHECK(t.st.rest.count(key) == 1);
        const unsigned w0 = t.g.writes;
        t.Update();
        CHECK(t.g.writes == w0);
        CHECK(t.Seen().watched == 1);
        CHECK(t.Seen().rested == 0);
    }
    {   // a piece without the string's bones (the kid's slingshot band) is never rested, whatever the scope
        Scene t("Weapon_Range_SlingShot");
        for (std::size_t i : {4, 5, 8, 9}) REQUIRE(t.g.Write(t.copy.actor + 0xa000 + 0x40 * i + 2, "BandBone__", 10));
        t.Frame(PP::Switches::From("range", nullptr, "1", nullptr, "1"), {}, {}, not_aiming);
        REQUIRE(t.book.Size() == 1);
        t.Update();
        CHECK(t.Seen().rested == 0);
        CHECK(t.Seen().writes == 1);
        CHECK(t.st.rest.empty());
        CHECK(t.st.learn_ms.empty());   // (not even looked at: no read of her Player's piece for P6)
        CHECK_FALSE(t.Said("(P6)"));
    }
}

TEST_CASE("piece pose: the probe line's P6 part, its writes, whether a rest pose is known and whether she aims") {
    PP::ProbeIn in;
    in.player = 2;
    in.piece = "Weapon_Range_Bow";
    in.slot = 3;
    in.her = 0.01f;
    in.src = 0.6f;
    CHECK(PP::ProbeLine(in).find("; rest") == std::string::npos);   // (P6 off and never acted)
    in.rest_on = true;
    in.learned = true;
    in.aiming = 0;
    in.seen.rested = 30;
    in.seen.rest_changed = 29;
    // (tools/b061-verdict.py reads this part: its self-test holds the same text)
    CHECK(PP::ProbeLine(in) == "coop: piece pose: P2 'Weapon_Range_Bow' slot 3 pull her 0.010 src 0.600 from update (the "
                               "game's build); update writes 0 (changed 0) readbacks 0 refused 0; rest on writes 30 (changed "
                               "29) learned 1 aiming 0 (our write, not proof)");
    in.aiming = 1;
    in.learned = false;
    CHECK(PP::ProbeLine(in).ends_with("; rest on writes 30 (changed 29) learned 0 aiming 1 (our write, not proof)"));
    in.aiming = -1;
    in.rest_on = false;   // (switched off, after it acted: its counts are still said)
    CHECK(PP::ProbeLine(in).ends_with("; rest off writes 30 (changed 29) learned 0 aiming - (our write, not proof)"));
    in.piece = std::string(64, 'W');   // (the longest names and numbers still fit)
    in.seen.watched = 18446744073709551615ull;
    in.seen.would = 1;
    in.seen.rested = in.seen.rest_changed = 18446744073709551615ull;
    CHECK(PP::ProbeLine(in).ends_with("(changed 18446744073709551615) learned 0 aiming - (our write, not proof)"));
    CHECK(PP::ProbeLine(in).find("; watch only: 18446744073709551615 updates seen, 1 would have changed it; rest off") !=
          std::string::npos);
}

TEST_CASE("piece pose: the words file's reader, a file that is not there and one that is") {
    CHECK_FALSE(PP::ReadWordsFile("/nonexistent-dir-of-piece-pose/none.txt").has_value());
    CHECK_FALSE(PP::ReadWordsFile("").has_value());
#ifdef __linux__
    const auto text = PP::ReadWordsFile("/proc/self/cmdline");   // (a file that is always there: at most 96 bytes of it)
    REQUIRE(text.has_value());
    CHECK(text->size() <= 96);
    CHECK_FALSE(text->empty());
#endif
}

TEST_CASE("piece pose: a test round's file switches the write off, watch only and on again in the running game") {
    Scene s;
    const PP::Switches start = PP::Switches::From(nullptr, nullptr, "1");
    PP::Live live;
    std::optional<std::string> file = "";   // (the round's empty file at the start)
    const auto read = [&] { return file; };
    const auto frame = [&](std::uint64_t ms) {
        s.c.ms += ms;
        PP::CaveFrameLive(start, live, read, s.book, s.st, s.g, {s.Seat()}, {s.player.actor}, s.c.ms,
                          [&s](const std::string& l) { s.lines.push_back(l); });
    };
    const auto update = [&] {
        Pose(s.g, s.copy, 0.9f, 0x07);   // (something leaves the drawn values on her copy every frame)
        s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, false, s.g.R(), s.g.W());
        const bool posed = SamePose(s.g, s.copy, s.src, 5);
        BowWorld(s.g, s.copy, {1.05f, 2, 3}, posed ? 0.0f : 0.5f);   // (the game builds what the locals say)
        s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, true, s.g.R(), s.g.W());
        return posed;
    };
    // the start's switches: paired, the update poses her copy
    frame(16);
    REQUIRE(s.book.Size() == 1);
    CHECK(update());
    CHECK_FALSE(s.Said("switches now"));
    // the file says 0: said, the book emptied in the same frame, the update leaves her copy alone, no probe line
    file = "0";
    frame(PP::kFileMs);
    CHECK(s.Said("coop: puppet: piece pose: switches now scope off, write 1, world 0, after 0, rest 0 (the test round's file"));
    CHECK(s.book.Size() == 0);
    Pose(s.g, s.copy, 0.9f, 0x07);
    const unsigned writes = s.g.writes;
    CHECK_FALSE(s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, false, s.g.R(), s.g.W()));
    CHECK_FALSE(s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, true, s.g.R(), s.g.W()));
    CHECK(s.g.writes == writes);
    CHECK_FALSE(SamePose(s.g, s.copy, s.src, 5));
    const std::size_t n = s.lines.size();
    for (int f = 0; f < 60; ++f) frame(16);
    CHECK(s.lines.size() == n);   // (off: no line at all)
    // the measured control: paired again, the probe goes on, nothing written, the copy stays drawn
    file = "bow write=0";
    frame(PP::kFileMs);
    CHECK(s.Said("switches now scope bow, write 0, world 0, after 0, rest 0"));
    REQUIRE(s.book.Size() == 1);
    for (int f = 0; f < 40; ++f) {
        CHECK_FALSE(update());
        frame(16);
    }
    CHECK(s.Said("pull her 0.500 src 0.000 from update (the game's build); update writes 0 (changed 0)"));
    CHECK(s.Said("; watch only: "));
    // the write on again: her copy takes her Player's pose, the same pair's counts go on
    file = "bow";
    frame(PP::kFileMs);
    for (int f = 0; f < 40; ++f) {
        CHECK(update());
        frame(16);
    }
    {
        std::string last;
        for (const std::string& l : s.lines)
            if (l.rfind("coop: piece pose: ", 0) == 0) last = l;
        CHECK(last.find("pull her 0.000 src 0.000 from update (the game's build); update writes ") != std::string::npos);
        CHECK(last.find("update writes 0 ") == std::string::npos);
        CHECK(last.ends_with("; watch only: 40 updates seen, 40 would have changed it"));   // (the control's counts stay)
    }
    CHECK(SamePose(s.g, s.copy, s.src, 5));
    // P5 and P4 by the file: the pair carries the after shape; the fallback acts when no update comes for a second
    file = "bow after=1 world=1";
    frame(PP::kFileMs);
    CHECK(s.Said("switches now scope bow, write 1, world 1, after 1, rest 0"));
    BowWorld(s.g, s.copy, {1.05f, 2, 3}, 0.5f);
    s.book.InUpdate(s.copy.object, s.copy.local, s.copy.world, 0, 10, true, s.g.R(), s.g.W());
    std::vector<M4> w(10);
    REQUIRE(s.g.Read(s.copy.world, w.data(), w.size() * sizeof(M4)));
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == doctest::Approx(0.0f));   // (P5 shaped it)
    BowWorld(s.g, s.copy, {1.05f, 2, 3}, 0.5f);
    frame(PP::kUpdateWaitMs + 1);   // (no update for a second: P4)
    CHECK(s.Said("her Player's piece's shape put on its world matrices instead"));
    REQUIRE(s.g.Read(s.copy.world, w.data(), w.size() * sizeof(M4)));
    CHECK(PP::PullOf(w, {4, 8, 5, 9}) == doctest::Approx(0.0f).epsilon(1e-5));
    // the file emptied: the start's switches again (default scope range, no world, no after)
    file = "";
    frame(PP::kFileMs);
    CHECK(s.Said("switches now scope bow, write 1, world 0, after 0, rest 0 ("));
    std::size_t back = 0;
    for (const std::string& l : s.lines)
        if (l.find("switches now scope range, write 1, world 0, after 0, rest 0 (") != std::string::npos) ++back;
    CHECK(back == 1);   // (restored to start's default range scope)
}

TEST_CASE("piece pose: the default range scope pairs the kid's slingshot, and bow scope leaves it alone") {
    Scene s("Weapon_Range_SlingShot");
    const PP::Switches start = PP::Switches::From("bow", nullptr, nullptr);
    PP::Live live;
    std::optional<std::string> file;
    const auto read = [&] { return file; };
    const auto frame = [&] {
        s.c.ms += PP::kFileMs;
        PP::CaveFrameLive(start, live, read, s.book, s.st, s.g, {s.Seat()}, {s.player.actor}, s.c.ms,
                          [&s](const std::string& l) { s.lines.push_back(l); });
    };
    frame();
    CHECK(s.book.Size() == 0);   // (explicit bow scope skips slingshot)
    file = "range";
    frame();
    CHECK(s.book.Size() == 1);
    CHECK(s.Said("player 2's 'Weapon_Range_SlingShot' (slot 3) paired with her Player's"));
    file.reset();
    frame();
    CHECK(s.book.Size() == 0);
}

TEST_CASE("piece pose: the once-lines are capped by the minute, not for the whole session") {
    Scene s;
    const PP::Switches sw = PP::Switches::From(nullptr, nullptr, nullptr);
    const auto count = [&] {
        std::size_t n = 0;
        for (const std::string& l : s.lines)
            if (l.find("paired with her Player's") != std::string::npos) ++n;
        return n;
    };
    // the bow taken out and put away again and again within one minute: a `paired` line each time, up to the cap
    for (unsigned i = 0; i < PP::kMostLines + 30; ++i) {
        s.c.ms += 100;
        s.Frame(sw);                                        // (out: paired anew)
        s.c.ms += 100;
        s.Frame(sw, {s.Seat(true, false)});                 // (hidden: forgotten)
    }
    CHECK(count() == PP::kMostLines);
    // a minute later the lines come again
    s.c.ms += PP::kLinesMs;
    s.Frame(sw);
    CHECK(count() == PP::kMostLines + 1);
}

}  // namespace
