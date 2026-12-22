// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's aim and shots are that player's own (stream rc2r1-aim-p1p2, ledger B114 / B093 / B096):
// player 1's pointer at the whole picture's size (coop_local_pointer.h) and the read-only probes of
// lichii/hook/coop_local_aim_p1p2.h (with the shot probe's heading check). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "coop_local_aim_p1p2.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_pointer.h"
#include "coop_local_shot_probe.h"

namespace {
namespace A = CoopLocalAimP1P2;
namespace Ptr = CoopLocalPointer;
using CoopLocalLayout::Rect;
using CoopLocalHud::FitMode;

bool Has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
bool Has(const std::vector<std::string>& lines, const char* part) {
    for (const std::string& l : lines)
        if (Has(l, part)) return true;
    return false;
}
std::string Find(const std::vector<std::string>& lines, const char* part) {
    for (const std::string& l : lines)
        if (Has(l, part)) return l;
    return {};
}
}  // namespace

TEST_CASE("rc2r1-aim-p1p2: switches, defaults on, 0 turns each off") {
    CHECK(A::ProbeOn(nullptr));
    CHECK(A::ProbeOn("1"));
    CHECK_FALSE(A::ProbeOn("0"));
    CHECK_FALSE(A::ProbeOn("off"));
    CHECK(Ptr::FullOn(nullptr, nullptr));
    CHECK_FALSE(Ptr::FullOn(nullptr, "0"));
    CHECK_FALSE(Ptr::FullOn("0", nullptr));   // (LICHII_COOP_LOCAL_HUD_FULL=0: all of rc2-auto-7 off, this too)
    CHECK(Ptr::FullOn("1", "1"));
}

TEST_CASE("rc2r1-aim-p1p2: B114 replayed, player 1's pointer was half the size of player 2's reticle, now the same") {
    const Rect p1{0, 0, 960, 1080};
    const int W = 1920, H = 1080;
    // RC2.3: the keep box, half size, centred in his half
    const auto old = Ptr::P1Fit(Ptr::kPointerScreen, true, true, p1, W, H, FitMode::Keep, false);
    REQUIRE(old);
    CHECK(old->sx == doctest::Approx(0.5));
    CHECK(old->sy == doctest::Approx(0.5));
    // the fix: the whole picture's scale, still centred in his half
    const auto now = Ptr::P1Fit(Ptr::kPointerScreen, true, true, p1, W, H, FitMode::Keep, true);
    REQUIRE(now);
    CHECK(now->sx == doctest::Approx(1.0));
    CHECK(now->sy == doctest::Approx(1.0));
    CHECK(now->tx == doctest::Approx(-0.5));
    CHECK(now->ty == doctest::Approx(0.0));
    const Ptr::Point c = Ptr::CentreOf(*now, W, H), c0 = Ptr::CentreOf(*old, W, H);
    CHECK(c.x == doctest::Approx(480.0));
    CHECK(c.y == doctest::Approx(540.0));
    CHECK(c0.x == doctest::Approx(480.0));
    CHECK(c0.y == doctest::Approx(540.0));
    // pixels per layout unit: his pointer (canvas fit) against her reticle (rc2ui-aim: her full HUD box's width / 3840)
    const CoopLocalHud::Box her = CoopLocalHudAnchor::P2Hud(CoopLocalHudAnchor::BoxOf(Rect{960, 0, 960, 1080}), 1920.0f, 1080.0f, true);
    const double her_scale = her.w / 3840.0;
    const double his_old = old->sx * W / 3840.0, his_now = now->sx * W / 3840.0;
    CHECK(her_scale == doctest::Approx(0.5));
    CHECK(his_old == doctest::Approx(her_scale * 0.5));   // the smoke's "small reticle": half of hers
    CHECK(his_now == doctest::Approx(her_scale));         // the same size now (the single-player size, 1920 wide)
    // the hookshot's locator (300 units out, the farthest piece) stays inside his half
    CHECK(c.x + 300.0 * his_now < 960.0);
    CHECK(c.x - 300.0 * his_now > 0.0);
}

