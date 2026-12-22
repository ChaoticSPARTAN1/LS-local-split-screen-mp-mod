// Tests for the quick item swap's dark backdrop down to the bottom of its opener's half (lichii/hook/coop_local_qs_shade.h,
// stream rc2ui-dim): where the game's gradient stops under today's fit, what the overlay draws below and beside the
// carousel's box, when it draws it, and that it never reaches the other player's half. Credit: ChaoticSPARTAN1.
#include <ostream>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_qs_shade.h"

namespace {

using namespace CoopLocalQsShade;
using CoopLocalLayout::Split;

Switches Env(const std::map<std::string, std::string>& env) {
    return Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// Where a point of the game's 3840 x 2160 layout (from its centre, y up) lands in a window of w x h under a fit (as
// local_quickswap_test.cpp's Land).
struct Px {
    double x, y;
};
Px Land(const CoopLocalSplit::Fit& f, double lx, double ly, double w, double h) {
    const double fx = f.sx * (lx / 1920.0) + f.tx, fy = f.sy * (ly / 1080.0) + f.ty;
    return {(fx + 1) * 0.5 * w, (1 - fy) * 0.5 * h};
}

CoopLocalQuickSwap::Views Side(int w = 1920, int h = 1080) { return CoopLocalQuickSwap::ViewsFor(2, Split::Side, w, h); }
CoopLocalQuickSwap::Views Stacked(int w = 1920, int h = 1080) { return CoopLocalQuickSwap::ViewsFor(2, Split::Stacked, w, h); }

// The carousel screen's fit as the quick swap gives it today for `owner` (none: no view for that seat).
std::optional<CoopLocalSplit::Fit> FitOf(const CoopLocalQuickSwap::Views& v, int owner, int scale = 100) {
    const auto* r = v.Of(owner);
    if (r == nullptr) return std::nullopt;
    return CoopLocalQuickSwap::CarouselFit(*r, v.whole_w, v.whole_h, scale);
}
// The carousel is up for `owner`: its fit is placed and no gameplay view for 100 ms.
std::optional<Plan> Up(const CoopLocalQuickSwap::Views& v, int owner, const Switches& sw = {}, int scale = 100) {
    return Decide(sw, FitOf(v, owner, scale), owner, v, 10'100, 10'000, true);
}

bool Inside(const Band& b, float x0, float y0, float x1, float y1) {
    return b.x0 >= x0 - 0.01f && b.y0 >= y0 - 0.01f && b.x1 <= x1 + 0.01f && b.y1 <= y1 + 0.01f;
}
bool Overlaps(const Band& b, float x0, float y0, float x1, float y1) {
    return std::min(b.x1, x1) - std::max(b.x0, x0) > 0.01f && std::min(b.y1, y1) - std::max(b.y0, y0) > 0.01f;
}

}  // namespace

TEST_CASE("qs shade: switches, defaults and the environment") {
    const Switches d = Env({});
    CHECK(d.on);
    CHECK(d.alpha == 115);
    CHECK(d.top_pct == 50);
    CHECK(d.full_pct == 76);
    CHECK(d.gap_ms == 25);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_SHADE", "0"}}).on);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE", "1"}}).on);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE", ""}}).on);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE_ALPHA", "140"}}).alpha == 140);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE_ALPHA", "999"}}).alpha == 255);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE_ALPHA", "-4"}}).alpha == 0);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE_ALPHA", "x"}}).alpha == 115);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE_MS", "5"}}).gap_ms == 10);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_SHADE_MS", "400"}}).gap_ms == 250);
    // (a ramp that would end before it starts ends one percent after it)
    const Switches r = Env({{"LICHII_COOP_LOCAL_QS_SHADE_TOP", "80"}, {"LICHII_COOP_LOCAL_QS_SHADE_FULL", "60"}});
    CHECK(r.top_pct == 80);
    CHECK(r.full_pct == 81);
}

