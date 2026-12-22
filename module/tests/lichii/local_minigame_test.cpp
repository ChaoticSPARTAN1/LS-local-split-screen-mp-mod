// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include "coop_local_minigame.h"

namespace {

using namespace CoopLocalMinigame;

In BaseIn() {
    In in;
    in.in_play = true;
    in.p2_live = true;
    in.scene = "Market_Child";
    return in;
}

}  // namespace

TEST_CASE("CoopLocalMinigame detects single-actor minigame challenge flags") {
    auto make_reader = [](std::uint32_t flag, std::uint32_t val) {
        return [flag, val](std::uint32_t h) -> std::optional<std::uint32_t> {
            return h == flag ? std::optional<std::uint32_t>(val) : std::nullopt;
        };
    };
    CHECK(Detect(make_reader(flags::kHitTarget, flags::kPlaying)) == Kind::shooting_gallery);
    CHECK(Detect(make_reader(flags::kBombchuBowling, flags::kPlaying)) == Kind::bombchu_bowling);
    CHECK(Detect(make_reader(flags::kFishing, flags::kStep01)) == Kind::fishing);
    CHECK(Detect(make_reader(flags::kHorsebackArchery, flags::kPlaying)) == Kind::horseback_archery);
    CHECK(Detect(make_reader(flags::kHorseRace, flags::kPlaying)) == Kind::horse_race);
    CHECK(Detect(make_reader(flags::kGetEpona, flags::kGambleRacePlaying)) == Kind::horse_race);
    CHECK(Detect(make_reader(flags::kSkullKid, flags::kPlaying)) == Kind::skull_kid);
    CHECK(Detect(make_reader(flags::kHitTarget, Hash("Complete"))) == Kind::none);
}

TEST_CASE("CoopLocalMinigame latches P2 ownership across talk-to-Playing handoff and ignores P1-started games") {
    Live live(Switches{});
    In in = BaseIn();

    // P2 talks to Shooting Gallery owner (starter == 1).
    in.event = true;
    in.starter = 1;
    live.Step(in);
    CHECK_FALSE(live.P2Owns());

    // Dialogue closes briefly before Playing flag sets.
    in.event = false;
    in.starter = 0;
    live.Step(in);
    CHECK_FALSE(live.P2Owns());

    // Shooting Gallery enters Playing -> P2 takes control + whole camera + HoldIdle.
    in.active = Kind::shooting_gallery;
    const Out o1 = live.Step(in);
    CHECK(o1.p2_owns);
    CHECK(o1.whole);
    CHECK(live.P2Owns());
    CHECK(live.WholeWanted());
    CHECK(live.HoldIdle(1));
    CHECK_FALSE(o1.note.empty());

    // Pad routing uses P2 sticks & gameplay buttons while keeping P1 Plus/Minus, with fresh-press guard.
    std::int32_t stick[4] = {100, 200, 300, 400};
    const std::int32_t p2_stick[4] = {-12000, 25000, 8000, -9000};
    // A held from dialogue is filtered out on frame 1 until released.
    const std::uint64_t r1 = live.RoutePad(1ull << 10, stick, (1ull << 0) | (1ull << 7), p2_stick);
    CHECK(stick[0] == -12000);
    CHECK(stick[2] == 8000);
    CHECK((r1 & (1ull << 10)) != 0);  // P1 Plus preserved
    CHECK((r1 & (1ull << 0)) == 0);   // held A blocked until released
    // Release, then press ZR -> passes through cleanly.
    live.RoutePad(0, stick, 0, p2_stick);
    const std::uint64_t r2 = live.RoutePad(0, stick, 1ull << 9, p2_stick);
    CHECK((r2 & (1ull << 9)) != 0);

    // Minigame finishes after grace frames -> control returns cleanly.
    in.active = Kind::none;
    for (int i = 0; i < kEndGraceFrames; ++i) live.Step(in);
    CHECK_FALSE(live.P2Owns());
    CHECK_FALSE(live.HoldIdle(1));

    // P1 starts Fishing Pond -> P2 does NOT steal control.
    in.event = true;
    in.starter = 0;
    live.Step(in);
    in.event = false;
    in.active = Kind::fishing;
    live.Step(in);
    CHECK_FALSE(live.P2Owns());
}
