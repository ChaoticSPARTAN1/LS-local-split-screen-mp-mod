// Tests for local co-op's shared hearts (lichii/hook/coop_local_hearts.h).
#include <doctest/doctest.h>

#include <vector>

#include "coop_local_hearts.h"
#include "coop_local_life_copy.h"

namespace {

using namespace CoopLocalHearts;

std::vector<Seat> Two(std::int32_t p1, std::int32_t p2, std::int32_t most = 12, bool lethal = false) {
    return {{0, p1, most, false}, {1, p2, most, lethal}};
}
// Applies the writes, as the game's entries would then hold them.
void Apply(std::vector<Seat>& seats, const Out& o) {
    for (const Write& w : o.writes)
        for (Seat& s : seats)
            if (s.player == w.player) s.life = w.life;
}

}  // namespace

TEST_CASE("own hearts survive a transfer only for a newly constructed copy of P1's life") {
    RetainedLife h;
    h.Remember(20, 200, 12, 12, true);
    SUBCASE("Crater P1 fall leaves P2 full after native penalty") {
        h.Transfer(true);
        CHECK_FALSE(h.Replacement(20, 200, 12, 12, 12));
        h.Absent();
        CHECK(h.Replacement(21, 201, 8, 8, 12) == 12);
        CHECK_FALSE(h.Replacement(21, 201, 8, 8, 12));
    }
    SUBCASE("Fire Temple exit retains the last real hit even if addresses repeat") {
        h.Transfer(true);
        h.Remember(20, 200, 2, 12, false);
        h.Absent();
        h.PassageBegan();
        CHECK(h.Replacement(20, 200, 8, 8, 12) == 2);
    }
    SUBCASE("P2 fall keeps the post-penalty value when recreated beside P1") {
        h.Remember(20, 200, 8, 12, true);
        h.Transfer();
        h.Remember(20, 200, 8, 12, false);
        h.Absent();
        CHECK(h.Replacement(21, 201, 12, 12, 12) == 8);
    }
    SUBCASE("unrelated load or session") {
        h.Transfer();
        h.PassageBegan();
        CHECK_FALSE(h.Replacement(21, 201, 8, 8, 12));
    }
    SUBCASE("settled without replacement") {
        h.Transfer(true);
        for (int i = 0; i < 4; ++i) h.Remember(20, 200, 12, 12, true);
        h.Absent();
        CHECK_FALSE(h.Replacement(21, 201, 8, 8, 12));
    }
    SUBCASE("no intervening damage, capacity change or death is overwritten") {
        h.Transfer(true);
        h.Absent();
        SUBCASE("hit since construction") { CHECK_FALSE(h.Replacement(21, 201, 8, 6, 12)); }
        SUBCASE("container obtained") { CHECK_FALSE(h.Replacement(21, 201, 8, 8, 16)); }
        SUBCASE("dead") { CHECK_FALSE(h.Replacement(21, 201, 8, 0, 12)); }
        SUBCASE("lethal guard, shared pool or disconnect") {
            h.Clear();
            CHECK_FALSE(h.Replacement(21, 201, 8, 8, 12));
        }
        CHECK_FALSE(h.Replacement(21, 201, 8, 8, 12));
    }
}

TEST_CASE("shared hearts: the native P1 fall charges the pool once across P2 recreation") {
    Pool pool;
    CHECK(pool.Step(true, Two(12, 12)).pool == 12);
    SUBCASE("native penalty during absence") {
        const auto absent = pool.Step(true, {{0, 8, 12, false}});
        CHECK_FALSE(absent.pool);
        CHECK(absent.writes.empty());
    }
    SUBCASE("penalty while still together") {
        CHECK(pool.Step(true, Two(8, 12)).pool == 8);
    }
    SUBCASE("P2 penalty before deletion") {
        const auto cost = pool.Step(true, Two(12, 8));
        CHECK(cost.pool == 8);
        CHECK(cost.writes == std::vector<Write>{{0, 8}});
        CHECK_FALSE(pool.Step(true, {{0, 8, 12, false}}).pool);
    }
    CHECK(pool.Step(true, Two(8, 8)).pool == 8);
    CHECK(pool.Step(true, Two(8, 8)).writes.empty());
}

