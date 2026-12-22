// Tests for how many times player 2's "HUD reads" line may be said (lichii/hook/coop_local_hud_say.h).
// Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include "coop_local_hud_say.h"

using CoopLocalHudSay::Parse;

TEST_CASE("local hud say: unset, empty and bad values keep RC2's 12") {
    CHECK(CoopLocalHudSay::kDefault == 12);
    CHECK(Parse(nullptr) == 12);
    CHECK(Parse("") == 12);
    CHECK(Parse("abc") == 12);
    CHECK(Parse("12x") == 12);
    CHECK(Parse(" 40") == 12);
    CHECK(Parse("-5") == 12);
    CHECK(Parse("0") == 12);
    CHECK(Parse("100001") == 12);
    CHECK(Parse("99999999999999999999") == 12);
}

TEST_CASE("local hud say: a round's number is taken") {
    CHECK(Parse("1") == 1);
    CHECK(Parse("12") == 12);
    CHECK(Parse("200") == 200);
    CHECK(Parse("100000") == 100000);
}

TEST_CASE("local hud say: player 1's life line is off unless the switch is 1") {
    CHECK_FALSE(CoopLocalHudSay::ParseP1(nullptr));
    CHECK_FALSE(CoopLocalHudSay::ParseP1(""));
    CHECK_FALSE(CoopLocalHudSay::ParseP1("0"));
    CHECK_FALSE(CoopLocalHudSay::ParseP1("yes"));
    CHECK_FALSE(CoopLocalHudSay::ParseP1("11"));
    CHECK(CoopLocalHudSay::ParseP1("1"));
}

TEST_CASE("local hud say: player 1's life is said when it changes, up to the cap") {
    CoopLocalHudSay::P1Life p1;
    CHECK_FALSE(p1.Step(std::nullopt, 12).has_value());
    const auto first = p1.Step(std::pair<int, int>{12, 12}, 12);
    REQUIRE(first.has_value());
    CHECK(*first == "local co-op: player 1's life reads: 12/12");
    CHECK_FALSE(p1.Step(std::pair<int, int>{12, 12}, 12).has_value());   // no change
    CHECK_FALSE(p1.Step(std::nullopt, 12).has_value());                  // unread: nothing, the reading stays
    CHECK_FALSE(p1.Step(std::pair<int, int>{12, 12}, 12).has_value());
    const auto hit = p1.Step(std::pair<int, int>{8, 12}, 12);
    REQUIRE(hit.has_value());
    CHECK(*hit == "local co-op: player 1's life reads: 8/12");
    CHECK(p1.Step(std::pair<int, int>{8, 16}, 12).has_value());          // a new heart container is a change too
}

TEST_CASE("local hud say: player 1's life lines stop at the cap") {
    CoopLocalHudSay::P1Life p1;
    CHECK(p1.Step(std::pair<int, int>{12, 12}, 2).has_value());
    CHECK(p1.Step(std::pair<int, int>{11, 12}, 2).has_value());
    CHECK_FALSE(p1.Step(std::pair<int, int>{10, 12}, 2).has_value());
}
