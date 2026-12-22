// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: Saria in the pause screen's close-up (lichii/hook/coop_local_pause_saria.h): the switches, the owner of
// the pause screen, the plan of her close-up puppet, the preview search and the cave's hide of the preview's Link.
#include <doctest/doctest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "coop_local_pause_saria.h"

namespace {

namespace P = CoopLocalPauseSaria;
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
        Map(address, (text.size() + 1 + 7) & ~std::size_t{7});
        Write(address, text.c_str(), text.size() + 1);
    }
    P::Read Reader() {
        return [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
    }
    int writes = 0;

private:
    std::map<std::uint64_t, std::uint8_t> bytes_;
};

// An actor at `at` named `name`, present, with its model (mask, dirty word) and an EquipmentUser with empty slots.
void Actor(Memory& m, std::uint64_t at, const std::string& name) {
    m.Put<std::uint32_t>(at + CoopPuppet::addr::kActorState, 4);
    m.Put<std::uint64_t>(at + 0x260, at + 0x800);
    m.Text(at + 0x800, name);
    m.Put<std::uint64_t>(at + 0x270, at + 0x400);
    m.Put<std::uint64_t>(at + 0x400 + 0x260, at + 0x600);
    m.Put<std::uint8_t>(at + 0x600 + S::hide::kMask, 0);
    m.Put<std::uint32_t>(at + 0x600 + S::hide::kDirty, 0);
    const std::uint64_t eu = at + 0x2000;
    m.Put<std::uint64_t>(at + 0x400 + CoopPuppet::addr::kPartsEquipmentUser, eu);
    for (std::uint64_t i = 0; i < 8; ++i)
        m.Put<std::uint32_t>(eu + CoopPuppet::addr::kEquipSlots + 0x18 * i + 0x10, 0xFFFFFFFFu);
    for (std::uint64_t i = 0; i < CoopPuppet::addr::kArmorLinkCount; ++i)
        m.Put<std::uint32_t>(eu + CoopPuppet::addr::kArmorLinks + 0x18 * i + 0x10, 0xFFFFFFFFu);
}
std::uint8_t Mask(Memory& m, std::uint64_t actor) { return m.Get<std::uint8_t>(actor + 0x600 + S::hide::kMask); }

// A piece held in hand slot `slot` of `actor`.
void Piece(Memory& m, std::uint64_t actor, std::uint64_t slot, std::uint64_t at, const std::string& name) {
    Actor(m, at, name);
    const std::uint64_t link = actor + 0x2000 + CoopPuppet::addr::kEquipSlots + 0x18 * slot;
    m.Put<std::uint32_t>(link + 0x10, 7);
    m.Put<std::uint64_t>(link + 0x08, at + 0x900);
    m.Put<std::uint64_t>(at + 0x900 + 0x40, at);
    m.Put<std::uint32_t>(at + 0x900 + CoopPuppet::addr::kHolderId, 7);
}

constexpr std::uint64_t kPreview = 0x100000, kPuppet = 0x200000, kBlock = 0x300000;

P::In Paused(int owner) {
    P::In in;
    in.menu_open = true;
    in.owner = owner;
    in.saria[0] = true;
    in.preview = kPreview;
    in.preview_name = "PouchPlayer_Child";
    in.position = P::Vec3{0.0f, 0.3f, 0.0f};
    in.rotation = CoopPuppet::Quat{0, 0, 0, 1};
    in.now_ms = 1000;
    return in;
}

CoopPuppet::Planner Dresser() {
    CoopPuppet::PlannerSettings ps;
    ps.saria_outfits = true;
    ps.saria_adult = true;
    return CoopPuppet::Planner(ps);
}

using Pads = std::array<std::optional<std::uint64_t>, CoopLocalInput::kMostExtra>;

// The switches with the feature on (LICHII_COOP_LOCAL_P2_PAUSE_SARIA unset or 1: on by default since PD6).
P::Switches On() {
    P::Switches s;
    s.mode = P::Switches::Mode::owner;
    return s;
}

}  // namespace

TEST_CASE("pause saria: her number is past the Saria seats and below the live mask") {
    CHECK(P::kNumber == S::NumberFor(CoopLocalInput::kMostExtra) + 1);
    CHECK(P::kNumber < 32);
    CHECK(S::PlayerOf(P::kNumber) == 0);
}

TEST_CASE("pause saria: the switches from their values") {
    const P::Switches d = P::Switches::From(nullptr, nullptr, nullptr, nullptr);
    CHECK(d.mode == P::Switches::Mode::owner);   // (on by default since the manager way draws her, PD5/PD6)
    CHECK(P::Switches::From("on", nullptr, nullptr, nullptr).mode == P::Switches::Mode::owner);
    CHECK(P::Switches::From("x", nullptr, nullptr, nullptr).mode == P::Switches::Mode::owner);
    CHECK(d.hide_link);
    CHECK(d.actor.empty());
    CHECK_FALSE(d.debug);
    CHECK(P::Switches::From("0", nullptr, nullptr, nullptr).mode == P::Switches::Mode::off);
    CHECK(P::Switches::From("off", nullptr, nullptr, nullptr).mode == P::Switches::Mode::off);
    CHECK(P::Switches::From("1", nullptr, nullptr, nullptr).mode == P::Switches::Mode::owner);
    CHECK(P::Switches::From("always", nullptr, nullptr, nullptr).mode == P::Switches::Mode::always);
    const P::Switches o = P::Switches::From(nullptr, "1", "CoopPouchSaria_Child", "1");
    CHECK_FALSE(o.hide_link);
    CHECK(o.actor == "CoopPouchSaria_Child");
    CHECK(o.debug);
}

TEST_CASE("pause saria: the preview's names and age") {
    CHECK(P::PreviewAdult("PouchPlayer_Child") == false);
    CHECK(P::PreviewAdult("PouchPlayer_Adult") == true);
    CHECK_FALSE(P::PreviewAdult("Player_Child").has_value());
    CHECK_FALSE(P::PreviewAdult("").has_value());
}

TEST_CASE("pause saria: the owner is the seat whose plus opened the menu") {
    P::Owner o;
    Pads pads{};
    CHECK(o.Step(false, 100, pads, -1) == -1);
    pads[0] = P::kPlus;   // player 2 presses plus
    CHECK(o.Step(false, 200, pads, -1) == -1);
    pads[0] = 0;
    CHECK(o.Step(true, 600, pads, -1) == 1);   // the pause is seen open: player 2's
    pads[0] = P::kPlus;                        // (pressed again while open: still player 2's)
    CHECK(o.Step(true, 700, pads, 0) == 1);
    pads[0] = 0;
    CHECK(o.Step(false, 800, pads, -1) == -1);
    // No seat pressed plus: player 1's, or the pad router's lock when it has one.
    CHECK(o.Step(true, 900, pads, -1) == 0);
    CHECK(o.Step(false, 1000, pads, -1) == -1);
    CHECK(o.Step(true, 1100, pads, 2) == 2);
}

TEST_CASE("pause saria: an old plus press, or one already used, opens nothing") {
    P::Owner o;
    Pads pads{};
    pads[0] = P::kPlus;
    o.Step(false, 100, pads, -1);
    pads[0] = 0;
    CHECK(o.Step(true, 100 + P::kOpenWindowMs + 1, pads, -1) == 0);   // too long ago
    CHECK(o.Step(false, 5000, pads, -1) == -1);
    pads[0] = P::kPlus;
    o.Step(false, 5100, pads, -1);
    CHECK(o.Step(true, 5200, pads, -1) == 1);
    CHECK(o.Step(false, 5300, pads, -1) == -1);   // (plus held down: no new press)
    CHECK(o.Step(true, 5400, pads, -1) == 0);     // the next menu is not player 2's by that press
}

