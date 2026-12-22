// Tests for split screen's Saria playing the Ocarina player 2's d-pad opened (lichii/hook/coop_local_ocarina_p2_show.h,
// bug #3: Link played it, she stood still with empty hands). Credit: ChaoticSPARTAN1.
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_ocarina_p2_show.h"

namespace {

using namespace CoopLocalOcarinaP2Show;

constexpr std::uint64_t kHer = 0x10000, kLink = 0x20000;

Switches Env(const char* v) {
    return Switches::FromEnv([v](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_OCARINA_P2_SHOW") == 0 ? v : nullptr;
    });
}

// saa6 at adult-oc-2-at-mouth: her d-pad opened it (owner = her seat 1), Link plays, her Player waits.
In Saa6() {
    In in;
    in.seat = 1;
    in.saria = true;
    in.actor = kHer;
    in.own_anim = "Wait";
    in.owner = 1;
    in.own_mode = true;
    in.p1_actor = kLink;
    in.p1_anim = "DemoOcarina";
    return in;
}

}  // namespace

TEST_CASE("ocarina show: the switch is on unless 0 or off") {
    CHECK(Env(nullptr).on);
    CHECK(Env("1").on);
    CHECK(Env("").on);
    CHECK_FALSE(Env("0").on);
    CHECK_FALSE(Env("off").on);
}

TEST_CASE("ocarina show: her Ocarina that Link plays is shown on her, posed from Link") {
    const Out o = Decide({}, Saa6());
    CHECK(o.on);
    CHECK(o.anim == "DemoOcarina");
    CHECK(o.pose_from == kLink);
    // Every command of the play, as Link's AS goes through them (scene.hpp: "OcarinaReadyStart", "Ocarina_Adult_B_lp").
    for (const char* a : {"OcarinaReadyStart", "Ocarina_Adult_B_lp", "DemoOcarina", "Ocarina_Child_A_lp"}) {
        In in = Saa6();
        in.p1_anim = a;
        const Out x = Decide({}, in);
        CHECK(x.on);
        CHECK(x.anim == a);
    }
}

TEST_CASE("ocarina show: nothing when it is not hers, not up, or off") {
    const Switches on{};
    In in = Saa6();
    CHECK_FALSE(Decide(Env("0"), in).on);   // (the off switch: as RC2)
    in.owner = -1;                          // (player 1 opened it himself: never touched)
    CHECK_FALSE(Decide(on, in).on);
    in = Saa6();
    in.owner = 2;                           // (player 3's, not hers)
    CHECK_FALSE(Decide(on, in).on);
    in = Saa6();
    in.p1_anim = "Wait";                    // (put away: her own pose again)
    CHECK_FALSE(Decide(on, in).on);
    in.p1_anim.reset();                     // (Link's command not read)
    CHECK_FALSE(Decide(on, in).on);
    in = Saa6();
    in.own_mode = false;                    // (close mode: it goes away at once)
    CHECK_FALSE(Decide(on, in).on);
    in = Saa6();
    in.saria = false;                       // (a Link seat: his own Player is drawn)
    CHECK_FALSE(Decide(on, in).on);
    in = Saa6();
    in.actor = 0;                           // (her Player not live this frame)
    CHECK_FALSE(Decide(on, in).on);
    in = Saa6();
    in.p1_actor = 0;                        // (Link not found)
    CHECK_FALSE(Decide(on, in).on);
    in.p1_actor = kHer;                     // (the lookup gave her own Player: never posed from herself)
    CHECK_FALSE(Decide(on, in).on);
    in = Saa6();
    in.seat = 0;
    in.owner = 0;
    CHECK_FALSE(Decide(on, in).on);
}

TEST_CASE("ocarina show: her own Player's Ocarina wins over Link's") {
    In in = Saa6();
    in.own_anim = "DemoOcarina";
    CHECK_FALSE(Decide({}, in).on);   // (Planner gives her her own command and pose, as before)
}

TEST_CASE("ocarina show: one log line at the start and one at the end, capped") {
    Notes n;
    Out on;
    on.on = true, on.anim = "DemoOcarina", on.pose_from = kLink;
    auto l = n.Step(1, on);
    REQUIRE(l.size() == 1);
    CHECK(l[0] == "ocarina show: player 2's Saria plays her own Ocarina, posed from player 1's Link ('DemoOcarina')");
    CHECK(n.Step(1, on).empty());
    l = n.Step(1, Out{});
    REQUIRE(l.size() == 1);
    CHECK(l[0] == "ocarina show: player 2's Saria is posed from her own Player again");
    CHECK(n.Step(1, Out{}).empty());
    CHECK(n.Step(0, on).empty());
    CHECK(n.Step(Notes::kSeats, on).empty());
    int said = 2;
    for (int i = 0; i < 100; i++) said += static_cast<int>(n.Step(2, i % 2 == 0 ? on : Out{}).size());
    CHECK(said == Notes::kMostLines);
}
