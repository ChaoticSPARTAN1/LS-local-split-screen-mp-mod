// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for B091 Boots + Tunics + Masks + Link-P2 EquipmentUser sync (coop_local_armor_sync.h).
// Credit: ChaoticSPARTAN1.
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_armor_sync.h"

namespace {

struct FakeMem {
    std::map<std::uint64_t, std::vector<std::uint8_t>> mem;
    void Alloc(std::uint64_t base, std::size_t size) { mem[base].assign(size, 0); }
    bool Write(std::uint64_t a, const void* in, std::size_t n) {
        for (auto& [base, v] : mem)
            if (a >= base && a + n <= base + v.size()) {
                std::memcpy(v.data() + (a - base), in, n);
                return true;
            }
        return false;
    }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (const auto& [base, v] : mem)
            if (a >= base && a + n <= base + v.size()) {
                std::memcpy(out, v.data() + (a - base), n);
                return true;
            }
        return false;
    }
    template <class T>
    void Put(std::uint64_t a, const T& val) {
        Write(a, &val, sizeof(T));
    }
    void PutStr(std::uint64_t a, const std::string& s) {
        std::vector<char> buf(s.size() + 1, 0);
        std::memcpy(buf.data(), s.data(), s.size());
        Write(a, buf.data(), buf.size());
    }
    CoopLocalArmorSync::ReadFn Reader() const {
        return [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
    }
    CoopLocalArmorSync::WriteFn Writer() {
        return [this](std::uint64_t a, const void* in, std::size_t n) { return Write(a, in, n); };
    }
};

constexpr std::uint64_t kMain = 0x80020000ull;

struct Fixture {
    FakeMem m;
    std::uint64_t actor = 0x100000;
    std::uint64_t parts = 0x110000;
    std::uint64_t eu = 0x120000;
    std::uint64_t scratch = 0x130000;
    std::uint64_t next_obj = 0x200000;

    Fixture() {
        m.Alloc(actor, 0x400);
        m.Alloc(parts, 0x400);
        m.Alloc(eu, 0x400);
        m.Alloc(scratch, 256);
        m.Put<std::uint32_t>(actor + CoopLocalArmorSync::addr::kActorState, CoopLocalArmorSync::addr::kStatePresent);
        m.Put<std::uint64_t>(actor + CoopLocalArmorSync::addr::kActorParts, parts);
        m.Put<std::uint64_t>(parts + CoopLocalArmorSync::addr::kPartsEquipmentUser, eu);
        // Mark hand slots 0..7 and armor links 0..4 empty (id = 0xFFFFFFFF).
        for (std::uint32_t i = 0; i < 8; i++)
            m.Put<std::uint32_t>(eu + CoopLocalArmorSync::addr::kEquipSlots + i * CoopLocalArmorSync::addr::kEquipSlotStride +
                                     CoopLocalArmorSync::addr::kEquipSlotId,
                                 0xFFFFFFFFu);
        for (std::uint32_t i = 0; i < 13; i++)
            m.Put<std::uint32_t>(eu + CoopLocalArmorSync::addr::kArmorLinks + i * CoopLocalArmorSync::addr::kEquipSlotStride +
                                     CoopLocalArmorSync::addr::kEquipSlotId,
                                 0xFFFFFFFFu);
    }

    void SetLink(std::uint32_t index, bool armor, const std::string& name) {
        const std::uint64_t link = eu + (armor ? CoopLocalArmorSync::addr::kArmorLinks : CoopLocalArmorSync::addr::kEquipSlots) +
                                   index * CoopLocalArmorSync::addr::kEquipSlotStride;
        if (name.empty()) {
            m.Put<std::uint32_t>(link + CoopLocalArmorSync::addr::kEquipSlotId, 0xFFFFFFFFu);
            return;
        }
        const std::uint64_t holder = next_obj;
        const std::uint64_t piece = next_obj + 0x100;
        const std::uint64_t str = next_obj + 0x500;
        next_obj += 0x1000;
        m.Alloc(holder, 0x60);
        m.Alloc(piece, 0x300);
        m.Alloc(str, 0x80);
        m.Put<std::uint32_t>(link + CoopLocalArmorSync::addr::kEquipSlotId, 7);
        m.Put<std::uint64_t>(link + CoopLocalArmorSync::addr::kEquipSlotHolder, holder);
        m.Put<std::uint64_t>(holder + CoopLocalArmorSync::addr::kHolderActor, piece);
        m.Put<std::uint32_t>(piece + CoopLocalArmorSync::addr::kActorState, CoopLocalArmorSync::addr::kStatePresent);
        m.Put<std::uint64_t>(piece + CoopLocalArmorSync::addr::kActorName, str);
        m.PutStr(str, name);
    }
};

}  // namespace

