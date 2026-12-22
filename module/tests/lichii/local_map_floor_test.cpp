// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (rc2hud-27, B035b): the pause Map page on the floor of the player who opened the menu
// (lichii/hook/coop_local_map_floor.h): the switch, floors.txt, the floor rule, who opened the menu, the World Map's Y
// count and the plan of d-pad presses. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "coop_local_map_floor.h"

namespace {

namespace F = CoopLocalMapFloor;

// (numbers in floors.txt's form, made up for the tests: no game data here)
constexpr const char* kText =
    "# floors.txt\n"
    "label -1 B1\n"
    "label 0 1F\n"
    "dungeon Temple -1 80 100 120.5 140\r\n"
    "dungeon Cave 0 50\n"
    "dungeon Tall 0 1 2 3 4 5 6 7\n"
    "dungeon Falling 0 10 5\n"
    "dungeon Short 0\n"
    "something else\n";

F::Table Table() { return F::ParseFloors(kText); }

// Two lines as floors.txt has them (rc2hud-8's, from the game's MapParam): the spots of TEST-MATRIX D-B035b M2 (Deku
// Tree 1F / 3F) and M7 (the Shadow Temple's B3 entrance, exactly at B3's TransY: review 1, B1).
constexpr const char* kSpots =
    "dungeon InsideTheDekuTree -2 45 73 93.5 106.5 118\n"
    "dungeon ShadowTemple -4 -47.1482544 49.3423195 72.8526382 89.8541718\n";

// A Map page of Temple (B1..3F) shown from `from` on, the game's floor `floor`.
struct Run {
    F::Table table = Table();
    F::Planner planner;
    F::In in;
    std::int64_t now = 1000;
    std::vector<std::string> logs;
    std::uint64_t pressed_up = 0, pressed_down = 0;   // calls with the bit on
    int up_edges = 0, down_edges = 0;
    std::uint64_t was = 0;
    Run(int owner, float p1_y, float p2_y, int floor, const char* text = nullptr, const char* dungeon = "Temple") {
        if (text) table = F::ParseFloors(text);
        in.mode = F::Mode::on;
        in.shown = true;
        in.owner = owner;
        in.floors = F::Find(table, dungeon);
        in.p1_y = p1_y;
        in.p2_y = p2_y;
        if (in.floors) in.game = F::GameFloors{floor, in.floors->Count(), in.floors->lowest};
    }
    // Steps every 16 ms for `ms`; `move` true: the game's floor follows each press (a notch a press).
    void For(std::int64_t ms, bool move = true) {
        for (std::int64_t t = 0; t < ms; t += 16) {
            in.now_ms = now;
            const F::Out out = planner.Step(in);
            if (out.log) logs.push_back(*out.log);
            const std::uint64_t rise = out.buttons & ~was;
            if (rise & F::kUp) {
                up_edges++;
                if (move && in.game && in.game->floor < in.game->Top()) in.game->floor++;
            }
            if (rise & F::kDown) {
                down_edges++;
                if (move && in.game && in.game->floor > in.game->lowest) in.game->floor--;
            }
            if (out.buttons & F::kUp) pressed_up++;
            if (out.buttons & F::kDown) pressed_down++;
            was = out.buttons;
            now += 16;
        }
    }
    bool Logged(const std::string& part) const {
        for (const auto& l : logs)
            if (l.find(part) != std::string::npos) return true;
        return false;
    }
};

}  // namespace

TEST_CASE("map floor: the switch, on by default, log and off") {
    CHECK(F::ModeFrom(nullptr) == F::Mode::on);
    CHECK(F::ModeFrom("") == F::Mode::on);
    CHECK(F::ModeFrom("1") == F::Mode::on);
    CHECK(F::ModeFrom("on") == F::Mode::on);
    CHECK(F::ModeFrom("0") == F::Mode::off);
    CHECK(F::ModeFrom("OFF") == F::Mode::off);
    CHECK(F::ModeFrom("false") == F::Mode::off);
    CHECK(F::ModeFrom("log") == F::Mode::log);
    CHECK(F::ModeFrom("Log") == F::Mode::log);
    CHECK(std::string(F::NameOf(F::Mode::log)) == "log");
}

TEST_CASE("map floor: floors.txt, dungeon lines only, bad lines counted") {
    int bad = -1;
    const F::Table t = F::ParseFloors(kText, &bad);
    CHECK(bad == 3);   // (Falling: not rising, Short: no heights, "something else")
    REQUIRE(t.size() == 3);
    const F::Floors* temple = F::Find(t, "Temple");
    REQUIRE(temple != nullptr);
    CHECK(temple->lowest == -1);
    CHECK(temple->Count() == 4);
    CHECK(temple->Top() == 2);
    CHECK(temple->y[2] == doctest::Approx(120.5f));   // (a \r\n line end)
    // (seven floors: more than the game's floor words, still a table here)
    REQUIRE(F::Find(t, "Tall") != nullptr);
    CHECK(F::Find(t, "Tall")->Count() == 7);
    CHECK(F::ParseFloors("").empty());
    // (more floors than the game counts: not read)
    int b2 = 0;
    CHECK(F::ParseFloors("dungeon Huge 0 1 2 3 4 5 6 7 8 9 10 11 12 13\n", &b2).empty());
    CHECK(b2 == 1);
}

