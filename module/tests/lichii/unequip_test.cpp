// SPDX-License-Identifier: GPL-3.0-or-later
// Local split's own sword and shield take-off (lichii/hook/coop_unequip.h): the switches, the press, the slots, the
// hide. No game code. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "coop_unequip.h"

namespace {

using namespace CoopUnequip;

// Guest memory as bytes by address; a read of a byte never written fails.
struct Mem {
    std::map<std::uint64_t, std::uint8_t> bytes;
    int writes = 0;
    template <typename T>
    void Put(std::uint64_t at, T v) {
        std::uint8_t raw[sizeof(T)];
        std::memcpy(raw, &v, sizeof(T));
        for (std::size_t i = 0; i < sizeof(T); ++i) bytes[at + i] = raw[i];
    }
    void Text(std::uint64_t at, const std::string& s) {
        for (std::size_t i = 0; i <= s.size(); ++i) bytes[at + i] = i < s.size() ? static_cast<std::uint8_t>(s[i]) : 0;
        for (std::size_t i = s.size() + 1; i < s.size() + 9; ++i) bytes.emplace(at + i, 0);   // (the 8-byte reads)
    }
    template <typename T>
    T Get(std::uint64_t at) const {
        std::uint8_t raw[sizeof(T)] = {};
        for (std::size_t i = 0; i < sizeof(T); ++i) raw[i] = bytes.at(at + i);
        T v;
        std::memcpy(&v, raw, sizeof(T));
        return v;
    }
    Read Reader() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            for (std::size_t i = 0; i < n; ++i) {
                const auto it = bytes.find(a + i);
                if (it == bytes.end()) return false;
                static_cast<std::uint8_t*>(out)[i] = it->second;
            }
            return true;
        };
    }
    Write Writer() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            ++writes;
            for (std::size_t i = 0; i < n; ++i) bytes[a + i] = static_cast<const std::uint8_t*>(in)[i];
            return true;
        };
    }
};

// A named actor at `actor`, present, with a model at actor + 0x8000 (mask 0, dirty 0).
void Actor(Mem& m, std::uint64_t actor, const std::string& name, std::uint32_t state = addr::kStatePresent) {
    m.Put<std::uint32_t>(actor + addr::kActorState, state);
    m.Put<std::uint64_t>(actor + addr::kActorName, actor + 0x4000);
    m.Text(actor + 0x4000, name);
    m.Put<std::uint8_t>(actor + 0x8000 + addr::kHideMask, 0);
    m.Put<std::uint32_t>(actor + 0x8000 + addr::kHideDirty, 0);
}
std::uint64_t Model(std::uint64_t actor) { return actor + 0x8000; }
// A body with an EquipmentUser whose 8 hand slots are empty.
void Wearer(Mem& m, std::uint64_t actor, const std::string& name) {
    Actor(m, actor, name);
    m.Put<std::uint64_t>(actor + addr::kActorParts, actor + 0x1000);
    m.Put<std::uint64_t>(actor + 0x1000 + addr::kPartsEquipmentUser, actor + 0x2000);
    for (std::uint64_t i = 0; i < 8; ++i) {
        const std::uint64_t link = actor + 0x2000 + addr::kEquipSlots + addr::kEquipSlotStride * i;
        m.Put<std::uint64_t>(link + addr::kEquipSlotHolder, 0);
        m.Put<std::uint32_t>(link + addr::kEquipSlotId, addr::kEmptyId);
    }
}
void Wear(Mem& m, std::uint64_t actor, std::uint32_t slot, std::uint64_t piece) {
    const std::uint64_t link = actor + 0x2000 + addr::kEquipSlots + addr::kEquipSlotStride * slot;
    const std::uint64_t holder = piece + 0x3000;
    m.Put<std::uint64_t>(link + addr::kEquipSlotHolder, holder);
    m.Put<std::uint32_t>(link + addr::kEquipSlotId, 7);
    m.Put<std::uint64_t>(holder + addr::kHolderActor, piece);
}
std::uint8_t Mask(const Mem& m, std::uint64_t actor) { return m.Get<std::uint8_t>(Model(actor) + addr::kHideMask); }
std::uint32_t Dirty(const Mem& m, std::uint64_t actor) { return m.Get<std::uint32_t>(Model(actor) + addr::kHideDirty); }

const std::uint64_t kP1 = 0x100000, kP2 = 0x200000, kSaria = 0x300000, kCloseLink = 0x400000, kCloseSaria = 0x500000;
const std::uint64_t kSword1 = 0x110000, kShield1 = 0x120000, kSword2 = 0x210000, kShield2 = 0x220000;
const std::uint64_t kSwordS = 0x310000, kShieldS = 0x320000, kSwordC = 0x410000, kShieldC = 0x420000;
const std::uint64_t kSwordCS = 0x510000;
const Worn kWorn{"Weapon_Sword_Kokiri", "Weapon_Shield_Deku"};

