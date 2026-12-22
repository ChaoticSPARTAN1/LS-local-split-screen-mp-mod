// Tests for split screen's title gate (lichii/hook/coop_local_title.h and its wiring in coop_local_game.cpp): no extra
// local player is made while the game's own player 1 Player is missing (the title, a file select, a load), and after
// such a passage player 2 comes back beside player 1 once it stands in play. Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_title.h"

using CoopLocalTitle::Gate;
using CoopLocalTitle::In;
using CoopLocalTitle::Out;
using CoopLocalTitle::Switches;

namespace {

constexpr std::uint64_t kP1 = 0x5400000, kP1b = 0x5480000;

In Present(std::uint64_t first = kP1, float x = 10.0f) {
    In in;
    in.known = true;
    in.first = first;
    in.place = std::array<float, 3>{x, 0.0f, 20.0f};
    return in;
}
In Missing() {
    In in;
    in.known = true;
    return in;
}
Switches Settle(int frames) {
    Switches s;
    s.settle = frames;
    return s;
}

}  // namespace

TEST_CASE("local title: the switches come from the environment, on with 30 settle frames, 0 turns the gate off") {
    std::map<std::string, std::string> env;
    const auto get = [&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    };
    Switches s = Switches::FromEnv(get);
    CHECK(s.on);
    CHECK(s.settle == 30);
    env["LICHII_COOP_LOCAL_TITLE_GATE"] = "0";
    env["LICHII_COOP_LOCAL_TITLE_SETTLE"] = "12";
    s = Switches::FromEnv(get);
    CHECK_FALSE(s.on);
    CHECK(s.settle == 12);
    env["LICHII_COOP_LOCAL_TITLE_GATE"] = "1";
    env["LICHII_COOP_LOCAL_TITLE_SETTLE"] = "0";   // (out of range: the default)
    s = Switches::FromEnv(get);
    CHECK(s.on);
    CHECK(s.settle == 30);
    env["LICHII_COOP_LOCAL_TITLE_SETTLE"] = "9x";
    CHECK(Switches::FromEnv(get).settle == 30);
}

TEST_CASE("local title: in play nothing is held, a short blip of player 1's Player holds nothing") {
    Gate gate(Settle(5));
    for (int i = 0; i < 50; i++) CHECK(gate.Step(Present()) == Out{});
    CHECK_FALSE(gate.Step(Missing()).hold);
    CHECK_FALSE(gate.Step(Missing()).hold);
    CHECK_FALSE(gate.Step(Present()).hold);   // (two frames: a blip)
    CHECK_FALSE(gate.Passage());
}

TEST_CASE("local title: the title holds from the third missing frame, a passage settles before release (RC1 R14)") {
    Gate gate(Settle(5));
    for (int i = 0; i < 10; i++) gate.Step(Present());
    // Pause > Title Screen: player 1's Player is deleted.
    CHECK_FALSE(gate.Step(Missing()).hold);
    CHECK_FALSE(gate.Step(Missing()).hold);
    CHECK(gate.Step(Missing()).hold);
    int began = 0;
    for (int i = 3; i < 600; i++) {   // the title, Continue, the character selector, the save list, the load
        const Out o = gate.Step(Missing());
        CHECK(o.hold);
        began += o.passage_began ? 1 : 0;
    }
    CHECK(began == 1);
    CHECK(gate.Passage());
    // The game makes player 1's own Player again (the same scene: Link's house): still held while it settles.
    int frames = 0;
    Out o;
    do {
        o = gate.Step(Present(kP1b, 10.0f));
        frames++;
    } while (o.hold && frames < 100);
    CHECK(o.released);
    CHECK(frames == 6);   // (the first frame has nothing to compare with, then 5 still frames)
    CHECK_FALSE(gate.Step(Present(kP1b)).hold);
    CHECK_FALSE(gate.Passage());
}

TEST_CASE("local title: after a passage player 1 must stand still, a moving or stale first place starts again") {
    Gate gate(Settle(4));
    for (int i = 0; i < CoopLocalTitle::kPassageFrames; i++) gate.Step(Missing());
    REQUIRE(gate.Passage());
    // The load's first frames: the place jumps (the old scene's, then the new start).
    CHECK(gate.Step(Present(kP1, 10.0f)).hold);
    CHECK(gate.Step(Present(kP1, 200.0f)).hold);
    CHECK(gate.Step(Present(kP1, 200.5f)).hold);
    CHECK(gate.Step(Present(kP1, 201.0f)).hold);
    CHECK(gate.Step(Present(kP1, 500.0f)).hold);   // (a jump: the count starts again)
    for (int i = 0; i < 3; i++) CHECK(gate.Step(Present(kP1, 500.0f)).hold);
    CHECK(gate.Step(Present(kP1, 500.0f)).released);
    // Missing again mid-settle restarts the absence count (no second "began" until a whole passage again).
    for (int i = 0; i < CoopLocalTitle::kPassageFrames - 1; i++) CHECK_FALSE(gate.Step(Missing()).passage_began);
    CHECK(gate.Step(Missing()).passage_began);
}