TEST_CASE("map floor: the scene's dungeon, with or without its era") {
    const F::Table t = Table();
    CHECK(F::Find(t, "Temple_Adult") == F::Find(t, "Temple"));
    CHECK(F::Find(t, "Temple_Child") != nullptr);
    CHECK(F::Find(t, "KokiriForest") == nullptr);
    CHECK(F::Find(t, "") == nullptr);
    CHECK(F::Bare("_Child") == "_Child");
}

TEST_CASE("map floor: the floor rule and the floor words") {
    const F::Table t = Table();
    const F::Floors& f = *F::Find(t, "Temple");
    CHECK(F::FloorOf(f, 79.0f) == -1);    // (under the lowest: the lowest)
    CHECK(F::FloorOf(f, 80.0f) == -1);
    CHECK(F::FloorOf(f, 99.99f) == -1);
    CHECK(F::FloorOf(f, 100.0f) == 0);    // (exactly on a floor's height: that floor)
    CHECK(F::FloorOf(f, 130.0f) == 1);
    CHECK(F::FloorOf(f, 500.0f) == 2);
    CHECK_FALSE(F::FloorOf(f, NAN));
    CHECK_FALSE(F::FloorOf(F::Floors{}, 1.0f));
    CHECK(F::FloorName(0) == "1F");
    CHECK(F::FloorName(1) == "2F");
    CHECK(F::FloorName(-1) == "B1");
    CHECK(F::FloorName(-4) == "B4");
}

TEST_CASE("map floor: the game's floors read, as oot_menu.c map_floors tests them") {
    const std::int32_t ok[3] = {0, 4, -1};
    REQUIRE(F::GameFloorsFrom(ok));
    CHECK(*F::GameFloorsFrom(ok) == F::GameFloors{0, 4, -1});
    CHECK(F::GameFloorsFrom(ok)->Top() == 2);
    const std::int32_t none[3] = {0, 0, 0};
    CHECK_FALSE(F::GameFloorsFrom(none));
    const std::int32_t many[3] = {0, 13, 0};
    CHECK_FALSE(F::GameFloorsFrom(many));
    const std::int32_t out[3] = {3, 4, -1};   // (a chosen floor past the top)
    CHECK_FALSE(F::GameFloorsFrom(out));
    CHECK_FALSE(F::GameFloorsFrom(nullptr));
    const F::Table t = Table();
    CHECK(F::Same(*F::Find(t, "Temple"), F::GameFloors{1, 4, -1}));
    CHECK_FALSE(F::Same(*F::Find(t, "Temple"), F::GameFloors{1, 3, -1}));
    CHECK_FALSE(F::Same(*F::Find(t, "Temple"), F::GameFloors{1, 4, 0}));
}

TEST_CASE("map floor: who opened the menu") {
    using Pads = std::array<std::optional<std::uint64_t>, F::kSeats>;
    F::Opener o;
    Pads idle{0ull, 0ull, std::nullopt, std::nullopt};
    o.Step(false, 0, idle);
    CHECK(o.Owner() == -1);
    // player 2's Minus, then the menu comes up 400 ms later: hers
    Pads p2{0ull, F::kMinus, std::nullopt, std::nullopt};
    o.Step(false, 1000, p2);
    o.Step(false, 1100, p2);   // (held: one press)
    o.Step(true, 1400, idle);
    CHECK(o.Open());
    CHECK(o.Owner() == 1);
    CHECK(o.Owner(0) == 1);    // (a press wins over the router's lock)
    // player 1's Minus in the open menu (to the Map's panel): his now
    Pads p1{F::kMinus, 0ull, std::nullopt, std::nullopt};
    o.Step(true, 3000, p1);
    CHECK(o.Owner() == 0);
    o.Step(true, 3100, idle);
    o.Step(false, 5000, idle);
    CHECK(o.Owner() == -1);
    // a press long before the menu: not it; the router's lock then, else player 1
    Pads plus2{0ull, F::kPlus, std::nullopt, std::nullopt};
    F::Opener q;
    q.Step(false, 0, idle);
    q.Step(false, 100, plus2);
    q.Step(false, 200, idle);
    q.Step(true, 100 + F::kOpenWindowMs + 1, idle);
    CHECK(q.Owner() == 0);
    CHECK(q.Owner(1) == 1);
    CHECK(q.Owner(7) == 0);
    // player 2's Plus just in the window
    F::Opener r;
    r.Step(false, 0, idle);
    r.Step(false, 100, plus2);
    r.Step(true, 100 + F::kOpenWindowMs, idle);
    CHECK(r.Owner() == 1);
}

TEST_CASE("map floor: Y to the World Map and back") {
    F::PageWatch w;
    CHECK_FALSE(w.Update(false, false));
    CHECK(w.Update(true, true));     // (Y held as the page came up: not a press on it)
    CHECK(w.Update(true, false));
    CHECK_FALSE(w.Update(true, true));   // World Map
    CHECK_FALSE(w.Update(true, true));   // (held)
    CHECK_FALSE(w.Update(true, false));
    CHECK(w.Update(true, true));     // Current Location
    CHECK_FALSE(w.Update(false, false));
    CHECK(w.Update(true, false));    // (a new page: ours)
}

