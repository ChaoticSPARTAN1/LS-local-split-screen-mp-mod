// Tests for split screen's HUD, stream rc2r1-itemslot (ledger B099, HUD-INVENTORY H08): player 2's item slot shows what the
// game's own item slot shows for the same value (lichii/hook/coop_local_slot_same.h, with coop_local_item_slot.h's Place).
// The cases follow round rc2.1r1b/c: both halves agree for every carousel item (Fairy Slingshot 28 at 22:44:54); for a
// worn piece put on the item button (the lens, the eight masks, the two boots) the game's slot is the frame alone.
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "coop_local_item_slot.h"
#include "coop_local_slot_same.h"

namespace {

using namespace CoopLocalSlotSame;
using coop::protocol::flag_hash;

// The game's flags as the HUD sample reads them: the item button's two Enum flags.
struct Game {
    std::map<std::uint32_t, std::uint32_t> enums;
    void Assign(std::string_view value) {   // (the test command `assign`: both ages)
        enums[CoopLocalHud::hash::kItemChild] = flag_hash(value);
        enums[CoopLocalHud::hash::kItemAdult] = flag_hash(value);
    }
    Watch::GetEnum Get() const {
        return [this](std::uint32_t h) -> std::optional<std::uint32_t> {
            const auto it = enums.find(h);
            if (it == enums.end()) return std::nullopt;
            return it->second;
        };
    }
};

const CoopLocalHud::Box kP1Hud{0, 0, 960, 540};
const CoopLocalHud::Box kP2Hud{960, 0, 960, 540};

const CoopLocalItemSlot::Pic* Find(const CoopLocalItemSlot::Slot& s, CoopLocalItemSlot::Art a) {
    for (const CoopLocalItemSlot::Pic& p : s.pics)
        if (p.art == a) return &p;
    return nullptr;
}

// Her slot's State as coop_local_item_slot_draw.h builds it from the HUD sample's icon and the board's look.
CoopLocalItemSlot::State DrawState(const std::string& stats_item, const std::optional<Look>& look, bool same_on = true) {
    CoopLocalItemSlot::State s;
    s.icon = stats_item;
    if (same_on && FrameOnly(look, s.icon)) s.icon.clear(), s.frame_only = true;
    return s;
}

}  // namespace

TEST_CASE("slot same: switches, on unless 0") {
    CHECK(On(nullptr));
    CHECK(On(""));
    CHECK(On("1"));
    CHECK_FALSE(On("0"));
    CHECK(ProbeOn(nullptr));
    CHECK_FALSE(ProbeOn("0"));
}

TEST_CASE("slot same: every value name hashes back to itself, every worn piece is a value") {
    for (const std::string_view v : kValues) CHECK(NameOf(flag_hash(v)) == std::string(v));
    for (const std::string_view w : kWorn) {
        bool listed = false;
        for (const std::string_view v : kValues) listed = listed || v == w;
        CHECK(listed);
        CHECK(IsWorn(flag_hash(w)));
    }
    CHECK(NameOf(0x12345678u) == "0x12345678");
}

TEST_CASE("slot same: Empty and an unread value give no slot, as before") {
    const Look e = Of(flag_hash("Empty"));
    CHECK(e.kind == Kind::none);
    CHECK(e.why == Why::empty);
    const Look u = Of(std::nullopt);
    CHECK(u.kind == Kind::none);
    CHECK(u.why == Why::unread);
}

TEST_CASE("slot same: every item the round saw with its icon in BOTH halves stays an item (no change for them)") {
    // (rc2.1r1b/c: kid-sling-slots, kid-it-Boomerang-p1, kid-nut-stick-slots, the bottle, spell, bow, hammer and grapple
    // cells: the game's slot showed the icon)
    for (const std::string_view v : {"SlingShot", "Boomerang", "Bomb", "Bombchu", "DekuStick", "DekuNut", "BottleA", "BottleB",
                                     "Bow", "Hammer", "Hookshot", "Longshot", "DinFire", "FaroreWind", "NayruLove",
                                     "FireArrow", "IceArrow", "LightArrow", "MagicBean"}) {
        CAPTURE(v);
        const Look l = Of(flag_hash(v));
        CHECK(l.kind == Kind::item);
        CHECK(l.why == Why::item);
        CHECK(l.icon == CoopLocalHud::ItemIcon(flag_hash(v)));
        CHECK_FALSE(l.icon.empty());
        CHECK_FALSE(FrameOnly(l, l.icon));
    }
}