TEST_CASE("local title: still but loading holds, the release comes settle frames after the load ends (review 1)") {
    Gate gate(Settle(5));
    for (int i = 0; i < 10; i++) gate.Step(Present());
    for (int i = 0; i < CoopLocalTitle::kPassageFrames; i++) gate.Step(Missing());
    REQUIRE(gate.Passage());
    // The game makes player 1's Player early and keeps loading: the black screen freezes it, so it is "still".
    In loading = Present(kP1b, 10.0f);
    loading.loading = true;
    for (int i = 0; i < 100; i++) {
        const Out o = gate.Step(loading);
        CHECK(o.hold);
        CHECK_FALSE(o.released);
    }
    CHECK(gate.Passage());
    // The load ends: the count starts from nothing (no frame carried over from the load), then `settle` still frames.
    int frames = 0;
    Out o;
    do {
        o = gate.Step(Present(kP1b, 10.0f));
        frames++;
    } while (o.hold && frames < 100);
    CHECK(o.released);
    CHECK(frames == 6);   // (the same as without a load: first frame has nothing to compare with, then 5 still frames)
    // Loading again mid-settle starts the count again.
    for (int i = 0; i < CoopLocalTitle::kPassageFrames; i++) gate.Step(Missing());
    REQUIRE(gate.Passage());
    for (int i = 0; i < 4; i++) CHECK(gate.Step(Present(kP1b, 10.0f)).hold);   // (3 still frames counted)
    CHECK(gate.Step(loading).hold);                                           // (reset)
    for (int i = 0; i < 5; i++) CHECK(gate.Step(Present(kP1b, 10.0f)).hold); // (first + 4 still)
    CHECK(gate.Step(Present(kP1b, 10.0f)).released);
    // In play (no passage) the load flag alone holds nothing: a door is CoopLocalMoments' hold, as RC1.
    for (int i = 0; i < 20; i++) CHECK(gate.Step(loading) == Out{});
}

TEST_CASE("local title: no place read holds through the settle, switched off or with no memory nothing is held") {
    Gate gate(Settle(2));
    for (int i = 0; i < CoopLocalTitle::kPassageFrames; i++) gate.Step(Missing());
    In noplace = Present();
    noplace.place.reset();
    for (int i = 0; i < 20; i++) CHECK(gate.Step(noplace).hold);
    Switches off;
    off.on = false;
    Gate none(off);
    for (int i = 0; i < 100; i++) CHECK(none.Step(Missing()) == Out{});
    Gate unknown;
    In u;   // known = false: a test or a frame with no game memory
    for (int i = 0; i < 100; i++) CHECK(unknown.Step(u) == Out{});
}

TEST_CASE("local title: the Director's guard waits only for a local player's Player while the game has none") {
    CHECK(CoopLocalTitle::CreateWaits(true, true, true, 0));
    CHECK_FALSE(CoopLocalTitle::CreateWaits(true, true, true, kP1));
    CHECK_FALSE(CoopLocalTitle::CreateWaits(true, false, true, 0));   // (a remote player's: as before)
    CHECK_FALSE(CoopLocalTitle::CreateWaits(true, true, false, 0));   // (a puppet or Saria actor)
    CHECK_FALSE(CoopLocalTitle::CreateWaits(false, true, true, 0));   // (switched off)
}

TEST_CASE("local title: DropHeld takes out the held numbers only, in order") {
    struct T {
        std::uint8_t number;
        int tag;
    };
    std::vector<T> targets{{1, 0}, {9, 1}, {2, 2}, {12, 3}, {9, 4}};
    const std::array<std::uint8_t, 2> held{9, 12};
    CHECK(CoopLocalTitle::DropHeld(targets, held) == 3);
    REQUIRE(targets.size() == 2);
    CHECK(targets[0].tag == 0);
    CHECK(targets[1].tag == 2);
    std::vector<T> empty;
    CHECK(CoopLocalTitle::DropHeld(empty, held) == 0);
}