// Player 1, player 2 (a Link) and player 2's Saria puppet, each wearing the save's sword and shield.
Mem World() {
    Mem m;
    Wearer(m, kP1, "Player_Child");
    Wearer(m, kP2, "Player_Child");
    Wearer(m, kSaria, "CoopSaria_Child");
    const std::pair<std::uint64_t, std::pair<std::uint64_t, std::uint64_t>> worn[] = {
        {kP1, {kSword1, kShield1}}, {kP2, {kSword2, kShield2}}, {kSaria, {kSwordS, kShieldS}}};
    for (const auto& [actor, pieces] : worn) {
        Actor(m, pieces.first, kWorn.weapon);
        Actor(m, pieces.second, kWorn.shield);
        Wear(m, actor, addr::kSlotSword, pieces.first);
        Wear(m, actor, addr::kSlotShield, pieces.second);
    }
    return m;
}
ModelOf Models() {
    return [](std::uint64_t actor) { return Model(actor); };
}

}  // namespace

TEST_CASE("unequip switches: off unless asked, the hide and the bit have their own") {
    const Switches none = Switches::From(nullptr, nullptr, nullptr, nullptr);
    CHECK_FALSE(none.on);
    CHECK(none.hide);
    CHECK(none.bit == kDefaultBit);
    CHECK_FALSE(none.debug);
    CHECK_FALSE(Switches::From("0", nullptr, nullptr, nullptr).on);
    CHECK_FALSE(Switches::From("off", nullptr, nullptr, nullptr).on);
    CHECK_FALSE(Switches::From("yes", nullptr, nullptr, nullptr).on);   // (only 1 or on)
    CHECK(Switches::From("1", nullptr, nullptr, nullptr).on);
    CHECK(Switches::From("on", nullptr, nullptr, nullptr).on);
    CHECK_FALSE(Switches::From("1", "0", nullptr, nullptr).hide);
    CHECK_FALSE(Switches::From("1", "off", nullptr, nullptr).hide);
    CHECK(Switches::From("1", "1", nullptr, "1").debug);
}

TEST_CASE("unequip bit: one bit, never local split's Saria bit, never a bit the game's own setter writes") {
    CHECK(kDefaultBit == 0x20);
    CHECK(BitFrom(nullptr) == 0x20);
    CHECK(BitFrom("") == 0x20);
    CHECK(BitFrom("20") == 0x20);
    CHECK(BitFrom("0x10") == 0x10);
    CHECK(BitFrom("8") == 0x08);
    CHECK(BitFrom("80") == 0x20);    // hers
    CHECK(BitFrom("1") == 0x20);     // the game's own reasons (coop_local_saria.h: bits 0, 1, 2 and 6)
    CHECK(BitFrom("2") == 0x20);
    CHECK(BitFrom("4") == 0x20);
    CHECK(BitFrom("40") == 0x20);
    CHECK(BitFrom("0x40") == 0x20);
    CHECK(BitFrom("60") == 0x20);    // two bits
    CHECK(BitFrom("0") == 0x20);
    CHECK(BitFrom("100") == 0x20);
    CHECK(BitFrom("4z") == 0x20);
    CHECK(kDefaultBit != kSariaBit);
    CHECK((kDefaultBit & kGameBits) == 0);
    CHECK(kGameBits == 0x47);
    // Every value BitFrom can give is one bit outside the game's and hers.
    for (unsigned v = 0; v < 0x200; ++v) {
        char text[8];
        std::snprintf(text, sizeof text, "%x", v);
        const std::uint8_t bit = BitFrom(text);
        CHECK((bit == 0x08 || bit == 0x10 || bit == 0x20));
    }
}

TEST_CASE("unequip kinds: swords and shields by the game's own actor names") {
    CHECK(KindOf("Weapon_Sword_Kokiri") == Kind::sword);
    CHECK(KindOf("Weapon_Sword_Master") == Kind::sword);
    CHECK(KindOf("Weapon_Shield_Hylian") == Kind::shield);
    CHECK_FALSE(KindOf("Armor_Adult_Goron"));
    CHECK_FALSE(KindOf("Armor_Child_Mask_Bunny"));
    CHECK_FALSE(KindOf("Weapon_Sword_"));
    CHECK_FALSE(KindOf(""));
}

TEST_CASE("unequip press: not active, nothing ever changes (single player, normal co-op)") {
    Book b;
    CHECK_FALSE(b.Active());
    CHECK(b.Press(0, addr::kPauseReturn, "Weapon_Sword_Kokiri", 1000) == Verdict{});
    b.Set(false, kWorn);
    CHECK(b.Press(0, addr::kPauseReturn, "Weapon_Sword_Kokiri", 2000) == Verdict{});
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Shield_Deku", 3000) == Verdict{});
    CHECK(b.Now() == Seats{});
    CHECK(b.Presses() == 0);
}

TEST_CASE("unequip press: only the pause page's call, only with an owner, only a sword or a shield") {
    Book b;
    b.Set(true, kWorn);
    CHECK(b.Press(1, addr::kPauseReturn + 0x10, "Weapon_Sword_Kokiri", 1000).act == Act::pass);   // the other site
    CHECK(b.Press(1, 0x1234, "Weapon_Sword_Kokiri", 2000).act == Act::pass);
    CHECK(b.Presses() == 0);
    CHECK(b.Press(-1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 3000).act == Act::pass);   // no owner
    CHECK(b.Press(kSeats, addr::kPauseReturn, "Weapon_Sword_Kokiri", 4000).act == Act::pass);
    CHECK(b.Press(1, addr::kPauseReturn, "", 5000).act == Act::pass);
    CHECK(b.Press(1, addr::kPauseReturn, "Armor_Adult_Goron", 6000).act == Act::pass);
    CHECK(b.Press(1, addr::kPauseReturn, "Armor_Child_Mask_Bunny", 7000).act == Act::pass);
    CHECK(b.Presses() == 5);
    CHECK(b.Now() == Seats{});
}

