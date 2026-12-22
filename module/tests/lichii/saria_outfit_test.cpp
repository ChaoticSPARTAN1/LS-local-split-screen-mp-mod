// SPDX-License-Identifier: GPL-3.0-or-later
// The row "Saria outfit" and Link's gear on Saria (lichii/hook/coop_saria_outfit.h, coop_character.h's Outfit): the
// words, the one helper the figure in play and the pause close-up share, the switches, the seat's saved outfit, and
// what the puppets' planner, local co-op's Saria and the close-up make of them. Credit: ChaoticSPARTAN1.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "coop_character.h"
#include "coop_local_pause_saria.h"
#include "coop_local_saria.h"
#include "coop_pause_tunic.h"
#include "coop_puppet.h"
#include "coop_saria_outfit.h"

namespace {

namespace C = CoopCharacter;
namespace O = CoopSariaOutfit;
namespace T = CoopPauseTunic;
using C::Outfit;

// The seats' state is one for the whole test program: each case that touches it starts and ends clean.
struct CleanSeats {
    CleanSeats() { C::ResetForTests(); }
    ~CleanSeats() { C::ResetForTests(); }
};

CoopPuppet::Planner Dresser(bool outfits = true, bool adult = true) {
    CoopPuppet::PlannerSettings ps;
    ps.saria_outfits = outfits;
    ps.saria_adult = adult;
    return CoopPuppet::Planner(ps);
}

CoopPuppet::Target Her(bool child, const char* tunic) {
    CoopPuppet::Target t;
    t.number = 20;
    t.actor = "CoopSaria_Child";
    t.child = child;
    if (tunic != nullptr) t.gear[3] = std::string(tunic);
    return t;
}

constexpr std::size_t kHead = 2, kArmor = 3, kBoots = 4;

}  // namespace

TEST_CASE("saria outfit: the words, and the old words still read") {
    CHECK(C::OutfitWord(Outfit::match) == "auto");
    CHECK(C::OutfitWord(Outfit::green) == "green");
    CHECK(C::OutfitWord(Outfit::goron) == "goron");
    CHECK(C::OutfitWord(Outfit::zora) == "zora");
    for (const Outfit o : C::kOutfits) CHECK(C::OutfitFrom(C::OutfitWord(o)) == o);
    CHECK(C::OutfitFrom("AUTO") == Outfit::match);
    CHECK(C::OutfitFrom("match") == Outfit::match);
    CHECK(C::OutfitFrom("Kokiri") == Outfit::green);
    CHECK(C::OutfitFrom("red") == Outfit::goron);
    CHECK(C::OutfitFrom("Blue") == Outfit::zora);
    CHECK_FALSE(C::OutfitFrom("").has_value());
    CHECK_FALSE(C::OutfitFrom("gerudo").has_value());   // (only our own three outfits exist)
    CHECK_FALSE(C::OutfitFrom("impa").has_value());
    CHECK(C::kOutfits.size() == 4);
}

TEST_CASE("saria outfit: a pick's text keeps the plain word for match, and reads both forms") {
    C::Pick p{C::Character::saria, "green"};
    CHECK(C::Text(p) == "saria");                        // (the round guard's "chosen: P2 saria", older saves)
    p.outfit = Outfit::goron;
    CHECK(C::Text(p) == "saria goron");
    CHECK(C::Parse("saria")->outfit == Outfit::match);
    CHECK(C::Parse("Saria")->character == C::Character::saria);
    CHECK(C::Parse("saria goron")->outfit == Outfit::goron);
    CHECK(C::Parse("saria: ZORA")->outfit == Outfit::zora);
    CHECK(C::Parse("saria auto")->outfit == Outfit::match);
    CHECK(C::Parse("saria nonsense")->outfit == Outfit::match);
    for (const Outfit o : C::kOutfits) {
        p.outfit = o;
        CHECK(C::Parse(C::Text(p)) == p);
    }
    const C::Pick link{C::Character::link, "blue"};
    CHECK(C::Text(link) == "link blue");                 // (Link: as before)
    CHECK(C::Parse("link blue") == link);
    CHECK(C::Parse("link blue")->outfit == Outfit::match);
}

