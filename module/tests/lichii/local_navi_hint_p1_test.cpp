// Tests for player 1's Navi icon on rc2hud-1's module row (the joint patch of streams rc2hud-1 and rc2hud-3:
// lichii/hook/coop_local_p1_dpad.h + lichii/hook/coop_local_navi_hint.h). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_dpad_row.h"
#include "coop_local_navi_hint.h"
#include "coop_local_p1_dpad.h"

namespace {

namespace N = CoopLocalNaviHint;
namespace P = CoopLocalP1Dpad;

N::Seen Up() {
    N::Seen s;
    s.up = true, s.phase = 0.25f;
    return s;
}

TEST_CASE("navi p1 joint: the hint look goes where his row put his Navi, his row draws no glow of its own") {
    const CoopLocalHud::Box view{0.0f, 0.0f, 960.0f, 1080.0f};
    const CoopLocalDpadRow::State s = P::StateOf("Item_Ocarina_Time", 12, 48);
    REQUIRE(s.fairy);
    const CoopLocalDpadRow::Row row = P::Place(view, 1920.0f, 1080.0f, s);
    const CoopLocalDpadRow::Pic* navi = nullptr;
    for (const auto& p : row.pics) {
        CHECK(p.file != "fairy-flare.png");   // (the always-on glow, the game's hint look, is gone from his row)
        if (p.file == "fairy-rest.png") navi = &p;
    }
    REQUIRE(navi != nullptr);
    const auto at = N::SpotOf(P::HudBoxOf(view, 1920.0f, 1080.0f), s);
    REQUIRE(at.has_value());
    CHECK(at->cx == doctest::Approx(navi->at.x + navi->at.w * 0.5f));
    CHECK(at->cy == doctest::Approx(navi->at.y + navi->at.h * 0.5f));
    CHECK(at->px == doctest::Approx(navi->at.w));
    // (the draw takes the spot from the row it placed: the same, at each box his row can be on)
    for (const P::StatusFit fit : {P::StatusFit::old, P::StatusFit::full}) {
        const auto placed = P::PlaceOn(P::HudBoxOf(view, 1920.0f, 1080.0f, fit), s);
        const auto in = N::SpotIn(placed, P::kRestFile);
        const auto of = N::SpotOf(P::HudBoxOf(view, 1920.0f, 1080.0f, fit), s);
        REQUIRE(in.has_value());
        REQUIRE(of.has_value());
        CHECK(in->cx == doctest::Approx(of->cx));
        CHECK(in->cy == doctest::Approx(of->cy));
        CHECK(in->px == doctest::Approx(of->px));
    }
    // (off the window: no box, no row, no spot)
    CHECK_FALSE(N::SpotIn(P::PlaceOn(P::HudBoxOf(view, 1920.0f, 1080.0f, P::StatusFit::away), s), P::kRestFile).has_value());
}

TEST_CASE("navi p1 joint: nothing over his rest look by default, the game's hint look only while the hint is seen") {
    const N::Switches sw = N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    CHECK_FALSE(N::DecideFor(0, sw, std::nullopt).up);
    CHECK_FALSE(N::DecideFor(0, sw, N::Seen{}).up);
    CHECK(N::DecideFor(0, sw, Up()).up);
    CHECK(N::HintLayers(10, 10, 30, 0.0f, 0.0f, N::kP1Tint).empty());
    CHECK_FALSE(N::HintLayers(10, 10, 30, 1.0f, 0.25f, N::kP1Tint).empty());
    // his switch "rest": never; her half stays at rest at the same moment (own rule)
    CHECK_FALSE(N::DecideFor(0, N::SwitchesFrom(nullptr, nullptr, nullptr, nullptr, "rest", nullptr), Up()).up);
    CHECK_FALSE(N::DecideFor(1, sw, Up()).up);
}

}  // namespace
