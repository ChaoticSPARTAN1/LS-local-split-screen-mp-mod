// SPDX-License-Identifier: GPL-3.0-or-later
// The pause close-up's Saria in the equipped tunic's outfit (lichii/hook/coop_pause_tunic.h). The manager's side of
// it is in local_pause_saria_test.cpp ("pause saria: outfits, ...").
#include <doctest/doctest.h>

#include "coop_pause_tunic.h"

namespace {

namespace T = CoopPauseTunic;
using T::Tunic;

TEST_CASE("pause tunic: the tunic from the equipped armor's name, a kid always green") {
    CHECK(T::TunicOf("Armor_Adult_Goron", true) == Tunic::goron);
    CHECK(T::TunicOf("Armor_Adult_Zora", true) == Tunic::zora);
    CHECK(T::TunicOf("Armor_Adult_Kokiri", true) == Tunic::kokiri);
    CHECK(T::TunicOf("", true) == Tunic::kokiri);
    CHECK(T::TunicOf("Armor_Adult_HoverBoot", true) == Tunic::kokiri);
    CHECK(T::TunicOf("Armor_Adult_Goron", false) == Tunic::kokiri);   // (back from the future: the flag stays)
    CHECK(T::TunicOf("Armor_Adult_Zora", false) == Tunic::kokiri);
    CHECK(T::Name(Tunic::kokiri) == "Kokiri");
    CHECK(T::Name(Tunic::goron) == "Goron");
    CHECK(T::Name(Tunic::zora) == "Zora");
}

TEST_CASE("pause tunic: her pouch actors, the in-play outfits' names with Pouch") {
    CHECK(T::ActorFor(false, Tunic::kokiri) == "CoopPouchSaria_Child");
    CHECK(T::ActorFor(false, Tunic::goron) == "CoopPouchSaria_Child");
    CHECK(T::ActorFor(true, Tunic::kokiri) == "CoopPouchSaria_Adult");
    CHECK(T::ActorFor(true, Tunic::goron) == "CoopPouchSaria_Adult_Goron");
    CHECK(T::ActorFor(true, Tunic::zora) == "CoopPouchSaria_Adult_Zora");
}

TEST_CASE("pause tunic: the switches, on and live by default") {
    CHECK(T::Switches::From(nullptr, nullptr) == T::Switches{true, true});
    CHECK(T::Switches::From("1", "on") == T::Switches{true, true});
    CHECK(T::Switches::From("0", nullptr) == T::Switches{false, true});
    CHECK(T::Switches::From("off", nullptr) == T::Switches{false, true});
    CHECK(T::Switches::From("green", nullptr) == T::Switches{false, true});
    CHECK(T::Switches::From(nullptr, "0") == T::Switches{true, false});
    CHECK(T::Switches::From(nullptr, "off") == T::Switches{true, false});
    CHECK(T::Switches::From(nullptr, "green") == T::Switches{true, true});   // (not a word of the live switch)
}

TEST_CASE("pause tunic: the green outfit is made first, then an adult's Goron and Zora ones the pack has") {
    T::Set set;
    const T::Switches on;
    set.pack = {true, true, true};
    CHECK(T::NextToMake(set, true, on) == Tunic::kokiri);
    CHECK(T::NextToMake(set, false, on) == Tunic::kokiri);
    set.made[0] = true;
    CHECK(T::NextToMake(set, true, on) == Tunic::goron);
    CHECK_FALSE(T::NextToMake(set, false, on).has_value());                    // (a kid: one outfit)
    CHECK_FALSE(T::NextToMake(set, true, T::Switches{false, true}).has_value());   // (the switch off: as before)
    set.made[1] = true;
    CHECK(T::NextToMake(set, true, on) == Tunic::zora);
    set.made[2] = true;
    CHECK_FALSE(T::NextToMake(set, true, on).has_value());
    // An older pack without one of them, and one whose create failed too often, are passed.
    T::Set old;
    old.made[0] = true;
    old.pack = {true, false, true};
    CHECK(T::NextToMake(old, true, on) == Tunic::zora);
    old.given_up[2] = true;
    CHECK_FALSE(T::NextToMake(old, true, on).has_value());
}

TEST_CASE("pause tunic: the equipped tunic's outfit shows when it is made, else the green one") {
    T::Set set;
    set.made = {true, true, false};
    const T::Switches on;
    CHECK(T::Pick(Tunic::kokiri, set, on) == Tunic::kokiri);
    CHECK(T::Pick(Tunic::goron, set, on) == Tunic::goron);
    CHECK(T::Pick(Tunic::zora, set, on) == Tunic::kokiri);   // (not made yet, or not in the pack)
    CHECK(T::Pick(Tunic::goron, set, T::Switches{false, true}) == Tunic::kokiri);
}

TEST_CASE("pause tunic: in an open menu the link alone moves only off a sleeping actor, live only between her outfits") {
    const T::Switches on;
    constexpr std::uint32_t awake = T::addr::kStatePresent, asleep = T::addr::kStateAsleep;
    CHECK(T::SwapInMenu(asleep, asleep, false, on) == T::Swap::link);   // (the frame of her plus: Link still sleeps)
    CHECK(T::SwapInMenu(asleep, asleep, true, on) == T::Swap::link);    // (a page without the figure)
    CHECK(T::SwapInMenu(awake, asleep, true, on) == T::Swap::live);     // (Equip with A)
    CHECK(T::SwapInMenu(awake, asleep, false, on) == T::Swap::none);    // (Link against hers: too late, as before)
    CHECK(T::SwapInMenu(awake, awake, true, on) == T::Swap::wait);      // (the other one is not asleep yet: next frame)
    CHECK(T::SwapInMenu(awake, 3, true, on) == T::Swap::wait);
    CHECK(T::SwapInMenu(3, asleep, true, on) == T::Swap::wait);         // (hers on its way: not the link alone)
    CHECK(T::SwapInMenu(3, asleep, false, on) == T::Swap::link);        // (Link's, as before the outfits)
    CHECK(T::SwapInMenu(3, asleep, true, T::Switches{true, false}) == T::Swap::none);
    CHECK(T::SwapInMenu(awake, asleep, true, T::Switches{true, false}) == T::Swap::none);   // (live off)
    CHECK(T::SwapInMenu(awake, asleep, true, T::Switches{false, true}) == T::Swap::none);
}

TEST_CASE("pause tunic: a live change shows the new outfit, then puts the old one to sleep") {
    T::Live live;
    CHECK_FALSE(live.Busy());
    live.Start(0x1000, 0x2000);
    CHECK(live.Busy());
    CHECK(live.Now() == T::Live::Step::show);
    CHECK(live.From() == 0x1000u);
    CHECK(live.To() == 0x2000u);
    live.Done();
    CHECK(live.Now() == T::Live::Step::sleep);
    live.Done();
    CHECK_FALSE(live.Busy());
    live.Start(1, 2);
    live.Drop();
    CHECK_FALSE(live.Busy());
}

}  // namespace