TEST_CASE("saria outfit: the wire value keeps its old bits, the outfit has its own from bit 16") {
    // Every value made before the outfits reads and writes as it did.
    for (std::size_t t = 0; t < C::kTunics.size(); ++t) {
        const C::Pick link{C::Character::link, std::string(C::kTunics[t])};
        CHECK(C::ToWire(link) == t);
        CHECK(C::FromWire(static_cast<std::uint32_t>(t)) == link);
        const C::Pick saria{C::Character::saria, std::string(C::kTunics[t])};
        CHECK(C::ToWire(saria) == (0x100u | t));
        CHECK(C::FromWire(0x100u | static_cast<std::uint32_t>(t)) == saria);
    }
    C::Pick p{C::Character::saria, "red"};
    p.outfit = Outfit::zora;
    CHECK(C::ToWire(p) == (3u << 16 | 1u << 8 | 1u));
    CHECK((C::ToWire(p) & 0xFFFFu) == (1u << 8 | 1u));   // (the low byte is the tunic's, the next the character's)
    for (const Outfit o : C::kOutfits) {
        p.outfit = o;
        CHECK(C::FromWire(C::ToWire(p)) == p);
    }
    C::Pick link{C::Character::link, "red"};
    link.outfit = Outfit::goron;                          // (Link has no outfit: none is sent)
    CHECK(C::ToWire(link) == 1u);
    CHECK_FALSE(C::FromWire(2u << 16 | 1u).has_value());             // (an outfit on Link)
    CHECK_FALSE(C::FromWire(4u << 16 | 1u << 8).has_value());        // (no such outfit)
    CHECK_FALSE(C::FromWire(2u << 8).has_value());                   // (no such character, as before)
    CHECK_FALSE(C::FromWire(1u << 8 | 10u).has_value());             // (no such tunic, as before)
    CHECK_FALSE(C::FromWire(1u << 24 | 1u << 8).has_value());
}

TEST_CASE("saria outfit: the seat's row outfit is the one place it is chosen") {
    CleanSeats clean;
    CHECK(C::RowOutfit(1) == Outfit::match);
    CHECK(C::OutfitOf(1) == Outfit::match);
    C::SetOutfit(1, Outfit::goron);                       // (the saved row at the start: nobody plays yet)
    CHECK(C::RowOutfit(1) == Outfit::goron);
    CHECK(C::OutfitOf(1) == Outfit::match);
    CHECK_FALSE(C::Of(1).has_value());
    const std::uint32_t v0 = C::Version();
    C::Set(1, C::Pick{C::Character::saria, "green"});    // (the selector: it has no outfit of its own)
    CHECK(C::Version() == v0 + 1);
    CHECK(C::OutfitOf(1) == Outfit::goron);
    CHECK(C::Text(*C::Of(1)) == "saria goron");
    C::SetOutfit(1, Outfit::zora);                        // (the row, while she plays: worn at once)
    CHECK(C::Version() == v0 + 2);
    CHECK(C::OutfitOf(1) == Outfit::zora);
    C::SetOutfit(1, Outfit::zora);                        // (the same again: nothing changes)
    CHECK(C::Version() == v0 + 2);
    C::Pick written{C::Character::saria, "green"};
    written.outfit = Outfit::green;                       // (a pick that names one: the row still decides)
    C::Set(1, written);
    CHECK(C::OutfitOf(1) == Outfit::zora);
    CHECK(C::Version() == v0 + 2);
    C::Set(1, C::Pick{C::Character::link, "red"});       // (Link again: no outfit, the row's is kept for later)
    CHECK(C::OutfitOf(1) == Outfit::match);
    CHECK(C::Of(1)->outfit == Outfit::match);
    CHECK(C::RowOutfit(1) == Outfit::zora);
    const std::uint32_t v1 = C::Version();
    C::SetOutfit(1, Outfit::green);                       // (the row while the seat is Link: Link is not touched)
    CHECK(C::Version() == v1);
    C::Clear(1);                                          // (the player left; rejoins as Saria)
    CHECK(C::RowOutfit(1) == Outfit::green);
    C::Set(1, C::Pick{C::Character::saria, "green"});
    CHECK(C::OutfitOf(1) == Outfit::green);
    CHECK(C::OutfitOf(2) == Outfit::match);               // (another seat: its own)
    CHECK(C::RowOutfit(0) == Outfit::match);
    C::SetOutfit(7, Outfit::goron);                       // (no such seat)
    CHECK(C::RowOutfit(7) == Outfit::match);
    CHECK(C::RowOutfit(-1) == Outfit::match);
    C::ResetForTests();
    CHECK(C::RowOutfit(1) == Outfit::match);
}

