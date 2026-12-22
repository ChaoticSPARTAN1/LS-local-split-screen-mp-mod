// Credit: ChaoticSPARTAN1.
// Tests for the fairy's fix round 3 (after rounds fx1 and fx2r, 2026-11-20): the arrow drawn over her target (not at
// the top edge of her part), her lock on a person kept while Z is held and a new press that takes something, the
// game's cursor read at both of its places, and the Navi watch's own proof that Navi goes to player 1's target (the
// thing he faces). Each with its off-switch. Numbers of rounds fx1 / fx2r are used where it failed.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_fairy_aim.h"
#include "coop_local_fairy_flight.h"
#include "coop_local_fairy_sense.h"

namespace {

using namespace CoopLocalFairyFlight;
using CoopLocalFairy::Numbers;
using CoopLocalFairySense::NaviFrame;
using CoopLocalFairySense::NaviWatch;
using CoopLocalFairySense::View;
using CoopPuppet::Input;
using CoopPuppet::Show;
using CoopPuppet::Target;

constexpr Numbers kLocal{20, 3};

Candidate Thing(std::uint64_t id, Vec3 at, std::string name) {
    Candidate c;
    c.id = id;
    c.at = at;
    c.kind = KindOf(name);
    c.name = std::move(name);
    return c;
}
Target At(std::uint8_t number, Vec3 at) {
    Target t;
    t.number = number;
    t.position = at;
    t.child = true;
    t.show = Show::show;
    t.rotation = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // her z axis along +z
    return t;
}
Input Frame(std::vector<Target> targets) {
    Input in;
    in.main_base = 0x80000000;
    in.targets = std::move(targets);
    return in;
}
Target Shoulder(const Target& owner) {
    Target f = owner;
    f.position = {owner.position[0] + 0.35f, owner.position[1] + 1.05f, owner.position[2] - 0.25f};
    return f;
}
bool Has(const std::vector<std::string>& lines, const std::string& part) {
    for (const std::string& l : lines) {
        if (l.find(part) != std::string::npos) return true;
    }
    return false;
}
LockSettings Round3() {
    LockSettings s;
    s.miss_looks = 3;
    s.near_kept = true;
    s.pick_looks = LookPlan::kFull;
    return s;
}
// Round fx2r's Market: player 2 at (0, 102.1, 63.2) facing -z, the soldier 2.1 m in front of her.
const Vec3 kHer{0.0f, 102.1f, 63.2f};
const Vec3 kFacing{0.0f, 0.0f, -1.0f};
Candidate Soldier() { return Thing(0x105138e6d8, {0.1f, 102.1f, 61.1f}, "Npc_Hylia_Soldier_008_Child"); }
// The crowd: `n` people 6 to 15 m round her (none of them in front of her within the near circle).
std::vector<Candidate> Crowd(int n) {
    std::vector<Candidate> out;
    for (int i = 0; i < n; ++i) {
        const float a = static_cast<float>(i) * 0.7f, r = 6.0f + static_cast<float>(i % 10);
        out.push_back(Thing(0x2000 + static_cast<std::uint64_t>(i), {kHer[0] + r * std::sin(a), kHer[1], kHer[2] + r * std::cos(a)},
                            "Npc_Hylia_Crowd_" + std::to_string(i)));
    }
    return out;
}

}  // namespace

TEST_CASE("local fairy fix 3, the switches: each fix has its own off, and the defaults are on") {
    const Switches on = Switches::Parse("", "", "1").Parse3("", "", "");
    CHECK(on.hold);
    CHECK(on.repick);
    CHECK(on.probe_p1);
    const Switches off = Switches::Parse("", "", "1").Parse3("old", "0", "0");
    CHECK_FALSE(off.hold);
    CHECK_FALSE(off.repick);
    CHECK_FALSE(off.probe_p1);
    CHECK_FALSE(Switches::Parse("", "", "1").Parse3("0", "", "").hold);
    // The player-1 probe is the probe's: without LICHII_COOP_LOCAL_FAIRY_PROBE it never runs.
    CHECK_FALSE(Switches::Parse("", "", "").Parse3("", "", "").probe_p1);
    // The arrow's anchor: on with the marker kept in her part, "old" off, and nothing with the old strict marker.
    using CoopLocalFairyAim::Switches;
    CHECK(Switches::Parse(true, true, "", "", "", "").anchor);
    CHECK_FALSE(Switches::Parse(true, true, "", "", "", "", "", "old").anchor);
    CHECK_FALSE(Switches::Parse(true, true, "", "", "strict", "").anchor);
    CHECK_FALSE(Switches::Parse(true, true, "", "", "0", "").anchor);
    CHECK_FALSE(Switches::Parse(false, true, "", "", "", "").anchor);   // (the master switch off: nothing)
}

