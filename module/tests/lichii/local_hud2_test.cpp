// Tests for split screen's HUD matching the real hardware (stream rc2ui-hud2): the rupee counter as a pop-up
// (lichii/hook/coop_local_rupee_pop.h), player 2's d-pad shortcut row (lichii/hook/coop_local_dpad_row.h) and where
// they may draw (lichii/hook/coop_local_hud2_gate.h). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_dpad_row.h"
#include "coop_local_hud2_gate.h"
#include "coop_local_rupee_pop.h"

namespace {

using CoopLocalHud::Box;

// The HUD draws every frame: step the pop-up every 16 ms from `from` to `to` (both in) with `count`; its last alpha.
float Run(CoopLocalRupeePop::Pop& p, int count, std::int64_t from, std::int64_t to) {
    for (std::int64_t t = from; t < to; t += 16) p.Step(count, t);
    return p.Step(count, to);
}

// ---- The rupee pop-up ----------------------------------------------------------------------------------------------

TEST_CASE("rupee pop-up: switches") {
    CHECK(CoopLocalRupeePop::On(nullptr));
    CHECK(CoopLocalRupeePop::On("1"));
    CHECK_FALSE(CoopLocalRupeePop::On("0"));
    CHECK(CoopLocalRupeePop::AtFrom(nullptr) == CoopLocalRupeePop::At::top);
    CHECK(CoopLocalRupeePop::AtFrom("bottom") == CoopLocalRupeePop::At::bottom);
    CHECK(CoopLocalRupeePop::AtFrom("x") == CoopLocalRupeePop::At::top);
    // Pop-ups on: player 1's half is the game's own; the module's only when asked for.
    CHECK_FALSE(CoopLocalRupeePop::P1Module(true, nullptr));
    CHECK_FALSE(CoopLocalRupeePop::P1Module(true, "0"));
    CHECK(CoopLocalRupeePop::P1Module(true, "1"));
    // Pop-ups off: as before (on unless "0").
    CHECK(CoopLocalRupeePop::P1Module(false, nullptr));
    CHECK_FALSE(CoopLocalRupeePop::P1Module(false, "0"));
}

TEST_CASE("rupee pop-up: never at rest, nor for the first count read") {
    CoopLocalRupeePop::Pop p;
    CHECK(p.Step(-1, 0) == 0.0f);          // (not read yet)
    CHECK(p.Step(25, 100) == 0.0f);        // (the first count: joining, a load)
    for (std::int64_t t = 200; t < 60000; t += 500) CHECK(p.Step(25, t) == 0.0f);   // (the same count: at rest)
    CHECK(p.Count() == 25);
}

TEST_CASE("rupee pop-up: shown on a change, held, then faded out") {
    CoopLocalRupeePop::Pop p;
    p.Step(10, 0);
    CHECK(p.Step(11, 1000) == 1.0f);                                         // (a green rupee picked up)
    CHECK(p.Count() == 11);
    CHECK(Run(p, 11, 1000, 1000 + CoopLocalRupeePop::kHoldMs) == 1.0f);      // (held)
    const float mid = Run(p, 11, 1000 + CoopLocalRupeePop::kHoldMs, 1000 + CoopLocalRupeePop::kHoldMs + CoopLocalRupeePop::kFadeMs / 2);
    CHECK(mid == doctest::Approx(0.5f));                                     // (fading)
    CHECK(Run(p, 11, 1000 + CoopLocalRupeePop::kHoldMs + CoopLocalRupeePop::kFadeMs / 2,
              1000 + CoopLocalRupeePop::kHoldMs + CoopLocalRupeePop::kFadeMs) == 0.0f);   // (gone)
    CHECK(Run(p, 11, 1000 + CoopLocalRupeePop::kHoldMs + CoopLocalRupeePop::kFadeMs, 100000) == 0.0f);   // (and it stays gone)
}

TEST_CASE("rupee pop-up: each change holds it again, an unread count changes nothing") {
    CoopLocalRupeePop::Pop p;
    p.Step(0, 0);
    p.Step(5, 1000);
    CHECK(Run(p, -1, 1000, 2000) == 1.0f);   // (unread: kept as it was)
    CHECK(Run(p, 5, 2000, 3400) == 1.0f);
    CHECK(Run(p, 10, 3500, 3500) == 1.0f);   // (another pickup while shown)
    CHECK(Run(p, 10, 3500, 3500 + CoopLocalRupeePop::kHoldMs) == 1.0f);
    CHECK(Run(p, 10, 3500 + CoopLocalRupeePop::kHoldMs, 3500 + CoopLocalRupeePop::kHoldMs + CoopLocalRupeePop::kFadeMs + 1) == 0.0f);
    CHECK(Run(p, 10, 3500 + CoopLocalRupeePop::kHoldMs + CoopLocalRupeePop::kFadeMs + 1, 19990) == 0.0f);
    CHECK(p.Step(4, 20000) == 1.0f);   // (spent in a shop: a change too)
    p.Reset();
    CHECK(p.Step(9, 20001) == 0.0f);   // (after a reset the next count is a first one: no pop-up)
    CHECK(p.Step(8, 20002) == 1.0f);
}

TEST_CASE("rupee pop-up: a change across a gap in the HUD's draws pops nothing (review S2)") {
    CoopLocalRupeePop::Pop p;
    CHECK(Run(p, 40, 0, 2000) == 0.0f);
    // The split went whole for a while (a load, a rejoin, player 2 left): the next count is a first one.
    CHECK(p.Step(12, 2000 + CoopLocalRupeePop::kGapMs + 1) == 0.0f);
    CHECK(p.Count() == 12);
    CHECK(Run(p, 12, 3002, 6000) == 0.0f);
    // A gap of exactly kGapMs is not one (a hitch): the change pops.
    CHECK(p.Step(13, 6000 + CoopLocalRupeePop::kGapMs) == 1.0f);
    // A shown pop-up is gone after a gap too.
    CHECK(p.Step(13, 6000 + 3 * CoopLocalRupeePop::kGapMs) == 0.0f);
    // A clock that goes back (never on a steady clock): a first count again, no pop-up.
    CHECK(Run(p, 13, 9000, 9100) == 0.0f);
    CHECK(p.Step(14, 100) == 0.0f);
    CHECK(p.Step(15, 116) == 1.0f);
}

TEST_CASE("rupee pop-up: placed at the game's NumDisplay_00 place, or hudfit's bottom left") {
    const Box hud{960, 0, 960, 540};   // (player 2's HUD box side by side: the half's width, the top half)
    const auto top = CoopLocalRupeePop::Place(hud, 123, 1.0f, CoopLocalRupeePop::At::top);
    REQUIRE(top);
    const float u = 540.0f / 720.0f;
    // The counter's middle at (1040, 51) of the grid: the icon left of it, the count right of it.
    CHECK(top->icon.at.x + top->icon.at.w <= hud.x + CoopLocalRupeePop::kNumX * u);
    CHECK(top->text.x >= hud.x + CoopLocalRupeePop::kNumX * u);
    CHECK(top->icon.at.y + top->icon.at.h * 0.5f == doctest::Approx(hud.y + CoopLocalRupeePop::kNumY * u));
    CHECK(top->text.s == "123");
    CHECK(top->icon.art == CoopLocalHud::Art::Rupee);
    CHECK((top->icon.tint >> 24) == 0xFFu);
    // Top right, left of player 2's B button (the B button's left edge: 1280 - 44 - 64 - 12 - 64 = 1096 of the grid).
    CHECK(top->text.x < hud.x + 1096.0f * u);
    CHECK(top->icon.at.x > hud.x + hud.w * 0.6f);
    // Fading: the icon's alpha follows.
    const auto half = CoopLocalRupeePop::Place(hud, 5, 0.5f, CoopLocalRupeePop::At::top);
    REQUIRE(half);
    CHECK((half->icon.tint >> 24) == 128u);
    CHECK(half->alpha == doctest::Approx(0.5f));
    // Bottom: hudfit's place in its low box.
    const Box low{960, 540, 960, 540};
    const auto bottom = CoopLocalRupeePop::Place(low, 7, 1.0f, CoopLocalRupeePop::At::bottom);
    REQUIRE(bottom);
    CHECK(bottom->icon.at.x == doctest::Approx(low.x + CoopLocalHud::kRupeeX * u));
    CHECK(bottom->icon.at.y + bottom->icon.at.h == doctest::Approx(low.y + low.h - CoopLocalHud::kRupeeBottom * u));
    // Nothing at alpha 0, for no count, or for no box.
    CHECK_FALSE(CoopLocalRupeePop::Place(hud, 5, 0.0f, CoopLocalRupeePop::At::top));
    CHECK_FALSE(CoopLocalRupeePop::Place(hud, -1, 1.0f, CoopLocalRupeePop::At::top));
    CHECK_FALSE(CoopLocalRupeePop::Place(Box{}, 5, 1.0f, CoopLocalRupeePop::At::top));
    // At most 9999 (the wallet's most is 999; a bad read never draws a long number).
    CHECK(CoopLocalRupeePop::Place(hud, 123456, 1.0f, CoopLocalRupeePop::At::top)->text.s == "9999");
}

TEST_CASE("rupee pop-up: player 1's view from player 2's") {
    const auto side = CoopLocalRupeePop::P1ViewFrom(Box{962, 0, 958, 1080}, 1920, 1080);
    REQUIRE(side);
    CHECK(*side == Box{0, 0, 962, 1080});
    const auto stacked = CoopLocalRupeePop::P1ViewFrom(Box{0, 541, 1920, 539}, 1920, 1080);
    REQUIRE(stacked);
    CHECK(*stacked == Box{0, 0, 1920, 541});
    CHECK_FALSE(CoopLocalRupeePop::P1ViewFrom(Box{0, 0, 1920, 1080}, 1920, 1080));   // (whole: none)
    CHECK_FALSE(CoopLocalRupeePop::P1ViewFrom(Box{}, 1920, 1080));
}

// ---- Player 2's d-pad row ------------------------------------------------------------------------------------------

TEST_CASE("d-pad row: switches") {
    using CoopLocalDpadRow::Mode;
    CHECK(CoopLocalDpadRow::ModeFrom(nullptr) == Mode::automatic);
    CHECK(CoopLocalDpadRow::ModeFrom("1") == Mode::automatic);
    CHECK(CoopLocalDpadRow::ModeFrom("0") == Mode::off);
    CHECK(CoopLocalDpadRow::ModeFrom("always") == Mode::always);
    CHECK(CoopLocalDpadRow::FairyFrom("1"));
    CHECK_FALSE(CoopLocalDpadRow::FairyFrom(nullptr));
    CHECK_FALSE(CoopLocalDpadRow::FairyFrom(""));
    CHECK_FALSE(CoopLocalDpadRow::FairyFrom("0"));
}

TEST_CASE("d-pad row: her fairy's tint") {
    // Kokiri (A4 1E 1D) at 0.6 over white: r 255*0.4 + 164*0.6 = 200, g 102 + 18 = 120, b 102 + 17.4 = 119.
    const std::uint32_t k = CoopLocalDpadRow::FairyTint(nullptr, nullptr);
    CHECK((k & 0xFFu) == 200u);
    CHECK(((k >> 8) & 0xFFu) == 120u);
    CHECK(((k >> 16) & 0xFFu) == 119u);
    CHECK((k >> 24) == 0xFFu);
    CHECK(CoopLocalDpadRow::FairyTint("kokiri", nullptr) == k);
    CHECK(CoopLocalDpadRow::FairyTint("0", nullptr) == 0xFFFFFFFFu);
    CHECK(CoopLocalDpadRow::FairyTint("off", nullptr) == 0xFFFFFFFFu);
    CHECK(CoopLocalDpadRow::FairyTint("#00FF00", "1") == 0xFF00FF00u);
    CHECK(CoopLocalDpadRow::FairyTint("0000ff", "1") == 0xFFFF0000u);
    CHECK(CoopLocalDpadRow::FairyTint("zzzzzz", nullptr) == k);    // (not a colour: Kokiri)
    CHECK(CoopLocalDpadRow::FairyTint(nullptr, "7") == k);         // (a strength out of range: 0.6)
}

TEST_CASE("d-pad row: the Ocarina's icon") {
    CHECK(CoopLocalDpadRow::OcarinaIcon("Item_Ocarina_Fairy") == "Item_Ocarina_Fairy");
    CHECK(CoopLocalDpadRow::OcarinaIcon("Item_Ocarina_Time") == "Item_Ocarina_Time");
    CHECK(CoopLocalDpadRow::OcarinaIcon("").empty());
    CHECK(CoopLocalDpadRow::OcarinaIcon("Item_Ocarina_Fairy_Holder").empty());
}

TEST_CASE("d-pad row: when it is shown") {
    using CoopLocalDpadRow::Mode;
    CoopLocalDpadRow::State s;
    CHECK_FALSE(CoopLocalDpadRow::Shown(Mode::automatic, s));   // (no Ocarina: the rounds' saves, as the game's)
    CHECK(CoopLocalDpadRow::Shown(Mode::always, s));
    s.ocarina = "Item_Ocarina_Fairy";
    CHECK(CoopLocalDpadRow::Shown(Mode::automatic, s));
    CHECK_FALSE(CoopLocalDpadRow::Shown(Mode::off, s));
    s.b = CoopLocalHud::BLook::dim;                              // (swimming: the row stays)
    CHECK(CoopLocalDpadRow::Shown(Mode::automatic, s));
    s.b = CoopLocalHud::BLook::hidden;                           // (an event, the Ocarina played: the HUD is away)
    CHECK_FALSE(CoopLocalDpadRow::Shown(Mode::automatic, s));
    CHECK_FALSE(CoopLocalDpadRow::Shown(Mode::always, s));
}

TEST_CASE("d-pad row: under her hearts, as in ChaoticSPARTAN1's photo") {
    const Box hud{960, 0, 960, 540};
    const float u = 540.0f / 720.0f;
    CoopLocalDpadRow::State s;
    s.ocarina = "Item_Ocarina_Fairy";
    s.fairy = true;
    s.max_life = 12;   // (three hearts: one row)
    const CoopLocalDpadRow::Row row = CoopLocalDpadRow::Place(hud, s, 0xFF7778C8u);
    CHECK(row.y == doctest::Approx(hud.y + CoopLocalDpadRow::kRowY * u));
    // Below the hearts (their middle at 51 of the grid, 45 across), above the middle of the HUD.
    CHECK(row.y - CoopLocalDpadRow::kOcarinaPx * 0.5f * u > hud.y + (CoopLocalHud::kHeartY + CoopLocalHud::kHeartPx * 0.5f) * u);
    CHECK(row.y < hud.y + hud.h * 0.5f);
    // Left to right: the Ocarina, the d-pad, the fairy (flare under body); the Ocarina starts left of the first heart.
    REQUIRE(row.pics.size() == 3);
    CHECK(row.pics[0].file == "icons/Item_Ocarina_Fairy.png");
    CHECK(row.pics[1].file == "fairy-flare.png");
    CHECK(row.pics[2].file == "fairy-body.png");
    CHECK(row.pics[0].at.x < hud.x + (CoopLocalHud::kHeartX - CoopLocalHud::kHeartPx * 0.5f) * u + 1.0f);
    CHECK(row.pics[0].at.x + row.pics[0].at.w * 0.5f == doctest::Approx(hud.x + CoopLocalDpadRow::kOcarinaX * u));
    CHECK(row.pics[2].at.x + row.pics[2].at.w * 0.5f == doctest::Approx(hud.x + CoopLocalDpadRow::kFairyX * u));
    CHECK(row.pics[2].tint == 0xFF7778C8u);
    CHECK((row.pics[1].tint >> 24) == CoopLocalDpadRow::kFlareAlpha);
    CHECK((row.pics[1].tint & 0x00FFFFFFu) == (0xFF7778C8u & 0x00FFFFFFu));
    CHECK(row.pics[1].at.w > row.pics[2].at.w);
    // The d-pad: four rims, then four white dots, around its middle, between the Ocarina and the fairy.
    REQUIRE(row.dots.size() == 8);
    float sx = 0, sy = 0;
    for (int i = 4; i < 8; i++) sx += row.dots[static_cast<std::size_t>(i)].x, sy += row.dots[static_cast<std::size_t>(i)].y;
    CHECK(sx / 4 == doctest::Approx(hud.x + CoopLocalDpadRow::kCrossX * u));
    CHECK(sy / 4 == doctest::Approx(row.y));
    CHECK(row.dots[0].rgba == CoopLocalDpadRow::kDotRim);
    CHECK(row.dots[4].rgba == CoopLocalDpadRow::kDotFill);
    CHECK(row.dots[0].r > row.dots[4].r);
    CHECK(sx / 4 > row.pics[0].at.x + row.pics[0].at.w * 0.5f);
    CHECK(sx / 4 < row.pics[2].at.x + row.pics[2].at.w * 0.5f);
}

TEST_CASE("d-pad row: no Ocarina, no fairy, pushed down by the magic bar and a second heart row") {
    const Box hud{0, 0, 1280, 720};
    CoopLocalDpadRow::State s;   // ("always": the d-pad alone)
    const auto bare = CoopLocalDpadRow::Place(hud, s);
    CHECK(bare.pics.empty());
    CHECK(bare.dots.size() == 8);
    CHECK(bare.y == doctest::Approx(CoopLocalDpadRow::kRowY));
    s.mp_max = 48;
    CHECK(CoopLocalDpadRow::RowY(s) == doctest::Approx(CoopLocalDpadRow::kRowY + CoopLocalHud::kMpGap + CoopLocalHud::kMpH));
    s.mp_max = -1;
    s.max_life = 4 * 11;   // (eleven hearts: two rows)
    CHECK(CoopLocalDpadRow::RowY(s) == doctest::Approx(CoopLocalDpadRow::kRowY + CoopLocalHeartsFx::RowStep()));   // (rc2hud-0)
    s.max_life = 4 * 10;
    CHECK(CoopLocalDpadRow::RowY(s) == doctest::Approx(CoopLocalDpadRow::kRowY));
    CHECK(CoopLocalDpadRow::Place(Box{}, s).dots.empty());
}

TEST_CASE("d-pad row: the board goes stale") {
    CoopLocalDpadRow::Board b;
    const auto t0 = CoopLocalDpadRow::Board::Clock::now();
    CHECK_FALSE(b.Get(t0));
    b.Set("Item_Ocarina_Time", t0);
    CHECK(b.Get(t0 + std::chrono::milliseconds(500)).value_or("") == "Item_Ocarina_Time");
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(CoopLocalDpadRow::Board::kStaleMs + 1)));
}