TEST_CASE("pause saria: the latest plus wins when two seats pressed") {
    P::Owner o;
    Pads pads{};
    pads[0] = P::kPlus;
    o.Step(false, 100, pads, -1);
    pads[1] = P::kPlus;
    o.Step(false, 200, pads, -1);
    CHECK(o.Step(true, 300, pads, -1) == 2);
}

TEST_CASE("pause saria: player 2's pause shows her pouch actor on the preview, for the save's age") {
    P::Planner p(On());
    const auto dress = Dresser();
    P::In in = Paused(1);
    in.preview_name = "PouchPlayer_Adult";   // (as read on a kid save in M12a: the name does not decide)
    in.gear[3] = std::string("Armor_Adult_Goron");
    auto t = p.Plan(in, dress);
    REQUIRE(t.has_value());
    CHECK(t->number == P::kNumber);
    CHECK(t->show == Show::show);
    CHECK(t->source == kPreview);
    CHECK(t->child);
    CHECK(t->actor == "CoopPouchSaria_Child");
    CHECK(t->gear[3] == "");   // (a child's Goron tunic is an adult piece: dropped)
    CHECK(t->position[1] == doctest::Approx(0.3f));
    CHECK(p.Showing() == 1);
    in.preview_name = "PouchPlayer_Child";
    in.adult = true;   // (an adult save)
    t = p.Plan(in, dress);
    REQUIRE(t.has_value());
    CHECK_FALSE(t->child);
    CHECK(t->actor == "CoopPouchSaria_Adult");   // (undressed: her pouch actors have no outfit copies)
}

TEST_CASE("pause saria: the puppet way is dressed for the save's age") {
    P::Switches sw;
    sw = On();
    sw.actor = std::string(P::kPuppet);
    P::Planner p(sw);
    const auto dress = Dresser();
    P::In in = Paused(1);
    in.gear[3] = std::string("Armor_Adult_Goron");
    auto t = p.Plan(in, dress);
    REQUIRE(t.has_value());
    CHECK(t->child);
    CHECK(t->actor == "CoopSaria_Child");
    in.preview_name = "PouchPlayer_Child";
    in.adult = true;
    t = p.Plan(in, dress);
    REQUIRE(t.has_value());
    CHECK_FALSE(t->child);
    CHECK(t->actor == "CoopSaria_Adult_Goron");
}

TEST_CASE("pause saria: her actor by the switch and the age") {
    P::Switches sw;
    sw = On();
    CHECK(P::Planner::ActorFor(sw, false) == "CoopPouchSaria_Child");
    CHECK(P::Planner::ActorFor(sw, true) == "CoopPouchSaria_Adult");
    sw.actor = "puppet";
    CHECK(P::Planner::ActorFor(sw, true) == "CoopSaria_Child");   // (DressSaria makes it the adult's)
    sw.actor = "CoopSaria_Child_Plain";
    CHECK(P::Planner::ActorFor(sw, true) == "CoopSaria_Child_Plain");
}

TEST_CASE("pause saria: an older pack without her actor makes nothing, the close-up stays Link") {
    P::Planner p(On());
    P::In in = Paused(1);
    in.actor_ok = false;
    CHECK_FALSE(p.Plan(in, Dresser()).has_value());
    CHECK(p.Showing() == 0);
}

TEST_CASE("pause saria: her pack actor is looked for in each mod folder") {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "coop_pause_saria_pack_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "other" / "romfs", ec);
    fs::create_directories(root / "coop-puppet" / "romfs" / "Pack" / "Actor", ec);
    std::ofstream(root / "coop-puppet" / "romfs" / "Pack" / "Actor" / "CoopPouchSaria_Child.pack.zs") << "x";
    CHECK(P::PackHasActor(root.string(), "CoopPouchSaria_Child"));
    CHECK_FALSE(P::PackHasActor(root.string(), "CoopPouchSaria_Adult"));
    CHECK_FALSE(P::PackHasActor(root.string(), ""));
    CHECK_FALSE(P::PackHasActor(root.string(), "../coop-puppet/romfs/Pack/Actor/CoopPouchSaria_Child"));
    CHECK_FALSE(P::PackHasActor((root / "missing").string(), "CoopPouchSaria_Child"));
    fs::remove_all(root, ec);
}

TEST_CASE("pause saria: the park and follow switches") {
    CHECK(P::Switches::From(nullptr, nullptr, nullptr, nullptr).park_by_mask);
    CHECK(P::Switches::From(nullptr, nullptr, nullptr, nullptr, "mask").park_by_mask);
    CHECK_FALSE(P::Switches::From(nullptr, nullptr, nullptr, nullptr, "drop").park_by_mask);
    CHECK(P::Switches::From(nullptr, nullptr, nullptr, nullptr, "show").wait_unhidden);
    CHECK_FALSE(P::Switches::From(nullptr, nullptr, nullptr, nullptr, "mask").wait_unhidden);
    CHECK(P::Switches{}.follow_matrix);
}

TEST_CASE("pause saria: by default she waits on the close-up's place, shown, with no source") {
    P::Planner p(On());
    const auto dress = Dresser();
    P::In closed = Paused(1);
    closed.menu_open = false;
    auto t = p.Plan(closed, dress);
    REQUIRE(t.has_value());
    CHECK(t->show == Show::show);   // (not parked down: the cave hides her model by its mask)
    CHECK(t->source == 0);
    CHECK(t->position[1] == doctest::Approx(0.3f));
    CHECK(p.Showing() == 0);
    t = p.Plan(Paused(1), dress);
    REQUIRE(t.has_value());
    CHECK(t->source == kPreview);
    CHECK(p.Showing() == 1);
}

TEST_CASE("pause saria: player 1's pause, a closed menu and a Link seat keep her parked") {
    P::Switches drop;
    drop = On();
    drop.park_by_mask = false;
    P::Planner p(drop);
    const auto dress = Dresser();
    auto t = p.Plan(Paused(0), dress);
    REQUIRE(t.has_value());
    CHECK(t->show == Show::hide);
    CHECK(t->source == 0);
    CHECK(p.Showing() == 0);
    P::In closed = Paused(1);
    closed.menu_open = false;
    t = p.Plan(closed, dress);
    REQUIRE(t.has_value());
    CHECK(t->show == Show::hide);   // (made ahead, parked: nothing is made while the world is frozen)
    P::In link = Paused(1);
    link.saria[0] = false;
    link.now_ms = 1500;
    t = p.Plan(link, dress);
    REQUIRE(t.has_value());
    CHECK(t->show == Show::hide);   // (kept parked a moment, then dropped)
    link.now_ms = 1500 + P::Planner::kKeepMs + 1;
    CHECK_FALSE(p.Plan(link, dress).has_value());
}

TEST_CASE("pause saria: always mode shows her in any pause, the off switch never") {
    const auto dress = Dresser();
    P::Switches always;
    always = On();
    always.mode = P::Switches::Mode::always;
    P::Planner a(always);
    auto t = a.Plan(Paused(0), dress);
    REQUIRE(t.has_value());
    CHECK(t->show == Show::show);
    CHECK(a.Showing() == 1);
    P::Switches off;
    off = On();
    off.mode = P::Switches::Mode::off;
    P::Planner o(off);
    CHECK_FALSE(o.Plan(Paused(1), dress).has_value());
}

