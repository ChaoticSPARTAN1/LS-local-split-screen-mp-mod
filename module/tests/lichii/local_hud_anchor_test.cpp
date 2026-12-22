// Tests for split screen's HUD anchors (lichii/hook/coop_local_hud_anchor.h): each HUD screen and the rupees at their
// own side of each player's view.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hud_anchor.h"

namespace {

using namespace CoopLocalHudAnchor;
using CoopLocalHud::Art;
using CoopLocalHud::Layout;
using CoopLocalHud::Piece;
using CoopLocalHud::Stats;

constexpr std::uint64_t kPlayerStatus = 0x84c0b710, kMapMenu = 0x84c08300, kDoCommand = 0x84c05a50,
                        kLocation = 0x84c07ec8, kSaveIcon = 0x84c0c5d0, kUnknown = 0x84c04680;

// Where a point of the game's 3840 x 2160 HUD layout (from its centre, y up, as the .buil panes) lands in the window
// (pixels, y down) under a canvas fit, for a window of w x h: the layout's ortho to clip, then the fit, then pixels.
struct Px {
    double x, y;
};
Px Land(const CoopLocalSplit::Fit& f, double lx, double ly, double w, double h) {
    const double cx = lx / 1920.0, cy = ly / 1080.0;   // (clip of the whole picture)
    const double fx = f.sx * cx + f.tx, fy = f.sy * cy + f.ty;
    return {(fx + 1) * 0.5 * w, (1 - fy) * 0.5 * h};
}

const CoopLocalLayout::Rect kLeft{0, 0, 960, 1080}, kTopHalf{0, 0, 1920, 540};

}  // namespace

TEST_CASE("local hud anchor: switches on unless 0") {
    CHECK(AnchorOn(nullptr));
    CHECK(AnchorOn("1"));
    CHECK_FALSE(AnchorOn("0"));
    CHECK(P1RupeesOn(nullptr));
    CHECK_FALSE(P1RupeesOn("0"));
}

TEST_CASE("local hud anchor: the game's HUD screens by vtable, unknown ones at the top as before") {
    CHECK((AnchorOf(kPlayerStatus) == Anchor{V::Top, H::Middle}));
    CHECK((AnchorOf(kMapMenu) == Anchor{V::Bottom, H::Right}));
    CHECK((AnchorOf(kDoCommand) == Anchor{V::Bottom, H::Middle}));
    CHECK((AnchorOf(kSaveIcon) == Anchor{V::Bottom, H::Left}));
    CHECK((AnchorOf(kLocation) == Anchor{V::Middle, H::Middle}));
    CHECK((AnchorOf(kUnknown) == kTop));
    CHECK((AnchorOf(0) == kTop));
    REQUIRE(ScreenOf(kMapMenu) != nullptr);
    CHECK(std::string(ScreenOf(kMapMenu)->layout) == "MapMenu_00");
    CHECK(ScreenOf(kUnknown) == nullptr);
    // No vtable twice, and none of the screens that keep the whole picture.
    for (std::size_t i = 0; i < kScreens.size(); i++) {
        CHECK_FALSE(CoopLocalSplit::KeepsWhole(kScreens[i].vtable));
        for (std::size_t j = i + 1; j < kScreens.size(); j++) CHECK(kScreens[i].vtable != kScreens[j].vtable);
    }
}