TEST_CASE("unequip press: A on the worn sword takes it off for the owner only, A again puts it back") {
    Book b;
    b.Set(true, kWorn);
    const Verdict off = b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 1000);
    CHECK(off == Verdict{Act::take_off, Kind::sword, 1});
    CHECK(b.Now()[1].sword_off);
    CHECK_FALSE(b.Now()[1].shield_off);
    CHECK(b.Now()[0] == SeatState{});   // player 1 as before
    CHECK(b.Now()[2] == SeatState{});
    CHECK(Text(off, "Weapon_Sword_Kokiri") == "player 2 took off the sword (Weapon_Sword_Kokiri)");
    const Verdict on = b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 2000);
    CHECK(on == Verdict{Act::put_on, Kind::sword, 1});
    CHECK(b.Now() == Seats{});
    CHECK(Text(on, "Weapon_Sword_Kokiri") == "player 2 put the sword back on (Weapon_Sword_Kokiri)");
    CHECK(Text(Verdict{}, "x").empty());
}

TEST_CASE("unequip press: sword and shield are separate, and each player has their own") {
    Book b;
    b.Set(true, kWorn);
    CHECK(b.Press(0, addr::kPauseReturn, "Weapon_Shield_Deku", 1000) == Verdict{Act::take_off, Kind::shield, 0});
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 2000) == Verdict{Act::take_off, Kind::sword, 1});
    const Seats s = b.Now();
    CHECK(s[0] == SeatState{false, true});
    CHECK(s[1] == SeatState{true, false});
    CHECK(b.Press(0, addr::kPauseReturn, "Weapon_Sword_Kokiri", 3000) == Verdict{Act::take_off, Kind::sword, 0});
    CHECK(b.Now()[0] == SeatState{true, true});
    CHECK(b.Now()[1] == SeatState{true, false});   // player 1's presses never touch player 2's
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 4000) == Verdict{Act::put_on, Kind::sword, 1});
    CHECK(b.Now()[0] == SeatState{true, true});    // and the other way round
}

TEST_CASE("unequip press: another sword is the game's own shared equip, the owner then wears that kind") {
    Book b;
    b.Set(true, kWorn);
    // Worn by the owner: the game's equip as today, nothing of ours changes.
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Sword_Master", 1000).act == Act::pass);
    CHECK(b.Now() == Seats{});
    // Both players have the sword off, then player 2 equips another one.
    b.Press(0, addr::kPauseReturn, "Weapon_Sword_Kokiri", 2000);
    b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 3000);
    const Verdict v = b.Press(1, addr::kPauseReturn, "Weapon_Sword_Master", 4000);
    CHECK(v == Verdict{Act::equip, Kind::sword, 1});
    CHECK_FALSE(b.Now()[1].sword_off);
    CHECK(b.Now()[0].sword_off);   // player 1 keeps their own choice
    CHECK(Text(v, "Weapon_Sword_Master") == "player 2 equipped another sword (Weapon_Sword_Master): worn again");
    // The flag follows on the next frame; the new sword is then the worn one.
    b.Set(true, Worn{"Weapon_Sword_Master", kWorn.shield});
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Sword_Master", 5000) == Verdict{Act::take_off, Kind::sword, 1});
}

TEST_CASE("unequip press: the same call again at once is one press, a later one is the next") {
    Book b;
    b.Set(true, kWorn);
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 1000).act == Act::take_off);
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 1000 + kRepeatMs - 1).act == Act::pass);
    CHECK(b.Now()[1].sword_off);
    CHECK(b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 1000 + 3 * kRepeatMs).act == Act::put_on);
    // Another owner or another piece at once is its own press.
    CHECK(b.Press(0, addr::kPauseReturn, "Weapon_Sword_Kokiri", 1000 + 3 * kRepeatMs + 1).act == Act::take_off);
    CHECK(b.Press(0, addr::kPauseReturn, "Weapon_Shield_Deku", 1000 + 3 * kRepeatMs + 2).act == Act::take_off);
}

TEST_CASE("unequip state: a seat that leaves, and the end of local co-op, wear everything again") {
    Book b;
    b.Set(true, kWorn);
    b.Press(0, addr::kPauseReturn, "Weapon_Sword_Kokiri", 1000);
    b.Press(1, addr::kPauseReturn, "Weapon_Sword_Kokiri", 2000);
    b.Press(2, addr::kPauseReturn, "Weapon_Shield_Deku", 3000);
    b.Leave(2);
    CHECK(b.Now()[2] == SeatState{});
    CHECK(b.Now()[1].sword_off);
    b.Leave(0);   // (player 1 never leaves: not a seat to clear)
    CHECK(b.Now()[0].sword_off);
    b.Set(false, kWorn);   // player 2 left: single player again
    CHECK(b.Now() == Seats{});
    b.Set(true, kWorn);
    CHECK(b.Now() == Seats{});
    CHECK(b.WornNow() == kWorn);
}

