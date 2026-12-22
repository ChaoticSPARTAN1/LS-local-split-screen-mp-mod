// SPDX-License-Identifier: GPL-3.0-or-later
// Local split's own sword and shield take-off, the buttons (lichii/hook/coop_unequip_block.h). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include "coop_unequip_block.h"

namespace {
namespace U = CoopUnequipBlock;
namespace n = CoopUnequipBlock::npad;
using Seats = std::array<bool, U::kSeats>;
}  // namespace

TEST_CASE("unequip block: button names, hex and the two never blocked") {
    CHECK(U::ButtonsFrom("B") == std::optional<std::uint64_t>(n::B));
    CHECK(U::ButtonsFrom("r") == std::optional<std::uint64_t>(n::R));
    CHECK(U::ButtonsFrom("R,ZL") == std::optional<std::uint64_t>(n::R | n::ZL));
    CHECK(U::ButtonsFrom("B|Y") == std::optional<std::uint64_t>(n::B | n::Y));
    CHECK(U::ButtonsFrom("0x80") == std::optional<std::uint64_t>(n::R));
    CHECK(U::ButtonsFrom("none") == std::optional<std::uint64_t>(0));
    CHECK(U::ButtonsFrom("Plus") == std::optional<std::uint64_t>(0));          // (the pause: never)
    CHECK(U::ButtonsFrom("B,Minus") == std::optional<std::uint64_t>(n::B));    // (the map: never)
    CHECK(U::ButtonsFrom("0xffffffff") == std::nullopt);                       // (too big: not taken)
    CHECK_FALSE(U::ButtonsFrom("Sword").has_value());
    CHECK(U::NamesOf(n::R | n::B) == "B+R");
    CHECK(U::NamesOf(0) == "none");
}

TEST_CASE("unequip block: switches, defaults B and R, on, learning") {
    const U::Switches d = U::Switches::From(nullptr, nullptr, nullptr, nullptr);
    CHECK(d.on);
    CHECK(d.sword == n::B);
    CHECK(d.shield == n::ZL);
    CHECK_FALSE(d.shield_set);
    CHECK(d.learn);
    CHECK_FALSE(U::Switches::From("0", nullptr, nullptr, nullptr).on);
    const U::Switches s = U::Switches::From(nullptr, "Y", "ZL", "0");
    CHECK(s.sword == n::Y);
    CHECK(s.shield == n::ZL);
    CHECK(s.shield_set);
    CHECK_FALSE(s.learn);
    CHECK(U::Switches::From(nullptr, "nonsense", "nonsense", nullptr).sword == n::B);   // (a bad word: the default)
}

TEST_CASE("unequip block: the gate clears only the seat's own pieces' buttons, only while open") {
    U::Gate g;
    Seats sword{}, shield{};
    sword[1] = true;     // player 2: no sword
    shield[0] = true;    // player 1: no shield
    g.Set(true, sword, shield, n::B, n::R);
    const std::uint64_t all = n::A | n::B | n::R | n::ZL | n::Plus;
    CHECK(g.Filter(0, all) == (all & ~n::R));
    CHECK(g.Filter(1, all) == (all & ~n::B));
    CHECK(g.Filter(2, all) == all);
    CHECK(g.Filter(3, all) == all);
    CHECK(g.Raw(1) == all);              // (before the block: what the learner reads)
    CHECK(g.Blocked(1) == 1);
    CHECK(g.Filter(1, n::A) == n::A);    // (nothing blocked held: no count)
    CHECK(g.Blocked(1) == 1);
    // closed (a menu, a talk, a cutscene, no extra player): everything through
    g.Set(false, sword, shield, n::B, n::R);
    CHECK(g.Filter(0, all) == all);
    CHECK(g.Filter(1, all) == all);
    // the pause and the map are never blocked, whatever the buttons say
    g.Set(true, sword, shield, n::B | n::Plus, n::R | n::Minus);
    CHECK((g.Filter(1, n::Plus | n::B) & n::Plus) != 0);
    CHECK((g.Filter(0, n::Minus | n::R) & n::Minus) != 0);
    // out of range seats: untouched
    CHECK(g.Filter(-1, all) == all);
    CHECK(g.Filter(4, all) == all);
}