TEST_CASE("pause saria: no Saria seat makes no puppet, no preview yet makes her parked early") {
    const auto dress = Dresser();
    P::Planner p(On());
    P::In in = Paused(1);
    in.saria[0] = false;
    CHECK_FALSE(p.Plan(in, dress).has_value());
    P::Switches drop;
    drop = On();
    drop.park_by_mask = false;
    P::Planner q(drop);
    P::In none = Paused(1);
    none.menu_open = false;
    none.preview = 0;
    none.position.reset();
    {   // (in play, before the close-up is ever seen: made now, parked at the scene's origin, never shown)
        const auto early = q.Plan(none, dress);
        REQUIRE(early.has_value());
        CHECK(early->show == Show::hide);
        CHECK(early->source == 0);
        CHECK(early->position[1] == doctest::Approx(0.0f));
        CHECK(early->actor == "CoopPouchSaria_Child");
    }
    none.menu_open = true;
    CHECK(q.Plan(none, dress)->show == Show::hide);   // (a menu with no close-up found: still parked)
    // A preview seen once, then gone (a scene load): parked where it was, never shown with no source.
    CHECK(q.Plan(Paused(1), dress)->show == Show::show);
    const auto t = q.Plan(none, dress);
    REQUIRE(t.has_value());
    CHECK(t->show == Show::hide);
    CHECK(t->source == 0);
}

TEST_CASE("pause saria: an actor switch is used as given, undressed") {
    P::Switches sw;
    sw = On();
    sw.actor = "CoopPouchSaria_Child";
    P::Planner p(sw);
    P::In in = Paused(1);
    in.preview_name = "PouchPlayer_Adult";
    const auto t = p.Plan(in, Dresser());
    REQUIRE(t.has_value());
    CHECK(t->actor == "CoopPouchSaria_Child");
}

TEST_CASE("pause saria: the preview is found in the actor list, other actors are passed") {
    Memory m;
    const std::uint64_t base = 0x1000000, manager = 0x2000000, lists = 0x3000000;
    const std::uint64_t head = lists + P::walk::kHead;
    m.Put<std::uint64_t>(base + P::walk::kManagerPtr, manager);
    m.Put<std::uint64_t>(manager + P::walk::kLists, lists);
    const std::uint64_t link = 0x400000, other = 0x500000;
    Actor(m, link, "Player_Child");
    Actor(m, other, "Obj_Sign");
    Actor(m, kPreview, "PouchPlayer_Adult");
    // head -> link -> (a non-actor node) -> other -> preview -> head
    const std::uint64_t stray = 0x600000;
    m.Put<std::uint64_t>(head, link + P::walk::kNode);
    m.Put<std::uint64_t>(link + P::walk::kNode, stray);
    m.Put<std::uint64_t>(link + P::walk::kNode + P::walk::kOwner, link);
    m.Put<std::uint64_t>(stray, other + P::walk::kNode);
    m.Put<std::uint64_t>(stray + P::walk::kOwner, 0x12345);
    m.Put<std::uint64_t>(other + P::walk::kNode, kPreview + P::walk::kNode);
    m.Put<std::uint64_t>(other + P::walk::kNode + P::walk::kOwner, other);
    m.Put<std::uint64_t>(kPreview + P::walk::kNode, head);
    m.Put<std::uint64_t>(kPreview + P::walk::kNode + P::walk::kOwner, kPreview);
    std::string name;
    CHECK(P::FindPreview(m.Reader(), base, &name) == kPreview);
    CHECK(name == "PouchPlayer_Adult");
    CHECK(P::IsPreview(m.Reader(), kPreview));
    CHECK_FALSE(P::IsPreview(m.Reader(), link));
    // Asleep (no menu shows it, state 6): found while in play, not present, a preview again when asked so.
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, P::kStateAsleep);
    CHECK(P::FindPreview(m.Reader(), base) == kPreview);
    CHECK_FALSE(P::IsPreview(m.Reader(), kPreview));
    CHECK(P::IsPreview(m.Reader(), kPreview, nullptr, true));
    // Gone (deleted): not a preview any more, and not found.
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, 7);
    CHECK_FALSE(P::IsPreview(m.Reader(), kPreview, nullptr, true));
    CHECK_FALSE(P::IsPreview(m.Reader(), kPreview));
    CHECK(P::FindPreview(m.Reader(), base) == 0);
    CHECK(P::FindPreview(m.Reader(), 0) == 0);
}

TEST_CASE("pause saria: a list that never comes back to its head is walked a bounded number of steps") {
    Memory m;
    const std::uint64_t base = 0x1000000, manager = 0x2000000, lists = 0x3000000, loop = 0x700000;
    m.Put<std::uint64_t>(base + P::walk::kManagerPtr, manager);
    m.Put<std::uint64_t>(manager + P::walk::kLists, lists);
    m.Put<std::uint64_t>(lists + P::walk::kHead, loop);
    m.Put<std::uint64_t>(loop, loop);   // (points at itself)
    m.Put<std::uint64_t>(loop + P::walk::kOwner, 0);
    CHECK(P::FindPreview(m.Reader(), base) == 0);
}

TEST_CASE("pause saria: the cave hides the preview's Link and its pieces while she shows, and draws them again") {
    P::ResetCave();
    Memory m;
    Actor(m, kPreview, "PouchPlayer_Child");
    Piece(m, kPreview, 0, 0x800000, "Weapon_Sword_Kokiri");
    m.Put<std::uint8_t>(kPreview + 0x600 + S::hide::kMask, 0x04);   // (a game reason already set)
    std::vector<std::string> lines;
    const auto log = [&lines](const std::string& l) { lines.push_back(l); };
    S::Driven d{P::kNumber, kPreview, kPuppet, kBlock, true, true};
    P::Switches sw;
    sw = On();
    P::CaveFrame(m, {d}, 1000, log, sw);
    CHECK(Mask(m, kPreview) == 0x84);
    CHECK(Mask(m, 0x800000) == 0x80);
    REQUIRE_FALSE(lines.empty());
    // Parked (her player's pause closed): drawn again, the game's own reason kept.
    d.shown = false;
    P::CaveFrame(m, {d}, 1100, log, sw);
    CHECK(Mask(m, kPreview) == 0x04);
    CHECK(Mask(m, 0x800000) == 0x00);
    // Shown again, then her entry gone: drawn again.
    d.shown = true;
    P::CaveFrame(m, {d}, 1200, log, sw);
    CHECK(Mask(m, kPreview) == 0x84);
    P::CaveFrame(m, {}, 1300, log, sw);
    CHECK(Mask(m, kPreview) == 0x04);
}

TEST_CASE("pause saria: the cave leaves the Link with SHOW_LINK, while she is not live, and on another number") {
    P::ResetCave();
    Memory m;
    Actor(m, kPreview, "PouchPlayer_Child");
    P::Switches show;
    show = On();
    show.hide_link = false;
    P::CaveFrame(m, {S::Driven{P::kNumber, kPreview, kPuppet, kBlock, true, true}}, 1000, {}, show);
    CHECK(Mask(m, kPreview) == 0x00);
    P::Switches sw;
    sw = On();
    P::CaveFrame(m, {S::Driven{P::kNumber, kPreview, 0, kBlock, false, false}}, 1100, {}, sw);
    CHECK(Mask(m, kPreview) == 0x00);
    P::CaveFrame(m, {S::Driven{S::NumberFor(1), kPreview, kPuppet, kBlock, true, true}}, 1200, {}, sw);
    CHECK(Mask(m, kPreview) == 0x00);
}

