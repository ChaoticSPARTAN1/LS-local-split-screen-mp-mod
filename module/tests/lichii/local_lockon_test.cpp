// Tests for player 1's lock-on marker in split screen (lichii/hook/coop_local_lockon.h, stream rc2hud-16): the game's
// UIAttentionLockOnScreen placed at its target in his own view, at his HUD's size, never in player 2's half.
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hud_anchor.h"
#include "coop_local_lockon.h"

namespace {

using namespace CoopLocalLockOn;
using CoopLocalHud::Box;

const CoopLocalLayout::Rect kLeftR{0, 0, 960, 1080}, kTopR{0, 0, 1920, 540};
const Box kLeft{0, 0, 960, 1080}, kRight{960, 0, 960, 1080}, kTopHalf{0, 0, 1920, 540};

// The game's own UI product (the 3840 x 2160 grid to clip), column-major, with ultrawide `squeeze` of row 0.
CoopLocalSplit::CanvasMtx Ortho(double squeeze = 1.0) {
    CoopLocalSplit::CanvasMtx m{};
    m[0] = static_cast<float>(2.0 / 3840 * squeeze), m[5] = 2.0f / 2160, m[10] = 1, m[15] = 1;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) m[16 + j * 4 + i] = m[j * 4 + i];
        m[16 + j * 4 + 1] = -m[j * 4 + 1];
    }
    return m;
}

struct Px {
    double x, y;
};
// Where a layout point lands in the window (w x h) with the canvas product `m` and the fit `f`: as the GPU does with
// CoopLocalSplit::FitStored's matrix (its first copy).
Px Land(const CoopLocalSplit::CanvasMtx& m, const CoopLocalSplit::Fit& f, double lx, double ly, double w, double h) {
    const CoopLocalSplit::CanvasMtx o = CoopLocalSplit::FitStored(m, f, CoopLocalSplit::FlipOf(m));
    const double cx = o[0] * lx + o[4] * ly + o[12], cy = o[1] * lx + o[5] * ly + o[13];
    return {(cx + 1) * 0.5 * w, (1 - cy) * 0.5 * h};
}
// The same through the y-flipped copy (its row 1 is -M's; the screen draws with one or the other).
Px LandFlipped(const CoopLocalSplit::CanvasMtx& m, const CoopLocalSplit::Fit& f, double lx, double ly, double w, double h) {
    const CoopLocalSplit::CanvasMtx o = CoopLocalSplit::FitStored(m, f, CoopLocalSplit::FlipOf(m));
    const double cx = o[16] * lx + o[20] * ly + o[28], cy = -(o[17] * lx + o[21] * ly + o[29]);
    return {(cx + 1) * 0.5 * w, (1 - cy) * 0.5 * h};
}

CoopLocalSplit::Fit Keep(const CoopLocalLayout::Rect& v) { return CoopLocalHud::P1Fit(v, 1920, 1080, CoopLocalHud::FitMode::Keep); }

In MakeIn(const CoopLocalLayout::Rect& view, const CoopLocalSplit::CanvasMtx* orig, std::optional<Pane> pane,
          bool her = false) {
    In in;
    in.vtable = kScreenVtable, in.canvas = 0x5000, in.orig = orig;
    in.p1_view = CoopLocalHudAnchor::BoxOf(view), in.whole_w = 1920, in.whole_h = 1080;
    in.hud = Keep(view), in.stretch = CoopLocalSplit::HudFit(view, 1920, 1080);
    in.pane = pane, in.her_camera = her;
    return in;
}
Switches Sw(Mode m = Mode::point, Edge e = Edge::hide, bool hold = true) {
    Switches s;
    s.mode = m, s.edge = e, s.hold = hold, s.log = true;
    return s;
}

bool Same(const CoopLocalSplit::Fit& a, const CoopLocalSplit::Fit& b) {
    return a.sx == b.sx && a.sy == b.sy && a.tx == b.tx && a.ty == b.ty;
}

}  // namespace

TEST_CASE("local lockon: switches, point by default, 0 / stretch / edge / hold / log") {
    const auto env = [](std::map<std::string, std::string> m) {
        return Switches::FromEnv([m](const char* n) -> const char* {
            const auto it = m.find(n);
            return it == m.end() ? nullptr : it->second.c_str();
        });
    };
    const Switches d = env({});
    CHECK(d.mode == Mode::point);
    CHECK(d.edge == Edge::hide);
    CHECK(d.hold);
    CHECK(d.log);
    CHECK(env({{"LICHII_COOP_LOCAL_LOCKON", "0"}}).mode == Mode::off);
    CHECK(env({{"LICHII_COOP_LOCAL_LOCKON", "stretch"}}).mode == Mode::stretch);
    CHECK(env({{"LICHII_COOP_LOCAL_LOCKON", "off"}}).mode == Mode::point);   // (only "0" switches it off, as the others)
    CHECK(env({{"LICHII_COOP_LOCAL_LOCKON_EDGE", "clamp"}}).edge == Edge::clamp);
    CHECK(env({{"LICHII_COOP_LOCAL_LOCKON_EDGE", "free"}}).edge == Edge::free);
    CHECK(d.size == Size::world);
    CHECK(env({{"LICHII_COOP_LOCAL_LOCKON_SIZE", "hud"}}).size == Size::hud);
    CHECK_FALSE(env({{"LICHII_COOP_LOCAL_LOCKON_HOLD", "0"}}).hold);
    CHECK_FALSE(env({{"LICHII_COOP_LOCAL_LOCKON_LOG", "0"}}).log);
    CHECK(d.Text().find("at its target in his view") != std::string::npos);
    CHECK(env({{"LICHII_COOP_LOCAL_LOCKON", "0"}}).Text().find("as before") != std::string::npos);
}