TEST_CASE("map floor: player 2's menu, two floors below his: two presses of down after the page settles") {
    // P1 on 2F (y 125), P2 on B1 (y 85); the game opened on 2F
    Run r(1, 125.0f, 85.0f, 1);
    r.For(F::kSettleMs - 20);
    CHECK(r.pressed_down == 0);
    CHECK(r.logs.empty());
    r.For(2000);
    CHECK(r.down_edges == 2);
    CHECK(r.up_edges == 0);
    CHECK(r.in.game->floor == -1);
    CHECK(r.planner.Now() == F::Planner::State::done);
    CHECK(r.Logged("came up (player 2's menu) on 2F (floors B1 to 3F)"));
    CHECK(r.Logged("player 1 is on 2F (agrees"));
    CHECK(r.Logged("player 2 on B1; 2 presses of the d-pad's down to B1"));
    CHECK(r.Logged("on player 2's floor B1 now (2 presses)"));
    // each press is held 60 ms, at least two pad calls
    CHECK(r.pressed_down >= 4);
    // then nothing more while the page stays up
    const int edges = r.down_edges;
    r.For(3000);
    CHECK(r.down_edges == edges);
}

TEST_CASE("map floor: up for a floor above") {
    Run r(1, 85.0f, 141.0f, -1);   // P1 B1, P2 3F
    r.For(3000);
    CHECK(r.up_edges == 3);
    CHECK(r.down_edges == 0);
    CHECK(r.in.game->floor == 2);
    CHECK(r.Logged("3 presses of the d-pad's up to 3F"));
}

TEST_CASE("map floor: player 1's menu keeps the game's floor") {
    Run r(0, 125.0f, 85.0f, 1);
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("player 1's menu: the game's floor kept"));
}

TEST_CASE("map floor: the probe line says when the page did not open on player 1's floor") {
    Run r(0, 125.0f, 85.0f, 0);   // (P1 on 2F by the rule, the page on 1F)
    r.For(1000);
    CHECK(r.Logged("DIFFERS: the page did not open on player 1's floor"));
}

TEST_CASE("map floor: already on her floor, no press") {
    Run r(1, 125.0f, 85.0f, -1);
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("already on her floor"));
}

TEST_CASE("map floor: LICHII_COOP_LOCAL_P2_MAP_FLOOR=log: the probe line, no presses") {
    Run r(1, 125.0f, 85.0f, 1);
    r.in.mode = F::Mode::log;
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("=log: no presses"));
}

TEST_CASE("map floor: another floor table than the game's: nothing done") {
    Run r(1, 125.0f, 85.0f, 1);
    r.in.game = F::GameFloors{1, 3, -1};
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("another floor table"));
}

TEST_CASE("map floor: not a dungeon, no floors from the game, no height: nothing, and no line") {
    Run a(1, 125.0f, 85.0f, 1);
    a.in.floors = nullptr;
    a.For(3000);
    CHECK(a.up_edges + a.down_edges == 0);
    CHECK(a.logs.empty());
    Run b(1, 125.0f, 85.0f, 1);
    b.in.game.reset();
    b.For(3000);
    CHECK(b.up_edges + b.down_edges == 0);
    CHECK(b.logs.empty());
    Run c(1, 125.0f, NAN, 1);
    c.For(3000);
    CHECK(c.up_edges + c.down_edges == 0);
    CHECK(c.Logged("no floor read for player 2"));
}

TEST_CASE("map floor: players 3 and 4 have no floor sample: the game's floor kept") {
    Run r(2, 125.0f, 85.0f, 1);
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("no floor read for player 3"));
}

TEST_CASE("map floor: a player's own d-pad while it presses stops it") {
    Run r(1, 141.0f, 85.0f, 2);   // 3 presses down planned
    r.For(F::kSettleMs + 100);
    CHECK(r.down_edges == 1);
    r.in.players_dpad = true;
    r.For(200);
    r.in.players_dpad = false;
    r.For(2000);
    CHECK(r.down_edges == 1);
    CHECK(r.Logged("left to them"));
    CHECK(r.planner.Now() == F::Planner::State::done);
}

TEST_CASE("map floor: the page did not follow a press: one more try, then left as it is") {
    Run r(1, 125.0f, 85.0f, 1);
    r.For(5000, /*move=*/false);
    CHECK(r.down_edges == 4);   // (2 planned, 2 again)
    CHECK(r.Logged("pressing again (try 2)"));
    CHECK(r.Logged("did not reach B1 (shows 2F)"));
    CHECK(r.planner.Now() == F::Planner::State::done);
}

TEST_CASE("map floor: one floor missed: the retry presses only the rest") {
    Run r(1, 141.0f, 85.0f, 2);   // 3F to B1: 3 down
    // the game takes the first two presses only
    int taken = 0;
    for (std::int64_t t = 0; t < 5000; t += 16) {
        r.in.now_ms = r.now;
        const F::Out out = r.planner.Step(r.in);
        if (out.log) r.logs.push_back(*out.log);
        if ((out.buttons & ~r.was) & F::kDown) {
            r.down_edges++;
            if (taken < 2) r.in.game->floor--, taken++;
            else if (r.down_edges >= 4) r.in.game->floor--;
        }
        r.was = out.buttons;
        r.now += 16;
    }
    CHECK(r.down_edges == 4);
    CHECK(r.in.game->floor == -1);
    CHECK(r.Logged("shows 1F after the presses, not B1"));
    CHECK(r.Logged("on player 2's floor B1 now (4 presses)"));
}