TEST_CASE("pause saria: a preview the game deleted is never written, nor an actor that is not a preview") {
    P::ResetCave();
    Memory m;
    Actor(m, kPreview, "PouchPlayer_Child");
    P::Switches sw;
    sw = On();
    P::CaveFrame(m, {S::Driven{P::kNumber, kPreview, kPuppet, kBlock, true, true}}, 1000, {}, sw);
    REQUIRE(Mask(m, kPreview) == 0x80);
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, 7);   // (being deleted)
    const int writes = m.writes;
    P::CaveFrame(m, {}, 1100, {}, sw);
    CHECK(m.writes == writes);
    Memory n;
    Actor(n, kPreview, "Player_Child");   // (a source that is not the close-up's preview)
    P::CaveFrame(n, {S::Driven{P::kNumber, kPreview, kPuppet, kBlock, true, true}}, 1200, {}, sw);
    CHECK(Mask(n, kPreview) == 0x00);
}

TEST_CASE("pause saria: a preview put to sleep as the menu closes gets its Link drawn again") {
    P::ResetCave();
    Memory m;
    Actor(m, kPreview, "PouchPlayer_Child");
    S::Driven d{P::kNumber, kPreview, kPuppet, kBlock, true, true};
    P::Switches sw;
    sw = On();
    P::CaveFrame(m, {d}, 1000, {}, sw);
    REQUIRE(Mask(m, kPreview) == 0x80);
    // The menu closed: the game put the preview to sleep before this frame saw her parked (M12a, PS2: P1's next close-up
    // was empty, our bit still on its Link).
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, P::kStateAsleep);
    d.shown = false;
    P::CaveFrame(m, {d}, 1100, {}, sw);
    CHECK(Mask(m, kPreview) == 0x00);
    // Woken for the next pause, shown again: hidden again only while present.
    d.shown = true;
    P::CaveFrame(m, {d}, 1200, {}, sw);
    CHECK(Mask(m, kPreview) == 0x00);
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, CoopPuppet::addr::kStatePresent);
    P::CaveFrame(m, {d}, 1300, {}, sw);
    CHECK(Mask(m, kPreview) == 0x80);
}

TEST_CASE("pause saria: the cave hides her model while she waits and puts the close-up's matrix on hers while she shows") {
    P::ResetCave();
    Memory m;
    Actor(m, kPreview, "PouchPlayer_Child");
    Actor(m, kPuppet, "CoopPouchSaria_Child");
    float theirs[12] = {0.77f, 0, -0.64f, 0.08f, 0, 1, 0, -0.2f, 0.64f, 0, 0.77f, 0.02f};
    for (int i = 0; i < 12; ++i) {
        m.Put<float>(kPreview + 0x600 + P::kModelMatrix + 4 * i, theirs[i]);
        m.Put<float>(kPuppet + 0x600 + P::kModelMatrix + 4 * i, 0.0f);
    }
    P::Switches sw;
    sw = On();
    // Waiting (no source): her model hidden, the close-up's Link drawn, her matrix untouched.
    P::CaveFrame(m, {S::Driven{P::kNumber, 0, kPuppet, kBlock, true, true}}, 1000, {}, sw);
    CHECK(Mask(m, kPuppet) == 0x80);
    CHECK(Mask(m, kPreview) == 0x00);
    CHECK(m.Get<float>(kPuppet + 0x600 + P::kModelMatrix + 12) == doctest::Approx(0.0f));
    // Her player's pause: she shows on the close-up's matrix, its Link hidden.
    P::CaveFrame(m, {S::Driven{P::kNumber, kPreview, kPuppet, kBlock, true, true}}, 1100, {}, sw);
    CHECK(Mask(m, kPuppet) == 0x00);
    CHECK(Mask(m, kPreview) == 0x80);
    for (int i = 0; i < 12; ++i) CHECK(m.Get<float>(kPuppet + 0x600 + P::kModelMatrix + 4 * i) == doctest::Approx(theirs[i]));
    // Closed again: hidden again, the Link drawn again.
    P::CaveFrame(m, {S::Driven{P::kNumber, 0, kPuppet, kBlock, true, true}}, 1200, {}, sw);
    CHECK(Mask(m, kPuppet) == 0x80);
    CHECK(Mask(m, kPreview) == 0x00);
    // PARK=drop and FOLLOW=0: her mask and matrix are left alone.
    P::ResetCave();
    P::Switches old;
    old = On();
    old.park_by_mask = false;
    old.follow_matrix = false;
    m.Put<std::uint8_t>(kPuppet + 0x600 + S::hide::kMask, 0);
    m.Put<float>(kPuppet + 0x600 + P::kModelMatrix + 12, 5.0f);
    P::CaveFrame(m, {S::Driven{P::kNumber, kPreview, kPuppet, kBlock, true, true}}, 1300, {}, old);
    CHECK(Mask(m, kPuppet) == 0x00);
    CHECK(m.Get<float>(kPuppet + 0x600 + P::kModelMatrix + 12) == doctest::Approx(5.0f));
}

TEST_CASE("pause saria: her pouch actor is made in the game's close-up form unless switched") {
    using Form = CoopPuppet::Target::Form;
    CHECK(P::Switches::FormFrom(nullptr) == Form::menu);
    CHECK(P::Switches::FormFrom("menu") == Form::menu);
    CHECK(P::Switches::FormFrom("menu98") == Form::menu98);
    CHECK(P::Switches::FormFrom("director") == Form::director);
    CHECK(P::Switches::FormFrom("junk") == Form::menu);
    const auto dress = Dresser();
    {
        P::Planner p(On());
        const auto t = p.Plan(Paused(1), dress);
        REQUIRE(t.has_value());
        CHECK(t->form == Form::menu);
    }
    {
        P::Switches sw = On();
        sw.form = Form::director;
        P::Planner p(sw);
        const auto t = p.Plan(Paused(1), dress);
        REQUIRE(t.has_value());
        CHECK(t->form == Form::director);
    }
    {
        P::Switches sw = On();
        sw.actor = std::string(P::kPuppet);   // (the puppet way is a world puppet: made as every puppet)
        P::Planner p(sw);
        const auto t = p.Plan(Paused(1), dress);
        REQUIRE(t.has_value());
        CHECK(t->form == Form::director);
    }
}

TEST_CASE("pause saria: the pouch manager is read through its owner") {
    Memory m;
    constexpr std::uint64_t base = 0x80000000, owner = 0x500000, manager = 0x600000;
    CHECK(P::PouchManager(m.Reader(), base) == 0u);
    m.Put<std::uint64_t>(base + P::pouch::kOwnerPtr, owner);
    CHECK(P::PouchManager(m.Reader(), base) == 0u);
    m.Put<std::uint64_t>(owner + P::pouch::kManager, manager);
    CHECK(P::PouchManager(m.Reader(), base) == manager);
    CHECK(P::PouchManager(m.Reader(), 0) == 0u);
}

TEST_CASE("pause saria: MAKE=pause makes her first in her player's pause, then keeps her") {
    const auto dress = Dresser();
    P::Switches sw = On();
    sw.make_in_pause = true;
    P::Planner p(sw);
    P::In play = Paused(1);
    play.menu_open = false;
    play.owner = -1;
    CHECK_FALSE(p.Plan(play, dress).has_value());   // (in play: not made)
    P::In p1 = Paused(0);
    CHECK_FALSE(p.Plan(p1, dress).has_value());     // (player 1's pause: not made)
    const auto t = p.Plan(Paused(1), dress);        // (her player's pause: made, shown)
    REQUIRE(t.has_value());
    CHECK(t->source == kPreview);
    CHECK(p.Plan(play, dress).has_value());          // (kept, waiting, from then on)
}