TEST_CASE("local lockon: B044, today's top box puts a target in the middle of his view at y 270") {
    // The game's place for a target in the middle of his view: NDC 0, 0 over HIS view -> pane 0, 0.
    const CoopLocalSplit::CanvasMtx m = Ortho();
    const CoopLocalSplit::Fit today = CoopLocalHudAnchor::P1FitFor(kLeftR, 1920, 1080, CoopLocalHud::FitMode::Keep, kScreenVtable, true);
    const Px t = Land(m, today, 0, 0, 1920, 1080);
    CHECK(t.x == doctest::Approx(480));
    CHECK(t.y == doctest::Approx(270));   // (the bug: half way up)
    const Px bottom = Land(m, today, 0, -1080, 1920, 1080);
    CHECK(bottom.y == doctest::Approx(540));   // (his view's bottom edge marked at its middle)
    // Off his view's side: in player 2's half today.
    CHECK(Land(m, today, 1920 * 1.3, 0, 1920, 1080).x > 960);
    // The fix: where the NDC is in his view.
    const auto p = PointFit(kLeft, 1920, 1080, Keep(kLeftR).sx, Keep(kLeftR).sy, {0, 0}, {0, 0}, m, Edge::hide);
    REQUIRE(p);
    const Px f = Land(m, p->fit, 0, 0, 1920, 1080);
    CHECK(f.x == doctest::Approx(480));
    CHECK(f.y == doctest::Approx(540));
}

TEST_CASE("local lockon: point fit lands the place where its NDC is in his view, side by side and stacked") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    for (const auto& [view, box] : {std::pair{kLeftR, kLeft}, std::pair{kTopR, kTopHalf}}) {
        const CoopLocalSplit::Fit hud = Keep(view);
        for (float nx = -1.0f; nx <= 1.0f; nx += 0.25f)
            for (float ny = -1.0f; ny <= 1.0f; ny += 0.25f) {
                const Place pl{nx * kGridHalfW, ny * kGridHalfH};
                const auto p = PointFit(box, 1920, 1080, hud.sx, hud.sy, pl, pl, m, Edge::hide);
                REQUIRE(p);
                CHECK(p->where == Where::inside);
                const double wx = box.x + (nx + 1) * 0.5 * box.w, wy = box.y + (1 - ny) * 0.5 * box.h;
                const Px got = Land(m, p->fit, pl.x, pl.y, 1920, 1080);
                CHECK(got.x == doctest::Approx(wx).epsilon(1e-4));
                CHECK(got.y == doctest::Approx(wy).epsilon(1e-4));
                CHECK(p->wx == doctest::Approx(wx));
                CHECK(p->wy == doctest::Approx(wy));
                // The y-flipped copy lands it at the same pixel.
                const Px fl = LandFlipped(m, p->fit, pl.x, pl.y, 1920, 1080);
                CHECK(fl.x == doctest::Approx(wx).epsilon(1e-4));
                CHECK(fl.y == doctest::Approx(wy).epsilon(1e-4));
            }
    }
}

TEST_CASE("local lockon: the pane drawn at another place (her camera's) still lands at his place") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    const CoopLocalSplit::Fit hud = Keep(kLeftR);
    const Place his{-600, 400}, hers{1700, -900};
    const auto p = PointFit(kLeft, 1920, 1080, hud.sx, hud.sy, his, hers, m, Edge::hide);
    REQUIRE(p);
    const Px got = Land(m, p->fit, hers.x, hers.y, 1920, 1080);
    CHECK(got.x == doctest::Approx(kLeft.x + (his.x / kGridHalfW + 1) * 0.5 * kLeft.w));
    CHECK(got.y == doctest::Approx(kLeft.y + (1 - his.y / kGridHalfH) * 0.5 * kLeft.h));
}

