// Tests for the quick item swap's item row in a player's half (lichii/hook/coop_local_qs_strip.h): the game's row as
// measured, its scroll, and that every item can be brought to the middle of the opener's half and is never drawn
// outside it, for many item counts, every picked item, every split layout and window size. Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_quickswap.h"

namespace {

using namespace CoopLocalQsStrip;
using CoopLocalLayout::Rect;
using CoopLocalLayout::Split;

CoopLocalQuickSwap::Switches Env(const std::map<std::string, std::string>& env) {
    return CoopLocalQuickSwap::Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

// Today's carousel box (rc2, before F3b / F3c), kept here word for word to prove the off-switch gives it back.
CoopLocalHudAnchor::Box OldBox(const Rect& view, int whole_w, int whole_h, int scale_pct) {
    using namespace CoopLocalHudAnchor;
    Box b = AnchoredBox(BoxOf(view), static_cast<float>(whole_w), static_cast<float>(whole_h), Anchor{V::Middle, H::Middle});
    if (!(b.w > 0) || !(b.h > 0)) return {};
    const float k = static_cast<float>(scale_pct) / 100.0f;
    const float cx = b.x + b.w * 0.5f, cy = b.y + b.h * 0.5f;
    b.w *= k, b.h *= k;
    b.x = cx - b.w * 0.5f, b.y = cy - b.h * 0.5f;
    return b;
}
bool SameBox(const CoopLocalHudAnchor::Box& a, const CoopLocalHudAnchor::Box& b) {
    return std::memcmp(&a.x, &b.x, sizeof a.x) == 0 && std::memcmp(&a.y, &b.y, sizeof a.y) == 0 &&
           std::memcmp(&a.w, &b.w, sizeof a.w) == 0 && std::memcmp(&a.h, &b.h, sizeof a.h) == 0;
}

struct Window {
    int w, h;
};
constexpr std::array<Window, 9> kWindows = {{{1280, 720}, {1280, 800}, {1366, 768}, {1920, 1080}, {1920, 1200},
                                              {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}}};

const Rect kP1{0, 0, 960, 1080}, kP2{960, 0, 960, 1080};   // side by side at 1080p (ChaoticSPARTAN1's stills)

TEST_CASE("qs strip: the measured row, 3 items whole each side of the picked one, the 4th under the game's edge") {
    CHECK(WholeEachSide() == 3);
    // round sak12, kid, Empty Bottle picked (item 5 of Deku Stick, Slingshot, Boomerang, Deku Nut, Bomb, Empty Bottle)
    CHECK(SeenOf(5, 5) == Seen::whole);
    CHECK(SeenOf(5, 4) == Seen::whole);
    CHECK(SeenOf(5, 2) == Seen::whole);
    CHECK(SeenOf(5, 1) == Seen::edge);     // (the Slingshot, cut at the half's left: what ChaoticSPARTAN1 saw)
    CHECK(SeenOf(5, 0) == Seen::hidden);   // (the Deku Stick: not drawn at all)
    // two steps left (kid-qspick-p1-b-2-moved: Deku Nut picked): the Deku Stick is whole, the Bottle too
    CHECK(Step(Step(5, 6, -1), 6, -1) == 3);
    CHECK(SeenOf(3, 0) == Seen::whole);
    CHECK(SeenOf(3, 5) == Seen::whole);
    // the edge item: a part of it is drawn, from the edge in
    const LRect d = DrawnRect(5, 1);
    CHECK(d.x0 == doctest::Approx(-kEdgeX));
    CHECK(d.x1 > d.x0);
    CHECK(DrawnRect(5, 0).x1 <= DrawnRect(5, 0).x0);
}

TEST_CASE("qs strip: a step moves one item, stops at the ends, never wraps") {
    CHECK(Step(0, 6, -1) == 0);
    CHECK(Step(5, 6, 1) == 5);   // (sak12: player 2's two steps right from the Empty Bottle changed nothing)
    CHECK(Step(2, 6, 1) == 3);
    CHECK(Step(2, 6, -1) == 1);
    CHECK(Step(2, 6, 0) == 2);
    CHECK(Step(0, 1, 1) == 0);
    CHECK(Step(0, 1, -1) == 0);
    CHECK(Step(3, 0, 1) == 0);
}

TEST_CASE("qs strip: every item can be picked from every start, for 1 to 40 items, and is then whole in the middle of the half") {
    long walks = 0, bad = 0;
    std::string first;
    for (int n = 1; n <= 40; n++)
        for (int start = 0; start < n; start++)
            for (int dir : {-1, 1}) {
                std::vector<bool> seen(static_cast<std::size_t>(n), false);
                int at = start, steps = 0;
                seen[static_cast<std::size_t>(at)] = true;
                for (;;) {
                    const int next = Step(at, n, dir);
                    if (next == at) break;
                    at = next, steps++;
                    seen[static_cast<std::size_t>(at)] = true;
                    for (const Rect& v : {kP1, kP2}) {
                        const Look k = LookAt(v, 1920, 1080, {}, n, at);
                        if (!k.All()) {
                            bad++;
                            if (first.empty()) first = std::to_string(n) + " items, picked " + std::to_string(at);
                        }
                    }
                }
                walks++;
                // walking left from `start` reaches item 0 in `start` steps, right reaches the last in n-1-start
                CHECK(at == (dir < 0 ? 0 : n - 1));
                CHECK(steps == (dir < 0 ? start : n - 1 - start));
                // a walk to one end and back to the other picks every item on the way
                if (dir < 0) {
                    for (int s = 0; s < n - 1; s++) at = Step(at, n, 1), seen[static_cast<std::size_t>(at)] = true;
                    for (int i = 0; i < n; i++) CHECK(seen[static_cast<std::size_t>(i)]);
                }
            }
    CHECK(walks == 2 * 820);
    INFO(first);
    CHECK(bad == 0);
}

TEST_CASE("qs strip: nothing of the carousel ever leaves the opener's view (counts 1-30, every pick, layouts, windows, sizes, margins)") {
    long looks = 0, bad = 0;
    std::string first;
    for (const Window& win : kWindows)
        for (int players = 2; players <= 4; players++)
            for (Split split : {Split::Side, Split::Stacked}) {
                if (players > 2 && split == Split::Stacked) continue;
                const auto placed = CoopLocalLayout::Place(players, split, win.w, win.h);
                REQUIRE(placed.count == players);
                for (int seat = 0; seat < players; seat++)
                    for (int scale : {50, 75, 100, 125, 150, 200})
                        for (int margin : {0, 3, 6, 20})
                            for (int n = 1; n <= 30; n++)
                                for (int picked = 0; picked < n; picked++) {
                                    const Rect& v = placed.rect[static_cast<std::size_t>(seat)];
                                    const Look k = LookAt(v, win.w, win.h, {scale, true, margin}, n, picked);
                                    looks++;
                                    const int wl = std::min(picked, 3), wr = std::min(n - 1 - picked, 3);
                                    const int el = picked >= 4 ? 1 : 0, er = n - 1 - picked >= 4 ? 1 : 0;
                                    const bool counts = k.whole_left == wl && k.whole_right == wr && k.edge_left == el &&
                                                        k.edge_right == er && k.hidden == n - 1 - wl - wr - el - er;
                                    if (!k.All() || !counts) {
                                        bad++;
                                        if (first.empty())
                                            first = std::to_string(win.w) + "x" + std::to_string(win.h) + " players " +
                                                    std::to_string(players) + " seat " + std::to_string(seat) + " scale " +
                                                    std::to_string(scale) + " margin " + std::to_string(margin) + " n " +
                                                    std::to_string(n) + " picked " + std::to_string(picked);
                                    }
                                }
            }
    INFO(first);
    CHECK(looks > 1000000);
    CHECK(bad == 0);
}

TEST_CASE("qs strip: the off-switch (keep-in off, no margin) is today's box, bit for bit, and at the default size so is keep-in on") {
    long n = 0;
    for (const Window& win : kWindows)
        for (int players = 2; players <= 4; players++)
            for (Split split : {Split::Side, Split::Stacked}) {
                const auto placed = CoopLocalLayout::Place(players, split, win.w, win.h);
                for (int seat = 0; seat < placed.count; seat++) {
                    const Rect& v = placed.rect[static_cast<std::size_t>(seat)];
                    for (int scale = 50; scale <= 200; scale += 5) {
                        CHECK(SameBox(CarouselBox(v, win.w, win.h, {scale, false, 0}), OldBox(v, win.w, win.h, scale)));
                        n++;
                    }
                    const CoopLocalHudAnchor::Box a = CarouselBox(v, win.w, win.h, {100, true, 0});
                    const CoopLocalHudAnchor::Box b = OldBox(v, win.w, win.h, 100);
                    CHECK(a.x == doctest::Approx(b.x));
                    CHECK(a.y == doctest::Approx(b.y));
                    CHECK(a.w == doctest::Approx(b.w));
                    CHECK(a.h == doctest::Approx(b.h));
                }
            }
    CHECK(n > 1000);
    // and through the fit the HUD site gets
    for (const Rect& v : {kP1, kP2}) {
        const CoopLocalSplit::Fit f = CoopLocalQuickSwap::CarouselFit(v, 1920, 1080, 100);
        const CoopLocalSplit::Fit g = CoopLocalQuickSwap::CarouselFit(v, 1920, 1080, 100, true, 0);
        CHECK(f.sx == doctest::Approx(g.sx));
        CHECK(f.sy == doctest::Approx(g.sy));
        CHECK(f.tx == doctest::Approx(g.tx));
        CHECK(f.ty == doctest::Approx(g.ty));
    }
    CHECK(CarouselBox({0, 0, 0, 1080}, 1920, 1080, {}).w == 0.0f);
    CHECK(CoopLocalQuickSwap::CarouselFit({0, 0, 0, 1080}, 1920, 1080).sx == 1.0);
}

TEST_CASE("qs strip: ChaoticSPARTAN1's stills, side by side at 1080p: where the picked item and the cut one are in each half") {
    for (int seat = 0; seat < 2; seat++) {
        const Rect& v = seat == 0 ? kP1 : kP2;
        const CoopLocalHudAnchor::Box b = CarouselBox(v, 1920, 1080, {});
        CHECK(b.x == doctest::Approx(v.x));
        CHECK(b.w == doctest::Approx(960.0));
        CHECK(b.y == doctest::Approx(270.0));
        const PxRect pick = ToWindow(b, ItemRect(5, 5));
        CHECK((pick.x0 + pick.x1) * 0.5 == doctest::Approx(v.x + 480.0));   // (x 480 / 1440 in the stills)
        CHECK((pick.y0 + pick.y1) * 0.5 == doctest::Approx(524.0));         // (y 524 in the stills)
        CHECK(pick.W() == doctest::Approx(80.0));
        const PxRect cut = ToWindow(b, DrawnRect(5, 1));
        CHECK(cut.x0 == doctest::Approx(v.x + 24.0));   // (the game's own edge: 24 px into the half, not past it)
        CHECK(cut.x1 < pick.x0);
        const Look k = LookAt(v, 1920, 1080, {}, 6, 5);
        CHECK(k.All());
        CHECK(k.whole_left == 3);
        CHECK(k.edge_left == 1);
        CHECK(k.hidden == 1);
        // F3c margin 6: the same layout 12 % smaller, the edge 79 px from the divider, nothing outside the half
        const CoopLocalHudAnchor::Box m = CarouselBox(v, 1920, 1080, {100, true, 6});
        CHECK(m.w == doctest::Approx(960.0 * 0.88));
        const PxRect mc = ToWindow(m, DrawnRect(5, 1));
        CHECK(mc.x0 - v.x == doctest::Approx(57.6 + 0.88 * 24.0));
        CHECK(LookAt(v, 1920, 1080, {100, true, 6}, 6, 5).All());
    }
}

TEST_CASE("qs strip: the size switch over 100 stays in the half with keep-in, crosses the divider without it") {
    const Look on = LookAt(kP2, 1920, 1080, {150, true, 0}, 12, 6);
    CHECK(on.All());
    CHECK(CarouselBox(kP2, 1920, 1080, {150, true, 0}).w == doctest::Approx(960.0));
    const Look off = LookAt(kP2, 1920, 1080, {150, false, 0}, 12, 6);
    CHECK(off.ok);
    CHECK_FALSE(off.layout_inside);      // (today with LICHII_COOP_LOCAL_QS_SCALE=150: into player 1's half)
    CHECK_FALSE(off.items_inside);       // (the edge items of her row are drawn in his half)
    CHECK(off.picked_inside);
    // stacked: keep-in caps by the band's height too
    const auto st = CoopLocalLayout::Place(2, Split::Stacked, 1920, 1080);
    const CoopLocalHudAnchor::Box s = CarouselBox(st.rect[1], 1920, 1080, {200, true, 0});
    CHECK(s.h == doctest::Approx(540.0));
    CHECK(s.y == doctest::Approx(540.0));
    CHECK(LookAt(st.rect[1], 1920, 1080, {200, true, 0}, 30, 0).All());
}

TEST_CASE("qs strip: the switches, F3b on unless 0, F3c off unless set, clamped") {
    const CoopLocalQuickSwap::Switches d = Env({});
    CHECK(d.keep_in);
    CHECK(d.margin_pct == 0);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_KEEPIN", "0"}}).keep_in);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_KEEPIN", "1"}}).keep_in);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_MARGIN", "6"}}).margin_pct == 6);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_MARGIN", "99"}}).margin_pct == 20);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_MARGIN", "-3"}}).margin_pct == 0);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_MARGIN", "junk"}}).margin_pct == 0);
    CHECK(CarouselBox(kP1, 1920, 1080, {100, true, 99}).w == doctest::Approx(960.0 * 0.6));   // (20 at most)
    // the default switches give the same carousel fit as rc2 for every carousel canvas
    const auto side = CoopLocalQuickSwap::ViewsFor(2, Split::Side, 1920, 1080);
    CoopLocalQuickSwap::Switches old;
    old.keep_in = false;
    for (int owner = 0; owner < 2; owner++) {
        const auto a = CoopLocalQuickSwap::FitFor(d, 0x84c0ac28, owner, 0, side, false, CoopLocalHud::FitMode::Keep, true);
        const auto b = CoopLocalQuickSwap::FitFor(old, 0x84c0ac28, owner, 0, side, false, CoopLocalHud::FitMode::Keep, true);
        REQUIRE(a);
        REQUIRE(b);
        CHECK(a->sx == doctest::Approx(b->sx));
        CHECK(a->tx == doctest::Approx(b->tx));
        CHECK(a->ty == doctest::Approx(b->ty));
    }
}