TEST_CASE("local fairy fix 3, a look keeps the nearest things and her held target, not the first 64 in the list") {
    // Round fx2r: 70 people round her in the actor list BEFORE the soldier in front of her.
    std::vector<Candidate> seen = Crowd(70);
    seen.push_back(Soldier());
    const Candidate far_held = Thing(0x3000, {kHer[0] + 15.5f, kHer[1], kHer[2]}, "Enemy_Far");
    seen.push_back(far_held);
    std::vector<Candidate> first64(seen.begin(), seen.begin() + 64);   // what fix round 2's look kept
    CHECK(std::none_of(first64.begin(), first64.end(), [](const Candidate& c) { return c.id == Soldier().id; }));
    std::vector<Candidate> kept = seen;
    CHECK(KeepNearest(kept, kHer, 64, far_held.id) == seen.size());
    CHECK(kept.size() == 64);
    CHECK(std::any_of(kept.begin(), kept.end(), [](const Candidate& c) { return c.id == Soldier().id; }));
    CHECK(std::any_of(kept.begin(), kept.end(), [&](const Candidate& c) { return c.id == far_held.id; }));
    // Without a held target the farthest goes.
    kept = seen;
    KeepNearest(kept, kHer, 64);
    CHECK(std::none_of(kept.begin(), kept.end(), [&](const Candidate& c) { return c.id == far_held.id; }));
    // A short list is not touched (its order neither).
    std::vector<Candidate> few = Crowd(5);
    const std::vector<Candidate> same = few;
    CHECK(KeepNearest(few, kHer, 64, 0x2002) == 5);
    REQUIRE(few.size() == same.size());
    for (std::size_t i = 0; i < few.size(); ++i) CHECK(few[i].id == same[i].id);
    // A place that is not a number goes last and never takes a nearer thing's room.
    std::vector<Candidate> nan = Crowd(64);
    nan.insert(nan.begin(), Thing(0x4000, {NAN, 0, 0}, "Npc_Nan"));
    nan.push_back(Soldier());
    KeepNearest(nan, kHer, 64);
    CHECK(std::none_of(nan.begin(), nan.end(), [](const Candidate& c) { return c.id == 0x4000; }));
    CHECK(std::any_of(nan.begin(), nan.end(), [](const Candidate& c) { return c.id == Soldier().id; }));
}