TEST_CASE("local hud anchor: the box keeps the keep fit's size and moves to its side of the view") {
    const Box left{0, 0, 960, 1080}, right{960, 0, 960, 1080}, low{0, 540, 1920, 540};
    // Top is the keep fit's own box.
    CHECK(AnchoredBox(left, 1920, 1080, kTop) == CoopLocalHud::HudBox(left, 1920, 1080));
    CHECK(AnchoredBox(right, 1920, 1080, kTop) == CoopLocalHud::HudBox(right, 1920, 1080));
    // Side by side: the box is the view's width, so only up and down moves it.
    CHECK(AnchoredBox(left, 1920, 1080, {V::Bottom, H::Right}) == Box{0, 540, 960, 540});
    CHECK(AnchoredBox(left, 1920, 1080, {V::Middle, H::Left}) == Box{0, 270, 960, 540});
    CHECK(AnchoredBox(right, 1920, 1080, {V::Bottom, H::Left}) == Box{960, 540, 960, 540});
    // Stacked: the box is the view's height, so only across moves it.
    CHECK(AnchoredBox(low, 1920, 1080, {V::Bottom, H::Left}) == Box{0, 540, 960, 540});
    CHECK(AnchoredBox(low, 1920, 1080, {V::Top, H::Right}) == Box{960, 540, 960, 540});
    CHECK(AnchoredBox(low, 1920, 1080, kTop) == Box{480, 540, 960, 540});
    // The whole picture: every side is the same box.
    CHECK(AnchoredBox({0, 0, 1920, 1080}, 1920, 1080, {V::Bottom, H::Right}) == Box{0, 0, 1920, 1080});
    CHECK(AnchoredBox({0, 0, 0, 1080}, 1920, 1080, kTop) == Box{});
}

TEST_CASE("local hud anchor: side by side, the minimap goes to the bottom right of player 1's half, not halfway down") {
    // The minimap (MapMenu_00 N_MiniMapCap_00, 1470 right of and 544 below the layout's middle) in the whole picture:
    // 1695, 812 of 1920 x 1080.
    const Px whole = Land(CoopLocalSplit::Fit{}, 1470, -544, 1920, 1080);
    CHECK(whole.x == doctest::Approx(1695));
    CHECK(whole.y == doctest::Approx(812));
    // The keep fit for every screen (before): halfway down the left half (round M8b c2-16, about 850, 406).
    const Px before = Land(CoopLocalHud::KeepFit(kLeft, 1920, 1080), 1470, -544, 1920, 1080);
    CHECK(before.x == doctest::Approx(847.5));
    CHECK(before.y == doctest::Approx(406));
    // Anchored: the same place in the left half as in the whole picture, at half size (from the half's own corner).
    const Px after = Land(P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kMapMenu, true), 1470, -544, 1920, 1080);
    CHECK(after.x == doctest::Approx(847.5));
    CHECK(after.y == doctest::Approx(946));   // (1080 - (1080 - 812) / 2)
    CHECK(after.x < 960);                     // (never across the divider)
}

TEST_CASE("local hud anchor: the top screens stay where the keep fit put them, hearts top left, buttons top right") {
    const auto keep = CoopLocalHud::KeepFit(kLeft, 1920, 1080);
    const auto ps = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kPlayerStatus, true);
    const auto unknown = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kUnknown, true);
    for (const auto& f : {ps, unknown}) {
        CHECK(f.sx == doctest::Approx(keep.sx));
        CHECK(f.sy == doctest::Approx(keep.sy));
        CHECK(f.tx == doctest::Approx(keep.tx));
        CHECK(f.ty == doctest::Approx(keep.ty));
    }
    // PlayerStatus_00's corners (N_ScaleL_00 -1920, 1078; N_ScaleR_00 1920, 1078) at the left half's top corners.
    const Px tl = Land(ps, -1920, 1078, 1920, 1080), tr = Land(ps, 1920, 1078, 1920, 1080);
    CHECK(tl.x == doctest::Approx(0));
    CHECK(tl.y == doctest::Approx(0.5));
    CHECK(tr.x == doctest::Approx(960));
    CHECK(tr.y == doctest::Approx(0.5));
}

TEST_CASE("local hud anchor: the action buttons at the bottom, the place name in the middle of the half") {
    const Px whole = Land(CoopLocalSplit::Fit{}, 234, -660, 1920, 1080);   // (DoCommand_00 N_PosType_00: 1037, 870)
    const Px a = Land(P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kDoCommand, true), 234, -660, 1920, 1080);
    CHECK(a.x == doctest::Approx(whole.x / 2));
    CHECK(a.y == doctest::Approx(1080 - (1080 - whole.y) / 2));
    const Px mid = Land(P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kLocation, true), 0, 0, 1920, 1080);
    CHECK(mid.x == doctest::Approx(480));
    CHECK(mid.y == doctest::Approx(540));
}