TEST_CASE("rc2r1-aim-p1p2: pointer full size only where it fits, and only for the pointer while split") {
    // stacked: the whole picture's scale does not fit a 540-line view: the keep box, as before
    const Rect top{0, 0, 1920, 540};
    const auto a = Ptr::P1Fit(Ptr::kPointerScreen, true, true, top, 1920, 1080, FitMode::Keep, true);
    const auto b = Ptr::P1Fit(Ptr::kPointerScreen, true, true, top, 1920, 1080, FitMode::Keep, false);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(a->sx == doctest::Approx(b->sx));
    CHECK(a->sy == doctest::Approx(b->sy));
    CHECK(a->tx == doctest::Approx(b->tx));
    CHECK(a->ty == doctest::Approx(b->ty));
    const Rect p1{0, 0, 960, 1080};
    CHECK_FALSE(Ptr::P1Fit(Ptr::kPointerScreen, true, false, p1, 1920, 1080, FitMode::Keep, true));   // not split
    CHECK_FALSE(Ptr::P1Fit(Ptr::kPointerScreen, false, true, p1, 1920, 1080, FitMode::Keep, true));   // switch off
    CHECK_FALSE(Ptr::P1Fit(0x84c0b710, true, true, p1, 1920, 1080, FitMode::Keep, true));             // another screen
    // a 4K window side by side: full size = 3840 x 2160 centred on his 1920 half
    const auto k = Ptr::P1Fit(Ptr::kPointerScreen, true, true, Rect{0, 0, 1920, 2160}, 3840, 2160, FitMode::Keep, true);
    REQUIRE(k);
    CHECK(k->sx == doctest::Approx(1.0));
    CHECK(Ptr::CentreOf(*k, 3840, 2160).x == doctest::Approx(960.0));
}

TEST_CASE("rc2r1-aim-p1p2: the pointer's probe line for a run the prompts have no start for (NewGap)") {
    Ptr::Said s;
    CHECK(s.NewGap(1000));
    CHECK_FALSE(s.NewGap(1001));
    CHECK_FALSE(s.NewGap(1030));
    CHECK(s.NewGap(1100));   // after a gap: a new aim
    CHECK(s.Count() == 2);
    for (int i = 0; i < 40; i++) (void)s.NewGap(2000 + 100 * static_cast<std::uint64_t>(i));
    CHECK(s.Count() == Ptr::kRunsSaid);   // bounded
}

TEST_CASE("rc2r1-aim-p1p2: player 1's settled aim angle, once per aim") {
    A::AngleSettle s;
    CHECK_FALSE(s.Step(false, static_cast<float>(50.0 * A::kDeg)));
    // the game eases 50 -> 40 over its ChangeInterpolationFrame, then holds
    int said = 0;
    double at = 0;
    for (int i = 0; i < 40; i++) {
        const double deg = i < 10 ? 50.0 - i : 40.0;
        if (const auto d = s.Step(true, static_cast<float>(deg * A::kDeg))) said++, at = *d;
    }
    CHECK(said == 1);
    CHECK(at == doctest::Approx(40.0).epsilon(0.001));
    CHECK_FALSE(s.Step(true, static_cast<float>(40.0 * A::kDeg)));   // still the same aim
    (void)s.Step(false, 0.0f);
    for (int i = 0; i < 12; i++)
        if (s.Step(true, static_cast<float>(40.0 * A::kDeg))) said++;
    CHECK(said == 2);   // a new aim says it again
    CHECK(Has(A::AngleLine(40.0), "the game's own aim view"));
    CHECK(Has(A::AngleLine(50.0), "NOT the game's Aiming angle"));
    CHECK_FALSE(s.Step(true, std::nanf("")));
}

TEST_CASE("rc2r1-aim-p1p2: her aim view's way is kept for 1.5 s") {
    A::ViewNote n;
    CHECK_FALSE(n.Get(10));
    n.Set({0, 1, 0}, {3, 1, 0}, 1000);
    const auto f = n.Get(2000);
    REQUIRE(f);
    CHECK((*f)[0] == doctest::Approx(1.0f));
    CHECK((*f)[1] == doctest::Approx(0.0f));
    CHECK_FALSE(n.Get(2600));   // stale
    n.Set({0, 0, 0}, {0, 0, 0}, 3000);   // no direction: kept as it was
    CHECK_FALSE(n.Get(3000));
    n.Clear();
    CHECK_FALSE(n.Get(1000));
}