TEST_CASE("local lockon: the marker keeps his HUD's size around its place (not squeezed)") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    const CoopLocalSplit::Fit hud = Keep(kLeftR);   // (side by side: one scale, 0.5)
    CHECK(hud.sx == doctest::Approx(0.5));
    CHECK(hud.sy == doctest::Approx(0.5));
    const Place pl{300, -200};
    const auto p = PointFit(kLeft, 1920, 1080, hud.sx, hud.sy, pl, pl, m, Edge::hide);
    REQUIRE(p);
    const Px o = Land(m, p->fit, pl.x, pl.y, 1920, 1080);
    const Px dx = Land(m, p->fit, pl.x + 200, pl.y, 1920, 1080), dy = Land(m, p->fit, pl.x, pl.y + 200, 1920, 1080);
    // 200 grid units = 100 window pixels at full size; his HUD's half size gives 50 both ways.
    CHECK(dx.x - o.x == doctest::Approx(50));
    CHECK(o.y - dy.y == doctest::Approx(50));
    // The stretch switch: the same place, the art out of shape (50 across, 100 down).
    const CoopLocalSplit::Fit st = CoopLocalSplit::HudFit(kLeftR, 1920, 1080);
    const Px so = Land(m, st, pl.x, pl.y, 1920, 1080), sdx = Land(m, st, pl.x + 200, pl.y, 1920, 1080),
             sdy = Land(m, st, pl.x, pl.y + 200, 1920, 1080);
    CHECK(so.x == doctest::Approx(o.x));
    CHECK(so.y == doctest::Approx(o.y));
    CHECK(sdx.x - so.x == doctest::Approx(50));
    CHECK(so.y - sdy.y == doctest::Approx(100));
    // His HUD in the stretch fit mode: the marker follows it (two scales).
    const CoopLocalSplit::Fit hs = CoopLocalHud::P1Fit(kLeftR, 1920, 1080, CoopLocalHud::FitMode::Stretch);
    const auto ps = PointFit(kLeft, 1920, 1080, hs.sx, hs.sy, pl, pl, m, Edge::hide);
    REQUIRE(ps);
    CHECK(Land(m, ps->fit, pl.x, pl.y, 1920, 1080).x == doctest::Approx(o.x));
}

TEST_CASE("local lockon: the board draws it at the world's size in his view (as single player), SIZE=hud at his HUD's") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    CHECK(WorldScale(kLeft, 1080) == doctest::Approx(1.0));
    CHECK(WorldScale(kTopHalf, 1080) == doctest::Approx(0.5));
    CHECK(WorldScale({0, 0, 1920, 2160}, 1080) == doctest::Approx(1.0));   // (at most 1)
    CHECK(WorldScale({0, 0, 0, 0}, 1080) == 0.0);
    const auto size = [&](const Switches& sw, const CoopLocalLayout::Rect& view) {
        Board b(sw);
        const Place pl{-300, 250};
        const auto fit = b.FitFor(MakeIn(view, &m, Pane{pl, true, 7}), {});
        REQUIRE(fit);
        const Px o = Land(m, *fit, pl.x, pl.y, 1920, 1080), dx = Land(m, *fit, pl.x + 200, pl.y, 1920, 1080),
                 dy = Land(m, *fit, pl.x, pl.y + 200, 1920, 1080);
        // and at its place in his view
        CHECK(o.x == doctest::Approx(view.x + (pl.x / kGridHalfW + 1) * 0.5 * view.w));
        CHECK(o.y == doctest::Approx(view.y + (1 - pl.y / kGridHalfH) * 0.5 * view.h));
        return std::pair{dx.x - o.x, o.y - dy.y};
    };
    // 200 grid units are 100 window pixels in the whole picture.
    const auto [wx, wy] = size(Sw(), kLeftR);
    CHECK(wx == doctest::Approx(100));
    CHECK(wy == doctest::Approx(100));
    const auto [sx, sy] = size(Sw(), kTopR);   // (stacked: the world at half size, so the marker too)
    CHECK(sx == doctest::Approx(50));
    CHECK(sy == doctest::Approx(50));
    Switches hud = Sw();
    hud.size = Size::hud;
    const auto [hx, hy] = size(hud, kLeftR);
    CHECK(hx == doctest::Approx(50));
    CHECK(hy == doctest::Approx(50));
}

TEST_CASE("local lockon: never in player 2's half: outside his view not drawn, clamp keeps it at his edge") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    const CoopLocalSplit::Fit hud = Keep(kLeftR);
    const Place off{1.3f * kGridHalfW, 0.0f};   // (in front of him, off his view's right side: in her half today)
    const auto h = PointFit(kLeft, 1920, 1080, hud.sx, hud.sy, off, off, m, Edge::hide);
    REQUIRE(h);
    CHECK(h->where == Where::outside);
    CHECK(Same(h->fit, kHiddenFit));
    // The hidden fit puts the whole canvas off the picture (both copies).
    const Px hp = Land(m, h->fit, 0, 0, 1920, 1080), hf = LandFlipped(m, h->fit, 0, 0, 1920, 1080);
    CHECK((hp.x > 1920 || hp.x < 0 || hp.y > 1080 || hp.y < 0));
    CHECK((hf.x > 1920 || hf.x < 0 || hf.y > 1080 || hf.y < 0));
    const auto c = PointFit(kLeft, 1920, 1080, hud.sx, hud.sy, off, off, m, Edge::clamp);
    REQUIRE(c);
    CHECK(c->where == Where::clamped);
    CHECK(Land(m, c->fit, off.x, off.y, 1920, 1080).x == doctest::Approx(960));
    const auto low = PointFit(kLeft, 1920, 1080, hud.sx, hud.sy, {-2500, -1500}, {-2500, -1500}, m, Edge::clamp);
    REQUIRE(low);
    const Px lp = Land(m, low->fit, -2500, -1500, 1920, 1080);
    CHECK(std::fabs(lp.x) < 1e-3);
    CHECK(lp.y == doctest::Approx(1080));
    const auto fr = PointFit(kLeft, 1920, 1080, hud.sx, hud.sy, off, off, m, Edge::free);
    REQUIRE(fr);
    CHECK(fr->where == Where::outside);
    CHECK(Land(m, fr->fit, off.x, off.y, 1920, 1080).x > 960);
    // His view on the right (a mirrored layout): an off-left place is hidden too.
    const auto r = PointFit(kRight, 1920, 1080, hud.sx, hud.sy, {-1.2f * kGridHalfW, 0}, {-1.2f * kGridHalfW, 0}, m, Edge::hide);
    REQUIRE(r);
    CHECK(r->where == Where::outside);
    // Every place inside his view is drawn left of the split line.
    for (float nx = -1.0f; nx <= 1.0f; nx += 0.1f) {
        const auto q = PointFit(kLeft, 1920, 1080, hud.sx, hud.sy, {nx * kGridHalfW, 0}, {nx * kGridHalfW, 0}, m, Edge::hide);
        REQUIRE(q);
        CHECK(q->wx <= 960.0f + 1e-3f);
    }
}