// ---- (review B2) Not over a quick swap carousel ------------------------------------------------------------------

TEST_CASE("hud2 gate: its switch") {
    CHECK(CoopLocalHud2Gate::On(nullptr));
    CHECK(CoopLocalHud2Gate::On("1"));
    CHECK_FALSE(CoopLocalHud2Gate::On("0"));
}

TEST_CASE("hud2 gate: no piece in a half whose player has a carousel up (rc2ui-hud's board)") {
    CoopLocalGuides::CarouselBoard b;
    const std::int64_t t = 50000;
    // Nothing published: both halves free.
    CHECK(CoopLocalHud2Gate::Free(0, true, b, t));
    CHECK(CoopLocalHud2Gate::Free(1, true, b, t));
    // Player 2's carousel in her half: her row, her pop-up and her minimap marks wait; player 1's half is free
    // (his own pop-up with LICHII_COOP_LOCAL_P1_RUPEES=1).
    b.Set(1, false, t);
    CHECK(CoopLocalHud2Gate::Free(0, true, b, t + 10));
    CHECK_FALSE(CoopLocalHud2Gate::Free(1, true, b, t + 10));
    // Player 1's carousel: her marker over his minimap waits; hers are free.
    b.Set(0, false, t);
    CHECK_FALSE(CoopLocalHud2Gate::Free(0, true, b, t + 10));
    CHECK(CoopLocalHud2Gate::Free(1, true, b, t + 10));
    // A carousel not fitted into its owner's half covers both.
    b.Set(0, true, t);
    CHECK_FALSE(CoopLocalHud2Gate::Free(0, true, b, t + 10));
    CHECK_FALSE(CoopLocalHud2Gate::Free(1, true, b, t + 10));
    // The switch off: drawn as before.
    CHECK(CoopLocalHud2Gate::Free(0, false, b, t + 10));
    CHECK(CoopLocalHud2Gate::Free(1, false, b, t + 10));
    // Closed (the frame site publishes -1), cleared, or stale (the frame site stopped): free again.
    b.Set(-1, false, t + 20);
    CHECK(CoopLocalHud2Gate::Free(0, true, b, t + 30));
    CHECK(CoopLocalHud2Gate::Free(1, true, b, t + 30));
    b.Set(1, false, t + 40);
    b.Clear();
    CHECK(CoopLocalHud2Gate::Free(1, true, b, t + 50));
    b.Set(1, false, t + 60);
    CHECK(CoopLocalHud2Gate::Free(1, true, b, t + 60 + CoopLocalGuides::CarouselBoard::kStaleMs + 1));
}

TEST_CASE("hud2 gate: the pop-up's timer runs on under a carousel") {
    // Her carousel up while the count changes: nothing is drawn in her half (the gate), but the pop-up is still
    // stepped, so once it closes the counter shows only for what is left of the hold.
    CoopLocalGuides::CarouselBoard b;
    CoopLocalRupeePop::Pop p;
    Run(p, 50, 0, 1000);
    b.Set(1, false, 1000);
    CHECK(p.Step(45, 1016) == 1.0f);   // (spent: a pop-up is due)
    CHECK_FALSE(CoopLocalHud2Gate::Free(1, true, b, 1016));
    b.Set(-1, false, 2000);
    CHECK(Run(p, 45, 1016, 2000) == 1.0f);
    CHECK(CoopLocalHud2Gate::Free(1, true, b, 2000));
    CHECK(Run(p, 45, 2000, 1016 + CoopLocalRupeePop::kHoldMs + CoopLocalRupeePop::kFadeMs) == 0.0f);
}

}  // namespace
