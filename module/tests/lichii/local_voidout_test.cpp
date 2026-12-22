// Tests for split screen's own void-out per player (lichii/hook/coop_local_voidout.h and its wiring in
// coop_local_game.cpp, bug ledger B086): an extra player's void-out request is refused while player 1 is alive and
// not falling, that player alone hides and comes back beside player 1, player 1's own is let through. The probe's
// log is complete or says that it is not (review round 2): repeats counted, caps and lost requests said.
// Credit: ChaoticSPARTAN1.
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_game.h"
#include "coop_local_moments.h"
#include "coop_local_view.h"
#include "coop_local_voidout.h"
#include "coop_native_player.h"

namespace V = CoopLocalVoidOut;

TEST_CASE("local void-out: the switches come from the environment, both on unless set to 0") {
    const auto with = [](std::map<std::string, std::string> env) {
        return V::Switches::FromEnv([env](const char* n) -> const char* {
            const auto it = env.find(n);
            return it == env.end() ? nullptr : it->second.c_str();
        });
    };
    CHECK(with({}).on);
    CHECK(with({}).probe);
    CHECK(with({}).heights);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS", "0"}}).heights);   // (its own switch, review round 2)
    CHECK(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS", "0"}}).on);
    CHECK(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS", "0"}}).probe);
    CHECK(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT", "0"}}).heights);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT", "0"}}).on);
    CHECK(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT", "0"}}).probe);
    CHECK_FALSE(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT_PROBE", "0"}}).probe);
    CHECK(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT", "1"}}).on);
    CHECK(with({{"LICHII_COOP_LOCAL_P2_VOIDOUT", ""}}).on);
}

TEST_CASE("local void-out: only the game's void-out and game over events count, by their exact names") {
    CHECK(V::KindOf("DmF_SY_FallDown") == V::Kind::fall);
    CHECK(V::KindOf("DmF_SY_GameOver") == V::Kind::game_over);
    CHECK(V::KindOf("OutOfNoEscapeArea") == V::Kind::none);   // (player 1 sets it off with no fall: probe only)
    CHECK(V::KindOf("Enemy_Wallmaster_ReturnToEntrance") == V::Kind::none);
    CHECK(V::KindOf("DmF_SY_FallDown_Elevator_Reset") == V::Kind::none);
    CHECK(V::KindOf("Dm_SY_BancChangeGo") == V::Kind::none);
    CHECK(V::KindOf("Dm_SY_Treasurebox") == V::Kind::none);
    CHECK(V::KindOf("") == V::Kind::none);
    // The other send-back events are watched by the probe (own lane, link words), never refused.
    CHECK(V::SendBack("OutOfNoEscapeArea"));
    CHECK(V::SendBack("Enemy_Wallmaster_ReturnToEntrance"));
    CHECK_FALSE(V::SendBack("DmF_SY_FallDown"));
    CHECK_FALSE(V::SendBack("OutOfNoEscapeArea2"));
    CHECK(V::Watched("DmF_SY_FallDown"));
    CHECK(V::Watched("DmF_SY_GameOver"));
    CHECK(V::Watched("OutOfNoEscapeArea"));
    CHECK_FALSE(V::Watched("Dm_SY_Treasurebox"));
    V::Seen s;
    std::snprintf(s.name, sizeof s.name, "%s", "OutOfNoEscapeArea");
    CHECK(V::LaneOf(s) == V::Lane::watch);
    CHECK(V::Key(s));   // (the key ring)
    s.verdict = static_cast<std::uint8_t>(V::Verdict::let_through);
    CHECK(V::LaneOf(s) == V::Lane::key);
    std::snprintf(s.name, sizeof s.name, "%s", "Dm_SY_Get");
    CHECK(V::LaneOf(s) == V::Lane::key);   // (a let-through of any name)
    s.verdict = 0;
    CHECK(V::LaneOf(s) == V::Lane::other);
    CHECK_FALSE(V::Key(s));
    std::snprintf(s.name, sizeof s.name, "%s", "DmF_SY_GameOver");
    CHECK(V::LaneOf(s) == V::Lane::key);
    // A gate with every seat named in the link still never refuses a send-back event.
    V::Gate g;
    g.Publish({true, 1, true, true, 1});
    g.SetActors(0x5400000, {0x5000000, 0, 0});
    V::Links l{};
    l[0] = 0x5000000;
    CHECK(g.OnRequest("OutOfNoEscapeArea", l, 100).verdict == V::Verdict::pass);
    CHECK(g.OnRequest("OutOfNoEscapeArea", l, 100).asker == 1);   // (who asked is still named, for the probe)
    CHECK(g.OnRequest("Enemy_Wallmaster_ReturnToEntrance", l, 100).verdict == V::Verdict::pass);
    CHECK(g.OnRequest("Dm_SY_Treasurebox", l, 100).asker == V::kNobody);   // (any other event: not looked at)
    CHECK(g.EpisodeSeat() == 0);
    CHECK_FALSE(g.TakeRefused(1));
}

TEST_CASE("local void-out: a player's drop is its highest point in the last 1.5 s minus now, unknown starts again") {
    V::Drop d;
    CHECK(d.Of() == 0.0f);
    d.Step(10.0f, 0);
    CHECK(d.Of() == 0.0f);
    d.Step(12.0f, 100);   // (rising)
    CHECK(d.Of() == 0.0f);
    d.Step(9.0f, 200);
    CHECK(d.Of() == doctest::Approx(3.0f));
    d.Step(5.0f, 1500);
    CHECK(d.Of() == doctest::Approx(7.0f));
    d.Step(5.0f, 1700);   // (12 at 100 is older than 1.5 s; 9 at 200 is the highest left)
    CHECK(d.Of() == doctest::Approx(4.0f));
    d.Step(5.0f, 3300);   // (only 5s left)
    CHECK(d.Of() == 0.0f);
    d.Step(std::nullopt, 3400);
    CHECK(d.Of() == 0.0f);
    CHECK_FALSE(d.Now());
    d.Step(1.0f, 3500);
    CHECK(d.Of() == 0.0f);
    CHECK(*d.Now() == 1.0f);
}

namespace {
V::ArmIn Ready() {
    V::ArmIn a;
    a.on = true;
    a.game = true;
    a.p1_life = 12;
    a.live[0] = true;
    return a;
}
}  // namespace

TEST_CASE("local void-out: the heights arm the fallback only when an extra player clearly fell, never on a tie") {
    V::ArmIn a = Ready();
    // Both standing (0 m against 0 m, a tie): open to a named asker only, nobody blamed by the heights (review round 1).
    CHECK(V::Arming(a) == V::Arm{false, 0, true, true, 1});
    a.drop[0] = 1.9f;   // (under 2 m: no fall)
    CHECK(V::Arming(a) == V::Arm{false, 0, true, true, 1});
    a.drop[0] = 2.0f;
    CHECK(V::Arming(a) == V::Arm{true, 1, true, true, 1});
    a.p1_drop = 1.1f;   // (she leads player 1 by 0.9 m only)
    CHECK_FALSE(V::Arming(a).armed);
    a.p1_drop = 1.0f;
    CHECK(V::Arming(a).armed);
    a.p1_drop = 2.0f, a.drop[0] = 9.0f;   // (player 1 falls: maybe its own void-out, the heights blame nobody)
    CHECK(V::Arming(a) == V::Arm{false, 0, true, true, 1});
    a = Ready();
    a.drop[0] = 3.0f;
    a.on = false;   // (the switch off, or no split)
    CHECK(V::Arming(a) == V::Arm{false, 0, true, false, 0});
    a = Ready();
    a.drop[0] = 3.0f;
    a.game = false;
    CHECK(V::Arming(a) == V::Arm{false, 0, true, false, 0});
    a = Ready();
    a.drop[0] = 3.0f;
    a.event = true;
    CHECK_FALSE(V::Arming(a).may);
    CHECK_FALSE(V::Arming(a).armed);
    a = Ready();
    a.drop[0] = 3.0f;
    a.loading = true;
    CHECK_FALSE(V::Arming(a).may);
    a = Ready();
    a.drop[0] = 3.0f;
    a.p1_life.reset();
    CHECK(V::Arming(a) == V::Arm{});
    a.p1_life = 0;
    CHECK(V::Arming(a) == V::Arm{});
    a = Ready();
    a.drop[0] = 3.0f;
    a.live[0] = false;   // (player 2 hidden, respawning or not made)
    CHECK(V::Arming(a) == V::Arm{false, 0, true, true, 0});
    a = Ready();
    a.live[1] = true;
    a.drop[0] = 3.0f, a.drop[1] = 3.0f;
    CHECK(V::Arming(a).seat == 1);   // (ties between extra players: the lowest seat)
    CHECK(V::Arming(a).live == 3);
    a.drop[1] = 6.0f;
    CHECK(V::Arming(a).seat == 2);
    a.live[2] = true, a.drop[2] = 9.0f;
    CHECK(V::Arming(a).seat == 3);
    CHECK(V::Arming(a).live == 7);
    // The fallback's own switch off (review round 2): the heights never arm, a named asker may still be refused.
    a = Ready();
    a.drop[0] = 9.0f;
    a.heights = false;
    const V::Arm off = V::Arming(a);
    CHECK_FALSE(off.armed);
    CHECK(off.seat == 0);
    CHECK(off.may);
    CHECK(off.live == 1);
    CHECK_FALSE(off.fallback);
    CHECK(V::Arming(Ready()).fallback);
}

TEST_CASE("local void-out: with the heights fallback off only a named extra player is refused, nobody named always passes") {
    V::Ask a;
    a.kind = V::Kind::fall;
    a.now_ms = 1000;
    a.arm = {true, 1, true, true, 1, false};   // (armed by hand: the switch must still win)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.kind = V::Kind::game_over;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.kind = V::Kind::fall;
    a.episode_seat = 1, a.episode_since_ms = 900;   // (her named episode is open: nobody named still passes, no valve)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.gone_since_ms = 100;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);   // (never "let through": nothing was held)
    a.asker = 1;
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    CHECK(V::Decide(a).seat == 1);
    a.asker = 0;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    // Through the gate: published with the arm, cleared again by a default arm.
    V::Gate g;
    g.Publish({true, 1, true, true, 1, false});
    CHECK(g.OnRequest("DmF_SY_FallDown", 100).verdict == V::Verdict::pass);
    CHECK_FALSE(g.TakeRefused(1));
    g.Publish({true, 1, true, true, 1});
    CHECK(g.OnRequest("DmF_SY_FallDown", 110).verdict == V::Verdict::refuse);
    CHECK(g.TakeRefused(1));
}

TEST_CASE("local void-out: the asker is named by a link word equal to a Player's actor, player 1 first") {
    const std::array<std::uint64_t, V::kMostExtra> seats{0x5000000, 0x5100000, 0};
    V::Links l{};
    CHECK(V::AskerOf(l, 0x5400000, seats) == V::kNobody);
    l[3] = 0x5000000;
    CHECK(V::AskerOf(l, 0x5400000, seats) == 1);
    l[0] = 0x5100000;
    CHECK(V::AskerOf(l, 0x5400000, seats) == 2);   // (the first word that names one)
    l[5] = 0x5400000;
    CHECK(V::AskerOf(l, 0x5400000, seats) == 0);   // (player 1 named at all: its own)
    l = {};
    l[2] = 0x5000008;   // (near is not equal: never guessed)
    CHECK(V::AskerOf(l, 0x5400000, seats) == V::kNobody);
    CHECK(V::AskerOf(V::Links{}, 0, {0, 0, 0}) == V::kNobody);   // (zeros never match a missing Player)
}

TEST_CASE("local void-out: a named asker decides first, player 1's own never refused, hers refused whatever the heights") {
    V::Ask a;
    a.kind = V::Kind::fall;
    a.now_ms = 1000;
    a.arm = {false, 0, true, true, 1};   // (a tie: the heights blame nobody)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.asker = 1;
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    CHECK(V::Decide(a).seat == 1);
    CHECK(V::Decide(a).asker == 1);
    a.shut_until_ms = 5000;   // (the fallback's cooldown does not hold a named asker)
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    a.kind = V::Kind::game_over;
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    a.kind = V::Kind::none;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.kind = V::Kind::fall;
    a.arm.may = false;   // (an event, a load, player 1 down or the split off)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.arm.may = true;
    a.arm.live = 0;   // (not in play ...)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.episode_seat = 1, a.episode_since_ms = 900;   // (... unless hidden by her own episode)
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    a.asker = 2;   // (seat 2 not in play)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    // Player 1 named: its own, never refused, not even with the heights armed or an episode open.
    a.asker = 0;
    a.arm = {true, 1, true, true, 1};
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    CHECK(V::Decide(a).asker == 0);
    a.episode_seat = 0;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.kind = V::Kind::game_over;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
}

TEST_CASE("local void-out: the rule refuses an armed void-out, keeps refusing in its episode, then lets player 1's through") {
    V::Ask a;
    a.kind = V::Kind::fall;
    a.now_ms = 1000;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);   // (shut)
    a.arm = {true, 1, true};
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    CHECK(V::Decide(a).seat == 1);
    a.kind = V::Kind::none;
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.kind = V::Kind::game_over;
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    a.arm.p1_alive = false;   // (player 1's own game over)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.arm.p1_alive = true;
    a.shut_until_ms = 1001;   // (the cooldown)
    CHECK(V::Decide(a).verdict == V::Verdict::pass);
    a.shut_until_ms = 0;
    // An episode for seat 1 since 1000: refused whatever the arm says, until its Player is gone 500 ms or 3 s pass.
    a.kind = V::Kind::fall;
    a.arm = {};
    a.episode_seat = 1, a.episode_since_ms = 1000, a.now_ms = 1200;
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    a.gone_since_ms = 1100, a.now_ms = 1599;
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    a.now_ms = 1600;
    CHECK(V::Decide(a).verdict == V::Verdict::let_through);
    a.gone_since_ms = 0, a.now_ms = 3999;
    CHECK(V::Decide(a).verdict == V::Verdict::refuse);
    a.now_ms = 4000;
    CHECK(V::Decide(a).verdict == V::Verdict::let_through);
    a.now_ms = 1200, a.kind = V::Kind::game_over, a.arm.p1_alive = false;
    CHECK(V::Decide(a).verdict == V::Verdict::let_through);
}

TEST_CASE("local void-out: the gate starts one episode, hands the refusal to the calc thread and shuts after a let-through") {
    V::Gate g;
    CHECK(g.OnRequest("DmF_SY_FallDown", 100).verdict == V::Verdict::pass);   // (never armed)
    g.Publish({true, 1, true});
    CHECK(g.OnRequest("Dm_SY_Treasurebox", 110).verdict == V::Verdict::pass);
    CHECK_FALSE(g.TakeRefused(1));
    const V::Decision d = g.OnRequest("DmF_SY_FallDown", 120);
    CHECK(d.verdict == V::Verdict::refuse);
    CHECK(d.seat == 1);
    CHECK(g.EpisodeSeat() == 1);
    CHECK(g.TakeRefused(1));
    CHECK_FALSE(g.TakeRefused(1));
    CHECK_FALSE(g.TakeRefused(0));
    CHECK_FALSE(g.TakeRefused(4));
    g.Publish({});   // (player 2 hidden now: the arm drops, the episode goes on)
    CHECK(g.OnRequest("DmF_SY_FallDown", 200).verdict == V::Verdict::refuse);
    CHECK_FALSE(g.TakeRefused(1));   // (one hand-over per episode)
    g.SetGone(1, 300);
    CHECK(g.OnRequest("DmF_SY_FallDown", 799).verdict == V::Verdict::refuse);
    CHECK_FALSE(g.TakeLetThrough());
    CHECK(g.OnRequest("DmF_SY_FallDown", 800).verdict == V::Verdict::let_through);
    CHECK(g.TakeLetThrough());
    CHECK_FALSE(g.TakeLetThrough());
    g.EndEpisode(2);   // (not its episode: kept)
    CHECK(g.EpisodeSeat() == 1);
    g.EndEpisode(1);
    CHECK(g.EpisodeSeat() == 0);
    g.Publish({true, 1, true});
    CHECK(g.OnRequest("DmF_SY_FallDown", 5000).verdict == V::Verdict::pass);   // (shut 10 s after the let-through)
    CHECK(g.OnRequest("DmF_SY_FallDown", 10800).verdict == V::Verdict::refuse);
    CHECK(g.TakeRefused(1));
}

TEST_CASE("local void-out: the gate names the asker from the link words, a second seat hides on its own, idle clears all") {
    constexpr std::uint64_t kA1 = 0x5400000, kA2 = 0x5000000, kA3 = 0x5100000;
    V::Gate g;
    g.Publish({false, 0, true, true, 1});
    g.SetActors(kA1, {kA2, 0, 0});
    V::Links l{};
    l[1] = kA1;
    V::Decision d = g.OnRequest("DmF_SY_FallDown", l, 100);
    CHECK(d.verdict == V::Verdict::pass);
    CHECK(d.asker == 0);
    CHECK(g.EpisodeSeat() == 0);
    l = {};
    CHECK(g.OnRequest("DmF_SY_FallDown", l, 110).verdict == V::Verdict::pass);   // (nobody named, a tie: the game's)
    CHECK_FALSE(g.TakeRefused(1));
    l[2] = kA2;
    d = g.OnRequest("DmF_SY_FallDown", l, 120);
    CHECK(d.verdict == V::Verdict::refuse);
    CHECK(d.seat == 1);
    CHECK(d.asker == 1);
    CHECK(g.EpisodeSeat() == 1);
    CHECK(g.TakeRefused(1));
    g.EndEpisode(1);
    // Two extra players: seat 1's episode is open, seat 3 (index 2) named: its own hide, the episode stays seat 1's.
    g.Publish({false, 0, true, true, 7});
    g.SetActors(kA1, {kA2, 0, kA3});
    l = {};
    l[0] = kA2;
    CHECK(g.OnRequest("DmF_SY_FallDown", l, 200).verdict == V::Verdict::refuse);
    CHECK(g.TakeRefused(1));
    l[0] = kA3;
    d = g.OnRequest("DmF_SY_GameOver", l, 210);
    CHECK(d.verdict == V::Verdict::refuse);
    CHECK(d.seat == 3);
    CHECK(g.TakeRefused(3));
    CHECK(g.EpisodeSeat() == 1);
    // The moments step did not run (the title, a load): nothing armed, no episode, a named asker passes too.
    g.Idle();
    CHECK(g.EpisodeSeat() == 0);
    l[0] = kA2;
    CHECK(g.OnRequest("DmF_SY_FallDown", l, 300).verdict == V::Verdict::pass);
    CHECK_FALSE(g.TakeRefused(1));
    g.Note("DmF_SY_FallDown", true, {}, l, 300);   // (idle: the probe is off with the split)
    V::Seen s;
    CHECK_FALSE(g.PopSeen(s));
}

TEST_CASE("local void-out: the probe keeps only the split's requests, with what the gate did") {
    V::Gate g;
    g.Note("Dm_SY_Treasurebox", true, {}, 10);   // (not split: not kept)
    V::Seen s;
    CHECK_FALSE(g.PopSeen(s));
    g.SetSplit(true);
    g.Note("DmF_SY_FallDown", false, {V::Verdict::refuse, 1}, 20);
    REQUIRE(g.PopSeen(s));
    CHECK(std::string(s.name) == "DmF_SY_FallDown");
    CHECK_FALSE(s.taken);
    CHECK(s.at_ms == 20);
    const std::string t = V::SeenText(s, 114.5f, 0.0f, 12, 115.07f, 0.25f, V::Arm{true, 1, true});
    CHECK(t.find("event 'DmF_SY_FallDown' (void-out): refused for player 2") != std::string::npos);
    CHECK(t.find("asker not named by the request's link [link 0 0 0 0 0 0]") != std::string::npos);
    CHECK(t.find("player 1 y 114.50 fell 0.00 m in 1.5 s, life 12") != std::string::npos);
    CHECK(t.find("player 2 y 115.07 fell 0.25 m") != std::string::npos);
    CHECK(t.find("gate armed for player 2") != std::string::npos);
    s.verdict = 0, s.taken = true;
    CHECK(V::SeenText(s, std::nullopt, 0.0f, std::nullopt, std::nullopt, 0.0f, {}).find(
              ": taken; asker not named by the request's link [link 0 0 0 0 0 0]; player 1 y ? fell 0.00 m in 1.5 s, "
              "life ?; player 2 y ? fell 0.00 m; gate shut") !=
          std::string::npos);
    const std::string longer(200, 'x');
    g.Note(longer, true, {}, 30);
    REQUIRE(g.PopSeen(s));
    CHECK(std::string(s.name).size() == sizeof s.name - 1);
    for (int i = 0; i < 40; i++) g.Note("Dm_SY_Get", true, {}, i);   // (a full ring drops, never blocks)
    int n = 0;
    while (g.PopSeen(s)) n++;
    CHECK(n == 32);
    // The key lines have their own ring: 40 doors and talks never crowd out a void-out (review round 1, blocker 2).
    for (int i = 0; i < 40; i++) g.Note("Dm_SY_Get", true, {}, i);
    V::Links l{};
    l[0] = 0x5000000;
    g.Note("DmF_SY_FallDown", false, {V::Verdict::refuse, 1, 1}, l, 50);
    g.Note("Dm_SY_Treasurebox", false, {V::Verdict::let_through, 0, V::kNobody}, 51);
    REQUIRE(g.PopSeen(s));   // (the key ring first)
    CHECK(std::string(s.name) == "DmF_SY_FallDown");
    CHECK(V::Key(s));
    const std::string named = V::SeenText(s, 1.0f, 0.0f, 12, 2.0f, 0.0f, V::Arm{false, 0, true, true, 1});
    CHECK(named.find("refused for player 2 (her own void-out); asked by player 2 (its Player is in the request's link) "
                     "[link 5000000 0 0 0 0 0]") != std::string::npos);
    CHECK(named.find("gate open to a named asker only") != std::string::npos);
    REQUIRE(g.PopSeen(s));
    CHECK(std::string(s.name) == "Dm_SY_Treasurebox");
    CHECK(V::Key(s));
    s.asker = 0;
    CHECK(V::AskerText(s) == "asked by player 1 (its Player is in the request's link)");   // (no words: not a void-out)
    n = 0;
    while (g.PopSeen(s)) n++;
    CHECK(n == 32);
}

TEST_CASE("local void-out: a refused player hides until its Player is gone, then is made again, or given up after 10 s") {
    V::Seat seat;
    V::Seat::In in;
    in.on = true;
    in.actor = 0x5000;
    in.now_ms = 0;
    CHECK_FALSE(seat.Step(in).hidden);
    in.refused = true;
    V::Seat::Out o = seat.Step(in);
    CHECK(o.began);
    CHECK(o.hidden);
    CHECK(seat.Now() == V::Seat::Phase::out);
    in.refused = false;
    in.now_ms = 100;
    o = seat.Step(in);
    CHECK(o.hidden);
    CHECK_FALSE(o.began);
    CHECK(o.gone_since_ms == 0);
    in.actor = 0, in.now_ms = 300;   // (the Director deleted it)
    o = seat.Step(in);
    CHECK(o.hidden);
    CHECK(o.gone_since_ms == 300);
    in.now_ms = 999;
    CHECK(seat.Step(in).hidden);
    in.now_ms = 1000;   // (1 s since it went out, seen gone: made again)
    o = seat.Step(in);
    CHECK_FALSE(o.hidden);
    CHECK(seat.Now() == V::Seat::Phase::back);
    in.now_ms = 1500;
    o = seat.Step(in);
    CHECK_FALSE(o.arrive);
    CHECK_FALSE(o.ended);
    in.actor = 0x6000, in.now_ms = 1600;
    o = seat.Step(in);
    CHECK(o.arrive);
    CHECK(o.ended);
    CHECK(seat.Now() == V::Seat::Phase::up);
    // Never seen gone: made again after 6 s; never made: given up 10 s later.
    in.refused = true, in.now_ms = 2000;
    CHECK(seat.Step(in).began);
    in.refused = false, in.now_ms = 7999;
    CHECK(seat.Step(in).hidden);
    in.now_ms = 8000;
    CHECK_FALSE(seat.Step(in).hidden);
    in.actor = 0, in.now_ms = 17999;
    CHECK_FALSE(seat.Step(in).gave_up);
    in.now_ms = 18000;
    o = seat.Step(in);
    CHECK(o.gave_up);
    CHECK(o.ended);
    // Switched off (or the split ends) mid-episode: over at once, nothing hidden.
    in.refused = true, in.actor = 0x6000;
    CHECK(seat.Step(in).hidden);
    in.on = false;
    o = seat.Step(in);
    CHECK(o.ended);
    CHECK_FALSE(o.hidden);
    in.refused = false;
    CHECK_FALSE(seat.Step(in).ended);
    in.refused = true;   // (a refusal handed over while off: the gate's episode is closed at once, review round 1)
    CHECK(seat.Step(in).ended);
    CHECK(seat.Now() == V::Seat::Phase::up);
}

TEST_CASE("local void-out: back only as a new Player, never the old one still lying where it fell") {
    V::Seat seat;
    V::Seat::In in;
    in.on = true, in.actor = 0x5000, in.now_ms = 0, in.refused = true;
    CHECK(seat.Step(in).began);
    in.refused = false, in.now_ms = 6000;   // (never deleted: the 6 s wait ends, out of the hide)
    CHECK_FALSE(seat.Step(in).hidden);
    CHECK(seat.Now() == V::Seat::Phase::back);
    in.now_ms = 7000;   // (the same Player still there: not "back")
    V::Seat::Out o = seat.Step(in);
    CHECK_FALSE(o.arrive);
    in.now_ms = 16000;
    o = seat.Step(in);
    CHECK(o.gave_up);
    CHECK(o.stale);
    CHECK(o.ended);
    CHECK_FALSE(o.arrive);
    // Another actor: back at once.
    in.refused = true, in.now_ms = 20000;
    CHECK(seat.Step(in).began);
    in.refused = false, in.now_ms = 26000;
    seat.Step(in);
    in.actor = 0x7000, in.now_ms = 26100;
    o = seat.Step(in);
    CHECK(o.arrive);
    CHECK_FALSE(o.stale);
    // Deleted and made again at the same address: seen gone first, so it counts.
    in.refused = true, in.now_ms = 30000;
    CHECK(seat.Step(in).began);
    in.refused = false, in.actor = 0, in.now_ms = 30100;
    seat.Step(in);
    in.now_ms = 31100;
    seat.Step(in);
    in.actor = 0x7000, in.now_ms = 31200;
    CHECK(seat.Step(in).arrive);
}

// ---- The wiring in CoopLocalGame::Game -------------------------------------------------------------------------

namespace {

struct Mem {
    std::map<std::uint64_t, std::uint8_t> bytes;
    void Put(std::uint64_t a, const void* in, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) bytes[a + i] = static_cast<const std::uint8_t*>(in)[i];
    }
    template <class T> void Set(std::uint64_t a, T v) { Put(a, &v, sizeof v); }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = bytes.find(a + i);
            if (it == bytes.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    }
    void Actor(std::uint64_t actor, std::uint64_t component, std::int32_t life, std::int32_t most) {
        namespace a = CoopLocalMoments::addr;
        const std::uint64_t table = actor + 0x10000, entry = component + 0x20000, max = component + 0x30000;
        Set<std::uint64_t>(actor + a::kActorComponents, table);
        Set<std::uint64_t>(table + a::kComponentLife, component);
        Set<std::uint64_t>(component + a::kLifeValue, entry);
        Set<std::uint64_t>(component + a::kLifeMax, max);
        Set<std::int32_t>(entry + a::kEntryValue, life);
        Set<std::int32_t>(max + a::kEntryValue, most);
    }
};

constexpr std::uint64_t kBase = 0x80020000;
constexpr std::uint64_t kRendererAt = 0x9000000, kArray = 0x9100000, kLayer = 0x9200000, kProjection = 0x9300000;
constexpr std::uint64_t kP2 = 0x5000000, kP2Life = 0x6000000;
constexpr std::uint64_t kP1 = 0x5400000, kP1Life = 0x6400000;

struct World {
    Mem m;
    std::vector<CoopLocalGame::Pad> pads{{1, 12, "Pad B", 0}};
    std::vector<CoopPuppet::Director::SlotView> slots;
    std::vector<std::string> log;
    CoopLocalGame::Deps::GameNow now{false, "KokiriForest_Adult", kP1};

    World() {
        m.Set<std::uint64_t>(kBase + CoopLocalView::kRenderer, kRendererAt);
        m.Set<std::uint32_t>(kRendererAt + CoopLocalView::kLayerCount, 32);
        m.Set<std::uint64_t>(kRendererAt + CoopLocalView::kLayerArray, kArray);
        m.Set<std::uint64_t>(kArray, kLayer);
        m.Set(kLayer + CoopLocalView::kLayerRect, CoopLocalView::Rect{0, 0, 1280, 720});
        m.Set<std::uint64_t>(kLayer + CoopLocalView::kLayerProjection, kProjection);
        m.Set<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty, 0);
        m.Set<float>(kProjection + CoopLocalView::kProjectionRatio, 1280.0f / 720.0f);
        m.Actor(kP2, kP2Life, 12, 12);
        m.Actor(kP1, kP1Life, 12, 12);
        P2At(115.0f);
    }
    void P2At(float y) {
        const std::array<float, 3> at{-132.4f, y, -38.7f};
        m.Put(kP2 + CoopNativePlayer::addr::kActorPosition, at.data(), sizeof at);
    }
    CoopLocalGame::Deps Deps() {
        CoopLocalGame::Deps d;
        d.pads = [this] { return pads; };
        d.take = [this](int slot, std::uint32_t serial, int npad) {
            for (auto& p : pads)
                if (p.slot == slot && p.serial == serial) return p.npad = npad, true;
            return false;
        };
        d.wraps = [] { return true; };
        d.slots = [this] { return slots; };
        d.main_base = [] { return kBase; };
        d.read = [this](std::uint64_t a, void* out, std::size_t n) { return m.Read(a, out, n); };
        d.write = [this](std::uint64_t a, const void* in, std::size_t n) {
            std::vector<std::uint8_t> old(n);
            if (!m.Read(a, old.data(), n)) return false;
            m.Put(a, in, n);
            return true;
        };
        d.log = [this](const std::string& line) { log.push_back(line); };
        d.game_now = [this] { return now; };
        return d;
    }
    void Live(std::uint64_t actor) {
        slots.clear();
        if (actor == 0) return;
        CoopPuppet::Director::SlotView s;
        s.number = CoopLocalGame::LocalNumber(1);
        s.phase = CoopPuppet::Phase::live;
        s.actor = actor;
        slots.push_back(s);
    }
    bool Said(const std::string& part) const {
        for (const std::string& l : log)
            if (l.find(part) != std::string::npos) return true;
        return false;
    }
};