TEST_CASE("first recovery tutorial reconciles the native gain before a delayed disappearance") {
    FirstHeart intro;
    std::array<FirstHeart::Player, 2> actors{{{10, 100, 6, 12}, {20, 200, 5, 12}}};
    intro.Begin(0, {40, 42});
    CHECK(intro.Step(actors, true, 1000, 0, 0).collector == -1);
    actors[1].life = 9;
    CHECK(intro.Step(actors, true, 19000, 0, 0).collector == -1);
    SUBCASE("one matching award, then normal duplicate correction") {
        const auto match = intro.Step(actors, false, 19700, 4, 42);
        CHECK(match.collector == 0);
        CHECK(!match.received);
        CHECK(match.partner_before == 5);
        CHECK(!intro.Active());
        OtherHeart other;
        other.Step(200, 5, 12, false, false);
        for (int i = 0; i < 30; ++i) other.Step(200, 9, 12, false, false);
        CHECK(other.Step(200, 9, 12, true, false, match.partner_before) == 9);
        CHECK(other.Step(200, 9, 12, false, false) == 9);
        CHECK(other.Step(200, 9, 12, false, false) == 5);
    }
    SUBCASE("shared award detected when both have already gained health") {
        actors[0].life = 10;
        const auto match = intro.Step(actors, false, 19700, 4, 42);
        CHECK(match.received);
        CHECK(match.partner_before == 5);
    }
    SUBCASE("different heart") { CHECK(intro.Step(actors, false, 19700, 4, 43).collector == -1); }
    SUBCASE("second pickup") { CHECK(intro.Step(actors, false, 19700, 8, 42).collector == -1); }
    SUBCASE("delayed removal with a recent wrong-partner gain") {
        const auto match = intro.Step(actors, false, 20600, 4, 42);
        CHECK(match.collector == 0);
        CHECK(match.partner_before == 5);
    }
    SUBCASE("old gain cannot remove health from partner") {
        const auto match = intro.Step(actors, false, 22200, 4, 42);
        CHECK(match.partner_before == 0);
    }
    SUBCASE("delayed matching removal after collector gain and a long tutorial") {
        actors[0].life = 10;
        intro.Step(actors, true, 19100, 0, 0);
        intro.Step(actors, true, 93100, 0, 0);
        for (int n = 1; n <= 9; ++n) intro.Step(actors, false, 93100 + n * 20, 0, 0);
        const auto match = intro.Step(actors, false, 93300, 4, 42);
        CHECK(match.received);
        CHECK(match.partner_before == 0);
    }
    SUBCASE("no removal during settle") {
        for (int n = 1; n <= 16; ++n) intro.Step(actors, false, 19000 + n * 20, 0, 0);
        CHECK(intro.Step(actors, false, 19340, 0, 0).canceled != nullptr);
        CHECK_FALSE(intro.Active());
    }
    SUBCASE("hut replay at 1251 ms from native credit to the matching removal") {
        actors[1].life = 6;
        intro.Begin(0, {40, 42});
        intro.Step(actors, true, 1000, 0, 0);
        actors[0].life = 10;
        intro.Step(actors, true, 2000, 0, 0);
        const auto match = intro.Step(actors, false, 3251, 4, 42);
        CHECK(match.received);
        CHECK(match.partner_before == 0);
    }
    SUBCASE("damage") {
        actors[1].life = 8;
        CHECK(intro.Step(actors, false, 19700, 4, 42).collector == -1);
    }
    SUBCASE("actor replaced") {
        actors[0].actor = 30;
        CHECK(intro.Step(actors, false, 19700, 4, 42).collector == -1);
    }
    SUBCASE("entry replaced") {
        actors[1].entry = 201;
        CHECK(intro.Step(actors, false, 19700, 4, 42).collector == -1);
    }
    SUBCASE("native credit went to P2 and belongs there") {
        intro.Begin(1, {42});
        actors[1].life = 5;
        intro.Step(actors, true, 1000, 0, 0);
        actors[1].life = 9;
        const auto match = intro.Step(actors, false, 19700, 4, 42);
        CHECK(match.collector == 1);
        CHECK(match.received);
        CHECK(match.partner_before == 0);
    }
}

