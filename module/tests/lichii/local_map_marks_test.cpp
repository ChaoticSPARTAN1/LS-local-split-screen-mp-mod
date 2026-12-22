// Tests for both players on both split-screen minimaps (lichii/hook/coop_local_map_marks.h, stream rc2ui-hud2): each
// player's arrow at their place, the way they face, and a cone the way their own camera looks; Saria's marker green.
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hud2_gate.h"
#include "coop_local_map_marks.h"
#include "coop_local_p1map_seen.h"

namespace {

using CoopLocalHud::Box;
using CoopLocalMapMarks::Mark;
constexpr float kPi = 3.14159265f;

// An area 100 m tall (its Mini picture Height * SpanPerHeight() m across and down: rc2hud-7), centred at x 0, z 0.
coop::overlay::map::Capture Area(const char* location = "KokiriForest") {
    coop::overlay::map::Capture c;
    c.location = location;
    c.scenes = {std::string(location) + "_Child"};
    c.height = 100.0f;
    c.floors = {{}};
    return c;
}
CoopLocalMinimap::Place At(float x, float z, std::optional<std::array<float, 4>> rot = std::nullopt) {
    CoopLocalMinimap::Place p;
    p.pos = {x, 0.0f, z};
    p.rot = rot;
    p.scene = "KokiriForest_Child";
    return p;
}
// A turn about +Y by `a` radians (x, y, z, w): +Z turned to (sin a, 0, cos a).
std::array<float, 4> TurnY(float a) { return {0.0f, std::sin(a * 0.5f), 0.0f, std::cos(a * 0.5f)}; }

// The yaw hos_coop_view gives for an eye at `eye` looking at `target` (x, z).
double YawFor(double ex, double ez, double tx, double tz) { return std::atan2(ex - tx, ez - tz); }

TEST_CASE("map marks: switches") {
    CHECK(CoopLocalMapMarks::On(nullptr));
    CHECK_FALSE(CoopLocalMapMarks::On("0"));
    // (review B1) her marker over his game minimap: opt-in until a visibility signal exists
    CHECK_FALSE(CoopLocalMapMarks::P1On(nullptr));
    CHECK_FALSE(CoopLocalMapMarks::P1On(""));
    CHECK_FALSE(CoopLocalMapMarks::P1On("0"));
    CHECK_FALSE(CoopLocalMapMarks::P1On("yes"));
    CHECK(CoopLocalMapMarks::P1On("1"));
    // (review S4) the cameras' yaws only for a cone that may be drawn
    CHECK(CoopLocalMapMarks::CamsWanted(true, false, true));
    CHECK(CoopLocalMapMarks::CamsWanted(false, true, true));
    CHECK_FALSE(CoopLocalMapMarks::CamsWanted(false, false, true));
    CHECK_FALSE(CoopLocalMapMarks::CamsWanted(true, true, false));
    CHECK(CoopLocalMapMarks::ConesOn(nullptr));
    CHECK_FALSE(CoopLocalMapMarks::ConesOn("0"));
}

TEST_CASE("map marks: a camera's view on the picture is from its eye to its target") {
    // Eye south of the target (+Z is down on the picture): looking north, up the picture (-pi/2).
    CHECK(CoopLocalMapMarks::ViewAngle(YawFor(0, 10, 0, 0)) == doctest::Approx(-kPi / 2));
    // Eye west of the target: looking east, right (0).
    CHECK(CoopLocalMapMarks::ViewAngle(YawFor(-10, 0, 0, 0)) == doctest::Approx(0.0f));
    // Eye north: looking south, down (pi/2). Eye east: looking west, left (pi).
    CHECK(CoopLocalMapMarks::ViewAngle(YawFor(0, -10, 0, 0)) == doctest::Approx(kPi / 2));
    CHECK(std::fabs(CoopLocalMapMarks::ViewAngle(YawFor(10, 0, 0, 0))) == doctest::Approx(kPi));
}

TEST_CASE("map marks: the view and the facing agree for a Link walking away from his camera") {
    // Link faces +Z (south, down the picture); his camera sits behind him, north of him, looking south too.
    const auto facing = coop::overlay::map::map_angle(TurnY(0.0f));
    REQUIRE(facing);
    CHECK(*facing == doctest::Approx(kPi / 2));
    CHECK(CoopLocalMapMarks::ViewAngle(YawFor(0, -5, 0, 0)) == doctest::Approx(*facing));
}

TEST_CASE("map marks: each player at their place, Link red, Saria green") {
    const Box pic{1600, 800, 200, 200};
    const auto cap = Area();
    const auto link = CoopLocalMapMarks::MarkOn(pic, cap, At(0, 0, TurnY(0)), YawFor(0, -5, 0, 0), 0);
    const float q = 100.0f * CoopLocalMapIcons::SpanPerHeight() / 4.0f;   // (rc2hud-7: a quarter of the span)
    const auto saria = CoopLocalMapMarks::MarkOn(pic, cap, At(q, -q), std::nullopt, 1);
    REQUIRE(link);
    REQUIRE(saria);
    CHECK(link->arrow.x == doctest::Approx(1700.0f));   // (the middle of the area: the middle of the picture)
    CHECK(link->arrow.y == doctest::Approx(900.0f));
    CHECK(link->fill == CoopLocalMapMarks::kLinkFill);
    CHECK(link->cone == CoopLocalMapMarks::kLinkCone);
    REQUIRE(link->view);
    CHECK(*link->view == doctest::Approx(kPi / 2));
    // A quarter of the span right and up: 50 px right, 50 px up.
    CHECK(saria->arrow.x == doctest::Approx(1750.0f).epsilon(0.001));
    CHECK(saria->arrow.y == doctest::Approx(850.0f).epsilon(0.001));
    CHECK(saria->fill == CoopLocalMapMarks::kSariaFill);
    CHECK(saria->fill != link->fill);
    CHECK(saria->cone != link->cone);
    CHECK_FALSE(saria->view);   // (no camera yaw: no cone)
    CHECK_FALSE(saria->arrow.angle);   // (no rotation: pointing up, a dot's place)
    CHECK(saria->player == 1);
    // Off the picture: held at its edge.
    const auto far = CoopLocalMapMarks::MarkOn(pic, cap, At(500, 0), std::nullopt, 1);
    REQUIRE(far);
    CHECK(far->arrow.clamped);
    CHECK(far->arrow.x <= pic.x + pic.w);
    CHECK_FALSE(CoopLocalMapMarks::MarkOn(Box{}, cap, At(0, 0), std::nullopt, 0));
}

TEST_CASE("map marks: the cone fans out the way the camera looks") {
    Mark m;
    m.arrow.x = 100, m.arrow.y = 100, m.arrow.r = 10;
    m.view = 0.0f;   // (looking right)
    const auto tris = CoopLocalMapMarks::Cone(m);
    REQUIRE(tris.size() == static_cast<std::size_t>(CoopLocalMapMarks::kConeSegments));
    const float len = 10 * CoopLocalMapMarks::kConeLength;
    for (const auto& t : tris) {
        CHECK(t[0] == doctest::Approx(100.0f));   // (from the arrow's middle)
        CHECK(t[1] == doctest::Approx(100.0f));
        CHECK(t[2] > 100.0f);                     // (to the right)
        CHECK(t[4] > 100.0f);
        CHECK(std::hypot(t[2] - 100.0f, t[3] - 100.0f) == doctest::Approx(len));
    }
    // Symmetric about the view: the first edge as far up as the last is down.
    CHECK(tris.front()[3] - 100.0f == doctest::Approx(-(tris.back()[5] - 100.0f)));
    CHECK(tris.front()[3] == doctest::Approx(100.0f - std::sin(CoopLocalMapMarks::kConeHalf) * len));
    m.view.reset();
    CHECK(CoopLocalMapMarks::Cone(m).empty());
}

TEST_CASE("map marks: the order a half draws in") {
    Mark link, saria;
    link.arrow = {10, 10, 5, 0.0f, false}, link.view = 0.0f, link.player = 0, link.fill = CoopLocalMapMarks::kLinkFill,
    link.cone = CoopLocalMapMarks::kLinkCone;
    saria.arrow = {40, 40, 5, 1.0f, false}, saria.view = 1.0f, saria.player = 1, saria.fill = CoopLocalMapMarks::kSariaFill,
    saria.cone = CoopLocalMapMarks::kSariaCone;
    const int n = CoopLocalMapMarks::kConeSegments;
    // Player 2's half: cones first (Link's, then hers), then Link's arrow, then hers on top.
    const auto p2 = CoopLocalMapMarks::Shapes(1, {saria, link}, true);
    REQUIRE(p2.size() == static_cast<std::size_t>(2 * n + 4));
    CHECK(p2[0].rgba == CoopLocalMapMarks::kLinkCone);
    CHECK(p2[static_cast<std::size_t>(n)].rgba == CoopLocalMapMarks::kSariaCone);
    CHECK(p2[static_cast<std::size_t>(2 * n)].rgba == CoopLocalMapMarks::kRim);
    CHECK(p2[static_cast<std::size_t>(2 * n + 1)].rgba == CoopLocalMapMarks::kLinkFill);
    CHECK(p2[static_cast<std::size_t>(2 * n + 2)].rgba == CoopLocalMapMarks::kRim);
    CHECK(p2.back().rgba == CoopLocalMapMarks::kSariaFill);
    // Player 1's half (the game draws his own): hers alone.
    const auto p1 = CoopLocalMapMarks::Shapes(0, {saria}, true);
    REQUIRE(p1.size() == static_cast<std::size_t>(n + 2));
    CHECK(p1.back().rgba == CoopLocalMapMarks::kSariaFill);
    // Cones off: arrows only.
    CHECK(CoopLocalMapMarks::Shapes(1, {saria, link}, false).size() == 4u);
    CHECK(CoopLocalMapMarks::Shapes(1, {}, true).empty());
}

TEST_CASE("map marks: the same map") {
    const auto a = Area("KokiriForest"), b = Area("LostWoods");
    auto a2 = Area("KokiriForest");
    CHECK(CoopLocalMapMarks::SameMap(&a, &a));
    CHECK(CoopLocalMapMarks::SameMap(&a, &a2));
    CHECK_FALSE(CoopLocalMapMarks::SameMap(&a, &b));
    CHECK_FALSE(CoopLocalMapMarks::SameMap(&a, nullptr));
    CHECK_FALSE(CoopLocalMapMarks::SameMap(nullptr, nullptr));
}

TEST_CASE("map marks: the cameras go stale, a bad yaw or player is not kept") {
    CoopLocalMapMarks::Cams cams;
    const auto t0 = CoopLocalMapMarks::Cams::Clock::now();
    CHECK_FALSE(cams.Get(0, t0));
    cams.Set(0, 1.25, t0);
    cams.Set(1, -0.5, t0);
    cams.Set(2, 9.0, t0);
    cams.Set(1, std::nan(""), t0);
    CHECK(cams.Get(0, t0).value_or(0) == doctest::Approx(1.25));
    CHECK(cams.Get(1, t0).value_or(0) == doctest::Approx(-0.5));
    CHECK_FALSE(cams.Get(2, t0));
    CHECK_FALSE(cams.Get(0, t0 + std::chrono::milliseconds(CoopLocalMapMarks::Cams::kStaleMs + 1)));
}

TEST_CASE("map marks: a PNG's size from its header") {
    const unsigned char png[24] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                                   0, 0, 0x01, 0x63, 0, 0, 0x01, 0x63};
    const auto s = CoopLocalMapMarks::PngSize(png, sizeof png);
    REQUIRE(s);
    CHECK(s->first == 355);
    CHECK(s->second == 355);
    CHECK_FALSE(CoopLocalMapMarks::PngSize(png, 23));
    unsigned char bad[24];
    std::copy(png, png + 24, bad);
    bad[1] = 'X';
    CHECK_FALSE(CoopLocalMapMarks::PngSize(bad, 24));
    std::copy(png, png + 24, bad);
    bad[18] = 0, bad[19] = 0;   // (no width)
    CHECK_FALSE(CoopLocalMapMarks::PngSize(bad, 24));
    CHECK_FALSE(CoopLocalMapMarks::PngSize(nullptr, 24));
}

