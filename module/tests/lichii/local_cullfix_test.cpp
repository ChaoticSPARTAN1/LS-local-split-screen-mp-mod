// Tests for split screen's frozen-blip hold and the half by the nearer eye (coop_local_cullfix.h, cullfix).
#include <ostream>
#include <array>
#include <cmath>

#include <doctest/doctest.h>

#include "coop_local_cullfix.h"
#include "coop_local_split.h"

namespace {

using namespace CoopLocalCullFix;
using V = CoopLocalSplit::Vec3;

TEST_CASE("cullfix switches, defaults and words") {
    const Switches d = Switches::From(nullptr, nullptr);
    CHECK(d.hold_ms == kHoldMs);
    CHECK(d.exact_half);
    CHECK(Switches::From("0", "0").hold_ms == 0);
    CHECK_FALSE(Switches::From("0", "0").exact_half);
    CHECK(Switches::From("300", "1").hold_ms == 300);
    CHECK(Switches::From("300", "1").exact_half);
    CHECK(Switches::From("junk", "").hold_ms == kHoldMs);
    CHECK(Switches::From("-5", nullptr).hold_ms == kHoldMs);
    CHECK(Switches::From("99999", nullptr).hold_ms == kHoldMs);
}

TEST_CASE("frozen hold, a hitch's one-step blip stays split") {
    FrozenHold h;
    CHECK_FALSE(h.Step(false, 1000, kHoldMs));
    CHECK_FALSE(h.Step(true, 1700, kHoldMs));   // (the step at the end of a 0.7 s hitch)
    CHECK_FALSE(h.HeldBlip());
    CHECK_FALSE(h.Step(false, 1730, kHoldMs));  // (the next view build came 30 ms later)
    CHECK(h.HeldBlip());
    CHECK(h.HeldMs() == 30);
    CHECK_FALSE(h.Step(false, 1760, kHoldMs));
    CHECK_FALSE(h.HeldBlip());
}

TEST_CASE("frozen hold, it needs both the steps and the time") {
    FrozenHold h;
    CHECK_FALSE(h.Step(true, 0, kHoldMs));
    CHECK_FALSE(h.Step(true, 500, kHoldMs));    // (two steps only, though 500 ms apart)
    CHECK(h.Step(true, 510, kHoldMs));          // (the third step, well past the hold time: counts)
    CHECK(h.Step(true, 540, kHoldMs));
}

TEST_CASE("frozen hold, many catch-up steps inside the hold time do not count") {
    FrozenHold h;
    for (int i = 0; i < 10; i++) CHECK_FALSE(h.Step(true, 1000 + i * 5, kHoldMs));
    CHECK_FALSE(h.Step(false, 1060, kHoldMs));
    CHECK(h.HeldBlip());
}

TEST_CASE("frozen hold, the pause screen counts once held") {
    FrozenHold h;
    bool counted = false;
    int at = -1;
    for (int i = 0; i < 20; i++) {
        const bool c = h.Step(true, 5000 + i * 33, kHoldMs);
        if (c && at < 0) at = i;
        counted = c;
    }
    CHECK(counted);
    CHECK(at == 4);   // (33 ms steps: 132 ms after the first frozen step)
    CHECK_FALSE(h.Step(false, 6000, kHoldMs));   // (lets go at once)
    CHECK_FALSE(h.HeldBlip());                    // (it counted: no blip)
}

TEST_CASE("frozen hold, off counts at once") {
    FrozenHold h;
    CHECK(h.Step(true, 0, 0));
    CHECK_FALSE(h.Step(false, 30, 0));
    CHECK_FALSE(h.HeldBlip());
}

TEST_CASE("half by eye, far apart cameras as before") {
    const std::array<V, 2> p2{V{10, 2, 0}, V{10.1, 2, 0}};
    const std::array<V, 2> p1{V{0, 2, 0}, V{0, 2, 0.1}};
    CHECK(IsP2(V{10.05, 2, 0}, p2, 2, p1, 2, true));
    CHECK_FALSE(IsP2(V{0, 2, 0.05}, p2, 2, p1, 2, true));
    CHECK_FALSE(IsP2(V{5, 2, 0}, p2, 2, p1, 2, true));
    CHECK(IsP2(V{10.05, 2, 0}, p2, 2, p1, 2, false));
}

TEST_CASE("half by eye, cameras within half a metre go to their own half") {
    const std::array<V, 2> p2{V{0.3, 2, 0}, V{0.3, 2, 0}};
    const std::array<V, 2> p1{V{0, 2, 0}, V{0, 2, 0}};
    // (player 1's build: within 0.5 m of player 2's eye; before, it went to player 2's half)
    CHECK(IsP2(V{0, 2, 0}, p2, 2, p1, 2, false));
    CHECK_FALSE(IsP2(V{0, 2, 0}, p2, 2, p1, 2, true));
    // (player 2's build, its eye from the float rows a little off)
    CHECK(IsP2(V{0.3001, 2, 0.0001}, p2, 2, p1, 2, true));
    // (a tie is player 1's)
    const std::array<V, 2> same{V{0, 2, 0}, V{0, 2, 0}};
    CHECK_FALSE(IsP2(V{0, 2, 0}, same, 2, same, 2, true));
}

TEST_CASE("half by eye, no player 1 eye yet and bad numbers") {
    const std::array<V, 2> p2{V{1, 1, 1}, V{1, 1, 1}};
    const std::array<V, 2> none{};
    CHECK(IsP2(V{1, 1, 1}, p2, 1, none, 0, true));
    CHECK_FALSE(IsP2(V{1, 1, 1}, p2, 0, none, 0, true));
    CHECK_FALSE(IsP2(V{std::nan(""), 1, 1}, p2, 2, none, 0, true));
    const std::array<V, 2> p1nan{V{std::nan(""), 0, 0}, V{std::nan(""), 0, 0}};
    CHECK(IsP2(V{1, 1, 1}, p2, 2, p1nan, 2, true));
}

}  // namespace