TEST_CASE("rc2r1-aim-p1p2: the heading verdict, own, other, neither, cannot tell") {
    A::Refs r;
    r.p2_view = A::F3{1, 0, 0};   // she aims +x
    r.p2_face = A::F3{1, 0, 0};
    r.p1_face = A::F3{0, 0, 1};   // he faces +z
    const auto east = A::HeadingOf({1.0f, 0.05f, 0.1f}), north = A::HeadingOf({0.05f, 0.0f, 1.0f}),
               west = A::HeadingOf({-1.0f, 0.0f, 0.0f});
    REQUIRE(east);
    REQUIRE(north);
    REQUIRE(west);
    CHECK(A::Judge(*east, 2, r) == A::Verdict::own);
    CHECK(A::Judge(*north, 2, r) == A::Verdict::other);   // her seed along HIS way: the mix-up
    CHECK(A::Judge(*north, 1, r) == A::Verdict::own);
    CHECK(A::Judge(*east, 1, r) == A::Verdict::other);
    CHECK(A::Judge(*west, 2, r) == A::Verdict::neither);
    CHECK(A::Judge(*east, 0, r) == A::Verdict::cannot_tell);
    A::Refs same = r;
    same.p1_face = A::F3{1, 0, 0.05f};
    CHECK(A::Judge(*east, 2, same) == A::Verdict::cannot_tell);
    A::Refs none;
    CHECK(A::Judge(*east, 2, none) == A::Verdict::cannot_tell);
    // her view preferred over her facing
    A::Refs v = r;
    v.p2_face = A::F3{0, 0, -1};
    CHECK(A::Judge(*east, 2, v) == A::Verdict::own);
    CHECK(A::YawOff(170.0, -170.0) == doctest::Approx(20.0));
    CHECK_FALSE(A::HeadingOf({0.0f, 1.0f, 0.0f}));   // straight up: no yaw
    const std::string t = A::FlyText({0.0f, 0.0f, 2.0f}, 2, r);
    CHECK(Has(t, "FOLLOWS THE OTHER PLAYER"));
    CHECK(Has(t, "P2's aim view yaw 90"));
    CHECK(Has(t, "P1's Link faces yaw 0"));
    std::array<float, 9> rows{1, 0, 0, 0, 1, 0, 0, 0, 1};
    const auto fw = A::ForwardOfRows(rows);
    REQUIRE(fw);
    CHECK((*fw)[2] == doctest::Approx(1.0f));
}

TEST_CASE("rc2r1-aim-p1p2: the shot probe's flying line carries the heading check only when asked") {
    namespace S = CoopLocalShotProbe;
    S::Ammo ammo;
    ammo.seeds = 30, ammo.seed_cap = 30;
    S::Who who;
    who.p1 = S::V3{10, 0, 0};
    who.p2 = S::V3{0, 0, 0};
    who.p2_anim = "LockOnWait";
    who.headings = true;
    who.refs.p2_view = A::F3{1, 0, 0};
    who.refs.p2_face = A::F3{1, 0, 0};
    who.refs.p1_face = A::F3{0, 0, 1};
    S::Tracker t;
    (void)t.Step(0, ammo, who, {{0x1234, S::Kind::seed, S::V3{0.4f, 1.0f, 0.0f}}});   // made at her hand
    (void)t.Step(100, ammo, who, {{0x1234, S::Kind::seed, S::V3{0.4f, 1.0f, 0.0f}}});  // held (nocked)
    const auto out = t.Step(200, ammo, who, {{0x1234, S::Kind::seed, S::V3{3.4f, 1.1f, 0.2f}}});   // let go: +x
    const std::string line = Find(out, "flying:");
    REQUIRE_FALSE(line.empty());
    CHECK(Has(line, "of P2"));
    CHECK(Has(line, "follows its own player's aim"));
    // her seed flying along player 1's way: said as the mix-up
    S::Tracker t2;
    (void)t2.Step(0, ammo, who, {{0x99, S::Kind::seed, S::V3{0.4f, 1.0f, 0.0f}}});
    const auto out2 = t2.Step(100, ammo, who, {{0x99, S::Kind::seed, S::V3{0.5f, 1.0f, 3.0f}}});
    CHECK(Has(Find(out2, "flying:"), "FOLLOWS THE OTHER PLAYER"));
    // switch off (headings false): RC2.3's line exactly
    S::Who off = who;
    off.headings = false;
    S::Tracker t3;
    (void)t3.Step(0, ammo, off, {{0x77, S::Kind::seed, S::V3{0.4f, 1.0f, 0.0f}}});
    const auto out3 = t3.Step(100, ammo, off, {{0x77, S::Kind::seed, S::V3{3.4f, 1.0f, 0.0f}}});
    const std::string l3 = Find(out3, "flying:");
    REQUIRE_FALSE(l3.empty());
    CHECK_FALSE(Has(l3, "heading"));
    CHECK(Has(l3, "ms)"));
    CHECK(l3.substr(l3.size() - 3) == "ms)");
    CHECK_FALSE(Has(out3, "FOLLOWS"));
}