// ---- (review B1, B2) Her marker over player 1's game minimap: only while it is known to be up ---------------------

TEST_CASE("p1 minimap gate: off unless asked for, then every condition in turn") {
    using CoopLocalP1MapSeen::In;
    using CoopLocalP1MapSeen::Why;
    using CoopLocalP1MapSeen::WhyOf;
    In up;
    up.on = true, up.carousel_free = true, up.menu_open = false, up.screen = true, up.event = false;
    CHECK(WhyOf(up) == Why::up);
    In x = up;
    x.on = false;   // (the default: LICHII_COOP_LOCAL_P1MAP_MARKS unset)
    CHECK(WhyOf(x) == Why::off);
    x = up, x.carousel_free = false;   // (his carousel up: B2)
    CHECK(WhyOf(x) == Why::carousel);
    x = up, x.menu_open = true;
    CHECK(WhyOf(x) == Why::menu);
    x = up, x.screen = false;          // (MapMenu_00 not drawn lately)
    CHECK(WhyOf(x) == Why::no_screen);
    x = up, x.event = true;            // (his event or talk: the game's HUD is away)
    CHECK(WhyOf(x) == Why::event);
    x = up, x.event = std::nullopt;    // (not read: not known, not drawn)
    CHECK(WhyOf(x) == Why::event_unknown);
    // The default draws nothing whatever else holds (saa6: no game minimap in his half, a map picture there).
    In def;
    CHECK(WhyOf(def) == Why::off);
    def.screen = true, def.event = false;
    CHECK(WhyOf(def) == Why::off);
    for (int w = 0; w <= static_cast<int>(Why::event_unknown); w++)
        CHECK(std::string(CoopLocalP1MapSeen::NameOf(static_cast<Why>(w))) != "?");
}