TEST_CASE("saria outfit: the one helper, for every outfit and tunic") {
    for (const std::string_view tunic : {"", "Armor_Adult_Kokiri", "Armor_Adult_Goron", "Armor_Adult_Zora", "Armor_Child_Kokiri"}) {
        CHECK(O::Suffix(Outfit::green, tunic) == "");
        CHECK(O::Suffix(Outfit::goron, tunic) == "_Goron");
        CHECK(O::Suffix(Outfit::zora, tunic) == "_Zora");
    }
    CHECK(O::Suffix(Outfit::match, "") == "");                        // (match: as before the row)
    CHECK(O::Suffix(Outfit::match, "Armor_Adult_Kokiri") == "");
    CHECK(O::Suffix(Outfit::match, "Armor_Adult_Goron") == "_Goron");
    CHECK(O::Suffix(Outfit::match, "Armor_Adult_Zora") == "_Zora");
    CHECK(O::Suffix(Outfit::match, "armor_adult_goron") == "");       // (the game's own names only)
    static_assert(O::Suffix(Outfit::zora, "") == "_Zora");
}

TEST_CASE("saria outfit: the close-up asks the same helper, match is the old rule for an adult and a kid") {
    for (const std::string_view tunic : {"", "Armor_Adult_Kokiri", "Armor_Adult_Goron", "Armor_Adult_Zora", "x"}) {
        for (const bool adult : {false, true}) {
            // match = coop_pause_tunic.h's TunicOf, the rule before the row
            CHECK(T::Wanted(Outfit::match, tunic, adult) == T::TunicOf(tunic, adult));
            CHECK(T::Wanted(Outfit::green, tunic, adult) == T::Tunic::kokiri);
            CHECK(T::Wanted(Outfit::goron, tunic, adult) == T::Tunic::goron);
            CHECK(T::Wanted(Outfit::zora, tunic, adult) == T::Tunic::zora);
            // and it is the figure's outfit: the close-up actor ends as the puppet's actor does
            for (const Outfit o : C::kOutfits) {
                const std::string in_play(O::Suffix(o, adult || o != Outfit::match ? tunic : std::string_view()));
                const std::string close_up = T::OutfitActor(adult, T::Wanted(o, tunic, adult));
                const std::string base = adult ? "CoopPouchSaria_Adult" : "CoopPouchSaria_Child";
                CHECK(close_up == base + in_play);
            }
        }
    }
    CHECK(O::PauseTunic(Outfit::match, "Armor_Adult_Goron", false) == 0);   // (a kid: the future's tunic does not count)
    CHECK(O::PauseTunic(Outfit::match, "Armor_Adult_Goron", true) == 1);
    CHECK(O::PauseTunic(Outfit::zora, "", false) == 2);
}