TEST_CASE("map floor: the page closed mid-press: the press ends, and a new page plans again") {
    Run r(1, 125.0f, 85.0f, 1);
    r.For(F::kSettleMs + 60);
    CHECK(r.down_edges == 1);
    r.in.shown = false;
    r.in.now_ms = r.now;
    CHECK(r.planner.Step(r.in).buttons == 0);
    CHECK(r.planner.Now() == F::Planner::State::idle);
    // (the World Map and back: the game opened its own floor again)
    r.in.shown = true;
    r.in.game->floor = 1;
    r.was = 0;
    r.For(3000);
    CHECK(r.in.game->floor == -1);
}

TEST_CASE("map floor: the board keeps the last sample, cleared without a player 2") {
    F::Board b;
    CHECK_FALSE(b.Get());
    F::Sample s;
    s.p2 = true;
    s.scene = "Temple";
    s.p2_y = 85.0f;
    b.Set(s);
    REQUIRE(b.Get());
    CHECK(b.Get()->scene == "Temple");
    CHECK(b.Get()->p2_y == doctest::Approx(85.0f));
    b.Clear();
    CHECK_FALSE(b.Get());
}

// ---- Round 2 (review 1: B1 floor edges and DIFFERS, S1 the d-pad before and after the presses) ---------------------

TEST_CASE("map floor: TEST-MATRIX M2, P1 on the Deku Tree's 3F, P2 at the 1F entrance: two presses down to 1F") {
    Run r(1, 121.37f, 100.0f, 2, kSpots, "InsideTheDekuTree");
    REQUIRE(r.in.floors != nullptr);
    CHECK(F::FloorOf(*r.in.floors, 121.37f) == 2);
    CHECK(F::FloorOf(*r.in.floors, 100.0f) == 0);
    r.For(3000);
    CHECK(r.down_edges == 2);
    CHECK(r.up_edges == 0);
    CHECK(r.in.game->floor == 0);
    CHECK(r.Logged("came up (player 2's menu) on 3F (floors B2 to 3F)"));
    CHECK(r.Logged("player 1 is on 3F (agrees"));
    CHECK(r.Logged("2 presses of the d-pad's down to 1F"));
    CHECK(r.Logged("on player 2's floor 1F now (2 presses)"));
}

TEST_CASE("map floor: M7, both players at the Shadow Temple's B3 entrance (a floor's edge): no press") {
    // exactly at B3's TransY: both B3 by the rule, the page on B3
    Run a(1, 49.3423195f, 49.3423195f, -3, kSpots, "ShadowTemple");
    REQUIRE(a.in.floors != nullptr);
    CHECK(F::FloorOf(*a.in.floors, 49.3423195f) == -3);
    a.For(3000);
    CHECK(a.up_edges + a.down_edges == 0);
    CHECK(a.Logged("already on her floor"));
    // a hair under it: the rule reads both on B4, the game's page is on B3 (right). Round 1 pressed down to B4 here.
    Run b(1, 49.34f, 49.34f, -3, kSpots, "ShadowTemple");
    CHECK(F::FloorOf(*b.in.floors, 49.34f) == -4);
    b.For(3000);
    CHECK(b.up_edges + b.down_edges == 0);
    CHECK(b.in.game->floor == -3);
    CHECK(b.Logged("DIFFERS"));
    CHECK(b.Logged("the game's floor kept: same floor as player 1 by the rule"));
    // only her feet a hair under it, his exactly on it: they stand at one height, no press
    Run c(1, 49.3423195f, 49.34f, -3, kSpots, "ShadowTemple");
    c.For(3000);
    CHECK(c.up_edges + c.down_edges == 0);
    CHECK(c.Logged("agrees"));
    CHECK(c.Logged("the game's floor kept: both players stand at one height"));
    // his feet a hair under it, hers on it: the page is already on her B3
    Run d(1, 49.34f, 49.3423195f, -3, kSpots, "ShadowTemple");
    d.For(3000);
    CHECK(d.up_edges + d.down_edges == 0);
    CHECK(d.Logged("already on her floor"));
}

TEST_CASE("map floor: P1 inside B3, P2 a hair under B3's height (its entrance): no press to B4") {
    Run r(1, 60.0f, 49.34f, -3, kSpots, "ShadowTemple");   // (P1 B3 by the rule = the page, P2 B4 by the rule)
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.in.game->floor == -3);
    CHECK(r.Logged("agrees"));
    CHECK(r.Logged("the game's floor kept: player 2 stands at the edge of the page's floor"));
    // well under it (on B4's own floor): she gets B4
    Run b(1, 60.0f, 20.0f, -3, kSpots, "ShadowTemple");
    b.For(3000);
    CHECK(b.down_edges == 1);
    CHECK(b.in.game->floor == -4);
}

TEST_CASE("map floor: same floor by the rule, the page elsewhere: the game's floor kept") {
    Run r(1, 85.0f, 86.0f, 1);   // (both B1 by the rule, the page on 2F)
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.in.game->floor == 1);
    CHECK(r.Logged("the game's floor kept: same floor as player 1 by the rule"));
}

TEST_CASE("map floor: the rule DIFFERS from the game for player 1: no press") {
    Run r(1, 125.0f, 85.0f, 0);   // (P1 2F by the rule, the page on 1F, P2 B1)
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.in.game->floor == 0);
    CHECK(r.Logged("DIFFERS: the page did not open on player 1's floor"));
    CHECK(r.Logged("the game's floor kept: the rule DIFFERS from the game here"));
    // (and in log mode: the same, no presses)
    Run l(1, 125.0f, 85.0f, 0);
    l.in.mode = F::Mode::log;
    l.For(3000);
    CHECK(l.up_edges + l.down_edges == 0);
    CHECK(l.Logged("the rule DIFFERS from the game here"));
}

