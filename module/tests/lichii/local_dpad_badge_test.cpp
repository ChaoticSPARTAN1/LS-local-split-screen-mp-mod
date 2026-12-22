// SPDX-License-Identifier: GPL-3.0-or-later
// The d-pad slots' badge switch (lichii/hook/coop_local_dpad_ud.h BadgeFrom, ledger B117, RC3.0.1): the dark shield
// behind the mask / boots (the "opaque background" ChaoticSPARTAN1 saw) is off by default, the icon alone;
// LICHII_COOP_LOCAL_DPAD_UD_BADGE=1 brings the badge back. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "coop_local_dpad_ud.h"

namespace {
using CoopLocalDpadUd::Kind;
using CoopLocalDpadUd::Pic;
using CoopLocalDpadUd::Slot;
using CoopLocalDpadUd::Slots;
int Count(const std::vector<Pic>& v, const std::string& file) {
    int n = 0;
    for (const Pic& p : v) n += p.file == file;
    return n;
}
}  // namespace

TEST_CASE("d-pad badge B117: off unless 1") {
    CHECK_FALSE(CoopLocalDpadUd::BadgeFrom(nullptr));
    CHECK(CoopLocalDpadUd::BadgeFrom("1"));
    CHECK_FALSE(CoopLocalDpadUd::BadgeFrom(""));
    CHECK_FALSE(CoopLocalDpadUd::BadgeFrom("0"));
    CHECK_FALSE(CoopLocalDpadUd::BadgeFrom("on"));
}

TEST_CASE("d-pad badge B117: the badge under each slot's icon, or the icon alone with the switch off") {
    const CoopLocalHud::Box hud{0, 0, 960, 540};
    Slots s;
    s.up = Slot{Kind::up, "Armor_Child_Mask_Keaton", false};
    s.down = Slot{Kind::down, "Armor_Adult_HoverBoot", true};
    const auto with = CoopLocalDpadUd::Place(hud, 100, 200, s, true);
    CHECK(Count(with, "dpad-slot-base.png") == 2);
    CHECK(Count(with, "dpad-slot-glow.png") == 1);   // (the worn boots, glow switch on here)
    CHECK(Count(with, "icons/Armor_Child_Mask_Keaton.png") == 1);
    CHECK(Count(with, "icons/Armor_Adult_HoverBoot.png") == 1);
    // the badge first (behind), then the icon
    CHECK(with.front().file == "dpad-slot-base.png");
    const auto without = CoopLocalDpadUd::Place(hud, 100, 200, s, true, false);
    CHECK(Count(without, "dpad-slot-base.png") == 0);
    CHECK(Count(without, "dpad-slot-glow.png") == 0);
    CHECK(Count(without, "dpad-slot-rim.png") == 0);
    CHECK(Count(without, "icons/Armor_Child_Mask_Keaton.png") == 1);
    CHECK(Count(without, "icons/Armor_Adult_HoverBoot.png") == 1);
    // the icons at the same places either way
    const auto icon = [](const std::vector<Pic>& v, const std::string& f) {
        for (const Pic& p : v)
            if (p.file == f) return p;
        return Pic{};
    };
    CHECK(icon(with, "icons/Armor_Child_Mask_Keaton.png") == icon(without, "icons/Armor_Child_Mask_Keaton.png"));
    // the default argument is the old call: unchanged
    CHECK(CoopLocalDpadUd::Place(hud, 100, 200, s, false) == CoopLocalDpadUd::Place(hud, 100, 200, s, false, true));
}