TEST_CASE("local fairy fix 3, the lock on a person: kept through a list without it, let go only when it is really gone") {
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen = {Soldier()};
    // Fix round 2's rule (the struct's defaults): one list without him and he is let go (round fx2r: after 17 and
    // 6 frames).
    Lock old;
    REQUIRE(old.Step(scan, kHer, kFacing).has_value());
    ++scan.serial;
    scan.seen = Crowd(3);
    CHECK_FALSE(old.Step(scan, kHer, kFacing).has_value());
    CHECK(old.let_go() == Lock::LetGo::missing);
    // Round 3: kept through three lists without him; a list with him again keeps him and starts the count anew.
    Lock lock(Round3());
    scan.serial = 10;
    scan.presses = 2;
    scan.seen = {Soldier()};
    lock.Step(scan, kHer, kFacing);   // (the press)
    ++scan.serial;
    REQUIRE(lock.Step(scan, kHer, kFacing).has_value());
    for (int i = 0; i < 3; ++i) {
        ++scan.serial;
        scan.seen = Crowd(3);
        REQUIRE(lock.Step(scan, kHer, kFacing).has_value());
        CHECK(lock.Step(scan, kHer, kFacing)->id == Soldier().id);
    }
    ++scan.serial;
    scan.seen = {Soldier()};
    REQUIRE(lock.Step(scan, kHer, kFacing).has_value());
    for (int i = 0; i < 3; ++i) {
        ++scan.serial;
        scan.seen.clear();
        CHECK(lock.Step(scan, kHer, kFacing).has_value());
    }
    // The fourth list in a row without him: he is gone (beaten, unloaded), and the lock says why.
    ++scan.serial;
    CHECK_FALSE(lock.Step(scan, kHer, kFacing).has_value());
    CHECK(lock.let_go() == Lock::LetGo::missing);
    // His address another thing's now (far from where he was): let go at once, as before.
    Lock moved(Round3());
    scan.presses = 3;
    scan.seen = {Soldier()};
    moved.Step(scan, kHer, kFacing);
    ++scan.serial;
    REQUIRE(moved.Step(scan, kHer, kFacing).has_value());
    ++scan.serial;
    Candidate other = Soldier();
    other.at = {9.0f, 102.1f, 61.1f};
    scan.seen = {other};
    CHECK_FALSE(moved.Step(scan, kHer, kFacing).has_value());
    CHECK(moved.let_go() == Lock::LetGo::moved);
    // Z let go: no reason given (it is not a break).
    scan.z = false;
    ++scan.serial;
    moved.Step(scan, kHer, kFacing);
    CHECK(moved.let_go() == Lock::LetGo::none);
}

TEST_CASE("local fairy fix 3, a person right by her is not let go because her camera does not show him yet") {
    // She faces away from her camera (round fx2r's face step): the soldier 2.1 m in front of her is not in her
    // picture. Fix round 2 let him go after twelve looks out of it; round 3 keeps a target within the near circle.
    bool in_picture = false;
    const InView view = [&in_picture](const Vec3&) { return in_picture; };
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen = {Soldier()};
    LockSettings old_settings;
    Lock old(old_settings), lock(Round3());
    old.Step(scan, kHer, kFacing, view);
    lock.Step(scan, kHer, kFacing, view);
    ++scan.serial;
    REQUIRE(old.Step(scan, kHer, kFacing, view).has_value());
    REQUIRE(lock.Step(scan, kHer, kFacing, view).has_value());
    // (taken within the near circle, so not "by her facing": the rule of two seconds out of her picture holds)
    CHECK_FALSE(old.by_facing());
    for (int i = 0; i < LockSettings{}.unseen_looks + 2; ++i) {
        ++scan.serial;
        old.Step(scan, kHer, kFacing, view);
        CHECK(lock.Step(scan, kHer, kFacing, view).has_value());
    }
    CHECK_FALSE(old.Step(scan, kHer, kFacing, view).has_value());
    CHECK(old.let_go() == Lock::LetGo::unseen);
    // A target farther than the near circle still lets go out of her picture, round 3 or not.
    Candidate far = Soldier();
    far.at = {0.1f, 102.1f, 57.0f};
    Lock lock2(Round3());
    scan.presses = 2;
    scan.seen = {far};
    in_picture = true;
    lock2.Step(scan, kHer, kFacing, view);
    ++scan.serial;
    REQUIRE(lock2.Step(scan, kHer, kFacing, view).has_value());
    in_picture = false;
    bool gone = false;
    for (int i = 0; i < LockSettings{}.unseen_looks + 2; ++i) {
        ++scan.serial;
        gone = gone || !lock2.Step(scan, kHer, kFacing, view).has_value();
    }
    CHECK(gone);
    CHECK(lock2.let_go() == Lock::LetGo::unseen);
}