TEST_SUITE("local armor sync B091") {

TEST_CASE("Runner equips and unequips B091 Boots, Goron/Zora Tunics, Kid Masks, and Link-P2 Sword/Shield") {
    Fixture f;
    CoopLocalArmorSync::Runner runner(true);
    std::array<CoopLocalArmorSync::Want, 4> seats{};
    seats[1].actor = f.actor;
    seats[1].adult = true;
    seats[1].is_saria = true;
    seats[1].tunic = "Armor_Adult_Goron";
    seats[1].boots = "Armor_Adult_HoverBoot";

    // Step 1: allocates 128-byte scratch buffer on first equip.
    std::string log;
    auto c = runner.Step(kMain, 1000, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kMalloc);
    c = runner.Step(kMain, 1000, seats, f.m.Reader(), f.m.Writer(), true, f.scratch, &log);
    CHECK_FALSE(c);

    // Step 2: equips Hover Boots (kind 9) first.
    c = runner.Step(kMain, 1100, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[0] == f.eu);
    CHECK(c->x[1] == 9);
    char name_buf[64]{};
    f.m.Read(f.scratch + 8, name_buf, sizeof name_buf);
    CHECK(std::string(name_buf) == "Armor_Adult_HoverBoot");
    f.SetLink(2, true, "Armor_Adult_HoverBoot");
    runner.Step(kMain, 1100, seats, f.m.Reader(), f.m.Writer(), true, 0);

    // Step 3 (after cooldown): equips Goron Tunic (kind 8).
    c = runner.Step(kMain, 1300, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[1] == 8);
    f.m.Read(f.scratch + 8, name_buf, sizeof name_buf);
    CHECK(std::string(name_buf) == "Armor_Adult_Goron");
    f.SetLink(1, true, "Armor_Adult_Goron");
    runner.Step(kMain, 1300, seats, f.m.Reader(), f.m.Writer(), true, 0);

    // Step 3b: Switching back from Goron Tunic to Kokiri Tunic (Armor_Adult_Normal) replaces tunic live.
    seats[1].tunic = "Armor_Adult_Normal";
    c = runner.Step(kMain, 1450, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[1] == 8);
    f.m.Read(f.scratch + 8, name_buf, sizeof name_buf);
    CHECK(std::string(name_buf) == "Armor_Adult_Normal");
    f.SetLink(1, true, "Armor_Adult_Normal");
    runner.Step(kMain, 1450, seats, f.m.Reader(), f.m.Writer(), true, 0);

    // Step 3c: Lens of Truth (Armor_Adult_GlassTruth) on head link 0 is NEVER unequipped by adult mask-strip!
    f.SetLink(0, true, "Armor_Adult_GlassTruth");
    c = runner.Step(kMain, 1650, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    CHECK_FALSE(c);   // Lens stays untouched!
    f.SetLink(0, true, "");

    // Step 4: P2 takes off Hover Boots -> calls kUnequipArmor(eu, 2, 0).
    seats[1].boots.clear();
    c = runner.Step(kMain, 2100, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kUnequipArmor);
    CHECK(c->x[0] == f.eu);
    CHECK(c->x[1] == 2);
    f.SetLink(2, true, "");
    runner.Step(kMain, 2100, seats, f.m.Reader(), f.m.Writer(), true, 0);

    // Step 5: Child P2 wears Bunny Hood -> equips mask (kind 7); but NOT over active Child GlassTruth!
    seats[1].adult = false;
    seats[1].mask = "Armor_Child_Mask_Bunny";
    f.SetLink(0, true, "Armor_Child_GlassTruth");
    c = runner.Step(kMain, 2300, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    CHECK_FALSE(c);   // Active Lens of Truth is never overwritten by mask!
    f.SetLink(0, true, "");
    c = runner.Step(kMain, 2800, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[1] == 7);
    f.m.Read(f.scratch + 8, name_buf, sizeof name_buf);
    CHECK(std::string(name_buf) == "Armor_Child_Mask_Bunny");
    f.SetLink(0, true, "Armor_Child_Mask_Bunny");
    runner.Step(kMain, 2800, seats, f.m.Reader(), f.m.Writer(), true, 0);

    // Step 5b: Child P2 also equips Goron's Bracelet (kind 14, link 9) live.
    seats[1].has_bracelet = true;
    c = runner.Step(kMain, 3000, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[1] == 14);
    f.m.Read(f.scratch + 8, name_buf, sizeof name_buf);
    CHECK(std::string(name_buf) == "Armor_Child_Gauntlet_Goron");
    f.SetLink(9, true, "Armor_Child_Gauntlet_Goron");
    runner.Step(kMain, 3000, seats, f.m.Reader(), f.m.Writer(), true, 0);

    // Step 6: Adult Non-Saria Link P2 equips Silver Gauntlets (kind 10) and Master Sword (kind 0).
    seats[1].adult = true;
    seats[1].mask.clear();
    seats[1].hand = "Armor_Adult_Gauntlet_Silver";
    seats[1].is_saria = false;
    seats[1].sword = "Weapon_Sword_Master";
    // First strips child mask from link 0.
    c = runner.Step(kMain, 3200, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kUnequipArmor);
    CHECK(c->x[1] == 0);
    f.SetLink(0, true, "");
    runner.Step(kMain, 3200, seats, f.m.Reader(), f.m.Writer(), true, 0);
    // Next equips Silver Gauntlets (kind 10).
    c = runner.Step(kMain, 3400, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[1] == 10);
    f.m.Read(f.scratch + 8, name_buf, sizeof name_buf);
    CHECK(std::string(name_buf) == "Armor_Adult_Gauntlet_Silver");
    f.SetLink(3, true, "Armor_Adult_Gauntlet_Silver");
    runner.Step(kMain, 3400, seats, f.m.Reader(), f.m.Writer(), true, 0);
    // Next equips Master Sword (kind 0).
    c = runner.Step(kMain, 3600, seats, f.m.Reader(), f.m.Writer(), false, 0, &log);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[1] == 0);
    f.m.Read(f.scratch + 8, name_buf, sizeof name_buf);
    CHECK(std::string(name_buf) == "Weapon_Sword_Master");

    // Off-switch disables everything.
    CHECK(CoopLocalArmorSync::AllowedFrom(nullptr));
    CHECK_FALSE(CoopLocalArmorSync::AllowedFrom("0"));
}

}  // namespace

TEST_CASE("local armor sync: a shared purchase fills P1's empty shield slot once") {
    Fixture f;
    CoopLocalArmorSync::Board board;
    CoopLocalArmorSync::Want want;
    want.actor = f.actor;
    want.shield = "Weapon_Shield_Deku";
    board.Set(0, want);
    CoopLocalArmorSync::Runner runner(true);
    std::string note;
    const auto step = [&](int ms, bool after = false, std::uint64_t result = 0) {
        return runner.Step(kMain, ms, board.Snapshot(), f.m.Reader(), f.m.Writer(), after, result, &note);
    };
    auto c = step(1000);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kMalloc);
    step(1000, true, f.scratch);
    c = step(1010);
    REQUIRE(c);
    CHECK(c->function == kMain + CoopLocalArmorSync::addr::kEquip);
    CHECK(c->x[0] == f.eu);
    CHECK(c->x[1] == 6);
    CHECK(note.find("player 1 equip 'Weapon_Shield_Deku'") != std::string::npos);
    step(1010, true, 1);
    f.SetLink(4, false, want.shield);
    f.SetLink(0, true, "Armor_Child_Mask_Bunny");
    CHECK_FALSE(step(1500));  // no repeated equip or removal of P1's mask
    board.Clear(0);
    f.SetLink(4, false, "");
    CHECK_FALSE(step(2000));
}

