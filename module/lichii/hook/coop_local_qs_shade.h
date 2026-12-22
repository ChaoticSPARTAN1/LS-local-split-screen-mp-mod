// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the quick item swap's dark backdrop down to the bottom of its opener's half (stream rc2ui-dim, ChaoticSPARTAN1
// 2026-11-21: "the line is not meant to show ... should extend all the way to the bottom ... the same for left and
// right"; he checked on the real hardware that the game's own backdrop reaches the bottom). Credit: ChaoticSPARTAN1.
//
// What is wrong (round sak12, kid-qs-p1-own-1-open / kid-qs-p2-own-1-open): in the opener's half the dark backdrop
// stops at y 810 of 1080, with a hard edge, and the bottom quarter shows the brighter blurred picture.
// Why: that darkening is the game's pane P_Bg_00 of the ShortCut_01 layout (screen UIShortCutScreen, vtable
// 0x84c0d430; romfs UI/Layout2Archive/Common.Product.100 blarc, ShortCut_01.buil): 3840 x 1362 of the 3840 x 2160
// layout, its bottom on the layout's bottom edge (y -1080). A gradient: clear at its top, about half black at the
// bottom. The carousel's row, name and button hints are panes of the same layout, so they share one projection
// (coop_local_quickswap.h CarouselFit): the whole 16:9 layout as large as fits, in the middle of the opener's view.
// Side by side at 1080p that box is 960 x 540 at y 270..810, so the gradient ends at y 810. The box cannot be
// stretched to the half (the row and the icons would be stretched with it), and its other panes are where the game
// puts them.
//
// The fix: the module draws the rest of the gradient over the picture (hos_coop_draw, as the divider), in the
// opener's view only, for as long as the carousel is on screen:
//  - below the box, to the bottom of the view: the gradient's bottom value (flat);
//  - beside the box (stacked views, where the box is narrower than the view): the gradient's own ramp, row by row;
//  - above the box nothing (the gradient is clear there, as in the whole-picture game).
// The numbers, measured in sak12 (open / before, per row, median over the opener's half): nothing above the box's
// middle, then a ramp to about 0.53 of the brightness at 76 % of the box's height, flat to its bottom (the backdrop
// itself takes about 0.95 everywhere). Hookshot's overlay blends in the window's own values (format 44,
// B8G8R8A8_UNORM, "vk: ui: Dear ImGui ... (format 44)" in the round's log), so black at alpha 0.45 (115) gives the
// same step. [guess until the round: the exact value; LICHII_COOP_LOCAL_QS_SHADE_ALPHA tunes it]
// "On screen": the quick swap's fit is up for a seat (Live::FitsNow) AND no gameplay view was built for
// LICHII_COOP_LOCAL_QS_SHADE_MS (the game stops the world under the carousel; it appears and goes in one frame in the
// sak12 clips). A hitch of the game's while a carousel is armed may show the strip for that hitch.
//
// Switches (each restores today's picture when off):
//  LICHII_COOP_LOCAL_QS_SHADE=0               nothing drawn (today's edge)
//  LICHII_COOP_LOCAL_QS_SHADE_ALPHA=<0..255>  the bottom value (115; 0 draws nothing)
//  LICHII_COOP_LOCAL_QS_SHADE_TOP=<0..100>    where the ramp beside the box starts, % of the box's height (50)
//  LICHII_COOP_LOCAL_QS_SHADE_FULL=<1..100>   where it is full (76)
//  LICHII_COOP_LOCAL_QS_SHADE_MS=<10..250>    no gameplay view for this long: the carousel is on screen (25)
// Nothing here acts unless the quick swap per half is up (local co-op, two players, split): the normal co-op launch
// is unchanged.
//
// Threads: Publish on the calc thread (Game::See), Now on the overlay's thread (hos_coop_draw); one mutex, a few floats.
// Standard C++ only, so the tests build it (tests/lichii/local_qs_shade_test.cpp).
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

#include "coop_local_hud.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_layout.h"
#include "coop_local_quickswap.h"