TEST_CASE("local lockon: an ultrawide-squeezed canvas, other window sizes, junk") {
    const CoopLocalSplit::CanvasMtx sq = Ortho(0.75);
    const CoopLocalLayout::Rect v{0, 0, 1024, 1152};   // (2048 x 1152, the test window)
    const CoopLocalSplit::Fit hud = CoopLocalHud::P1Fit(v, 2048, 1152, CoopLocalHud::FitMode::Keep);
    const Box b = CoopLocalHudAnchor::BoxOf(v);
    const Place pl{960, 540};   // NDC 0.5, 0.5
    const auto p = PointFit(b, 2048, 1152, hud.sx, hud.sy, pl, pl, sq, Edge::hide);
    REQUIRE(p);
    const Px got = Land(sq, p->fit, pl.x, pl.y, 2048, 1152);
    CHECK(got.x == doctest::Approx(768));
    CHECK(got.y == doctest::Approx(288));
    // 4K full screen.
    const CoopLocalLayout::Rect v4{0, 0, 1920, 2160};
    const CoopLocalSplit::Fit h4 = CoopLocalHud::P1Fit(v4, 3840, 2160, CoopLocalHud::FitMode::Keep);
    const auto p4 = PointFit(CoopLocalHudAnchor::BoxOf(v4), 3840, 2160, h4.sx, h4.sy, {0, -540}, {0, -540}, Ortho(), Edge::hide);
    REQUIRE(p4);
    const Px g4 = Land(Ortho(), p4->fit, 0, -540, 3840, 2160);
    CHECK(g4.x == doctest::Approx(960));
    CHECK(g4.y == doctest::Approx(1620));
    // Junk: no fit.
    CHECK_FALSE(PointFit(kLeft, 1920, 1080, 0.5, 0.5, {NAN, 0}, {NAN, 0}, Ortho(), Edge::hide));
    CHECK_FALSE(PointFit(kLeft, 1920, 1080, 0.5, 0.5, {1e9f, 0}, {1e9f, 0}, Ortho(), Edge::hide));
    CHECK_FALSE(PointFit({0, 0, 0, 0}, 1920, 1080, 0.5, 0.5, {0, 0}, {0, 0}, Ortho(), Edge::hide));
    CHECK_FALSE(PointFit(kLeft, 0, 1080, 0.5, 0.5, {0, 0}, {0, 0}, Ortho(), Edge::hide));
    CHECK_FALSE(PointFit(kLeft, 1920, 1080, 0, 0.5, {0, 0}, {0, 0}, Ortho(), Edge::hide));
}

TEST_CASE("local lockon: her camera's places are not taken, his last one is kept a few frames") {
    constexpr std::uint32_t kA = 7;
    Hold h;
    const Place his{100, 50}, hers{-900, 300};
    auto o = h.Step(his, true, kA, false, true);
    CHECK(o.took == Took::taken);
    CHECK(o.new_target);
    REQUIRE(o.use);
    CHECK(*o.use == his);
    for (int i = 0; i < kHoldFrames; i++) {
        o = h.Step(hers, true, kA, true, true);
        CHECK(o.took == Took::kept);
        CHECK_FALSE(o.new_target);
        REQUIRE(o.use);
        CHECK(*o.use == his);
    }
    o = h.Step(hers, true, kA, true, true);   // (held too long: not drawn rather than at her place)
    CHECK(o.took == Took::hidden);
    CHECK_FALSE(o.use);
    o = h.Step(his, true, kA, false, true);
    CHECK(o.took == Took::taken);
    // Her camera first, nothing of his yet: not drawn.
    Hold h2;
    o = h2.Step(hers, true, kA, true, true);
    CHECK(o.took == Took::hidden);
    CHECK_FALSE(o.use);
    // Hidden by the game with his camera (the target behind him): nothing kept after.
    Hold h3;
    h3.Step(his, true, kA, false, true);
    o = h3.Step(his, false, kA, false, true);
    CHECK(o.took == Took::none);
    o = h3.Step(hers, true, kA, true, true);
    CHECK(o.took == Took::hidden);
    // HOLD=0: every place taken, hers too.
    Hold h4;
    o = h4.Step(hers, true, kA, true, false);
    CHECK(o.took == Took::taken);
    REQUIRE(o.use);
    CHECK(*o.use == hers);
    // No pane read: nothing, and the hold forgets.
    o = h.Step(std::nullopt, true, kA, false, true);
    CHECK(o.took == Took::none);
    o = h.Step(hers, true, kA, true, true);
    CHECK(o.took == Took::hidden);
}

