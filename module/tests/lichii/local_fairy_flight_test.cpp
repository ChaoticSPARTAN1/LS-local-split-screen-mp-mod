// Tests for how a local Saria's own fairy flies in split screen (lichii/hook/coop_local_fairy_flight.h): rest and
// lead by her owner, her owner's own Z-target (and nobody else's), and that no other fairy is ever moved.
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

#include "coop_local_fairy.h"
#include "coop_local_fairy_flight.h"

namespace {

using namespace CoopLocalFairyFlight;
using CoopLocalFairy::Numbers;
using CoopPuppet::Input;
using CoopPuppet::Show;
using CoopPuppet::Target;

constexpr Numbers kLocal{20, 3};   // as CoopLocalSaria::NumberFor(1) with 16 session players and 3 extra seats

Candidate Thing(std::uint64_t id, Vec3 at, std::string name) {
    Candidate c;
    c.id = id;
    c.at = at;
    c.kind = KindOf(name);
    c.name = std::move(name);
    return c;
}

Target At(std::uint8_t number, Vec3 at, bool child = true, Show show = Show::show) {
    Target t;
    t.number = number;
    t.position = at;
    t.child = child;
    t.show = show;
    return t;
}

Input Frame(std::vector<Target> targets) {
    Input in;
    in.main_base = 0x80000000;
    in.targets = std::move(targets);
    return in;
}

// The follower's result for an owner: her fairy by the shoulder (0.35 right, 1.05 up, 0.25 back).
Target Shoulder(const Target& owner) {
    Target f = owner;
    f.position = {owner.position[0] + 0.35f, owner.position[1] + 1.05f, owner.position[2] - 0.25f};
    return f;
}

float Flat(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); }

}  // namespace

TEST_CASE("local fairy flight, the switches: all on by default, each with its own off") {
    const Switches d = Switches::Parse("", "", "");
    CHECK(d.navi);
    CHECK(d.target);
    CHECK_FALSE(d.probe);
    CHECK(Switches::Parse("navi", "1", "0").navi);
    CHECK_FALSE(Switches::Parse("shoulder", "", "").navi);
    CHECK_FALSE(Switches::Parse("0", "", "").navi);
    CHECK(Switches::Parse("0", "", "").target);
    CHECK_FALSE(Switches::Parse("", "0", "").target);
    CHECK(Switches::Parse("", "", "1").probe);
    CHECK_FALSE(Switches::Parse("0", "0", "1").Any());
    CHECK(Switches::Parse("0", "", "").Any());
}

TEST_CASE("local fairy flight, what she may fly to: enemies, people and signs by the game's actor names") {
    CHECK(KindOf("Enemy_Dekubaba") == Kind::enemy);
    CHECK(KindOf("Enemy_DungeonBoss_Dodongo_Attention") == Kind::enemy);
    CHECK(KindOf("Enemy_Amos_Dictionary") == Kind::none);
    CHECK(KindOf("EnemyMuseumAccessBoard") == Kind::none);
    CHECK(KindOf("Npc_Kokiri_001") == Kind::person);
    CHECK(KindOf("Npc_Navi") == Kind::none);
    CHECK(KindOf("Npc_Fairy_Saria") == Kind::none);
    CHECK(KindOf("Npc_Equipment_Sword") == Kind::none);
    CHECK(KindOf("Npc_Invisible_A") == Kind::none);
    CHECK(KindOf("Land_HrlCity_Signboard_A") == Kind::sign);
    CHECK(KindOf("Land_Deku_SignStone_A_01") == Kind::sign);
    CHECK(KindOf("Obj_GossipStone") == Kind::sign);
    CHECK(KindOf("GossipStone_FairyGenerator") == Kind::none);
    CHECK(KindOf("Player_Child") == Kind::none);
    CHECK(KindOf("CoopSaria_Child") == Kind::none);
    CHECK(KindOf("CoopFairy_Saria") == Kind::none);
    CHECK(KindOf("Dm_Npc_Navi") == Kind::none);
    CHECK(KindOf("Land_Kokiri_House_A") == Kind::none);
    CHECK(KindOf("") == Kind::none);
}