TEST_CASE("slot same: the lens, the eight masks and both boots are the frame alone (B099)") {
    for (const std::string_view v : kWorn) {
        CAPTURE(v);
        const Look l = Of(flag_hash(v));
        CHECK(l.kind == Kind::frame);
        CHECK(l.why == Why::worn);
        CHECK(l.name == std::string(v));
        CHECK(FrameOnly(l, l.icon));   // (keyed by what the HUD sample gave her slot for the same value)
    }
    CHECK(Of(flag_hash("GlassTruth")).icon == "Armor_GlassTruth");          // (RC2.1 drew this: the lens in her half)
    CHECK(Of(flag_hash("KeatonMask")).icon == "Armor_Child_Mask_Keaton");
    CHECK(Of(flag_hash("HeavyBoot")).icon.empty());                         // (RC2.1: no slot at all for boots)
}

TEST_CASE("slot same: a value outside the icon table is the frame alone, labelled a guess") {
    for (const std::string_view v : {"ZeldaLetter", "Lure", "SheikahWarp", "ClaimCheck", "Amiibo"}) {
        CAPTURE(v);
        const Look l = Of(flag_hash(v));
        CHECK(l.kind == Kind::frame);
        CHECK(l.why == Why::unknown);
        CHECK(l.icon.empty());
    }
    const Look odd = Of(0xdeadbeefu);
    CHECK(odd.kind == Kind::frame);
    CHECK(odd.name == "0xdeadbeef");
    CHECK(std::string(WhyText(Why::unknown)).find("[guess") != std::string::npos);
}

TEST_CASE("slot same: the draw takes the look only for the icon it was sampled with") {
    const Look lens = Of(flag_hash("GlassTruth"));
    CHECK(FrameOnly(lens, "Armor_GlassTruth"));
    CHECK_FALSE(FrameOnly(lens, "Weapon_Range_SlingShot"));   // (the value changed between the two samples: as before)
    const Look boots = Of(flag_hash("HoverBoot"));
    CHECK(FrameOnly(boots, ""));
    const Look bomb = Of(flag_hash("Bomb"));
    CHECK_FALSE(FrameOnly(bomb, "Item_Bomb"));
    CHECK_FALSE(FrameOnly(std::nullopt, "Armor_GlassTruth"));
    CHECK_FALSE(FrameOnly(Of(flag_hash("Empty")), ""));
}

TEST_CASE("slot same: the board is fresh for a second") {
    Board b;
    const auto t0 = Board::Clock::now();
    CHECK_FALSE(b.Get(t0).has_value());
    b.Set(Of(flag_hash("GlassTruth")), t0);
    REQUIRE(b.Get(t0 + std::chrono::milliseconds(900)).has_value());
    CHECK(b.Get(t0)->why == Why::worn);
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(1100)).has_value());
    b.Set(Of(flag_hash("Bomb")), t0);
    b.Clear();
    CHECK_FALSE(b.Get(t0).has_value());
}