TEST_CASE("local lockon: letting go keeps the pane shown, the game leaves it, his last place stays frozen") {
    // The game's code: on letting go the screen's target id goes to -1 and nothing hides the pane (shown stays true);
    // the pane keeps the place of its last update (here one made with HER camera).
    constexpr std::uint32_t kA = 7;
    const Place his{100, 50}, hers{-900, 300};
    Hold h;
    h.Step(his, true, kA, false, true);
    h.Step(hers, true, kA, true, true);   // (kept)
    for (int i = 0; i < 3 * kHoldFrames; i++) {   // (no age limit: the game writes no place, whatever the camera)
        const auto o = h.Step(hers, true, kNoTarget, i % 2 == 1, true);
        CHECK(o.took == Took::frozen);
        CHECK_FALSE(o.new_target);
        REQUIRE(o.use);
        CHECK(*o.use == his);
    }
    // Hidden by the game at its last update, then let go: still not drawn.
    Hold g;
    g.Step(his, true, kA, false, true);
    g.Step(his, false, kA, false, true);
    auto o = g.Step(his, false, kNoTarget, false, true);
    CHECK(o.took == Took::none);
    CHECK_FALSE(o.use);
    // Never locked (the screen's first frames: the pane shown, no target): where the game left it.
    Hold n;
    o = n.Step(Place{0, 0}, true, kNoTarget, true, true);
    CHECK(o.took == Took::idle);
    REQUIRE(o.use);
    CHECK(*o.use == Place{0, 0});
    CHECK_FALSE(o.new_target);
}

TEST_CASE("local lockon: a new target never reuses the previous lock-on's place, her camera first") {
    constexpr std::uint32_t kA = 7, kB = 9;
    const Place old_his{100, 50}, hers{-900, 300}, new_his{-400, -200};
    // A lock-on, let go, then a new lock-on (the same actor too) whose first fitted frame has her camera.
    for (const std::uint32_t next : {kB, kA}) {
        Hold h;
        h.Step(old_his, true, kA, false, true);
        h.Step(old_his, true, kNoTarget, false, true);
        auto o = h.Step(hers, true, next, true, true);
        CHECK(o.new_target);
        CHECK(o.took == Took::hidden);   // (not his old place: nothing of his for this lock-on yet)
        CHECK_FALSE(o.use);
        o = h.Step(new_his, true, next, false, true);
        CHECK(o.took == Took::taken);
        REQUIRE(o.use);
        CHECK(*o.use == new_his);
        o = h.Step(hers, true, next, true, true);
        CHECK(o.took == Took::kept);
        REQUIRE(o.use);
        CHECK(*o.use == new_his);
    }
    // Switched straight from one actor to another while held, her camera first: not the old place either.
    Hold s;
    s.Step(old_his, true, kA, false, true);
    auto o = s.Step(hers, true, kB, true, true);
    CHECK(o.new_target);
    CHECK(o.took == Took::hidden);
    CHECK_FALSE(o.use);
    // The board: the first frame of the new target with her camera is not drawn at the old place.
    const CoopLocalSplit::CanvasMtx m = Ortho();
    Board b(Sw());
    CHECK(b.FitFor(MakeIn(kLeftR, &m, Pane{old_his, true, kA}), {}));
    CHECK(b.FitFor(MakeIn(kLeftR, &m, Pane{old_his, true, kNoTarget}), {}));
    const auto f = b.FitFor(MakeIn(kLeftR, &m, Pane{hers, true, kB}, true), {});
    REQUIRE(f);
    CHECK(Same(*f, kHiddenFit));
}

TEST_CASE("local lockon: board, the lock-on screen only, off as before, stretch, unreadable, hidden") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    std::vector<std::string> lines;
    const auto say = [&](const std::string& s) { lines.push_back(s); };
    Board off(Sw(Mode::off));
    CHECK_FALSE(off.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, true}), say));
    CHECK(lines.empty());
    Board b(Sw());
    In other = MakeIn(kLeftR, &m, Pane{{0, 0}, true});
    other.vtable = 0x84c0b710;   // (PlayerStatus_00: not this screen)
    CHECK_FALSE(b.FitFor(other, say));
    CHECK(lines.empty());
    Board st(Sw(Mode::stretch));
    const auto s = st.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, true}), say);
    REQUIRE(s);
    CHECK(Same(*s, CoopLocalSplit::HudFit(kLeftR, 1920, 1080)));
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("UIAttentionLockOnScreen") != std::string::npos);
    lines.clear();
    // Pane not readable, or the canvas's product unknown: the stretch fit (the place still right).
    const auto u = b.FitFor(MakeIn(kLeftR, &m, std::nullopt), say);
    REQUIRE(u);
    CHECK(Same(*u, CoopLocalSplit::HudFit(kLeftR, 1920, 1080)));
    const auto u2 = b.FitFor(MakeIn(kLeftR, nullptr, Pane{{0, 0}, true}), say);
    REQUIRE(u2);
    CHECK(Same(*u2, CoopLocalSplit::HudFit(kLeftR, 1920, 1080)));
    // Hidden by the game: not drawn.
    const auto hid = b.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, false, 7}), say);
    REQUIRE(hid);
    CHECK(Same(*hid, kHiddenFit));
    // Shown: at its place.
    const auto at = b.FitFor(MakeIn(kLeftR, &m, Pane{{0, -540}, true, 7}), say);
    REQUIRE(at);
    const Px p = Land(m, *at, 0, -540, 1920, 1080);
    CHECK(p.x == doctest::Approx(480));
    CHECK(p.y == doctest::Approx(810));
}