TEST_CASE("local fairy flight, the best target: the nearest in front, never one behind unless it is close") {
    const Vec3 at{0, 0, 0};
    const Vec3 forward{0, 0, 1};
    std::vector<Candidate> seen{Thing(1, {0, 0, 8}, "Enemy_A"), Thing(2, {0, 0, 5}, "Enemy_B"),
                                Thing(3, {0, 0, -4}, "Enemy_Behind"), Thing(4, {0, 0, 14}, "Enemy_Far")};
    REQUIRE(Best(seen, at, forward) != nullptr);
    CHECK(Best(seen, at, forward)->id == 2);
    // Only one behind, 4 away: not taken. The same one 2 away: taken (any direction when close).
    CHECK(Best({Thing(3, {0, 0, -4}, "Enemy_Behind")}, at, forward) == nullptr);
    REQUIRE(Best({Thing(3, {0, 0, -2}, "Enemy_Behind")}, at, forward) != nullptr);
    // Past the range: none.
    CHECK(Best({Thing(4, {0, 0, 14}, "Enemy_Far")}, at, forward) == nullptr);
    // Straight ahead a little farther beats one well to the side.
    std::vector<Candidate> side{Thing(5, {5.2f, 0, 3.0f}, "Enemy_Side"), Thing(6, {0, 0, 6.5f}, "Enemy_Ahead")};
    CHECK(Best(side, at, forward)->id == 6);
    // A thing of no kind and a NaN place are never taken.
    Candidate none = Thing(7, {0, 0, 2}, "Land_Rock");
    Candidate nan = Thing(8, {std::nanf(""), 0, 2}, "Enemy_Nan");
    CHECK(Best({none, nan}, at, forward) == nullptr);
}

TEST_CASE("local fairy flight, the scan clock: at once when Z goes down, then every period, never while it is up") {
    ScanClock clock(150);
    CHECK_FALSE(clock.Due(false, 1000));
    CHECK(clock.Due(true, 1010));
    CHECK_FALSE(clock.Due(true, 1050));
    CHECK_FALSE(clock.Due(true, 1150));
    CHECK(clock.Due(true, 1160));
    CHECK_FALSE(clock.Due(false, 1170));
    CHECK(clock.Due(true, 1180));   // pressed again: at once
}

TEST_CASE("local fairy flight, the lock: taken on the press, kept while held, let go with Z or when it is gone") {
    Lock lock;
    const Vec3 at{0, 0, 0}, forward{0, 0, 1};
    Scan scan;
    // Z up: nothing, whatever is around.
    scan.seen = {Thing(1, {0, 0, 5}, "Enemy_A")};
    scan.serial = 1;
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    // Z down, the list still the one seen while Z was up: she waits for a look made at the press or after it.
    scan.z = true;
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    // The look after the press: taken.
    scan.serial = 2;
    auto t = lock.Step(scan, at, forward);
    REQUIRE(t.has_value());
    CHECK(t->id == 1);
    // A nearer one walks in: the lock stays on the first (no hopping while held), and follows where it goes.
    scan.serial = 3;
    scan.seen = {Thing(9, {0, 0, 2}, "Enemy_New"), Thing(1, {1, 0, 6}, "Enemy_A")};
    t = lock.Step(scan, at, forward);
    REQUIRE(t.has_value());
    CHECK(t->id == 1);
    CHECK(t->at[0] == doctest::Approx(1.0f));
    // The same list again (no new look): unchanged.
    CHECK(lock.Step(scan, at, forward)->id == 1);
    // It is beaten (no longer in the list): let go, and NOT replaced by the other while Z stays down.
    scan.serial = 4;
    scan.seen = {Thing(9, {0, 0, 2}, "Enemy_New")};
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    scan.serial = 5;
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    // Z up and down again: the new press takes the other.
    scan.z = false;
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    scan.z = true;
    scan.serial = 6;   // (the calc thread looks at once when Z goes down: the press comes with its own new list)
    t = lock.Step(scan, at, forward);
    REQUIRE(t.has_value());
    CHECK(t->id == 9);
    // It runs off past the keep distance: let go.
    scan.serial = 8;
    scan.seen = {Thing(9, {0, 0, 17}, "Enemy_New")};
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
}

TEST_CASE("local fairy flight, the lock: a press with nothing in front takes nothing, also when something comes later") {
    Lock lock;
    const Vec3 at{0, 0, 0}, forward{0, 0, 1};
    Scan scan;
    scan.z = true;
    scan.serial = 1;   // the look at the press: nothing there
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    scan.serial = 2;
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
    scan.serial = 3;   // an enemy walks in while Z is still held: not taken (one pick per press)
    scan.seen = {Thing(1, {0, 0, 4}, "Enemy_A")};
    CHECK_FALSE(lock.Step(scan, at, forward).has_value());
}

TEST_CASE("local fairy flight, rest: her owner stands, she circles her head and stays close") {
    Flight flight;
    FlightIn in;
    in.owner = {10, 2, -3};
    in.shoulder = {10.35f, 3.05f, -3.25f};
    in.number = 20;
    FlightOut out;
    float lo = 100.0f, hi = -100.0f;
    Vec3 first{};
    for (int i = 0; i < 600; ++i) {   // 10 s at 60 a second
        in.now_ms = 1000 + static_cast<std::uint64_t>(i) * 16;
        out = flight.Step(in);
        if (i == 0) first = out.at;
        if (i > 120) {
            CHECK(out.mode == Mode::rest);
            CHECK(Flat(out.at, in.owner) < 0.6f);
            CHECK(Flat(out.at, in.owner) > 0.2f);
            lo = std::min(lo, out.at[0]);
            hi = std::max(hi, out.at[0]);
            CHECK(out.at[1] > in.owner[1] + 0.9f);
            CHECK(out.at[1] < in.owner[1] + 1.4f);
        }
    }
    // She starts where the follower holds her (no jump on the first frame) and goes round (both sides of her owner).
    CHECK(first[0] == doctest::Approx(10.35f));
    CHECK(lo < 9.8f);
    CHECK(hi > 10.2f);
}

