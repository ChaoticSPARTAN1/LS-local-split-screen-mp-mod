// Tests for split screen's full-size HUD on the rc2ui-hud + rc2ui-hud2 stack (stream rc2-auto-7, ledger bug 7; credit
// ChaoticSPARTAN1): player 2's minimap picture (coop_local_minimap.h PictureBox), her guide (coop_local_guides.h Lay),
// her rupee pop-up (coop_local_rupee_pop.h Place) and her d-pad row (coop_local_dpad_row.h Place) at the whole
// picture's size in her half.
#include <ostream>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "coop_local_dpad_row.h"
#include "coop_local_guides.h"
#include "coop_local_minimap.h"
#include "coop_local_rupee_pop.h"

namespace {
using CoopLocalHud::Box;
const Box kRightBox{960, 0, 960, 1080}, kLeftBox{0, 0, 960, 1080}, kWholeBox{0, 0, 1920, 1080};
}  // namespace

TEST_CASE("local hud full stack: her minimap picture at the whole picture's size and place, from her half's right edge") {
    const Box old = CoopLocalMinimap::PictureBox(kRightBox, 1920, 1080, 512, 512);
    const Box full = CoopLocalMinimap::PictureBox(kRightBox, 1920, 1080, 512, 512, true);
    const Box whole = CoopLocalMinimap::PictureBox(kWholeBox, 1920, 1080, 512, 512);
    CHECK(full.w == doctest::Approx(old.w * 2));
    CHECK(full.w == doctest::Approx(whole.w));
    CHECK(1920 - (full.x + full.w) == doctest::Approx(1920 - (whole.x + whole.w)));
    CHECK(full.y == doctest::Approx(whole.y));
    CHECK(full.x >= 960);
    // player 1's game minimap at full size: the same place in his half, measured from its right edge
    const Box p1 = CoopLocalMinimap::PictureBox(kLeftBox, 1920, 1080, 512, 512, true);
    CHECK(960 - (p1.x + p1.w) == doctest::Approx(1920 - (whole.x + whole.w)));
    CHECK(p1.w == doctest::Approx(whole.w));
}

TEST_CASE("local hud full stack: her marker over his minimap follows the size his minimap really has") {
    // (review 2, nit 2: coop_local_map_marks_draw.h OnP1Map gives PictureBox CoopLocalHudAnchor::P1SidesFullNow(). The
    // game's minimap is at full size only with the sides' switch, the anchors and the keep fit; else the old place)
    using CoopLocalHud::FitMode;
    const Box old = CoopLocalMinimap::PictureBox(kLeftBox, 1920, 1080, 512, 512);
    const Box full = CoopLocalMinimap::PictureBox(kLeftBox, 1920, 1080, 512, 512, true);
    const auto at = [&](bool sides, bool anchor, FitMode mode) {
        return CoopLocalMinimap::PictureBox(kLeftBox, 1920, 1080, 512, 512, CoopLocalHudAnchor::P1SidesFull(sides, anchor, mode));
    };
    CHECK(at(true, true, FitMode::Keep) == full);
    CHECK(at(false, true, FitMode::Keep) == old);
    CHECK(at(true, false, FitMode::Keep) == old);      // (LICHII_COOP_LOCAL_HUD_ANCHOR=0: his minimap is not full)
    CHECK(at(true, true, FitMode::Stretch) == old);    // (LICHII_COOP_LOCAL_HUD_FIT=stretch: nor then)
    CHECK(full.w == doctest::Approx(old.w * 2));
}

TEST_CASE("local hud full stack: her rupee pop-up at the top right of her half at full size") {
    const Box right = CoopLocalHudAnchor::P2HudRight(kRightBox, 1920, 1080, true);
    const auto full = CoopLocalRupeePop::Place(right, 25, 1.0f, CoopLocalRupeePop::At::top);
    const auto whole = CoopLocalRupeePop::Place(kWholeBox, 25, 1.0f, CoopLocalRupeePop::At::top);
    const auto old = CoopLocalRupeePop::Place(CoopLocalHud::HudBox(kRightBox, 1920, 1080), 25, 1.0f, CoopLocalRupeePop::At::top);
    REQUIRE(full);
    REQUIRE(whole);
    REQUIRE(old);
    CHECK(full->icon.at.x == doctest::Approx(whole->icon.at.x));
    CHECK(full->icon.at.w == doctest::Approx(whole->icon.at.w));
    CHECK(full->icon.at.w == doctest::Approx(old->icon.at.w * 2));
    CHECK(full->icon.at.x > 960);
    CHECK(full->text.px == doctest::Approx(old->text.px * 2));
    // the left box (now.hud at full size) would put it off the window: the right one is the one to use
    const auto wrong = CoopLocalRupeePop::Place(CoopLocalHudAnchor::P2Hud(kRightBox, 1920, 1080, true), 25, 1.0f, CoopLocalRupeePop::At::top);
    REQUIRE(wrong);
    CHECK(wrong->icon.at.x > 1920);
}

TEST_CASE("local hud full stack: her d-pad row under her full-size hearts, inside her half") {
    CoopLocalDpadRow::State s;
    s.ocarina = "Item_Ocarina_Fairy";
    s.fairy = true;
    s.max_life = 12, s.mp_max = 0;
    const CoopLocalDpadRow::Row old = CoopLocalDpadRow::Place(CoopLocalHud::HudBox(kRightBox, 1920, 1080), s);
    const CoopLocalDpadRow::Row full = CoopLocalDpadRow::Place(CoopLocalHudAnchor::P2Hud(kRightBox, 1920, 1080, true), s);
    const CoopLocalDpadRow::Row whole = CoopLocalDpadRow::Place(kWholeBox, s);
    REQUIRE(!full.pics.empty());
    REQUIRE(full.pics.size() == old.pics.size());
    REQUIRE(full.pics.size() == whole.pics.size());
    for (std::size_t i = 0; i < full.pics.size(); i++) {
        CHECK(full.pics[i].at.w == doctest::Approx(old.pics[i].at.w * 2));
        CHECK(full.pics[i].at.x - 960 == doctest::Approx(whole.pics[i].at.x));
        CHECK(full.pics[i].at.y == doctest::Approx(whole.pics[i].at.y));
        CHECK(full.pics[i].at.x + full.pics[i].at.w <= 1920);
    }
}

TEST_CASE("local hud full stack: each player's guide at the whole picture's size, in the middle of its half") {
    const auto words = [](std::string_view label) -> std::optional<std::string> {
        if (label == "Accelerate") return std::string("Dash");
        if (label == "Dive") return std::string("Dive");
        return std::nullopt;
    };
    const auto width = [](const std::string& s, float px) { return static_cast<float>(s.size()) * px * 0.5f; };
    const auto old = CoopLocalGuides::Lay(kRightBox, 1920, 1080, CoopLocalGuides::Guide::swim, words, "Hold", width);
    const auto full = CoopLocalGuides::Lay(kRightBox, 1920, 1080, CoopLocalGuides::Guide::swim, words, "Hold", width, true);
    const auto whole = CoopLocalGuides::Lay(kWholeBox, 1920, 1080, CoopLocalGuides::Guide::swim, words, "Hold", width);
    REQUIRE(old);
    REQUIRE(full);
    REQUIRE(whole);
    CHECK(full->back.w == doctest::Approx(old->back.w * 2));
    CHECK(full->back.w == doctest::Approx(whole->back.w));
    CHECK(full->back.x + full->back.w * 0.5f == doctest::Approx(1440));   // (the middle of her half)
    CHECK(full->back.y == doctest::Approx(whole->back.y));
    CHECK(full->back.x >= 960);
}