CoopLocalGame::Facts P1At(float y) {
    CoopLocalGame::Facts f;
    f.game = true;
    f.position = CoopPuppet::Vec3{-121.0f, y, -36.7f};
    return f;
}

CoopLocal::Status Players(int n) {
    CoopLocal::Status s;
    s.state = CoopLocal::State::On;
    s.players = n;
    if (n >= 2) s.seat[1].device = 1;
    return s;
}

std::size_t Targets(const CoopLocalGame::Game& game) {
    CoopPuppet::Input input;
    game.AddTargets(input);
    return input.targets.size();
}

}  // namespace

TEST_CASE("local void-out game: player 2's void-out is refused and she alone hides, player 1's own fall shuts the gate") {
    V::Gate& gate = V::TheGate();
    gate.EndEpisode(1);
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(P1At(114.5f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(Players(2));
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(P1At(114.5f));
    REQUIRE(game.SplitNow());
    REQUIRE(Targets(game) == 1);
    // Both standing (saa7's no-drop case) and nobody named: the game's own, never refused on a tie (review round 1).
    CHECK(gate.OnRequest("DmF_SY_FallDown", V::NowMs()).verdict == V::Verdict::pass);
    CHECK_FALSE(gate.TakeRefused(1));
    // Player 1's Player in the request's link: its own, passes.
    V::Links mine{};
    mine[0] = kP1;
    CHECK(gate.OnRequest("DmF_SY_FallDown", mine, V::NowMs()).verdict == V::Verdict::pass);
    // Her Player in the link: refused with no drop at all, logged by the probe, player 2 hides.
    V::Links hers{};
    hers[1] = kP2;
    const V::Decision d = gate.OnRequest("DmF_SY_FallDown", hers, V::NowMs());
    CHECK(d.verdict == V::Verdict::refuse);
    CHECK(d.seat == 1);
    gate.Note("DmF_SY_FallDown", false, d, hers, V::NowMs());
    game.See(P1At(114.5f));
    CHECK(Targets(game) == 0);
    CHECK_FALSE(game.SplitNow());   // (a hidden extra player: whole, as for a respawn)
    CHECK(w.Said("player 2 fell out of the world (its own void-out)"));
    CHECK(w.Said("void-out probe: the game asked for event 'DmF_SY_FallDown' (void-out): refused for player 2"));
    CHECK(w.Said("asked by player 2 (its Player is in the request's link) [link 0 5000000 0 0 0 0]"));
    // Her Player gone: player 1's own named request passes at once, even in her episode.
    w.Live(0);
    game.See(P1At(114.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", mine, V::NowMs()).verdict == V::Verdict::pass);
    // Nobody named, in her episode: the valve (refused under 0.5 s gone, then let through).
    CHECK(gate.OnRequest("DmF_SY_FallDown", V::NowMs()).verdict == V::Verdict::refuse);   // (gone < 0.5 s)
    CHECK(gate.OnRequest("DmF_SY_FallDown", V::NowMs() + 600).verdict == V::Verdict::let_through);
    game.See(P1At(114.5f));
    CHECK(w.Said("it was player 1's own, let through"));
    gate.EndEpisode(1);
}

TEST_CASE("local void-out game: not split, switched to one player, or player 1 falling: every request is the game's own") {
    V::Gate& gate = V::TheGate();
    gate.EndEpisode(1);
    const std::int64_t later = V::NowMs() + 20000;   // (past any cooldown an earlier case left)
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(P1At(114.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);   // (no seat: single player)
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(Players(2));
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(P1At(114.5f));
    REQUIRE(game.SplitNow());
    // Player 1 drops 3 m: maybe its own fall, the gate shuts.
    game.See(P1At(111.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);
    CHECK_FALSE(gate.TakeRefused(1));
    for (int i = 0; i < 3; i++) game.See(P1At(111.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);   // (still within 1.5 s of the drop)
    // An event plays (a cutscene): shut too.
    w.m.Set<std::uint64_t>(kBase + 0x4e94840, 0x7000000);   // (the event manager; an event at +104)
    w.m.Set<std::uint64_t>(0x7000000 + 104, 1);
    game.See(P1At(111.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);
    w.m.Set<std::uint64_t>(0x7000000 + 104, 0);
    // Player 1 down (life 0): its game over is its own.
    w.m.Set<std::int32_t>(kP1Life + 0x20000 + 8, 0);
    game.See(P1At(111.5f));
    CHECK(gate.OnRequest("DmF_SY_GameOver", later).verdict == V::Verdict::pass);
    // Back to one player: shut.
    w.m.Set<std::int32_t>(kP1Life + 0x20000 + 8, 12);
    game.Apply(Players(1));
    game.See(P1At(111.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);
    CHECK_FALSE(gate.TakeRefused(1));
}

TEST_CASE("local void-out game: with nobody named the heights refuse only a clear fall of hers, and nothing stays armed") {
    V::Gate& gate = V::TheGate();
    gate.EndEpisode(1);
    const std::int64_t later = V::NowMs() + 40000;   // (past any cooldown an earlier case left)
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(P1At(114.5f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(Players(2));
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(P1At(114.5f));
    REQUIRE(game.SplitNow());
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);   // (a tie)
    w.P2At(113.5f);   // (1.5 m: not a fall)
    game.See(P1At(114.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);
    w.P2At(112.0f);   // (3 m down: a clear fall of hers)
    game.See(P1At(114.5f));
    // ... but player 1 named still passes.
    V::Links mine{};
    mine[4] = kP1;
    CHECK(gate.OnRequest("DmF_SY_FallDown", mine, later).verdict == V::Verdict::pass);
    // The title or a load with the moments not stepping: the arm drops at once (no stale arm, review round 1).
    {
        CoopLocalGame::Facts none;
        game.See(none);
        CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);
        CHECK_FALSE(gate.TakeRefused(1));
    }
    game.See(P1At(114.5f));
    w.P2At(115.0f);
    game.See(P1At(114.5f));
    w.P2At(112.0f);
    game.See(P1At(114.5f));
    const V::Decision d = gate.OnRequest("DmF_SY_FallDown", later);
    CHECK(d.verdict == V::Verdict::refuse);
    CHECK(d.seat == 1);
    CHECK(d.asker == V::kNobody);
    game.See(P1At(114.5f));
    CHECK(w.Said("player 2 fell out of the world (its own void-out)"));
    CHECK(Targets(game) == 0);
    gate.EndEpisode(1);
}

TEST_CASE("local void-out game: the probe's void-out and scene-load lines are never cut by the 300 other lines") {
    V::Gate& gate = V::TheGate();
    gate.EndEpisode(1);
    World w;
    CoopLocalGame::Game game(w.Deps());
    game.See(P1At(114.5f));
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(Players(2));
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(P1At(114.5f));
    REQUIRE(game.SplitNow());
    for (int f = 0; f < 20; f++) {   // (320 doors and talks: past the 300 cap)
        for (int i = 0; i < 16; i++) gate.Note("Dm_SY_Get", true, {}, V::NowMs());
        game.See(P1At(114.5f));
    }
    std::size_t others = 0;
    for (const std::string& l : w.log) others += l.find("event 'Dm_SY_Get'") != std::string::npos;
    CHECK(others == 300);
    CHECK(w.Said("void-out probe: 300 other event lines said, later ones are not logged"));   // (said, review round 2)
    gate.Note("DmF_SY_FallDown", true, {}, V::NowMs());
    game.See(P1At(114.5f));
    CHECK(w.Said("void-out probe: the game asked for event 'DmF_SY_FallDown' (void-out): taken; asker not named"));
    w.now.loading = true;
    game.See(P1At(114.5f));
    CHECK(w.Said("void-out probe: a scene load began; the last event the game asked for while split: 'DmF_SY_FallDown'"));
}

// ---- The probe's log: complete, or it says that it is not (review round 2) -----------------------------------------

namespace {

V::Seen Line(const char* name, V::Verdict verdict, int seat, int asker, std::int64_t at_ms, std::uint32_t episode = 0,
             bool taken = false, std::uint64_t link0 = 0) {
    V::Seen s;
    std::snprintf(s.name, sizeof s.name, "%s", name);
    s.taken = taken;
    s.verdict = static_cast<std::uint8_t>(verdict);
    s.seat = static_cast<std::uint8_t>(seat);
    s.asker = static_cast<std::int8_t>(asker);
    s.links[0] = link0;
    s.at_ms = at_ms;
    s.episode = episode;
    return s;
}
V::Seen Hers(std::int64_t at_ms, std::uint32_t episode) {
    return Line("DmF_SY_FallDown", V::Verdict::refuse, 1, 1, at_ms, episode, false, 0x5000000);
}
V::Seen His(std::int64_t at_ms, std::uint32_t episode = 0) {
    return Line("DmF_SY_FallDown", V::Verdict::pass, 0, 0, at_ms, episode, true, 0x5400000);
}
std::size_t Count(const std::vector<std::string>& log, const std::string& part) {
    std::size_t n = 0;
    for (const std::string& l : log) n += l.find(part) != std::string::npos;
    return n;
}
// The gate is one for the process: nothing of an earlier case is left in it (fix round 3: its cooldown too, so the
// cases pass in any order).
void Fresh(V::Gate& gate) {
    gate.Reset();
    gate.Idle();
    for (int k = 1; k <= V::kMostExtra; k++) gate.EndEpisode(k), gate.TakeRefused(k);
    gate.TakeLetThrough();
    gate.TakeKeyLost();
    V::Seen s;
    while (gate.PopSeen(s)) {
    }
}

}  // namespace

TEST_CASE("local void-out log: 150 refusals in one episode are one line and one count, player 1's own line still shows") {
    V::ProbeLog log;
    CHECK_FALSE(log.Pending());
    int said = 0;
    for (int i = 0; i < 150; i++) {   // (the game asks again every frame after a refusal: the unknown of review round 2)
        const std::int64_t at = 1000 + i * 16;
        const V::ProbeLog::Out o = log.Add(Hers(at, 7));
        said += o.say ? 1 : 0;
        CHECK(o.before.empty());
        CHECK(o.after.empty());
        if (i == 0) {
            CHECK(o.say);
            CHECK(o.id == 1);
        }
        if (i == 75) {   // (player 1's own void-out in the middle of her storm: never folded into hers)
            const V::ProbeLog::Out p = log.Add(His(at, 7));
            CHECK(p.say);
            CHECK(p.id == 2);
        }
        CHECK(log.Step(at, 7, 0, false).empty());
    }
    CHECK(said == 1);
    CHECK(log.Folded() == 149);
    CHECK(log.Said(V::Lane::key) == 2);   // (2 of the 100: the storm cost one line, not 150)
    CHECK(log.Pending());
    const std::int64_t last = 1000 + 149 * 16;
    // (the episode over, but under 2 s since her last one: hers is kept. Player 1's line, asked once 2.7 s ago, is
    // closed in so many words: it had no repeats; fix round 3)
    const std::vector<std::string> quiet = log.Step(last + 1500, 0, 0, false);
    REQUIRE(quiet.size() == 1);
    CHECK(quiet[0] == "void-out probe: line 2 closed: no repeats (a later request makes a new line)");
    CHECK(log.Step(last + 9000, 7, 0, false).empty());   // (2 s passed, but its episode is still open)
    const std::vector<std::string> lines = log.Step(last + 9000, 0, 0, false);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "void-out probe: line 1 repeated 149 times, the last 9000 ms ago, over 2384 ms (counted, not logged "
                      "one by one): event 'DmF_SY_FallDown' (void-out): refused for player 2 (her own void-out); asked by "
                      "player 2 (its Player is in the request's link) [link 5000000 0 0 0 0 0]");
    CHECK_FALSE(log.Pending());
    CHECK(log.Step(last + 20000, 0, 0, false).empty());   // (said once)
    // A new fall of hers later is a new line, with a new number.
    const V::ProbeLog::Out again = log.Add(Hers(last + 30000, 8));
    CHECK(again.say);
    CHECK(again.id == 3);
}

TEST_CASE("local void-out log: a repeat is the same line in the same episode or within 2 s, anything else is said") {
    V::ProbeLog log;
    CHECK(log.Add(His(1000)).say);
    CHECK_FALSE(log.Add(His(3000)).say);    // (2 s after the last one: a repeat)
    CHECK_FALSE(log.Add(His(5000)).say);    // (2 s after the last COUNTED one)
    const V::ProbeLog::Out late = log.Add(His(7001));   // (2001 ms: a new line; the old count is said by Step)
    CHECK(late.say);
    CHECK(late.id == 2);
    std::vector<std::string> lines = log.Step(7002, 0, 0, false);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("line 1 repeated 2 times, the last 2002 ms ago, over 4000 ms") != std::string::npos);
    CHECK(lines[0].find(": taken; asked by player 1 (its Player is in the request's link) [link 5400000 0 0 0 0 0]") !=
          std::string::npos);
    // The same episode: a repeat however long after.
    CHECK(log.Add(Hers(10000, 3)).say);
    CHECK_FALSE(log.Add(Hers(15000, 3)).say);
    CHECK(log.Add(Hers(20000, 4)).say);     // (another episode, 5 s later: a new line)
    CHECK(log.Add(Hers(30000, 0)).say);     // (no episode, 10 s later: a new line)
    // Each part of the line makes another line: the name, taken, the verdict, the seat, the asker. (A link word does
    // not: see the case on link words below.)
    V::ProbeLog each;
    const V::Seen base = Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, 100);
    CHECK(each.Add(base).say);
    CHECK_FALSE(each.Add(base).say);
    V::Seen s = base;
    std::snprintf(s.name, sizeof s.name, "%s", "DmF_SY_GameOver");
    CHECK(each.Add(s).say);
    s = base, s.taken = true;
    CHECK(each.Add(s).say);
    s = base, s.verdict = static_cast<std::uint8_t>(V::Verdict::refuse), s.seat = 1;
    CHECK(each.Add(s).say);
    s.seat = 2;
    CHECK(each.Add(s).say);
    s = base, s.asker = 0;
    CHECK(each.Add(s).say);
    CHECK(V::SameLine(base, base));
    s = base, s.at_ms = 999, s.episode = 9, s.links[5] = 1;   // (the time, the episode, the link words: not the line)
    CHECK(V::SameLine(base, s));
    // A single repeat reads "1 time".
    V::ProbeLog one;
    one.Add(His(0));
    one.Add(His(10));
    lines = one.Step(10, 0, 0, true);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("line 1 repeated 1 time, the last 0 ms ago, over 10 ms") != std::string::npos);
}

TEST_CASE("local void-out log: link words that change with every ask still fold, counted apart and the last ones said") {
    // (the request is new for each ask and its link members are string objects: a word may be a new heap address each
    // time; a match on the words would fold nothing and the storm would fill the 100 lines again)
    V::ProbeLog log;
    int said = 0;
    for (int i = 0; i < 150; i++) {
        V::Seen s = Hers(1000 + i * 16, 9);
        s.links[3] = 0x9000000 + static_cast<std::uint64_t>(i) * 0x40;   // (a fresh word each ask)
        said += log.Add(s).say ? 1 : 0;
    }
    CHECK(said == 1);
    CHECK(log.Said(V::Lane::key) == 1);
    CHECK(log.Folded() == 149);
    const std::vector<std::string> lines = log.Step(10000, 0, 0, true);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("line 1 repeated 149 times") == std::string("void-out probe: ").size());
    CHECK(lines[0].find("asked by player 2 (its Player is in the request's link) [link 5000000 0 0 9000000 0 0]; 149 of "
                        "them with other link words, the last [link 5000000 0 0 9002540 0 0]") != std::string::npos);
    // Repeats with the same words as the said line: no "other link words" part.
    V::ProbeLog same;
    same.Add(Hers(0, 2));
    same.Add(Hers(16, 2));
    const std::vector<std::string> one = same.Step(100, 0, 0, true);
    REQUIRE(one.size() == 1);
    CHECK(one[0].find("other link words") == std::string::npos);
    // Some same, some other: only the others are counted apart.
    V::ProbeLog mixed;
    mixed.Add(Hers(0, 2));
    V::Seen o = Hers(16, 2);
    o.links[4] = 0x77;
    mixed.Add(o);
    mixed.Add(Hers(32, 2));
    const std::vector<std::string> two = mixed.Step(100, 0, 0, true);
    REQUIRE(two.size() == 1);
    CHECK(two[0].find("repeated 2 times") != std::string::npos);
    CHECK(two[0].find("; 1 of them with other link words, the last [link 5000000 0 0 0 77 0]") != std::string::npos);
}

TEST_CASE("local void-out log: two lines taking turns are both folded, a fifth line makes room and says the count first") {
    V::ProbeLog log;
    int said = 0;
    for (int i = 0; i < 100; i++) {   // (her void-out and her game over asked in turns: never 100 lines)
        said += log.Add(Hers(1000 + i * 16, 5)).say ? 1 : 0;
        said += log.Add(Line("DmF_SY_GameOver", V::Verdict::refuse, 1, 1, 1000 + i * 16, 5, false, 0x5000000)).say ? 1 : 0;
    }
    CHECK(said == 2);
    CHECK(log.Folded() == 198);
    // Three more different lines fill the four places, a sixth makes room: the one quiet the longest goes.
    CHECK(log.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, 2600, 5, true)).say);
    CHECK(log.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, 2601, 5, false)).before.empty());
    log.Add(Hers(2700, 5));   // (hers again: now the game-over line is the quiet one)
    const V::ProbeLog::Out o = log.Add(Line("DmF_SY_GameOver", V::Verdict::pass, 0, V::kNobody, 2800, 5, true));
    CHECK(o.say);
    REQUIRE(o.before.size() == 1);
    CHECK(o.before[0].find("line 2 repeated 99 times") != std::string::npos);
    CHECK(o.before[0].find("event 'DmF_SY_GameOver' (game over): refused for player 2") != std::string::npos);
    // The split ends (or the step idles): every count is said at once, each once; the lines with no repeats are closed
    // (fix round 3), each once.
    const std::vector<std::string> lines = log.Step(2900, 5, 0, true);
    REQUIRE(lines.size() == 4);
    CHECK(Count(lines, "line 1 repeated 100 times, the last 200 ms ago") == 1);
    CHECK(Count(lines, "void-out probe: line 3 closed: no repeats") == 1);
    CHECK(Count(lines, "void-out probe: line 4 closed: no repeats") == 1);
    CHECK(Count(lines, "void-out probe: line 5 closed: no repeats") == 1);
    CHECK_FALSE(log.Pending());
    CHECK(log.Step(2901, 0, 0, true).empty());
}

TEST_CASE("local void-out log: each lane has its own cap and says once when it is reached, nothing is cut silently") {
    V::ProbeLog log;
    // 100 void-out lines 5 s apart (no episode: none is a repeat): the 100th comes with the cap line, the 101st is not.
    for (int i = 1; i <= 99; i++) {
        const V::ProbeLog::Out o = log.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, i * 5000, 0, true, 0x100 + i));
        CHECK(o.say);
        CHECK(o.id == i);
        CHECK(o.after.empty());
    }
    V::ProbeLog::Out o = log.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, 500000, 0, true, 0x200));
    CHECK(o.say);
    REQUIRE(o.after.size() == 1);
    CHECK(o.after[0] == "void-out probe: 100 void-out lines said, later ones are not logged");
    o = log.Add(His(600000));
    CHECK_FALSE(o.say);   // (the line E-B086c would look for: gone, and the cap line above says so)
    CHECK(o.after.empty());
    CHECK(o.before.empty());
    CHECK(log.Said(V::Lane::key) == 100);
    // A repeat of a line still held is counted, cap or not.
    CHECK_FALSE(log.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, 500100, 0, true, 0x200)).say);
    const std::vector<std::string> lines = log.Step(500100, 0, 0, true);
    REQUIRE(lines.size() == 4);   // (line 100's count, and lines 97 to 99 closed: fix round 3)
    CHECK(Count(lines, "line 100 repeated 1 time") == 1);
    CHECK(Count(lines, "closed: no repeats") == 3);
    CHECK(Count(lines, "void-out probe: line 97 closed") == 1);
    CHECK(Count(lines, "void-out probe: line 99 closed") == 1);
    // The send-back events have their own 60, the other events their own 300 (no number, never folded).
    for (int i = 1; i <= 60; i++) {
        o = log.Add(Line("OutOfNoEscapeArea", V::Verdict::pass, 0, V::kNobody, 700000 + i * 5000, 0, true));
        CHECK(o.say);
        CHECK(o.id == 100 + i);
        CHECK(o.after.size() == (i == 60 ? 1u : 0u));
    }
    CHECK(o.after[0] == "void-out probe: 60 send-back event lines said, later ones are not logged");
    CHECK_FALSE(log.Add(Line("OutOfNoEscapeArea", V::Verdict::pass, 0, V::kNobody, 2000000, 0, true)).say);
    for (int i = 1; i <= 300; i++) {
        o = log.Add(Line("Dm_SY_Get", V::Verdict::pass, 0, V::kNobody, 10, 0, true));   // (the same line each time)
        CHECK(o.say);
        CHECK(o.id == 0);
        CHECK(o.after.size() == (i == 300 ? 1u : 0u));
    }
    CHECK(o.after[0] == "void-out probe: 300 other event lines said, later ones are not logged");
    CHECK_FALSE(log.Add(Line("Dm_SY_Get", V::Verdict::pass, 0, V::kNobody, 10, 0, true)).say);
    CHECK(log.Said(V::Lane::watch) == 60);
    CHECK(log.Said(V::Lane::other) == 300);
    // The scene-load line: 200, the cap line with the last.
    for (int i = 1; i <= 200; i++) {
        o = log.Load();
        CHECK(o.say);
        CHECK(o.after.size() == (i == 200 ? 1u : 0u));
    }
    CHECK(o.after[0] == "void-out probe: 200 scene-load lines said, later ones are not logged");
    CHECK_FALSE(log.Load().say);
    CHECK(log.Loads() == 200);
}