TEST_CASE("local fairy fix 3, a new press takes something: the pick is tried on the press's first lists") {
    // The press's first list came before the things round her were read (empty), the next one has the soldier.
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen.clear();
    Lock old, lock(Round3());
    CHECK_FALSE(old.Step(scan, kHer, kFacing).has_value());
    CHECK_FALSE(lock.Step(scan, kHer, kFacing).has_value());
    ++scan.serial;
    CHECK_FALSE(old.Step(scan, kHer, kFacing).has_value());   // (the press's pick was the empty list)
    CHECK_FALSE(lock.Step(scan, kHer, kFacing).has_value());
    ++scan.serial;
    scan.seen = {Soldier()};
    CHECK_FALSE(old.Step(scan, kHer, kFacing).has_value());   // fix round 2: nothing for the whole press
    REQUIRE(lock.Step(scan, kHer, kFacing).has_value());
    CHECK(lock.Step(scan, kHer, kFacing)->id == Soldier().id);
    // Only the first few lists: a thing that comes in front of her later in the same press is not taken (a Z press
    // with nothing in front is a recentre, as the game's).
    Lock late(Round3());
    Scan s2;
    s2.z = true;
    s2.presses = 1;
    s2.serial = 1;
    late.Step(s2, kHer, kFacing);
    for (int i = 0; i < LookPlan::kFull + 1; ++i) {
        ++s2.serial;
        CHECK_FALSE(late.Step(s2, kHer, kFacing).has_value());
    }
    ++s2.serial;
    s2.seen = {Soldier()};
    CHECK_FALSE(late.Step(s2, kHer, kFacing).has_value());
    // A new press (let go and pressed again) takes him.
    s2.presses = 2;
    late.Step(s2, kHer, kFacing);
    ++s2.serial;
    CHECK(late.Step(s2, kHer, kFacing).has_value());
}

TEST_CASE("local fairy fix 3, the pilot: the soldier stays her target through a list without him, and a break is said") {
    Target owner = At(20, kHer);
    owner.rotation = {-1, 0, 0, 0, 1, 0, 0, 0, -1};   // her z axis along -z
    const auto run = [&](Pilot& pilot, std::vector<std::vector<Candidate>> lists) {
        std::vector<std::string> said;
        Scan s;
        s.z = true;
        s.presses = 1;
        s.serial = 1;
        std::uint64_t now = 1000;
        for (const auto& list : lists) {
            s.seen = list;
            for (int f = 0; f < 4; ++f, now += 16) {   // (a list every four frames)
                Input puppets = Frame({owner});
                Input fairies = Frame({Shoulder(owner)});
                for (std::string& l : pilot.Fly(puppets, fairies, kLocal, [&](int) { return s; }, now)) said.push_back(std::move(l));
            }
            ++s.serial;
        }
        return said;
    };
    const std::vector<Candidate> with{Soldier()}, without = Crowd(2);
    Pilot now_(Switches::Parse("", "", "").Parse3("", "", ""));
    auto said = run(now_, {with, with, without, with, without, without, with});
    CHECK(Has(said, "flies to her Z-target, the person Npc_Hylia_Soldier_008_Child"));
    CHECK_FALSE(Has(said, "flies back"));
    Pilot old_(Switches::Parse("", "", "").Parse3("old", "0", ""));
    said = run(old_, {with, with, without, with});
    CHECK(Has(said, "flies back to her (Z let go, or her target is gone)"));
    CHECK_FALSE(Has(said, "LET GO WITH Z HELD"));   // (the old line, word for word)
    Pilot gone(Switches::Parse("", "", "").Parse3("", "", ""));
    said = run(gone, {with, with, without, without, without, without});
    CHECK(Has(said, "flies back to her (Z let go, or her target is gone): LET GO WITH Z HELD, it was not in the look"));
}

