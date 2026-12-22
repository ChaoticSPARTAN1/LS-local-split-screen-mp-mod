// SPDX-License-Identifier: GPL-3.0-or-later
// rc2-auto-24 (ledger B085): the shot probe (coop_local_shot_probe.h) and setflag's hash names
// (coop_test_flag_name.h). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "coop_local_shot_probe.h"
#include "coop_test_flag_name.h"

using namespace CoopLocalShotProbe;

namespace {

bool Has(const std::vector<std::string>& lines, const std::string& part) {
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; });
}

Ammo Full() {
    Ammo a;
    a.arrows = 30, a.arrow_cap = 30, a.seeds = 0, a.seed_cap = 0;
    return a;
}

Who Both() {
    Who w;
    w.p1 = V3{0.0f, 0.0f, 0.0f};
    w.p2 = V3{6.0f, 0.0f, 0.0f};
    w.p1_anim = "Wait";
    w.p2_anim = "BowAim";
    return w;
}

}  // namespace

TEST_CASE("shot probe: switches, default on, 0 or off turns it off, the period is clamped") {
    CHECK(ParseSwitches(nullptr, nullptr).on);
    CHECK(ParseSwitches(nullptr, nullptr).period_ms == 100);
    CHECK_FALSE(ParseSwitches("0", nullptr).on);
    CHECK_FALSE(ParseSwitches("off", nullptr).on);
    CHECK(ParseSwitches("1", nullptr).on);
    CHECK(ParseSwitches(nullptr, "10").period_ms == 50);
    CHECK(ParseSwitches(nullptr, "5000").period_ms == 1000);
    CHECK(ParseSwitches(nullptr, "250").period_ms == 250);
    CHECK(ParseSwitches(nullptr, "x").period_ms == 100);
}

TEST_CASE("shot probe: only the game's arrow and seed actors are shots") {
    CHECK(ShotKind("NormalArrow") == Kind::arrow);
    CHECK(ShotKind("Shootable_DekuSeed") == Kind::seed);
    CHECK_FALSE(ShotKind("Item_Arrow_Normal").has_value());   // (a pouch item, not the actor)
    CHECK_FALSE(ShotKind("Obj_DekuSeed").has_value());        // (a pick-up)
    CHECK_FALSE(ShotKind("CoopShot_Arrow").has_value());      // (our network stand-in)
    CHECK_FALSE(ShotKind("Weapon_Range_Bow").has_value());
}

TEST_CASE("shot probe: the ammo hashes are docs/items.md's") {
    CHECK(kArrowStock == 0x518ec74bu);
    CHECK(kArrowCap == 0x418db791u);
    CHECK(kSeedStock == 0x5fadf7fcu);
    CHECK(kSeedCap == 0xae8cc742u);
}

TEST_CASE("shot probe: the owner is the nearer Player within 2.5 m, else nobody") {
    const Who w = Both();
    CHECK(Owner(V3{0.5f, 1.0f, 0.0f}, w) == 1);
    CHECK(Owner(V3{6.4f, 1.0f, 0.2f}, w) == 2);
    CHECK(Owner(V3{3.0f, 0.0f, 0.0f}, w) == 0);   // 3 m from both
    Who close = w;
    close.p2 = V3{1.0f, 0.0f, 0.0f};
    CHECK(Owner(V3{0.5f, 0.0f, 0.0f}, close) == 0);   // a tie
    CHECK(Owner(V3{0.1f, 0.0f, 0.0f}, close) == 1);
    Who none;
    CHECK(Owner(V3{0.0f, 0.0f, 0.0f}, none) == 0);
    float d1 = 0.0f, d2 = 0.0f;
    Owner(V3{6.0f, 0.0f, 0.0f}, w, &d1, &d2);
    CHECK(d1 == doctest::Approx(6.0f));
    CHECK(d2 == doctest::Approx(0.0f));
}

TEST_CASE("shot probe: the ammo line on the first sample and on every change, never twice the same") {
    Tracker t;
    auto out = t.Step(0, Full(), Both(), {});
    REQUIRE(out.size() == 1);
    CHECK(out[0] == "ammo arrows 30/30, seeds 0/0");
    CHECK(t.Step(100, Full(), Both(), {}).empty());
    Ammo unread;
    out = t.Step(200, unread, Both(), {});
    REQUIRE(out.size() == 1);
    CHECK(out[0] == "ammo arrows ?/?, seeds ?/?");
}