TEST_CASE("unequip slots: the piece in a slot, by the game's own links") {
    Mem m = World();
    const Read read = m.Reader();
    CHECK(PieceIn(read, kP1, addr::kSlotSword) == kSword1);
    CHECK(PieceIn(read, kP1, addr::kSlotShield) == kShield1);
    CHECK(PieceIn(read, kP1, 3) == 0);    // an empty slot
    CHECK(PieceIn(read, kP1, 8) == 0);    // no such slot
    CHECK(PieceIn(read, 0, 0) == 0);
    CHECK(PieceIn(read, 0x900000, 0) == 0);   // unreadable
    CHECK(PieceName(read, kSword1) == "Weapon_Sword_Kokiri");
    CHECK(PieceName(read, 0x900000).empty());
    m.Put<std::uint32_t>(kSword1 + addr::kActorState, 6);   // asleep: a piece only for a close-up figure
    CHECK(PieceIn(read, kP1, addr::kSlotSword) == 0);
    CHECK(PieceIn(read, kP1, addr::kSlotSword, true) == kSword1);
    m.Put<std::uint32_t>(kSword1 + addr::kActorState, 7);   // being deleted: never
    CHECK(PieceIn(read, kP1, addr::kSlotSword) == 0);
    CHECK(PieceIn(read, kP1, addr::kSlotSword, true) == 0);
    CHECK(TextAt(read, 0).empty());
}

TEST_CASE("unequip plan: only the bodies of a seat with the piece off, only the piece the save names") {
    Mem m = World();
    const Read read = m.Reader();
    const std::vector<Body> bodies{{0, kP1}, {1, kP2}, {1, kSaria}};
    Seats seats{};
    Pieces p = Plan(read, bodies, seats, kWorn);
    CHECK(p.live.size() == 6);
    CHECK(p.hidden.empty());
    seats[1].sword_off = true;
    p = Plan(read, bodies, seats, kWorn);
    CHECK(p.hidden == std::set<std::uint64_t>{kSword2, kSwordS});   // her Player's and her puppet's, not player 1's
    seats[0].shield_off = true;
    p = Plan(read, bodies, seats, kWorn);
    CHECK(p.hidden == std::set<std::uint64_t>{kSword2, kSwordS, kShield1});
    // A Deku stick in the sword slot is not the sword: left drawn.
    m.Text(kSword2 + 0x4000, "Weapon_Sword_DekuStick");
    p = Plan(read, bodies, seats, kWorn);
    CHECK(p.hidden == std::set<std::uint64_t>{kSwordS, kShield1});
    CHECK(p.live.count(kSword2) == 1);
    // The save wears no sword: nothing of that kind to hide.
    p = Plan(read, bodies, seats, Worn{"", kWorn.shield});
    CHECK(p.hidden == std::set<std::uint64_t>{kShield1});
    // A body that is nobody's (seat -1) is known and never hidden.
    seats[1].shield_off = true;
    p = Plan(read, {{-1, kP2}}, seats, kWorn);
    CHECK(p.hidden.empty());
    CHECK(p.live.count(kShield2) == 1);
}

TEST_CASE("unequip hide: our bit on, the dirty bit when drawn changes, off again, Saria's bit never touched") {
    Mem m = World();
    const Read read = m.Reader();
    const Write write = m.Writer();
    Hider h;
    Seats seats{};
    seats[1].sword_off = true;
    const std::vector<Body> bodies{{0, kP1}, {1, kP2}, {1, kSaria}};
    m.Put<std::uint8_t>(Model(kSword2) + addr::kHideMask, kSariaBit);   // her Player's pieces are hidden by local split
    Hider::Result r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(r.set == 2);
    CHECK(r.cleared == 0);
    CHECK(Mask(m, kSwordS) == kDefaultBit);
    CHECK(Dirty(m, kSwordS) == addr::kHideDirtyDrawn);          // drawn -> hidden: the game redraws
    CHECK(Mask(m, kSword2) == (kSariaBit | kDefaultBit));
    CHECK(Dirty(m, kSword2) == 0);                              // was hidden already: no change of "drawn"
    CHECK(Mask(m, kSword1) == 0);                               // player 1's sword
    CHECK(Mask(m, kShieldS) == 0);
    CHECK(h.Size() == 2);
    // The next frames: nothing more is written.
    const int writes = m.writes;
    r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK_FALSE(r.Changed());
    CHECK(m.writes == writes);
    // Put back.
    m.Put<std::uint32_t>(Model(kSwordS) + addr::kHideDirty, 0);
    seats[1].sword_off = false;
    r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(r.cleared == 2);
    CHECK(Mask(m, kSwordS) == 0);
    CHECK(Dirty(m, kSwordS) == addr::kHideDirtyDrawn);
    CHECK(Mask(m, kSword2) == kSariaBit);                       // local split's own hide stays
    CHECK(h.Size() == 0);
}