TEST_CASE("local fairy fix 3, the arrow: over her target in her part, lower over it when the point over it is above her part") {
    using namespace CoopLocalFairyAim;
    const Box hers{960, 0, 960, 1080};
    // Round fx1 (still d-2): her camera 2.5 over her feet and about 2 back, looking at her head, her framing
    // half eased in; the sign 2.8 m in front of her, half a metre higher. The point 1.6 over the sign's feet is above
    // her part: fix round 2 put the arrow at the top edge.
    const Look look{{0, 2.5, -2.07}, {0, 1.15, 0.35}};
    const Aim sign{0x1050900868, {0, 0.5f, 2.8f}, 1.6f};
    bool clamped = false;
    const auto edge = PlaceMarkIn(look, sign, hers, 45.0f, 0, &clamped);
    REQUIRE(edge.has_value());
    CHECK(clamped);
    CHECK(edge->y0 < hers.y + 20.0f);
    float lowered = 0.0f;
    const auto over = PlaceMarkOver(look, sign, hers, 45.0f, 0, &clamped, &lowered);
    REQUIRE(over.has_value());
    CHECK_FALSE(clamped);
    CHECK(lowered > 0.0f);
    CHECK(lowered <= sign.height - kAnchorLowest + 1e-3f);
    CHECK(over->y0 > edge->y0 + 4.0f);                                     // not at the top edge
    // Its tip is over the sign: straight above the sign's feet in the picture, and above them.
    const auto feet = CoopLocalFairySense::ProjectTo(look.eye, look.target, {0, 0.5, 2.8}, 960.0 / 1080.0,
                                                    45.0 * 3.14159265358979 / 180.0);
    REQUIRE(feet.has_value());
    const float tip_y = over->y0 + (over->y1 - over->y0) * kTipY;
    CHECK((over->x0 + over->x1) * 0.5f == doctest::Approx(hers.x + (*feet)[0] * hers.w).epsilon(0.01));
    CHECK(tip_y < hers.y + static_cast<float>((*feet)[1]) * hers.h);
    // With the framing fully in (the point 1.6 over it inside her part): drawn there, not lowered (as before).
    const Look framed{{0, 2.5, -2.07}, {0, 1.33, 0.84}};
    const auto high = PlaceMarkOver(framed, sign, hers, 45.0f, 0, &clamped, &lowered);
    const auto before = PlaceMarkIn(framed, sign, hers, 45.0f, 0);
    REQUIRE(high.has_value());
    REQUIRE(before.has_value());
    CHECK_FALSE(clamped);
    CHECK(lowered == 0.0f);
    CHECK(high->y0 == doctest::Approx(before->y0));
    // The soldier off to the side before her camera has come round: no height helps, so the edge, said as before.
    const Aim side{1, {6.0f, 0.0f, 0.5f}, 1.9f};
    const auto at_side = PlaceMarkOver(look, side, hers, 45.0f, 0, &clamped);
    REQUIRE(at_side.has_value());
    CHECK(clamped);
    // Behind her camera, or no view: none.
    CHECK_FALSE(PlaceMarkOver(look, Aim{1, {0, 0, -9}, 1.6f}, hers, 45.0f, 0).has_value());
    CHECK_FALSE(PlaceMarkOver(look, sign, Box{}, 45.0f, 0).has_value());
    // Wherever her target is: wholly inside HER part, never a pixel of player 1's half.
    int drawn = 0, low = 0;
    for (int ix = -20; ix <= 20; ++ix) {
        for (int iy = -2; iy <= 8; ++iy) {
            for (int iz = 1; iz <= 12; ++iz) {
                const Aim a{1, {static_cast<float>(ix) * 0.5f, static_cast<float>(iy) * 0.4f, static_cast<float>(iz)}, 1.6f};
                const auto m = PlaceMarkOver(look, a, hers, 45.0f, static_cast<std::uint64_t>(ix * 37 + iz * 11 + 900),
                                             &clamped, &lowered);
                if (!m) continue;
                ++drawn;
                low += lowered > 0.0f ? 1 : 0;
                CHECK(m->x0 >= hers.x);
                CHECK(m->x1 <= hers.x + hers.w);
                CHECK(m->y0 >= hers.y);
                CHECK(m->y1 <= hers.y + hers.h);
            }
        }
    }
    CHECK(drawn > 1000);
    CHECK(low > 50);
}