TEST_CASE("saria outfit: the row's labels and its way round") {
    CHECK(O::Label(Outfit::match) == "Match tunic");
    CHECK(O::Label(Outfit::green) == "Kokiri green");
    CHECK(O::Label(Outfit::goron) == "Goron red");
    CHECK(O::Label(Outfit::zora) == "Zora blue");
    CHECK(O::Next(Outfit::match, 1) == Outfit::green);
    CHECK(O::Next(Outfit::green, 1) == Outfit::goron);
    CHECK(O::Next(Outfit::goron, 1) == Outfit::zora);
    CHECK(O::Next(Outfit::zora, 1) == Outfit::match);
    CHECK(O::Next(Outfit::match, -1) == Outfit::zora);
    CHECK(O::Next(Outfit::green, -1) == Outfit::match);
    CHECK(O::Next(Outfit::match, 0) == Outfit::green);   // (A on the row: forward)
}

TEST_CASE("saria outfit: the switches, and which outfit counts") {
    const auto none = O::Switches::From(nullptr, nullptr);
    CHECK_FALSE(none.forced.has_value());
    CHECK(none.row);
    CHECK(O::Effective(none, Outfit::goron) == Outfit::goron);
    CHECK(O::Effective(none, Outfit::match) == Outfit::match);
    const auto forced = O::Switches::From("zora", nullptr);
    CHECK(forced.forced == Outfit::zora);
    CHECK(O::Effective(forced, Outfit::goron) == Outfit::zora);       // (the start counts over the row)
    CHECK(O::Switches::From("auto", nullptr).forced == Outfit::match);
    CHECK(O::Effective(O::Switches::From("auto", nullptr), Outfit::goron) == Outfit::match);
    CHECK_FALSE(O::Switches::From("purple", nullptr).forced.has_value());   // (not a word: not forced)
    const auto no_row = O::Switches::From(nullptr, "0");
    CHECK_FALSE(no_row.row);
    CHECK(O::Effective(no_row, Outfit::goron) == Outfit::match);      // (the off-switch: as before the row)
    CHECK_FALSE(O::Switches::From(nullptr, "off").row);
    CHECK(O::Switches::From(nullptr, "1").row);
    CHECK(O::Effective(O::Switches::From("green", "0"), Outfit::zora) == Outfit::green);
}

TEST_CASE("saria outfit: the page's row shows only for a Saria seat, fixed when the start chose") {
    const auto none = O::Switches::From(nullptr, nullptr);
    CHECK_FALSE(O::RowFor(none, false, Outfit::goron).shown);         // (player 2 is Link: no row)
    const auto r = O::RowFor(none, true, Outfit::goron);
    CHECK(r.shown);
    CHECK_FALSE(r.fixed);
    CHECK(r.value == Outfit::goron);
    const auto f = O::RowFor(O::Switches::From("green", nullptr), true, Outfit::goron);
    CHECK(f.shown);
    CHECK(f.fixed);
    CHECK(f.value == Outfit::green);
    CHECK_FALSE(O::RowFor(O::Switches::From(nullptr, "0"), true, Outfit::goron).shown);
}

TEST_CASE("saria outfit: Now is the seat's row outfit, also for a Saria with no pick") {
    CleanSeats clean;
    CHECK(O::Now(1) == Outfit::match);
    C::SetOutfit(1, Outfit::zora);
    CHECK(O::Now(1) == Outfit::zora);                    // (LICHII_COOP_LOCAL_P2_SARIA=1 makes her with no pick)
    CHECK(O::Now(2) == Outfit::match);
}