TEST_CASE("qs shade: the box is exactly the one the carousel's fit is made from, and turns back from that fit") {
    for (const auto& views : {Side(), Stacked(), Side(1280, 720), Stacked(2560, 1440)})
        for (int seat = 0; seat < 2; seat++)
            for (int scale : {50, 100, 150, 200}) {
                const auto* v = views.Of(seat);
                REQUIRE(v != nullptr);
                const CoopLocalSplit::Fit want = CoopLocalQuickSwap::CarouselFit(*v, views.whole_w, views.whole_h, scale);
                const CoopLocalSplit::Fit got = CoopLocalHudAnchor::FitOf(CarouselBox(*v, views.whole_w, views.whole_h, scale),
                                                                           views.whole_w, views.whole_h);
                CHECK(got.sx == doctest::Approx(want.sx));
                CHECK(got.sy == doctest::Approx(want.sy));
                CHECK(got.tx == doctest::Approx(want.tx));
                CHECK(got.ty == doctest::Approx(want.ty));
                const Box a = CarouselBox(*v, views.whole_w, views.whole_h, scale), b = BoxOfFit(want, views.whole_w, views.whole_h);
                CHECK(b.x == doctest::Approx(a.x).epsilon(1e-4));
                CHECK(b.y == doctest::Approx(a.y).epsilon(1e-4));
                CHECK(b.w == doctest::Approx(a.w).epsilon(1e-4));
                CHECK(b.h == doctest::Approx(a.h).epsilon(1e-4));
            }
    CHECK(BoxOfFit(CoopLocalSplit::Fit{}, 1920, 1080) == Box{0, 0, 1920, 1080});   // (the whole picture's own fit)
    CHECK(BoxOfFit(CoopLocalSplit::Fit{0, 1, 0, 0}, 1920, 1080) == Box{});          // (an empty fit: no box)
    CHECK(BoxOfFit(CoopLocalSplit::Fit{}, 0, 1080) == Box{});
}

TEST_CASE("qs shade: it follows the box the carousel is really drawn in (a narrower box gets side bands)") {
    // (a box kept away from the half's sides, as a later rule for the carousel's box may do: 800 x 450 in the middle of
    // player 2's half)
    const auto views = Side();
    const Box narrow{960 + 80, 315, 800, 450};
    const auto plan = Decide(Switches{}, CoopLocalHudAnchor::FitOf(narrow, 1920, 1080), 1, views, 10'100, 10'000, true);
    REQUIRE(plan.has_value());
    const auto bands = Bands(*plan, 1920, 1080, Switches{});
    REQUIRE(bands.size() > 3);
    CHECK(bands[0].y0 == doctest::Approx(765.0));
    CHECK(bands[0].x0 == doctest::Approx(960.0));
    CHECK(bands[0].x1 == doctest::Approx(1920.0));
    bool left = false, right = false;
    for (const Band& b : bands) {
        CHECK(Inside(b, 960, 0, 1920, 1080));
        CHECK_FALSE(Overlaps(b, 1040, 315, 1840, 765));
        left = left || b.x1 <= 1040.01f, right = right || b.x0 >= 1839.99f;
    }
    CHECK(left);
    CHECK(right);
}

TEST_CASE("qs shade: side by side, the game's gradient stops at y 810 and the shade goes on to 1080 in the opener's half") {
    const auto views = Side();
    for (int seat = 0; seat < 2; seat++) {
        CAPTURE(seat);
        const float x0 = seat == 0 ? 0.0f : 960.0f, x1 = x0 + 960.0f;
        // (today: P_Bg_00's bottom, the layout's bottom edge, lands at y 810 of the opener's half; its top, y 282, higher)
        const CoopLocalSplit::Fit fit = CoopLocalQuickSwap::CarouselFit(*views.Of(seat), 1920, 1080);
        const Px bottom = Land(fit, 0, -1080, 1920, 1080), top = Land(fit, 0, -1080 + 1362, 1920, 1080);
        CHECK(bottom.y == doctest::Approx(810.0));
        CHECK(bottom.x == doctest::Approx(x0 + 480.0));
        CHECK(top.y == doctest::Approx(810.0 - 1362.0 / 4.0));
        // (the fix: one band, the whole width of the half, from the gradient's end to the bottom of the window)
        const auto plan = Up(views, seat);
        REQUIRE(plan.has_value());
        const auto bands = Bands(*plan, 1920, 1080, Switches{});
        REQUIRE(bands.size() == 1);
        CHECK(bands[0].x0 == doctest::Approx(x0));
        CHECK(bands[0].x1 == doctest::Approx(x1));
        CHECK(bands[0].y0 == doctest::Approx(bottom.y));
        CHECK(bands[0].y1 == doctest::Approx(1080.0));
        CHECK(bands[0].alpha == 115);
    }
}