TEST_CASE("local fairy fix 3, the game's cursor: both places of its node are read, and the words are said") {
    std::array<std::uint32_t, 6> raw{};
    raw.fill(0x7fc00000u);
    CHECK_FALSE(CursorOf(raw, true).at.has_value());
    const float b[3] = {-3.5f, 111.0f, -15.0f};
    std::memcpy(raw.data() + 3, b, sizeof(b));
    const CursorRead both = CursorOf(raw, true);
    REQUIRE(both.at.has_value());
    CHECK(both.slot == 2);
    CHECK((*both.at)[1] == doctest::Approx(111.0f));
    CHECK_FALSE(CursorOf(raw, false).at.has_value());   // fix round 2 read only the first place
    const float a[3] = {1.0f, 2.0f, 3.0f};
    std::memcpy(raw.data(), a, sizeof(a));
    CHECK(CursorOf(raw, true).slot == 1);
    CHECK(CursorOf(raw, false).slot == 1);
    raw[0] = 0x7f800000u;   // (an infinity is no place)
    CHECK(CursorOf(raw, false).slot == 0);
    CHECK(CursorOf(raw, true).slot == 2);
    raw.fill(0x7fc00000u);
    const std::string line = CursorWordsLine(0x1050c00000, raw);
    CHECK(line.find("player 1's Z down: the game's cursor object 0x1050c00000, +0xbf4 7fc00000") != std::string::npos);
    CHECK(line.find("+0xc00 7fc00000 7fc00000 7fc00000") != std::string::npos);
    CHECK(CursorWordsLine(0, std::nullopt).find("object 0 (none)") != std::string::npos);
    CHECK(CursorWordsLine(0x10, std::nullopt).find("its words not read") != std::string::npos);
    // The line of the thing in front of player 1.
    const Vec3 link{-14.49f, 100.37f, 6.90f};
    CHECK(FirstThingLine(std::nullopt, link, 0).find("nothing he could target in front of him (0 things round him)") !=
          std::string::npos);
    const Candidate baba = Thing(0x77, {39.3f, 113.83f, -8.66f}, "Enemy_Dekubaba_Withered");
    const std::string l2 = FirstThingLine(baba, {35.8f, 113.8f, -8.66f}, 3);
    CHECK(l2.find("the thing in front of him is the enemy Enemy_Dekubaba_Withered 0x77 at (39.3, 113.8, -8.7), 3.5 m") !=
          std::string::npos);
}

TEST_CASE("local fairy fix 3, the Navi watch: Navi at the thing player 1 faces is the proof, Navi resting by him is not") {
    // Kokiri, the withered Deku Baba: player 1 3.5 m west of it facing it, player 2 8 m away at another one.
    const Vec3 p1{35.8f, 113.8f, -8.66f}, baba{39.3f, 113.83f, -8.66f};
    const Vec3 p2{39.12f, 113.2f, -16.0f}, baba2{39.12f, 113.19f, -18.58f};
    NaviWatch watch;
    std::vector<std::string> lines;
    const auto step = [&](const Vec3& navi, bool z1, bool z2, std::uint64_t ms, std::optional<Vec3> thing,
                          std::optional<Vec3> target2 = std::nullopt) {
        NaviFrame f;
        f.navi = navi;
        f.p1 = p1;
        f.p2 = p2;
        f.p1_thing = thing;
        f.p2_target = target2;
        f.z1 = z1;
        f.z2 = z2;
        f.now_ms = ms;
        for (std::string& l : watch.Step(f)) lines.push_back(std::move(l));
    };
    std::uint64_t ms = 1000;
    // His Z held, Navi over the Deku Baba: said in small letters, counted in his hold's line.
    for (int i = 0; i < 60; ++i, ms += 16) step({baba[0], baba[1] + 1.2f, baba[2]}, true, false, ms, baba);
    CHECK(Has(lines, "Navi is at player 1's target (the thing he faces, the module's own pick)"));
    step({p1[0], p1[1] + 1.0f, p1[2]}, false, false, ms += 16, std::nullopt);
    CHECK(Has(lines, "Navi watch: player 1's own target was held 60 frames with Navi seen: at it 60 (at the game's cursor 0), by him 0"));
    // Navi resting by him while he stands 2 m from his thing: within reach of it over the ground, but by him, so NOT
    // counted as at it (no false proof).
    lines.clear();
    const Vec3 close{37.3f, 113.83f, -8.66f};
    for (int i = 0; i < 60; ++i, ms += 16) step({p1[0] + 0.4f, p1[1] + 1.0f, p1[2]}, true, false, ms, close);
    step({p1[0], p1[1] + 1.0f, p1[2]}, false, false, ms += 16, std::nullopt);
    CHECK_FALSE(Has(lines, "Navi is at player 1's target"));
    CHECK(Has(lines, "player 1's own target was held 60 frames with Navi seen: at it 0 (at the game's cursor 0), by him 60"));
    // Both hold Z at their own Deku Babas: Navi at his, away from hers: both said, no capitals.
    lines.clear();
    for (int i = 0; i < 90; ++i, ms += 16) step({baba[0], baba[1] + 1.2f, baba[2]}, true, true, ms, baba, baba2);
    step({p1[0], p1[1] + 1.0f, p1[2]}, false, false, ms += 16, std::nullopt);
    CHECK(Has(lines, "Navi is at player 1's target (the thing he faces"));
    CHECK(Has(lines, "Navi stays away from player 2's target"));
    CHECK(Has(lines, "player 2's own target was held 90 frames with Navi seen: away 90, at it 0"));
    CHECK_FALSE(Has(lines, "NAVI IS"));
    // Navi at HER Deku Baba while he faces his own elsewhere: capitals, as before.
    lines.clear();
    for (int i = 0; i < 60; ++i, ms += 16) step({baba2[0], baba2[1] + 1.2f, baba2[2]}, true, true, ms, baba, baba2);
    CHECK(Has(lines, "NAVI IS AT PLAYER 2'S TARGET"));
    // Their two things at one place: cannot tell (the thing he faces counts as his own target there too).
    lines.clear();
    step({p1[0], p1[1] + 1.0f, p1[2]}, false, false, ms += 16, std::nullopt);
    for (int i = 0; i < 90; ++i, ms += 16) step({baba2[0], baba2[1] + 1.2f, baba2[2]}, true, true, ms, baba2, baba2);
    step({p1[0], p1[1] + 1.0f, p1[2]}, false, false, ms += 16, std::nullopt);
    CHECK_FALSE(Has(lines, "NAVI IS AT PLAYER 2'S TARGET"));
    CHECK(Has(lines, "cannot tell 90"));
}