TEST_CASE("saria gear: the switches") {
    const auto none = O::Gear::From(nullptr, nullptr, nullptr);
    CHECK(none.masks == O::Masks::show);
    CHECK_FALSE(none.strip_boots);
    CHECK(none.mask_scale == doctest::Approx(1.0f));
    CHECK(O::Gear::From("0", nullptr, nullptr).masks == O::Masks::before);
    CHECK(O::Gear::From("off", nullptr, nullptr).masks == O::Masks::before);
    CHECK(O::Gear::From("hide", nullptr, nullptr).masks == O::Masks::hide);
    CHECK(O::Gear::From("all", nullptr, nullptr).masks == O::Masks::all);
    CHECK(O::Gear::From("1", nullptr, nullptr).masks == O::Masks::show);
    CHECK_FALSE(O::Gear::From(nullptr, "keep", nullptr).strip_boots);
    CHECK(O::Gear::From(nullptr, "strip", nullptr).strip_boots);
    CHECK(O::Gear::From(nullptr, nullptr, "0.9").mask_scale == doctest::Approx(0.9f));
    CHECK(O::Gear::From(nullptr, nullptr, "9").mask_scale == doctest::Approx(1.0f));     // (out of range: 1)
    CHECK(O::Gear::From(nullptr, nullptr, "junk").mask_scale == doctest::Approx(1.0f));
}

TEST_CASE("saria gear: which pieces are not hers to wear") {
    const O::Gear on;
    const auto strip = O::Gear::From(nullptr, "strip", nullptr);
    CHECK_FALSE(O::StripsBoots(on, "Armor_Adult_HeavyBoot"));
    CHECK_FALSE(O::StripsBoots(on, "Armor_Adult_HoverBoot"));
    CHECK(O::StripsBoots(strip, "Armor_Adult_HeavyBoot"));
    CHECK(O::StripsBoots(strip, "Armor_Adult_HoverBoot"));
    CHECK_FALSE(O::StripsBoots(strip, "Armor_Adult_Boots"));
    CHECK_FALSE(O::StripsBoots(strip, ""));
    CHECK_FALSE(O::StripsBoots(O::Gear::From(nullptr, "keep", nullptr), "Armor_Adult_HeavyBoot"));
    CHECK(O::IsMask("Armor_Child_Mask_Keaton"));
    CHECK_FALSE(O::IsMask("Armor_Adult_Goron"));
    CHECK_FALSE(O::IsMask(""));
    for (const char* mask : {"Armor_Child_Mask_Keaton", "Armor_Child_Mask_Skull", "Armor_Child_Mask_Spooky",
                             "Armor_Child_Mask_Goron", "Armor_Child_Mask_Zora", "Armor_Child_Mask_Gerudo",
                             "Armor_Child_Mask_Truth", "Armor_Child_Mask_Bunny"}) {
        CHECK_FALSE(O::HidesHead(on, mask));              // (all masks including Bunny Hood show on Head_2)
        CHECK(O::HidesHead(O::Gear::From("hide", nullptr, nullptr), mask));
        CHECK_FALSE(O::HidesHead(O::Gear::From("0", nullptr, nullptr), mask));
    }
    CHECK_FALSE(O::HidesHead(O::Gear::From("all", nullptr, nullptr), "Armor_Child_Mask_Bunny"));
    CHECK_FALSE(O::HidesHead(O::Gear::From("hide", nullptr, nullptr), "Armor_Adult_Goron"));
    CHECK(O::HoldsMaskBone(on, true));
    CHECK(O::HoldsMaskBone(O::Gear::From("hide", nullptr, nullptr), true));
    CHECK_FALSE(O::HoldsMaskBone(O::Gear::From("0", nullptr, nullptr), true));
    CHECK_FALSE(O::HoldsMaskBone(on, false));             // (no local co-op Saria in this run: as before, any pack)
    CHECK_FALSE(O::LocalSariaSeen().load());               // (nothing in the test program is local co-op's glue)
    CHECK(O::kMaskBone == "Head_2");
    CHECK(O::MaskScale(on, 1.0f) == doctest::Approx(1.0f));
    CHECK(O::MaskScale(on, 0.82f) == doctest::Approx(0.82f));          // (the adult look's head)
    CHECK(O::MaskScale(O::Gear::From(nullptr, nullptr, "1.1"), 0.82f) == doctest::Approx(0.902f));
}