TEST_CASE("local lockon: alternate frames, his and her camera in turn, the marker stays still") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    std::vector<std::string> lines;
    const auto say = [&](const std::string& s) { lines.push_back(s); };
    Board b(Sw());
    const Place his{400, -300}, hers{-1500, 900};
    std::optional<Px> first;
    for (int f = 0; f < 40; f++) {
        const bool her = f % 2 == 1;
        const auto fit = b.FitFor(MakeIn(kLeftR, &m, Pane{her ? hers : his, true, 0x40}, her), say);
        REQUIRE(fit);
        // The game's pane holds this frame's place; the canvas draws it through the fit.
        const Place now = her ? hers : his;
        const Px got = Land(m, *fit, now.x, now.y, 1920, 1080);
        if (!first) first = got;
        CHECK(got.x == doctest::Approx(first->x));
        CHECK(got.y == doctest::Approx(first->y));
    }
    // HOLD=0 (as before this stream's hold): her frames put it elsewhere.
    Board nh(Sw(Mode::point, Edge::free, false));
    const auto a = nh.FitFor(MakeIn(kLeftR, &m, Pane{his, true, 0x40}, false), say);
    const auto c = nh.FitFor(MakeIn(kLeftR, &m, Pane{hers, true, 0x40}, true), say);
    REQUIRE(a);
    REQUIRE(c);
    CHECK(std::fabs(Land(m, *a, his.x, his.y, 1920, 1080).x - Land(m, *c, hers.x, hers.y, 1920, 1080).x) > 100);
}