TEST_CASE("local hearts: the switch, on unless 0 or off") {
    CHECK(AllowedFrom(nullptr));
    CHECK(AllowedFrom("1"));
    CHECK_FALSE(AllowedFrom("0"));
    CHECK_FALSE(AllowedFrom("off"));
}

TEST_CASE("local hearts: own hearts, or one Link alone, writes nothing") {
    Pool p;
    CHECK(p.Step(false, Two(12, 8)).writes.empty());
    CHECK_FALSE(p.Step(false, Two(12, 8)).pool.has_value());
    CHECK(p.Step(true, {{0, 12, 12, false}}).writes.empty());
    CHECK(p.Step(true, {}).writes.empty());
    CHECK(p.Step(true, {{1, 12, 12, false}, {2, 8, 12, false}}).writes.empty());   // (no player 1)
}

TEST_CASE("local hearts: the pool starts from player 1's hearts, a full new Link heals nobody") {
    Pool p;
    auto seats = Two(6, 12);
    const Out o = p.Step(true, seats);
    CHECK(o.started);
    REQUIRE(o.pool.has_value());
    CHECK(*o.pool == 6);
    REQUIRE(o.writes.size() == 1);
    CHECK(o.writes[0] == Write{1, 6});
    Apply(seats, o);
    const Out again = p.Step(true, seats);
    CHECK_FALSE(again.started);
    CHECK(again.writes.empty());
}

TEST_CASE("local hearts: a hit on either Link takes from both, a heart on either gives to both") {
    Pool p;
    auto seats = Two(12, 12);
    Apply(seats, p.Step(true, seats));
    seats[1].life = 8;   // player 2 hit for a heart
    Out o = p.Step(true, seats);
    CHECK(*o.pool == 8);
    REQUIRE(o.writes.size() == 1);
    CHECK(o.writes[0] == Write{0, 8});
    Apply(seats, o);
    seats[0].life = 6;   // player 1 hit for half a heart
    o = p.Step(true, seats);
    CHECK(*o.pool == 6);
    CHECK(o.writes == std::vector<Write>{{1, 6}});
    Apply(seats, o);
    seats[1].life = 10;   // player 2 picks up a heart
    o = p.Step(true, seats);
    CHECK(*o.pool == 10);
    CHECK(o.writes == std::vector<Write>{{0, 10}});
    Apply(seats, o);
    // both in the same frame: both count
    seats[0].life = 8, seats[1].life = 9;
    o = p.Step(true, seats);
    CHECK(*o.pool == 7);
    CHECK(o.writes == std::vector<Write>{{0, 7}, {1, 7}});
    Apply(seats, o);
    // never above player 1's most
    seats[0].life = 12, seats[1].life = 12;
    o = p.Step(true, seats);
    CHECK(*o.pool == 12);
}

TEST_CASE("local hearts: the pool empties through player 1 only, an extra Link keeps its last quarter") {
    Pool p;
    auto seats = Two(2, 2);
    Apply(seats, p.Step(true, seats));
    seats[0].life = 0;   // player 1's lethal hit (the game's own)
    Out o = p.Step(true, seats);
    CHECK(*o.pool == 0);
    CHECK(o.emptied);
    CHECK(o.writes == std::vector<Write>{{1, 1}});
    // player 2's lethal hit, held back by moments' guard at 1 quarter: the pool empties, player 1 written 0
    Pool q;
    auto two = Two(4, 4);
    Apply(two, q.Step(true, two));
    two[1].life = 1;
    two[1].lethal = true;
    o = q.Step(true, two);
    CHECK(*o.pool == 0);
    CHECK(o.emptied);
    CHECK(o.writes == std::vector<Write>{{0, 0}});
    Apply(two, o);
    two[1].lethal = false;
    o = q.Step(true, two);
    CHECK(o.writes.empty());
    CHECK_FALSE(o.emptied);
    // the game's continue fills player 1 again: player 2 follows
    two[0].life = 12;
    o = q.Step(true, two);
    CHECK(*o.pool == 12);   // (the pool 0, player 1 +12, player 2 still at its kept quarter as written)
    CHECK(o.writes == std::vector<Write>{{1, 12}});
}

