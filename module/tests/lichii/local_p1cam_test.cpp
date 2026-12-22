// Tests for split screen's cameras around a pause (lichii/hook/coop_local_p1cam.h, stream p1camlock).
#include <ostream>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_p1cam.h"

namespace {

using namespace CoopLocalP1Cam;
using CoopLocalP1Cam::Watch;

Switches From(const char* hold) {
    return Switches::FromEnv([hold](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_CAM2_MENU_HOLD") == 0 ? hold : nullptr;
    });
}

}  // namespace

TEST_CASE("p1cam: menu hold switch, on unless 0 or off") {
    CHECK(From(nullptr).menu_hold);
    CHECK(From("1").menu_hold);
    CHECK_FALSE(From("0").menu_hold);
    CHECK_FALSE(From("off").menu_hold);
}

TEST_CASE("p1cam: player 2's right stick and ZL are held back while the picture is whole") {
    const Switches s = From(nullptr);
    std::optional<std::array<std::int32_t, 4>> sticks = std::array<std::int32_t, 4>{100, -200, -32767, 5000};
    std::uint64_t buttons = kZl | 1u;
    CHECK(HoldWhileWhole(s, false, sticks, buttons));
    CHECK((*sticks)[0] == 100);   // (the walking stick stays: its camera still follows its Link)
    CHECK((*sticks)[1] == -200);
    CHECK((*sticks)[2] == 0);
    CHECK((*sticks)[3] == 0);
    CHECK(buttons == 1u);
}

TEST_CASE("p1cam: nothing held back while split, with the switch off, or with nothing to hold") {
    std::optional<std::array<std::int32_t, 4>> sticks = std::array<std::int32_t, 4>{0, 0, -32767, 0};
    std::uint64_t buttons = kZl;
    CHECK_FALSE(HoldWhileWhole(From(nullptr), true, sticks, buttons));
    CHECK((*sticks)[2] == -32767);
    CHECK(buttons == kZl);
    CHECK_FALSE(HoldWhileWhole(From("0"), false, sticks, buttons));
    CHECK((*sticks)[2] == -32767);
    std::optional<std::array<std::int32_t, 4>> rest = std::array<std::int32_t, 4>{0, 0, 0, 0};
    std::uint64_t none = 0;
    CHECK_FALSE(HoldWhileWhole(From(nullptr), false, rest, none));
    std::optional<std::array<std::int32_t, 4>> no_pad;
    std::uint64_t zl = kZl;
    CHECK(HoldWhileWhole(From(nullptr), false, no_pad, zl));
    CHECK(zl == 0);
}

namespace {
using Act = CoopLocalP1Cam::Watch::Act;
Watch::In At(double t, bool split, std::uint64_t probes, bool p2 = true) { return Watch::In{t, split, p2, probes}; }
}  // namespace

TEST_CASE("p1cam watch: a split with depth probes is left alone, one without them is made again") {
    const Switches s = From(nullptr);
    Watch w;
    std::uint64_t probes = 0;
    double t = 0;
    for (; t < 5.0; t += 0.02) CHECK(w.Step(s, At(t, true, ++probes)) == Act::none);   // (healthy split)
    for (; t < 8.0; t += 0.02) CHECK(w.Step(s, At(t, false, probes)) == Act::none);    // (a pause: whole, no probes)
    // The pause closes and the renderer does not take the split: no probe from here on.
    int kicks = 0;
    double first = -1;
    for (const double t0 = t; t < t0 + 1.6; t += 0.02)
        if (w.Step(s, At(t, true, probes)) == Act::kick) kicks++, first = first < 0 ? t - t0 : first;
    CHECK(kicks == 1);
    CHECK(first >= CoopLocalP1Cam::kQuietS);
    CHECK(w.Kicks() == 1);
}

TEST_CASE("p1cam watch: probes after a kick end the run, three kicks without one and it waits") {
    const Switches s = From(nullptr);
    Watch w;
    std::uint64_t probes = 0;
    double t = 0;
    for (; t < 2.0; t += 0.02) w.Step(s, At(t, true, ++probes));
    int kicks = 0, gave_up = 0;
    for (; t < 30.0; t += 0.02) {   // (no probe ever again)
        const Act a = w.Step(s, At(t, true, probes));
        kicks += a == Act::kick, gave_up += a == Act::gave_up;
    }
    CHECK(kicks == CoopLocalP1Cam::kMostKicks);
    CHECK(gave_up == 1);
    // A probe comes: watched again.
    w.Step(s, At(t, true, ++probes));
    t += 0.02;
    kicks = 0;
    for (const double t0 = t; t < t0 + 2.0; t += 0.02) kicks += w.Step(s, At(t, true, probes)) == Act::kick;
    CHECK(kicks == 1);
}

TEST_CASE("p1cam watch: never without a probe seen, with the switch off, while whole or with no camera for player 2") {
    Watch never;
    for (double t = 0; t < 10.0; t += 0.02) CHECK(never.Step(From(nullptr), At(t, true, 0)) == Act::none);   // (no probes from this renderer)
    const Switches no_watch = Switches::FromEnv([](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_VIEW_WATCH") == 0 ? "0" : nullptr;
    });
    CHECK_FALSE(no_watch.watch);
    CHECK(no_watch.menu_hold);
    CHECK(From(nullptr).watch);
    Watch off;
    std::uint64_t probes = 0;
    double t = 0;
    for (; t < 1.0; t += 0.02) off.Step(no_watch, At(t, true, ++probes));
    for (; t < 10.0; t += 0.02) CHECK(off.Step(no_watch, At(t, true, probes)) == Act::none);
    Watch whole;
    probes = 0, t = 0;
    for (; t < 1.0; t += 0.02) whole.Step(From(nullptr), At(t, true, ++probes));
    for (; t < 10.0; t += 0.02) CHECK(whole.Step(From(nullptr), At(t, false, probes)) == Act::none);
    for (; t < 20.0; t += 0.02) CHECK(whole.Step(From(nullptr), At(t, true, probes, false)) == Act::none);
}

TEST_CASE("p1cam watch: each kick in a row is longer, up to a pause's length") {
    CHECK(CoopLocalP1Cam::KickFrames(1) == 15);
    CHECK(CoopLocalP1Cam::KickFrames(2) == 30);
    CHECK(CoopLocalP1Cam::KickFrames(3) == 60);
    CHECK(CoopLocalP1Cam::KickFrames(4) == 120);
    CHECK(CoopLocalP1Cam::KickFrames(9) == 120);
    const Switches s = From(nullptr);
    Watch w;
    std::uint64_t probes = 0;
    double t = 0;
    for (; t < 2.0; t += 0.02) w.Step(s, At(t, true, ++probes));
    std::vector<double> at;
    for (; t < 30.0; t += 0.02)
        if (w.Step(s, At(t, true, probes)) == Act::kick) at.push_back(t);
    REQUIRE(at.size() == static_cast<std::size_t>(CoopLocalP1Cam::kMostKicks));
    for (std::size_t i = 1; i < at.size(); i++)   // (the next look waits for the kick's own frames to pass)
        CHECK(at[i] - at[i - 1] >= CoopLocalP1Cam::kAfterKickS + CoopLocalP1Cam::KickFrames(static_cast<int>(i)) / 50.0 - 0.03);
}
