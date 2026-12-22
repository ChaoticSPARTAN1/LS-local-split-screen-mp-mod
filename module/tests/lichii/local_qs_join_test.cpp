// Tests where two split-screen quick-swap changes meet (streams rc2ui-list and rc2ui-dim): the carousel's box with the
// list's switches (coop_local_qs_strip.h: F3b keep-in, F3c margin, the size switch) and the dark backdrop's shade
// (coop_local_qs_shade.h) drawn from the carousel screen's own fit. The shade must start exactly where the game's
// gradient ends, the REAL box's bottom, with every switch, so no bright band (ChaoticSPARTAN1's line) can show between them.
// Built only when both are in. Credit: ChaoticSPARTAN1.
#include <ostream>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_qs_shade.h"
#include "coop_local_qs_strip.h"
#include "coop_local_quickswap.h"

namespace {

using CoopLocalLayout::Split;
using CoopLocalQuickSwap::Switches;
using CoopLocalQuickSwap::Views;

// The shade's plan as the game side makes it: the fit the carousel screen really gets (FitFor with the switches).
std::optional<CoopLocalQsShade::Plan> PlanFor(const Switches& qs, const Views& views, int owner) {
    const auto fit = CoopLocalQuickSwap::FitFor(qs, CoopLocalQsShade::kShortCutScreen, owner, 0, views, false,
                                                CoopLocalHud::FitMode::Keep, true);
    return CoopLocalQsShade::Decide(CoopLocalQsShade::Switches{}, fit, owner, views, 10'100, 10'000, true);
}

// The darkness at a pixel: the game's gradient inside the box (taken as its full value at and below 76 % of the
// box's height, where it is flat), the shade's bands outside it. The largest alpha that covers the point.
int AlphaAt(const std::vector<CoopLocalQsShade::Band>& bands, float x, float y) {
    int a = 0;
    for (const auto& b : bands)
        if (x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1) a = std::max(a, static_cast<int>(b.alpha));
    return a;
}

}  // namespace

TEST_CASE("qs join: the carousel screen of the shade is a carousel part, so it gets the list's box") {
    CHECK(CoopLocalQuickSwap::RoleOf(CoopLocalQsShade::kShortCutScreen) == CoopLocalQuickSwap::Role::carousel);
}

TEST_CASE("qs join: the shade's box is the carousel's real box with every size, keep-in and margin") {
    for (const auto& win : {std::pair{1920, 1080}, std::pair{1280, 720}, std::pair{2560, 1440}, std::pair{1280, 800}})
        for (const Split split : {Split::Side, Split::Stacked}) {
            const Views views = CoopLocalQuickSwap::ViewsFor(2, split, win.first, win.second);
            for (int seat = 0; seat < 2; seat++)
                for (int scale : {50, 100, 150, 200})
                    for (bool keep : {false, true})
                        for (int margin : {0, 6, 20}) {
                            CAPTURE(win.first);
                            CAPTURE(seat);
                            CAPTURE(scale);
                            CAPTURE(keep);
                            CAPTURE(margin);
                            Switches qs;
                            qs.scale_pct = scale, qs.keep_in = keep, qs.margin_pct = margin;
                            const auto plan = PlanFor(qs, views, seat);
                            REQUIRE(plan.has_value());
                            const CoopLocalHudAnchor::Box real =
                                CoopLocalQuickSwap::CarouselBoxOf(qs, *views.Of(seat), win.first, win.second);
                            const float W = static_cast<float>(win.first), H = static_cast<float>(win.second);
                            CHECK(plan->box.x * W == doctest::Approx(real.x).epsilon(1e-4));
                            CHECK(plan->box.y * H == doctest::Approx(real.y).epsilon(1e-4));
                            CHECK(plan->box.w * W == doctest::Approx(real.w).epsilon(1e-4));
                            CHECK(plan->box.h * H == doctest::Approx(real.h).epsilon(1e-4));
                        }
        }
}