TEST_CASE("shot probe: saa6's case, the stock written but the capacity 0, shows in the ammo line") {
    Tracker t;
    Ammo a;
    a.arrows = 0, a.arrow_cap = 0, a.seeds = 0, a.seed_cap = 0;
    t.Step(0, a, Both(), {});
    a.arrows = 30;
    auto out = t.Step(100, a, Both(), {});
    CHECK(Has(out, "ammo arrows 30/0"));
    a.arrows = 0;   // [guess] the game puts it back to the capacity: no "used" line, it was not a shot
    out = t.Step(200, a, Both(), {});
    CHECK(Has(out, "ammo arrows 0/0"));
    CHECK_FALSE(Has(out, "was used"));
}

TEST_CASE("shot probe: one arrow less is a shot, with both players' commands") {
    Tracker t;
    t.Step(0, Full(), Both(), {});
    Ammo a = Full();
    a.arrows = 29;
    const auto out = t.Step(100, a, Both(), {});
    CHECK(Has(out, "ammo: an arrow was used (30 -> 29): P1 'Wait', P2 'BowAim'"));
    a.seeds = 0;
    CHECK_FALSE(Has(t.Step(200, a, Both(), {}), "a seed was used"));
}

TEST_CASE("shot probe: P2's arrow made at her, used, flying, gone: SHOT, FLEW, and the tally counts it for P2") {
    Tracker t;
    const Who w = Both();
    const std::uint64_t id = 0x10'5a3f20a0ULL;
    t.Step(0, Full(), w, {});
    auto out = t.Step(100, Full(), w, {{id, Kind::arrow, V3{6.2f, 1.2f, 0.1f}}});
    CHECK(Has(out, "made: NormalArrow #3f20a0 at (6.20, 1.20, 0.10): P2's Player"));
    CHECK(Has(out, ": P2 (P2 'BowAim')"));
    out = t.Step(200, Full(), w, {{id, Kind::arrow, V3{6.2f, 1.2f, 0.5f}}});
    CHECK(out.empty());   // 0.4 m: still at her hand
    Ammo a = Full();
    a.arrows = 29;
    out = t.Step(300, a, w, {{id, Kind::arrow, V3{6.2f, 1.2f, 4.1f}}});
    CHECK(Has(out, "ammo: an arrow was used (30 -> 29): P1 'Wait', P2 'BowAim'"));
    CHECK(Has(out, "flying: NormalArrow #3f20a0 of P2 is 4.00 m from where it was made (after 200 ms)"));
    CHECK(Has(out, "shot: NormalArrow #3f20a0 of P2 let go (an arrow was used 0 ms before)"));
    CHECK(t.Shot(2, Kind::arrow) == 1);
    CHECK(t.Step(400, a, w, {{id, Kind::arrow, V3{6.2f, 1.2f, 9.1f}}}).empty());   // flying and shot said once
    CHECK(t.Step(500, a, w, {}).empty());                                           // one walk without it: not yet
    out = t.Step(600, a, w, {});
    CHECK(Has(out, "gone: NormalArrow #3f20a0 of P2 after 500 ms: went 9.00 m: SHOT, FLEW"));
    CHECK(Has(out, "tally: P1 arrows 0/0 seeds 0/0, P2 arrows 1/1 seeds 0/0 (shot/flew)"));
    CHECK(t.Flew(2, Kind::arrow) == 1);
    CHECK(t.Flew(1, Kind::arrow) == 0);
    CHECK(t.Tracks() == 0);
}

TEST_CASE("shot probe: issue 158's seed, let go but its place never moves: SHOT, ITS PLACE DID NOT MOVE") {
    Tracker t;
    const Who w = Both();
    Ammo a;
    a.seeds = 30, a.seed_cap = 30, a.arrows = 0, a.arrow_cap = 0;
    t.Step(0, a, w, {{0x51ULL, Kind::seed, V3{6.1f, 1.0f, 0.0f}}});
    a.seeds = 29;   // ZR let go: one seed less, the next one nocked at once
    auto out = t.Step(100, a, w, {{0x51ULL, Kind::seed, V3{6.1f, 1.0f, 0.0f}}, {0x52ULL, Kind::seed, V3{6.1f, 1.0f, 0.0f}}});
    CHECK(Has(out, "ammo: a seed was used (30 -> 29)"));
    CHECK(Has(out, "made: Shootable_DekuSeed #000052"));
    t.Step(200, a, w, {{0x52ULL, Kind::seed, V3{6.1f, 1.0f, 0.0f}}});
    out = t.Step(300, a, w, {{0x52ULL, Kind::seed, V3{6.1f, 1.0f, 0.0f}}});
    CHECK(Has(out, "shot: Shootable_DekuSeed #000051 of P2 let go (a seed was used 200 ms before)"));
    CHECK(Has(out, "gone: Shootable_DekuSeed #000051 of P2 after 300 ms: went 0.00 m: SHOT, ITS PLACE DID NOT MOVE (issue 158)"));
    CHECK(Has(out, "tally: P1 arrows 0/0 seeds 0/0, P2 arrows 0/0 seeds 1/0 (shot/flew)"));
    CHECK(t.Shot(2, Kind::seed) == 1);
    CHECK(t.Flew(2, Kind::seed) == 0);
    CHECK(t.Tracks() == 1);   // the next seed in her sling
}