TEST_CASE("local void-out log: requests the ring had no room for are counted and said, at most one line in 2 s") {
    V::ProbeLog log;
    CHECK(log.Step(1000, 0, 0, false).empty());
    std::vector<std::string> lines = log.Step(1016, 0, 86, false);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "void-out probe: 86 void-out or send-back requests were lost (the probe's ring was full): the log is "
                      "not complete here");
    CHECK(log.Step(1032, 0, 3, false).empty());   // (within 2 s: counted on)
    CHECK(log.Pending());
    CHECK(log.Step(3015, 0, 2, false).empty());
    lines = log.Step(3016, 0, 0, false);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("5 void-out or send-back requests were lost") != std::string::npos);
    CHECK_FALSE(log.Pending());
    lines = log.Step(3017, 0, 1, true);   // (the split ends: said at once)
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("1 void-out or send-back request was lost") != std::string::npos);
    // The gate counts what its ring refuses: 64 kept of 70, 6 lost, the other events' ring is its own.
    V::Gate g;
    g.SetSplit(true);
    for (int i = 0; i < 70; i++) g.Note("DmF_SY_FallDown", true, {}, i);
    for (int i = 0; i < 40; i++) g.Note("Dm_SY_Get", true, {}, i);
    CHECK(g.TakeKeyLost() == 6);
    CHECK(g.TakeKeyLost() == 0);
    V::Seen s;
    int key = 0, other = 0;
    while (g.PopSeen(s)) (V::Key(s) ? key : other)++;
    CHECK(key == 64);
    CHECK(other == 32);
}