TEST_CASE("qs shade: the strip starts exactly at the box's bottom at other window sizes") {
    // (views measured in the world layer, 1280 x 720; the overlay's window 1920 x 1080 or 2560 x 1440)
    const auto views = Side(1280, 720);
    const auto plan = Up(views, 1);
    REQUIRE(plan.has_value());
    for (const auto& wh : {std::pair{1920.0f, 1080.0f}, std::pair{2560.0f, 1440.0f}, std::pair{1280.0f, 720.0f}}) {
        const auto bands = Bands(*plan, wh.first, wh.second, Switches{});
        REQUIRE(bands.size() == 1);
        CHECK(bands[0].x0 == doctest::Approx(wh.first * 0.5f));
        CHECK(bands[0].x1 == doctest::Approx(wh.first));
        CHECK(bands[0].y0 == doctest::Approx(wh.second * 0.75f));
        CHECK(bands[0].y1 == doctest::Approx(wh.second));
    }
}

TEST_CASE("qs shade: stacked, the ramp beside the box, nothing above it, nothing over it") {
    const auto views = Stacked();
    for (int seat = 0; seat < 2; seat++) {
        CAPTURE(seat);
        const float vy0 = seat == 0 ? 0.0f : 540.0f, vy1 = vy0 + 540.0f;
        const auto plan = Up(views, seat);
        REQUIRE(plan.has_value());
        const auto bands = Bands(*plan, 1920, 1080, Switches{});
        REQUIRE_FALSE(bands.empty());
        // (the box: 960 x 540 in the middle of a 1920 x 540 view; it reaches the view's bottom, so no strip below it)
        int left = 0, right = 0;
        std::uint8_t last_left = 0;
        for (const Band& b : bands) {
            CHECK(Inside(b, 0, vy0, 1920, vy1));
            CHECK_FALSE(Overlaps(b, 480, vy0, 1440, vy1));
            CHECK(b.y0 >= vy0 + 270.0f - 0.01f);   // (the ramp starts at half the box's height)
            if (b.x1 <= 480.01f) {
                left++;
                CHECK(b.alpha >= last_left);   // (darker downwards, never lighter)
                last_left = b.alpha;
            } else {
                CHECK(b.x0 >= 1439.99f);
                right++;
            }
            CHECK(b.alpha <= 115);
        }
        CHECK(left == right);
        CHECK(left > 10);
        // (flat from 76 % of the box down to its bottom, the same value as the strip below a side-by-side box)
        const Band& flat = bands.back();
        CHECK(flat.alpha == 115);
        CHECK(flat.y0 == doctest::Approx(vy0 + 540.0f * 0.76f));
        CHECK(flat.y1 == doctest::Approx(vy1));
        // (the ramp's first row is nearly clear, its last nearly full: no step where the ramp meets the flat part)
        CHECK(bands.front().alpha <= 3);
        CHECK(bands[bands.size() - 3].alpha >= 110);
    }
}

TEST_CASE("qs shade: never in the other player's half, either layout, either opener") {
    for (const auto& views : {Side(), Stacked(), Side(1280, 720), Stacked(1280, 720)})
        for (int seat = 0; seat < 2; seat++)
            for (int scale : {50, 100, 150, 200}) {
                const auto plan = Up(views, seat, Switches{}, scale);
                REQUIRE(plan.has_value());
                const Box v{plan->view.x * 1920, plan->view.y * 1080, plan->view.w * 1920, plan->view.h * 1080};
                for (const Band& b : Bands(*plan, 1920, 1080, Switches{})) {
                    CHECK(Inside(b, v.x, v.y, v.x + v.w, v.y + v.h));
                    CHECK(b.x1 - b.x0 >= 0.5f);
                    CHECK(b.y1 - b.y0 >= 0.5f);
                }
            }
}

TEST_CASE("qs shade: a larger carousel (QS_SCALE) moves the strip down with the box's bottom") {
    // (side by side, 150 %: the box 1440 x 810, wider than the half, its bottom at y 945)
    const auto plan = Up(Side(), 0, Switches{}, 150);
    REQUIRE(plan.has_value());
    const auto bands = Bands(*plan, 1920, 1080, Switches{});
    REQUIRE(bands.size() == 1);
    CHECK(bands[0].y0 == doctest::Approx(945.0));
    CHECK(bands[0].x0 == doctest::Approx(0.0));
    CHECK(bands[0].x1 == doctest::Approx(960.0));
    // (200 %: the box reaches below the window: nothing to add)
    const auto big = Up(Side(), 0, Switches{}, 200);
    REQUIRE(big.has_value());
    CHECK(Bands(*big, 1920, 1080, Switches{}).empty());
}