TEST_CASE("map floor: no floor read for player 1: the game's floor kept") {
    Run r(1, NAN, 85.0f, 1);
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("no floor read for player 1"));
}

TEST_CASE("map floor: log mode says what it would press") {
    Run r(1, 125.0f, 85.0f, 1);
    r.in.mode = F::Mode::log;
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("on, it would press the d-pad's down 2 times to B1"));
    Run u(1, 85.0f, 141.0f, -1);
    u.in.mode = F::Mode::log;
    u.For(3000);
    CHECK(u.up_edges + u.down_edges == 0);
    CHECK(u.Logged("on, it would press the d-pad's up 3 times to 3F"));
}

TEST_CASE("map floor: a player's d-pad as the page comes up: no presses at all") {
    Run r(1, 125.0f, 85.0f, 1);
    r.For(100);
    r.in.players_dpad = true;   // (they browse the floors before the settle is over)
    r.For(50);
    r.in.players_dpad = false;
    r.For(3000);
    CHECK(r.up_edges + r.down_edges == 0);
    CHECK(r.Logged("as the Map page came up: left to them"));
    CHECK(r.planner.Now() == F::Planner::State::done);
}

TEST_CASE("map floor: a player's d-pad after the presses: no retry") {
    Run r(1, 125.0f, 85.0f, 1);
    // the page does not follow: after the 2 presses it waits in verify
    for (int i = 0; i < 400 && r.planner.Now() != F::Planner::State::verify; i++) r.For(16, /*move=*/false);
    REQUIRE(r.planner.Now() == F::Planner::State::verify);
    CHECK(r.down_edges == 2);
    r.in.players_dpad = true;
    r.For(50, /*move=*/false);
    r.in.players_dpad = false;
    r.For(3000, /*move=*/false);
    CHECK(r.down_edges == 2);
    CHECK(r.Logged("after the presses: left to them"));
    CHECK_FALSE(r.Logged("pressing again"));
}

TEST_CASE("map floor: the per-show and per-run line caps") {
    CHECK(F::kLinesPerShow >= 4);   // (a page show says at most 3: the probe, a retry, the outcome)
    CHECK(F::kLinesPerRun >= 100 * 3);
    CHECK(F::kSameHeight > 0.0f);
    CHECK(F::kSameHeight < 6.0f);   // (under the closest two floors in floors.txt: Ganon's Castle's, 6.3 apart)
}

TEST_CASE("map floor: after a menu we pressed in closes, player 1's minimap floor is read twice") {
    F::CloseCheck c;
    const F::GameFloors his{2, 5, -2}, hers{0, 5, -2};
    CHECK_FALSE(c.Step(false, 0, his, 2));   // (not armed: nothing)
    c.Arm();
    CHECK(c.Armed());
    CHECK_FALSE(c.Step(true, 100, hers, 2));   // (the menu still up)
    CHECK_FALSE(c.Step(false, 200, his, 2));   // closed at 200
    CHECK_FALSE(c.Step(false, 200 + 1499, his, 2));
    const auto a = c.Step(false, 200 + 1500, his, 2);
    REQUIRE(a);
    CHECK(a->find("(1500 ms): the HUD's floor (player 1's minimap) is 3F = his by the rule (3F): put back") !=
          std::string::npos);
    CHECK_FALSE(c.Step(false, 200 + 3000, his, 2));
    const auto b = c.Step(false, 200 + 5000, hers, 2);
    REQUIRE(b);
    CHECK(b->find("(5000 ms): the HUD's floor (player 1's minimap) is 1F, NOT his by the rule (3F)") !=
          std::string::npos);
    CHECK(b->find("default to log") != std::string::npos);
    CHECK_FALSE(c.Armed());
    CHECK_FALSE(c.Step(false, 200 + 9000, hers, 2));
}

TEST_CASE("map floor: the after-close check waits for the menu to close again, and says what it could not read") {
    F::CloseCheck c;
    c.Arm();
    CHECK_FALSE(c.Step(false, 0, std::nullopt, 2));   // closed at 0
    CHECK_FALSE(c.Step(true, 1000, std::nullopt, 2));   // opened again before the first check
    CHECK_FALSE(c.Step(false, 2000, std::nullopt, 2));   // closed at 2000
    CHECK_FALSE(c.Step(false, 3000, std::nullopt, 2));
    const auto a = c.Step(false, 3500, std::nullopt, 2);
    REQUIRE(a);
    CHECK(a->find("the HUD's floor not read") != std::string::npos);
    const auto b = c.Step(false, 7000, F::GameFloors{0, 5, -2}, std::nullopt);
    REQUIRE(b);
    CHECK(b->find("player 1's floor by the rule not read") != std::string::npos);
    // armed again by a new menu's presses
    c.Arm();
    CHECK(c.Armed());
}