TEST_CASE("local fairy fix 3, review B1: Navi resting by player 1 is not at the game's cursor 2.5 m from him") {
    // Player 1 stands 2.5 m from the thing the game's cursor is on (either of the node's two places); Navi idles by
    // him on that side, 1.2 m from him and 1.3 m from the cursor over the ground: within reach of it, but by him.
    const Vec3 p1{0, 0, 0}, p2{12, 0, 0}, cursor{0, 0, -2.5f};
    NaviWatch watch;
    std::vector<std::string> lines;
    const auto step = [&](const Vec3& navi, bool z1, std::uint64_t ms, std::optional<Vec3> cur) {
        NaviFrame f;
        f.navi = navi;
        f.p1 = p1;
        f.p2 = p2;
        f.cursor = cur;
        f.z1 = z1;
        f.now_ms = ms;
        for (std::string& l : watch.Step(f)) lines.push_back(std::move(l));
    };
    std::uint64_t ms = 1000;
    for (int i = 0; i < 90; ++i, ms += 16) step({0, 1.0f, -1.2f}, true, ms, cursor);
    step({0, 1.0f, -1.2f}, false, ms += 16, std::nullopt);
    CHECK_FALSE(Has(lines, "Navi is at player 1's target"));
    CHECK(Has(lines, "player 1's own target was held 90 frames with Navi seen: at it 0 (at the game's cursor 0), by him 90, "
                     "the game's cursor read in 90"));
    CHECK(watch.p1_at_frames() == 0);
    // Just out of "by him" (1.9 m from him) and within reach of the cursor (2.2 m), but nearer to him than to it: not
    // at it either.
    lines.clear();
    for (int i = 0; i < 90; ++i, ms += 16) step({-1.65f, 1.0f, -1.0f}, true, ms, cursor);
    step({0, 1.0f, -1.2f}, false, ms += 16, std::nullopt);
    CHECK_FALSE(Has(lines, "Navi is at player 1's target"));
    // Navi over the cursor's thing itself: at it, said and counted as the cursor's.
    lines.clear();
    for (int i = 0; i < 90; ++i, ms += 16) step({0, 1.2f, -2.5f}, true, ms, cursor);
    step({0, 1.0f, -1.2f}, false, ms += 16, std::nullopt);
    CHECK(Has(lines, "Navi is at player 1's target (the game's lock-on cursor)"));
    CHECK(Has(lines, "player 1's own target was held 90 frames with Navi seen: at it 90 (at the game's cursor 90), by him 0"));
}