TEST_CASE("shot probe: the use read a sample after the shot left the list still matches it") {
    Tracker t;
    const Who w = Both();
    Ammo a;
    a.seeds = 30, a.seed_cap = 30;
    t.Step(0, a, w, {{0x61ULL, Kind::seed, V3{0.2f, 1.0f, 0.0f}}});
    CHECK(t.Step(100, a, w, {}).empty());
    CHECK(t.Step(200, a, w, {}).empty());   // left the list, no use yet: waits
    a.seeds = 29;
    const auto out = t.Step(300, a, w, {});
    CHECK(Has(out, "shot: Shootable_DekuSeed #000061 of P1 let go (a seed was used 0 ms before)"));
    CHECK(Has(out, "gone: Shootable_DekuSeed #000061 of P1 after 200 ms"));
    CHECK(t.Shot(1, Kind::seed) == 1);
}

TEST_CASE("shot probe: a walk that misses a shot once (the list races) does not end it") {
    Tracker t;
    const Who w = Both();
    t.Step(0, Full(), w, {{0x71ULL, Kind::arrow, V3{6.0f, 1.0f, 0.0f}}});
    CHECK(t.Step(100, Full(), w, {}).empty());
    CHECK(t.Step(200, Full(), w, {{0x71ULL, Kind::arrow, V3{6.0f, 1.0f, 0.0f}}}).empty());   // back: no new "made"
    CHECK(t.Step(300, Full(), w, {}).empty());
    CHECK(t.Tracks() == 1);
}

TEST_CASE("shot probe: a nocked seed put away with no use is NOT SHOT, said after the match window") {
    Tracker t;
    const Who w = Both();
    t.Step(0, Full(), w, {{0x777ULL, Kind::seed, V3{0.3f, 1.0f, 0.0f}}});
    CHECK(t.Step(100, Full(), w, {}).empty());
    CHECK(t.Step(200, Full(), w, {}).empty());
    CHECK(t.Step(1700, Full(), w, {}).empty());
    const auto out = t.Step(1800, Full(), w, {});
    CHECK(Has(out, "gone: Shootable_DekuSeed #000777 of P1 after 200 ms: went 0.00 m: NOT SHOT (put away or remade)"));
    CHECK_FALSE(Has(out, "tally"));
    CHECK(t.Shot(1, Kind::seed) == 0);
    CHECK(t.Tracks() == 0);
}

TEST_CASE("shot probe: a use with no shot on the list is said once the window ends") {
    Tracker t;
    const Who w = Both();
    t.Step(0, Full(), w, {});
    Ammo a = Full();
    a.arrows = 29;
    CHECK(Has(t.Step(100, a, w, {}), "an arrow was used (30 -> 29)"));
    CHECK(t.Step(1500, a, w, {}).empty());
    CHECK(Has(t.Step(1700, a, w, {}), "ammo: an arrow was used, no shot of it was seen on the list: P1 'Wait', P2 'BowAim'"));
    CHECK(t.Step(3000, a, w, {}).empty());
}

TEST_CASE("shot probe: P1's seed is P1's, and a shot made far from both is nobody's") {
    Tracker t;
    const Who w = Both();
    Ammo a;
    a.seeds = 30, a.seed_cap = 30, a.arrows = 30, a.arrow_cap = 30;
    t.Step(0, a, w, {{0x1ULL, Kind::seed, V3{0.0f, 1.0f, 0.0f}}, {0x2ULL, Kind::arrow, V3{30.0f, 0.0f, 0.0f}}});
    a.seeds = 29, a.arrows = 29;
    auto out = t.Step(100, a, w, {{0x1ULL, Kind::seed, V3{0.0f, 1.0f, 5.0f}}, {0x2ULL, Kind::arrow, V3{30.0f, 0.0f, 5.0f}}});
    CHECK(Has(out, "shot: Shootable_DekuSeed #000001 of P1 let go"));
    CHECK(Has(out, "shot: NormalArrow #000002 of nobody let go"));
    t.Step(200, a, w, {});
    out = t.Step(300, a, w, {});
    CHECK(Has(out, "gone: Shootable_DekuSeed #000001 of P1 after 300 ms: went 5.00 m: SHOT, FLEW"));
    CHECK(t.Flew(1, Kind::seed) == 1);
    CHECK(t.Shot(1, Kind::arrow) == 0);
    CHECK(t.TallyText() == "tally: P1 arrows 0/0 seeds 1/1, P2 arrows 0/0 seeds 0/0 (shot/flew)");
}