TEST_CASE("qs strip: the log line, once per carousel, says where its box is") {
    const std::string s = Describe(1, kP2, 1920, 1080, {});
    CHECK(s.find("player 2's carousel box 960,270 960x540 in their view 960,0 960x1080 (inside)") != std::string::npos);
    CHECK(s.find("picked frame 1400,484 80x80") != std::string::npos);
    CHECK(s.find("3 whole items each side") != std::string::npos);
    CHECK(Describe(1, kP2, 1920, 1080, {150, false, 0}).find("CROSSES THE VIEW'S SIDE") != std::string::npos);
    CHECK(Describe(0, {0, 0, 0, 0}, 1920, 1080, {}).find("no room") != std::string::npos);

    CoopLocalQuickSwap::Live live;
    CoopLocalQuickSwap::Live::In in;
    in.local = true, in.can_start = true, in.in_play[0] = true, in.extra[0].there = true;
    const auto side = CoopLocalQuickSwap::ViewsFor(2, Split::Side, 1920, 1080);
    live.Step(in), live.Publish();
    CHECK_FALSE(live.BoxNote(side));   // (no carousel)
    in.extra[0].buttons = CoopLocalQuickSwap::kL;   // (player 2 holds L)
    live.Step(in), live.Publish();
    REQUIRE(live.FitsNow());
    const auto note = live.BoxNote(side);
    REQUIRE(note);
    CHECK(note->find("player 2's carousel box 960,270") != std::string::npos);
    CHECK_FALSE(live.BoxNote(side));   // (once)
    live.Step(in), live.Publish();
    CHECK_FALSE(live.BoxNote(side));
    in.extra[0].buttons = 0;   // (let go: nothing opened, the session runs out)
    for (int i = 0; i < 80 && live.FitsNow(); i++) live.Step(in), live.Publish(), live.BoxNote(side);
    REQUIRE_FALSE(live.FitsNow());
    CHECK_FALSE(live.BoxNote(side));
    in.extra[0].buttons = CoopLocalQuickSwap::kL;   // (a new carousel: a new line)
    live.Step(in), live.Publish();
    REQUIRE(live.FitsNow());
    CHECK(live.BoxNote(side));
}