TEST_CASE("p1 minimap gate: the screen note and his event go stale") {
    CoopLocalP1MapSeen::Seen s;
    const std::int64_t t = 100000;
    CHECK_FALSE(s.ScreenUp(t));
    CHECK_FALSE(s.EventNow(t));
    s.Screen(t);
    CHECK(s.ScreenUp(t));
    CHECK(s.ScreenUp(t + CoopLocalP1MapSeen::kScreenMs));
    CHECK_FALSE(s.ScreenUp(t + CoopLocalP1MapSeen::kScreenMs + 1));   // (the game stopped drawing MapMenu_00)
    CHECK_FALSE(s.ScreenUp(t - 1));                                    // (a clock behind the note)
    s.Event(false, t);
    REQUIRE(s.EventNow(t + 500));
    CHECK_FALSE(*s.EventNow(t + 500));
    s.Event(std::nullopt, t + 600);                                    // (a failed read keeps the last one)
    REQUIRE(s.EventNow(t + 700));
    CHECK_FALSE(*s.EventNow(t + 700));
    CHECK_FALSE(s.EventNow(t + CoopLocalP1MapSeen::kEventStaleMs + 1));   // (too old: not known)
    s.Event(true, t + 2000);
    REQUIRE(s.EventNow(t + 2000));
    CHECK(*s.EventNow(t + 2000));
}