TEST_CASE("local void-out log: the gate numbers its episodes and notes the open one with each request") {
    V::Gate g;
    g.SetSplit(true);
    CHECK(g.EpisodeNo() == 0);
    g.Note("DmF_SY_FallDown", true, {}, 10);
    V::Seen s;
    REQUIRE(g.PopSeen(s));
    CHECK(s.episode == 0);
    g.Publish({true, 1, true, true, 1});
    V::Decision d = g.OnRequest("DmF_SY_FallDown", 100);
    REQUIRE(d.verdict == V::Verdict::refuse);
    const std::uint32_t first = g.EpisodeNo();
    CHECK(first != 0);
    g.Note("DmF_SY_FallDown", false, d, 100);
    d = g.OnRequest("DmF_SY_FallDown", 116);   // (the same episode goes on)
    g.Note("DmF_SY_FallDown", false, d, 116);
    CHECK(g.EpisodeNo() == first);
    REQUIRE(g.PopSeen(s));
    CHECK(s.episode == first);
    REQUIRE(g.PopSeen(s));
    CHECK(s.episode == first);
    g.EndEpisode(1);
    CHECK(g.EpisodeNo() == 0);
    d = g.OnRequest("DmF_SY_FallDown", 30000);
    REQUIRE(d.verdict == V::Verdict::refuse);
    CHECK(g.EpisodeNo() == first + 1);
    g.Idle();
    CHECK(g.EpisodeNo() == 0);
}