TEST_CASE("unequip hide: a piece the game deleted is never written, a new piece is hidden again") {
    Mem m = World();
    const Read read = m.Reader();
    const Write write = m.Writer();
    Hider h;
    Seats seats{};
    seats[0].sword_off = true;
    const std::vector<Body> bodies{{0, kP1}};
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, kSword1) == kDefaultBit);
    // A zone change: the old piece is gone (deleted), the Player wears a new one.
    m.Put<std::uint32_t>(kSword1 + addr::kActorState, 8);
    const std::uint64_t fresh = 0x130000;
    Actor(m, fresh, kWorn.weapon);
    Wear(m, kP1, addr::kSlotSword, fresh);
    const int writes = m.writes;
    Hider::Result r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(r.forgotten == 1);
    CHECK(r.set == 1);
    CHECK(Mask(m, kSword1) == kDefaultBit);   // the old one's memory: not written
    CHECK(Mask(m, fresh) == kDefaultBit);
    CHECK(m.writes == writes + 2);            // the new mask and its dirty word only
    // Something cleared the mask (the game made the model anew): set again.
    m.Put<std::uint8_t>(Model(fresh) + addr::kHideMask, 0);
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, fresh) == kDefaultBit);
    // No model yet: waits, nothing written.
    Hider h2;
    const int before = m.writes;
    r = h2.Apply(read, write, [](std::uint64_t) { return std::uint64_t{0}; }, Plan(read, bodies, seats, kWorn), 0x20);
    CHECK(r.set == 0);
    CHECK(m.writes == before);
}

TEST_CASE("unequip hide: a bit the game already uses on a piece is left alone, said once") {
    Mem m = World();
    const Read read = m.Reader();
    const Write write = m.Writer();
    Hider h;
    Seats seats{};
    seats[0].sword_off = seats[0].shield_off = true;
    const std::vector<Body> bodies{{0, kP1}};
    m.Put<std::uint8_t>(Model(kSword1) + addr::kHideMask, kDefaultBit);   // not ours
    Hider::Result r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(r.foreign == std::vector<std::uint64_t>{kSword1});
    CHECK(r.set == 1);   // the shield
    CHECK_FALSE(h.Holds(kSword1));
    r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(r.foreign.empty());   // once
    seats[0] = {};
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, kSword1) == kDefaultBit);   // never cleared by us
    CHECK(Mask(m, kShield1) == 0);
}

TEST_CASE("unequip close-up: the owner's figure loses the piece, the next owner's has it back") {
    Mem m = World();
    Wearer(m, kCloseLink, "PouchPlayer_Child");
    Wearer(m, kCloseSaria, "CoopPouchSaria_Child");
    Actor(m, kSwordC, kWorn.weapon);
    Actor(m, kShieldC, kWorn.shield);
    Actor(m, kSwordCS, kWorn.weapon);
    Wear(m, kCloseLink, addr::kSlotSword, kSwordC);
    Wear(m, kCloseLink, addr::kSlotShield, kShieldC);
    Wear(m, kCloseSaria, addr::kSlotSword, kSwordCS);
    const Read read = m.Reader();
    const Write write = m.Writer();
    CHECK(IsCloseUpName("PouchPlayer_Adult"));
    CHECK(IsCloseUpName("CoopPouchSaria_Adult_Goron"));
    CHECK_FALSE(IsCloseUpName("Player_Adult"));
    CloseUps ups;
    Hider h;
    Seats seats{};
    seats[1].sword_off = true;   // player 2 (Saria) has the sword off
    // Player 2's pause: her close-up shows.
    std::vector<Body> bodies = ups.Step(read, kCloseSaria, 1);
    CHECK(bodies == std::vector<Body>{{1, kCloseSaria, true}});
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, kSwordCS) == kDefaultBit);
    // Closed (no figure, no owner): she is still known, nobody's, and her sword is shown again.
    bodies = ups.Step(read, 0, -1);
    CHECK(bodies == std::vector<Body>{{-1, kCloseSaria, true}});
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, kSwordCS) == 0);
    // Player 1's pause: Link's close-up with its sword (player 1 wears theirs), hers asleep and untouched.
    bodies = ups.Step(read, kCloseLink, 0);
    CHECK(bodies.size() == 2);
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, kSwordC) == 0);
    CHECK(Mask(m, kShieldC) == 0);
    // Player 2's pause again while the manager still shows Link's figure for a frame, then hers.
    bodies = ups.Step(read, kCloseLink, 1);
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, kSwordC) == kDefaultBit);
    bodies = ups.Step(read, kCloseSaria, 1);
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(Mask(m, kSwordC) == 0);             // Link's figure, asleep now: shown again for the next owner
    CHECK(Mask(m, kSwordCS) == kDefaultBit);
    // A figure the game deleted is dropped and never written; an actor that is no close-up is never taken.
    m.Put<std::uint32_t>(kCloseSaria + addr::kActorState, 7);
    m.Put<std::uint32_t>(kSwordCS + addr::kActorState, 7);
    const int writes = m.writes;
    bodies = ups.Step(read, 0, -1);
    CHECK(bodies == std::vector<Body>{{-1, kCloseLink, true}});
    const Hider::Result r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), kDefaultBit);
    CHECK(r.forgotten == 1);
    CHECK(m.writes == writes);
    CHECK(ups.Step(read, kP1, 0) == std::vector<Body>{{-1, kCloseLink, true}});
    CHECK(ups.Size() == 1);
}