TEST_CASE("local fairy flight, rest: an adult's head is higher") {
    Flight child, adult;
    FlightIn in;
    in.owner = {0, 0, 0};
    in.shoulder = {0.35f, 1.05f, -0.25f};
    FlightOut c, a;
    for (int i = 0; i < 300; ++i) {
        in.now_ms = 1000 + static_cast<std::uint64_t>(i) * 16;
        in.adult = false;
        c = child.Step(in);
        in.adult = true;
        a = adult.Step(in);
    }
    CHECK(a.at[1] - c.at[1] == doctest::Approx(1.15f * 0.45f).epsilon(0.05));
}

TEST_CASE("local fairy flight, lead: her owner walks, she flies ahead the way she goes, and comes back when she stops") {
    Flight flight;
    FlightIn in;
    in.number = 20;
    FlightOut out;
    std::uint64_t now = 1000;
    // Stand for a second, then walk along +x at 5 units a second for 3 s.
    for (int i = 0; i < 60; ++i, now += 16) {
        in.owner = {0, 0, 0};
        in.shoulder = {0.35f, 1.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
    }
    float x = 0.0f;
    for (int i = 0; i < 190; ++i, now += 16) {
        x += 5.0f * 0.016f;
        in.owner = {x, 0, 0};
        in.shoulder = {x + 0.35f, 1.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::lead);
    CHECK(out.at[0] > x + 0.3f);            // ahead of her
    CHECK(out.at[0] < x + 1.6f);            // not far ahead (the ledge rule: at most the lead)
    CHECK(std::fabs(out.at[2]) < 0.4f);     // on her line, but for the weave
    CHECK(out.at[1] > 0.9f);                // at head height: she never drops below her owner
    // She stops: within 2 s her fairy is back round her head.
    for (int i = 0; i < 125; ++i, now += 16) {
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::rest);
    CHECK(Flat(out.at, in.owner) < 0.6f);
}

TEST_CASE("local fairy flight, lead off a ledge: she holds her owner's height, she does not dive") {
    Flight flight;
    FlightIn in;
    FlightOut out;
    std::uint64_t now = 1000;
    float x = 0.0f;
    for (int i = 0; i < 250; ++i, now += 16) {   // her owner walks to an edge and stops there; the ground ahead is 20 lower
        if (i < 180) x += 4.0f * 0.016f;
        in.owner = {x, 50.0f, 0};
        in.shoulder = {x + 0.35f, 51.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
        CHECK(out.at[1] > 50.9f);
        CHECK(out.at[0] < x + 1.6f);
    }
}

TEST_CASE("local fairy flight, flight off (shoulder): she is exactly where the follower holds her") {
    Flight flight;
    FlightIn in;
    in.navi = false;
    FlightOut out;
    float x = 0.0f;
    for (int i = 0; i < 200; ++i) {
        x += 3.0f * 0.016f;
        in.owner = {x, 0, 0};
        in.shoulder = {x + 0.35f, 1.05f, -0.25f};
        in.now_ms = 1000 + static_cast<std::uint64_t>(i) * 16;
        out = flight.Step(in);
        CHECK(out.mode == Mode::shoulder);
        CHECK(out.at == in.shoulder);   // (exactly: the follower as it was, also with her Z-target left on)
    }
}

TEST_CASE("local fairy flight, target: she flies there at her dash speed, circles over it, and flies back") {
    Flight flight;
    FlightIn in;
    in.owner = {0, 0, 0};
    in.shoulder = {0.35f, 1.05f, -0.25f};
    FlightOut out;
    std::uint64_t now = 1000;
    for (int i = 0; i < 60; ++i, now += 16) {
        in.now_ms = now;
        out = flight.Step(in);
    }
    const Candidate enemy = Thing(1, {0, 0, 10}, "Enemy_A");
    in.target = enemy;
    Vec3 was = out.at;
    float fastest = 0.0f;
    int arrived = -1;
    for (int i = 0; i < 180; ++i, now += 16) {
        in.now_ms = now;
        out = flight.Step(in);
        CHECK(out.mode == Mode::target);
        fastest = std::max(fastest, Distance(out.at, was) / 0.016f);
        was = out.at;
        if (arrived < 0 && Flat(out.at, enemy.at) < 0.5f) arrived = i;
    }
    CHECK(fastest <= 16.5f);          // she flies, she is not put there
    CHECK(fastest > 6.0f);
    CHECK(arrived > 20);              // more than a third of a second on the way
    CHECK(arrived < 120);             // there within 2 s
    CHECK(Flat(out.at, enemy.at) < 0.4f);
    CHECK(out.at[1] > 0.9f);          // over it
    CHECK(out.at[1] < 1.4f);
    // Let go: back by her owner within 2.5 s, flying.
    in.target.reset();
    for (int i = 0; i < 160; ++i, now += 16) {
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::rest);
    CHECK(Flat(out.at, in.owner) < 0.7f);
}

TEST_CASE("local fairy flight, a new place: after a warp or a zone change she is by her owner at once") {
    Flight flight;
    FlightIn in;
    in.owner = {0, 0, 0};
    in.shoulder = {0.35f, 1.05f, -0.25f};
    in.now_ms = 1000;
    flight.Step(in);
    in.now_ms = 1016;
    flight.Step(in);
    in.owner = {400, 20, -90};
    in.shoulder = {400.35f, 21.05f, -90.25f};
    in.now_ms = 1032;
    const FlightOut out = flight.Step(in);
    CHECK(Distance(out.at, in.shoulder) < 0.01f);
    // And after Reset (she was parked): the same.
    flight.Reset();
    in.owner = {-50, 0, 0};
    in.shoulder = {-49.65f, 1.05f, -0.25f};
    in.now_ms = 5000;
    CHECK(Distance(flight.Step(in).at, in.shoulder) < 0.01f);
}

TEST_CASE("local fairy flight, the pilot: only her owner's Z moves her, and no other fairy is touched") {
    Pilot pilot(Switches::Parse("", "", ""));
    const Candidate enemy = Thing(0x7001, {0, 0, 8}, "Enemy_Dekubaba");
    Scan held;   // player 2 (local player 1) holds Z, with an enemy in front
    held.z = true;
    held.seen = {enemy};
    int asked_other = 0;
    std::vector<std::string> said;
    Vec3 remote_was{}, third_was{};
    Input fairies;
    for (int i = 0; i < 200; ++i) {
        const std::uint64_t now = 1000 + static_cast<std::uint64_t>(i) * 16;
        // Remote player 3's puppet, local Saria 20 (player 2) and local Saria 21 (player 3, Z up).
        const Input puppets = Frame({At(3, {5, 0, 5}), At(20, {0, 0, 0}), At(21, {30, 0, 0})});
        fairies = Frame({Shoulder(puppets.targets[0]), Shoulder(puppets.targets[1]), Shoulder(puppets.targets[2])});
        remote_was = fairies.targets[0].position;
        third_was = fairies.targets[2].position;
        held.serial = static_cast<std::uint32_t>(1 + i / 10);
        const auto lines = pilot.Fly(
            puppets, fairies, kLocal,
            [&](int player) {
                if (player != 1) ++asked_other;
                return player == 1 ? held : Scan{};
            },
            now);
        said.insert(said.end(), lines.begin(), lines.end());
        // The remote player's fairy: exactly as the follower left it, every frame.
        CHECK(fairies.targets[0].position == remote_was);
    }
    CHECK(pilot.ModeOf(20) == Mode::target);
    CHECK(Flat(fairies.targets[1].position, enemy.at) < 0.5f);
    // Player 3's fairy never went to player 2's target: she rests by her own owner.
    CHECK(pilot.ModeOf(21) == Mode::rest);
    CHECK(Flat(fairies.targets[2].position, Vec3{30, 0, 0}) < 0.7f);
    CHECK(asked_other == 200);   // (player 3 was asked for her own scan, and got none)
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("player 2's fairy flies to her Z-target, the enemy Enemy_Dekubaba") != std::string::npos);
    // Z let go: one line, and she comes back.
    held.z = false;
    for (int i = 0; i < 200; ++i) {
        const std::uint64_t now = 5000 + static_cast<std::uint64_t>(i) * 16;
        const Input puppets = Frame({At(20, {0, 0, 0})});
        fairies = Frame({Shoulder(puppets.targets[0])});
        const auto lines = pilot.Fly(puppets, fairies, kLocal, [&](int) { return held; }, now);
        said.insert(said.end(), lines.begin(), lines.end());
    }
    REQUIRE(said.size() == 2);
    CHECK(said[1].find("flies back to her") != std::string::npos);
    CHECK(pilot.ModeOf(20) == Mode::rest);
    CHECK(pilot.ModeOf(21) == Mode::shoulder);   // (her fairy is gone: forgotten)
}

TEST_CASE("local fairy flight, the pilot: parked with her owner she drops her target and is left where the follower put her") {
    Pilot pilot(Switches::Parse("", "", ""));
    Scan held;
    held.z = true;
    held.seen = {Thing(0x7001, {0, 0, 8}, "Npc_Kokiri_001")};
    std::vector<std::string> said;
    Input fairies;
    const auto run = [&](Show show, std::uint64_t from, int frames) {
        for (int i = 0; i < frames; ++i) {
            const Input puppets = Frame({At(20, {0, 0, 0}, true, show)});
            fairies = Frame({Shoulder(puppets.targets[0])});
            held.serial = static_cast<std::uint32_t>(from / 16 + static_cast<std::uint64_t>(i));
            const auto lines = pilot.Fly(puppets, fairies, kLocal, [&](int) { return held; },
                                         from + static_cast<std::uint64_t>(i) * 16);
            said.insert(said.end(), lines.begin(), lines.end());
        }
    };
    run(Show::show, 1000, 120);
    CHECK(pilot.ModeOf(20) == Mode::target);
    // A talk or a cutscene starts: her puppet, and so her fairy, is parked (Z still held on the pad).
    run(Show::hide, 4000, 30);
    CHECK(fairies.targets[0].position == Shoulder(At(20, {0, 0, 0})).position);   // not moved by the pilot
    REQUIRE(said.size() == 2);
    CHECK(said[1].find("flies back") != std::string::npos);
    // Shown again with Z still held from before: she starts by her owner; the held Z counts as a new press.
    run(Show::show, 6000, 1);
    CHECK(Flat(fairies.targets[0].position, Vec3{0, 0, 0}) < 0.7f);
}

TEST_CASE("local fairy flight, the pilot: the switches' own offs") {
    const Input puppets = Frame({At(20, {0, 0, 0})});
    Scan held;
    held.z = true;
    held.seen = {Thing(1, {0, 0, 8}, "Enemy_A")};
    // Everything off: the follower's place, untouched.
    {
        Pilot pilot(Switches::Parse("shoulder", "0", ""));
        for (int i = 0; i < 100; ++i) {
            Input fairies = Frame({Shoulder(puppets.targets[0])});
            held.serial = static_cast<std::uint32_t>(i);
            CHECK(pilot.Fly(puppets, fairies, kLocal, [&](int) { return held; }, 1000 + i * 16ull).empty());
            CHECK(fairies.targets[0].position == Shoulder(puppets.targets[0]).position);
        }
    }
    // The target off: she never leaves her owner, Z held or not.
    {
        Pilot pilot(Switches::Parse("", "0", ""));
        Input fairies;
        for (int i = 0; i < 200; ++i) {
            fairies = Frame({Shoulder(puppets.targets[0])});
            held.serial = static_cast<std::uint32_t>(i);
            CHECK(pilot.Fly(puppets, fairies, kLocal, [&](int) { return held; }, 1000 + i * 16ull).empty());
        }
        CHECK(pilot.ModeOf(20) == Mode::rest);
        CHECK(Flat(fairies.targets[0].position, Vec3{0, 0, 0}) < 0.7f);
    }
    // The flight off, the target on: by her shoulder, and to her owner's target.
    {
        Pilot pilot(Switches::Parse("shoulder", "", ""));
        Input fairies;
        Scan up;
        for (int i = 0; i < 60; ++i) {
            fairies = Frame({Shoulder(puppets.targets[0])});
            pilot.Fly(puppets, fairies, kLocal, [&](int) { return up; }, 1000 + i * 16ull);
        }
        CHECK(pilot.ModeOf(20) == Mode::shoulder);
        CHECK(Distance(fairies.targets[0].position, Shoulder(puppets.targets[0]).position) < 0.05f);
        for (int i = 0; i < 200; ++i) {
            fairies = Frame({Shoulder(puppets.targets[0])});
            held.serial = static_cast<std::uint32_t>(1000 + i);
            pilot.Fly(puppets, fairies, kLocal, [&](int) { return held; }, 3000 + i * 16ull);
        }
        CHECK(pilot.ModeOf(20) == Mode::target);
    }
}

TEST_CASE("local fairy flight, the shelf: a player's scan is hers alone") {
    ScanShelf shelf;
    Scan two;
    two.z = true;
    two.serial = 7;
    two.seen = {Thing(1, {0, 0, 1}, "Enemy_A")};
    shelf.Offer(1, two);
    CHECK(shelf.Take(1).z);
    CHECK(shelf.Take(1).seen.size() == 1);
    CHECK_FALSE(shelf.Take(2).z);
    CHECK(shelf.Take(2).seen.empty());
    shelf.Offer(1, Scan{});
    CHECK_FALSE(shelf.Take(1).z);
}

TEST_CASE("local fairy flight, the probe's line: said when the game's cursor comes, goes or moves, or Z changes") {
    ProbeSaid said;
    const Vec3 p2{1, 0, 1};
    const std::string first = said.Line(std::nullopt, false, p2);
    CHECK(first.find("the game has no lock-on cursor, player 2's Z up") != std::string::npos);
    CHECK(said.Line(std::nullopt, false, p2).empty());
    const std::string z = said.Line(std::nullopt, true, p2);
    CHECK(z.find("player 2's Z held") != std::string::npos);
    const std::string on = said.Line(Vec3{4, 0, 5}, true, p2);
    CHECK(on.find("cursor comes at (4.0, 0.0, 5.0)") != std::string::npos);
    CHECK(on.find("TAKEN") == std::string::npos);                 // (player 1's Z not read: no verdict)
    CHECK(on.find("5.0 from the cursor") != std::string::npos);
    CHECK(said.Line(Vec3{4.2f, 0, 5}, true, p2).empty());        // a small move: quiet
    const std::string moved = said.Line(Vec3{8, 0, 5}, true, p2);   // another target
    CHECK(moved.find("cursor is at (8.0, 0.0, 5.0)") != std::string::npos);
    CHECK_FALSE(said.Line(std::nullopt, true, p2).empty());
}

TEST_CASE("local fairy flight, the probe's line: whose press the game's lock-on took") {
    const Vec3 p2{1, 0, 1};
    {
        ProbeSaid said;   // player 1 locks on, player 2 touches nothing: his
        said.Line(std::nullopt, false, p2, false);
        CHECK(said.Line(std::nullopt, false, p2, true).find("player 1's Z held") != std::string::npos);
        const std::string on = said.Line(Vec3{4, 0, 5}, false, p2, true);
        CHECK(on.find("cursor comes at") != std::string::npos);
        CHECK(on.find("TAKEN") == std::string::npos);
    }
    {
        ProbeSaid said;   // both hold Z: no verdict (it may be his)
        said.Line(std::nullopt, true, p2, true);
        CHECK(said.Line(Vec3{4, 0, 5}, true, p2, true).find("TAKEN") == std::string::npos);
    }
    {
        ProbeSaid said;   // only player 2 holds Z and the game's cursor comes: the game took HER press
        said.Line(std::nullopt, false, p2, false);
        said.Line(std::nullopt, true, p2, false);
        const std::string on = said.Line(Vec3{4, 0, 5}, true, p2, false);
        CHECK(on.find("TAKEN ON PLAYER 2'S Z") != std::string::npos);
        // It moving on while she holds is not a second verdict; the first frame of a run with a cursor up is none.
        CHECK(said.Line(Vec3{9, 0, 5}, true, p2, false).find("TAKEN") == std::string::npos);
        ProbeSaid fresh;
        CHECK(fresh.Line(Vec3{4, 0, 5}, true, p2, false).find("TAKEN") == std::string::npos);
    }
}

// ---- the fix round (REVIEW.md B3, N1 to N4) --------------------------------------------------------------------------

TEST_CASE("local fairy flight, the scan clock counts the presses") {
    ScanClock clock(150);
    CHECK(clock.presses() == 0);
    clock.Due(false, 0);
    CHECK(clock.presses() == 0);
    clock.Due(true, 16);
    clock.Due(true, 32);
    CHECK(clock.presses() == 1);
    clock.Due(false, 48);
    clock.Due(true, 64);
    CHECK(clock.presses() == 2);
}

TEST_CASE("local fairy flight, the lock: let go and pressed again between two frames is a new press") {
    Lock lock;
    const Vec3 at{0, 0, 0}, forward{0, 0, 1};
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen = {Thing(1, {0, 0, 5}, "Enemy_A")};
    REQUIRE(lock.Step(scan, at, forward).has_value());
    CHECK(lock.Step(scan, at, forward)->id == 1);
    // The present thread never saw Z up, but the calc thread did: a new press, with its own new look. She turned
    // round meanwhile: the new press takes what is in front of her now.
    scan.presses = 2;
    scan.serial = 2;
    scan.seen = {Thing(1, {0, 0, 5}, "Enemy_A"), Thing(2, {0, 0, -4}, "Enemy_B")};
    const auto t = lock.Step(scan, at, Vec3{0, 0, -1});
    REQUIRE(t.has_value());
    CHECK(t->id == 2);
    // The same press goes on: no new pick.
    scan.serial = 3;
    CHECK(lock.Step(scan, at, forward)->id == 2);
}

TEST_CASE("local fairy flight, the lock: an address another actor took is not her target any more") {
    const Vec3 at{0, 0, 0}, forward{0, 0, 1};
    Scan scan;
    scan.z = true;
    scan.presses = 1;
    scan.serial = 1;
    scan.seen = {Thing(1, {0, 0, 5}, "Enemy_A")};
    {
        Lock lock;   // another name at the same address
        REQUIRE(lock.Step(scan, at, forward).has_value());
        Scan next = scan;
        next.serial = 2;
        next.seen = {Thing(1, {0, 0, 5}, "Enemy_B")};
        CHECK_FALSE(lock.Step(next, at, forward).has_value());
    }
    {
        Lock lock;   // the same name, but far from where it was a look ago (behind her now)
        REQUIRE(lock.Step(scan, at, forward).has_value());
        Scan next = scan;
        next.serial = 2;
        next.seen = {Thing(1, {0, 0, -6}, "Enemy_A")};
        CHECK_FALSE(lock.Step(next, at, forward).has_value());
    }
    {
        Lock lock;   // it only walked: kept
        REQUIRE(lock.Step(scan, at, forward).has_value());
        Scan next = scan;
        next.serial = 2;
        next.seen = {Thing(1, {1.5f, 0, 6}, "Enemy_A")};
        CHECK(lock.Step(next, at, forward).has_value());
    }
}

TEST_CASE("local fairy flight, flight off (shoulder): after a target she flies back, then is exactly the follower's again") {
    Flight flight;
    FlightIn in;
    in.navi = false;
    in.owner = {0, 0, 0};
    in.shoulder = {0.35f, 1.05f, -0.25f};
    FlightOut out;
    std::uint64_t now = 1000;
    in.target = Thing(7, {0, 0, 8}, "Enemy_A");
    for (int i = 0; i < 120; ++i, now += 16) {
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::target);
    CHECK(Flat(out.at, Vec3{0, 0, 8}) < 0.5f);
    in.target.reset();
    in.now_ms = now;
    now += 16;
    out = flight.Step(in);
    CHECK(out.mode == Mode::shoulder);
    CHECK(Distance(out.at, in.shoulder) > 5.0f);   // she flies back, she does not jump
    float last = Distance(out.at, in.shoulder);
    for (int i = 0; i < 250; ++i, now += 16) {
        in.now_ms = now;
        out = flight.Step(in);
        const float d = Distance(out.at, in.shoulder);
        CHECK(d <= last + 1.0e-4f);
        last = d;
    }
    CHECK(out.at == in.shoulder);
}

TEST_CASE("local fairy flight, an owner place that is not a number: she is left to the follower and leads again after it") {
    Flight flight;
    FlightIn in;
    FlightOut out;
    std::uint64_t now = 1000;
    float x = 0.0f;
    const auto walk = [&](int frames) {
        for (int i = 0; i < frames; ++i, now += 16) {
            x += 5.0f * 0.016f;
            in.owner = {x, 0, 0};
            in.shoulder = {x + 0.35f, 1.05f, -0.25f};
            in.now_ms = now;
            out = flight.Step(in);
        }
    };
    walk(120);
    CHECK(out.mode == Mode::lead);
    const Vec3 good = in.shoulder;
    in.owner = {std::nanf(""), 0, 0};
    in.now_ms = now;
    now += 16;
    out = flight.Step(in);
    CHECK(out.mode == Mode::shoulder);
    CHECK(out.at == good);
    walk(120);
    CHECK(out.mode == Mode::lead);
    CHECK(std::isfinite(out.at[0] + out.at[1] + out.at[2]));
    CHECK(out.at[0] > x + 0.3f);
}

TEST_CASE("local fairy flight, wait: her owner falls off a ledge, she does not lead, she comes down over her head") {
    Flight flight;
    FlightIn in;
    FlightOut out;
    std::uint64_t now = 1000;
    float x = 0.0f, y = 50.0f;
    const auto step = [&] {
        in.owner = {x, y, 0};
        in.shoulder = {x + 0.35f, y + 1.05f, -0.25f};
        in.now_ms = now;
        now += 16;
        out = flight.Step(in);
    };
    for (int i = 0; i < 150; ++i) {   // she runs at the edge
        x += 5.0f * 0.016f;
        step();
    }
    CHECK(out.mode == Mode::lead);
    // Over the edge: she falls 20 units at 10 a second, still moving forward.
    int waited = 0;
    for (int i = 0; i < 125; ++i) {
        x += 3.0f * 0.016f;
        y -= 10.0f * 0.016f;
        step();
        if (out.mode == Mode::wait) ++waited;
        if (i > 30) {   // (after the first half second she is over her owner's head, not ahead, and at her height)
            CHECK(out.mode == Mode::wait);
            CHECK(Flat(out.at, in.owner) < 0.45f);
            CHECK(out.at[1] > y + 0.8f);
            CHECK(out.at[1] < y + 1.6f);
        }
    }
    CHECK(waited > 100);
    // She lands and runs on: within a second her fairy leads again.
    for (int i = 0; i < 90; ++i) {
        x += 5.0f * 0.016f;
        step();
    }
    CHECK(out.mode == Mode::lead);
    CHECK(out.at[0] > x + 0.3f);
}

TEST_CASE("local fairy flight, wait: a jump on the spot and a climb keep her close too") {
    Flight flight;
    FlightIn in;
    FlightOut out;
    std::uint64_t now = 1000;
    float y = 0.0f;
    for (int i = 0; i < 120; ++i, now += 16) {   // up a ladder at 3 units a second
        y += 3.0f * 0.016f;
        in.owner = {0, y, 0};
        in.shoulder = {0.35f, y + 1.05f, -0.25f};
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::wait);
    CHECK(Flat(out.at, in.owner) < 0.3f);
    for (int i = 0; i < 60; ++i, now += 16) {    // at the top, standing: rest again
        in.now_ms = now;
        out = flight.Step(in);
    }
    CHECK(out.mode == Mode::rest);
}

TEST_CASE("local fairy flight, lead: in the stop and go at an edge she stays by her owner") {
    Flight flight;
    FlightIn in;
    FlightOut out;
    std::uint64_t now = 1000;
    float x = 0.0f, most = 0.0f;
    // Six short steps of a quarter second at walking pace (2.5 units a second), a half second of standing between.
    for (int rep = 0; rep < 6; ++rep) {
        for (int i = 0; i < 46; ++i, now += 16) {
            if (i < 15) x += 2.5f * 0.016f;
            in.owner = {x, 50.0f, 0};
            in.shoulder = {x + 0.35f, 51.05f, -0.25f};
            in.now_ms = now;
            out = flight.Step(in);
            most = std::max(most, out.at[0] - x);
            CHECK(out.at[1] > 50.9f);
        }
    }
    CHECK(most < 0.75f);   // (the rest circle is 0.45: never the whole lead of 1.1 ahead)
}

TEST_CASE("local fairy flight, the pilot: who is flown and what her owner targets, for her camera and marker") {
    Pilot pilot(Switches::Parse("", "", ""));
    Scan held;
    held.z = true;
    held.presses = 1;
    held.serial = 1;
    held.seen = {Thing(0x7001, {0, 0, 8}, "Enemy_Dekubaba")};
    // Player 2's Saria shown with Z held, player 3's parked, a remote fairy.
    const Input puppets = Frame({At(3, {5, 0, 5}), At(20, {0, 0, 0}), At(21, {30, 0, 0}, true, Show::hide)});
    Input fairies = Frame({Shoulder(puppets.targets[0]), Shoulder(puppets.targets[1]), Shoulder(puppets.targets[2])});
    pilot.Fly(puppets, fairies, kLocal, [&](int player) { return player == 1 ? held : Scan{}; }, 1000);
    REQUIRE(pilot.Aims().size() == 1);          // only the shown local fairy; never a remote one
    REQUIRE(pilot.Aims().count(1) == 1);
    REQUIRE(pilot.Aims().at(1).has_value());
    CHECK(pilot.Aims().at(1)->id == 0x7001);
    // Z up: flown, no target. Parked: not flown.
    held.z = false;
    fairies = Frame({Shoulder(puppets.targets[0]), Shoulder(puppets.targets[1]), Shoulder(puppets.targets[2])});
    pilot.Fly(puppets, fairies, kLocal, [&](int) { return held; }, 1016);
    REQUIRE(pilot.Aims().count(1) == 1);
    CHECK_FALSE(pilot.Aims().at(1).has_value());
    const Input parked = Frame({At(20, {0, 0, 0}, true, Show::hide)});
    fairies = Frame({Shoulder(parked.targets[0])});
    pilot.Fly(parked, fairies, kLocal, [&](int) { return held; }, 1032);
    CHECK(pilot.Aims().empty());
    // An owner with no place: not flown either, and her fairy is left as the follower put her.
    const Input lost = Frame({At(20, {std::nanf(""), 0, 0})});
    fairies = Frame({At(20, {1, 2, 3})});
    pilot.Fly(lost, fairies, kLocal, [&](int) { return held; }, 1048);
    CHECK(pilot.Aims().empty());
    CHECK(fairies.targets[0].position == Vec3{1, 2, 3});
}

TEST_CASE("local fairy flight, the looks: a press walks all actors a few times, then only her target, or nothing") {
    using What = LookPlan::What;
    LookPlan plan;
    // A press: its first looks are whole walks, whatever the present thread says meanwhile.
    for (int i = 0; i < LookPlan::kFull; ++i) CHECK(plan.Next(1, i == 0 ? 0 : 0x7001).what == What::all);
    // She has a target: only that one from now on, as long as Z is held.
    for (int i = 0; i < 50; ++i) {
        const LookPlan::Out look = plan.Next(1, 0x7001);
        CHECK(look.what == What::one);
        CHECK(look.id == 0x7001);
    }
    // It is gone (the lock let go): nothing more is walked for this press.
    for (int i = 0; i < 50; ++i) CHECK(plan.Next(1, 0).what == What::none);
    // A new press: whole walks again.
    CHECK(plan.Next(2, 0).what == What::all);
    // A press with nothing in front: kFull whole walks in all, however long Z is held.
    LookPlan empty;
    int whole = 0;
    for (int i = 0; i < 400; ++i) whole += empty.Next(1, 0).what == What::all ? 1 : 0;   // (a minute of Z held)
    CHECK(whole == LookPlan::kFull);
}

TEST_CASE("local fairy flight, the looks' times: one probe line every so many looks") {
    LookTimes times(4);
    CHECK(times.Add(100, true).empty());
    CHECK(times.Add(300, true).empty());
    CHECK(times.Add(20, false).empty());
    const std::string line = times.Add(20, false);
    CHECK(line.find("fairy probe: 4 looks at the actors (2 whole walks): mean 110 us, worst 300 us") != std::string::npos);
    CHECK(times.Add(5, false).empty());   // (counted anew)
}