TEST_CASE("slot same: the watch reads the value by age, her own pick first, says each new value once") {
    Game g;
    g.enums[CoopLocalHud::hash::kItemChild] = flag_hash("SlingShot");
    g.enums[CoopLocalHud::hash::kItemAdult] = flag_hash("Hammer");
    Board b;
    Watch w;
    const auto t0 = Board::Clock::now();
    const auto kid = w.Step(g.Get(), false, std::nullopt, b, true, t0);
    REQUIRE(kid.has_value());
    CHECK(kid->find("AssignableItem.Child 'SlingShot'") != std::string::npos);
    CHECK(b.Get(t0)->kind == Kind::item);
    CHECK_FALSE(w.Step(g.Get(), false, std::nullopt, b, true, t0).has_value());   // (the same value: no line)
    const auto adult = w.Step(g.Get(), true, std::nullopt, b, true, t0);
    REQUIRE(adult.has_value());
    CHECK(adult->find("AssignableItem.Adult 'Hammer'") != std::string::npos);
    // (LICHII_COOP_LOCAL_ITEM_PER_SEAT=1: her own pick wins over the game's value)
    const auto own = w.Step(g.Get(), true, flag_hash("GoronMask"), b, true, t0);
    REQUIRE(own.has_value());
    CHECK(own->find("her own pick") != std::string::npos);
    CHECK(b.Get(t0)->why == Why::worn);
    // (probe off: the board still follows, no line)
    g.Assign("Bomb");
    CHECK_FALSE(w.Step(g.Get(), false, std::nullopt, b, false, t0).has_value());
    CHECK(b.Get(t0)->icon == "Item_Bomb");
}

TEST_CASE("slot same: the probe says what RC2.1 did with the value, at most 40 lines") {
    Game g;
    Board b;
    Watch w;
    g.Assign("GlassTruth");
    const auto lens = w.Step(g.Get(), false, std::nullopt, b, true);
    REQUIRE(lens.has_value());
    CHECK(lens->find("a worn piece") != std::string::npos);
    CHECK(lens->find("RC2.1: the icon Armor_GlassTruth") != std::string::npos);
    g.Assign("HeavyBoot");
    const auto boots = w.Step(g.Get(), true, std::nullopt, b, true);
    REQUIRE(boots.has_value());
    CHECK(boots->find("RC2.1: no slot at all") != std::string::npos);
    int lines = 2;
    for (int i = 0; i < 100; i++) {
        g.Assign(i % 2 ? "Bomb" : "Bombchu");
        if (w.Step(g.Get(), false, std::nullopt, b, true)) lines++;
    }
    CHECK(lines == Watch::kMostSaid);
}

TEST_CASE("slot same: her frame-alone slot is the game's frame, labels and dots, with no icon and no count") {
    const auto item = CoopLocalItemSlot::Place(kP2Hud, DrawState("Item_Bomb", Of(flag_hash("Bomb"))), 341.0f);
    CoopLocalItemSlot::State s = DrawState("Armor_GlassTruth", Of(flag_hash("GlassTruth")));
    CHECK(s.frame_only);
    CHECK(s.icon.empty());
    s.count = {28, 30};   // (never drawn for the frame alone: the game's leftover count is the last item's)
    const auto frame = CoopLocalItemSlot::Place(kP2Hud, s, 0.0f);
    REQUIRE(item.has_value());
    REQUIRE(frame.has_value());
    CHECK(frame->frame.x == doctest::Approx(item->frame.x));
    CHECK(frame->frame.y == doctest::Approx(item->frame.y));
    CHECK(frame->frame.w == doctest::Approx(item->frame.w));
    CHECK(Find(*frame, CoopLocalItemSlot::Art::shadow) != nullptr);
    CHECK(Find(*frame, CoopLocalItemSlot::Art::base) != nullptr);
    CHECK(Find(*frame, CoopLocalItemSlot::Art::deco) != nullptr);
    CHECK(Find(*frame, CoopLocalItemSlot::Art::icon) == nullptr);
    CHECK_FALSE(frame->num.has_value());
    CHECK(frame->short_cut.has_value());
    CHECK(frame->assign.has_value());
    CHECK(frame->dots.size() == 4);
    CHECK(Find(*item, CoopLocalItemSlot::Art::icon) != nullptr);
}

TEST_CASE("slot same: her frame-alone slot sits where the game's is in player 1's half, 960 px right") {
    CoopLocalItemSlot::State s;
    s.frame_only = true;
    const auto p1 = CoopLocalItemSlot::Place(kP1Hud, s, 0.0f);
    const auto p2 = CoopLocalItemSlot::Place(kP2Hud, s, 0.0f);
    REQUIRE(p1.has_value());
    REQUIRE(p2.has_value());
    CHECK(p1->frame.x + p1->frame.w * 0.5f == doctest::Approx(886.5f).epsilon(0.002));   // (sak12's frame middle)
    CHECK(p2->frame.x - p1->frame.x == doctest::Approx(960.0f));
    CHECK(p2->frame.y == doctest::Approx(p1->frame.y));
}

