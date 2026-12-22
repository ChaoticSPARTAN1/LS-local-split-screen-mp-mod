// Tests for the split-screen `give` applied at once (lichii/hook/coop_test_give_now.h). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include "coop_test_give_now.h"

using CoopTestGiveNow::kStaleUs;
using CoopTestGiveNow::Mode;
using CoopTestGiveNow::Now;
using CoopTestGiveNow::Parse;

TEST_CASE("test give now: the switch") {
    CHECK(Parse(nullptr) == Mode::automatic);
    CHECK(Parse("") == Mode::automatic);
    CHECK(Parse("1") == Mode::automatic);
    CHECK(Parse("auto") == Mode::automatic);
    CHECK(Parse("yes") == Mode::automatic);
    CHECK(Parse("0") == Mode::off);
    CHECK(Parse("off") == Mode::off);
    CHECK(Parse("always") == Mode::always);
    CHECK(Parse("ALWAYS") == Mode::automatic);
}

TEST_CASE("test give now: off is RC2 (queued only), always gives at once") {
    for (const std::uint64_t last : {std::uint64_t{0}, std::uint64_t{5}, std::uint64_t{9'000'000}}) {
        CHECK_FALSE(Now(Mode::off, 10'000'000, last));
        CHECK(Now(Mode::always, 10'000'000, last));
    }
}

TEST_CASE("test give now: split screen, no co-op frame ever ran, gives at once") {
    CHECK(Now(Mode::automatic, 1, 0));
    CHECK(Now(Mode::automatic, 123'456'789, 0));
}

TEST_CASE("test give now: an online co-op frame that runs keeps the queue") {
    const std::uint64_t now = 50'000'000;
    CHECK_FALSE(Now(Mode::automatic, now, now));                 // this frame
    CHECK_FALSE(Now(Mode::automatic, now, now - 16'667));        // the last frame
    CHECK_FALSE(Now(Mode::automatic, now, now - (kStaleUs - 1)));
    CHECK_FALSE(Now(Mode::automatic, now, now + 10));            // a frame stamped after the reading
}

TEST_CASE("test give now: a co-op frame that stopped (back to split screen) gives at once") {
    const std::uint64_t now = 50'000'000;
    CHECK(Now(Mode::automatic, now, now - kStaleUs));
    CHECK(Now(Mode::automatic, now, now - 30'000'000));
}