TEST_CASE("local hearts: a Link made again starts the pool again from player 1, each Link at most its own most") {
    Pool p;
    auto seats = Two(8, 8);
    Apply(seats, p.Step(true, seats));
    // player 2 gone (a scene change), then made again with full hearts
    CHECK_FALSE(p.Step(true, {{0, 8, 12, false}}).pool.has_value());
    auto back = Two(8, 12);
    Out o = p.Step(true, back);
    CHECK(o.started);
    CHECK(o.writes == std::vector<Write>{{1, 8}});
    // a heart container for player 1 only (16): player 2 shows at most its own 12
    Pool c;
    std::vector<Seat> s{{0, 16, 16, false}, {1, 12, 12, false}};
    o = c.Step(true, s);
    CHECK(*o.pool == 16);
    CHECK(o.writes.empty());
    Apply(s, o);
    s[1].life = 8;   // player 2 hit for a heart: 16 - 4
    o = c.Step(true, s);
    CHECK(*o.pool == 12);
    CHECK(o.writes == std::vector<Write>{{0, 12}, {1, 12}});   // (the pool 12 is player 2's whole 12)
}

TEST_CASE("local hearts: only a witnessed P2 container during a pickup can advance the native gauge") {
    PartnerContainer watch;
    CHECK_FALSE(watch.Step(true, true, 1, 12, 2, 16)); // joined with a stale maximum
    CHECK_FALSE(watch.Step(true, false, 1, 12, 2, 12));
    CHECK(watch.Step(true, true, 1, 12, 2, 16));
    CHECK_FALSE(watch.Step(true, true, 1, 16, 2, 16)); // already synchronized
    CHECK_FALSE(watch.Step(true, true, 1, 12, 2, 16)); // earlier save, same addresses
    for (int cap = 12; cap <= 76; cap += 4) {
        CHECK_FALSE(watch.Step(true, false, 1, cap, 2, cap));
        CHECK(watch.Step(true, true, 1, cap, 2, cap + 4));
    }
    for (int reason = 0; reason < 6; ++reason) {
        CHECK_FALSE(watch.Step(true, false, 1, 12, 2, 12));
        CHECK_FALSE(watch.Step(reason != 0, reason != 1, reason == 2 ? 3 : 1, 12,
                               reason == 3 ? 4 : reason == 4 ? 1 : 2, reason == 5 ? 20 : 16));
        CHECK_FALSE(watch.Step(true, true, 1, 12, 2, 16));
    }
    CHECK_FALSE(watch.Step(true, true, 1, 80, 2, 80));
    CHECK_FALSE(watch.Step(true, true, 1, 80, 2, 84));
}

TEST_CASE("local hearts: heart container sync awards +1 max heart & full heal to P2 in Own Hearts and raises max in Shared Hearts") {
    CHECK(ContainersAllowedFrom(nullptr));
    CHECK(ContainersAllowedFrom("1"));
    CHECK_FALSE(ContainersAllowedFrom("0"));
    CHECK_FALSE(ContainersAllowedFrom("off"));

    constexpr std::uint64_t kP1Life = 0x1000, kP1Max = 0x1010, kP2Life = 0x2000, kP2Max = 0x2010;
    // Own Hearts: P1 rose 12 -> 16, P2 is alive at 8/12 -> P2 gets max=16 AND healed to 16.
    const ContainerOut own_up = SyncContainer(true, false, true, kP1Life, kP1Max, 16, kP2Life, kP2Max, 8, 12);
    CHECK(own_up.write_most == 16);
    CHECK(own_up.write_life == 16);

    // Own Hearts: P2 is downed/respawning -> max raised to 16 without premature heal.
    const ContainerOut own_down = SyncContainer(true, false, false, kP1Life, kP1Max, 16, kP2Life, kP2Max, 1, 12);
    CHECK(own_down.write_most == 16);
    CHECK_FALSE(own_down.write_life.has_value());

    // Shared Hearts: raises P2 max to 16 so Pool::Step immediately pools P2 up to 16 on the same frame.
    const ContainerOut sh = SyncContainer(true, true, true, kP1Life, kP1Max, 16, kP2Life, kP2Max, 12, 12);
    CHECK(sh.write_most == 16);
    CHECK_FALSE(sh.write_life.has_value());
    Pool p;
    std::vector<Seat> seats{{0, 12, 12, false}, {1, 12, 12, false}};
    Apply(seats, p.Step(true, seats));
    seats[0].life = 16;
    seats[0].most = 16;
    seats[1].most = *sh.write_most;
    const Out po = p.Step(true, seats);
    CHECK(*po.pool == 16);
    CHECK(po.writes == std::vector<Write>{{1, 16}});

    // Edge guards: off switch, same most_entry, P1 <= P2, or > 80 quarters -> no-op.
    CHECK(SyncContainer(false, false, true, kP1Life, kP1Max, 16, kP2Life, kP2Max, 8, 12) == ContainerOut{});
    CHECK(SyncContainer(true, false, true, kP1Life, kP1Max, 16, kP2Life, kP1Max, 8, 12) == ContainerOut{});
    CHECK(SyncContainer(true, false, true, kP1Life, kP1Max, 12, kP2Life, kP2Max, 8, 12) == ContainerOut{});
    CHECK(SyncContainer(true, false, true, kP1Life, kP1Max, 84, kP2Life, kP2Max, 8, 12) == ContainerOut{});
}