TEST_CASE("saria outfit: the puppets' planner with no outfit and no gear rules is as before") {
    const auto dress = Dresser();
    auto t = Her(false, "Armor_Adult_Goron");
    t.gear[kBoots] = std::string("Armor_Adult_HeavyBoot");
    t.gear[kHead] = std::string("Armor_Child_Mask_Bunny");
    dress.DressSaria(t);
    CHECK(t.actor == "CoopSaria_Adult_Goron");
    CHECK(t.gear[kArmor] == "");
    CHECK(t.gear[kBoots] == "Armor_Adult_HeavyBoot");     // (a network Saria: nothing new without the rules)
    CHECK(t.gear[kHead] == "Armor_Child_Mask_Bunny");
    CHECK(t.saria_off == 0);
    auto unknown = Her(false, nullptr);                   // (the tunic not known yet: left alone, as before)
    dress.DressSaria(unknown);
    CHECK(unknown.actor == "CoopSaria_Adult");
    CHECK_FALSE(unknown.gear[kArmor].has_value());
    auto link = Her(false, "Armor_Adult_Goron");
    link.actor = "CoopPuppet_Adult";
    dress.DressSaria(link, Outfit::zora, &O::TheGear());  // (not a Saria: never touched)
    CHECK(link.actor == "CoopPuppet_Adult");
    CHECK(link.gear[kArmor] == "Armor_Adult_Goron");
}

TEST_CASE("saria outfit: the planner wears the chosen outfit whatever the tunic, a kid too") {
    const auto dress = Dresser();
    struct Row { Outfit o; const char* tunic; const char* adult; const char* kid; };
    const std::vector<Row> rows{
        {Outfit::match, "", "CoopSaria_Adult", "CoopSaria_Child"},
        {Outfit::match, "Armor_Adult_Goron", "CoopSaria_Adult_Goron", "CoopSaria_Child_Goron"},
        {Outfit::match, "Armor_Adult_Zora", "CoopSaria_Adult_Zora", "CoopSaria_Child_Zora"},
        {Outfit::green, "Armor_Adult_Goron", "CoopSaria_Adult", "CoopSaria_Child"},
        {Outfit::green, "", "CoopSaria_Adult", "CoopSaria_Child"},
        {Outfit::goron, "", "CoopSaria_Adult_Goron", "CoopSaria_Child_Goron"},
        {Outfit::goron, "Armor_Adult_Zora", "CoopSaria_Adult_Goron", "CoopSaria_Child_Goron"},
        {Outfit::zora, "Armor_Adult_Kokiri", "CoopSaria_Adult_Zora", "CoopSaria_Child_Zora"},
    };
    for (const Row& r : rows) {
        auto a = Her(false, r.tunic);
        dress.DressSaria(a, r.o);
        CHECK(a.actor == r.adult);
        CHECK(a.gear[kArmor] == "");                       // (none of Link's tunics on her, ever)
        auto k = Her(true, r.tunic);
        dress.DressSaria(k, r.o);
        CHECK(k.actor == r.kid);
    }
    // A kid as the game has it: the adult tunic is dropped before the dressing, so match is her green one.
    auto kid = Her(true, "Armor_Adult_Goron");
    CoopPuppet::Planner::DropAdultArmor(kid.gear);
    dress.DressSaria(kid, Outfit::match);
    CHECK(kid.actor == "CoopSaria_Child");
    kid = Her(true, "Armor_Adult_Goron");
    CoopPuppet::Planner::DropAdultArmor(kid.gear);
    dress.DressSaria(kid, Outfit::goron);
    CHECK(kid.actor == "CoopSaria_Child_Goron");
    // A chosen outfit does not wait for the tunic to be read.
    auto early = Her(false, nullptr);
    dress.DressSaria(early, Outfit::zora);
    CHECK(early.actor == "CoopSaria_Adult_Zora");
    CHECK_FALSE(early.gear[kArmor].has_value());
    // An older pack without the outfits, and her plain actor: her green one.
    auto old = Her(false, "");
    Dresser(false).DressSaria(old, Outfit::goron);
    CHECK(old.actor == "CoopSaria_Adult");
    auto plain = Her(false, "");
    plain.actor = "CoopSaria_Child_Plain";
    dress.DressSaria(plain, Outfit::goron);
    CHECK(plain.actor == "CoopSaria_Adult_Plain");
}