TEST_CASE("one pouch unlock repairs a missing worn instance on either seat without spending stock") {
    using namespace CoopLocalArmorSync;
    struct Item { const char* name; unsigned kind, slot; bool adult; };
    const Item items[] = {
        {"Weapon_Shield_Deku", 6, 4, false}, {"Weapon_Shield_Hylian", 6, 4, false},
        {"Weapon_Shield_Mirror", 6, 4, true}, {"Weapon_Sword_Kokiri", 0, 0, false},
        {"Weapon_Sword_Master", 0, 0, true}, {"Weapon_Sword_Giant", 0, 0, true},
        {"Weapon_Sword_Biggoron", 0, 0, true}, {"Weapon_Sword_BrokenGiant", 0, 0, true},
        {"Armor_Child_Gauntlet_Goron", 14, 9, false},
        {"Armor_Adult_Gauntlet_Silver", 10, 3, true}, {"Armor_Adult_Gauntlet_Gold", 10, 3, true},
        {"Armor_Adult_Normal", 8, 1, true}, {"Armor_Adult_Goron", 8, 1, true}, {"Armor_Adult_Zora", 8, 1, true},
        {"Armor_Adult_HeavyBoot", 9, 2, true}, {"Armor_Adult_HoverBoot", 9, 2, true},
        {"Armor_Child_Mask_Bunny", 7, 0, false}, {"Armor_Child_Mask_Gerudo", 7, 0, false},
        {"Armor_Child_Mask_Goron", 7, 0, false}, {"Armor_Child_Mask_Keaton", 7, 0, false},
        {"Armor_Child_Mask_Skull", 7, 0, false}, {"Armor_Child_Mask_Spooky", 7, 0, false},
        {"Armor_Child_Mask_Truth", 7, 0, false}, {"Armor_Child_Mask_Zora", 7, 0, false},
    };
    for (const auto& item : items) for (int seat : {0, 1}) {
        CAPTURE(item.name);
        CAPTURE(seat);
        Fixture f;
        Board board;
        Want want;
        want.actor = f.actor;
        want.adult = item.adult;
        want.is_saria = seat == 1 && item.kind >= 7; // Saria's sword and shield use the separate gear runner.
        switch (item.kind) {
        case 0: want.sword = item.name; break;
        case 6: want.shield = item.name; break;
        case 7: want.mask = item.name; break;
        case 8: want.tunic = item.name; break;
        case 9: want.boots = item.name; break;
        case 10: want.hand = item.name; break;
        case 14: want.has_bracelet = true; break;
        }
        board.Set(seat, want);
        Runner runner(true);
        const auto write = [&](std::uint64_t at, const void* data, std::size_t n) {
            REQUIRE(at >= f.scratch);
            REQUIRE(at + n <= f.scratch + 128);
            return f.m.Write(at, data, n);
        };
        const auto step = [&](int time, bool after = false, std::uint64_t value = 0) {
            return runner.Step(kMain, time, board.Snapshot(), f.m.Reader(), write, after, value);
        };
        auto c = step(1000);
        REQUIRE(c);
        REQUIRE(c->function == kMain + addr::kMalloc);
        step(1000, true, f.scratch);
        c = step(1010);
        REQUIRE(c);
        CHECK(c->function == kMain + addr::kEquip);
        CHECK(c->x[0] == f.eu);
        CHECK(c->x[1] == item.kind);
        char buf[64]{};
        REQUIRE(f.m.Read(f.scratch + 8, buf, sizeof buf));
        CHECK(std::string(buf) == item.name);
        step(1010, true, 1);
        f.SetLink(item.slot, item.kind >= 7, item.name);
        CHECK_FALSE(step(1600));
        f.SetLink(item.slot, item.kind >= 7, "");
        board.Set(seat, Want{});  // discarded or lost, no selected item
        CHECK_FALSE(step(2200));
        board.Set(seat, want);    // acquired again
        REQUIRE(step(3200));
    }
}
