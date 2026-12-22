// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: player 2 as Saria (lichii/hook/coop_local_saria.h): the switches, who plays her, the plan of her
// puppet, the model hide, the voice keys and the cave's hide and voice hand-over.
#include <doctest/doctest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "coop_local_saria.h"
#include "coop_local_voice2.h"

namespace {

namespace S = CoopLocalSaria;
using CoopPuppet::Show;

class Memory : public CoopPuppet::Guest {
public:
    void Map(std::uint64_t address, std::size_t size) {
        for (std::uint64_t i = 0; i < size; ++i) bytes_[address + i];
    }
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        auto* o = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = bytes_.find(address + i);
            if (it == bytes_.end()) return false;
            o[i] = it->second;
        }
        return true;
    }
    bool Write(std::uint64_t address, const void* in, std::size_t size) override {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = bytes_.find(address + i);
            if (it == bytes_.end()) return false;
            it->second = p[i];
        }
        ++writes;
        return true;
    }
    template <typename T>
    void Put(std::uint64_t address, const T& value) {
        Map(address, sizeof(T));
        Write(address, &value, sizeof(T));
    }
    template <typename T>
    T Get(std::uint64_t address) {
        T value{};
        Read(address, &value, sizeof(T));
        return value;
    }
    void Text(std::uint64_t address, const std::string& text) {
        Map(address, (text.size() + 1 + 7) & ~std::size_t{7});   // (to its 8-byte end: the readers read up to it)
        Write(address, text.c_str(), text.size() + 1);
    }
    int writes = 0;

private:
    std::map<std::uint64_t, std::uint8_t> bytes_;
};

// A Player at `actor` with its model (mask byte, dirty word), its SLink user and its EquipmentUser.
struct World {
    Memory m;
    static constexpr std::uint64_t kActor = 0x10000, kParts = 0x20000, kModel = 0x30000, kEu = 0x40000;
    static constexpr std::uint64_t kXLink = 0x50000, kUser = 0x51000, kBlock = 0x60000;
    World() {
        m.Put<std::uint32_t>(kActor + CoopPuppet::addr::kActorState, 4);
        m.Put<std::uint64_t>(kActor + 0x270, kParts);
        m.Put<std::uint64_t>(kParts + 0x260, kModel);
        m.Put<std::uint8_t>(kModel + S::hide::kMask, 0);
        m.Put<std::uint32_t>(kModel + S::hide::kDirty, 0x10);
        m.Put<std::uint64_t>(kParts + 0x68, kXLink);
        m.Put<std::uint64_t>(kXLink + 0x78, kUser);
        // A separate, loaded SLink user and asset accessor on Saria's visible actor.
        m.Put<std::uint64_t>(0x70000 + 0x270, 0x71000);
        m.Put<std::uint64_t>(0x71000 + 0x68, 0x72000);
        m.Put<std::uint64_t>(0x72000 + 0x78, 0x73000);
        m.Put<std::uint64_t>(0x73000 + 0x58, 0x74000);
        m.Put<std::uint64_t>(0x74000 + 0x18, 0x75000);
        m.Put<std::uint64_t>(kParts + CoopPuppet::addr::kPartsEquipmentUser, kEu);
        for (std::uint64_t i = 0; i < 8; ++i)
            m.Put<std::uint32_t>(kEu + CoopPuppet::addr::kEquipSlots + 0x18 * i + 0x10, 0xFFFFFFFFu);
        for (std::uint64_t i = 0; i < CoopPuppet::addr::kArmorLinkCount; ++i)
            m.Put<std::uint32_t>(kEu + CoopPuppet::addr::kArmorLinks + 0x18 * i + 0x10, 0xFFFFFFFFu);
        m.Put<std::uint64_t>(kBlock + S::kZeroCell, 0x1234);
    }
    // A piece in hand slot `slot`, named `name`, with its own model.
    std::uint64_t Piece(std::uint64_t slot, std::uint64_t at, const std::string& name) {
        const std::uint64_t link = kEu + CoopPuppet::addr::kEquipSlots + 0x18 * slot;
        const std::uint64_t holder = at + 0x900;
        m.Put<std::uint32_t>(link + 0x10, 7);
        m.Put<std::uint64_t>(link + 0x08, holder);
        m.Put<std::uint64_t>(holder + 0x40, at);
        m.Put<std::uint32_t>(holder + CoopPuppet::addr::kHolderId, 7);
        m.Put<std::uint32_t>(at + CoopPuppet::addr::kActorState, 4);
        m.Put<std::uint64_t>(at + 0x270, at + 0x400);
        m.Put<std::uint64_t>(at + 0x400 + 0x260, at + 0x600);
        m.Put<std::uint8_t>(at + 0x600 + S::hide::kMask, 0);
        m.Put<std::uint32_t>(at + 0x600 + S::hide::kDirty, 0);
        m.Put<std::uint64_t>(at + 0x260, at + 0x800);
        m.Text(at + 0x800, name);
        return at + 0x600;
    }
    std::uint8_t Mask(std::uint64_t model = kModel) { return m.Get<std::uint8_t>(model + S::hide::kMask); }
};