TEST_CASE("local lockon: the log, lock-ons by the target id, a line per change, per frame, at the end and after") {
    const CoopLocalSplit::CanvasMtx m = Ortho();
    std::vector<std::string> lines;
    const auto say = [&](const std::string& s) { lines.push_back(s); };
    Board b(Sw());
    const Place his{100, 100}, hers{-1500, 0};
    // The screen's first frames: the pane shown, no target (as the game leaves it): no lock-on lines.
    for (int f = 0; f < 50; f++) b.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, true}), say);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("lock-on: player 1's lock-on screen") == 0);
    CHECK(lines[0].find("; first frame: target none, the pane at 0.0, 0.0 (shown)") != std::string::npos);
    lines.clear();
    std::uint32_t id = 0x40;
    // A lock-on of `frames` frames on `id`, then letting go: the target goes to -1, the pane stays shown where the
    // last update left it.
    const auto run = [&](int frames, bool alternate) {
        Place last{};
        for (int f = 0; f < frames; f++) {
            const bool her = alternate && f % 2 == 1;
            last = her ? hers : his;
            b.FitFor(MakeIn(kLeftR, &m, Pane{last, true, id}, her), say);
        }
        b.FitFor(MakeIn(kLeftR, &m, Pane{last, true, kNoTarget}), say);
    };
    run(30, true);
    // change line, 16 frame lines, change line, end line
    REQUIRE(lines.size() == 1 + kDetailFrames + 2);
    CHECK(lines[0].find("lock-on: the screen's target none -> 0x00000040 at fitted frame 51, 51 frames since the last change; "
                        "the pane at 100.0, 100.0 (shown)") == 0);
    CHECK(lines[1].find("lock-on: 1 frame 1: target 0x00000040, the pane at 100.0, 100.0 (shown, moved), layer 0 has his "
                        "camera: taken, drawn at") == 0);
    CHECK(lines[2].find("(shown, moved), layer 0 has HER camera: his last place kept") != std::string::npos);
    CHECK(lines[kDetailFrames + 1].find("lock-on: the screen's target 0x00000040 -> none at fitted frame 81, 30 frames since") == 0);
    CHECK(lines.back().find("lock-on: player 1's lock-on 1 ended after 30 frames: 15 places taken, 15 kept from his camera, "
                            "0 not drawn for her camera, 0 hidden by the game, 0 outside his view; moved on 30, her camera "
                            "on 15, 0 new targets inside it; widest jump between two frames 0 px") == 0);
    lines.clear();
    // After letting go: the pane is not moved (the game leaves it) -> one after line, kAfterFrames frames on.
    for (int f = 0; f < kAfterFrames + 10; f++) b.FitFor(MakeIn(kLeftR, &m, Pane{hers, true, kNoTarget}), say);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "lock-on: 1 after letting go: the pane moved on 0 of 30 frames and was shown on 30 (the game leaves "
                      "it, as read)");
    lines.clear();
    // Lock-on 2: his camera only; let go, and something moves the pane after: said; a new lock-on cuts the after count.
    id = 0x41;
    run(5, false);
    REQUIRE(lines.size() == 1 + 5 + 2);
    CHECK(lines.back().find("lock-on 2 ended after 5 frames: 5 places taken, 0 kept") != std::string::npos);
    lines.clear();
    b.FitFor(MakeIn(kLeftR, &m, Pane{{300, 0}, true, kNoTarget}), say);
    b.FitFor(MakeIn(kLeftR, &m, Pane{{300, 0}, false, kNoTarget}), say);
    id = 0x42;
    run(3, false);
    REQUIRE(lines.size() >= 2);
    CHECK(lines[0].find("lock-on: the screen's target none -> 0x00000042") == 0);
    CHECK(lines[1] == "lock-on: 2 after letting go: the pane moved on 1 of 3 frames and was shown on 2 (a new lock-on began)");
    lines.clear();
    // Another actor while held: one change line, no new lock-on, counted in its end line.
    b.FitFor(MakeIn(kLeftR, &m, Pane{his, true, 0x50}), say);
    b.FitFor(MakeIn(kLeftR, &m, Pane{{200, 100}, true, 0x51}), say);
    b.FitFor(MakeIn(kLeftR, &m, Pane{{200, 100}, true, kNoTarget}), say);
    // (change none -> 0x50, lock-on 3's after line cut, change 0x50 -> 0x51, change 0x51 -> none, end)
    REQUIRE(lines.size() == 5);
    CHECK(lines[1].find("lock-on: 3 after letting go:") == 0);
    CHECK(lines[2].find("the screen's target 0x00000050 -> 0x00000051") != std::string::npos);
    CHECK(lines.back().find("lock-on 4 ended after 2 frames") != std::string::npos);
    CHECK(lines.back().find("1 new targets inside it") != std::string::npos);
    CHECK(b.FitFor(MakeIn(kLeftR, &m, Pane{his, true, kNoTarget}), say));
    // Many lock-ons: end lines up to kSaidLockOns, change lines up to kSaidTargets.
    lines.clear();
    for (int i = 0; i < 40; i++) {
        id = 0x100 + i;
        run(3, false);
    }
    std::size_t ends = 0, changes = 0;
    for (const auto& l : lines) {
        if (l.find(" ended after ") != std::string::npos) ends++;
        if (l.find("the screen's target") != std::string::npos) changes++;
    }
    CHECK(ends == static_cast<std::size_t>(kSaidLockOns - 4));
    CHECK(changes == static_cast<std::size_t>(kSaidTargets - 9));
    // Off his view: counted. Hidden by the game (behind his camera): counted.
    Board e(Sw());
    lines.clear();
    e.FitFor(MakeIn(kLeftR, &m, Pane{{1.5f * kGridHalfW, 0}, true, 3}), say);
    e.FitFor(MakeIn(kLeftR, &m, Pane{{1.5f * kGridHalfW, 0}, false, 3}), say);
    e.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, false, kNoTarget}), say);
    REQUIRE(lines.size() == 1 + 2 + 2);   // (first line, 2 frame lines, change line, end line; first frame has no change line)
    CHECK(lines[1].find("(outside his view: not drawn)") != std::string::npos);
    CHECK(lines[2].find("not drawn (the game hid it)") != std::string::npos);
    CHECK(lines.back().find("1 hidden by the game, 1 outside his view") != std::string::npos);
    // A frame whose pane could not be read: skipped, no line.
    lines.clear();
    e.FitFor(MakeIn(kLeftR, &m, std::nullopt), say);
    CHECK(lines.empty());
    // LOG=0: nothing.
    Switches q = Sw();
    q.log = false;
    Board quiet(q);
    quiet.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, true}), say);
    quiet.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, true, 5}), say);
    quiet.FitFor(MakeIn(kLeftR, &m, Pane{{0, 0}, true}), say);
    CHECK(lines.empty());
}