namespace CoopLocalQsShade {

using CoopLocalHud::Box;

struct Switches {
    bool on = true;
    int alpha = 115;     // the gradient's bottom value (0..255, black)
    int top_pct = 50;    // the ramp beside the box: starts here (% of the box's height, from its top)
    int full_pct = 76;   // ... and is full here
    int gap_ms = 25;     // no gameplay view built for this long: the carousel is on screen

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto num = [&](const char* n, int otherwise, int low, int high) {
            const char* v = get(n);
            if (v == nullptr || *v == '\0') return otherwise;
            char* end = nullptr;
            const long x = std::strtol(v, &end, 10);
            return end == v ? otherwise : static_cast<int>(std::clamp<long>(x, low, high));
        };
        Switches s;
        const char* on = get("LICHII_COOP_LOCAL_QS_SHADE");
        s.on = !(on != nullptr && std::strcmp(on, "0") == 0);
        s.alpha = num("LICHII_COOP_LOCAL_QS_SHADE_ALPHA", 115, 0, 255);
        s.top_pct = num("LICHII_COOP_LOCAL_QS_SHADE_TOP", 50, 0, 100);
        s.full_pct = num("LICHII_COOP_LOCAL_QS_SHADE_FULL", 76, 1, 100);
        if (s.full_pct <= s.top_pct) s.full_pct = std::min(100, s.top_pct + 1);
        s.gap_ms = num("LICHII_COOP_LOCAL_QS_SHADE_MS", 25, 10, 250);
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches sw = Switches::FromEnv();
    return sw;
}

// UIShortCutScreen (game_names.tsv, checked): the carousel's own screen, the one with P_Bg_00 in it. Its fit is asked
// of the quick swap (Live::FitFor) by this vtable, so the box here is always the one the carousel is drawn in, with
// every switch of the quick swap's (scale, and any later rule for its box).
inline constexpr std::uint64_t kShortCutScreen = 0x84c0d430;

// The box a canvas fit puts the game's whole layout in (pixels of the whole picture, y down): FitOf turned round.
inline Box BoxOfFit(const CoopLocalSplit::Fit& f, int whole_w, int whole_h) {
    if (whole_w <= 0 || whole_h <= 0 || !(f.sx > 0) || !(f.sy > 0)) return {};
    const double w = f.sx * whole_w, h = f.sy * whole_h;
    const double cx = (f.tx + 1.0) * 0.5 * whole_w, cy = (1.0 - f.ty) * 0.5 * whole_h;
    return {static_cast<float>(cx - w * 0.5), static_cast<float>(cy - h * 0.5), static_cast<float>(w), static_cast<float>(h)};
}

// The carousel's box as coop_local_quickswap.h CarouselFit makes it today (for the tests: FitOf of this is CarouselFit).
inline Box CarouselBox(const CoopLocalLayout::Rect& view, int whole_w, int whole_h, int scale_pct = 100) {
    using namespace CoopLocalHudAnchor;
    Box b = AnchoredBox(BoxOf(view), static_cast<float>(whole_w), static_cast<float>(whole_h), Anchor{V::Middle, H::Middle});
    if (!(b.w > 0) || !(b.h > 0)) return {};
    const float k = static_cast<float>(scale_pct) / 100.0f;
    const float cx = b.x + b.w * 0.5f, cy = b.y + b.h * 0.5f;
    b.w *= k, b.h *= k;
    b.x = cx - b.w * 0.5f, b.y = cy - b.h * 0.5f;
    return b;
}

// What the overlay draws from: the opener's view and the carousel's box, as fractions of the whole picture (the
// overlay's window may have another size than the world layer the views are measured in).
struct Plan {
    int owner = -1;
    Box view, box;
    bool operator==(const Plan&) const = default;
};

// The calc thread's decision. `fit`: the carousel screen's fit now (Live::FitFor(kShortCutScreen, ...); none: no quick
// swap is placed); `owner`: whose carousel; `last_view_ms`: when a gameplay view was last built (0: never); `game`: a
// game is in play.
inline std::optional<Plan> Decide(const Switches& sw, const std::optional<CoopLocalSplit::Fit>& fit, int owner,
                                  const CoopLocalQuickSwap::Views& views, std::int64_t now_ms, std::int64_t last_view_ms,
                                  bool game) {
    if (!sw.on || sw.alpha <= 0 || !fit || !game || last_view_ms <= 0 || now_ms - last_view_ms < sw.gap_ms) return std::nullopt;
    const CoopLocalLayout::Rect* v = views.Of(owner);
    if (v == nullptr || views.count < 2 || v->w <= 0 || v->h <= 0) return std::nullopt;
    const Box b = BoxOfFit(*fit, views.whole_w, views.whole_h);
    if (!(b.w > 0) || !(b.h > 0)) return std::nullopt;
    const float W = static_cast<float>(views.whole_w), H = static_cast<float>(views.whole_h);
    Plan p;
    p.owner = owner;
    p.view = {static_cast<float>(v->x) / W, static_cast<float>(v->y) / H, static_cast<float>(v->w) / W, static_cast<float>(v->h) / H};
    p.box = {b.x / W, b.y / H, b.w / W, b.h / H};
    return p;
}

// One filled rectangle of the overlay (window pixels, y down) and its black's alpha.
struct Band {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::uint8_t alpha = 0;
};
// Dear ImGui's IM_COL32 (red in the low byte, alpha in the high one): black at `alpha`.
inline std::uint32_t Colour(std::uint8_t alpha) { return static_cast<std::uint32_t>(alpha) << 24; }

inline constexpr float kRampStep = 2.0f;   // the ramp beside the box: rows this many pixels high

// The bands for a window of w x h: below the box (flat), beside it (the ramp, then flat). Never outside the opener's
// view, never over the box.
inline std::vector<Band> Bands(const Plan& p, float w, float h, const Switches& sw) {
    std::vector<Band> out;
    if (!(w > 0) || !(h > 0) || sw.alpha <= 0) return out;
    const std::uint8_t full = static_cast<std::uint8_t>(std::clamp(sw.alpha, 0, 255));
    const float vx0 = p.view.x * w, vy0 = p.view.y * h, vx1 = (p.view.x + p.view.w) * w, vy1 = (p.view.y + p.view.h) * h;
    const float bx0 = p.box.x * w, by0 = p.box.y * h, bx1 = (p.box.x + p.box.w) * w, by1 = (p.box.y + p.box.h) * h;
    if (!(vx1 > vx0) || !(vy1 > vy0) || !(bx1 > bx0) || !(by1 > by0)) return out;
    const auto add = [&](float x0, float y0, float x1, float y1, std::uint8_t a) {
        x0 = std::max(x0, vx0), x1 = std::min(x1, vx1), y0 = std::max(y0, vy0), y1 = std::min(y1, vy1);
        if (a > 0 && x1 - x0 >= 0.5f && y1 - y0 >= 0.5f) out.push_back({x0, y0, x1, y1, a});
    };
    // (below the box: its bottom edge is where the game's gradient stops)
    add(vx0, by1, vx1, vy1, full);
    // (beside the box: the gradient's ramp, then its flat bottom, down to the box's bottom)
    const bool left = bx0 > vx0 + 0.5f, right = bx1 < vx1 - 0.5f;
    if (left || right) {
        const float ys = by0 + p.box.h * h * static_cast<float>(sw.top_pct) / 100.0f;
        const float yf = by0 + p.box.h * h * static_cast<float>(sw.full_pct) / 100.0f;
        const auto side = [&](float y0, float y1, std::uint8_t a) {
            if (left) add(vx0, y0, bx0, y1, a);
            if (right) add(bx1, y0, vx1, y1, a);
        };
        for (float y = ys; y < yf && y < by1; y += kRampStep) {
            const float y1 = std::min({y + kRampStep, yf, by1});
            const float t = ((y + y1) * 0.5f - ys) / (yf - ys);
            side(y, y1, static_cast<std::uint8_t>(std::lround(std::clamp(t, 0.0f, 1.0f) * full)));
        }
        side(std::max(yf, ys), by1, full);
    }
    return out;
}

// The hand-over between the threads. A plan older than kStaleMs is none (the calc thread stopped: a load, the title).
inline constexpr std::int64_t kStaleMs = 250;
class Board {
public:
    void Set(std::optional<Plan> plan, std::int64_t now_ms) {
        std::lock_guard<std::mutex> lock(m_);
        plan_ = plan, at_ms_ = now_ms;
    }
    std::optional<Plan> Get(std::int64_t now_ms) const {
        std::lock_guard<std::mutex> lock(m_);
        if (!plan_ || now_ms - at_ms_ > kStaleMs || now_ms < at_ms_ - kStaleMs) return std::nullopt;
        return plan_;
    }

private:
    mutable std::mutex m_;
    std::optional<Plan> plan_;
    std::int64_t at_ms_ = 0;
};
inline Board& TheBoard() {
    static Board board;
    return board;
}
inline std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The calc thread, each frame after the HUD's fit (Game::See). `fit`: as Decide. Nothing at all when switched off.
inline void Publish(const std::optional<CoopLocalSplit::Fit>& fit, int owner, const CoopLocalQuickSwap::Views& views,
                    std::int64_t now_ms, std::int64_t last_view_ms, bool game) {
    const Switches& sw = TheSwitches();
    if (!sw.on) return;
    TheBoard().Set(Decide(sw, fit, owner, views, now_ms, last_view_ms, game), now_ms);
}
// The overlay's thread: what to draw now (none: nothing).
inline std::optional<Plan> Now() {
    if (!TheSwitches().on) return std::nullopt;
    return TheBoard().Get(NowMs());
}

}  // namespace CoopLocalQsShade