S::SeatIn Saria(std::uint64_t actor, S::Vec3 at) {
    S::SeatIn s;
    s.player = 1;
    s.saria = true;
    s.actor = actor;
    s.position = at;
    s.rotation = CoopPuppet::Quat{0, 0, 0, 1};
    return s;
}

CoopPuppet::Planner Dresser() {
    CoopPuppet::PlannerSettings ps;
    ps.saria_outfits = true;
    ps.saria_adult = true;
    return CoopPuppet::Planner(ps);
}

}  // namespace

TEST_CASE("local saria: her numbers sit past the session's players and local co-op's own Players") {
    CHECK(S::NumberFor(1) == 20);
    CHECK(S::NumberFor(3) == 22);
    CHECK(S::NumberFor(3) < 32);
    CHECK(S::PlayerOf(20) == 1);
    CHECK(S::PlayerOf(22) == 3);
    CHECK(S::PlayerOf(19) == 0);   // (CoopLocalGame::LocalNumber(3): the Player itself)
    CHECK(S::PlayerOf(23) == 0);
    CHECK(S::PlayerOf(0) == 0);
}

TEST_CASE("local saria: the switches from their values") {
    const auto none = S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr);
    CHECK(none.mode == S::Switches::Mode::pick);
    CHECK(none.hide_link);
    CHECK(none.gear_on_her);
    CHECK(none.voice);
    CHECK_FALSE(none.debug);
    CHECK(S::Switches::From("0", nullptr, nullptr, nullptr, nullptr).mode == S::Switches::Mode::off);
    CHECK(S::Switches::From("off", nullptr, nullptr, nullptr, nullptr).mode == S::Switches::Mode::off);
    CHECK(S::Switches::From("1", nullptr, nullptr, nullptr, nullptr).mode == S::Switches::Mode::force);
    const auto all = S::Switches::From("1", "1", "source", "link", "1");
    CHECK_FALSE(all.hide_link);
    CHECK_FALSE(all.gear_on_her);
    CHECK_FALSE(all.voice);
    CHECK(all.debug);
    CHECK(S::Switches::From(nullptr, "0", "puppet", "saria", "0").hide_link);
}

TEST_CASE("local saria: who plays her, by the selector or the test switch") {
    const auto pick = S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr);
    const CoopCharacter::Pick saria{CoopCharacter::Character::saria, "green"};
    const CoopCharacter::Pick link{CoopCharacter::Character::link, "red"};
    CHECK(S::PlaysSaria(pick, 1, saria));
    CHECK(S::PlaysSaria(pick, 2, saria));
    CHECK_FALSE(S::PlaysSaria(pick, 1, link));
    CHECK_FALSE(S::PlaysSaria(pick, 1, std::nullopt));   // (not chosen yet: Link, as before)
    CHECK_FALSE(S::PlaysSaria(pick, 0, saria));          // (player 1 is the game's own Link)
    const auto force = S::Switches::From("1", nullptr, nullptr, nullptr, nullptr);
    CHECK(S::PlaysSaria(force, 1, std::nullopt));
    CHECK(S::PlaysSaria(force, 1, link));
    CHECK_FALSE(S::PlaysSaria(force, 2, std::nullopt));
    const auto off = S::Switches::From("0", nullptr, nullptr, nullptr, nullptr);
    CHECK_FALSE(S::PlaysSaria(off, 1, saria));
}