TEST_CASE("local void-out: the gate says the split is on only while the calc thread says so, so normal co-op reads no link") {
    V::Gate g;
    CHECK_FALSE(g.Split());   // (a new gate: off, so the wrap reads no link words before the first split frame)
    g.SetSplit(true);
    CHECK(g.Split());
    g.Idle();                 // (the title, a load with the moments not stepping)
    CHECK_FALSE(g.Split());
    g.SetSplit(true);
    g.SetSplit(false);        // (one player again)
    CHECK_FALSE(g.Split());
}

TEST_CASE("local void-out log: the line said once when the split comes on tells the caps and what the gate can do") {
    V::Switches sw;
    const std::string on = V::OnText(sw, true);
    CHECK(on.find("void-out probe: on (while split: void-out requests, refusals and let-throughs 100 lines at most, "
                  "repeats counted; send-back events 60; scene loads 200; other events 300); the gate: on (a request "
                  "that names an extra player, or a clear fall of hers by the heights)") == 0);
    sw.heights = false;
    CHECK(V::OnText(sw, true).find("the gate: on for a request that names an extra player only "
                                   "(LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS=0: no heights fallback)") != std::string::npos);
    CHECK(V::OnText(sw, false).find("the gate: cannot refuse (LICHII_COOP_LOCAL_MOMENTS=0: player 1's life is not read)") !=
          std::string::npos);
    sw.on = false;
    CHECK(V::OnText(sw, true).find("the gate: off (LICHII_COOP_LOCAL_P2_VOIDOUT=0)") != std::string::npos);
    // A send-back event's line says what it is and shows its link words.
    V::Seen s = Line("OutOfNoEscapeArea", V::Verdict::pass, 0, 1, 10, 0, true, 0x5000000);
    CHECK(V::SeenText(s, 1.0f, 0.0f, 12, 2.0f, 0.0f, V::Arm{false, 0, true, true, 1})
              .find("void-out probe: the game asked for event 'OutOfNoEscapeArea' (a send-back event, never refused): "
                    "taken; asked by player 2 (its Player is in the request's link) [link 5000000 0 0 0 0 0]; player 1") == 0);
}

// ---- The log through CoopLocalGame::Game ----------------------------------------------------------------------------

namespace {

// A split game with player 2 in play, both standing.
struct Split {
    World w;
    CoopLocalGame::Game game;
    Split() : game(w.Deps()) {
        game.See(P1At(114.5f));
        CoopLocal::Seat seat;
        seat.device = 1;
        REQUIRE(game.Add(1, seat));
        game.Apply(Players(2));
        w.Live(kP2);
        for (int i = 0; i < 22; i++) game.See(P1At(114.5f));
        REQUIRE(game.SplitNow());
    }
};
const char* const kAsked = "void-out probe: the game asked for event 'DmF_SY_FallDown'";

}  // namespace

TEST_CASE("local void-out game: 150 refused requests in one episode give one line and a count, player 1's line still comes") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    Split s;
    CHECK(Count(s.w.log, "void-out probe: on (while split:") == 1);
    CHECK(Count(s.w.log, "the gate: on (a request that names an extra player, or a clear fall of hers by the heights)") == 1);
    V::Links hers{}, mine{};
    hers[1] = kP2;
    mine[0] = kP1;
    for (int i = 0; i < 150; i++) {   // (the game asks again every frame, or three times a frame, after the refusal)
        const V::Decision d = gate.OnRequest("DmF_SY_FallDown", hers, V::NowMs());
        REQUIRE(d.verdict == V::Verdict::refuse);
        gate.Note("DmF_SY_FallDown", false, d, hers, V::NowMs());
        if (i % 3 == 2) s.game.See(P1At(114.5f));
    }
    CHECK(gate.EpisodeSeat() == 1);   // (one episode all along)
    CHECK(Count(s.w.log, kAsked) == 1);
    CHECK(Count(s.w.log, "(void-out): refused for player 2 (her own void-out); asked by player 2 (its Player is in the "
                         "request's link) [link 0 5000000 0 0 0 0]") == 1);
    CHECK(Count(s.w.log, "; line 1") == 1);
    CHECK(Count(s.w.log, "repeated") == 0);   // (its episode is open: the count comes when it stops)
    // Player 1's own void-out after her storm: its line is there (what E-B086c looks for).
    const V::Decision p1 = gate.OnRequest("DmF_SY_FallDown", mine, V::NowMs());
    CHECK(p1.verdict == V::Verdict::pass);
    gate.Note("DmF_SY_FallDown", true, p1, mine, V::NowMs());
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, "(void-out): taken; asked by player 1 (its Player is in the request's link) [link 5400000 0 0 0 0 0]") == 1);
    CHECK(Count(s.w.log, "; line 2") == 1);
    CHECK(Count(s.w.log, kAsked) == 2);   // (152 requests, 2 lines of the 100)
    CHECK(Count(s.w.log, "later ones are not logged") == 0);
    CHECK(Count(s.w.log, "lost") == 0);
    // The split ends: the count is said, once.
    s.game.Apply(Players(1));
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, "void-out probe: line 1 repeated 149 times, the last ") == 1);
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, "repeated") == 1);
    CHECK(gate.EpisodeSeat() == 0);
}