TEST_CASE("pause saria: the world-bit probe clears her model's bit from the N-th show and sets it back") {
    P::ResetCave();
    Memory m;
    Actor(m, kPreview, "PouchPlayer_Child");
    Actor(m, kPuppet, "CoopPouchSaria_Child");
    m.Put<std::uint32_t>(kPuppet + 0x600 + P::kModelFlags, 0x02600083u);
    m.Put<std::uint32_t>(kPreview + 0x600 + P::kModelFlags, 0x02600081u);
    P::Switches sw = On();
    sw.probe_from = 2;
    const auto show = [&](std::uint64_t t) { P::CaveFrame(m, {S::Driven{P::kNumber, kPreview, kPuppet, kBlock, true, true}}, t, {}, sw); };
    const auto wait = [&](std::uint64_t t) { P::CaveFrame(m, {S::Driven{P::kNumber, 0, kPuppet, kBlock, true, true}}, t, {}, sw); };
    show(1000);   // (show 1: no probe yet)
    CHECK(m.Get<std::uint32_t>(kPuppet + 0x600 + P::kModelFlags) == 0x02600083u);
    wait(1100);
    show(1200);   // (show 2: cleared)
    CHECK(m.Get<std::uint32_t>(kPuppet + 0x600 + P::kModelFlags) == 0x02600081u);
    show(1300);
    CHECK(m.Get<std::uint32_t>(kPuppet + 0x600 + P::kModelFlags) == 0x02600081u);
    wait(1400);   // (back)
    CHECK(m.Get<std::uint32_t>(kPuppet + 0x600 + P::kModelFlags) == 0x02600083u);
    CHECK(m.Get<std::uint32_t>(kPreview + 0x600 + P::kModelFlags) == 0x02600081u);
    P::ResetCave();
}

namespace {
// A pouch manager at `mgr` (owner pointer at main + kOwnerPtr) whose close-up link holds `actor` through slot `slot`.
void Manager(Memory& m, std::uint64_t base, std::uint64_t owner, std::uint64_t mgr) {
    m.Put<std::uint64_t>(base + P::pouch::kOwnerPtr, owner);
    m.Put<std::uint64_t>(owner + P::pouch::kManager, mgr);
    m.Map(mgr, 0x400);
}
void Slot(Memory& m, std::uint64_t slot, std::uint64_t actor, std::uint32_t id) {
    m.Put<std::uint64_t>(slot + P::manager::kSlotActor, actor);
    m.Put<std::uint32_t>(slot + P::manager::kSlotId, id);
}
P::Link LinkOf(Memory& m, std::uint64_t mgr) {
    P::Link l;
    l.slot = m.Get<std::uint64_t>(mgr + P::manager::kLinkSlot);
    l.id = m.Get<std::uint64_t>(mgr + P::manager::kLinkId);
    return l;
}
}  // namespace

TEST_CASE("pause saria: manager way, her ActorParam path and the close-up link") {
    CHECK(P::ActorParamPath("CoopPouchSaria_Child") == "Work/Actor/CoopPouchSaria_Child.engine__actor__ActorParam.gyml");
    Memory m;
    constexpr std::uint64_t mgr = 0x700000, slot = 0x710000;
    m.Map(mgr, 0x400);
    Actor(m, kPreview, "PouchPlayer_Child");
    Slot(m, slot, kPreview, 0x1bd);
    P::Link l;
    l.slot = slot;
    l.id = 0x1bd;
    CHECK(P::WriteLink(m, mgr, l));
    CHECK(*P::ReadLink(m, mgr) == l);
    CHECK(P::ActorOf(m, l) == kPreview);
    P::Link stale = l;
    stale.id = 0x1be;   // (the slot holds another actor now)
    CHECK(P::ActorOf(m, stale) == 0u);
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, 8);   // (deleted)
    CHECK(P::ActorOf(m, l) == 0u);
    CHECK_FALSE(P::Link{}.Valid());
}

TEST_CASE("pause saria: manager way, the manager makes her, then the link follows whose pause it is") {
    P::ResetManager();
    Memory m;
    constexpr std::uint64_t base = 0x80000000, owner = 0x500000, mgr = 0x600000, block = 0x800000;
    constexpr std::uint64_t slot0 = 0x710000, slot1 = 0x720000;
    Manager(m, base, owner, mgr);
    m.Map(block, P::manager::kBlockSize);
    Actor(m, kPreview, "PouchPlayer_Child");
    Actor(m, kPuppet, "CoopPouchSaria_Child");
    Slot(m, slot0, kPreview, 0x1bd);
    Slot(m, slot1, kPuppet, 0x2a0);
    P::Link link0{slot0, 0x1bd};
    P::WriteLink(m, mgr, link0);
    std::vector<std::string> log;
    const auto say = [&log](const std::string& l) { log.push_back(l); };
    P::Switches sw = On();
    // Off (no Saria seat): nothing asked, nothing read.
    CHECK_FALSE(P::NextCall(m, base, 100, say, sw).has_value());
    P::Wish w;
    w.on = true;
    P::Publish(w);
    // Her block from the game's malloc.
    auto c = P::NextCall(m, base, 200, say, sw);
    REQUIRE(c.has_value());
    CHECK(c->function == base + CoopPuppet::addr::kMalloc);
    CHECK_FALSE(P::NextCall(m, base, 210, say, sw).has_value());   // (waiting on it)
    P::CallDone(block);
    // The create: Link's link set aside, main+0xc18510(manager, &path, child).
    c = P::NextCall(m, base, 300, say, sw);
    REQUIRE(c.has_value());
    CHECK(c->function == base + P::manager::kCreate);
    CHECK(c->x[0] == mgr);
    CHECK(c->x[1] == block);
    CHECK(c->x[2] == 1);
    CHECK(m.Get<std::uint64_t>(block) == block + 0x10);
    std::array<char, 80> text{};
    m.Read(block + 0x10, text.data(), text.size() - 1);
    CHECK(std::string(text.data()) == "Work/Actor/CoopPouchSaria_Child.engine__actor__ActorParam.gyml");
    CHECK_FALSE(LinkOf(m, mgr).Valid());
    P::CallDone(0);
    CHECK_FALSE(P::NextCall(m, base, 400, say, sw).has_value());
    // The manager has made her (its link holds her): Link's link goes back while no menu is open.
    P::WriteLink(m, mgr, P::Link{slot1, 0x2a0});
    CHECK_FALSE(P::NextCall(m, base, 500, say, sw).has_value());
    CHECK_FALSE(P::NextCall(m, base, 600, say, sw).has_value());
    CHECK(LinkOf(m, mgr) == link0);
    // Her player pressed plus: hers before the menu opens.
    w.hers = true;
    P::Publish(w);
    P::NextCall(m, base, 700, say, sw);
    CHECK(LinkOf(m, mgr) == (P::Link{slot1, 0x2a0}));
    // Open: never touched; closed and not hers: Link's again after the settle time.
    w.menu = true;
    w.hers = false;
    P::Publish(w);
    P::NextCall(m, base, 800, say, sw);
    CHECK(LinkOf(m, mgr) == (P::Link{slot1, 0x2a0}));
    w.menu = false;
    P::Publish(w);
    P::NextCall(m, base, 900, say, sw);
    CHECK(LinkOf(m, mgr) == (P::Link{slot1, 0x2a0}));
    P::NextCall(m, base, 800 + 400, say, sw);
    CHECK(LinkOf(m, mgr) == link0);
    // Her actor deleted: Link's stays, she is made again.
    m.Put<std::uint32_t>(kPuppet + CoopPuppet::addr::kActorState, 9);
    P::NextCall(m, base, 1300, say, sw);
    CHECK(LinkOf(m, mgr) == link0);
    P::ResetManager();
}