TEST_CASE("saria gear: the planner keeps boots and all masks by default, strips when asked") {
    const auto dress = Dresser();
    const O::Gear rules;
    auto t = Her(false, "Armor_Adult_Normal");
    t.gear[kBoots] = std::string("Armor_Adult_HeavyBoot");
    t.gear[kHead] = std::string("Armor_Child_Mask_Bunny");
    dress.DressSaria(t, Outfit::match, &rules);
    CHECK(t.gear[kBoots] == "Armor_Adult_HeavyBoot");
    CHECK(t.gear[kHead] == "Armor_Child_Mask_Bunny");
    CHECK(t.saria_off == 0);
    const auto strip = O::Gear::From("hide", "strip", nullptr);
    auto b = Her(true, "");
    b.gear[kHead] = std::string("Armor_Child_Mask_Bunny");
    b.gear[kBoots] = std::string("Armor_Adult_HoverBoot");
    dress.DressSaria(b, Outfit::match, &strip);
    CHECK(b.gear[kHead] == "");
    CHECK(b.gear[kBoots] == "");
    CHECK(b.saria_off == 0x05);                            // (link 0 the head, link 2 the boots)
    const auto keep = O::Gear::From("0", "keep", nullptr);
    auto k = Her(false, "");
    k.gear[kBoots] = std::string("Armor_Adult_HeavyBoot");
    k.gear[kHead] = std::string("Armor_Child_Mask_Bunny");
    dress.DressSaria(k, Outfit::match, &keep);
    CHECK(k.gear[kBoots] == "Armor_Adult_HeavyBoot");
    CHECK(k.gear[kHead] == "Armor_Child_Mask_Bunny");
    CHECK(k.saria_off == 0);
    auto none = Her(false, "");
    dress.DressSaria(none, Outfit::match, &rules);
    CHECK(none.saria_off == 0);
    CHECK_FALSE(none.gear[kBoots].has_value());
}

TEST_CASE("saria outfit: local co-op's Saria wears her seat's outfit and gear rules") {
    CoopLocalSaria::Planner p{CoopLocalSaria::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr)};
    const auto dress = Dresser();
    CoopLocalSaria::SeatIn seat;
    seat.player = 1;
    seat.saria = true;
    seat.actor = 0x10000;
    seat.position = CoopLocalSaria::Vec3{1, 2, 3};
    seat.rotation = CoopPuppet::Quat{0, 0, 0, 1};
    seat.gear[kArmor] = std::string("Armor_Adult_Normal");
    seat.gear[kBoots] = std::string("Armor_Adult_HeavyBoot");
    auto out = p.Plan({seat}, true, dress, 1000);
    REQUIRE(out.size() == 1);
    CHECK(out[0].actor == "CoopSaria_Adult");              // (no outfit, no rules given: as before)
    CHECK(out[0].gear[kBoots] == "Armor_Adult_HeavyBoot");
    const auto strip_rules = O::Gear::From(nullptr, "strip", nullptr);
    seat.outfit = Outfit::goron;
    seat.gear_rules = &strip_rules;
    out = p.Plan({seat}, true, dress, 1016);
    REQUIRE(out.size() == 1);
    CHECK(out[0].actor == "CoopSaria_Adult_Goron");        // (the live change: the next frame's target names the new actor)
    CHECK(out[0].gear[kBoots] == "");
    CHECK(out[0].saria_off == 0x04);
    seat.outfit = Outfit::zora;
    out = p.Plan({seat}, false, dress, 1032);              // (a kid save)
    REQUIRE(out.size() == 1);
    CHECK(out[0].actor == "CoopSaria_Child_Zora");
    seat.outfit = Outfit::match;
    out = p.Plan({seat}, false, dress, 1048);
    REQUIRE(out.size() == 1);
    CHECK(out[0].actor == "CoopSaria_Child");
}