TEST_CASE("local void-out game: 150 refusals whose link words change each ask still give one line, a count and player 1's line") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    Split s;
    V::Links mine{};
    mine[0] = kP1;
    for (int i = 0; i < 150; i++) {   // (her Player in word 1, a fresh heap address in word 3 each time)
        V::Links hers{};
        hers[1] = kP2;
        hers[3] = 0x9000000 + static_cast<std::uint64_t>(i) * 0x40;
        const V::Decision d = gate.OnRequest("DmF_SY_FallDown", hers, V::NowMs());
        REQUIRE(d.verdict == V::Verdict::refuse);
        gate.Note("DmF_SY_FallDown", false, d, hers, V::NowMs());
        s.game.See(P1At(114.5f));
    }
    CHECK(Count(s.w.log, kAsked) == 1);
    CHECK(Count(s.w.log, "[link 0 5000000 0 9000000 0 0]") == 1);   // (the first ask's six words, in full)
    const V::Decision p1 = gate.OnRequest("DmF_SY_FallDown", mine, V::NowMs());
    REQUIRE(p1.verdict == V::Verdict::pass);
    gate.Note("DmF_SY_FallDown", true, p1, mine, V::NowMs());
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, "(void-out): taken; asked by player 1 (its Player is in the request's link)") == 1);
    CHECK(Count(s.w.log, kAsked) == 2);
    CHECK(Count(s.w.log, "later ones are not logged") == 0);
    s.game.Apply(Players(1));
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, "void-out probe: line 1 repeated 149 times") == 1);
    CHECK(Count(s.w.log, "; 149 of them with other link words, the last [link 0 5000000 0 9002540 0 0]") == 1);
    // (LICHII_VOIDOUT_TEST_LOG=PATH: this case's log is written there, for the round tool's voidlog.py check)
    if (const char* path = std::getenv("LICHII_VOIDOUT_TEST_LOG")) {
        if (std::FILE* f = std::fopen(path, "w")) {
            for (const std::string& l : s.w.log) std::fprintf(f, "%s\n", l.c_str());
            std::fclose(f);
        }
    }
}

TEST_CASE("local void-out game: a burst the ring cannot hold is said as lost, never dropped without a word") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    Split s;
    V::Links hers{};
    hers[1] = kP2;
    for (int i = 0; i < 150; i++) {   // (150 in ONE frame: the ring keeps 64)
        const V::Decision d = gate.OnRequest("DmF_SY_FallDown", hers, V::NowMs());
        gate.Note("DmF_SY_FallDown", false, d, hers, V::NowMs());
    }
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, kAsked) == 1);
    CHECK(Count(s.w.log, "void-out probe: 86 void-out or send-back requests were lost (the probe's ring was full): the log "
                         "is not complete here") == 1);
    s.game.Apply(Players(1));
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, "void-out probe: line 1 repeated 63 times") == 1);
}

TEST_CASE("local void-out game: the 100th void-out line says that later ones are not logged, and they are not") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    Split s;
    const std::int64_t past = V::NowMs() - 1000000;   // (105 requests 5 s apart, long ago: none is a repeat)
    for (int i = 0; i < 105; i++) {
        V::Links l{};
        l[5] = 0x7000000 + static_cast<std::uint64_t>(i) * 0x10;
        gate.Note("DmF_SY_FallDown", true, {}, l, past + i * 5000);
        if (i % 5 == 4) s.game.See(P1At(114.5f));
    }
    CHECK(Count(s.w.log, kAsked) == 100);
    CHECK(Count(s.w.log, "void-out probe: 100 void-out lines said, later ones are not logged") == 1);
    CHECK(Count(s.w.log, "; line 100") == 1);
    // After it a line is missing with no line of its own: the cap line is what tells the round not to judge by absence.
    V::Links mine{};
    mine[0] = kP1;
    gate.Note("DmF_SY_FallDown", true, {}, mine, V::NowMs());
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, kAsked) == 100);
    CHECK(Count(s.w.log, "later ones are not logged") == 1);   // (said once)
    // The scene-load line has its own cap: still said.
    s.w.now.loading = true;
    s.game.See(P1At(114.5f));
    CHECK(s.w.Said("void-out probe: a scene load began; the last event the game asked for while split: 'DmF_SY_FallDown'"));
}

TEST_CASE("local void-out game: a count is said 2 s after the last repeat, and a send-back event is logged past 300 others") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    Split s;
    V::Links mine{};
    mine[0] = kP1;
    const std::int64_t then = V::NowMs() - 5000;   // (noted 5 s ago, no episode: read now)
    for (int i = 0; i < 10; i++) gate.Note("DmF_SY_FallDown", true, {V::Verdict::pass, 0, 0}, mine, then + i);
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, kAsked) == 1);
    CHECK(Count(s.w.log, "void-out probe: line 1 repeated 9 times, the last ") == 1);   // (said by this frame's step)
    CHECK(Count(s.w.log, " ms ago, over 9 ms (counted, not logged one by one): event 'DmF_SY_FallDown' (void-out): taken; "
                         "asked by player 1") == 1);
    // 320 doors and talks, then the event saa7 may really have asked for: named, never refused, its line is there.
    for (int f = 0; f < 20; f++) {
        for (int i = 0; i < 16; i++) gate.Note("Dm_SY_Get", true, {}, V::NowMs());
        s.game.See(P1At(114.5f));
    }
    V::Links hers{};
    hers[2] = kP2;
    const V::Decision d = gate.OnRequest("OutOfNoEscapeArea", hers, V::NowMs());
    CHECK(d.verdict == V::Verdict::pass);
    CHECK(d.asker == 1);
    gate.Note("OutOfNoEscapeArea", true, d, hers, V::NowMs());
    s.game.See(P1At(114.5f));
    CHECK(Count(s.w.log, "void-out probe: the game asked for event 'OutOfNoEscapeArea' (a send-back event, never refused): "
                         "taken; asked by player 2 (its Player is in the request's link) [link 0 0 5000000 0 0 0]") == 1);
    CHECK(Count(s.w.log, "void-out probe: 300 other event lines said, later ones are not logged") == 1);
    CHECK(Targets(s.game) == 1);   // (she stays in play: nothing was refused)
}

TEST_CASE("local void-out game: no probe line of any kind without the split, and the probe says it is on only once") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    World w;
    CoopLocalGame::Game game(w.Deps());
    for (int i = 0; i < 30; i++) {
        gate.Note("DmF_SY_FallDown", true, {}, V::NowMs());   // (not kept: the split is off)
        game.See(P1At(114.5f));
    }
    CHECK(Count(w.log, "void-out") == 0);
    CoopLocal::Seat seat;
    seat.device = 1;
    REQUIRE(game.Add(1, seat));
    game.Apply(Players(2));
    w.Live(kP2);
    for (int i = 0; i < 22; i++) game.See(P1At(114.5f));
    REQUIRE(game.SplitNow());
    CHECK(Count(w.log, "void-out probe: on (") == 1);
    game.Apply(Players(1));
    for (int i = 0; i < 5; i++) game.See(P1At(114.5f));
    game.Apply(Players(2));
    for (int i = 0; i < 30; i++) game.See(P1At(114.5f));
    CHECK(Count(w.log, "void-out probe: on (") == 1);
    CHECK(Count(w.log, "void-out") == 1);
}

TEST_CASE("local void-out game: with the heights fallback switched off a clear fall of hers is refused only when named") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    const std::int64_t later = V::NowMs() + 60000;   // (past any cooldown an earlier case left)
    setenv("LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS", "0", 1);
    Split s;
    unsetenv("LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS");
    CHECK(Count(s.w.log, "the gate: on for a request that names an extra player only "
                         "(LICHII_COOP_LOCAL_P2_VOIDOUT_HEIGHTS=0: no heights fallback)") == 1);
    s.w.P2At(112.0f);   // (3 m down: with the switch on this is refused, see the case above)
    s.game.See(P1At(114.5f));
    CHECK(gate.OnRequest("DmF_SY_FallDown", later).verdict == V::Verdict::pass);
    CHECK(gate.OnRequest("DmF_SY_GameOver", later).verdict == V::Verdict::pass);
    CHECK_FALSE(gate.TakeRefused(1));
    CHECK(gate.EpisodeSeat() == 0);
    V::Links hers{}, mine{};
    hers[0] = kP2;
    mine[0] = kP1;
    CHECK(gate.OnRequest("DmF_SY_FallDown", mine, later).verdict == V::Verdict::pass);
    const V::Decision d = gate.OnRequest("DmF_SY_FallDown", hers, later);
    CHECK(d.verdict == V::Verdict::refuse);
    CHECK(d.seat == 1);
    // In her named episode a request that names nobody passes at once: player 1 never waits on a valve.
    CHECK(gate.OnRequest("DmF_SY_FallDown", later + 1).verdict == V::Verdict::pass);
    CHECK_FALSE(gate.TakeLetThrough());
    s.game.See(P1At(114.5f));
    CHECK(s.w.Said("player 2 fell out of the world (its own void-out)"));
    Fresh(gate);
}

TEST_CASE("local void-out game: a frame where the moments step does not run idles the gate and says the pending count") {
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    const std::int64_t later = V::NowMs() + 80000;   // (past any cooldown an earlier case left)
    // With LICHII_COOP_LOCAL_MOMENTS_LOAD=0 the moments step is skipped while no Link is in play (the title, a load):
    // the path of See itself, not of the step (review round 2, note 4).
    setenv("LICHII_COOP_LOCAL_MOMENTS_LOAD", "0", 1);
    Split s;
    unsetenv("LICHII_COOP_LOCAL_MOMENTS_LOAD");
    s.w.P2At(112.0f);   // (3 m down: the heights arm for player 2)
    s.game.See(P1At(114.5f));
    V::Decision d = gate.OnRequest("DmF_SY_FallDown", later);
    REQUIRE(d.verdict == V::Verdict::refuse);
    gate.Note("DmF_SY_FallDown", false, d, later);
    s.game.See(P1At(114.5f));
    for (int i = 0; i < 2; i++) {
        d = gate.OnRequest("DmF_SY_FallDown", later + 1 + i);
        REQUIRE(d.verdict == V::Verdict::refuse);
        gate.Note("DmF_SY_FallDown", false, d, later + 1 + i);
    }
    s.game.See(P1At(114.5f));
    CHECK(gate.EpisodeSeat() == 1);
    CHECK(Count(s.w.log, "repeated") == 0);
    // No Link in play and the views' load step off: See skips the moments step.
    s.game.See(CoopLocalGame::Facts{});
    CHECK(gate.EpisodeSeat() == 0);
    CHECK(Count(s.w.log, "void-out probe: line 1 repeated 2 times") == 1);
    V::Links hers{};
    hers[0] = kP2;
    CHECK(gate.OnRequest("DmF_SY_FallDown", later + 20000).verdict == V::Verdict::pass);          // (no stale arm)
    CHECK(gate.OnRequest("DmF_SY_FallDown", hers, later + 20000).verdict == V::Verdict::pass);    // (nor for a named one)
    CHECK_FALSE(gate.TakeRefused(1));
    gate.Note("DmF_SY_FallDown", true, {}, later + 20000);   // (idle: the probe is off with the split)
    V::Seen seen;
    CHECK_FALSE(gate.PopSeen(seen));
    s.game.See(CoopLocalGame::Facts{});
    CHECK(Count(s.w.log, "repeated") == 1);   // (said once)
    Fresh(gate);
}