TEST_CASE("pause saria: manager way, a create the manager never takes gives Link's link back") {
    P::ResetManager();
    Memory m;
    constexpr std::uint64_t base = 0x80000000, owner = 0x500000, mgr = 0x600000, block = 0x800000, slot0 = 0x710000;
    Manager(m, base, owner, mgr);
    m.Map(block, P::manager::kBlockSize);
    Actor(m, kPreview, "PouchPlayer_Child");
    Slot(m, slot0, kPreview, 0x1bd);
    P::WriteLink(m, mgr, P::Link{slot0, 0x1bd});
    P::Switches sw = On();
    P::Wish w;
    w.on = true;
    P::Publish(w);
    REQUIRE(P::NextCall(m, base, 0, {}, sw).has_value());
    P::CallDone(block);
    REQUIRE(P::NextCall(m, base, 100, {}, sw).has_value());
    P::CallDone(0);
    CHECK_FALSE(LinkOf(m, mgr).Valid());
    P::NextCall(m, base, 100 + P::manager::kWaitMs + 1, {}, sw);
    CHECK(LinkOf(m, mgr) == (P::Link{slot0, 0x1bd}));
    P::ResetManager();
}

TEST_CASE("pause saria: manager way, her menu opened in the frame of the press: swapped while Link still sleeps, not after") {
    P::ResetManager();
    Memory m;
    constexpr std::uint64_t base = 0x80000000, owner = 0x500000, mgr = 0x600000, block = 0x800000;
    constexpr std::uint64_t slot0 = 0x710000, slot1 = 0x720000;
    Manager(m, base, owner, mgr);
    m.Map(block, P::manager::kBlockSize);
    Actor(m, kPreview, "PouchPlayer_Child");
    Actor(m, kPuppet, "CoopPouchSaria_Child");
    Slot(m, slot0, kPreview, 0x1bd);
    Slot(m, slot1, kPuppet, 0x2a0);
    const P::Link link0{slot0, 0x1bd}, hers{slot1, 0x2a0};
    P::WriteLink(m, mgr, link0);
    P::Switches sw = On();
    P::Wish w;
    w.on = true;
    P::Publish(w);
    REQUIRE(P::NextCall(m, base, 0, {}, sw).has_value());
    P::CallDone(block);
    REQUIRE(P::NextCall(m, base, 100, {}, sw).has_value());
    P::CallDone(0);
    P::WriteLink(m, mgr, hers);
    P::NextCall(m, base, 200, {}, sw);
    P::NextCall(m, base, 300, {}, sw);
    REQUIRE(LinkOf(m, mgr) == link0);
    // Open at once, Link still asleep: hers.
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, P::kStateAsleep);
    w.menu = true;
    w.hers = true;
    P::Publish(w);
    P::NextCall(m, base, 400, {}, sw);
    CHECK(LinkOf(m, mgr) == hers);
    // Closed, P1's menu opens with Link... but the manager already woke Saria: left alone (she shows; not empty).
    P::WriteLink(m, mgr, link0);
    m.Put<std::uint32_t>(kPreview + CoopPuppet::addr::kActorState, 4);
    P::NextCall(m, base, 500, {}, sw);
    CHECK(LinkOf(m, mgr) == link0);   // (Link awake: too late, not swapped)
    P::ResetManager();
}

// --- Her outfits for the equipped tunic (coop_pause_tunic.h) ----------------------------------------------------------

namespace {
namespace T = CoopPauseTunic;

// A pouch manager with Link's adult close-up asleep in its link, and her three outfits' actors ready to be "made":
// the test plays the game (it puts the next actor's link in place after each create call).
struct Outfits {
    static constexpr std::uint64_t base = 0x80000000, owner = 0x500000, mgr = 0x600000, block = 0x800000;
    static constexpr std::uint64_t kLinkActor = 0x100000;
    static constexpr std::array<std::uint64_t, 3> kActors{0x200000, 0x210000, 0x220000};
    static constexpr std::array<std::uint64_t, 3> kSlots{0x720000, 0x730000, 0x740000};
    static constexpr std::array<std::uint32_t, 3> kIds{0x2a0, 0x2a1, 0x2a2};
    Memory m;
    P::Link link0{0x710000, 0x1bd};
    std::array<P::Link, 3> var;
    std::vector<std::string> log;
    P::Switches sw = On();
    P::Wish w;
    std::uint64_t ms = 0;

    Outfits() {
        P::ResetManager();
        Manager(m, base, owner, mgr);
        m.Map(block, P::manager::kBlockSize);
        Actor(m, kLinkActor, "PouchPlayer_Adult");
        m.Put<std::uint32_t>(kLinkActor + CoopPuppet::addr::kActorState, P::kStateAsleep);
        Slot(m, link0.slot, kLinkActor, 0x1bd);
        const std::array<const char*, 3> names{"CoopPouchSaria_Adult", "CoopPouchSaria_Adult_Goron", "CoopPouchSaria_Adult_Zora"};
        for (std::size_t i = 0; i < 3; ++i) {
            Actor(m, kActors[i], names[i]);
            m.Put<std::uint32_t>(kActors[i] + CoopPuppet::addr::kActorState, P::kStateAsleep);
            m.Put<std::uint32_t>(kActors[i] + T::addr::kMenuFlags, 0x21);
            Slot(m, kSlots[i], kActors[i], kIds[i]);
            var[i] = P::Link{kSlots[i], kIds[i]};
        }
        P::WriteLink(m, mgr, link0);
        w.on = true;
        w.adult = true;
        w.pack = 0b110;
        P::Publish(w);
    }
    ~Outfits() { P::ResetManager(); }
    std::optional<CoopPuppet::Call> Step(std::uint64_t by = 100) {
        ms += by;
        return P::NextCall(m, base, ms, [this](const std::string& l) { log.push_back(l); }, sw);
    }
    std::string Path() {
        std::array<char, 100> text{};
        m.Read(block + 0x10, text.data(), text.size() - 1);
        return text.data();
    }
    // The block, then every create the manager asks for, each "made" by putting that actor's link in place; the
    // actors' paths in the order asked.
    std::vector<std::string> MakeAll(int most = 3) {
        std::vector<std::string> made;
        auto c = Step();
        REQUIRE(c.has_value());
        REQUIRE(c->function == base + CoopPuppet::addr::kMalloc);
        P::CallDone(block);
        for (int i = 0; i < 40 && static_cast<int>(made.size()) < most; ++i) {
            c = Step();
            if (!c) continue;
            REQUIRE(c->function == base + P::manager::kCreate);
            CHECK(c->x[0] == mgr);
            CHECK(c->x[2] == 0);   // (an adult)
            CHECK_FALSE(Now().Valid());
            made.push_back(Path());
            P::CallDone(0);
            P::WriteLink(m, mgr, var[made.size() - 1]);
        }
        if (most >= 3)
            for (int i = 0; i < 6; ++i) CHECK_FALSE(Step().has_value());   // (Link's link back, nothing more asked)
        return made;
    }
    P::Link Now() { return LinkOf(m, mgr); }
    void Tunic(T::Tunic t) {
        w.tunic = t;
        P::Publish(w);
    }
    // Her player's plus, then the menu open in the same frame (round PD4).
    void OpenHers() {
        w.hers = true;
        w.menu = true;
        P::Publish(w);
    }
    void Close() {
        w.hers = false;
        w.menu = false;
        P::Publish(w);
    }
    void State(std::uint64_t actor, std::uint32_t state) { m.Put<std::uint32_t>(actor + CoopPuppet::addr::kActorState, state); }
    std::uint32_t Flags(std::size_t i) { return m.Get<std::uint32_t>(kActors[i] + T::addr::kMenuFlags); }
    bool Said(std::string_view text) const {
        for (const std::string& l : log)
            if (l.find(text) != std::string::npos) return true;
        return false;
    }
};
}  // namespace