TEST_CASE("local lockon: guest reads, the pane from the canvas and layer 0's camera eye") {
    const std::uint64_t base = 0x100000;
    std::vector<std::uint8_t> mem(0x10000);
    const auto at = [&](std::uint64_t a) { return mem.data() + (a - base); };
    const ReadFn read = [&](std::uint64_t a, void* o, std::size_t n) {
        if (a < base || a + n > base + mem.size()) return false;
        std::memcpy(o, at(a), n);
        return true;
    };
    const auto put = [&](std::uint64_t a, const void* v, std::size_t n) { std::memcpy(at(a), v, n); };
    // The pane.
    const std::uint64_t screen = base + 0x1000, canvas = screen + CoopLocalSplit::kCanvasScreen, pane = base + 0x3000;
    put(screen + kScreenPane, &pane, 8);
    const float xy[2] = {123.5f, -456.25f};
    put(pane + kPaneTranslate, xy, sizeof xy);
    std::uint32_t flags = 0x101;
    put(pane + kPaneFlags, &flags, 4);
    const std::uint32_t none = kNoTarget;
    put(screen + kScreenTarget, &none, 4);
    auto p = ReadPane(read, canvas);
    REQUIRE(p);
    CHECK(p->at.x == doctest::Approx(123.5));
    CHECK(p->at.y == doctest::Approx(-456.25));
    CHECK(p->shown);
    CHECK(p->target == kNoTarget);
    // The screen's target id (its actor handle at + 0x2f0: + 0x300), as the constructor leaves it (-1, then 1 at + 0x304).
    const std::uint64_t ctor = 0x1ffffffffull;
    put(screen + kScreenTarget, &ctor, 8);
    p = ReadPane(read, canvas);
    REQUIRE(p);
    CHECK(p->target == kNoTarget);
    const std::uint32_t id = 0x00012345;
    put(screen + kScreenTarget, &id, 4);
    p = ReadPane(read, canvas);
    REQUIRE(p);
    CHECK(p->target == id);
    // The target id not readable: no pane (the board then uses the stretch fit).
    const ReadFn no_target = [&](std::uint64_t a, void* o, std::size_t n) {
        if (a == screen + kScreenTarget) return false;
        return read(a, o, n);
    };
    CHECK_FALSE(ReadPane(no_target, canvas));
    flags = 0x100;
    put(pane + kPaneFlags, &flags, 4);
    p = ReadPane(read, canvas);
    REQUIRE(p);
    CHECK_FALSE(p->shown);
    CHECK_FALSE(ReadPane(read, 0x10));
    CHECK_FALSE(ReadPane(nullptr, canvas));
    const std::uint64_t zero = 0;
    put(screen + kScreenPane, &zero, 8);
    CHECK_FALSE(ReadPane(read, canvas));
    // Layer 0's camera: main_base such that main + kRenderer is in the memory.
    const std::uint64_t main_base = base + 0x4000 - kRenderer;
    const std::uint64_t renderer = base + 0x5000, array = base + 0x5100, layer = base + 0x6000, camera = base + 0x7000;
    put(main_base + kRenderer, &renderer, 8);
    put(renderer + 0x28, &array, 8);
    put(array, &layer, 8);
    put(layer + kLayerCamera, &camera, 8);
    // A camera at eye (1, 2, 3) looking down -z: R = identity, t = -eye.
    const float rows[12] = {1, 0, 0, -1, 0, 1, 0, -2, 0, 0, 1, -3};
    put(camera + kCameraMatrix, rows, sizeof rows);
    auto e = LayerEye(read, main_base);
    REQUIRE(e);
    CHECK((*e)[0] == doctest::Approx(1));
    CHECK((*e)[1] == doctest::Approx(2));
    CHECK((*e)[2] == doctest::Approx(3));
    // The other camera (flags bit 1 with 0x21) through layer + 0x1f0, its camera 8 on.
    const std::uint64_t other = base + 0x8000;
    const std::uint16_t lf = 0x23;
    put(layer + kLayerFlags, &lf, 2);
    put(layer + kLayerOther, &other, 8);
    const float rows2[12] = {1, 0, 0, -7, 0, 1, 0, 0, 0, 0, 1, 0};
    put(other + 8 + kCameraMatrix, rows2, sizeof rows2);
    e = LayerEye(read, main_base);
    REQUIRE(e);
    CHECK((*e)[0] == doctest::Approx(7));
    // No camera of its own: the default one at main + kDefaultCamera.
    const std::uint16_t nf = 0;
    put(layer + kLayerFlags, &nf, 2);
    put(layer + kLayerCamera, &zero, 8);
    CHECK(LayerCameraMatrix(read, main_base) == main_base + kDefaultCamera + kCameraMatrix);
    const float rows3[12] = {1, 0, 0, 0, 0, 1, 0, -5, 0, 0, 1, 0};
    put(main_base + kDefaultCamera + kCameraMatrix, rows3, sizeof rows3);
    e = LayerEye(read, main_base);
    REQUIRE(e);
    CHECK((*e)[1] == doctest::Approx(5));
    CHECK_FALSE(LayerEye(read, 0));
    CHECK_FALSE(LayerEye(read, base + 0x9000));   // (no renderer there)
}

TEST_CASE("local lockon: the HUD canvases say which canvas is being fitted, only inside fit_of") {
    const std::uint64_t base = 0x10000;
    std::vector<std::uint8_t> mem(0x4000);
    const auto at = [&](std::uint64_t a) { return mem.data() + (a - base); };
    const std::uint64_t c1 = base + 0x400;
    const CoopLocalSplit::CanvasMtx m = Ortho();
    const std::uint64_t vt = kScreenVtable;
    std::memcpy(at(c1 - CoopLocalSplit::kCanvasScreen), &vt, 8);
    std::memcpy(at(c1 + CoopLocalSplit::kCanvasMtx), m.data(), sizeof m);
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
    CHECK(canvases.Note(c1, vt, 1));
    std::uint64_t seen = 0;
    bool orig_ok = false;
    const auto fit_of = [&](std::uint64_t) {
        seen = canvases.Fitting();
        orig_ok = canvases.FittingOrig() != nullptr && CoopLocalSplit::SameBits(*canvases.FittingOrig(), m);
        return Keep(kLeftR);
    };
    CHECK(canvases.Step(true, fit_of, 10, read, write) == 1);
    CHECK(seen == c1);
    CHECK(orig_ok);
    CHECK(canvases.Fitting() == 0);
    CHECK(canvases.FittingOrig() == nullptr);
}