TEST_CASE("qs join: MARGIN 6 at 1080p side by side, the shade starts at the real box's bottom (777.6), no bare band") {
    // (review B2: with the shade's old scale-only box it started at y 810, leaving 777.6..810 and 57 px each side bare)
    const Views views = CoopLocalQuickSwap::ViewsFor(2, Split::Side, 1920, 1080);
    Switches qs;
    qs.margin_pct = 6;
    for (int seat = 0; seat < 2; seat++) {
        CAPTURE(seat);
        const auto plan = PlanFor(qs, views, seat);
        REQUIRE(plan.has_value());
        const auto bands = CoopLocalQsShade::Bands(*plan, 1920, 1080, CoopLocalQsShade::Switches{});
        REQUIRE_FALSE(bands.empty());
        const float x0 = seat == 0 ? 0.0f : 960.0f;
        const float bx0 = x0 + 57.6f, bx1 = x0 + 902.4f, by0 = 302.4f, by1 = 777.6f;
        // (below the box: one band the whole half wide, from the box's bottom to the window's)
        const auto below = std::find_if(bands.begin(), bands.end(), [&](const auto& b) { return b.y0 > by1 - 0.5f; });
        REQUIRE(below != bands.end());
        CHECK(below->y0 == doctest::Approx(by1));
        CHECK(below->x0 == doctest::Approx(x0));
        CHECK(below->x1 == doctest::Approx(x0 + 960.0f));
        CHECK(below->y1 == doctest::Approx(1080.0f));
        // (every pixel of the half from the gradient's flat part down is dark: in the box the game's gradient, outside
        // it the shade at the full value; the old bare band y 777.6..810 and the side strips included)
        const float flat = by0 + (by1 - by0) * 0.76f;
        int bare = 0;
        for (float y = std::ceil(flat) + 0.5f; y < 1080.0f; y += 3.0f)
            for (float x = x0 + 0.5f; x < x0 + 960.0f; x += 3.0f) {
                const bool in_box = x >= bx0 && x < bx1 && y >= by0 && y < by1;
                if (!in_box && AlphaAt(bands, x, y) < 115) bare++;
            }
        CHECK(bare == 0);
        // (nothing over the box: the game draws its own gradient and the row there; nothing in the other half)
        for (const auto& b : bands) {
            CHECK_FALSE((std::min(b.x1, bx1) - std::max(b.x0, bx0) > 0.01f && std::min(b.y1, by1) - std::max(b.y0, by0) > 0.01f));
            CHECK(b.x0 >= x0 - 0.01f);
            CHECK(b.x1 <= x0 + 960.0f + 0.01f);
        }
    }
}

TEST_CASE("qs join: keep-in caps the size switch, and the shade follows the capped box, keep-in off is today's") {
    const Views views = CoopLocalQuickSwap::ViewsFor(2, Split::Side, 1920, 1080);
    Switches big;
    big.scale_pct = 150;   // (keep-in on, the default: the box stays the half's 960 x 540, the shade at 810)
    const auto capped = PlanFor(big, views, 0);
    REQUIRE(capped.has_value());
    const auto a = CoopLocalQsShade::Bands(*capped, 1920, 1080, CoopLocalQsShade::Switches{});
    REQUIRE(a.size() == 1);
    CHECK(a[0].y0 == doctest::Approx(810.0));
    CHECK(a[0].x0 == doctest::Approx(0.0));
    CHECK(a[0].x1 == doctest::Approx(960.0));
    big.keep_in = false;   // (F3b off: today's 1440 x 810 box, the shade at 945, as rc2ui-dim's own test)
    const auto today = PlanFor(big, views, 0);
    REQUIRE(today.has_value());
    const auto b = CoopLocalQsShade::Bands(*today, 1920, 1080, CoopLocalQsShade::Switches{});
    REQUIRE(b.size() == 1);
    CHECK(b[0].y0 == doctest::Approx(945.0));
    // (both off: KEEPIN=0, no margin, size 100: the very box and shade of the shade alone, y 810)
    Switches off;
    off.keep_in = false;
    const auto plain = PlanFor(off, views, 1);
    REQUIRE(plain.has_value());
    const auto c = CoopLocalQsShade::Bands(*plain, 1920, 1080, CoopLocalQsShade::Switches{});
    REQUIRE(c.size() == 1);
    CHECK(c[0].y0 == doctest::Approx(810.0));
    CHECK(c[0].x0 == doctest::Approx(960.0));
}