TEST_CASE("slot same: without the frame-alone mark nothing changes (RC2.1's rules: no icon = no slot, event = none)") {
    CoopLocalItemSlot::State none;
    CHECK_FALSE(CoopLocalItemSlot::Place(kP2Hud, none, 0.0f).has_value());
    CoopLocalItemSlot::State hidden;
    hidden.frame_only = true;
    hidden.b = CoopLocalHud::BLook::hidden;   // (her event: the game's HUD is away)
    CHECK_FALSE(CoopLocalItemSlot::Place(kP2Hud, hidden, 0.0f).has_value());
    // (LICHII_COOP_LOCAL_P2_SLOT_SAME=0: the draw never marks it, so the lens keeps its RC2.1 icon)
    const CoopLocalItemSlot::State off = DrawState("Armor_GlassTruth", Of(flag_hash("GlassTruth")), false);
    CHECK_FALSE(off.frame_only);
    const auto rc21 = CoopLocalItemSlot::Place(kP2Hud, off, 341.0f);
    REQUIRE(rc21.has_value());
    CHECK(Find(*rc21, CoopLocalItemSlot::Art::icon) != nullptr);
}

TEST_CASE("slot same: B099 end to end, assign GlassTruth after the slingshot: both halves the empty frame") {
    Game g;
    Board b;
    Watch w;
    const auto t0 = Board::Clock::now();
    // 22:44:54: the Fairy Slingshot (player 1's carousel pick, items shared): her slot the slingshot, as his
    g.Assign("SlingShot");
    w.Step(g.Get(), false, std::nullopt, b, true, t0);
    const std::string sling = CoopLocalHud::ItemIcon(flag_hash("SlingShot"));
    const auto before = CoopLocalItemSlot::Place(kP2Hud, DrawState(sling, b.Get(t0)), 341.0f);
    REQUIRE(before.has_value());
    CHECK(Find(*before, CoopLocalItemSlot::Art::icon) != nullptr);
    // 22:45:24: `assign GlassTruth`. His (the game's) slot: the frame alone. Hers now too.
    g.Assign("GlassTruth");
    w.Step(g.Get(), false, std::nullopt, b, true, t0);
    const std::string lens = CoopLocalHud::ItemIcon(flag_hash("GlassTruth"));   // (what the HUD sample gives her)
    const auto after = CoopLocalItemSlot::Place(kP2Hud, DrawState(lens, b.Get(t0)), 341.0f);
    REQUIRE(after.has_value());
    CHECK(Find(*after, CoopLocalItemSlot::Art::icon) == nullptr);
    CHECK(Find(*after, CoopLocalItemSlot::Art::base) != nullptr);
    // adult, the same value (assign writes both ages): the same
    w.Step(g.Get(), true, std::nullopt, b, true, t0);
    CHECK(FrameOnly(b.Get(t0), lens));
    // the boots on the item button (rc2.1r1c): RC2.1 drew no slot in her half; now the frame, as his
    g.Assign("HoverBoot");
    w.Step(g.Get(), true, std::nullopt, b, true, t0);
    const auto boots = CoopLocalItemSlot::Place(kP2Hud, DrawState(CoopLocalHud::ItemIcon(flag_hash("HoverBoot")), b.Get(t0)), 0.0f);
    REQUIRE(boots.has_value());
    CHECK(Find(*boots, CoopLocalItemSlot::Art::icon) == nullptr);
}

TEST_CASE("slot same: the icon-not-made probe tells the budget from a missing file") {
    const std::string budget = IconNotMade("Weapon_Range_Bow", 341, 60, 60, 7);
    CHECK(budget.find("no room left for pictures: 60 of 60, 7 refused") != std::string::npos);
    CHECK(budget.find("Weapon_Range_Bow") != std::string::npos);
    const std::string missing = IconNotMade("Item_Lure", 0, 31, 60, 0);
    CHECK(missing.find("icons/Item_Lure.png in the HUD pack") != std::string::npos);
}