TEST_CASE("qs strip: one source of truth, the switched carousel fit is FitOf(CarouselBoxOf) for every size, keep-in and margin") {
    // (rc2ui-dim's backdrop shade draws from CarouselBoxOf: with a margin or a size cap it must still meet the game's
    // gradient at the REAL box's edge, else a bright band shows: review B2, MARGIN 6 at 1080p left y 777.6..810 bare)
    constexpr std::uint64_t kCarouselScreen = 0x84c0ac28;   // (a carousel part: RoleOf == carousel)
    REQUIRE(CoopLocalQuickSwap::RoleOf(kCarouselScreen) == CoopLocalQuickSwap::Role::carousel);
    for (const Window& win : kWindows)
        for (const Split split : {Split::Side, Split::Stacked})
            for (int players : {2, 3, 4}) {
                const auto views = CoopLocalQuickSwap::ViewsFor(players, split, win.w, win.h);
                for (int seat = 0; seat < views.count; seat++)
                    for (int scale : {50, 100, 150, 200})
                        for (bool keep : {false, true})
                            for (int margin : {0, 6, 20}) {
                                CoopLocalQuickSwap::Switches sw;
                                sw.scale_pct = scale, sw.keep_in = keep, sw.margin_pct = margin;
                                const auto f = CoopLocalQuickSwap::FitFor(sw, kCarouselScreen, seat, 0, views, false,
                                                                          CoopLocalHud::FitMode::Keep, true);
                                REQUIRE(f);
                                const CoopLocalHudAnchor::Box b = CoopLocalQuickSwap::CarouselBoxOf(sw, *views.Of(seat), win.w, win.h);
                                const CoopLocalSplit::Fit g = CoopLocalHudAnchor::FitOf(b, win.w, win.h);
                                const CoopLocalQsStrip::Opts o = CoopLocalQuickSwap::BoxOpts(sw);
                                CHECK((o.scale_pct == scale && o.keep_in == keep && o.margin_pct == margin));
                                CHECK(std::memcmp(&*f, &g, sizeof g) == 0);
                            }
            }
    // (the numbers of the review's case: MARGIN 6, side by side 1080p: the box 57.6,302.4 844.8 x 475.2, bottom 777.6)
    CoopLocalQuickSwap::Switches m6;
    m6.margin_pct = 6;
    const CoopLocalHudAnchor::Box b = CoopLocalQuickSwap::CarouselBoxOf(m6, kP1, 1920, 1080);
    CHECK(b.x == doctest::Approx(57.6));
    CHECK(b.w == doctest::Approx(844.8));
    CHECK(b.y == doctest::Approx(302.4));
    CHECK(b.y + b.h == doctest::Approx(777.6));
}

}  // namespace