// ---- Fix round 3 (on RC2.1): every numbered line is closed, the texts are one source, the matrix rows' scenarios ----

namespace {

// A matrix row's scenario as the round sees it: the log as the module says it, and the line count at the row's
// `voidlog mark`. With LICHII_VOIDOUT_MATRIX_DIR=DIR it is written to DIR/NAME.log and DIR/NAME.mark (the count, then
// the log's first line, as sa-steps.sh's mark keeps them) for tests/test_matrix_b086.py, which runs the E-B086 rows'
// own `voidlog` commands, read out of TEST-MATRIX.md, on these logs through tools/voidlog.py and checks what each row
// may conclude from them. Nothing is written without the variable; the CHECKs of the cases run either way.
void DumpScenario(const char* name, const std::vector<std::string>& log, std::size_t mark) {
    const char* dir = std::getenv("LICHII_VOIDOUT_MATRIX_DIR");
    if (dir == nullptr || *dir == 0) return;
    const std::string base = std::string(dir) + "/" + name;
    std::FILE* f = std::fopen((base + ".log").c_str(), "w");
    REQUIRE(f != nullptr);
    for (const std::string& l : log) std::fprintf(f, "%s\n", l.c_str());
    std::fclose(f);
    f = std::fopen((base + ".mark").c_str(), "w");
    REQUIRE(f != nullptr);
    std::fprintf(f, "%zu\n%s\n", mark, log.empty() ? "" : log[0].c_str());
    std::fclose(f);
}

// Her void-out asked for `asks` times with her Player in the link, refused as the wrap does it (phase 0, then phase
// 1's note), each followed by a frame. The notes are dated 3 s back, so her line can close with no wait here.
void HerFall(Split& s, int asks) {
    V::Gate& gate = V::TheGate();
    V::Links hers{};
    hers[1] = kP2;
    for (int i = 0; i < asks; i++) {
        const V::Decision d = gate.OnRequest("DmF_SY_FallDown", hers, V::NowMs());
        REQUIRE(d.verdict == V::Verdict::refuse);
        gate.Note("DmF_SY_FallDown", false, d, hers, V::NowMs() - 3000);
        s.game.See(P1At(114.5f));
    }
}
// Her old Player deleted by the Director, 1 s later made again: she is back beside player 1, her episode is over.
void HerBack(Split& s) {
    s.w.Live(0);
    s.game.See(P1At(114.5f));
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    s.game.See(P1At(114.5f));
    s.w.Live(kP2);
    for (int i = 0; i < 3; i++) s.game.See(P1At(114.5f));
}
// A request the game takes (the gate passes it), as the wrap sees and notes it; player 1 stands at p1_y.
void Taken(Split& s, const char* name, const V::Links& links, float p1_y = 114.5f) {
    V::Gate& gate = V::TheGate();
    const V::Decision d = gate.OnRequest(name, links, V::NowMs());
    REQUIRE(d.verdict == V::Verdict::pass);
    gate.Note(name, true, d, links, V::NowMs());
    s.game.See(P1At(p1_y));
}

}  // namespace

TEST_CASE("local void-out log: a line with no repeats is closed in so many words once its place is freed, never twice") {
    // (re-review round 2, should-fix 1: a line said before a cell could still fold the cell's requests into itself and
    // nothing in the log said whether it could; now every numbered line ends with exactly one closing line)
    V::ProbeLog log;
    V::ProbeLog::Out o = log.Add(His(1000));
    REQUIRE(o.say);
    REQUIRE(o.id == 1);
    CHECK(log.Step(2999, 0, 0, false).empty());   // (under 2 s quiet: it may still take repeats)
    std::vector<std::string> lines = log.Step(3001, 0, 0, false);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "void-out probe: line 1 closed: no repeats (a later request makes a new line)");
    CHECK(lines[0] == V::CloseText(1));
    CHECK_FALSE(log.Pending());
    CHECK(log.Step(9000, 0, 0, false).empty());
    CHECK(log.Step(9001, 0, 0, true).empty());   // (closed once only)
    // In an open episode it is kept however long, then closed once the episode is over and 2 s passed.
    o = log.Add(Hers(10000, 4));
    REQUIRE(o.id == 2);
    CHECK(log.Step(30000, 4, 0, false).empty());
    lines = log.Step(30001, 0, 0, false);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == V::CloseText(2));
    // A line that must give its place to a new one is closed first, in the new line's `before`.
    V::ProbeLog full;
    CHECK(full.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, 0, 100, 0, true)).id == 1);
    CHECK(full.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, 101, 0, true)).id == 2);
    CHECK(full.Add(Line("DmF_SY_FallDown", V::Verdict::pass, 0, V::kNobody, 102, 0, false)).id == 3);
    CHECK(full.Add(Line("DmF_SY_GameOver", V::Verdict::pass, 0, V::kNobody, 103, 0, true)).id == 4);
    o = full.Add(Line("OutOfNoEscapeArea", V::Verdict::pass, 0, V::kNobody, 104, 0, true));
    CHECK(o.id == 5);
    REQUIRE(o.before.size() == 1);
    CHECK(o.before[0] == V::CloseText(1));   // (the one quiet the longest)
    // The split ends: the rest are closed at once, each once.
    lines = full.Step(105, 0, 0, true);
    REQUIRE(lines.size() == 4);
    CHECK(Count(lines, "closed: no repeats") == 4);
    CHECK(Count(lines, V::CloseText(2)) == 1);
    CHECK(Count(lines, V::CloseText(5)) == 1);
    // The other lane has no numbers, so nothing to close.
    V::ProbeLog other;
    CHECK(other.Add(Line("Dm_SY_Get", V::Verdict::pass, 0, V::kNobody, 10, 0, true)).id == 0);
    CHECK(other.Step(100000, 0, 0, true).empty());
    // The close line holds no part a cell's pattern is written on (an event, a verdict, an asker, our own lines).
    for (const char* part : {"event '", "refused", "taken", "let through", "asked by", "asker", "fell out", "is back",
                             "DmF_", "(void-out)", "OutOfNoEscapeArea", "a new scene ("})
        CHECK(V::CloseText(7).find(part) == std::string::npos);
}

TEST_CASE("local void-out log: in a long mixed run every said line gets exactly one closing line, after it, and no other") {
    // A seeded run (the same every time): void-outs, game overs and send-back events, taken or refused, named or not,
    // in and out of episodes, bursts and quiet gaps, steps with an episode open or over, the caps reached, then the
    // split ends. Whatever happens, a numbered line is closed once: its count or "closed: no repeats".
    V::ProbeLog log;
    std::uint32_t seed = 20261122u;
    const auto next = [&seed](std::uint32_t n) {
        seed = seed * 1103515245u + 12345u;
        return (seed >> 16) % n;
    };
    const char* names[] = {"DmF_SY_FallDown", "DmF_SY_GameOver", "OutOfNoEscapeArea", "Enemy_Wallmaster_ReturnToEntrance"};
    std::vector<std::string> all;
    std::set<int> said;
    std::int64_t t = 1000;
    std::uint32_t episodes = 0, open = 0;
    for (int i = 0; i < 4000; i++) {
        t += next(6) == 0 ? 500 + static_cast<std::int64_t>(next(4000)) : static_cast<std::int64_t>(next(40));
        if (next(60) == 0) open = open != 0 ? 0 : ++episodes;   // (an episode opens or ends now and then)
        const char* name = names[next(4)];
        const bool refuse = V::KindOf(name) != V::Kind::none && open != 0 && next(2) == 0;
        const V::Seen s = Line(name, refuse ? V::Verdict::refuse : V::Verdict::pass, refuse ? 1 : 0,
                               refuse ? 1 : static_cast<int>(next(3)) - 1, t, open, !refuse && next(2) == 0,
                               static_cast<std::uint64_t>(next(3)) * 0x1000);
        const V::ProbeLog::Out o = log.Add(s);
        for (const std::string& l : o.before) all.push_back(l);
        if (o.say && o.id != 0) {
            CHECK(said.insert(o.id).second);   // (a number is never said twice)
            all.push_back("said; line " + std::to_string(o.id));
        }
        for (const std::string& l : o.after) all.push_back(l);
        if (next(3) == 0)
            for (const std::string& l : log.Step(t, open, 0, false)) all.push_back(l);
    }
    for (const std::string& l : log.Step(t + 1, open, 0, true)) all.push_back(l);   // (the split ends)
    CHECK_FALSE(log.Pending());
    std::map<int, int> closings;
    std::map<int, std::size_t> said_at, closed_at;
    for (std::size_t i = 0; i < all.size(); i++) {
        const std::string& l = all[i];
        int id = 0;
        if (std::sscanf(l.c_str(), "said; line %d", &id) == 1) {
            said_at[id] = i;
            continue;
        }
        if (l.rfind("void-out probe: line ", 0) == 0 && std::sscanf(l.c_str(), "void-out probe: line %d", &id) == 1 &&
            (l.find(" repeated ") != std::string::npos || l.find(" closed: no repeats") != std::string::npos)) {
            closings[id]++;
            closed_at[id] = i;
        }
    }
    CHECK(log.Said(V::Lane::key) == V::kKeyLines);     // (the run reached both caps: the caps leave no line open)
    CHECK(log.Said(V::Lane::watch) == V::kWatchLines);
    CHECK(said.size() == static_cast<std::size_t>(V::kKeyLines + V::kWatchLines));
    int bad = 0;
    for (const int id : said) bad += closings[id] != 1 || closed_at[id] <= said_at[id];
    CHECK(bad == 0);
    for (const auto& kv : closings) CHECK(said.count(kv.first) == 1);   // (no closing line for a number never said)
}

TEST_CASE("local void-out: the wrap reads the link words only when the gate or the probe can use them") {
    V::Switches sw;
    CHECK(V::WantLinks(sw));
    sw.on = false;
    CHECK(V::WantLinks(sw));   // (the probe alone still shows who asked)
    sw.probe = false;
    CHECK_FALSE(V::WantLinks(sw));   // (both off: the wrap reads what RC2.1 read, the event's name only)
    sw.on = true;
    CHECK(V::WantLinks(sw));
    sw.heights = false;
    CHECK(V::WantLinks(sw));
    // From the environment, as the wrap reads them (TheSwitches): both set to 0, nothing more is read.
    const V::Switches both_off = V::Switches::FromEnv([](const char* n) -> const char* {
        const std::string s(n);
        return s == "LICHII_COOP_LOCAL_P2_VOIDOUT" || s == "LICHII_COOP_LOCAL_P2_VOIDOUT_PROBE" ? "0" : nullptr;
    });
    CHECK_FALSE(V::WantLinks(both_off));
    const V::Switches gate_off = V::Switches::FromEnv([](const char* n) -> const char* {
        return std::string(n) == "LICHII_COOP_LOCAL_P2_VOIDOUT" ? "0" : nullptr;
    });
    CHECK(V::WantLinks(gate_off));
}

TEST_CASE("local void-out: the refused player's lines are this file's own words, never another file's") {
    CHECK(V::FellText(1) == "player 2 fell out of the world (its own void-out): the game's return for the whole game was "
                            "refused; player 2 hides, then comes back beside player 1");
    CHECK(V::BackText(1) == "player 2 is back beside player 1 after its void-out");
    CHECK(V::GaveUpText(1, true) == "player 2 was not made again within 10 s of its void-out (its old Player was never "
                                    "deleted: still where it fell) (the Director goes on trying)");
    CHECK(V::GaveUpText(2, false) == "player 3 was not made again within 10 s of its void-out (the Director goes on trying)");
    CHECK(V::LetThroughText().find("it was player 1's own, let through (the gate stays shut 10 s)") != std::string::npos);
    // The hearts respawn's own line (coop_local_game.cpp, "out.arrive" of the moments) is the start of BackText and
    // never holds its end, so a round's pattern on "after its void-out" never takes a hearts respawn for a void-out.
    const std::string hearts = "player 2 is back beside player 1";
    CHECK(V::BackText(1).find(hearts) == 0);
    CHECK(hearts.find("after its void-out") == std::string::npos);
    CHECK(std::string("player 2 comes back beside player 1").find("after its void-out") == std::string::npos);   // (away)
}