TEST_CASE("p1 minimap gate: his carousel through rc2ui-hud's board (review B2)") {
    CoopLocalGuides::CarouselBoard b;
    CoopLocalP1MapSeen::Seen s;
    const std::int64_t t = 7000;
    s.Screen(t), s.Event(false, t);
    const auto why = [&](std::int64_t now) {
        CoopLocalP1MapSeen::In in;
        in.on = true;
        in.carousel_free = CoopLocalHud2Gate::Free(0, true, b, now);
        in.screen = s.ScreenUp(now);
        in.event = s.EventNow(now);
        return CoopLocalP1MapSeen::WhyOf(in);
    };
    CHECK(why(t + 10) == CoopLocalP1MapSeen::Why::up);
    b.Set(0, false, t + 10);   // (his carousel)
    CHECK(why(t + 20) == CoopLocalP1MapSeen::Why::carousel);
    b.Set(1, false, t + 30);   // (hers, fitted into her half: his minimap is not under it)
    CHECK(why(t + 40) == CoopLocalP1MapSeen::Why::up);
    b.Set(1, true, t + 50);    // (hers over the whole picture)
    CHECK(why(t + 60) == CoopLocalP1MapSeen::Why::carousel);
    // Her own minimap's marks: rc2ui-hud's DrawMinimap (which draws them) is not run while her carousel covers her half.
    b.Set(1, false, t + 70);
    CHECK(b.Covers(1, t + 80));
    CHECK_FALSE(CoopLocalHud2Gate::Free(1, true, b, t + 80));
}

}  // namespace
