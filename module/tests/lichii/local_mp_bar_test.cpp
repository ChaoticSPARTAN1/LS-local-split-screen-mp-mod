// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: player 2's magic bar at the hardware's place and size (lichii/hook/coop_local_mp_bar.h, ledger B090).
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop/protocol/codec.hpp"
#include "coop_local_hud.h"
#include "coop_local_mp_bar.h"

namespace {

using namespace CoopLocalHud;

// ChaoticSPARTAN1's photo 2 (Coop/work-split/rc2ui-hud2/REFERENCE-HARDWARE-HUD-2.jpg, 1170 x 636): the heart step, 24 px, is
// 26 grid units.
constexpr float kPhotoPx = 24.0f / 26.0f;

struct Pieces {
    std::vector<Piece> base, fill, hearts;
};
Pieces Split(const Layout& l) {
    Pieces p;
    for (const Piece& x : l.pieces) {
        if (x.art == Art::MpBase) p.base.push_back(x);
        if (x.art == Art::MpFill) p.fill.push_back(x);
        if (x.art <= Art::Heart4) p.hearts.push_back(x);
    }
    return p;
}

TEST_CASE("mp bar: the switch is on unless it is 0") {
    CHECK(CoopLocalMpBar::On(nullptr));
    CHECK(CoopLocalMpBar::On("1"));
    CHECK(CoopLocalMpBar::On(""));
    CHECK_FALSE(CoopLocalMpBar::On("0"));
}

TEST_CASE("mp bar: the distance under the hearts, 23 unless a number from 10 to 40 is given") {
    CHECK(CoopLocalMpBar::BelowFrom(nullptr) == doctest::Approx(23.0f));
    CHECK(CoopLocalMpBar::BelowFrom("") == doctest::Approx(23.0f));
    CHECK(CoopLocalMpBar::BelowFrom("25") == doctest::Approx(25.0f));
    CHECK(CoopLocalMpBar::BelowFrom("24.5") == doctest::Approx(24.5f));
    CHECK(CoopLocalMpBar::BelowFrom("9") == doctest::Approx(23.0f));
    CHECK(CoopLocalMpBar::BelowFrom("41") == doctest::Approx(23.0f));
    CHECK(CoopLocalMpBar::BelowFrom("25px") == doctest::Approx(23.0f));
    CHECK(CoopLocalMpBar::BelowFrom("x") == doctest::Approx(23.0f));
    const CoopLocalMpBar::Rect r = CoopLocalMpBar::Place(kHeartX, kHeartY, 1.0f, 25.0f);
    CHECK(r.y + r.h / 2 == doctest::Approx(kHeartY + 25.0f));
}

TEST_CASE("mp bar: the game's pane size, a level half of the double meter's 768") {
    CHECK(CoopLocalMpBar::kThick == doctest::Approx(10.667f).epsilon(0.001));
    CHECK(CoopLocalMpBar::kLevelW == doctest::Approx(128.0f));
    CHECK(CoopLocalMpBar::kLevelW * 2 * 3 == doctest::Approx(768.0f));
    const CoopLocalMpBar::Rect one = CoopLocalMpBar::Place(kHeartX, kHeartY, 1.0f);
    const CoopLocalMpBar::Rect two = CoopLocalMpBar::Place(kHeartX, kHeartY, 2.0f);
    CHECK(one.h == doctest::Approx(CoopLocalMpBar::kThick));
    CHECK(two.w == doctest::Approx(2 * one.w));
    CHECK(two.x == doctest::Approx(one.x));
    CHECK(two.y == doctest::Approx(one.y));
}

TEST_CASE("mp bar: as measured on photo 2, within a pixel or two of it") {
    const CoopLocalMpBar::Rect r = CoopLocalMpBar::Place(kHeartX, kHeartY, 1.0f, CoopLocalMpBar::kBelowDefault);
    // The bar's middle 21.3 px under the hearts' middle (photo: hearts 31.2, bar 52.5).
    CHECK((r.y + r.h / 2 - kHeartY) * kPhotoPx == doctest::Approx(21.3f).epsilon(0.05));
    // About 10 px thick (rows 48 to 57).
    CHECK(r.h * kPhotoPx == doctest::Approx(10.0f).epsilon(0.1));
    // Its left end 10 px left of the first heart's middle (photo: 51.5 against 61.5).
    CHECK((kHeartX - r.x) * kPhotoPx == doctest::Approx(10.0f).epsilon(0.1));
    // One level 117 px long (51.5 to 168.5).
    CHECK(r.w * kPhotoPx == doctest::Approx(117.0f).epsilon(0.03));
    // 8 px of gap between the hearts' tips and the bar (the heart picture's tip is 20 of its 96 rows under its
    // middle; photo: tip 39.5, bar top 47.5).
    const float tip = kHeartY + kHeartPx * 20.0f / 96.0f;
    CHECK((r.y - tip) * kPhotoPx == doctest::Approx(8.0f).epsilon(0.15));
}

TEST_CASE("mp bar: a full level is eight of the game's fill segments, as on photo 2") {
    Stats s;
    s.life = s.max_life = 28;   // (seven hearts, as photo 2)
    s.mp = s.mp_max = 240;      // (one level: OOTRR's 240)
    const Layout l = Place(Box{0, 0, 1280, 720}, s, false);
    const Pieces p = Split(l);
    REQUIRE(p.base.size() == 1);
    if (!CoopLocalMpBar::Enabled()) return;   // (LICHII_COOP_LOCAL_P2MP_PLACE=0: RC2's, checked below)
    int whole = 0;
    for (const Piece& f : p.fill) {
        CHECK(f.at.h == doctest::Approx(CoopLocalMpBar::kThick));
        CHECK(f.at.y == doctest::Approx(p.base[0].at.y));
        if (f.at.w > 1.0f) {
            whole++;
        } else {
            CHECK(f.at.w < 1.0f);   // (at most a sliver under one grid unit at the end)
        }
    }
    CHECK(whole == 8);
    CHECK(p.fill.size() <= 9);
}

TEST_CASE("mp bar: player 2's layout puts it under her last row of hearts, in either mode") {
    Stats s;
    s.life = s.max_life = 28;
    s.mp = 120, s.mp_max = 240;
    const Box hud{960, 0, 960, 540};   // (side by side at 1920 x 1080: u = 0.75)
    const float u = 0.75f;
    const Pieces one = Split(Place(hud, s, false));
    REQUIRE(one.base.size() == 1);
    REQUIRE(one.hearts.size() == 7);
    const Box& b = one.base[0].at;
    const float heart_mid = one.hearts[0].at.y + one.hearts[0].at.h / 2;
    if (CoopLocalMpBar::Enabled()) {
        CHECK((b.y + b.h / 2 - heart_mid) / u == doctest::Approx(CoopLocalMpBar::Below()));
        CHECK(b.h / u == doctest::Approx(CoopLocalMpBar::kThick));
        CHECK(b.x == doctest::Approx(hud.x + (kHeartX - CoopLocalMpBar::kLeft) * u));
        CHECK(b.w / u == doctest::Approx(CoopLocalMpBar::kLevelW));
    } else {
        // RC2's: 34 under the hearts' middle, 7 thick (B090's numbers).
        CHECK((b.y + b.h / 2 - heart_mid) / u == doctest::Approx(34.0f));
        CHECK(b.h / u == doctest::Approx(kMpH));
        CHECK(b.w / u == doctest::Approx(kMpLevelW));
    }
    // Half full: the fill covers half the base.
    float fill_w = 0;
    for (const Piece& f : one.fill) fill_w += f.at.w;
    CHECK(fill_w == doctest::Approx(b.w / 2).epsilon(0.01));
    // A second row of hearts moves the bar down by exactly the hearts' row step (whatever step the layout uses).
    s.life = s.max_life = 44;
    const Pieces two = Split(Place(hud, s, false));
    REQUIRE(two.base.size() == 1);
    REQUIRE(two.hearts.size() == 11);
    CHECK(two.base[0].at.y - b.y == doctest::Approx(two.hearts[10].at.y - two.hearts[0].at.y));
    // No hearts known: the bar stays under where the first row goes, as before.
    s.life = s.max_life = -1;
    const Pieces none = Split(Place(hud, s, false));
    REQUIRE(none.base.size() == 1);
    CHECK(none.base[0].at.y > hud.y + kHeartY * u);
    // Every piece inside her HUD box, never across the divider.
    s.life = s.max_life = 160, s.mp = s.mp_max = 480;   // (40 hearts, the double meter)
    for (const Piece& p : Place(hud, s, false).pieces) {
        CHECK(p.at.x >= hud.x);
        CHECK(p.at.x + p.at.w <= hud.x + hud.w);
        CHECK(p.at.y + p.at.h <= hud.y + hud.h);
    }
}

TEST_CASE("mp bar: the probe line says the level, size and place, once per MPMax") {
    const std::string on = CoopLocalMpBar::Says(240, true, 23.0f);
    CHECK(on.find("MPMax 240 = 1.00 level(s)") != std::string::npos);
    CHECK(on.find("drawn 128.0 x 10.7 grid units") != std::string::npos);
    CHECK(on.find("its middle 23.0 under") != std::string::npos);
    CHECK(on.find("left end 11.0 left") != std::string::npos);
    const std::string off = CoopLocalMpBar::Says(480, false, 23.0f);
    CHECK(off.find("MPMax 480 = 2.00 level(s)") != std::string::npos);
    CHECK(off.find("RC2's place and size") != std::string::npos);
    CHECK(CoopLocalMpBar::Levels(48) == doctest::Approx(0.25f));   // (MPMax 48 is not a level here: use 240)
    CHECK_FALSE(CoopLocalMpBar::Probe(0, true, 23.0f));
    CHECK_FALSE(CoopLocalMpBar::Probe(-1, true, 23.0f));
    CHECK(CoopLocalMpBar::Probe(240, true, 23.0f));
    CHECK_FALSE(CoopLocalMpBar::Probe(240, true, 23.0f));   // (said once)
    CHECK(CoopLocalMpBar::Probe(480, true, 23.0f));
    int more = 0;
    for (int m = 1; m <= 20; m++) more += CoopLocalMpBar::Probe(m, true, 23.0f) ? 1 : 0;
    CHECK(more == 6);   // (8 lines at most in all)
}

}  // namespace