// --- Review B1 / B2 (2026-11-20) ------------------------------------------------------------------------------------

TEST_CASE("unequip hide: the game's own reason on bit 6 is never ours to clear (review B1)") {
    Mem m = World();
    const Read read = m.Reader();
    const Write write = m.Writer();
    Hider h;
    Seats seats{};
    seats[0].sword_off = true;
    const std::vector<Body> bodies{{0, kP1}};
    const std::uint8_t bit = BitFrom(nullptr);
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), bit);
    CHECK(Mask(m, kSword1) == 0x20);
    // The game puts its own reason on bit 6 while ours is on; the player puts the sword back.
    m.Put<std::uint8_t>(Model(kSword1) + addr::kHideMask, 0x20 | 0x40);
    seats[0] = {};
    Hider::Result r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), bit);
    CHECK(r.cleared == 1);
    CHECK(Mask(m, kSword1) == 0x40);   // the game still hides it: its reason is untouched
    // The other way round: the game clears its bit while ours is on: ours stays.
    seats[0].sword_off = true;
    h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), bit);
    CHECK(Mask(m, kSword1) == 0x60);
    m.Put<std::uint8_t>(Model(kSword1) + addr::kHideMask, 0x20);
    r = h.Apply(read, write, Models(), Plan(read, bodies, seats, kWorn), bit);
    CHECK_FALSE(r.Changed());
    CHECK(Mask(m, kSword1) == 0x20);
    // A switch value that names a game bit cannot bring 0x40 back.
    CHECK(Switches::From("1", nullptr, "40", nullptr).bit == 0x20);
}

TEST_CASE("unequip hide: a body missing for one frame, then the sword put back: shown again (review B2)") {
    Mem m = World();
    const Read read = m.Reader();
    const Write write = m.Writer();
    Hider h;
    Seats seats{};
    seats[1].sword_off = true;
    const std::vector<Body> with{{0, kP1}, {1, kP2}, {1, kSaria}};
    const std::vector<Body> without{{0, kP1}, {1, kP2}};   // her puppet not live for a frame
    Hider::Result r = h.Apply(read, write, Models(), Plan(read, with, seats, kWorn), kDefaultBit);
    CHECK(r.set == 2);
    int writes = m.writes;
    r = h.Apply(read, write, Models(), Plan(read, without, seats, kWorn), kDefaultBit);
    CHECK(r.lost == 1);
    CHECK(r.forgotten == 0);
    CHECK(r.cleared == 0);
    CHECK(m.writes == writes);            // out of sight: never written
    CHECK(h.Holds(kSwordS));
    CHECK(h.Lost(kSwordS));
    CHECK(Mask(m, kSwordS) == kDefaultBit);
    // Back, still wanted: adopted, not "someone else's", nothing written, no line.
    r = h.Apply(read, write, Models(), Plan(read, with, seats, kWorn), kDefaultBit);
    CHECK(r.foreign.empty());
    CHECK_FALSE(r.Changed());
    CHECK(m.writes == writes);
    CHECK_FALSE(h.Lost(kSwordS));
    // Missing again, the player puts the sword back while it is out of sight, then it returns: shown.
    h.Apply(read, write, Models(), Plan(read, without, seats, kWorn), kDefaultBit);
    seats[1] = {};
    r = h.Apply(read, write, Models(), Plan(read, without, seats, kWorn), kDefaultBit);
    CHECK(r.cleared == 1);                // her Player's sword
    CHECK(Mask(m, kSword2) == 0);
    CHECK(Mask(m, kSwordS) == kDefaultBit);   // still out of sight, still in the books
    CHECK(h.Size() == 1);
    r = h.Apply(read, write, Models(), Plan(read, with, seats, kWorn), kDefaultBit);
    CHECK(r.cleared == 1);
    CHECK(r.foreign.empty());
    CHECK(Mask(m, kSwordS) == 0);         // (the review's proof run ended with 0x40 here)
    CHECK(Dirty(m, kSwordS) == addr::kHideDirtyDrawn);
    CHECK(h.Size() == 0);
}