TEST_CASE("unequip block: single player is never blocked (no piece off, gate as made)") {
    U::Gate g;
    CHECK(g.Filter(0, n::B | n::R) == (n::B | n::R));
    g.Set(true, Seats{}, Seats{}, n::B, n::R);
    CHECK(g.Filter(0, n::B | n::R) == (n::B | n::R));
    CHECK(g.Mask(0) == 0);
}

TEST_CASE("unequip block: a guard animation is any command with Guard in it") {
    CHECK(U::IsGuard("Empty_ShieldGuard"));
    CHECK(U::IsGuard("CrouchGuard"));
    CHECK(U::IsGuard("Equip_On_Boomerang_ShieldGuard_Caution"));
    CHECK(U::IsGuard("guard"));
    CHECK_FALSE(U::IsGuard("Empty_Shield"));
    CHECK_FALSE(U::IsGuard("Wait"));
    CHECK_FALSE(U::IsGuard(""));
}

TEST_CASE("unequip block: the learner reads the shield's button from three guards") {
    U::Learner l;
    const auto guard = [&l](int seat, std::uint64_t held, int frames) {
        std::optional<std::uint64_t> got;
        for (int i = 0; i < frames; ++i)
            if (const auto b = l.See(seat, true, held)) got = b;
        l.See(seat, false, 0);
        return got;
    };
    CHECK_FALSE(guard(0, n::ZL | n::R, 8).has_value());   // (two buttons held: not yet)
    CHECK_FALSE(guard(1, n::R | n::A, 8).has_value());    // (R left alone, but two guards only)
    const auto got = guard(0, n::R, 8);                    // the third guard, 24 frames
    REQUIRE(got.has_value());
    CHECK(*got == n::R);
    CHECK(l.Learned() == std::optional<std::uint64_t>(n::R));
    CHECK_FALSE(guard(0, n::R, 8).has_value());           // (said once)
}

TEST_CASE("unequip block: a guard with no common button starts the learner again") {
    U::Learner l;
    for (int i = 0; i < 5; ++i) l.See(0, true, n::R);
    l.See(0, false, 0);
    l.See(0, true, n::ZL);   // (no button in common: R and ZL)
    CHECK(l.Resets() == 1);
    CHECK_FALSE(l.Learned().has_value());
    // the pause and the map are not counted as the shield's
    U::Learner m;
    for (int g = 0; g < 4; ++g) {
        for (int i = 0; i < 10; ++i) m.See(0, true, n::Plus);
        m.See(0, false, 0);
    }
    CHECK_FALSE(m.Learned().has_value());
    // a seat out of range is not counted
    CHECK_FALSE(m.See(7, true, n::R).has_value());
}

TEST_CASE("unequip block: the learner never learns A, Plus, Minus or the sword's buttons") {
    const auto learn = [](std::uint64_t held, std::uint64_t sword) {
        U::Learner l;
        std::optional<std::uint64_t> got;
        for (int g = 0; g < 4; ++g) {
            for (int i = 0; i < 10; ++i)
                if (const auto b = l.See(0, true, held, sword)) got = b;
            l.See(0, false, 0, sword);
        }
        return got;
    };
    CHECK_FALSE(learn(n::A, n::B).has_value());              // (A alone through every guard: never the shield's)
    CHECK(learn(n::A | n::R, n::B) == std::optional<std::uint64_t>(n::R));
    CHECK_FALSE(learn(n::B, n::B).has_value());              // (the sword's button)
    CHECK(learn(n::B | n::ZL, n::B) == std::optional<std::uint64_t>(n::ZL));
    CHECK_FALSE(learn(n::R, n::B | n::R).has_value());       // (a sword variable naming R: R is not learned)
    CHECK_FALSE(learn(n::A | n::Plus | n::Minus, n::B).has_value());
    CHECK(learn(n::R, n::B) == std::optional<std::uint64_t>(n::R));
}

TEST_CASE("unequip block: the shield's buttons, the variable over the learned over the default") {
    const U::Switches d = U::Switches::From(nullptr, nullptr, nullptr, nullptr);
    CHECK(U::ShieldButtons(d, std::nullopt) == n::ZL);
    CHECK(U::ShieldButtons(d, n::R) == n::R);
    CHECK(U::ShieldButtons(U::Switches::From(nullptr, nullptr, "L", nullptr), n::R) == n::L);
    CHECK(U::ShieldButtons(U::Switches::From(nullptr, nullptr, nullptr, "0"), n::R) == n::ZL);
}