// ---- Round 3 (review 2, B3: the height rule away from the room entrances; TEST-MATRIX D-B035b M8) ------------------
// coop_rooms.txt placements whose rule floor is not their room's own MapParam floor. They are ACTOR placements (review
// 3, B4); the ones used here are where a player can stand, checked in the game's scene file by
// tools/check_spots.py (round 4): Deku room 2's grass, Shadow room 17's ledge pots. The tests fix what the module DOES
// there; whether that is right is the game's call (height or room), which M8 (a) / M8c decide in a round.

// floors.txt's Gerudo Training Ground and Ganon's Castle lines (rc2hud-8's, from the game's MapParam), for M8d: the two
// dungeons whose MapParam has no MapMode (round 4: never pressed in).
constexpr const char* kGtg = "dungeon GerudoTrainingGround 0 86 104.996078\n";
constexpr const char* kGanon =
    "dungeon InsideGanonCastle 0 103.752228 129.92186 136.234161 143.236694 149.64827 156.166138 170.995438\n";

TEST_CASE("map floor: the feet heights end every probe line, not read for none") {
    CHECK(F::Height(104.91f) == "104.91");
    CHECK(F::Height(-47.1482544f) == "-47.15");
    CHECK(F::Height(NAN) == "not read");
    CHECK(F::Height(INFINITY) == "not read");
    Run r(1, 121.37f, 100.0f, 2, kSpots, "InsideTheDekuTree");
    r.For(3000);
    REQUIRE_FALSE(r.logs.empty());
    const std::string& probe = r.logs.front();
    CHECK(probe.find("came up (player 2's menu)") != std::string::npos);
    const std::string tail = " [feet y: player 1 121.37, player 2 100.00]";
    REQUIRE(probe.size() > tail.size());
    CHECK(probe.substr(probe.size() - tail.size()) == tail);   // (the very end of the line)
    CHECK(probe.find("2 presses of the d-pad's down to 1F [feet y: player 1 121.37, player 2 100.00]") !=
          std::string::npos);
    // (only the probe line carries them: the outcome line after the presses does not)
    CHECK(r.Logged("on player 2's floor 1F now (2 presses)"));
    CHECK_FALSE(r.logs.back().find("[feet y:") != std::string::npos);
    // every kept reason, and log mode, end with them too; a height not read says so
    Run n(1, NAN, 85.0f, 1);
    n.For(3000);
    CHECK(n.Logged("no floor read for player 1, so the rule cannot be checked here [feet y: player 1 not read, "
                   "player 2 85.00]"));
    Run e(1, 49.34f, 49.34f, -3, kSpots, "ShadowTemple");
    e.For(3000);
    CHECK(e.Logged("same floor as player 1 by the rule [feet y: player 1 49.34, player 2 49.34]"));
    Run l(1, 125.0f, 85.0f, 1);
    l.in.mode = F::Mode::log;
    l.For(3000);
    CHECK(l.Logged("would press the d-pad's down 2 times to B1) [feet y: player 1 125.00, player 2 85.00]"));
    Run p(0, 85.0f, 125.0f, 0);
    p.For(3000);
    CHECK(p.Logged("player 1's menu: the game's floor kept [feet y: player 1 85.00, player 2 125.00]"));
}

TEST_CASE("map floor: M8 (a), player 1's own menu at the Deku Tree's room-2 spot decides height or room, no presses") {
    // room 2 is a 2F-only room (MapParam), its placement at y 104.91 is 1.59 under 2F's TransY 106.5: 1F by the rule
    Run probe(0, 104.91f, 104.91f, 1, kSpots, "InsideTheDekuTree");
    REQUIRE(probe.in.floors != nullptr);
    CHECK(F::FloorOf(*probe.in.floors, 104.91f) == 0);
    CHECK(104.91f < probe.in.floors->y[3] - F::kSameHeight);   // (outside the edge band: the room reading's case)
    // the game opens his page on 2F (it uses the room): the line says DIFFERS
    probe.For(3000);
    CHECK(probe.up_edges + probe.down_edges == 0);
    CHECK(probe.in.game->floor == 1);
    CHECK(probe.Logged("came up (player 1's menu) on 2F (floors B2 to 3F); by the floor rule player 1 is on 1F (DIFFERS"));
    CHECK(probe.Logged("player 1's menu: the game's floor kept [feet y: player 1 104.91, player 2 104.91]"));
    // the game opens it on 1F (it uses height, as the rule): the line says agrees
    Run height(0, 104.91f, 104.91f, 0, kSpots, "InsideTheDekuTree");
    height.For(3000);
    CHECK(height.up_edges + height.down_edges == 0);
    CHECK(height.Logged("on 1F (floors B2 to 3F); by the floor rule player 1 is on 1F (agrees"));
    // feet settled at or over 2F's TransY: the rule says 2F, so the line cannot tell height from room (M8 (a) retried)
    Run high(0, 106.6f, 106.6f, 1, kSpots, "InsideTheDekuTree");
    high.For(3000);
    CHECK(high.Logged("player 1 is on 2F (agrees"));
    CHECK(high.Logged("[feet y: player 1 106.60, player 2 106.60]"));
}

