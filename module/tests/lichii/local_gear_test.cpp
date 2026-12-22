// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: Saria's gear (lichii/hook/coop_local_gear.h): the switches, the gear sync's rules, the left-off piece
// put away, the hookshot carry's maths and guards, the attach probe's numbers and line. No game code.
// Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "coop_local_gear.h"

namespace {

using namespace CoopLocalGear;

SlotSeen Empty() { return SlotSeen{true, true, ""}; }
SlotSeen Holds(const std::string& name) { return SlotSeen{true, false, name}; }

SeatSeen Seat(int player, std::uint64_t actor, SlotSeen sword, SlotSeen shield,
              const std::string& weapon = "Weapon_Sword_Master", const std::string& shield_flag = "Weapon_Shield_Hylian") {
    SeatSeen s;
    s.player = player;
    s.actor = actor;
    s.slot = {std::move(sword), std::move(shield)};
    s.flag = {weapon, shield_flag};
    return s;
}

bool Has(const std::vector<std::string>& lines, const std::string& part) {
    for (const auto& l : lines)
        if (l.find(part) != std::string::npos) return true;
    return false;
}

M4 World(const M3& turn, const Vec3& at, float scale = 1.0f) {
    M4 m{};
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) m[r * 4 + c] = turn[r * 3 + c] * scale;
    m[12] = at[0];
    m[13] = at[1];
    m[14] = at[2];
    m[15] = 1.0f;
    return m;
}

// A turn about the y axis (rows: p' = p * M).
M3 TurnY(float deg) {
    const float a = deg / 57.29577951f, c = std::cos(a), s = std::sin(a);
    return {c, 0, -s, 0, 1, 0, s, 0, c};
}

constexpr M3 kOne{1, 0, 0, 0, 1, 0, 0, 0, 1};

}  // namespace

TEST_CASE("local gear: switches, every fix is on by default and has its own off-switch") {
    const Switches d = Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    CHECK(d.gear_sync);
    CHECK(d.leftoff_away == Switches::Away::local);
    CHECK(d.hook_carry == Switches::Carry::move);
    CHECK_FALSE(d.probe);
    CHECK(d.source_slots);
    CHECK_FALSE(d.debug);
    CHECK(d.Acts());

    const Switches off = Switches::From("0", "0", "0", nullptr, "0", nullptr);
    CHECK_FALSE(off.gear_sync);
    CHECK(off.leftoff_away == Switches::Away::off);
    CHECK(off.hook_carry == Switches::Carry::off);
    CHECK_FALSE(off.source_slots);
    CHECK_FALSE(off.Acts());

    // each one alone
    CHECK_FALSE(Switches::From("off", nullptr, nullptr, nullptr, nullptr, nullptr).gear_sync);
    CHECK(Switches::From("off", nullptr, nullptr, nullptr, nullptr, nullptr).hook_carry == Switches::Carry::move);
    CHECK(Switches::From(nullptr, "all", nullptr, nullptr, nullptr, nullptr).leftoff_away == Switches::Away::all);
    CHECK(Switches::From(nullptr, nullptr, "full", nullptr, nullptr, nullptr).hook_carry == Switches::Carry::full);
    CHECK(Switches::From(nullptr, nullptr, "actor", nullptr, nullptr, nullptr).hook_carry == Switches::Carry::actor);
    CHECK(Switches::From(nullptr, nullptr, "nonsense", nullptr, nullptr, nullptr).hook_carry == Switches::Carry::move);
    CHECK(Switches::From("0", "0", "0", "1", nullptr, nullptr).probe);
    CHECK(Switches::From("0", "0", "0", "1", nullptr, nullptr).Acts());
    CHECK(Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr, "1").debug);
}

TEST_CASE("local gear: the debug slots line reads her own Player, player 1 for every other puppet") {
    Switches sw;
    CHECK(SlotsActor(sw, 0x2000, 0x1000) == 0x2000);
    CHECK(SlotsActor(sw, 0, 0x1000) == 0x1000);
    sw.source_slots = false;
    CHECK(SlotsActor(sw, 0x2000, 0x1000) == 0x1000);
}

TEST_CASE("local gear F5: a left-off slot's piece is asked away only while our own in-hand bit is set") {
    using A = Switches::Away;
    CHECK(LeftOffAway(A::local, true, true));
    CHECK_FALSE(LeftOffAway(A::local, true, false));    // nothing of ours in the hand: the slot is left alone
    CHECK_FALSE(LeftOffAway(A::local, false, true));    // a remote player's puppet: as before
    CHECK(LeftOffAway(A::all, false, true));
    CHECK_FALSE(LeftOffAway(A::all, false, false));
    CHECK_FALSE(LeftOffAway(A::off, true, true));
    CHECK_FALSE(LeftOffAway(A::off, false, true));
}

TEST_CASE("local gear F5: only the very piece taken into the hand is asked away, a piece made again is not") {
    CHECK(LeftOffNext(0x2b7, 0x2b7) == LeftOffStep::ask);
    CHECK(LeftOffNext(0x2c1, 0x2b7) == LeftOffStep::forget);          // made again since: the game put it away
    CHECK(LeftOffNext(0xFFFFFFFFu, 0x2b7) == LeftOffStep::forget);    // nothing there any more
    CHECK(LeftOffNext(0xFFFFFFFFu, 0xFFFFFFFFu) == LeftOffStep::forget);
    CHECK(LeftOffNext(0x2b7, 0) == LeftOffStep::forget);              // no change of ours was ever made for it
}