TEST_CASE("local saria: the hide mask keeps the game's own reasons") {
    CHECK(S::hide::Apply(0x00, true).mask == 0x80);
    CHECK(S::hide::Apply(0x00, true).mark_dirty);
    CHECK(S::hide::Apply(0x04, true).mask == 0x84);
    CHECK_FALSE(S::hide::Apply(0x04, true).mark_dirty);
    CHECK(S::hide::Apply(0x80, false).mask == 0x00);
    CHECK(S::hide::Apply(0x80, false).mark_dirty);
    CHECK(S::hide::Apply(0x84, false).mask == 0x04);
    CHECK_FALSE(S::hide::Apply(0x84, false).mark_dirty);
    CHECK(S::hide::Apply(0x00, false).mask == 0x00);
    CHECK_FALSE(S::hide::Apply(0x00, false).mark_dirty);
    CHECK(S::hide::GameHides(0x84));
    CHECK(S::hide::GameHides(0x01));
    CHECK_FALSE(S::hide::GameHides(0x80));
    CHECK_FALSE(S::hide::GameHides(0x00));
}

TEST_CASE("local saria: Link's voice keys are found, his steps are not") {
    CHECK(S::VoiceKeyCount() > 300);
    CHECK(S::IsVoiceKey("SwordAttack_M_01"));
    CHECK(S::IsVoiceKey("AntlionDamage_01"));
    CHECK(S::IsVoiceKey("Wait_01"));
    CHECK_FALSE(S::IsVoiceKey("FootStep"));
    CHECK_FALSE(S::IsVoiceKey(""));
    CHECK_FALSE(S::IsVoiceKey("SwordAttack_M_0"));
}

TEST_CASE("local saria: a voice key on her Player is kept for her and muted on it") {
    Memory m;
    m.Put<std::uint64_t>(0x100, 0x200);   // the asset cell -> the asset -> its name
    m.Put<std::uint64_t>(0x200, 0x300);
    m.Text(0x300, "SwordAttack_M_01");
    m.Put<std::uint64_t>(0x110, 0x210);
    m.Put<std::uint64_t>(0x210, 0x340);
    m.Text(0x340, "FootStep");
    const CoopLinkSound::Read read = [&m](std::uint64_t a, void* out, std::size_t n) { return m.Read(a, out, n); };
    S::Voice v;
    CHECK(v.OnEmit(0xAA, 0x100, read) == 0);   // (no seat yet)
    v.Set(1, 0xAA, 0x9000);
    CHECK(v.OnEmit(0xBB, 0x100, read) == 0);   // (another user: player 1's Link, an NPC)
    CHECK(v.OnEmit(0xAA, 0x110, read) == 0);   // (a step stays on the Player)
    CHECK(v.OnEmit(0xAA, 0x100, read) == 0x9000);
    CHECK(v.Muted(1) == 1);
    auto kept = v.Take(1, 55);
    REQUIRE(kept.size() == 1);
    CHECK(kept[0].name == "SwordAttack_M_01");
    CHECK(kept[0].at_ms == 55);
    CHECK(v.Take(1, 56).empty());
    v.Set(1, 0xAA, 0);   // (no zero cell: caught, not muted)
    CHECK(v.OnEmit(0xAA, 0x100, read) == 0);
    CHECK(v.Take(1, 57).size() == 1);
    v.Set(1, 0, 0);
    CHECK(v.OnEmit(0xAA, 0x100, read) == 0);
    CHECK(v.Take(1, 58).empty());
    for (std::size_t i = 0; i < S::Voice::kKeptMax + 4; ++i) {
        v.Set(2, 0xCC, 0x9100);
        CHECK(v.OnEmit(0xCC, 0x100, read) == (i < S::Voice::kKeptMax ? 0x9100 : 0));
    }
    CHECK(v.Take(2, 60).size() == S::Voice::kKeptMax);
    CHECK(v.OnEmit(0xCC, 0x100, read) == 0x9100);
    v.Set(2, 0xDD, 0x9200);
    CHECK(v.Take(2, 61).empty());   // the new actor must not inherit stale cues
    CHECK(v.OnEmit(0xCC, 0x100, read) == 0);
    CHECK(v.OnEmit(0xDD, 0x100, read) == 0x9200);
}