TEST_CASE("local hud anchor: stacked, the minimap at the top half's right, the save icon at its left") {
    const Px map = Land(P1FitFor(kTopHalf, 1920, 1080, CoopLocalHud::FitMode::Keep, kMapMenu, true), 1470, -544, 1920, 1080);
    CHECK(map.x == doctest::Approx(1920 - (1920 - 1695) / 2.0));
    CHECK(map.y == doctest::Approx(406));
    CHECK(map.y < 540);   // (inside the top half)
    const Px save = Land(P1FitFor(kTopHalf, 1920, 1080, CoopLocalHud::FitMode::Keep, kSaveIcon, true), -1720, -938, 1920, 1080);
    CHECK(save.x == doctest::Approx((1920 / 2.0 - 1720 / 2.0) / 2));
}

TEST_CASE("local hud anchor: off, or the stretch fit, is one fit for every screen as before") {
    const auto keep = CoopLocalHud::KeepFit(kLeft, 1920, 1080);
    const auto off = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kMapMenu, false);
    CHECK(off.ty == doctest::Approx(keep.ty));
    CHECK(off.tx == doctest::Approx(keep.tx));
    const auto stretch = CoopLocalSplit::HudFit(kLeft, 1920, 1080);
    const auto s = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Stretch, kMapMenu, true);
    CHECK(s.sx == doctest::Approx(stretch.sx));
    CHECK(s.sy == doctest::Approx(stretch.sy));
    CHECK(s.ty == doctest::Approx(stretch.ty));
    // An unusable view: the whole picture (no fit).
    const auto none = P1FitFor({0, 0, 0, 1080}, 1920, 1080, CoopLocalHud::FitMode::Keep, kMapMenu, true);
    CHECK(none.sx == doctest::Approx(1));
    CHECK(none.ty == doctest::Approx(0));
}

TEST_CASE("local hud anchor: the stored matrices take each screen's own fit") {
    // Two canvases: a MapMenu_00 screen and an unknown one, each with the game's ortho stored (M, then its y-flip).
    std::vector<std::uint8_t> mem(0x1000, 0);
    const std::uint64_t base = 0x10000;
    const auto at = [&](std::uint64_t a) { return mem.data() + (a - base); };
    const std::uint64_t c1 = base + 0x200, c2 = base + 0x800;
    CoopLocalSplit::CanvasMtx m{};
    m[0] = 2.0f / 3840, m[5] = 2.0f / 2160, m[10] = 1, m[15] = 1;
    CoopLocalSplit::CanvasMtx stored = m;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) stored[16 + j * 4 + i] = m[j * 4 + i];
        stored[16 + j * 4 + 1] = -m[j * 4 + 1];
    }
    for (const auto& [c, vt] : {std::pair{c1, kMapMenu}, std::pair{c2, kUnknown}}) {
        std::memcpy(at(c - CoopLocalSplit::kCanvasScreen), &vt, 8);
        std::memcpy(at(c + CoopLocalSplit::kCanvasMtx), stored.data(), sizeof stored);
    }
    const CoopLocalSplit::HudCanvases::Read read = [&](std::uint64_t a, void* o, std::size_t n) {
        if (a < base || a + n > base + mem.size()) return false;
        std::memcpy(o, at(a), n);
        return true;
    };
    const CoopLocalSplit::HudCanvases::Write write = [&](std::uint64_t a, const void* v, std::size_t n) {
        if (a < base || a + n > base + mem.size()) return false;
        std::memcpy(at(a), v, n);
        return true;
    };
    CoopLocalSplit::HudCanvases canvases;
    CHECK(canvases.Note(c1, kMapMenu, 1));
    CHECK(canvases.Note(c2, kUnknown, 1));
    std::vector<std::uint64_t> asked;
    const auto fit_of = [&](std::uint64_t vt) {
        asked.push_back(vt);
        return P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, vt, true);
    };
    CHECK(canvases.Step(true, fit_of, 10, read, write) == 2);
    CHECK(asked.size() == 2);
    float w1[32], w2[32];
    std::memcpy(w1, at(c1 + CoopLocalSplit::kCanvasMtx), sizeof w1);
    std::memcpy(w2, at(c2 + CoopLocalSplit::kCanvasMtx), sizeof w2);
    // Row 1's translation (column 3): the minimap's screen at the bottom half (-0.5), the unknown at the top (0.5).
    CHECK(w1[13] == doctest::Approx(-0.5));
    CHECK(w2[13] == doctest::Approx(0.5));
    CHECK(w1[29] == doctest::Approx(0.5));   // (the y-flipped copy: negated)
    // Both at half size and in the left half (column 3 of row 0: -0.5).
    CHECK(w1[0] == doctest::Approx(1.0f / 3840));
    CHECK(w1[12] == doctest::Approx(-0.5));
    CHECK(w2[12] == doctest::Approx(-0.5));
    // Whole again: the game's own matrices back, without asking for a fit.
    asked.clear();
    CHECK(canvases.Step(false, fit_of, 11, read, write) == 2);
    CHECK(asked.empty());
    CHECK(std::memcmp(at(c1 + CoopLocalSplit::kCanvasMtx), stored.data(), sizeof stored) == 0);
}