TEST_CASE("local void-out game: during her hearts respawn a game over that names her is the game's own, as in RC2.1") {
    // (ledger B109, another stream's bug: in rc2.1r1 player 2 out of hearts gave the game's own Game Over in both halves.
    // This file does not change that: the gate refuses only for a player in play or in its own void-out, so a request
    // while her hearts respawn hides her passes as before, and the respawn's "is back" line is never this file's.)
    V::Gate& gate = V::TheGate();
    Fresh(gate);
    Split s;
    const std::size_t mark = s.w.log.size();
    V::Links hers{};
    hers[1] = kP2;
    s.w.m.Actor(kP2, kP2Life, 0, 12);   // (her hearts run out)
    s.game.See(P1At(114.5f));
    REQUIRE(s.w.Said("player 2 ran out of hearts: hides, then comes back beside player 1"));
    CHECK(gate.OnRequest("DmF_SY_GameOver", hers, V::NowMs()).verdict == V::Verdict::pass);
    CHECK(gate.OnRequest("DmF_SY_FallDown", hers, V::NowMs()).verdict == V::Verdict::pass);
    CHECK_FALSE(gate.TakeRefused(1));
    CHECK(gate.EpisodeSeat() == 0);
    // The respawn brings her back (deleted, at least 1.5 s, made again with her hearts): its own line, not ours.
    s.w.Live(0);
    s.game.See(P1At(114.5f));
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    s.game.See(P1At(114.5f));
    s.w.m.Actor(kP2, kP2Life, 4, 12);
    s.w.Live(kP2);
    for (int i = 0; i < 3; i++) s.game.See(P1At(114.5f));
    CHECK(s.w.Said("player 2 is back beside player 1"));
    CHECK_FALSE(s.w.Said(V::BackText(1)));
    CHECK_FALSE(s.w.Said("fell out of the world"));
    CHECK_FALSE(s.w.Said("refused for player 2"));
    // (the E-B086b scenario "her hearts ran out in the cell": its log, for tests/test_matrix_b086.py)
    DumpScenario("b-hearts", s.w.log, mark);
    // In play again: a request that names her is refused again (her respawn leaves nothing shut).
    CHECK(gate.OnRequest("DmF_SY_FallDown", hers, V::NowMs()).verdict == V::Verdict::refuse);
    Fresh(gate);
}

TEST_CASE("local void-out game: the matrix rows' scenarios, as the module logs them, for the round tool's own test") {
    // (fix round 3, the root cause of the earlier rounds: each fix's matrix text drew a conclusion from what a check
    // says, and nothing ran the row's commands on the module's own lines to see whether the conclusion holds. These
    // are the logs of the cases each E-B086 row must tell apart; tests/test_matrix_b086.py judges them.)
    V::Gate& gate = V::TheGate();
    V::Links hers{}, mine{}, nobody{};
    hers[1] = kP2;
    mine[0] = kP1;
    // ---- E-B086a / b: her fall in the cell ----
    {   // the fix works: refused, she hides and is back beside player 1, no scene load
        Fresh(gate);
        Split s;
        const std::size_t mark = s.w.log.size();
        HerFall(s, 6);   // (the game asks again while she is in the abyss: folded into one line)
        HerBack(s);
        CHECK(Count(s.w.log, V::FellText(1)) == 1);
        CHECK(Count(s.w.log, V::BackText(1)) == 1);
        CHECK(Count(s.w.log, "(void-out): refused for player 2 (her own void-out); asked by player 2") == 2);   // (+ count)
        CHECK(Count(s.w.log, "void-out probe: line 1 repeated 5 times") == 1);
        CHECK(Count(s.w.log, "a new scene (") == 0);
        CHECK(gate.EpisodeSeat() == 0);
        DumpScenario("b-works", s.w.log, mark);
    }
    {   // the bug: the game's own reload takes both (the request taken, a scene load, a new scene)
        Fresh(gate);
        Split s;
        const std::size_t mark = s.w.log.size();
        Taken(s, "DmF_SY_FallDown", nobody);
        s.w.now.loading = true;
        s.game.See(P1At(114.5f));
        s.w.now.loading = false;
        s.w.now.scene = "HyruleField_Adult";
        for (int i = 0; i < 3; i++) s.game.See(P1At(114.5f));
        CHECK(Count(s.w.log, "void-out probe: a scene load began; the last event the game asked for while split: "
                             "'DmF_SY_FallDown'") == 1);
        CHECK(Count(s.w.log, "a new scene (HyruleField_Adult)") == 1);
        CHECK_FALSE(s.w.Said("refused"));
        DumpScenario("b-reload", s.w.log, mark);
    }
    // ---- E-B086c: player 1's own void-out in the cell ----
    {   // his Player named by the link, taken
        Fresh(gate);
        Split s;
        const std::size_t mark = s.w.log.size();
        s.game.See(P1At(74.5f));   // (placed 40 m down)
        Taken(s, "DmF_SY_FallDown", mine, 74.5f);
        CHECK(Count(s.w.log, "(void-out): taken; asked by player 1 (its Player is in the request's link)") == 1);
        DumpScenario("c-taken", s.w.log, mark);
    }
    {   // nobody named, he fell 40 m: the gate is shut by his own fall, taken
        Fresh(gate);
        Split s;
        const std::size_t mark = s.w.log.size();
        s.game.See(P1At(74.5f));
        Taken(s, "DmF_SY_FallDown", nobody, 74.5f);
        CHECK(Count(s.w.log, "(void-out): taken; asker not named by the request's link") == 1);
        DumpScenario("c-taken-unnamed", s.w.log, mark);
    }
    {   // in her open episode, her Player gone 0.5 s, a request that names nobody: let through (both in one pit)
        Fresh(gate);
        Split s;
        HerFall(s, 1);
        s.w.Live(0);
        s.game.See(P1At(114.5f));
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        s.game.See(P1At(114.5f));
        const std::size_t mark = s.w.log.size();
        const V::Decision d = gate.OnRequest("DmF_SY_FallDown", nobody, V::NowMs());
        REQUIRE(d.verdict == V::Verdict::let_through);
        gate.Note("DmF_SY_FallDown", true, d, nobody, V::NowMs());
        s.game.See(P1At(114.5f));
        CHECK(Count(s.w.log, "(void-out): let through (the refused player is gone: not hers), taken") == 1);
        CHECK(s.w.Said(V::LetThroughText()));
        DumpScenario("c-letthrough", s.w.log, mark);
        Fresh(gate);
    }
    {   // nothing asked in the cell (his fall never reached the event manager)
        Fresh(gate);
        Split s;
        const std::size_t mark = s.w.log.size();
        for (int i = 0; i < 3; i++) s.game.See(P1At(74.5f));
        DumpScenario("c-none", s.w.log, mark);
    }
    // ---- E-B086e: Link rolls at saa7's spot; her fall of b is over before the mark ----
    const auto before_e = [](Split& s) {
        HerFall(s, 3);
        HerBack(s);
    };
    {   // nothing asked in the cell: the roll alone is not a void-out for Link
        Fresh(gate);
        Split s;
        before_e(s);
        const std::size_t mark = s.w.log.size();
        for (int i = 0; i < 3; i++) s.game.See(P1At(114.5f));
        CHECK(Count(s.w.log, "void-out probe: line 1 repeated 2 times") == 1);   // (her line closed before the mark)
        DumpScenario("e-none", s.w.log, mark);
    }
    {   // his roll asked for the void-out, his Player named, taken
        Fresh(gate);
        Split s;
        before_e(s);
        const std::size_t mark = s.w.log.size();
        Taken(s, "DmF_SY_FallDown", mine);
        DumpScenario("e-taken-p1", s.w.log, mark);
    }
    {   // nobody named, nobody fell: never refused on a tie (review round 1), taken
        Fresh(gate);
        Split s;
        before_e(s);
        const std::size_t mark = s.w.log.size();
        Taken(s, "DmF_SY_FallDown", nobody);
        DumpScenario("e-taken-unnamed", s.w.log, mark);
    }
    {   // stuck in the roots: a send-back event (never refused), his Player named
        Fresh(gate);
        Split s;
        before_e(s);
        const std::size_t mark = s.w.log.size();
        Taken(s, "OutOfNoEscapeArea", mine);
        CHECK(Count(s.w.log, "event 'OutOfNoEscapeArea' (a send-back event, never refused): taken; asked by player 1") == 1);
        DumpScenario("e-sendback", s.w.log, mark);
    }
    {   // the bug the row guards against: a refusal for her in the cell
        Fresh(gate);
        Split s;
        before_e(s);
        const std::size_t mark = s.w.log.size();
        HerFall(s, 1);
        DumpScenario("e-refused", s.w.log, mark);
    }
    {   // her line still open at the mark (her episode not over): a request of the cell could fold into it
        Fresh(gate);
        Split s;
        HerFall(s, 2);
        const std::size_t mark = s.w.log.size();
        for (int i = 0; i < 2; i++) s.game.See(P1At(114.5f));
        CHECK(Count(s.w.log, "void-out probe: line 1 ") == 0);   // (no count and no close yet)
        DumpScenario("e-open-before", s.w.log, mark);
        HerBack(s);   // (then its count comes, in the cell's window: it may hold requests of the cell)
        CHECK(Count(s.w.log, "void-out probe: line 1 repeated 1 time") == 1);
        DumpScenario("e-count-in-window", s.w.log, mark);
    }
    {   // the 100-line cap reached before the cell
        Fresh(gate);
        Split s;
        const std::int64_t base = V::NowMs() - 1000000;
        for (int i = 0; i < V::kKeyLines; i++) {   // (3 s apart: each its own line)
            gate.Note("DmF_SY_FallDown", true, {V::Verdict::pass, 0, 0}, mine, base + i * 3000);
            if (i % 32 == 31) s.game.See(P1At(114.5f));
        }
        for (int i = 0; i < 2; i++) s.game.See(P1At(114.5f));
        CHECK(Count(s.w.log, "void-out probe: 100 void-out lines said, later ones are not logged") == 1);
        const std::size_t mark = s.w.log.size();
        for (int i = 0; i < 3; i++) s.game.See(P1At(114.5f));
        DumpScenario("e-cap", s.w.log, mark);
    }
    {   // a burst in the cell the ring could not hold
        Fresh(gate);
        Split s;
        const std::size_t mark = s.w.log.size();
        for (int i = 0; i < 70; i++) gate.Note("DmF_SY_FallDown", true, {V::Verdict::pass, 0, 0}, mine, V::NowMs());
        s.game.See(P1At(114.5f));
        CHECK(Count(s.w.log, "void-out probe: 6 void-out or send-back requests were lost") == 1);
        DumpScenario("e-lost", s.w.log, mark);
    }
    Fresh(gate);
}

TEST_CASE("local void-out: P2 pays the observed crater lava penalty once, never on a generic reset") {
    constexpr auto scene = "DeathMountainCrater_Adult";
    V::Gate gate;
    gate.SetActors(kP1, {kP2, 0, 0});
    gate.Publish({true, 1, true, true, 1, true});
    for (int i = 0; i < 90; ++i)
        CHECK(gate.OnRequest("DmF_SY_FallDown", {kP2}, 1000 + 20 * i).verdict == V::Verdict::refuse);
    CHECK(V::LavaCost(gate.TakeRefusal(1), scene, 106.58f, false) == 4);
    CHECK(V::LavaCost(gate.TakeRefusal(1), scene, 106.58f, false) == 0);
    CHECK(V::LavaCost(V::Kind::game_over, scene, 106.3f, false) == 0);
    CHECK(V::LavaCost(V::Kind::fall, scene, 106.3f, true) == 2);
    CHECK(V::LavaCost(V::Kind::fall, scene, 117.8f, false) == 0);
    CHECK(V::LavaCost(V::Kind::fall, "InsideTheDekuTree", 106.3f, false) == 0);
    CHECK(V::LavaCost(V::Kind::fall, "FireTemple", 143.9f, false) == 4);
    CHECK(V::LavaCost(V::Kind::fall, "FireTemple", 114.8f, false) == 0);
}
