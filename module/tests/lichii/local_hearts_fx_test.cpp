// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the game's effects on player 2's hearts (lichii/hook/coop_local_hearts_fx.h): the second row's step,
// the double-defence rim, the low-life ring and a new heart's "Born", as the game's layouts give them.
// Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_hearts_fx.h"
#include "coop_local_hud.h"

namespace {

using namespace CoopLocalHeartsFx;

TEST_CASE("hearts fx: switches, all on by default, each off on its own") {
    CHECK(AllOn(nullptr));
    CHECK_FALSE(AllOn("0"));
    CHECK_FALSE(AllOn("off"));
    CHECK(PartOn(nullptr, nullptr));
    CHECK_FALSE(PartOn("0", nullptr));
    CHECK_FALSE(PartOn(nullptr, "0"));   // (the whole file off turns every part off)
    // The ring: on every heart by default (the game's look), unless another stream draws it (rc2-auto-11).
    CHECK(PinchFrom(nullptr, nullptr, false) == Pinch::all);
    CHECK(PinchFrom(nullptr, nullptr, true) == Pinch::off);
    CHECK(PinchFrom("all", nullptr, true) == Pinch::all);
    CHECK(PinchFrom("1", nullptr, true) == Pinch::all);
    CHECK(PinchFrom("on", nullptr, true) == Pinch::all);
    CHECK(PinchFrom("filled", nullptr, false) == Pinch::filled);
    CHECK(PinchFrom("junk", nullptr, false) == Pinch::all);
    CHECK(PinchFrom("0", nullptr, false) == Pinch::off);
    CHECK(PinchFrom("off", nullptr, false) == Pinch::off);
    CHECK(PinchFrom("all", "0", false) == Pinch::off);
    CHECK(Parts{}.pinch == Pinch::all);
    Parts none;
    none.row = none.rim = none.born = false, none.pinch = Pinch::off;
    CHECK_FALSE(none.Any());
    CHECK_FALSE(none.Drawn());
    none.row = true;
    CHECK(none.Any());
    CHECK_FALSE(none.Drawn());   // (the row step alone: nothing for the draw thread)
    CHECK(Parts{}.Any());
    CHECK(Parts{}.Drawn());
}

TEST_CASE("hearts fx: the ring is left to rc2-auto-11 exactly when its header is in the tree") {
#if __has_include("coop_local_heart_look.h")
    CHECK(kRingElsewhere);
#else
    CHECK_FALSE(kRingElsewhere);
#endif
    CHECK(PinchFrom(nullptr, nullptr) == (kRingElsewhere ? Pinch::off : Pinch::all));
}

TEST_CASE("hearts fx: the second row is the game's 20 grid units down, 26 with the switch off") {
    CHECK(RowStep(true) == doctest::Approx(20.0f));
    CHECK(RowStep(false) == doctest::Approx(26.0f));
    CHECK(RowStep(false) == doctest::Approx(CoopLocalHud::kHeartStep));
    // Place: eleven hearts, the eleventh under the first, one row step down; the magic bar under the second row.
    using namespace CoopLocalHud;
    const Box hud{0, 0, 1280, 720};
    Stats s;
    s.life = s.max_life = 44;
    s.mp = s.mp_max = 48;
    const Layout two = Place(hud, s, false);
    CHECK(two.pieces[10].at.y - two.pieces[0].at.y == doctest::Approx(RowStep()));
    CHECK(two.pieces[10].at.x == doctest::Approx(two.pieces[0].at.x));
    s.life = s.max_life = 40;
    const Layout one = Place(hud, s, false);
    const auto mp_y = [](const Layout& l) {
        for (const Piece& p : l.pieces)
            if (p.art == Art::MpBase) return p.at.y;
        return -1.0f;
    };
    CHECK(mp_y(two) - mp_y(one) == doctest::Approx(RowStep()));
}

TEST_CASE("hearts fx: the curve is Hermite between keys, a step at a doubled key, flat outside") {
    const std::array<Key, 3> k{{{0, 0, 0}, {10, 1, 0}, {10, 5, 0}}};
    CHECK(Eval(k, -3) == doctest::Approx(0));
    CHECK(Eval(k, 5) == doctest::Approx(0.5f));   // (zero slopes: the smooth step's middle)
    CHECK(Eval(k, 2.5f) < 0.25f);
    CHECK(Eval(k, 10) == doctest::Approx(5));    // (the step)
    CHECK(Eval(k, 99) == doctest::Approx(5));
    const std::array<Key, 2> line{{{0, 0, 0.1f}, {10, 1, 0.1f}}};   // slopes of a straight line
    for (float f = 0; f <= 10; f += 1) CHECK(Eval(line, f) == doctest::Approx(f / 10).epsilon(0.001));
    CHECK(Eval(std::span<const Key>{}, 3) == 0);
}

TEST_CASE("hearts fx: low life is the original game's rule by heart containers") {
    CHECK(Critical(4, 12));        // 1 heart of 3
    CHECK_FALSE(Critical(5, 12));
    CHECK(Critical(4, 20));        // 5 containers: at most 1 heart
    CHECK_FALSE(Critical(5, 20));
    CHECK(Critical(6, 24));        // 6 to 10 containers: 1.5 hearts
    CHECK_FALSE(Critical(7, 40));
    CHECK(Critical(8, 44));        // 11 to 15: 2 hearts
    CHECK_FALSE(Critical(9, 60));
    CHECK(Critical(11, 64));       // 16 and more: 2.75 hearts
    CHECK_FALSE(Critical(12, 80));
    CHECK_FALSE(Critical(0, 12));  // (dead: no pulse)
    CHECK_FALSE(Critical(-1, -1)); // (not read)
}

TEST_CASE("hearts fx: the pulse is the game's Pinch, 0 to 0.85 at frame 10, 0 at 30, every 60 frames") {
    CHECK(PinchAlpha(0) == doctest::Approx(0));
    CHECK(PinchAlpha(167) == doctest::Approx(0.85f).epsilon(0.01));     // frame 10
    CHECK(PinchAlpha(500) == doctest::Approx(0));                       // frame 30
    CHECK(PinchAlpha(800) == doctest::Approx(0));                       // frame 48: dark
    CHECK(PinchAlpha(1167) == doctest::Approx(0.85f).epsilon(0.01));    // the next loop's frame 10
    CHECK(PinchAlpha(-50) == doctest::Approx(0));
    for (int ms = 0; ms < 2000; ms += 7) {
        CHECK(PinchAlpha(ms) >= 0);
        CHECK(PinchAlpha(ms) <= 0.86f);
    }
}

TEST_CASE("hearts fx: Born grows the glow in, pops the heart at 44 and settles by 54") {
    const BornLook start = BornAt(0);
    CHECK(start.alpha == doctest::Approx(0));
    CHECK(start.scale == doctest::Approx(0));
    CHECK(start.heart == doctest::Approx(0));
    CHECK(start.glow_base == doctest::Approx(1));
    const BornLook grown = BornAt(36);
    CHECK(grown.alpha == doctest::Approx(1));
    CHECK(grown.scale == doctest::Approx(0.8f));
    CHECK(grown.heart == doctest::Approx(0));          // (the red heart only from 43)
    CHECK(grown.glow > 0.7f);
    const BornLook pop = BornAt(44);
    CHECK(pop.scale == doctest::Approx(2.0f));
    CHECK(pop.heart > 0.4f);
    CHECK(BornAt(46).heart == doctest::Approx(1));
    CHECK(BornAt(54).scale == doctest::Approx(1.0f));
    CHECK(BornAt(60).kira == doctest::Approx(1).epsilon(0.02));
    CHECK(BornAt(75).glow == doctest::Approx(0));
    CHECK(BornAt(75).glow_base == doctest::Approx(0));
    CHECK(BornAt(100).kira == doctest::Approx(0));
    const BornLook done = BornAt(kBornFrames);
    CHECK(done.scale == 1);
    CHECK(done.alpha == 1);
    CHECK(done.heart == 1);
    CHECK(done.glow + done.glow_base + done.kira == 0);
}

TEST_CASE("hearts fx: a new container on the same Link is born, a first read or another change is not") {
    BornWatch w;
    CHECK_FALSE(w.Step(0x1000, 12).has_value());      // (the first read of her Link)
    CHECK_FALSE(w.Step(0x1000, 12).has_value());
    const auto born = w.Step(0x1000, 16);              // one container: the fourth heart
    REQUIRE(born.has_value());
    CHECK(*born == 3);
    CHECK_FALSE(w.Step(0x1000, -1).has_value());      // (not read: kept)
    CHECK(w.Step(0x1000, 20) == std::optional<int>(4));
    CHECK_FALSE(w.Step(0x1000, 28).has_value());      // (two at once: not one container)
    CHECK_FALSE(w.Step(0x2000, 32).has_value());      // (a new Link: a first read)
    CHECK_FALSE(w.Step(0x2000, 30).has_value());      // (down: nothing)
}

TEST_CASE("hearts fx: Born plays from the first draw after the new heart, once, for 140 frames") {
    BornClock c;
    Shared s;
    CHECK_FALSE(c.Step(s, 1000).has_value());   // (the first look)
    s.born_seq = 1, s.born_index = 3;           // (seen by the calc thread while the picture was whole)
    const auto a = c.Step(s, 5000);
    REQUIRE(a.has_value());
    CHECK(a->first == 3);
    CHECK(a->second == doctest::Approx(0));
    const auto b = c.Step(s, 5500);
    REQUIRE(b.has_value());
    CHECK(b->second == doctest::Approx(30));
    CHECK_FALSE(c.Step(s, 5000 + 2334).has_value());   // (done after 140 frames)
    CHECK_FALSE(c.Step(s, 9000).has_value());
    // A clock whose first look already has a born heart does not play an old one.
    BornClock late;
    CHECK_FALSE(late.Step(s, 100).has_value());
}

TEST_CASE("hearts fx: each heart's look from the frame") {
    Parts parts;
    Shared s;
    // Plain: no rim, no pulse.
    Frame f = FrameFor(parts, s, 12, 12, 167, std::nullopt);
    CHECK_FALSE(f.rim);
    CHECK(f.pinch == 0);
    HeartLook h = LookOf(f, 0, 4);
    CHECK(h.scale == 1);
    CHECK(h.heart_alpha == 1);
    CHECK(h.rim + h.pinch + h.glow + h.glow_base + h.kira == 0);
    // Double defence: the rim on every heart, the empty ones too.
    s.defense_up = true;
    f = FrameFor(parts, s, 4, 12, 167, std::nullopt);
    CHECK(LookOf(f, 0, 4).rim == 1);
    CHECK(LookOf(f, 2, 0).rim == 1);
    parts.rim = false;
    CHECK(LookOf(FrameFor(parts, s, 4, 12, 167, std::nullopt), 0, 4).rim == 0);
    // Low life: the ring on EVERY heart (default, the game's look: saa6 p1one-2 shows it round the empty hearts too),
    // at full strength at the curve's peak; only the filled ones with `filled`; none when off.
    f = FrameFor(parts, s, 4, 12, 167, std::nullopt);
    CHECK(f.pinch == doctest::Approx(1.0f).epsilon(0.01));
    CHECK(LookOf(f, 0, 4).pinch > 0.98f);
    CHECK(LookOf(f, 1, 0).pinch > 0.98f);   // (an empty heart)
    CHECK(LookOf(f, 2, 0).pinch > 0.98f);
    parts.pinch = Pinch::filled;
    CHECK(LookOf(FrameFor(parts, s, 4, 12, 167, std::nullopt), 0, 4).pinch > 0.98f);
    CHECK(LookOf(FrameFor(parts, s, 4, 12, 167, std::nullopt), 1, 0).pinch == 0);
    CHECK(FrameFor(parts, s, 4, 12, 800, std::nullopt).pinch == 0);   // (frame 48: the ring's dark moment)
    parts.pinch = Pinch::off;
    CHECK(FrameFor(parts, s, 4, 12, 167, std::nullopt).pinch == 0);
    CHECK(FrameFor(Parts{}, s, 8, 12, 167, std::nullopt).pinch == 0);   // (not low)
    // Born: only the new heart; hidden but for its glow before 43; the rim comes with the heart.
    parts = Parts{};
    f = FrameFor(parts, s, 16, 16, 0, std::pair<int, float>{3, 20.0f});
    const HeartLook nb = LookOf(f, 3, 4);
    CHECK(nb.heart_alpha == 0);
    CHECK(nb.rim == 0);
    CHECK(nb.glow_base > 0);
    CHECK(nb.scale < 0.8f);
    CHECK(LookOf(f, 2, 4).heart_alpha == 1);
    CHECK(LookOf(f, 2, 4).glow_base == 0);
    f = FrameFor(parts, s, 16, 16, 0, std::pair<int, float>{3, 60.0f});
    CHECK(LookOf(f, 3, 4).heart_alpha == doctest::Approx(1));
    CHECK(LookOf(f, 3, 4).rim == doctest::Approx(1));
    CHECK(LookOf(f, 3, 4).kira > 0.9f);
    parts.born = false;
    CHECK(FrameFor(parts, s, 16, 16, 0, std::pair<int, float>{3, 20.0f}).born_index == -1);
}

TEST_CASE("hearts fx: boxes and tints") {
    const Rect r{100, 50, 40, 40};
    const Rect big = Scaled(r, 2);
    CHECK(big.x == doctest::Approx(80));
    CHECK(big.y == doctest::Approx(30));
    CHECK(big.w == doctest::Approx(80));
    const Rect zero = Scaled(r, 0);
    CHECK(zero.x == doctest::Approx(120));
    CHECK(zero.w == doctest::Approx(0));
    const Rect k = KiraBox({0, 0, 144, 144});
    CHECK(k.w == doctest::Approx(160));
    CHECK(k.x == doctest::Approx(-8 + 12));
    CHECK(k.y == doctest::Approx(-8 - 4));
    CHECK(WithAlpha(0xFFFFFFFFu, 1) == 0xFFFFFFFFu);
    CHECK(WithAlpha(0xFFFFFFFFu, 0) == 0x00FFFFFFu);
    CHECK(WithAlpha(0xFF123456u, 0.5f) == 0x80123456u);
    CHECK(WithAlpha(0xB4000000u, 2) == 0xB4000000u);
}

TEST_CASE("hearts fx: the ring's colour is the game's orange-brown, its overlays fade with the heart piece") {
    // IM_COL32: r | g << 8 | b << 16 | a << 24; 154, 73, 48 as measured on the game's ring (saa6 p1one-2 / p1-2)
    CHECK((kPinchRgb & 0xFFu) == 154u);
    CHECK(((kPinchRgb >> 8) & 0xFFu) == 73u);
    CHECK(((kPinchRgb >> 16) & 0xFFu) == 48u);
    CHECK((kPinchRgb >> 24) == 0xFFu);
    CHECK(OverTint(kPinchRgb, 1, 0xFFFFFFFFu) == kPinchRgb);
    CHECK(OverTint(kPinchRgb, 0.5f, 0xFFFFFFFFu) == ((kPinchRgb & 0x00FFFFFFu) | (0x80u << 24)));
    CHECK(OverTint(kPinchRgb, 1, 0x80FFFFFFu) == ((kPinchRgb & 0x00FFFFFFu) | (0x80u << 24)));   // (a dimmed HUD)
    CHECK(OverTint(0xFFFFFFFFu, 1, 0x00FFFFFFu) == 0x00FFFFFFu);
    // The strength is the game's curve over its peak: 1 at frame 10, 0 at 30 and in the rest.
    CHECK(PinchStrength(167) == doctest::Approx(1.0f).epsilon(0.01));
    CHECK(PinchStrength(500) == doctest::Approx(0));
    CHECK(PinchStrength(900) == doctest::Approx(0));
    for (int ms = 0; ms < 2000; ms += 7) {
        CHECK(PinchStrength(ms) >= 0);
        CHECK(PinchStrength(ms) <= 1);
    }
}

TEST_CASE("hearts fx: whose life the game's flag copy follows (the log for player 1's half)") {
    CHECK(std::string(Follows(12, 12, 8)) == "player 1");
    CHECK(std::string(Follows(8, 12, 8)).rfind("PLAYER 2", 0) == 0);
    CHECK(std::string(Follows(10, 12, 8)) == "neither");
    CHECK(std::string(Follows(12, 12, 12)).rfind("both", 0) == 0);
    CHECK(std::string(Follows(std::nullopt, 12, 8)) == "not read");
    CHECK(std::string(Follows(12, std::nullopt, 8)) == "not read");
}

}  // namespace
