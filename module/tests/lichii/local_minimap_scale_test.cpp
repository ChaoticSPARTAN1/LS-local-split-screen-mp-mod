// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen minimap size (lichii/hook/coop_local_minimap_scale.h, ledger B118, RC3.0.1): each player's map at a share
// of its whole-picture size, toward the bottom right corner of the player's half. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>

#include "coop_local_dungeon_hud.h"
#include "coop_local_dungeon_map.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_minimap.h"
#include "coop_local_minimap_scale.h"

namespace {
using CoopLocalHud::Box;
using namespace CoopLocalMinimapScale;
constexpr std::uint64_t kMapMenu = 0x84c08300, kPlayerStatus = 0x84c0b710, kSaveIcon = 0x84c0c5d0;
const CoopLocalLayout::Rect kLeft{0, 0, 960, 1080}, kRight{960, 0, 960, 1080};
bool Near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) <= eps; }
// Where a point of the game's 3840 x 2160 layout (from its centre, y up) lands in a 1920 x 1080 window under a fit.
struct Px {
    double x, y;
};
Px Land(const CoopLocalSplit::Fit& f, double lx, double ly) {
    const double fx = f.sx * (lx / 1920.0) + f.tx, fy = f.sy * (ly / 1080.0) + f.ty;
    return {(fx + 1) * 0.5 * 1920.0, (1 - fy) * 0.5 * 1080.0};
}
}  // namespace

TEST_CASE("minimap scale B118: the switch is a percent from 25 to 100, 50 by default") {
    CHECK(PercentFrom(nullptr) == 50);
    CHECK(PercentFrom("50") == 50);
    CHECK(PercentFrom("100") == 100);
    CHECK(PercentFrom("25") == 25);
    CHECK(PercentFrom("75") == 75);
    CHECK(PercentFrom(" 60 ") == 60);
    CHECK(PercentFrom("40%") == 40);
    CHECK(PercentFrom("40\r") == 40);   // (a Windows line end in coop-options.ini)
    CHECK(PercentFrom("10") == 25);     // held at the least
    CHECK(PercentFrom("0") == 25);
    CHECK(PercentFrom("250") == 100);   // held at the most
    CHECK(PercentFrom("") == 50);
    CHECK(PercentFrom("half") == 50);
    CHECK(PercentFrom("0.5") == 50);
    CHECK(PercentFrom("-30") == 50);
    CHECK(PercentFrom("1000000") == 50);   // (too long to be a percent)
    CHECK(PercentFrom("40 # smaller") == 40);   // (review 1: a comment after the number in coop-options.ini)
    CHECK(PercentFrom("60; was 100") == 60);
    CHECK(PercentFrom("# 30") == 50);           // (all comment: the default)
}

TEST_CASE("minimap scale B118: a box shrinks toward its bottom right corner") {
    const Box b{100, 200, 400, 300};
    const Box h = TowardBottomRight(b, 0.5f);
    CHECK(Near(h.w, 200));
    CHECK(Near(h.h, 150));
    CHECK(Near(h.x + h.w, b.x + b.w));   // the corner stays
    CHECK(Near(h.y + h.h, b.y + b.h));
    for (const float f : {1.0f, 0.0f, -0.5f, 1.5f}) {   // not a share: the box as it is
        const Box s = TowardBottomRight(b, f);
        CHECK((s.x == b.x && s.y == b.y && s.w == b.w && s.h == b.h));
    }
}

TEST_CASE("minimap scale B118: her map at half size keeps to her half's bottom right corner") {
    const Box view{960, 0, 960, 1080};
    for (const bool full : {false, true}) {
        const Box whole = CoopLocalMinimap::PictureBox(view, 1920, 1080, 360, 360, full);
        const Box half = CoopLocalMinimap::PictureBox(view, 1920, 1080, 360, 360, full, 0.5f);
        REQUIRE(whole.w > 0);
        REQUIRE(half.w > 0);
        CHECK(Near(half.w, whole.w * 0.5, 0.01));
        CHECK(Near(half.h, whole.h * 0.5, 0.01));
        // its distance from the half's bottom right corner is half of what it was: same corner, margins scaled
        const double cx = view.x + view.w, cy = view.y + view.h;
        CHECK(Near(cx - (half.x + half.w * 0.5), (cx - (whole.x + whole.w * 0.5)) * 0.5, 0.01));
        CHECK(Near(cy - (half.y + half.h * 0.5), (cy - (whole.y + whole.h * 0.5)) * 0.5, 0.01));
        // and inside her half across (never over his)
        CHECK(half.x >= view.x);
        CHECK(half.x + half.w <= view.x + view.w + 0.5f);
        // scale 1: the old box exactly
        const Box same = CoopLocalMinimap::PictureBox(view, 1920, 1080, 360, 360, full, 1.0f);
        CHECK((same.x == whole.x && same.y == whole.y && same.w == whole.w && same.h == whole.h));
    }
}