// Director::Hold's walk over the gear entries with F5's block as it is written there (the rule functions are the
// module's, the walk is repeated here): one pass returns at the first entry that makes a call.
namespace {
struct HoldModel {
    std::uint8_t in_hand = 0;
    std::array<std::uint32_t, 6> hold_id{};
    std::array<std::uint32_t, 6> id{};          // the slot links' ids now
    std::array<bool, 6> left_off{};             // the entry's worn name is a left-off piece
    std::array<bool, 6> wants_change{};         // an ordinary entry that has a change to ask
    bool game_takes = true;                     // the game shows the away bit after the ask
    int leftoff_asks = 0;
    // One Hold pass + its Finish: the entry that made a call, -1 none.
    int Pass() {
        for (std::size_t i = 0; i < 6; ++i) {
            const auto bit = static_cast<std::uint8_t>(1u << i);
            if (left_off[i] && LeftOffAway(Switches::Away::local, true, (in_hand & bit) != 0)) {
                if (LeftOffNext(id[i], hold_id[i]) == LeftOffStep::forget) {
                    if (id[i] != 0xFFFFFFFFu) hold_id[i] = id[i];
                    in_hand = static_cast<std::uint8_t>(in_hand & ~bit);
                    continue;
                }
                ++leftoff_asks;
                in_hand = static_cast<std::uint8_t>(in_hand & ~bit);   // (Finish: taken or not, the bit is cleared)
                (void)game_takes;
                return static_cast<int>(i);
            }
            if (left_off[i]) continue;
            if (wants_change[i]) {
                wants_change[i] = false;
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};
}  // namespace

TEST_CASE("local gear F5: one ask at most, and the entries after the held one still get their change") {
    // the bow (entry 3) was taken into the hand as piece 0x2b7, then the hookshot's name came; the hammer's entry
    // (4) and the tool's (5) have changes waiting
    HoldModel m;
    m.left_off[3] = true;
    m.in_hand = 1u << 3;
    m.hold_id[3] = 0x2b7;
    m.id[3] = 0x2b7;
    m.wants_change[4] = m.wants_change[5] = true;
    SUBCASE("taken: asked once, then the later entries") {
        CHECK(m.Pass() == 3);
        CHECK(m.Pass() == 4);
        CHECK(m.Pass() == 5);
        for (int n = 0; n < 100; ++n) CHECK(m.Pass() == -1);
        CHECK(m.leftoff_asks == 1);
    }
    SUBCASE("not taken: still one ask, never again, the later entries are not starved") {
        m.game_takes = false;
        CHECK(m.Pass() == 3);
        CHECK(m.Pass() == 4);
        CHECK(m.Pass() == 5);
        for (int n = 0; n < 100; ++n) CHECK(m.Pass() == -1);
        CHECK(m.leftoff_asks == 1);
    }
    SUBCASE("the bow was made again after it went into the hand: no ask at all") {
        m.id[3] = 0x2c1;
        CHECK(m.Pass() == 4);   // (entry 3 is passed without a call in the same pass)
        CHECK(m.Pass() == 5);
        for (int n = 0; n < 100; ++n) CHECK(m.Pass() == -1);
        CHECK(m.leftoff_asks == 0);
        CHECK(m.in_hand == 0);
        CHECK(m.hold_id[3] == 0x2c1);
    }
    SUBCASE("the slot is empty: no ask") {
        m.id[3] = 0xFFFFFFFFu;
        CHECK(m.Pass() == 4);
        CHECK(m.leftoff_asks == 0);
        CHECK(m.in_hand == 0);
    }
}

TEST_CASE("local gear F1: what is a sword and what is a shield") {
    CHECK(IsKind(Kind::sword, "Weapon_Sword_Kokiri"));
    CHECK(IsKind(Kind::sword, "Weapon_Sword_Master"));
    CHECK(IsKind(Kind::sword, "Weapon_Sword_Biggoron"));
    CHECK_FALSE(IsKind(Kind::sword, "Weapon_Sword_DekuStick"));
    CHECK_FALSE(IsKind(Kind::sword, "Weapon_DekuStick"));
    CHECK_FALSE(IsKind(Kind::sword, "Weapon_Sword_"));
    CHECK_FALSE(IsKind(Kind::sword, ""));
    CHECK_FALSE(IsKind(Kind::sword, "Weapon_Shield_Deku"));
    CHECK(IsKind(Kind::shield, "Weapon_Shield_Deku"));
    CHECK(IsKind(Kind::shield, "Weapon_Shield_Hylian"));
    CHECK(IsKind(Kind::shield, "Weapon_Shield_Mirror"));
    CHECK_FALSE(IsKind(Kind::shield, "Weapon_Shield_"));
    CHECK_FALSE(IsKind(Kind::shield, "Weapon_Sword_Master"));
    CHECK_FALSE(IsKind(Kind::shield, "Weapon_Range_Hookshot"));
}

TEST_CASE("local gear F1: the verdict for one slot") {
    const std::string sword = "Weapon_Sword_Master";
    CHECK(Judge(Empty(), sword, Kind::sword, false) == Verdict::equip);
    CHECK(Judge(Holds(sword), sword, Kind::sword, false) == Verdict::done);
    CHECK(Judge(Holds("Weapon_Sword_Kokiri"), sword, Kind::sword, false) == Verdict::equip);   // the save changed swords
    CHECK(Judge(Holds("Weapon_Sword_DekuStick"), sword, Kind::sword, false) == Verdict::foreign);
    CHECK(Judge(Holds("Weapon_Range_Bow"), sword, Kind::sword, false) == Verdict::foreign);
    CHECK(Judge(Holds(""), sword, Kind::sword, false) == Verdict::wait);    // a piece without a name yet
    CHECK(Judge(SlotSeen{}, sword, Kind::sword, false) == Verdict::wait);   // not readable
    CHECK(Judge(Empty(), "", Kind::sword, false) == Verdict::none);         // the save wears none
    CHECK(Judge(Empty(), "Weapon_Sword_DekuStick", Kind::sword, false) == Verdict::none);
    CHECK(Judge(Empty(), "Weapon_Shield_Deku", Kind::sword, false) == Verdict::none);   // a shield is no sword
    CHECK(Judge(Empty(), sword, Kind::sword, true) == Verdict::off);        // that player took it off
    CHECK(Judge(Holds(sword), sword, Kind::sword, true) == Verdict::off);
    CHECK(Judge(Empty(), "Weapon_Shield_Hylian", Kind::shield, false) == Verdict::equip);
    CHECK(Judge(Holds("Weapon_Shield_Deku"), "Weapon_Shield_Hylian", Kind::shield, false) == Verdict::equip);
    // a name that does not fit the block's cell is never asked
    const std::string big = "Weapon_Sword_" + std::string(CoopPuppet::block::kGearCapacity, 'x');
    CHECK(Judge(Empty(), big, Kind::sword, false) == Verdict::none);
}

TEST_CASE("local gear F1: a Player without sword and shield gets both, one call at a time, after it settled") {
    Sync sync;
    std::vector<std::string> lines;
    std::vector<SeatSeen> seats{Seat(1, 0x5000, Empty(), Empty())};
    // just made: the game may still dress it
    CHECK_FALSE(sync.Next(seats, 10'000, &lines));
    CHECK_FALSE(sync.Next(seats, 10'000 + Sync::kSettleMs - 1, &lines));
    CHECK_FALSE(sync.Quiet());
    const auto first = sync.Next(seats, 10'000 + Sync::kSettleMs, &lines);
    REQUIRE(first);
    CHECK(*first == Ask{1, Kind::sword, "Weapon_Sword_Master"});
    CHECK(sync.Pending());
    // nothing more while that call is out
    CHECK_FALSE(sync.Next(seats, 11'001, &lines));
    sync.Asked(1, &lines);
    CHECK(Has(lines, "player 2 wears weapon 'Weapon_Sword_Master'"));
    CHECK(Has(lines, "returned 0x1"));
    // the next frame: the shield (the sword waits for its piece)
    const auto second = sync.Next(seats, 11'016, &lines);
    REQUIRE(second);
    CHECK(*second == Ask{1, Kind::shield, "Weapon_Shield_Hylian"});
    sync.Asked(1, &lines);
    CHECK_FALSE(sync.Next(seats, 11'032, &lines));   // both wait for kRetryMs
    // the game made both pieces
    seats[0].slot = {Holds("Weapon_Sword_Master"), Holds("Weapon_Shield_Hylian")};
    lines.clear();
    CHECK_FALSE(sync.Next(seats, 11'200, &lines));
    CHECK(Has(lines, "has the weapon 'Weapon_Sword_Master' now (after 1 ask)"));
    CHECK(Has(lines, "has the shield 'Weapon_Shield_Hylian' now (after 1 ask)"));
    CHECK(sync.Quiet());
    // and nothing is ever asked again while it has them
    lines.clear();
    for (std::uint64_t t = 12'000; t < 60'000; t += 500) CHECK_FALSE(sync.Next(seats, t, &lines));
    CHECK(lines.empty());
    CHECK(sync.Tries(1, Kind::sword) == 0);   // (answered: the count is back at 0 for the next need)
}

TEST_CASE("local gear F1: six needs in a row, each answered, are all asked and never given up") {
    Sync sync;
    std::vector<std::string> lines;
    std::vector<SeatSeen> seats{Seat(1, 0x5000, Empty(), Holds("Weapon_Shield_Hylian"))};
    std::uint64_t t = 0;
    for (int need = 1; need <= 6; ++need) {
        // the slot is empty (the first time: never dressed; later: the piece was lost)
        seats[0].slot[0] = Empty();
        std::optional<Ask> a;
        const std::uint64_t from = t;
        for (; t < from + 5'000 && !a; t += 16) a = sync.Next(seats, t, &lines);
        REQUIRE_MESSAGE(a, "need " << need);
        CHECK(*a == Ask{1, Kind::sword, "Weapon_Sword_Master"});
        CHECK(t - from >= Sync::kSettleMs);   // (never at the first empty reading)
        CHECK(sync.Tries(1, Kind::sword) == 1);
        sync.Asked(1, &lines);
        // the game made the piece
        seats[0].slot[0] = Holds("Weapon_Sword_Master");
        for (const std::uint64_t to = t + 3'000; t < to; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
        CHECK(sync.Tries(1, Kind::sword) == 0);
        CHECK_FALSE(sync.GivenUp(1, Kind::sword));
    }
    CHECK_FALSE(Has(lines, "given up"));
    int now_lines = 0;
    for (const auto& l : lines)
        if (l.find("has the weapon 'Weapon_Sword_Master' now (after 1 ask)") != std::string::npos) ++now_lines;
    CHECK(now_lines == 6);
    // and the limit still holds for asks in a row with no piece
    seats[0].slot[0] = Empty();
    int asks = 0;
    for (const std::uint64_t to = t + 30'000; t < to; t += 16) {
        if (sync.Next(seats, t, &lines)) {
            ++asks;
            sync.Asked(0, &lines);
        }
    }
    CHECK(asks == Sync::kMaxTries);
    CHECK(sync.GivenUp(1, Kind::sword));
    CHECK(Has(lines, "after 5 asks in a row: given up"));
}

TEST_CASE("local gear F1: a seat that was away is forgotten, a Player made again at the same address starts anew") {
    Sync sync;
    std::vector<std::string> lines;
    std::vector<SeatSeen> seats{Seat(1, 0x5000, Empty(), Holds("Weapon_Shield_Hylian"))};
    std::uint64_t t = 0;
    for (; t < 30'000; t += 16)
        if (sync.Next(seats, t, &lines)) sync.Asked(0, &lines);
    REQUIRE(sync.GivenUp(1, Kind::sword));
    SUBCASE("not in the list for one call") { CHECK_FALSE(sync.Next({}, t, &lines)); }
    SUBCASE("in the list with no Player") {
        auto gone = seats;
        gone[0].actor = 0;
        CHECK_FALSE(sync.Next(gone, t, &lines));
    }
    SUBCASE("forgotten by the game side") { sync.Forget(1); }
    CHECK_FALSE(sync.GivenUp(1, Kind::sword));
    CHECK(sync.Tries(1, Kind::sword) == 0);
    // the same address again: settles first, then asked with a fresh count
    t += 16;
    const std::uint64_t back = t;
    std::optional<Ask> a;
    for (; t < back + 5'000 && !a; t += 16) a = sync.Next(seats, t, &lines);
    REQUIRE(a);
    CHECK(t - back >= Sync::kSettleMs);
    CHECK(sync.Tries(1, Kind::sword) == 1);
    sync.Forget(0);    // (no such seats: nothing)
    sync.Forget(99);
    CHECK(sync.Tries(1, Kind::sword) == 1);
}

TEST_CASE("local gear F1: a short empty reading is never asked, only one held for kSettleMs without a break") {
    Sync sync;
    std::vector<std::string> lines;
    const SlotSeen sword = Holds("Weapon_Sword_Master"), shield = Holds("Weapon_Shield_Hylian");
    std::vector<SeatSeen> seats{Seat(1, 0x5000, sword, shield)};
    std::uint64_t t = 0;
    for (; t < 10'000; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));   // long in play, dressed
    CHECK(sync.Quiet());
    CHECK_FALSE(sync.Watching());
    // the game's own swap: the slot is empty for 300 ms, then holds a piece again
    seats[0].slot[0] = Empty();
    for (const std::uint64_t to = t + 300; t < to; t += 16) {
        CHECK_FALSE(sync.Next(seats, t, &lines));
        CHECK(sync.Watching());   // (the game side reads every frame meanwhile)
    }
    seats[0].slot[0] = sword;
    for (const std::uint64_t to = t + 5'000; t < to; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
    CHECK(sync.Tries(1, Kind::sword) == 0);
    CHECK_FALSE(sync.Watching());
    // empty 900 ms, a nameless piece for one reading (being made), empty 900 ms again: the wait starts again, no ask
    seats[0].slot[0] = Empty();
    for (const std::uint64_t to = t + 900; t < to; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
    seats[0].slot[0] = Holds("");
    CHECK_FALSE(sync.Next(seats, t, &lines));
    t += 16;
    seats[0].slot[0] = Empty();
    for (const std::uint64_t to = t + 900; t < to; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
    // a Deku stick for a moment, the flags unknown for a frame, the piece taken off for a frame: each starts it again
    for (int breaker = 0; breaker < 3; ++breaker) {
        auto other = seats;
        if (breaker == 0) other[0].slot[0] = Holds("Weapon_DekuStick");
        if (breaker == 1) other[0].flags = false;
        if (breaker == 2) other[0].off = {true, false};
        CHECK_FALSE(sync.Next(other, t, &lines));
        t += 16;
        for (const std::uint64_t to = t + 900; t < to; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
    }
    // another sword in the slot than the save's, then empty: another reading, timed anew
    seats[0].slot[0] = Holds("Weapon_Sword_Kokiri");
    CHECK_FALSE(sync.Next(seats, t, &lines));
    t += 16;
    for (const std::uint64_t to = t + 900; t < to; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
    seats[0].slot[0] = Empty();
    for (const std::uint64_t to = t + 900; t < to; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
    CHECK(sync.Tries(1, Kind::sword) == 0);
    // now it stays empty: exactly one ask, at kSettleMs after the first reading of this run
    const std::uint64_t from = t - 912;   // (the first empty reading of the run above: 57 readings of 16 ms)
    int asks = 0;
    std::uint64_t at = 0;
    for (const std::uint64_t to = t + 900; t < to; t += 16) {
        if (sync.Next(seats, t, &lines)) {
            ++asks;
            at = t;
            sync.Asked(1, &lines);
        }
    }
    CHECK(asks == 1);
    CHECK(at - from >= Sync::kSettleMs);
    CHECK(at - from < Sync::kSettleMs + 16);
    CHECK_FALSE(Has(lines, "given up"));
}

TEST_CASE("local gear F1: flags not read for a frame keep the seat's memo, a seen piece is said once") {
    Sync sync;
    std::vector<std::string> lines;
    std::vector<SeatSeen> seats{Seat(1, 0x5000, Holds("Weapon_Sword_Master"), Holds("Weapon_Shield_Hylian"))};
    for (std::uint64_t t = 0; t < 2'000; t += 16) CHECK_FALSE(sync.Next(seats, t, &lines));
    CHECK(lines.size() == 2);
    auto blind = seats;
    blind[0].flags = false;
    blind[0].flag = {"", ""};
    for (std::uint64_t t = 2'000; t < 3'000; t += 16) {
        CHECK_FALSE(sync.Next(t % 32 == 0 ? blind : seats, t, &lines));
    }
    CHECK(lines.size() == 2);   // (nothing said again, nothing asked)
    // away and back with its pieces: said as seen before, not as a new finding
    CHECK_FALSE(sync.Next({}, 3'000, &lines));
    lines.clear();
    CHECK_FALSE(sync.Next(seats, 3'016, &lines));
    CHECK(Has(lines, "has the weapon 'Weapon_Sword_Master' (as before)"));
    CHECK_FALSE(Has(lines, "of its own"));
}

TEST_CASE("local gear F1: a Player the game dressed itself is never asked") {
    Sync sync;
    std::vector<std::string> lines;
    const std::vector<SeatSeen> seats{Seat(1, 0x5000, Holds("Weapon_Sword_Kokiri"), Holds("Weapon_Shield_Deku"),
                                           "Weapon_Sword_Kokiri", "Weapon_Shield_Deku")};
    for (std::uint64_t t = 0; t < 20'000; t += 100) CHECK_FALSE(sync.Next(seats, t, &lines));
    CHECK(Has(lines, "has the weapon 'Weapon_Sword_Kokiri' of its own (the game's)"));
    CHECK(lines.size() == 2);   // said once each
    CHECK(sync.Quiet());
}

TEST_CASE("local gear F1: asked again after a second, given up after kMaxTries, anew for a new Player") {
    Sync sync;
    std::vector<std::string> lines;
    std::vector<SeatSeen> seats{Seat(1, 0x5000, Empty(), Holds("Weapon_Shield_Hylian"))};
    int asks = 0;
    std::uint64_t last = 0;
    for (std::uint64_t t = 0; t < 30'000; t += 16) {
        if (const auto a = sync.Next(seats, t, &lines)) {
            CHECK(a->kind == Kind::sword);
            if (asks > 0) CHECK(t - last >= Sync::kRetryMs);
            last = t;
            ++asks;
            sync.Asked(0, &lines);   // the call returned 0 and no piece came
        }
    }
    CHECK(asks == Sync::kMaxTries);
    CHECK(sync.GivenUp(1, Kind::sword));
    CHECK_FALSE(sync.GivenUp(1, Kind::shield));
    CHECK(Has(lines, "still has no weapon 'Weapon_Sword_Master' after 5 asks in a row: given up"));
    CHECK(sync.Quiet());
    // her Player is made again (a door, leaving and joining): asked anew
    seats[0].actor = 0x6000;
    std::optional<Ask> again;
    for (std::uint64_t t = 30'000; t < 33'000 && !again; t += 16) again = sync.Next(seats, t, &lines);
    REQUIRE(again);
    CHECK_FALSE(sync.GivenUp(1, Kind::sword));
}

TEST_CASE("local gear F1: a call the cave did not make is no try and is asked again at once") {
    Sync sync;
    std::vector<SeatSeen> seats{Seat(2, 0x5000, Empty(), Holds("Weapon_Shield_Hylian"))};
    CHECK_FALSE(sync.Next(seats, 0, nullptr));
    REQUIRE(sync.Next(seats, 2'000, nullptr));
    sync.NotAsked();
    CHECK_FALSE(sync.Pending());
    CHECK(sync.Tries(2, Kind::sword) == 0);
    const auto a = sync.Next(seats, 2'016, nullptr);
    REQUIRE(a);
    CHECK(a->player == 2);
    CHECK(sync.Tries(2, Kind::sword) == 1);
}

TEST_CASE("local gear F1: a new sword in the save is put on, a Deku stick is left alone, off stays off") {
    Sync sync;
    std::vector<std::string> lines;
    std::vector<SeatSeen> seats{Seat(1, 0x5000, Holds("Weapon_Sword_Kokiri"), Holds("Weapon_Shield_Deku"),
                                     "Weapon_Sword_Kokiri", "Weapon_Shield_Deku")};
    CHECK_FALSE(sync.Next(seats, 5'000, &lines));
    // player 1 equips the Master Sword at the pause: the flag changes, her Link still has the Kokiri Sword
    seats[0].flag[0] = "Weapon_Sword_Master";
    CHECK_FALSE(sync.Next(seats, 9'000, &lines));   // (first seen now: held for kSettleMs first)
    CHECK_FALSE(sync.Next(seats, 9'000 + Sync::kSettleMs - 1, &lines));
    const auto a = sync.Next(seats, 9'000 + Sync::kSettleMs, &lines);
    REQUIRE(a);
    CHECK(*a == Ask{1, Kind::sword, "Weapon_Sword_Master"});
    sync.Asked(1, &lines);
    // a Deku stick taken in the sword hand: nothing asked, said once
    seats[0].slot[0] = Holds("Weapon_Sword_DekuStick");
    lines.clear();
    for (std::uint64_t t = 12'000; t < 20'000; t += 100) CHECK_FALSE(sync.Next(seats, t, &lines));
    CHECK(lines.size() == 1);
    CHECK(Has(lines, "holds 'Weapon_Sword_DekuStick' in the weapon slot: left alone"));
    // that player took the shield off (coop_unequip.h) and the Player was made again without one: not put on
    seats[0].actor = 0x7000;
    seats[0].slot = {Holds("Weapon_Sword_Master"), Empty()};
    seats[0].off = {false, true};
    lines.clear();
    for (std::uint64_t t = 20'000; t < 30'000; t += 100) CHECK_FALSE(sync.Next(seats, t, &lines));
    CHECK(Has(lines, "took the shield 'Weapon_Shield_Deku' off"));
    // put on again: asked
    seats[0].off = {false, false};
    CHECK_FALSE(sync.Next(seats, 30'000, &lines));
    const auto b = sync.Next(seats, 30'000 + Sync::kSettleMs, &lines);
    REQUIRE(b);
    CHECK(b->kind == Kind::shield);
}

TEST_CASE("local gear F1: no seat, an unknown seat number, a Player not in play, nothing asked") {
    Sync sync;
    CHECK_FALSE(sync.Next({}, 5'000, nullptr));
    CHECK(sync.Quiet());
    std::vector<SeatSeen> seats{Seat(0, 0x5000, Empty(), Empty()), Seat(4, 0x5000, Empty(), Empty()),
                                Seat(1, 0, Empty(), Empty())};
    for (std::uint64_t t = 0; t < 5'000; t += 100) CHECK_FALSE(sync.Next(seats, t, nullptr));
    CHECK_FALSE(sync.GivenUp(0, Kind::sword));
    CHECK_FALSE(sync.GivenUp(9, Kind::sword));
    CHECK(sync.Tries(0, Kind::sword) == 0);
    // unreadable slots: waits, never asks
    std::vector<SeatSeen> blind{Seat(1, 0x5000, SlotSeen{}, SlotSeen{})};
    for (std::uint64_t t = 0; t < 5'000; t += 100) CHECK_FALSE(sync.Next(blind, t, nullptr));
    CHECK_FALSE(sync.Quiet());
}

TEST_CASE("local gear F1: two Saria seats are served in turn") {
    Sync sync;
    std::vector<SeatSeen> seats{Seat(1, 0x5000, Empty(), Empty()), Seat(2, 0x6000, Empty(), Empty())};
    CHECK_FALSE(sync.Next(seats, 0, nullptr));
    std::vector<Ask> asked;
    for (std::uint64_t t = 1'000; t < 1'100; t += 16) {
        if (const auto a = sync.Next(seats, t, nullptr)) {
            asked.push_back(*a);
            sync.Asked(1, nullptr);
        }
    }
    REQUIRE(asked.size() == 4);
    CHECK(asked[0] == Ask{1, Kind::sword, "Weapon_Sword_Master"});
    CHECK(asked[1] == Ask{1, Kind::shield, "Weapon_Shield_Hylian"});
    CHECK(asked[2] == Ask{2, Kind::sword, "Weapon_Sword_Master"});
    CHECK(asked[3] == Ask{2, Kind::shield, "Weapon_Shield_Hylian"});
}

TEST_CASE("local gear F7: true places, distances, turns and angles") {
    // a skeleton's world array is kept against a moved origin: owner place minus its Root's world place
    const M4 root = World(kOne, {100, 0, 50});
    const M4 hand = World(kOne, {100.3f, 1.2f, 50.1f});
    const Vec3 at = TruePlace(hand, {-20, 80, 7}, root);
    CHECK(at[0] == doctest::Approx(-19.7f));
    CHECK(at[1] == doctest::Approx(81.2f));
    CHECK(at[2] == doctest::Approx(7.1f));
    CHECK(Dist({0, 0, 0}, {3, 4, 0}) == doctest::Approx(5.0f));
    CHECK(Finite(Vec3{1, 2, 3}));
    CHECK_FALSE(Finite(Vec3{1, std::numeric_limits<float>::quiet_NaN(), 3}));
    CHECK_FALSE(Finite(World(kOne, {std::numeric_limits<float>::infinity(), 0, 0})));
    // the puppet's draw scale is taken off a turn
    const auto t = Turn(World(TurnY(30), {0, 0, 0}, 0.94f));
    REQUIRE(t);
    CHECK(AngleDeg(*t, TurnY(30)) == doctest::Approx(0.0f).epsilon(0.01));
    CHECK(AngleDeg(TurnY(0), TurnY(30)) == doctest::Approx(30.0f).epsilon(0.001));
    CHECK(AngleDeg(TurnY(-45), TurnY(45)) == doctest::Approx(90.0f).epsilon(0.001));
    CHECK(AngleDeg(TurnY(0), TurnY(180)) == doctest::Approx(180.0f).epsilon(0.001));
    CHECK_FALSE(Turn(M4{}));   // a flat matrix has no turn
    // an actor's rows are the world matrix's columns
    const M3 y30 = TurnY(30);
    CoopPuppet::Mat3 rows{};
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) rows[r * 3 + c] = y30[c * 3 + r];
    CHECK(AngleDeg(TurnOfActorRows(rows), y30) == doctest::Approx(0.0f).epsilon(0.01));
}

TEST_CASE("local gear F7: the carry moves the piece by her hand minus her Player's hand") {
    Hands link, her;
    link.at = {Vec3{10.0f, 1.30f, 5.0f}, Vec3{10.4f, 1.30f, 5.0f}};
    her.at = {Vec3{10.0f, 1.22f, 5.0f}, Vec3{10.38f, 1.22f, 5.01f}};
    link.have = her.have = {true, true};
    // the hookshot sits on her Player's right hand bone
    CarryNo why = CarryNo::not_finite;
    const auto plan = PlanCarry({10.4f, 1.30f, 5.0f}, link, her, &why);
    REQUIRE(plan);
    CHECK(why == CarryNo::ok);
    CHECK(plan->hand == 1);
    CHECK(plan->from_hand == doctest::Approx(0.0f));
    CHECK(plan->move[0] == doctest::Approx(-0.02f));
    CHECK(plan->move[1] == doctest::Approx(-0.08f));
    CHECK(plan->move[2] == doctest::Approx(0.01f));
    CHECK(plan->length == doctest::Approx(Dist(link.at[1], her.at[1])));
    // after the move the piece is exactly as far from her hand as it was from his
    const Vec3 moved = Moved(Vec3{10.4f, 1.30f, 5.0f}, plan->move);
    CHECK(Dist(moved, her.at[1]) == doctest::Approx(0.0f).epsilon(1e-4));
    // a bone far down the chain (the hook 20 m out) moves by the same few centimetres, no more
    const M4 tip = Moved(World(TurnY(12), {30.0f, 1.4f, 5.0f}), plan->move);
    CHECK(tip[12] == doctest::Approx(29.98f));
    CHECK(tip[13] == doctest::Approx(1.32f));
    CHECK(tip[0] == doctest::Approx(TurnY(12)[0]));   // its turn is untouched
    // the left hand is taken when the piece is there
    const auto left = PlanCarry({10.02f, 1.31f, 5.0f}, link, her);
    REQUIRE(left);
    CHECK(left->hand == 0);
}

TEST_CASE("local gear F7: nothing is moved when the reading is not a held piece") {
    Hands link, her;
    link.at = {Vec3{10.0f, 1.30f, 5.0f}, Vec3{10.4f, 1.30f, 5.0f}};
    her.at = {Vec3{10.0f, 1.22f, 5.0f}, Vec3{10.4f, 1.22f, 5.0f}};
    link.have = her.have = {true, true};
    CarryNo why = CarryNo::ok;
    // put away on the back, or a piece the game keeps elsewhere: not at a hand
    CHECK_FALSE(PlanCarry({10.2f, 1.30f + kHandReach + 0.5f, 5.0f}, link, her, &why));
    CHECK(why == CarryNo::not_in_hand);
    // her puppet parked 500 m down (a cutscene), or any other gap that is no size difference
    Hands parked = her;
    parked.at[1][1] -= 500.0f;
    CHECK_FALSE(PlanCarry({10.4f, 1.30f, 5.0f}, link, parked, &why));
    CHECK(why == CarryNo::too_far);
    Hands edge = her;
    edge.at[1] = {10.4f, 1.30f - kMaxCarry - 0.01f, 5.0f};
    CHECK_FALSE(PlanCarry({10.4f, 1.30f, 5.0f}, link, edge, &why));
    // not a number anywhere
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(PlanCarry({nan, 1.30f, 5.0f}, link, her, &why));
    CHECK(why == CarryNo::not_finite);
    Hands bad = her;
    bad.at[1][2] = nan;
    CHECK_FALSE(PlanCarry({10.4f, 1.30f, 5.0f}, link, bad, &why));
    CHECK(why == CarryNo::not_finite);
    // a hand bone missing on one body: the other hand is used, none: nothing
    Hands one = her;
    one.have = {true, false};
    const auto plan = PlanCarry({10.4f, 1.30f, 5.0f}, link, one, &why);
    REQUIRE(plan);
    CHECK(plan->hand == 0);
    Hands none = her;
    none.have = {false, false};
    CHECK_FALSE(PlanCarry({10.4f, 1.30f, 5.0f}, link, none, &why));
    CHECK(why == CarryNo::no_hand);
}

TEST_CASE("local gear F7: a piece the game did not place anew is not moved twice") {
    CarryMemo memo;
    const Vec3 game{10.4f, 1.30f, 5.0f}, carried{10.4f, 1.22f, 5.0f};
    CHECK(memo.Fresh(0x9000, game));
    memo.Wrote(0x9000, carried);
    // the next frame the game put it back on his hand: fresh
    CHECK(memo.Fresh(0x9000, game));
    // a frozen frame (a pause): still where we left it
    CHECK_FALSE(memo.Fresh(0x9000, carried));
    // another piece at the same place is fresh
    CHECK(memo.Fresh(0x9100, carried));
    memo.Forget();
    CHECK(memo.Fresh(0x9000, carried));
    CHECK(memo.Piece() == 0);
}

TEST_CASE("local gear F7: carry full, the rigid step from his hand to hers") {
    const Vec3 his{10.4f, 1.30f, 5.0f}, hers{10.4f, 1.22f, 5.0f};
    // same turn: the rigid step is the move
    const Rigid same = RigidBetween(TurnY(40), his, TurnY(40), hers);
    const Vec3 p = Moved(Vec3{10.9f, 1.35f, 5.2f}, same);
    CHECK(p[0] == doctest::Approx(10.9f));
    CHECK(p[1] == doctest::Approx(1.27f));
    CHECK(p[2] == doctest::Approx(5.2f));
    // her hand turned 90 degrees more about y: a point 1 m along his hand's x is 1 m along hers
    const Rigid r = RigidBetween(TurnY(0), his, TurnY(90), hers);
    const Vec3 q = Moved(Vec3{his[0] + 1.0f, his[1], his[2]}, r);
    const M3 y90 = TurnY(90);
    CHECK(q[0] == doctest::Approx(hers[0] + y90[0]).epsilon(1e-4));
    CHECK(q[1] == doctest::Approx(hers[1]));
    CHECK(q[2] == doctest::Approx(hers[2] + y90[2]).epsilon(1e-4));
    // the hand itself lands on her hand, with her turn
    const M4 moved = Moved(World(TurnY(0), his), r);
    CHECK(moved[12] == doctest::Approx(hers[0]));
    CHECK(moved[13] == doctest::Approx(hers[1]));
    CHECK(moved[14] == doctest::Approx(hers[2]));
    const auto turn = Turn(moved);
    REQUIRE(turn);
    CHECK(AngleDeg(*turn, y90) == doctest::Approx(0.0f).epsilon(0.01));
    // an actor's rows follow the same turn
    CoopPuppet::Mat3 rows{1, 0, 0, 0, 1, 0, 0, 0, 1};
    CHECK(AngleDeg(TurnOfActorRows(MovedActorRows(rows, r)), y90) == doctest::Approx(0.0f).epsilon(0.01));
    CHECK(AngleDeg(TurnOfActorRows(MovedActorRows(rows, same)), kOne) == doctest::Approx(0.0f).epsilon(0.01));
}

TEST_CASE("local gear F8: the nearest bone, hand or away, and the probe's line as attach-report.py reads it") {
    const std::vector<Vec3> places{{0, 1.3f, 0}, {0.4f, 1.3f, 0}, {0.2f, 1.2f, -0.2f}, {0, 1.25f, 0.1f}};
    CHECK(Nearest({0.39f, 1.3f, 0}, places, {1, 1, 1, 1}) == 1);
    CHECK(Nearest({0.39f, 1.3f, 0}, places, {1, 0, 1, 1}) == 2);
    CHECK(Nearest({0.2f, 1.2f, -0.25f}, places, {1, 1, 1, 1}) == 2);
    CHECK(Nearest({0, 0, 0}, places, {0, 0, 0, 0}) == -1);
    CHECK(HandOrAway("Weapon_L") == "hand");
    CHECK(HandOrAway("Weapon_R") == "hand");
    CHECK(HandOrAway("Pod_A") == "away");
    CHECK(HandOrAway("Ph_ArmStrap") == "away");

    ProbeSlot p;
    p.player = 1;
    p.adult = true;
    p.slot = 3;
    p.piece = "Weapon_Range_Bow";
    p.bone = "Weapon_L";
    p.anim = "Bow_Aim_Wait";
    p.d = 0.012f;
    p.ang = 1.5f;
    p.src_d = 0.004f;
    p.src_ang = 0.25f;
    p.hand_l = 0.081f;
    p.hand_r = 0.079f;
    CHECK(ProbeLine(p) == "coop: attach: P2 adult slot 3 'Weapon_Range_Bow' hand bone Weapon_L d 0.012 ang 1.5 src d 0.004 "
                          "ang 0.2 hands L 0.081 R 0.079 anim 'Bow_Aim_Wait'");
    p.adult = false;
    p.slot = 0;
    p.piece = "Weapon_Sword_Kokiri";
    p.bone = "Pod_A";
    p.anim = "";
    CHECK(ProbeLine(p).rfind("coop: attach: P2 kid slot 0 'Weapon_Sword_Kokiri' away bone Pod_A d ", 0) == 0);
}

TEST_CASE("local gear: Saria can wear every selected shared sword and shield exactly once") {
    for (std::string sword : {"Weapon_Sword_Master", "Weapon_Sword_Kokiri", "Weapon_Sword_Giant",
                              "Weapon_Sword_Biggoron", "Weapon_Sword_BrokenGiant"}) {
        for (std::string shield : {"Weapon_Shield_Deku", "Weapon_Shield_Hylian", "Weapon_Shield_Mirror"}) {
            CAPTURE(sword);
            CAPTURE(shield);
            Sync sync;
            std::vector<std::string> lines;
            std::vector<SeatSeen> seats{Seat(1, 0x5000, Empty(), Empty(), sword, shield)};
            CHECK_FALSE(sync.Next(seats, 10000, &lines));
            const auto first = sync.Next(seats, 10000 + Sync::kSettleMs, &lines);
            REQUIRE(first);
            CHECK(*first == Ask{1, Kind::sword, sword});
            sync.Asked(1, &lines);
            seats[0].slot[0] = Holds(sword);
            const auto second = sync.Next(seats, 10016 + Sync::kSettleMs, &lines);
            REQUIRE(second);
            CHECK(*second == Ask{1, Kind::shield, shield});
            sync.Asked(1, &lines);
            seats[0].slot[1] = Holds(shield);
            CHECK_FALSE(sync.Next(seats, 20000, &lines));
            CHECK(sync.Quiet());
        }
    }
}