TEST_CASE("shot probe: an unread player is said, and a shot is followed by its actor and kind") {
    Tracker t;
    Who w;
    w.p1 = V3{0.0f, 0.0f, 0.0f};
    const auto out = t.Step(0, Full(), w, {{0x5ULL, Kind::arrow, V3{0.5f, 0.0f, 0.0f}}});
    CHECK(Has(out, "P2's Player not read, P1's Link 0.50 m: P1"));
    // (the same actor as a seed is another shot)
    const auto out2 = t.Step(100, Full(), w, {{0x5ULL, Kind::seed, V3{0.5f, 0.0f, 0.0f}}});
    CHECK(Has(out2, "made: Shootable_DekuSeed #000005"));
    CHECK(t.Tracks() == 2);
}

TEST_CASE("shot probe: at most 16 shots followed, non-finite places skipped, Forget keeps the tally") {
    Tracker t;
    std::vector<Seen> many;
    for (std::uint64_t i = 1; i <= 20; ++i) many.push_back({i, Kind::seed, V3{0.0f, 0.0f, 0.0f}});
    many.push_back({99, Kind::seed, V3{std::nanf(""), 0.0f, 0.0f}});
    t.Step(0, Full(), Both(), many);
    CHECK(t.Tracks() == kMostTracks);
    t.Forget();
    CHECK(t.Tracks() == 0);
}

TEST_CASE("shot probe: the line cap ends with a last-line note") {
    Tracker t;
    std::vector<std::string> all;
    Ammo a = Full();
    for (int i = 0; i < 500; ++i) {
        a.arrows = 30 + (i % 2);
        for (auto& l : t.Step(static_cast<std::uint64_t>(i) * 2000, a, Both(), {})) all.push_back(l);
    }
    CHECK(all.size() == static_cast<std::size_t>(kMostLines));
    CHECK(all.back().find("the shot probe's last line") != std::string::npos);
}

TEST_CASE("setflag names: 0xHASH and the capacity names resolve, others are hashed as before") {
    using CoopTestFlagName::Resolve;
    CHECK(Resolve("0x418db791", true) == 0x418db791u);
    CHECK(Resolve("0X418DB791", true) == 0x418db791u);
    CHECK(Resolve("Capacity.Arrow", true) == 0x418db791u);
    CHECK(Resolve("0xf80f8077.Arrow", true) == 0x418db791u);
    CHECK(Resolve("Capacity.DekuSeed", true) == 0xae8cc742u);
    CHECK(Resolve("Capacity.Bomb", true) == 0xe753508bu);
    CHECK(Resolve("Capacity.DekuStick", true) == 0x457616b0u);
    CHECK(Resolve("Capacity.DekuNut", true) == 0x735b00f7u);
    CHECK(Resolve("Capacity.Rupee", true) == 0xe0010a50u);
    CHECK_FALSE(Resolve("Capacity.Bow", true).has_value());
    CHECK_FALSE(Resolve("PouchData.Item_Arrow_Normal.StockNum", true).has_value());
    CHECK_FALSE(Resolve("0x", true).has_value());
    CHECK_FALSE(Resolve("0x0", true).has_value());
    CHECK_FALSE(Resolve("0x418db79g", true).has_value());
    CHECK_FALSE(Resolve("0x1418db7910", true).has_value());   // (more than 8 digits)
    // switched off: RC2 exactly, every name is hashed as it is
    CHECK_FALSE(Resolve("0x418db791", false).has_value());
    CHECK_FALSE(Resolve("Capacity.Arrow", false).has_value());
    CHECK(CoopTestFlagName::OnFrom(nullptr));
    CHECK_FALSE(CoopTestFlagName::OnFrom("0"));
    CHECK_FALSE(CoopTestFlagName::OnFrom("off"));
    CHECK(CoopTestFlagName::OnFrom("1"));
}