TEST_CASE("local hearts: shared pickups add only what the native pool missed") {
    Pool p;
    auto seats = Two(4, 4, 24);
    Apply(seats, p.Step(true, seats));
    const auto step = [&](int pickup) {
        Apply(seats, p.Step(true, seats, pickup));
        CHECK(seats[0].life == seats[1].life);
        return seats[0].life;
    };
    CHECK(step(4) == 4);
    CHECK(step(0) == 4);
    CHECK(step(0) == 8);
    seats[1].life += 4;
    CHECK(step(4) == 12);
    CHECK(step(0) == 12);
    CHECK(step(0) == 12);
    CHECK(step(8) == 12);
    seats[0].life += 4;
    CHECK(step(0) == 16);
    CHECK(step(0) == 20);
    CHECK(step(32) == 20);
    CHECK(step(0) == 20);
    CHECK(step(0) == 24);
}

TEST_CASE("local hearts: pending recovery cannot follow a death, load or replacement actor") {
    Recovery r;
    CHECK(r.Step(1, 8, 16, 0) == 8);
    CHECK(r.Step(1, 8, 16, 4) == 8);
    CHECK(r.Step(2, 8, 16, 0) == 8);
    CHECK(r.Step(2, 8, 16, 0) == 8);
    CHECK(r.Step(2, 8, 16, 4) == 8);
    CHECK(r.Step(2, 0, 16, 0) == 0);
    CHECK(r.Step(2, 0, 16, 4) == 0);
}

TEST_CASE("local hearts: native HUD and save follow the first actor while both are alive") {
    using CoopLocalLifeCopy::NeedsCopy;
    CoopLocalMoments::Life first{10, 11, 12, 3, 12};
    CoopLocalMoments::Life second{20, 21, 22, 10, 12};
    CHECK(NeedsCopy(first, second));
    CHECK(NeedsCopy(second, first));
    CHECK_FALSE(NeedsCopy(std::nullopt, second));
    CHECK_FALSE(NeedsCopy(first, std::nullopt));
    second.entry = first.entry;
    CHECK_FALSE(NeedsCopy(first, second));
    second.entry = 21;
    second.most = 16;
    CHECK_FALSE(NeedsCopy(first, second));
    second.most = first.most;
    second.life = first.life;
    CHECK_FALSE(NeedsCopy(first, second));
    second.life = 0;
    CHECK_FALSE(NeedsCopy(first, second));
    CHECK_FALSE(NeedsCopy(second, first));
}