TEST_CASE("local hud anchor: rupees at the bottom left of each player's view, not halfway down") {
    const Box p2{960, 0, 960, 1080}, p1{0, 0, 960, 1080};
    // Player 2's (rounds M10a and M11a: at 1010, 492 with the top box).
    const Box low = RupeeBox(p2, 1920, 1080, true);
    CHECK(low == Box{960, 540, 960, 540});
    Stats s;
    s.rupees = 7;
    const Layout before = CoopLocalHud::Place(CoopLocalHud::HudBox(p2, 1920, 1080), s, false);
    const Layout after = CoopLocalHud::Place(CoopLocalHud::HudBox(p2, 1920, 1080), s, false, CoopLocalHud::kButtonTop, &low);
    REQUIRE(before.pieces.size() == 1);
    REQUIRE(after.pieces.size() == 1);
    CHECK(before.pieces[0].at.y + before.pieces[0].at.h == doctest::Approx(540 - CoopLocalHud::kRupeeBottom * 0.75));
    CHECK(after.pieces[0].at.y + after.pieces[0].at.h == doctest::Approx(1080 - CoopLocalHud::kRupeeBottom * 0.75));
    CHECK(after.pieces[0].at.x == doctest::Approx(before.pieces[0].at.x));   // (the same distance from the left edge)
    CHECK((after.pieces[0].art == Art::Rupee));
    REQUIRE(after.texts.size() == 1);
    CHECK(after.texts[0].s == "7");
    CHECK(after.texts[0].y > 1000);
    // Anchors off: the top box, as before.
    CHECK(RupeeBox(p2, 1920, 1080, false) == CoopLocalHud::HudBox(p2, 1920, 1080));
    // Player 1's: the same counter at the bottom left of the left half, inside it.
    Layout l;
    CoopLocalHud::PlaceRupees(RupeeBox(p1, 1920, 1080, true), 7, l);
    REQUIRE(l.pieces.size() == 1);
    CHECK(l.pieces[0].at.x == doctest::Approx(CoopLocalHud::kRupeeX * 0.75));
    CHECK(l.pieces[0].at.y + l.pieces[0].at.h == doctest::Approx(1080 - CoopLocalHud::kRupeeBottom * 0.75));
    CHECK(l.texts[0].x < 960);
    // No rupees read: nothing.
    Layout none;
    CoopLocalHud::PlaceRupees(RupeeBox(p1, 1920, 1080, true), -1, none);
    CHECK(none.pieces.empty());
    // Stacked: player 2's below, at its left.
    CHECK(RupeeBox({0, 540, 1920, 540}, 1920, 1080, true) == Box{0, 540, 960, 540});
}

TEST_CASE("local hud anchor: player 1's view is the layer rect's part of the window, only while split in two") {
    const auto side = P1View(0, 0, 640, 720, 1920, 1080);
    REQUIRE(side);
    CHECK(*side == Box{0, 0, 960, 1080});
    const auto stacked = P1View(0, 0, 1280, 360, 1920, 1080);
    REQUIRE(stacked);
    CHECK(*stacked == Box{0, 0, 1920, 540});
    CHECK_FALSE(P1View(0, 0, 1280, 720, 1920, 1080));   // (whole: no split)
    CHECK_FALSE(P1View(0, 0, 640, 360, 1920, 1080));    // (a quarter: later)
}