TEST_CASE("pause saria: outfits, an adult's green, Goron and Zora close-ups are made one after the other in play") {
    Outfits o;
    const auto made = o.MakeAll();
    REQUIRE(made.size() == 3);
    CHECK(made[0] == "Work/Actor/CoopPouchSaria_Adult.engine__actor__ActorParam.gyml");
    CHECK(made[1] == "Work/Actor/CoopPouchSaria_Adult_Goron.engine__actor__ActorParam.gyml");
    CHECK(made[2] == "Work/Actor/CoopPouchSaria_Adult_Zora.engine__actor__ActorParam.gyml");
    CHECK(o.Now() == o.link0);
    CHECK(o.Said("the manager made her Goron outfit"));
    CHECK(o.Said("the manager made her Zora outfit"));
}

TEST_CASE("pause saria: outfits, a kid, the switch off and an older pack make her green close-up only") {
    {
        Outfits o;
        o.w.adult = false;
        o.w.pack = 0;
        P::Publish(o.w);
        // (a kid's create passes the child flag: MakeAll's adult check does not fit, so by hand)
        auto c = o.Step();
        REQUIRE(c.has_value());
        P::CallDone(o.block);
        c = o.Step();
        REQUIRE(c.has_value());
        CHECK(c->x[2] == 1);
        CHECK(o.Path() == "Work/Actor/CoopPouchSaria_Child.engine__actor__ActorParam.gyml");
        P::CallDone(0);
        P::WriteLink(o.m, o.mgr, o.var[0]);
        for (int i = 0; i < 8; ++i) CHECK_FALSE(o.Step().has_value());
        CHECK(o.Now() == o.link0);
    }
    {
        Outfits o;
        o.sw.tunic = T::Switches::From("0", nullptr);
        CHECK(o.MakeAll().size() == 1);
        // The Goron tunic equipped: her green one all the same.
        o.Tunic(T::Tunic::goron);
        o.OpenHers();
        o.Step();
        CHECK(o.Now() == o.var[0]);
    }
    {
        Outfits o;
        o.w.pack = 0b100;   // (no Goron actor in this pack)
        P::Publish(o.w);
        const auto made = o.MakeAll();
        REQUIRE(made.size() == 2);
        CHECK(made[1] == "Work/Actor/CoopPouchSaria_Adult_Zora.engine__actor__ActorParam.gyml");
        o.Tunic(T::Tunic::goron);
        o.OpenHers();
        o.Step();
        CHECK(o.Now() == o.var[0]);   // (her green one for it)
    }
}

TEST_CASE("pause saria: outfits, her pause opens on the equipped tunic's close-up, again after a change in play") {
    Outfits o;
    REQUIRE(o.MakeAll().size() == 3);
    o.Tunic(T::Tunic::zora);
    CHECK_FALSE(o.Step().has_value());
    CHECK(o.Now() == o.link0);   // (in play: Link's)
    CHECK(o.Said("her outfit: Zora"));
    o.OpenHers();
    CHECK_FALSE(o.Step().has_value());   // (the link alone: everything still sleeps, the manager wakes what it holds)
    CHECK(o.Now() == o.var[2]);
    CHECK(o.Said("close-up link -> Saria (Zora)"));
    o.Close();
    o.Step(100);
    o.Step(400);
    CHECK(o.Now() == o.link0);
    // Player 1's pause: Link's, whatever is equipped.
    o.Tunic(T::Tunic::goron);
    o.w.menu = true;
    P::Publish(o.w);
    CHECK_FALSE(o.Step().has_value());
    CHECK(o.Now() == o.link0);
    o.Close();
    o.Step(400);
    o.OpenHers();
    o.Step();
    CHECK(o.Now() == o.var[1]);
    o.Close();
    o.Step(100);
    o.Step(400);
    o.Tunic(T::Tunic::kokiri);
    o.OpenHers();
    o.Step();
    CHECK(o.Now() == o.var[0]);
}

TEST_CASE("pause saria: outfits, Equip with A in her open menu shows the new outfit and puts the old one to sleep") {
    Outfits o;
    REQUIRE(o.MakeAll().size() == 3);
    o.OpenHers();
    o.Step();
    REQUIRE(o.Now() == o.var[0]);
    o.State(Outfits::kActors[0], 4);   // (the manager woke her green one)
    CHECK_FALSE(o.Step().has_value());
    // A on the Goron tunic: the flag changes while the menu is open.
    o.Tunic(T::Tunic::goron);
    auto c = o.Step();
    REQUIRE(c.has_value());
    CHECK(c->function == Outfits::base + T::addr::kShow);
    CHECK(c->x[0] == Outfits::mgr);
    CHECK(c->x[1] == 0);
    CHECK(o.Now() == o.var[1]);
    CHECK(o.Flags(1) == (0x21u | T::addr::kMenuShown));   // (the bit the game sets before it shows a menu actor)
    CHECK(o.Flags(0) == 0x21u);
    CHECK_FALSE(o.Step(0).has_value());   // (the cave asks again in the same frame: one call a frame)
    P::CallDone(0);
    o.State(Outfits::kActors[1], 4);   // (the game woke it)
    o.m.Put<std::uint32_t>(Outfits::kActors[0] + T::addr::kMenuFlags, 0x21u | T::addr::kMenuShown);
    c = o.Step();
    REQUIRE(c.has_value());
    CHECK(c->function == Outfits::base + T::addr::kSleep);
    CHECK(c->x[0] == Outfits::kActors[0]);
    CHECK(c->x[1] == 0);
    CHECK(o.Flags(0) == 0x21u);   // (cleared, as the game does before it puts one to sleep)
    P::CallDone(1);
    o.State(Outfits::kActors[0], P::kStateAsleep);
    CHECK_FALSE(o.Step().has_value());
    CHECK(o.Now() == o.var[1]);
    // And on to the Zora tunic, then back to the Kokiri one.
    o.Tunic(T::Tunic::zora);
    c = o.Step();
    REQUIRE(c.has_value());
    CHECK(c->function == Outfits::base + T::addr::kShow);
    CHECK(o.Now() == o.var[2]);
    P::CallDone(0);
    o.State(Outfits::kActors[2], 4);
    c = o.Step();
    REQUIRE(c.has_value());
    CHECK(c->function == Outfits::base + T::addr::kSleep);
    CHECK(c->x[0] == Outfits::kActors[1]);
    P::CallDone(1);
    o.State(Outfits::kActors[1], P::kStateAsleep);
    // Closed: Link's link back after the settle time, no more calls.
    o.State(Outfits::kActors[2], P::kStateAsleep);
    o.Close();
    CHECK_FALSE(o.Step(100).has_value());
    CHECK_FALSE(o.Step(400).has_value());
    CHECK(o.Now() == o.link0);
}

TEST_CASE("pause saria: outfits, the menu closed between the two calls: the old outfit is still put to sleep") {
    Outfits o;
    REQUIRE(o.MakeAll().size() == 3);
    o.OpenHers();
    o.Step();
    o.State(Outfits::kActors[0], 4);
    o.Tunic(T::Tunic::zora);
    auto c = o.Step();
    REQUIRE(c.has_value());
    REQUIRE(c->function == Outfits::base + T::addr::kShow);
    P::CallDone(0);
    o.Close();   // (B at once; the game puts the link's actor to sleep, not the old one)
    c = o.Step(10);
    REQUIRE(c.has_value());
    CHECK(c->function == Outfits::base + T::addr::kSleep);
    CHECK(c->x[0] == Outfits::kActors[0]);
    P::CallDone(1);
    // An old one that is asleep already (or gone) gets no call.
    Outfits p;
    REQUIRE(p.MakeAll().size() == 3);
    p.OpenHers();
    p.Step();
    p.State(Outfits::kActors[0], 4);
    p.Tunic(T::Tunic::goron);
    REQUIRE(p.Step().has_value());
    P::CallDone(0);
    p.State(Outfits::kActors[0], P::kStateAsleep);
    CHECK_FALSE(p.Step().has_value());
    CHECK_FALSE(p.Step().has_value());
}

