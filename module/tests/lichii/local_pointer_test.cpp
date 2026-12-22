// Tests for player 1's aim pointer in split screen (lichii/hook/coop_local_pointer.h, stream rc2hud-15, ledger B042):
// the game's UIPointerScreen centred in player 1's half, and player 2's module reticle (rc2ui-aim) centred in hers.
#include <ostream>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>

#include <doctest/doctest.h>

#include "coop_local_pointer.h"
#include "coop_local_quickswap.h"

namespace {

using namespace CoopLocalPointer;
using CoopLocalHud::FitMode;
using CoopLocalLayout::Rect;

constexpr int kW = 1920, kH = 1080;
const Rect kLeft{0, 0, 960, 1080}, kTop{0, 0, 1920, 540};

// Where a point of the game's 3840 x 2160 layout (from its centre, y up) lands in the window (pixels, y down).
struct Px {
    double x, y;
};
Px Land(const CoopLocalSplit::Fit& f, double lx, double ly) {
    const double cx = lx / 1920.0, cy = ly / 1080.0;
    return {(f.sx * cx + f.tx + 1) * 0.5 * kW, (1 - (f.sy * cy + f.ty)) * 0.5 * kH};
}

}  // namespace

TEST_CASE("pointer: the vtable is UIPointerScreen's, and no anchor-table screen shares it") {
    CHECK(kPointerScreen == 0x84c0bea0ull);
    CHECK(CoopLocalHudAnchor::ScreenOf(kPointerScreen) == nullptr);   // (why it took the top box before)
    CHECK(CoopLocalHudAnchor::AnchorOf(kPointerScreen) == CoopLocalHudAnchor::kTop);
}

TEST_CASE("pointer: side by side, player 1's reticle is the middle of his half, not y 270") {
    const auto f = P1Fit(kPointerScreen, true, true, kLeft, kW, kH, FitMode::Keep);
    REQUIRE(f);
    const Point c = CentreOf(*f, kW, kH);
    CHECK(c.x == doctest::Approx(480.0));
    CHECK(c.y == doctest::Approx(540.0));
    // Today's place (the anchor table's top box) for comparison: y 270.
    const auto old = CoopLocalHudAnchor::P1FitFor(kLeft, kW, kH, FitMode::Keep, kPointerScreen, true);
    CHECK(CentreOf(old, kW, kH).y == doctest::Approx(270.0));
    CHECK(CentreOf(old, kW, kH).x == doctest::Approx(480.0));
    // The keep fit's scale: the same as every other HUD screen in his half (box 960 x 540: a quarter of 3840 x 2160).
    CHECK(f->sx == doctest::Approx(0.5));
    CHECK(f->sy == doctest::Approx(0.5));
    CHECK(f->sx == doctest::Approx(old.sx));
}

TEST_CASE("pointer: the reticle's pieces keep their shape and stay inside his half") {
    const auto f = P1Fit(kPointerScreen, true, true, kLeft, kW, kH, FitMode::Keep);
    REQUIRE(f);
    // Pointer_00: the boomerang marks are pushed 300 units out, the arrow lines 60, the arrow's focus 48.
    const Px up = Land(*f, 0, 300), down = Land(*f, 0, -300), left = Land(*f, -300, 0), right = Land(*f, 300, 0);
    CHECK(up.y == doctest::Approx(540.0 - 75.0));
    CHECK(down.y == doctest::Approx(540.0 + 75.0));
    CHECK(left.x == doctest::Approx(480.0 - 75.0));
    CHECK(right.x == doctest::Approx(480.0 + 75.0));
    // Square: as far up as sideways (no stretch).
    CHECK((540.0 - up.y) == doctest::Approx(right.x - 480.0));
    CHECK(left.x > 0.0);
    CHECK(right.x < 960.0);
}

TEST_CASE("pointer: stacked, his half is the top one and the reticle is its middle") {
    const auto f = P1Fit(kPointerScreen, true, true, kTop, kW, kH, FitMode::Keep);
    REQUIRE(f);
    const Point c = CentreOf(*f, kW, kH);
    CHECK(c.x == doctest::Approx(960.0));
    CHECK(c.y == doctest::Approx(270.0));
}

TEST_CASE("pointer: the stretch fit keeps the middle too") {
    const auto f = P1Fit(kPointerScreen, true, true, kLeft, kW, kH, FitMode::Stretch);
    REQUIRE(f);
    const Point c = CentreOf(*f, kW, kH);
    CHECK(c.x == doctest::Approx(480.0));
    CHECK(c.y == doctest::Approx(540.0));
}

TEST_CASE("pointer: the views as the split places them, at the window sizes we run") {
    for (const auto& [w, h] : {std::pair{1920, 1080}, std::pair{2048, 1152}, std::pair{3840, 2160}, std::pair{1280, 720}}) {
        const auto side = CoopLocalLayout::Place(2, CoopLocalLayout::Split::Side, w, h);
        REQUIRE(side.count == 2);
        const Rect v = side.rect[0];
        const auto f = P1Fit(kPointerScreen, true, true, v, w, h, FitMode::Keep);
        REQUIRE(f);
        const Point c = CentreOf(*f, w, h);
        CHECK(c.x == doctest::Approx(v.x + v.w * 0.5).epsilon(0.002));
        CHECK(c.y == doctest::Approx(v.y + v.h * 0.5).epsilon(0.002));
        const auto stacked = CoopLocalLayout::Place(2, CoopLocalLayout::Split::Stacked, w, h);
        REQUIRE(stacked.count == 2);
        const auto g = P1Fit(kPointerScreen, true, true, stacked.rect[0], w, h, FitMode::Keep);
        REQUIRE(g);
        CHECK(CentreOf(*g, w, h).x == doctest::Approx(stacked.rect[0].x + stacked.rect[0].w * 0.5).epsilon(0.002));
        CHECK(CentreOf(*g, w, h).y == doctest::Approx(stacked.rect[0].y + stacked.rect[0].h * 0.5).epsilon(0.002));
    }
}