TEST_CASE("map floor: M8 (b), P1 in room 1 at 109.30, P2 in room 2 at 104.91: one press down to 1F, none in log mode") {
    // (review 2's probe_test: right if the game uses height, M8 (a) agrees; the regression if it uses the room)
    Run r(1, 109.30f, 104.91f, 1, kSpots, "InsideTheDekuTree");
    CHECK(F::FloorOf(*r.in.floors, 109.30f) == 1);
    r.For(3000);
    CHECK(r.down_edges == 1);
    CHECK(r.up_edges == 0);
    CHECK(r.in.game->floor == 0);
    CHECK(r.Logged("came up (player 2's menu) on 2F (floors B2 to 3F); by the floor rule player 1 is on 2F (agrees"));
    CHECK(r.Logged("player 2 on 1F; 1 press of the d-pad's down to 1F [feet y: player 1 109.30, player 2 104.91]"));
    CHECK(r.Logged("on player 2's floor 1F now (1 press)"));
    // the fallback (M8 (a) DIFFERS): the default becomes log; the same spot then presses nothing and says it
    Run l(1, 109.30f, 104.91f, 1, kSpots, "InsideTheDekuTree");
    l.in.mode = F::Mode::log;
    l.For(3000);
    CHECK(l.up_edges + l.down_edges == 0);
    CHECK(l.in.game->floor == 1);
    CHECK(l.Logged("on, it would press the d-pad's down 1 time to 1F) [feet y: player 1 109.30, player 2 104.91]"));
}

TEST_CASE("map floor: M8 (a) and (b), the feet bands: 104.4 to 106.0 is 1F by the rule and outside every edge band") {
    // (round 4, review 3 B4: a fall under 104.4 or feet settled over 106.0 make the step not valid; the band itself must
    // read 1F and must not touch 2F's edge band, so a valid line always tests the height-or-room question)
    const F::Table t = F::ParseFloors(kSpots);
    const F::Floors* deku = F::Find(t, "InsideTheDekuTree");
    REQUIRE(deku != nullptr);
    for (float y = 104.4f; y <= 106.0f; y += 0.05f) CHECK(F::FloorOf(*deku, y) == 0);
    CHECK(F::FloorOf(*deku, 106.0f) == 0);
    CHECK(106.0f <= deku->y[3] - F::kSameHeight);   // (2F's TransY 106.5 less the edge band)
    CHECK(104.4f > deku->y[2]);                     // (1F's TransY 93.5: the whole band is 1F, none of it B1)
    // (b): player 1's band 108.8 to 109.8 is 2F, at least 0.5 over 2F's TransY
    for (float y = 108.8f; y <= 109.8f; y += 0.05f) CHECK(F::FloorOf(*deku, y) == 1);
    CHECK(108.8f >= deku->y[3] + F::kSameHeight);
    // every pair of (b)'s bands presses once down to 1F (agrees for player 1, she is 1F, 2.8 or more apart). Her band
    // ends under 106.0: from 106.0 on she is within kSameHeight under the page's floor (2F) and the edge branch keeps it
    for (const float p1 : {108.8f, 109.30f, 109.8f})
        for (const float p2 : {104.4f, 104.91f, 105.9f}) {
            Run r(1, p1, p2, 1, kSpots, "InsideTheDekuTree");
            r.For(3000);
            CHECK(r.down_edges == 1);
            CHECK(r.up_edges == 0);
            CHECK(r.in.game->floor == 0);
        }
    Run edge(1, 109.30f, 106.0f, 1, kSpots, "InsideTheDekuTree");
    edge.For(3000);
    CHECK(edge.up_edges + edge.down_edges == 0);
    CHECK(edge.Logged("player 2 stands at the edge of the page's floor"));
}

TEST_CASE("map floor: M8c, the Shadow Temple's room 17 (B4 only) ledge at 52.55 reads B3: player 1's menu, no presses") {
    // (round 4, review 3 B4: replaces the room-1 points at 80.35, which are the pit's void-out volume)
    Run room(0, 52.55f, 52.55f, -4, kSpots, "ShadowTemple");   // (the game opens his page on B4: it uses the room)
    REQUIRE(room.in.floors != nullptr);
    CHECK(F::FloorOf(*room.in.floors, 52.55f) == -3);
    CHECK(52.55f - room.in.floors->y[1] > 3.2f);   // (3.21 over B3's TransY 49.342)
    room.For(3000);
    CHECK(room.up_edges + room.down_edges == 0);
    CHECK(room.in.game->floor == -4);
    CHECK(room.Logged("came up (player 1's menu) on B4 (floors B4 to B1); by the floor rule player 1 is on B3 (DIFFERS"));
    CHECK(room.Logged("player 1's menu: the game's floor kept [feet y: player 1 52.55, player 2 52.55]"));
    Run height(0, 52.55f, 52.55f, -3, kSpots, "ShadowTemple");   // (the game opens it on B3: it uses height)
    height.For(3000);
    CHECK(height.up_edges + height.down_edges == 0);
    CHECK(height.Logged("on B3 (floors B4 to B1); by the floor rule player 1 is on B3 (agrees"));
    // the valid band 49.85 to 54.0 is B3 and 0.5 or more over B3's TransY (review 3's 49.84 is 0.498 over); a fall to
    // the room's 42.0 floor reads B4 (the line then says `player 1 is on B4`: not valid)
    for (float y = 49.85f; y <= 54.0f; y += 0.1f) CHECK(F::FloorOf(*room.in.floors, y) == -3);
    CHECK(49.85f >= room.in.floors->y[1] + F::kSameHeight);
    CHECK_FALSE(49.84f >= room.in.floors->y[1] + F::kSameHeight);
    Run fell(0, 42.05f, 52.55f, -4, kSpots, "ShadowTemple");
    fell.For(3000);
    CHECK(fell.Logged("player 1 is on B4 (agrees"));
    CHECK(fell.up_edges + fell.down_edges == 0);
    // the second ledge (51.05, 1.71 over B3's TransY): B3 too
    CHECK(F::FloorOf(*room.in.floors, 51.05f) == -3);
    CHECK(F::FloorOf(*room.in.floors, 50.55f) == -3);
}