TEST_CASE("local hearts: two consecutive P2 hearts restore P1 and clamp the second heal") {
    OtherHeart p1;
    Recovery p2;
    p1.Step(1, 6, 12, false, false);
    p2.Step(2, 6, 12, 0);
    // The tutorial credits P1 before the item disappears. Isolated contact
    // and the exact removed actor have already been confirmed by FirstHeart.
    p1.Step(1, 10, 12, true, false, 6);
    p2.Step(2, 6, 12, 4);
    p1.Step(1, 10, 12, false, false);
    p2.Step(2, 6, 12, 0);
    CHECK(p1.Step(1, 10, 12, false, false) == 6);
    CHECK(p2.Step(2, 6, 12, 0) == 10);
    for (int i = 0; i < 20; ++i) p1.Step(1, 6, 12, false, false);
    // In the hut, the next ordinary award was already visible three
    // frames before the actor walk delivered the disappearance.
    CHECK(p1.Gained(10));
    p1.Step(1, 10, 12, false, false, 0, 42);
    for (int i = 0; i < 2; ++i) p1.Step(1, 10, 12, false, false);
    SUBCASE("matching actor") {
        p1.Step(1, 10, 12, true, false, 0, 0, 42);
        p2.Step(2, 10, 12, 4);
        CHECK(p1.Step(1, 10, 12, false, false) == 10);
        p2.Step(2, 10, 12, 0);
        CHECK(p1.Step(1, 10, 12, false, false) == 6);
        CHECK(p2.Step(2, 10, 12, 0) == 12);
    }
    SUBCASE("different item") {
        p1.Step(1, 10, 12, true, false, 0, 0, 43);
        CHECK(p1.Step(1, 10, 12, false, false) == 10);
        CHECK(p1.Step(1, 10, 12, false, false) == 10);
    }
    SUBCASE("too old") {
        for (int i = 0; i < 3; ++i) p1.Step(1, 10, 12, false, false);
        p1.Step(1, 10, 12, true, false, 0, 0, 42);
        CHECK(p1.Step(1, 10, 12, false, false) == 10);
        CHECK(p1.Step(1, 10, 12, false, false) == 10);
    }
}

TEST_CASE("local hearts: Link reaches the spider drop before Saria enters the buffer") {
    OtherHeart p2;
    p2.Step(2, 4, 12, false, false);
    CHECK(p2.Step(2, 8, 12, false, false, 0, 101) == 8);
    CHECK_FALSE(p2.MatchesContact(0, 4, 4));
    CHECK_FALSE(p2.MatchesContact(102, 4, 4));
    CHECK_FALSE(p2.MatchesContact(101, 4, 0));
    CHECK_FALSE(p2.MatchesContact(101, 8, 4));
    SUBCASE("only the separation at disappearance changed") {
        REQUIRE(p2.MatchesContact(101, 4, 4));
        p2.Step(2, 8, 12, true, false, 0, 0, 101);
        CHECK_FALSE(p2.MatchesContact(101, 4, 4));
        p2.Step(2, 8, 12, false, false);
        CHECK(p2.Step(2, 8, 12, false, false) == 4);
    }
    SUBCASE("a hit cancels the prior credit") {
        CHECK(p2.Step(2, 6, 12, true, false, 0, 0, 101) == 6);
        CHECK_FALSE(p2.MatchesContact(101, 4, 4));
    }
    SUBCASE("expired contact") {
        for (int i = 0; i < 5; ++i) p2.Step(2, 8, 12, false, false);
        CHECK_FALSE(p2.MatchesContact(101, 4, 4));
    }
}

TEST_CASE("local hearts: moving a misplaced heart requires an exact, recent native credit") {
    OtherHeart h;
    CHECK(h.Step(1, 10, 12, false, false) == 10);
    CHECK(h.Step(1, 12, 12, true, false) == 12);
    CHECK(h.Step(1, 12, 12, false, false) == 12);
    CHECK(h.Step(1, 12, 12, false, false) == 10);
    for (int kind = 0; kind < 6; ++kind) {
        h = {};
        h.Step(1, 3, 12, false, false);
        h.Step(1, 7, 12, false, false);
        if (kind == 0)
            for (int i = 0; i < 3; ++i) h.Step(1, 7, 12, false, false);
        h.Step(1, 7, 12, true, false);
        const auto entry = kind == 1 ? 2 : 1;
        const auto life = kind == 2 ? 5 : kind == 3 ? 8 : 7;
        const auto most = kind == 4 ? 16 : 12;
        CHECK(h.Step(entry, life, most, false, kind == 5) == life);
        CHECK(h.Step(entry, life, most, false, false) == life);
    }
}