TEST_CASE("saria outfit: the close-up's actors, a kid's outfits only by the row") {
    CHECK(T::OutfitActor(true, T::Tunic::kokiri) == "CoopPouchSaria_Adult");
    CHECK(T::OutfitActor(true, T::Tunic::goron) == "CoopPouchSaria_Adult_Goron");
    CHECK(T::OutfitActor(false, T::Tunic::kokiri) == "CoopPouchSaria_Child");
    CHECK(T::OutfitActor(false, T::Tunic::goron) == "CoopPouchSaria_Child_Goron");
    CHECK(T::OutfitActor(false, T::Tunic::zora) == "CoopPouchSaria_Child_Zora");
    for (const T::Tunic t : T::kAll) CHECK(T::OutfitActor(true, t) == T::ActorFor(true, t));   // (an adult's: unchanged)
    CHECK(T::ActorFor(false, T::Tunic::goron) == "CoopPouchSaria_Child");                       // (the old call: as before)
    const T::Switches on{true, true};
    T::Set set;
    set.made[0] = true;
    set.pack = {false, true, true};
    CHECK_FALSE(T::NextToMake(set, false, on).has_value());            // (the old call: a kid has one outfit)
    CHECK(T::NextToMake(set, true, on, true) == T::Tunic::goron);      // (an adult: both, as before)
    T::Set kid;
    kid.made[0] = true;
    CHECK_FALSE(T::NextToMake(kid, false, on, true).has_value());      // (match: the glue asks for none, none is made)
    kid.pack[T::Index(T::Tunic::zora)] = true;                         // (the row chose Zora blue, the pack has it)
    CHECK(T::NextToMake(kid, false, on, true) == T::Tunic::zora);
    kid.made[T::Index(T::Tunic::zora)] = true;
    CHECK_FALSE(T::NextToMake(kid, false, on, true).has_value());
    CHECK(T::Pick(T::Tunic::zora, kid, on) == T::Tunic::zora);
    kid.made[T::Index(T::Tunic::zora)] = false;                        // (an older pack: her green one)
    CHECK(T::Pick(T::Tunic::zora, kid, on) == T::Tunic::kokiri);
    CHECK_FALSE(T::NextToMake(kid, false, T::Switches{false, true}, true).has_value());   // (the close-up's switch off)
}

TEST_CASE("saria outfit: the close-up's puppet way is dressed by the row too") {
    CoopLocalPauseSaria::Switches sw;
    sw.mode = CoopLocalPauseSaria::Switches::Mode::owner;
    sw.actor = std::string(CoopLocalPauseSaria::kPuppet);
    CoopLocalPauseSaria::Planner p(sw);
    const auto dress = Dresser();
    CoopLocalPauseSaria::In in;
    in.menu_open = true;
    in.owner = 1;
    in.saria[0] = true;
    in.preview = 0x7000;
    in.preview_name = "PouchPlayer_Adult";
    in.position = CoopLocalPauseSaria::Vec3{0.0f, 0.3f, 0.0f};
    in.rotation = CoopPuppet::Quat{0, 0, 0, 1};
    in.adult = true;
    in.now_ms = 1000;
    in.gear[kArmor] = std::string("Armor_Adult_Goron");
    auto t = p.Plan(in, dress);
    REQUIRE(t.has_value());
    CHECK(t->actor == "CoopSaria_Adult_Goron");            // (match: as before)
    in.outfit = Outfit::zora;
    t = p.Plan(in, dress);
    REQUIRE(t.has_value());
    CHECK(t->actor == "CoopSaria_Adult_Zora");
    in.outfit = Outfit::green;
    t = p.Plan(in, dress);
    REQUIRE(t.has_value());
    CHECK(t->actor == "CoopSaria_Adult");
}