TEST_CASE("pointer: off-switch, not split, other screens, unusable views: no say") {
    CHECK_FALSE(P1Fit(kPointerScreen, false, true, kLeft, kW, kH, FitMode::Keep));     // switch off
    CHECK_FALSE(P1Fit(kPointerScreen, true, false, kLeft, kW, kH, FitMode::Keep));     // whole picture
    CHECK_FALSE(P1Fit(0x84c0b710, true, true, kLeft, kW, kH, FitMode::Keep));          // PlayerStatus_00
    CHECK_FALSE(P1Fit(0x84c0baa8, true, true, kLeft, kW, kH, FitMode::Keep));          // UIPlusMenuScreen
    CHECK_FALSE(P1Fit(0x84c0c238, true, true, kLeft, kW, kH, FitMode::Keep));          // UIReadyGoScreen
    CHECK_FALSE(P1Fit(kPointerScreen, true, true, Rect{}, kW, kH, FitMode::Keep));
    CHECK_FALSE(P1Fit(kPointerScreen, true, true, kLeft, 0, kH, FitMode::Keep));
    CHECK_FALSE(P1Fit(kPointerScreen, true, true, kLeft, kW, 0, FitMode::Keep));
}

TEST_CASE("pointer: the switch reads 0 as off, anything else as on") {
    CHECK(On(nullptr));
    CHECK(On("1"));
    CHECK(On("on"));
    CHECK_FALSE(On("0"));
}

TEST_CASE("pointer: without this rule the quick swap and prompt rules could take it to player 2's half") {
    // (why the rule runs first) Not in the anchor table = a carousel part: with her carousel up it is fitted into her
    // view, and F6b/F6c fit a fresh one into her view as a prompt.
    CHECK(CoopLocalQuickSwap::RoleOf(kPointerScreen) == CoopLocalQuickSwap::Role::carousel);
    CoopLocalQuickSwap::Switches sw;
    const auto views = CoopLocalQuickSwap::ViewsFor(2, CoopLocalLayout::Split::Side, kW, kH);
    REQUIRE(views.count == 2);
    const auto carousel = CoopLocalQuickSwap::FitFor(sw, kPointerScreen, 1, 0, views, true, FitMode::Keep, true, false);
    if (sw.half) {
        REQUIRE(carousel);
        CHECK(CentreOf(*carousel, kW, kH).x > 960.0);   // (her half)
    }
    const auto prompt = CoopLocalQuickSwap::FitFor(sw, kPointerScreen, -1, 1, views, true, FitMode::Keep, true, true);
    if (sw.prompt_owner && sw.prompt_fresh) {
        REQUIRE(prompt);
        CHECK(CentreOf(*prompt, kW, kH).x > 960.0);
    }
    // This rule's answer does not depend on either: always his half.
    const auto f = P1Fit(kPointerScreen, true, true, views.rect[0], kW, kH, FitMode::Keep);
    REQUIRE(f);
    CHECK(CentreOf(*f, kW, kH).x == doctest::Approx(480.0));
}

TEST_CASE("pointer: player 2's reticle (rc2ui-aim) is the middle of her view, as his is of his") {
    // rc2ui-aim draws hers at the centre of CoopLocalHud::P2View (the window part beside his view). Side by side, his
    // world layer rect is the left half of 1280 x 720.
    const auto her = CoopLocalHud::P2View(0, 0, CoopLocalHud::kLayerW * 0.5f, CoopLocalHud::kLayerH, kW, kH);
    REQUIRE(her);
    CHECK(her->x + her->w * 0.5f == doctest::Approx(1440.0f));
    CHECK(her->y + her->h * 0.5f == doctest::Approx(540.0f));
    const auto f = P1Fit(kPointerScreen, true, true, kLeft, kW, kH, FitMode::Keep);
    REQUIRE(f);
    const Point his = CentreOf(*f, kW, kH);
    // Mirror images: the same height, each the middle of its own half.
    CHECK(his.y == doctest::Approx(her->y + her->h * 0.5f));
    CHECK(his.x + 960.0 == doctest::Approx(her->x + her->w * 0.5f));
}

TEST_CASE("pointer: the probe says each new run once, at most kRunsSaid runs") {
    Said s;
    CHECK_FALSE(s.NewRun(std::nullopt));
    CHECK(s.NewRun(100));
    CHECK_FALSE(s.NewRun(100));   // (the same run, next frames)
    CHECK(s.NewRun(250));
    CHECK(s.Count() == 2);
    for (std::uint64_t r = 1000; r < 1100; r++) s.NewRun(r);
    CHECK(s.Count() == kRunsSaid);
    CHECK_FALSE(s.NewRun(5000));
    CHECK(s.NewRun(0) == false);   // (full)
}

TEST_CASE("pointer: the probe line names the screen, the frame and the centre") {
    const auto f = P1Fit(kPointerScreen, true, true, kLeft, kW, kH, FitMode::Keep);
    REQUIRE(f);
    char line[300];
    const int n = Line(line, sizeof line, 77, 80, *f, kW, kH, kLeft);
    REQUIRE(n > 0);
    REQUIRE(n < static_cast<int>(sizeof line));
    const std::string s(line);
    CHECK(s.find("UIPointerScreen 0x84c0bea0") != std::string::npos);
    CHECK(s.find("since frame 77") != std::string::npos);
    CHECK(s.find("at 480,540 of 1920x1080") != std::string::npos);
    CHECK(s.find(';') == std::string::npos);
}