TEST_CASE("qs shade: only while the carousel is on screen") {
    const Switches sw;
    const auto v = Side();
    const auto f = FitOf(v, 1);
    CHECK(Decide(sw, f, 1, v, 10'100, 10'000, true).has_value());
    CHECK(Decide(sw, f, 1, v, 10'025, 10'000, true).has_value());                 // (exactly the gap)
    CHECK_FALSE(Decide(sw, f, 1, v, 10'010, 10'000, true).has_value());           // (the world still runs: a press only)
    CHECK_FALSE(Decide(sw, std::nullopt, 1, v, 10'100, 10'000, true).has_value()); // (no quick swap placed)
    CHECK_FALSE(Decide(sw, f, 1, v, 10'100, 10'000, false).has_value());          // (no game)
    CHECK_FALSE(Decide(sw, f, 1, v, 10'100, 0, true).has_value());                // (no view built yet)
    CHECK_FALSE(Decide(sw, f, -1, v, 10'100, 10'000, true).has_value());          // (nobody's)
    CHECK_FALSE(Decide(sw, f, 2, v, 10'100, 10'000, true).has_value());           // (a seat with no view)
    CHECK_FALSE(Decide(sw, f, 0, CoopLocalQuickSwap::Views{}, 10'100, 10'000, true).has_value());   // (not split)
    CHECK_FALSE(Decide(sw, f, 0, CoopLocalQuickSwap::ViewsFor(1, Split::Side, 1920, 1080), 10'100, 10'000, true).has_value());
    CHECK_FALSE(Decide(sw, CoopLocalSplit::Fit{0, 0, 0, 0}, 1, v, 10'100, 10'000, true).has_value());   // (an empty fit)
    const auto p = Decide(sw, f, 1, v, 10'100, 10'000, true);
    REQUIRE(p.has_value());
    CHECK(p->owner == 1);
    CHECK(p->view.x == doctest::Approx(0.5f));
    CHECK(p->view.w == doctest::Approx(0.5f));
    CHECK(p->box.y == doctest::Approx(0.25f));
    CHECK(p->box.h == doctest::Approx(0.5f));
}

TEST_CASE("qs shade: the off-switch and alpha 0 draw nothing") {
    const auto v = Side();
    CHECK_FALSE(Decide(Env({{"LICHII_COOP_LOCAL_QS_SHADE", "0"}}), FitOf(v, 0), 0, v, 10'100, 10'000, true).has_value());
    CHECK_FALSE(Decide(Env({{"LICHII_COOP_LOCAL_QS_SHADE_ALPHA", "0"}}), FitOf(v, 0), 0, v, 10'100, 10'000, true).has_value());
    const auto plan = Up(v, 0);
    REQUIRE(plan.has_value());
    Switches none;
    none.alpha = 0;
    CHECK(Bands(*plan, 1920, 1080, none).empty());
    CHECK(Bands(*plan, 0, 1080, Switches{}).empty());
    Switches darker;
    darker.alpha = 160;
    const auto bands = Bands(*plan, 1920, 1080, darker);
    REQUIRE(bands.size() == 1);
    CHECK(bands[0].alpha == 160);
}

TEST_CASE("qs shade: the colour is black in Dear ImGui's order, alpha in the high byte") {
    CHECK(Colour(115) == 0x73000000u);
    CHECK(Colour(255) == 0xFF000000u);
    CHECK(Colour(0) == 0u);
}

TEST_CASE("qs shade: the hand-over between the threads goes stale") {
    Board b;
    CHECK_FALSE(b.Get(1000).has_value());
    const auto plan = Up(Side(), 1);
    b.Set(plan, 1000);
    REQUIRE(b.Get(1100).has_value());
    CHECK(*b.Get(1100) == *plan);
    CHECK(b.Get(1000 + kStaleMs).has_value());
    CHECK_FALSE(b.Get(1001 + kStaleMs).has_value());   // (the calc thread stopped: a load, the title)
    b.Set(std::nullopt, 1200);
    CHECK_FALSE(b.Get(1210).has_value());
}
