// SPDX-License-Identifier: GPL-3.0-or-later
// A worn mask drawn on Saria: the game's show byte and call (lichii/hook/coop_saria_mask.h). Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include "coop_puppet.h"
#include "coop_puppet_sound.h"
#include "coop_saria_mask.h"

namespace {
namespace M = CoopSariaMask;
}  // namespace

TEST_CASE("saria mask: the game's addresses, as the lifted code has them") {
    CHECK(M::kShowHeadArmor == 0x33abfa0u);
    CHECK(M::kShowBootsArmor == 0x33abfd0u);
    CHECK(M::kShowHeadArmorEu == 0x470u);
    CHECK(M::kHeadArmorHairBack == 0x4b8240u);
    // the armor links' shown bytes follow the 8 hand slots' bytes (coop_puppet.h kEquipSlotBits)
    CHECK(M::kArmorShownBytes == CoopPuppet::addr::kEquipSlotBits + 8);
    CHECK(M::kBootsShownBytes == M::kArmorShownBytes + 2);
    CHECK(CoopPuppet::kGearKinds[2] == CoopPuppet::addr::kArmorKindFirst);       // the head piece is gear 2, kind 7
    CHECK(CoopPuppet::kGearKinds[4] == CoopPuppet::addr::kArmorKindFirst + 2);   // boots are gear 4, kind 9
}

TEST_CASE("saria mask: the shown byte: low two bits 2 drawn, 1 not, the show call keeps the rest") {
    CHECK(M::HeadShown(0x02) == M::Head::shown);
    CHECK(M::HeadShown(0xf6) == M::Head::shown);
    CHECK(M::HeadShown(0x01) == M::Head::not_shown);
    CHECK(M::HeadShown(0x00) == M::Head::other);
    CHECK(M::HeadShown(0x03) == M::Head::other);
    CHECK(M::ShownByte(0x01) == 0x02);
    CHECK(M::ShownByte(0xf1) == 0xf2);
    CHECK(M::ShownByte(0x00) == 0x02);
    CHECK(M::HeadShown(M::ShownByte(0x7d)) == M::Head::shown);
}

TEST_CASE("saria mask: the call's owner is our cell minus 0x470, and the cell is free in the puppet block") {
    namespace B = CoopPuppet::block;
    CHECK(M::ShowOwner(0x1000006a8ull) + M::kShowHeadArmorEu == 0x1000006a8ull);
    CHECK(B::kHeadOwnerEu >= B::kGearPtr + 8 * CoopPuppet::kGearCount);
    CHECK(B::kHeadOwnerEu + 8 <= CoopPuppetSound::block::kHandle);
    CHECK(B::kHeadOwnerEu + 8 <= B::kSize);
}

TEST_CASE("saria mask: switches: Saria puppets by default, all, off, the kid close-up rule") {
    const M::Switches def = M::Switches::From(nullptr, nullptr);
    CHECK(def.show == M::Show::saria);
    CHECK(def.kid_closeup);
    CHECK(def.ShowsOn("CoopSaria_Child"));
    CHECK(def.ShowsOn("CoopSaria_Adult_Goron"));
    CHECK_FALSE(def.ShowsOn("CoopPuppet_Child"));      // normal co-op's Link puppets: as before
    CHECK_FALSE(def.ShowsOn("Animal_Cow_LinkHouse"));
    CHECK_FALSE(def.ShowsOn("CoopSari"));
    CHECK(M::Switches::From("1", nullptr).show == M::Show::saria);
    CHECK(M::Switches::From("saria", nullptr).show == M::Show::saria);
    const M::Switches all = M::Switches::From("all", nullptr);
    CHECK(all.ShowsOn("CoopPuppet_Child"));
    CHECK(all.ShowsOn("CoopSaria_Child"));
    const M::Switches off = M::Switches::From("0", "off");
    CHECK(off.show == M::Show::off);
    CHECK_FALSE(off.ShowsOn("CoopSaria_Child"));
    CHECK_FALSE(off.kid_closeup);
    CHECK(M::Switches::From("off", "0").show == M::Show::off);
    CHECK(M::HoldsKidCloseUp(def, false, true));
    CHECK_FALSE(M::HoldsKidCloseUp(def, true, true));    // a mapped close-up holds it already
    CHECK_FALSE(M::HoldsKidCloseUp(def, false, false));  // no stand-in in the pack
    CHECK_FALSE(M::HoldsKidCloseUp(off, false, true));
}

TEST_CASE("saria mask: the head state: shown once after a wear, the hair back only after a shown piece comes off") {
    M::HeadState h;
    CHECK_FALSE(h.Due());
    h.Worn(0x1, true);
    CHECK(h.show);
    CHECK(h.Due());
    h.ShowMade();
    CHECK_FALSE(h.Due());
    CHECK(h.shown);
    CHECK(h.check);
    // taken off: the hair call once
    h.TakenOff();
    CHECK(h.hair_back);
    CHECK_FALSE(h.shown);
    CHECK(h.Due());
    h.HairMade();
    CHECK_FALSE(h.Due());
    // taken off without ever being shown: no hair call
    h.Worn(0x1, false);
    CHECK_FALSE(h.Due());
    h.TakenOff();
    CHECK_FALSE(h.hair_back);
    // the equip call said no: nothing
    h.Worn(0x0, true);
    CHECK_FALSE(h.Due());
    // worn, then the head wanted empty before the call was made: no show
    h.Worn(0x101, true);   // (only the low byte counts: 0x01)
    CHECK(h.show);
    h.HeadEmpty();
    CHECK_FALSE(h.Due());
    // a new wear while the hair call is due: the show call moves the hair for the new piece
    h.Worn(1, true);
    h.ShowMade();
    h.TakenOff();
    CHECK(h.hair_back);
    h.Worn(1, true);
    CHECK_FALSE(h.hair_back);
    CHECK(h.show);
    h.Reset();
    CHECK_FALSE(h.Due());
    CHECK_FALSE(h.shown);
}

TEST_CASE("saria mask: async finish-create watchdog for masks (Bunny Hood) and boots (Hover/Iron)") {
    M::HeadState h;
    // Before shown, never re-arms
    CHECK_FALSE(h.NeedsReshow(0x01));
    h.Worn(1, true);
    CHECK_FALSE(h.NeedsReshow(0x01));   // already show=true
    h.ShowMade();
    // 0x378ab0 clobbered eu+0x13c4 back to 1 (not_shown) after async load finished -> re-arm!
    CHECK(h.NeedsReshow(0x01));
    CHECK(h.NeedsReshow(0xf1));
    // Already shown (2) or zero-initialized mock (0) -> do NOT re-arm
    CHECK_FALSE(h.NeedsReshow(0x02));
    CHECK_FALSE(h.NeedsReshow(0x00));
    h.RearmShow();
    CHECK(h.show);
    CHECK(h.Due());
    CHECK_FALSE(h.NeedsReshow(0x01));
    // Boots shown byte (eu+0x13c6): needs show whenever low two bits != 2
    CHECK(M::NeedsBootsShow(0x01));
    CHECK(M::NeedsBootsShow(0x00));
    CHECK_FALSE(M::NeedsBootsShow(0x02));
    CHECK_FALSE(M::NeedsBootsShow(0xf6));
}