TEST_CASE("local saria: the plan puts her at her Player, dressed in her own outfit") {
    S::Planner p(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    const auto dress = Dresser();
    auto seat = Saria(0x10000, {1, 2, 3});
    seat.gear[0] = "Weapon_Sword_Master";
    seat.gear[3] = "Armor_Adult_Goron";
    seat.drawn = 1;
    seat.sounds = {{"SwordAttack_M_01", 5}};
    auto out = p.Plan({seat}, true, dress, 1000);
    REQUIRE(out.size() == 1);
    const auto& t = out[0];
    CHECK(t.number == S::NumberFor(1));
    CHECK(t.actor == "CoopSaria_Adult_Goron");   // (her grown-up voice, her own outfit in the Goron colour)
    CHECK(t.source == 0x10000);
    CHECK(t.show == Show::show);
    CHECK(t.position == S::Vec3{1, 2, 3});
    REQUIRE(t.gear[0].has_value());
    CHECK(*t.gear[0] == "Weapon_Sword_Master");
    REQUIRE(t.gear[3].has_value());
    CHECK(t.gear[3]->empty());   // (none of Link's tunics on her)
    CHECK(t.drawn == std::optional<std::uint8_t>(1));
    REQUIRE(t.sounds.size() == 1);
    CHECK_FALSE(t.child);
    REQUIRE(p.Seen().size() == 1);
    CHECK(p.Seen()[0].shown);
    // A child: no adult armour on her, the child's actor.
    S::Planner c(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    auto kid = Saria(0x10000, {0, 0, 0});
    kid.gear[4] = "Armor_Adult_HoverBoot";
    auto k = c.Plan({kid}, false, dress, 1000);
    REQUIRE(k.size() == 1);
    CHECK(k[0].actor == "CoopSaria_Child");
    CHECK(k[0].child);
    REQUIRE(k[0].gear[4].has_value());
    CHECK(k[0].gear[4]->empty());
}

TEST_CASE("local saria: with GEAR=source she wears nothing") {
    S::Planner p(S::Switches::From(nullptr, nullptr, "source", nullptr, nullptr));
    auto seat = Saria(0x10000, {0, 0, 0});
    seat.gear[0] = "Weapon_Sword_Kokiri";
    seat.drawn = 1;
    auto out = p.Plan({seat}, false, Dresser(), 1000);
    REQUIRE(out.size() == 1);
    for (const auto& g : out[0].gear) {
        REQUIRE(g.has_value());
        CHECK(g->empty());
    }
    CHECK(out[0].drawn == std::optional<std::uint8_t>(0));
}

TEST_CASE("local saria: a Link seat, the off switch and a seat never seen make no puppet") {
    const auto dress = Dresser();
    S::Planner p(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    auto link = Saria(0x10000, {0, 0, 0});
    link.saria = false;
    CHECK(p.Plan({link}, false, dress, 1000).empty());
    CHECK(p.Plan({}, false, dress, 1000).empty());
    auto unseen = Saria(0, {0, 0, 0});
    unseen.position.reset();
    CHECK(p.Plan({unseen}, false, dress, 1000).empty());   // (being made: nowhere to make her yet)
    S::Planner off(S::Switches::From("0", nullptr, nullptr, nullptr, nullptr));
    CHECK(off.Plan({Saria(0x10000, {0, 0, 0})}, false, dress, 1000).empty());
}

TEST_CASE("local saria: parked while her Player is away, then dropped once the seat is gone") {
    const auto dress = Dresser();
    S::Planner p(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    REQUIRE(p.Plan({Saria(0x10000, {4, 0, 4})}, false, dress, 1000).size() == 1);
    auto away = Saria(0, {9, 9, 9});
    away.position.reset();   // (hidden: its Player deleted)
    auto out = p.Plan({away}, false, dress, 1100);
    REQUIRE(out.size() == 1);
    CHECK(out[0].show == Show::hide);
    CHECK(out[0].source == 0);
    CHECK(out[0].position == S::Vec3{4, 0, 4});   // (where she was)
    // Back in play elsewhere: shown there, driven again.
    out = p.Plan({Saria(0x11000, {7, 0, 7})}, false, dress, 1200);
    REQUIRE(out.size() == 1);
    CHECK(out[0].show == Show::show);
    CHECK(out[0].source == 0x11000);
    // The seat leaves: parked for kKeepMs, then no target (the Director deletes her).
    out = p.Plan({}, false, dress, 1300);
    REQUIRE(out.size() == 1);
    CHECK(out[0].show == Show::hide);
    CHECK(out[0].source == 0);
    CHECK(p.Plan({}, false, dress, 1300 + S::Planner::kKeepMs + 1).empty());
    // Switched back to Link: parked the same way.
    p.Plan({Saria(0x11000, {7, 0, 7})}, false, dress, 9000);
    auto link = Saria(0x11000, {7, 0, 7});
    link.saria = false;
    out = p.Plan({link}, false, dress, 9100);
    REQUIRE(out.size() == 1);
    CHECK(out[0].show == Show::hide);
}

TEST_CASE("local saria: the warp lead parks her until her arrival plays, and holds her for a departure") {
    const auto dress = Dresser();
    S::Planner p(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    bool hidden_hold = true;
    bool shown_hold = false;
    S::Holds holds;
    holds.hidden = [&](std::uint8_t n) { return n == S::NumberFor(1) && hidden_hold; };
    holds.shown = [&](std::uint8_t n, S::Vec3* at) {
        if (!shown_hold || n != S::NumberFor(1)) return false;
        *at = S::Vec3{5, 5, 5};
        return true;
    };
    auto out = p.Plan({Saria(0x10000, {1, 0, 1})}, false, dress, 1000, holds);
    REQUIRE(out.size() == 1);
    CHECK(out[0].show == Show::hide);
    CHECK(out[0].source == 0x10000);   // (her Player stays hidden while the effect starts)
    hidden_hold = false;
    out = p.Plan({Saria(0x10000, {1, 0, 1})}, false, dress, 1000 + S::Planner::kWarpGraceMs - 1, holds);
    CHECK(out[0].show == Show::hide);  // (the grace, until the watcher has asked the effect)
    out = p.Plan({Saria(0x10000, {1, 0, 1})}, false, dress, 1000 + S::Planner::kWarpGraceMs + 1, holds);
    CHECK(out[0].show == Show::show);
    // Her Player goes: drawn where she was while the departure holds.
    shown_hold = true;
    auto away = Saria(0, {0, 0, 0});
    away.position.reset();
    out = p.Plan({away}, false, dress, 2000, holds);
    REQUIRE(out.size() == 1);
    CHECK(out[0].show == Show::show);
    CHECK(out[0].position == S::Vec3{5, 5, 5});
    CHECK(out[0].source == 0);
    shown_hold = false;
    out = p.Plan({away}, false, dress, 2000 + S::Planner::kWarpGraceMs + 1, holds);
    CHECK(out[0].show == Show::hide);
}

TEST_CASE("local saria: only an Ocarina command is given to her") {
    const auto dress = Dresser();
    S::Planner p(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    auto seat = Saria(0x10000, {0, 0, 0});
    seat.anim = "Wait";
    auto out = p.Plan({seat}, false, dress, 1000);
    CHECK_FALSE(out[0].anim.has_value());
    seat.anim = "DemoOcarina";
    out = p.Plan({seat}, false, dress, 1100);
    REQUIRE(out[0].anim.has_value());
    CHECK(out[0].anim->name == "DemoOcarina");
    const auto serial = out[0].anim_serial;
    out = p.Plan({seat}, false, dress, 1200);
    CHECK(out[0].anim_serial == serial);
}

TEST_CASE("local saria: the Ocarina her d-pad opened, which Link plays: his command and his pose, her own place") {
    // (coop_local_ocarina_p2_show.h, bug #3, saa6 adult-oc-*: she stood still with empty hands)
    const auto dress = Dresser();
    S::Planner p(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    auto seat = Saria(0x10000, {4, 5, 6});
    seat.anim = "Wait";
    auto out = p.Plan({seat}, true, dress, 1000);
    REQUIRE(out.size() == 1);
    CHECK_FALSE(out[0].anim.has_value());
    CHECK(out[0].pose_source == 0);   // (her own Player's pose, as before)
    seat.ocarina_anim = "DemoOcarina";
    seat.pose_from = 0x20000;
    out = p.Plan({seat}, true, dress, 1100);
    REQUIRE(out.size() == 1);
    REQUIRE(out[0].anim.has_value());
    CHECK(out[0].anim->name == "DemoOcarina");   // (her own Ocarina to her hand: HandBind, AttachHeldOcarinas)
    CHECK(out[0].pose_source == 0x20000);        // (posed from Link)
    CHECK(out[0].source == 0x10000);             // (placed at, turned and hidden with her own Player)
    CHECK(out[0].position == S::Vec3{4, 5, 6});
    CHECK(out[0].show == Show::show);
    const auto serial = out[0].anim_serial;
    seat.ocarina_anim = "Ocarina_Adult_B_lp";
    out = p.Plan({seat}, true, dress, 1200);
    CHECK(out[0].anim->name == "Ocarina_Adult_B_lp");
    CHECK(out[0].anim_serial != serial);
    // Put away: her own pose and no command again.
    seat.ocarina_anim.reset();
    seat.pose_from = 0;
    out = p.Plan({seat}, true, dress, 1300);
    CHECK_FALSE(out[0].anim.has_value());
    CHECK(out[0].pose_source == 0);
    // Her Player not live (being made, unreadable): nothing lent, never posed from Link.
    seat.ocarina_anim = "DemoOcarina";
    seat.pose_from = 0x20000;
    auto away = seat;
    away.actor = 0;
    out = p.Plan({away}, true, dress, 1400);
    REQUIRE(out.size() == 1);
    CHECK(out[0].pose_source == 0);
    CHECK_FALSE(out[0].anim.has_value());
    // A command without a skeleton to pose from is not taken.
    seat.pose_from = 0;
    out = p.Plan({seat}, true, dress, 1500);
    CHECK_FALSE(out[0].anim.has_value());
    CHECK(out[0].pose_source == 0);
}

TEST_CASE("local saria: the cave hides her Player while she is live, and draws it again after") {
    World w;
    w.m.Put<std::uint8_t>(World::kModel + S::hide::kMask, 0x04);   // (a game reason already set)
    const std::vector<std::uint64_t> players{World::kActor};
    S::Driven d{S::NumberFor(1), World::kActor, 0x70000, World::kBlock, true, true};
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    S::CaveFrame(w.m, {d}, players, 1000, log);
    CHECK(w.Mask() == 0x84);
    CHECK(w.m.Get<std::uint32_t>(World::kModel + S::hide::kDirty) == 0x10);   // (still hidden by the game: no change)
    CHECK(S::GameHidesSource(w.m, World::kActor));
    REQUIRE_FALSE(lines.empty());
    // Her puppet not live (being made again): the Link is drawn again, the game's own reason kept.
    d.live = false;
    S::CaveFrame(w.m, {d}, players, 1100, log);
    CHECK(w.Mask() == 0x04);
    // From a drawn Link: hidden, with the game's dirty bit.
    w.m.Put<std::uint8_t>(World::kModel + S::hide::kMask, 0x00);
    d.live = true;
    S::CaveFrame(w.m, {d}, players, 1200, log);
    CHECK(w.Mask() == 0x80);
    CHECK((w.m.Get<std::uint32_t>(World::kModel + S::hide::kDirty) & S::hide::kDirtyDrawn) != 0);
    CHECK_FALSE(S::GameHidesSource(w.m, World::kActor));   // (our own bit is not the game hiding it)
    S::CaveFrame(w.m, {}, players, 1300, log);
    CHECK(w.Mask() == 0x00);
}

TEST_CASE("local saria: a Player the game deleted is never written") {
    World w;
    S::Driven d{S::NumberFor(1), World::kActor, 0x70000, World::kBlock, true, true};
    S::CaveFrame(w.m, {d}, {World::kActor}, 1000, {});
    REQUIRE(w.Mask() == 0x80);
    const int writes = w.m.writes;
    S::CaveFrame(w.m, {}, {}, 1100, {});   // (gone from the live Players)
    CHECK(w.m.writes == writes);
    CHECK(w.Mask() == 0x80);
    // Not one of the live Players at all: not hidden.
    World x;
    S::CaveFrame(x.m, {d}, {}, 1200, {});
    CHECK(x.Mask() == 0x00);
}

TEST_CASE("local saria: the puppet draws the stick while the Player retains the original") {
    S::Planner p(S::Switches::From(nullptr, nullptr, nullptr, nullptr, nullptr));
    auto seat = Saria(World::kActor, {1, 2, 3});
    seat.gear[0] = "Weapon_Sword_Kokiri";
    seat.gear[CoopPuppet::kGearSubWeapon] = "Weapon_DekuStick";
    seat.drawn = 0x12;
    auto out = p.Plan({seat}, false, Dresser(), 1000);
    REQUIRE(out.size() == 1);
    CHECK(out[0].gear[CoopPuppet::kGearSubWeapon] == seat.gear[CoopPuppet::kGearSubWeapon]);
    CHECK(out[0].drawn == 0x12);
    CHECK(out[0].gear[0] == seat.gear[0]);

    World w;
    const auto stick = w.Piece(1, 0x80000, "Weapon_DekuStick");
    const auto sword = w.Piece(0, 0x90000, "Weapon_Sword_Kokiri");
    w.m.Put<std::uint8_t>(stick + S::hide::kMask, 0x04);
    S::Driven d{S::NumberFor(1), World::kActor, 0x70000, World::kBlock, true, true};
    S::CaveFrame(w.m, {d}, {World::kActor}, 1000, {});
    CHECK(w.Mask(stick) == 0x84);
    CHECK(w.Mask(sword) == 0x80);
    // The holder now belongs to a new actor. Leave its hide bit alone.
    w.m.Put<std::uint32_t>(0x80000 + 0x900 + CoopPuppet::addr::kHolderId, 8);
    w.m.Put<std::uint8_t>(stick + S::hide::kMask, 0);
    S::CaveFrame(w.m, {d}, {World::kActor}, 1015, {});
    CHECK(w.Mask(stick) == 0);
    S::CaveFrame(w.m, {}, {World::kActor}, 1020, {});

    seat.gear[CoopPuppet::kGearSubWeapon] = "Weapon_Bottle";
    out = p.Plan({seat}, false, Dresser(), 1100);
    REQUIRE(out.size() == 1);
    CHECK(out[0].gear[CoopPuppet::kGearSubWeapon] == seat.gear[CoopPuppet::kGearSubWeapon]);
    CHECK(out[0].drawn == 0x12);
}

TEST_CASE("local saria: the pieces in her Player's hands are hidden with it, never the hookshot") {
    World w;
    const std::uint64_t sword = w.Piece(0, 0x80000, "Weapon_Sword_Kokiri");
    const std::uint64_t hook = w.Piece(3, 0x90000, "Weapon_Range_Hookshot");
    S::Driven d{S::NumberFor(1), World::kActor, 0x70000, World::kBlock, true, true};
    S::CaveFrame(w.m, {d}, {World::kActor}, 1000, {});
    CHECK(w.Mask(sword) == 0x80);
    CHECK(w.Mask(hook) == 0x00);
    S::CaveFrame(w.m, {}, {World::kActor}, 1100, {});
    CHECK(w.Mask(sword) == 0x00);
}

TEST_CASE("local saria: the cave hands the voice her Player's user and a zero cell while she shows") {
    World w;
    S::Driven d{S::NumberFor(1), World::kActor, 0x70000, World::kBlock, true, true};
    S::CaveFrame(w.m, {d}, {World::kActor}, 1000, {});
    CHECK(w.m.Get<std::uint64_t>(World::kBlock + S::kZeroCell) == 0);
    Memory names;
    names.Put<std::uint64_t>(0x100, 0x200);
    names.Put<std::uint64_t>(0x200, 0x300);
    names.Text(0x300, "SwordAttack_M_01");
    const CoopLinkSound::Read read = [&names](std::uint64_t a, void* out, std::size_t n) { return names.Read(a, out, n); };
    CHECK(S::TheVoice().OnEmit(World::kUser, 0x100, read) == World::kBlock + S::kZeroCell);
    CHECK(S::TheVoice().Take(1, 10).size() == 1);
    // Parked (not shown): Link's voice plays on his Player again.
    d.shown = false;
    S::CaveFrame(w.m, {d}, {World::kActor}, 1100, {});
    CHECK(S::TheVoice().OnEmit(World::kUser, 0x100, read) == 0);
    CHECK(S::TheVoice().Take(1, 11).empty());
    S::CaveFrame(w.m, {}, {World::kActor}, 1200, {});
}

TEST_CASE("local saria: an unavailable voice route leaves the native cue intact") {
    World w;
    S::Driven d{S::NumberFor(1), World::kActor, 0x70000, World::kBlock, true, true};
    const CoopLinkSound::Read read = [&w](std::uint64_t a, void* out, std::size_t n) { return w.m.Read(a, out, n); };
    w.m.Put<std::uint64_t>(0x100, 0x200);
    w.m.Put<std::uint64_t>(0x200, 0x300);
    w.m.Text(0x300, "SwordAttack_M_01");
    SUBCASE("missing asset accessor") { w.m.Put<std::uint64_t>(0x74000 + 0x18, 0); }
    SUBCASE("same user as the source") { w.m.Put<std::uint64_t>(0x72000 + 0x78, World::kUser); }
    SUBCASE("unwritable asset cell") { d.block = 0x90000; }
    S::CaveFrame(w.m, {d}, {World::kActor}, 1010, {});
    CHECK(S::TheVoice().OnEmit(World::kUser, 0x100, read) == 0);
    CHECK(S::TheVoice().Take(1, 1010).empty());
    S::CaveFrame(w.m, {}, {World::kActor}, 1011, {});
}

TEST_CASE("local saria: separate native Link voice uses a private copy only for the second emitter") {
    Memory m;
    const auto read = [&](std::uint64_t a, void* out, std::size_t n) { return m.Read(a, out, n); };
    const auto write = [&](std::uint64_t a, const void* in, std::size_t n) { return m.Write(a, in, n); };
    for (std::uint64_t a : {0x1000, 0x2000}) {
        m.Put<std::uint64_t>(a + 0x270, a + 0x4000);
        m.Put<std::uint64_t>(a + 0x4068, a + 0x6000);
        m.Put<std::uint64_t>(a + 0x6078, a + 0x8000);
        m.Put<std::uint32_t>(a + 0x8018, 0);
    }
    constexpr std::uint64_t request = 0xb100, asset = 0xb200, params = 0xb300;
    constexpr std::uint64_t names = 0x100000, storage = 0x1000000;
    m.Put<std::uint64_t>(request, asset);
    m.Put(asset, std::array<std::uint64_t, 6>{names + 0x110, 0, 0, 0, params, 0});
    m.Put(params, std::array<std::uint32_t, 5>{7, 0, 0x01000110, 0x01000250, 0x010379d6});
    m.Text(names + 0x110, "Jump_S_03");
    m.Text(names + 0x250, "Vo_PlChild_Jump_S_03");
    m.Text(names + 0x379d6, "PlayerVoice");
    CoopLocalVoice2::Board board;
    board.Observe(0x1000, 0, read);
    CHECK_FALSE(board.Request());
    board.Observe(0x1000, 0x2000, read);
    REQUIRE(board.Request());
    CHECK_FALSE(board.Request());
    board.Allocated(storage);
    const auto copy = [&](std::uint64_t user) { return board.Copy(user, request, read, write); };
    CHECK(copy(0xa000) == 0);   // missing group
    m.Text(names + 0x8f885, "CoopSariaVoice");
    CHECK(copy(0xa000) == 0);   // unwritable scratch
    m.Map(storage, 128);
    SUBCASE("stale actor") { m.Put<std::uint64_t>(0x8078, 0x9000); }
    SUBCASE("first player now uses this emitter") { m.Put<std::uint64_t>(0x7078, 0xa000); }
    SUBCASE("cached entry no longer refers to the same asset") {
        REQUIRE(copy(0xa000) == storage);
        m.Put<std::uint64_t>(asset + 8, 37);
    }
    SUBCASE("cached entry no longer has the co-op group") {
        REQUIRE(copy(0xa000) == storage);
        m.Text(names + 0x8f885, "AnotherGroup");
    }
    SUBCASE("cached slot invalidated") {
        REQUIRE(copy(0xa000) == storage);
        m.Put<std::uint64_t>(storage, 0);
    }
    SUBCASE("effect") { m.Put<std::uint32_t>(0xa018, 0x1000); }
    SUBCASE("non-voice") { m.Text(names + 0x250, "SE_Footstep"); }
    SUBCASE("wrong group") { m.Put<std::uint32_t>(params + 16, 0); }
    SUBCASE("solo again") { board.Observe(0x1000, 0, read); }
    SUBCASE("two players") {
        const int before = m.writes;
        CHECK(copy(0x9000) == 0);
        REQUIRE(copy(0xa000) == storage);
        REQUIRE(copy(0xa000) == storage);
        CHECK(m.writes == before + 1);
        const auto alias = m.Get<std::uint64_t>(storage);
        CHECK(m.Get<std::uint64_t>(alias) == names + 0x110);
        const auto alternate = m.Get<std::uint64_t>(alias + 32);
        CHECK(m.Get<std::uint32_t>(alternate + 12) == 0x01000250);
        CHECK(m.Get<std::uint32_t>(alternate + 16) == 0x0108f885);
        CHECK(m.Get<std::uint32_t>(params + 16) == 0x010379d6);
        return;
    }
    CHECK(copy(0xa000) == 0);
}