TEST_CASE("minimap scale B118: his MapMenu_00 canvas at half size, the other screens as before") {
    using CoopLocalHud::FitMode;
    for (const bool full : {false, true}) {
        const auto whole = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, FitMode::Keep, kMapMenu, true, full);
        const auto half = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, FitMode::Keep, kMapMenu, true, full, 0.5f);
        CHECK(Near(half.sx, whole.sx * 0.5));
        CHECK(Near(half.sy, whole.sy * 0.5));
        // the layout's bottom right corner (1920, -1080) lands on the same pixel: the map stays in his corner
        const Px a = Land(whole, 1920, -1080), b = Land(half, 1920, -1080);
        CHECK(Near(a.x, b.x, 0.01));
        CHECK(Near(a.y, b.y, 0.01));
        // the minimap's own pane (N_MiniMapCap_00 at 1470, -544) moves toward that corner, staying in his half
        const Px m = Land(half, 1470, -544);
        CHECK(m.x > Land(whole, 1470, -544).x);
        CHECK(m.x <= 960.0);
        CHECK(m.y > Land(whole, 1470, -544).y);
        // every other screen ignores the scale
        for (const std::uint64_t vt : {kPlayerStatus, kSaveIcon}) {
            const auto o = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, FitMode::Keep, vt, true, full);
            const auto s = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, FitMode::Keep, vt, true, full, 0.5f);
            CHECK((o.sx == s.sx && o.sy == s.sy && o.tx == s.tx && o.ty == s.ty));
        }
    }
    // anchors off or the stretch fit: one fit for every screen, as before (no scale)
    const auto off = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, FitMode::Keep, kMapMenu, false, false, 0.5f);
    const auto off1 = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, FitMode::Keep, kMapMenu, false, false);
    CHECK((off.sx == off1.sx && off.tx == off1.tx && off.ty == off1.ty));
    CHECK(CoopLocalHudAnchor::P1MapScale(true, FitMode::Keep, 0.5f) == 0.5f);
    CHECK(CoopLocalHudAnchor::P1MapScale(false, FitMode::Keep, 0.5f) == 1.0f);
    CHECK(CoopLocalHudAnchor::P1MapScale(true, FitMode::Stretch, 0.5f) == 1.0f);
}

TEST_CASE("minimap scale B118: his map's marks follow his scaled canvas") {
    // The module's marks over his map (coop_local_map_marks_draw.h) use PictureBox on his view with the same scale; the
    // picture's middle must land where his canvas puts the map window's middle (kWinX, kWinY from the layout's middle).
    using CoopLocalHud::FitMode;
    const Box view{0, 0, 960, 1080};
    for (const bool full : {false, true}) {
        const auto fit = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, FitMode::Keep, kMapMenu, true, full, 0.5f);
        const Box pic = CoopLocalMinimap::PictureBox(view, 1920, 1080, 360, 360, full, 0.5f);
        const Px mid = Land(fit, CoopLocalMinimap::kWinX, -CoopLocalMinimap::kWinY);   // (y up in the layout)
        CHECK(Near(mid.x, pic.x + pic.w * 0.5, 0.05));
        CHECK(Near(mid.y, pic.y + pic.h * 0.5, 0.05));
    }
    (void)kRight;
}

TEST_CASE("minimap scale B118: P2 dungeon key/floor MapBox scales identically to her dungeon minimap WindowBox") {
    for (const Box view : {Box{960, 0, 960, 1080}, Box{0, 540, 1920, 540}}) {
        for (const bool full : {false, true}) {
            for (const float scale : {0.25f, 0.5f, 0.75f, 1.0f}) {
                const Box hud = CoopLocalDungeonHud::MapBox(view, 1920, 1080, full, scale);
                const Box map = CoopLocalDungeonMap::WindowBox(view, 1920, 1080, full, scale);
                CHECK(Near(hud.x, map.x, 0.01));
                CHECK(Near(hud.y, map.y, 0.01));
                CHECK(Near(hud.w, map.w, 0.01));
                CHECK(Near(hud.h, map.h, 0.01));
            }
        }
    }
}