TEST_CASE("pause saria: outfits, live off or a page without the figure: no call, the link at most") {
    {
        Outfits o;
        o.sw.tunic = T::Switches::From(nullptr, "0");
        REQUIRE(o.MakeAll().size() == 3);
        o.OpenHers();
        o.Step();
        o.State(Outfits::kActors[0], 4);
        o.Tunic(T::Tunic::goron);
        CHECK_FALSE(o.Step().has_value());
        CHECK(o.Now() == o.var[0]);   // (awake: left as it is for this menu)
        CHECK(o.Flags(1) == 0x21u);
        o.State(Outfits::kActors[0], P::kStateAsleep);
        o.Close();
        o.Step(100);
        o.Step(400);
        o.OpenHers();
        o.Step();
        CHECK(o.Now() == o.var[1]);   // (the next pause: the Goron outfit)
    }
    {
        Outfits o;
        REQUIRE(o.MakeAll().size() == 3);
        o.OpenHers();
        o.Step();
        // Her close-up asleep while her menu is open (a page that does not show it): the link alone.
        o.Tunic(T::Tunic::zora);
        CHECK_FALSE(o.Step().has_value());
        CHECK(o.Now() == o.var[2]);
        CHECK(o.Flags(2) == 0x21u);
    }
    {
        // Link's close-up awake (player 1's pause) is never swapped for hers, also with another tunic.
        Outfits o;
        REQUIRE(o.MakeAll().size() == 3);
        o.w.menu = true;
        P::Publish(o.w);
        o.Step();
        o.State(Outfits::kLinkActor, 4);
        o.Tunic(T::Tunic::goron);
        o.w.hers = true;
        P::Publish(o.w);
        CHECK_FALSE(o.Step().has_value());
        CHECK(o.Now() == o.link0);
        CHECK(o.Said("too late for this menu"));
    }
}

TEST_CASE("pause saria: outfits, an outfit the manager never makes is given up after two tries, her green one shows") {
    Outfits o;
    REQUIRE(o.MakeAll(1).size() == 1);   // (her green one)
    std::optional<CoopPuppet::Call> c;
    for (int i = 0; i < 6 && !c; ++i) c = o.Step();
    REQUIRE(c.has_value());
    CHECK(o.Path() == "Work/Actor/CoopPouchSaria_Adult_Goron.engine__actor__ActorParam.gyml");
    P::CallDone(0);
    CHECK_FALSE(o.Now().Valid());   // (the game never makes it)
    o.Step(P::manager::kWaitMs + 1);
    CHECK(o.Now() == o.link0);
    CHECK(o.Said("no close-up of her Goron outfit"));
    // In those 20 s the Zora one is made.
    c = o.Step();
    REQUIRE(c.has_value());
    CHECK(o.Path() == "Work/Actor/CoopPouchSaria_Adult_Zora.engine__actor__ActorParam.gyml");
    P::CallDone(0);
    P::WriteLink(o.m, o.mgr, o.var[2]);
    o.Step();
    o.Step();
    CHECK(o.Now() == o.link0);
    // The second try of the Goron one fails too: given up.
    c = o.Step(20000);
    REQUIRE(c.has_value());
    CHECK(o.Path() == "Work/Actor/CoopPouchSaria_Adult_Goron.engine__actor__ActorParam.gyml");
    P::CallDone(0);
    o.Step(P::manager::kWaitMs + 1);
    CHECK(o.Said("given up (her green outfit shows for it)"));
    for (int i = 0; i < 4; ++i) CHECK_FALSE(o.Step(30000).has_value());
    o.Tunic(T::Tunic::goron);
    o.OpenHers();
    o.Step();
    CHECK(o.Now() == o.var[0]);
}

TEST_CASE("pause saria: outfits, an outfit's actor that is gone is made again, her green one gone makes all again") {
    Outfits o;
    REQUIRE(o.MakeAll().size() == 3);
    o.State(Outfits::kActors[1], 9);   // (deleted)
    auto c = o.Step();
    REQUIRE(c.has_value());
    CHECK(c->function == Outfits::base + P::manager::kCreate);
    CHECK(o.Path() == "Work/Actor/CoopPouchSaria_Adult_Goron.engine__actor__ActorParam.gyml");
    CHECK(o.Said("her Goron outfit's close-up is gone"));
    P::CallDone(0);
    o.State(Outfits::kActors[1], P::kStateAsleep);
    P::WriteLink(o.m, o.mgr, o.var[1]);
    o.Step();
    o.Step();
    CHECK(o.Now() == o.link0);
    // Her green one gone: a new start, all three again.
    o.State(Outfits::kActors[0], 9);
    CHECK_FALSE(o.Step().has_value());
    o.State(Outfits::kActors[0], P::kStateAsleep);
    std::vector<std::string> again;
    for (int i = 0; i < 30 && again.size() < 3; ++i) {
        c = o.Step();
        if (!c) continue;
        REQUIRE(c->function == Outfits::base + P::manager::kCreate);
        again.push_back(o.Path());
        P::CallDone(0);
        P::WriteLink(o.m, o.mgr, o.var[again.size() - 1]);
    }
    REQUIRE(again.size() == 3);
    CHECK(again[0] == "Work/Actor/CoopPouchSaria_Adult.engine__actor__ActorParam.gyml");
    CHECK(again[2] == "Work/Actor/CoopPouchSaria_Adult_Zora.engine__actor__ActorParam.gyml");
}

TEST_CASE("pause saria: outfits, no create is started while her pause is coming or a menu is open") {
    Outfits o;
    REQUIRE(o.MakeAll(1).size() == 1);
    o.w.hers = true;
    P::Publish(o.w);
    o.Step();
    for (int i = 0; i < 5; ++i) CHECK_FALSE(o.Step().has_value());
    o.w.menu = true;
    P::Publish(o.w);
    for (int i = 0; i < 5; ++i) CHECK_FALSE(o.Step().has_value());
    o.Close();
    o.Step(100);
    std::optional<CoopPuppet::Call> c;
    for (int i = 0; i < 6 && !c; ++i) c = o.Step(400);
    REQUIRE(c.has_value());
    CHECK(o.Path() == "Work/Actor/CoopPouchSaria_Adult_Goron.engine__actor__ActorParam.gyml");
}

TEST_CASE("pause saria: outfits, a change back before the old outfit sleeps waits for it, then goes live") {
    Outfits o;
    REQUIRE(o.MakeAll().size() == 3);
    o.OpenHers();
    o.Step();
    o.State(Outfits::kActors[0], 4);
    o.Tunic(T::Tunic::goron);
    auto c = o.Step();
    REQUIRE(c.has_value());
    P::CallDone(0);
    o.State(Outfits::kActors[1], 4);
    c = o.Step();
    REQUIRE(c.has_value());
    REQUIRE(c->function == Outfits::base + T::addr::kSleep);
    P::CallDone(1);
    // Back to the Kokiri tunic at once: her green one is still on its way to sleep.
    o.State(Outfits::kActors[0], 5);
    o.Tunic(T::Tunic::kokiri);
    CHECK_FALSE(o.Step().has_value());
    CHECK(o.Now() == o.var[1]);
    CHECK_FALSE(o.Said("too late"));
    o.State(Outfits::kActors[0], P::kStateAsleep);
    c = o.Step();
    REQUIRE(c.has_value());
    CHECK(c->function == Outfits::base + T::addr::kShow);
    CHECK(o.Now() == o.var[0]);
}