TEST_CASE("map floor: M8c's risk case, P1 on room 17's floor at 42.0, P2 on its ledge at 52.55: one press up to B3") {
    // (the standable replacement for review 2's Shadow case: right if the game uses height, wrong if it uses the room,
    // where her page was already right on B4; log mode, the fallback, presses nothing)
    Run r(1, 42.00f, 52.55f, -4, kSpots, "ShadowTemple");
    r.For(3000);
    CHECK(r.up_edges == 1);
    CHECK(r.down_edges == 0);
    CHECK(r.in.game->floor == -3);
    CHECK(r.Logged("on B4 (floors B4 to B1); by the floor rule player 1 is on B4 (agrees"));
    CHECK(r.Logged("player 2 on B3; 1 press of the d-pad's up to B3 [feet y: player 1 42.00, player 2 52.55]"));
    Run l(1, 42.00f, 52.55f, -4, kSpots, "ShadowTemple");
    l.in.mode = F::Mode::log;
    l.For(3000);
    CHECK(l.up_edges + l.down_edges == 0);
    CHECK(l.Logged("on, it would press the d-pad's up 1 time to B3)"));
}

TEST_CASE("map floor: M8d, Gerudo Training Ground and Ganon's Castle (no MapMode): the probe line, never a press") {
    // (round 4, review 3 B4: without the gate, round 3 pressed P2's page up to 2F here)
    Run g(1, 99.25f, 109.75f, 0, kGtg, "GerudoTrainingGround");
    REQUIRE(g.in.floors != nullptr);
    g.For(3000);
    CHECK(g.up_edges + g.down_edges == 0);
    CHECK(g.in.game->floor == 0);
    CHECK(g.Logged("came up (player 2's menu) on 1F (floors 1F to 2F); by the floor rule player 1 is on 1F (agrees"));
    CHECK(g.Logged("player 2 on 2F; the game's floor kept: this dungeon's MapParam has no MapMode (no floor tabs "
                   "[inference]): never pressed here [feet y: player 1 99.25, player 2 109.75]"));
    Run e(1, 99.25f, 109.75f, 0, kGtg, "GerudoTrainingGround_Adult");   // (the scene's era name)
    e.For(3000);
    CHECK(e.up_edges + e.down_edges == 0);
    Run l(1, 99.25f, 109.75f, 0, kGtg, "GerudoTrainingGround");
    l.in.mode = F::Mode::log;
    l.For(3000);
    CHECK(l.up_edges + l.down_edges == 0);
    CHECK(l.Logged("never pressed here"));
    CHECK_FALSE(l.Logged("would press"));
    // Ganon's Castle: P1 on 1F (110), P2 on 5F (150): no press either
    Run c(1, 110.0f, 150.0f, 0, kGanon, "InsideGanonCastle");
    REQUIRE(c.in.floors != nullptr);
    c.For(3000);
    CHECK(c.up_edges + c.down_edges == 0);
    CHECK(c.in.game->floor == 0);
    CHECK(c.Logged("player 2 on 5F; the game's floor kept: this dungeon's MapParam has no MapMode"));
    // player 1's menu there: as everywhere
    Run p(0, 99.25f, 109.75f, 0, kGtg, "GerudoTrainingGround");
    p.For(3000);
    CHECK(p.Logged("player 1's menu: the game's floor kept"));
    // the 10 dungeons with MapMode still press (M2's case)
    Run m2(1, 121.37f, 100.0f, 2, kSpots, "InsideTheDekuTree");
    m2.For(3000);
    CHECK(m2.down_edges == 2);
}

TEST_CASE("map floor: kNoFloorTabs, set from the dungeon's name as floors.txt is read") {
    CHECK_FALSE(F::HasFloorTabs("GerudoTrainingGround"));
    CHECK_FALSE(F::HasFloorTabs("InsideGanonCastle"));
    for (const char* d : {"BottomOfTheWell", "DodongoCavern", "FireTemple", "ForestTemple", "IceCavern",
                          "InsideJabuJabuBelly", "InsideTheDekuTree", "ShadowTemple", "SpiritTemple", "WaterTemple"})
        CHECK(F::HasFloorTabs(d));
    CHECK(F::HasFloorTabs("GerudoTrainingGround_Adult"));   // (names are bare in floors.txt; Find strips the era)
    const F::Table t = F::ParseFloors(std::string(kGtg) + kGanon + kSpots);
    REQUIRE(t.size() == 4);
    CHECK_FALSE(t.at("GerudoTrainingGround").tabs);
    CHECK_FALSE(t.at("InsideGanonCastle").tabs);
    CHECK(t.at("InsideTheDekuTree").tabs);
    CHECK(t.at("ShadowTemple").tabs);
    CHECK(F::Find(t, "InsideGanonCastle_Adult") == &t.at("InsideGanonCastle"));
    // the game's floor table check is unchanged by the flag (Same compares lowest and count only)
    CHECK(F::Same(t.at("GerudoTrainingGround"), F::GameFloors{0, 2, 0}));
}