TEST_CASE("unequip hide: a lost piece is dropped only when its actor is gone, and never written then") {
    Mem m = World();
    const Read read = m.Reader();
    const Write write = m.Writer();
    Seats seats{};
    seats[1].sword_off = true;
    const std::vector<Body> with{{1, kSaria}};
    const std::vector<Body> none;
    const auto lose = [&](Hider& h) {
        m.Put<std::uint8_t>(Model(kSwordS) + addr::kHideMask, 0);
        m.Put<std::uint32_t>(kSwordS + addr::kActorState, addr::kStatePresent);
        m.Text(kSwordS + 0x4000, kWorn.weapon);
        h.Apply(read, write, Models(), Plan(read, with, seats, kWorn), kDefaultBit);
        CHECK(Mask(m, kSwordS) == kDefaultBit);
        CHECK(h.Apply(read, write, Models(), Plan(read, none, seats, kWorn), kDefaultBit).lost == 1);
    };
    {   // deleted (state 7 to 11)
        Hider h;
        lose(h);
        const int writes = m.writes;
        m.Put<std::uint32_t>(kSwordS + addr::kActorState, 9);
        CHECK(h.Apply(read, write, Models(), Plan(read, none, seats, kWorn), kDefaultBit).forgotten == 1);
        CHECK(h.Size() == 0);
        CHECK(m.writes == writes);
    }
    {   // another actor at that address now
        Hider h;
        lose(h);
        const int writes = m.writes;
        m.Text(kSwordS + 0x4000, "Weapon_Shield_Deku");
        CHECK(h.Apply(read, write, Models(), Plan(read, none, seats, kWorn), kDefaultBit).forgotten == 1);
        CHECK(m.writes == writes);
    }
    {   // unreadable
        Hider h;
        lose(h);
        const int writes = m.writes;
        const Read blind = [&](std::uint64_t a, void* out, std::size_t n) {
            return (a < kSwordS || a >= kSwordS + 0x10000) && read(a, out, n);
        };
        CHECK(h.Apply(blind, write, Models(), Plan(blind, none, seats, kWorn), kDefaultBit).forgotten == 1);
        CHECK(m.writes == writes);
    }
    {   // alive and out of sight: kept for `patience` frames, never written; then shown and let go
        Hider h;
        lose(h);
        const int writes = m.writes;
        for (int i = 0; i < 4; ++i) {
            const Hider::Result r = h.Apply(read, write, Models(), Plan(read, none, seats, kWorn), kDefaultBit, 5);
            CHECK_FALSE(r.Changed());
        }
        CHECK(m.writes == writes);
        CHECK(h.Size() == 1);
        const Hider::Result r = h.Apply(read, write, Models(), Plan(read, none, seats, kWorn), kDefaultBit, 5);
        CHECK(r.cleared == 1);
        CHECK(Mask(m, kSwordS) == 0);
        CHECK(h.Size() == 0);
        // Seen again and still wanted: hidden anew, as ours.
        const Hider::Result again = h.Apply(read, write, Models(), Plan(read, with, seats, kWorn), kDefaultBit, 5);
        CHECK(again.set == 1);
        CHECK(again.foreign.empty());
    }
    {   // alive, out of sight, but its model is another one now: the old model is never written, however long
        Hider h;
        lose(h);
        const int writes = m.writes;
        const ModelOf moved = [](std::uint64_t actor) { return actor + 0x9000; };
        for (int i = 0; i < 20; ++i) h.Apply(read, write, moved, Plan(read, none, seats, kWorn), kDefaultBit, 5);
        CHECK(m.writes == writes);
        CHECK(h.Size() == 1);
        // Seen again, not wanted, on the new model: let go without a write.
        seats[1] = {};
        m.Put<std::uint8_t>(kSwordS + 0x9000 + addr::kHideMask, 0);
        CHECK(h.Apply(read, write, moved, Plan(read, with, seats, kWorn), kDefaultBit, 5).cleared == 1);
        CHECK(m.writes == writes);
        CHECK(h.Size() == 0);
        seats[1].sword_off = true;
    }
}

TEST_CASE("unequip close-up: the figure sleeps in state 6 between menus and wakes at the same address (review B2)") {
    Mem m = World();
    Wearer(m, kCloseSaria, "CoopPouchSaria_Child");
    Actor(m, kSwordCS, kWorn.weapon);
    Wear(m, kCloseSaria, addr::kSlotSword, kSwordCS);
    const Read read = m.Reader();
    const Write write = m.Writer();
    const auto sleep = [&](std::uint64_t figure, std::uint64_t piece, bool asleep) {
        m.Put<std::uint32_t>(figure + addr::kActorState, asleep ? addr::kStateAsleep : addr::kStatePresent);
        m.Put<std::uint32_t>(piece + addr::kActorState, asleep ? addr::kStateAsleep : addr::kStatePresent);
    };
    CloseUps ups;
    Hider h;
    Seats seats{};
    seats[1].sword_off = true;
    const auto frame = [&](std::uint64_t shown, int owner) {
        return h.Apply(read, write, Models(), Plan(read, ups.Step(read, shown, owner), seats, kWorn), kDefaultBit);
    };
    // Player 2's pause: hidden on her close-up.
    CHECK(frame(kCloseSaria, 1).set == 1);
    CHECK(Mask(m, kSwordCS) == kDefaultBit);
    // The pause closes: the figure and its piece go to sleep. Still a body (nobody's): the piece is shown again.
    sleep(kCloseSaria, kSwordCS, true);
    CHECK(ups.Step(read, 0, -1) == std::vector<Body>{{-1, kCloseSaria, true}});
    CHECK(frame(0, -1).cleared == 1);
    CHECK(Mask(m, kSwordCS) == 0);
    CHECK(h.Size() == 0);
    // She opens it again (woken at the same address): hidden again, as ours.
    sleep(kCloseSaria, kSwordCS, false);
    Hider::Result r = frame(kCloseSaria, 1);
    CHECK(r.set == 1);
    CHECK(r.foreign.empty());
    // She puts the sword back, closes, opens again: shown each time.
    seats[1] = {};
    CHECK(frame(kCloseSaria, 1).cleared == 1);
    CHECK(Mask(m, kSwordCS) == 0);
    sleep(kCloseSaria, kSwordCS, true);
    frame(0, -1);
    sleep(kCloseSaria, kSwordCS, false);
    r = frame(kCloseSaria, 1);
    CHECK_FALSE(r.Changed());
    CHECK(Mask(m, kSwordCS) == 0);
    // The worst order: hidden, and the figure drops out of the list for frames (asleep and the link empty before the
    // module saw it, or only the figure asleep and its piece in another state), then wakes after the put-back.
    seats[1].sword_off = true;
    frame(kCloseSaria, 1);
    CHECK(Mask(m, kSwordCS) == kDefaultBit);
    m.Put<std::uint32_t>(kSwordCS + addr::kActorState, 5);   // a state that is no piece for any body, not deleted
    r = frame(0, -1);
    CHECK(r.lost == 1);
    CHECK(Mask(m, kSwordCS) == kDefaultBit);
    seats[1] = {};                                           // put back while it is out of sight
    frame(0, -1);
    CHECK(h.Holds(kSwordCS));
    m.Put<std::uint32_t>(kSwordCS + addr::kActorState, addr::kStatePresent);
    r = frame(kCloseSaria, 1);
    CHECK(r.cleared == 1);
    CHECK(r.foreign.empty());
    CHECK(Mask(m, kSwordCS) == 0);
    // A figure in a deleted state is no body, asleep_ok or not.
    m.Put<std::uint32_t>(kCloseSaria + addr::kActorState, 7);
    CHECK(ups.Step(read, kCloseSaria, 1).empty());
    CHECK(ups.Size() == 0);
}

TEST_CASE("unequip close-up: two Link players share one figure, one's take-off never shows in the other's (review B2)") {
    Mem m = World();
    Wearer(m, kCloseLink, "PouchPlayer_Child");
    Actor(m, kSwordC, kWorn.weapon);
    Actor(m, kShieldC, kWorn.shield);
    Wear(m, kCloseLink, addr::kSlotSword, kSwordC);
    Wear(m, kCloseLink, addr::kSlotShield, kShieldC);
    const Read read = m.Reader();
    const Write write = m.Writer();
    const auto sleep = [&](bool asleep) {
        for (const std::uint64_t a : {kCloseLink, kSwordC, kShieldC})
            m.Put<std::uint32_t>(a + addr::kActorState, asleep ? addr::kStateAsleep : addr::kStatePresent);
    };
    CloseUps ups;
    Hider h;
    Seats seats{};
    seats[1].sword_off = true;    // player 2 (a Link): no sword
    seats[0].shield_off = true;   // player 1: no shield
    const auto frame = [&](std::uint64_t shown, int owner) {
        return h.Apply(read, write, Models(), Plan(read, ups.Step(read, shown, owner), seats, kWorn), kDefaultBit);
    };
    for (int round = 0; round < 3; ++round) {
        // Player 2's pause: no sword, the shield there.
        sleep(false);
        frame(kCloseLink, 1);
        CHECK(Mask(m, kSwordC) == kDefaultBit);
        CHECK(Mask(m, kShieldC) == 0);
        // Closed: asleep, everything shown.
        sleep(true);
        frame(0, -1);
        CHECK(Mask(m, kSwordC) == 0);
        CHECK(Mask(m, kShieldC) == 0);
        CHECK(h.Size() == 0);
        // Player 1's pause, the same figure woken: the sword there, no shield.
        sleep(false);
        frame(kCloseLink, 0);
        CHECK(Mask(m, kSwordC) == 0);
        CHECK(Mask(m, kShieldC) == kDefaultBit);
        sleep(true);
        frame(0, -1);
        CHECK(Mask(m, kShieldC) == 0);
    }
    // No frame between the two menus, and the figure not listed while asleep (the link empty, CloseUps made anew):
    // player 2's hidden sword is still in the books, and player 1's open shows it at once.
    sleep(false);
    frame(kCloseLink, 1);
    CHECK(Mask(m, kSwordC) == kDefaultBit);
    ups = CloseUps{};
    Hider::Result r = h.Apply(read, write, Models(), Plan(read, {}, seats, kWorn), kDefaultBit);
    CHECK(r.lost == 1);
    CHECK(Mask(m, kSwordC) == kDefaultBit);
    r = frame(kCloseLink, 0);
    CHECK(r.foreign.empty());
    CHECK(Mask(m, kSwordC) == 0);               // player 1's close-up has its sword
    CHECK(Mask(m, kShieldC) == kDefaultBit);    // and player 1's own choice
    // Player 2 puts the sword back in their own pause; then both close-ups, twice over: sword there for both.
    seats[1] = {};
    for (int round = 0; round < 2; ++round) {
        for (const int owner : {1, 0}) {
            sleep(false);
            frame(kCloseLink, owner);
            CHECK(Mask(m, kSwordC) == 0);
            CHECK(Mask(m, kShieldC) == (owner == 0 ? kDefaultBit : 0));
            sleep(true);
            frame(0, -1);
        }
    }
    CHECK(h.Size() == 0);
}
