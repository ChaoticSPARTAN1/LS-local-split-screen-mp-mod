// Tests for every control guide set of the game, each player's own in split screen (lichii/hook/coop_local_guide_sets.h,
// the sets in lichii/hook/coop_local_guides.h). Stream rc2hud-10-a (ledger B037), credit ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_guide_sets.h"
#include "coop_local_prompt_face.h"
#include "coop_local_guides.h"

namespace {

using CoopLocalGuides::Guide;
using CoopLocalGuideSets::Hand;
using CoopLocalGuideSets::Mode;
using CoopLocalHud::Box;
using Cmds = std::vector<std::string>;

// A font where every character is half as wide as it is high.
float FakeWidth(const std::string& s, float px) { return static_cast<float>(s.size()) * px * 0.5f; }
// The game's button font: every glyph 0.8 em wide.
float FakeGlyph(const std::string&, float em) { return em * 0.8f; }
float NoGlyph(const std::string&, float) { return 0.0f; }

// The words of the HUD pack's guides.json as the RC2.1 test install has them (CtrlGuide_00.msbt, English).
const std::map<std::string, std::string, std::less<>>& PackWords() {
    static const std::map<std::string, std::string, std::less<>> w = {
        {"Accelerate", "Dash"}, {"Brake", "Whoa!"}, {"Camera", "Change View"}, {"Climb", "Climb"}, {"Dive", "Dive"},
        {"Drink", "Drink"}, {"Fire", "Fire"}, {"FireBombchu", "Release"}, {"GetOff", "Dismount"}, {"Go", "Go!"},
        {"Hit", "Hit"}, {"Hold", "Hold"}, {"Hook", "Hook"}, {"Jump", "Jump"}, {"LockOnAndCamerraReset", "Target"},
        {"Move", "Move"}, {"MoveFishingRod", "Move"}, {"MoveLure", "Move"}, {"MoveShield", "Move Shield"},
        {"Put", "Set Down"}, {"PutAway", "Put Away"}, {"Read", "Take Out"}, {"ReleaseHand", "Let Go"}, {"RollUp", "Reel"},
        {"ShootArrow", "Shoot Arrow"}, {"ShootSeed", "Shoot Seed"}, {"Stop", "Cancel"}, {"Swing", "Swing"},
        {"SwingSword", "Swing Sword"}, {"TakeOut", "Take Out"}, {"Throw", "Throw"}, {"ThrowLure", "Cast Line"}, {"Use", "Use"}};
    return w;
}
std::optional<std::string> Words(std::string_view label) {
    const auto it = PackWords().find(label);
    if (it == PackWords().end()) return std::nullopt;
    return it->second;
}

Hand HandWith(std::size_t slot, std::string name, std::uint8_t also = 0) {
    Hand h;
    h.drawn = static_cast<std::uint8_t>((1u << slot) | also);
    h.names[slot] = std::move(name);
    return h;
}
// A kid with the Kokiri Sword and Deku Shield away (round rc2.1r1 attach lines: slot 0 and 4 named, not drawn).
Hand Away() {
    Hand h;
    h.names[0] = "Weapon_Sword_Kokiri";
    h.names[4] = "Weapon_Shield_Deku";
    return h;
}

Guide Of(const Cmds& c, const std::optional<Hand>& h, Mode m = Mode::all) {
    CoopLocalGuideSets::CarryKind k;
    return CoopLocalGuideSets::GuideOf(false, c, h, k.Step(c), m);
}

// Round sak12 / saa6: side by side at 1920 x 1080, player 1 left, player 2 right.
constexpr Box kP1{0, 0, 960, 1080}, kP2{960, 0, 960, 1080};

// A memory with a Link's AS controller: actor -> components -> AS -> inner -> controller -> slots -> command names.
struct FakeMemory {
    std::map<std::uint64_t, std::vector<std::uint8_t>> at;
    void Put(std::uint64_t a, const void* p, std::size_t n) {
        auto& v = at[a];
        v.assign(static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n);
    }
    void Ptr(std::uint64_t a, std::uint64_t v) { Put(a, &v, 8); }
    // (a name and the zeros after it, as in the game's memory: the reader reads up to the next 16-byte line)
    void Str(std::uint64_t a, const std::string& s) {
        std::vector<std::uint8_t> v(s.begin(), s.end());
        v.resize(s.size() + 32, 0);
        Put(a, v.data(), v.size());
    }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (const auto& [base, bytes] : at)
            if (a >= base && a + n <= base + bytes.size()) {
                std::memcpy(out, bytes.data() + (a - base), n);
                return true;
            }
        return false;
    }
    CoopLocalHud::ReadFn Fn() const {
        return [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
    }
};
FakeMemory LinkWith(const std::vector<std::string>& names, std::int32_t count = -1) {
    using namespace CoopLocalGuideSets;
    FakeMemory m;
    const std::uint64_t actor = 0x1000, comps = 0x2000, as = 0x3000, inner = 0x4000, ctl = 0x5000, array = 0x6000;
    m.Ptr(actor + kActorComponents, comps);
    m.Ptr(comps + kComponentsAs, as);
    m.Ptr(as + kAsInner, inner);
    m.Ptr(inner + kAsController, ctl);
    const std::int32_t n = count >= 0 ? count : static_cast<std::int32_t>(names.size());
    m.Put(ctl + kSlotCount, &n, 4);
    m.Ptr(ctl + kSlotArray, array);
    for (std::size_t i = 0; i < names.size(); i++) {
        const std::uint64_t slot = 0x10000 + i * 0x1000;
        m.Ptr(array + i * kSlotStride, slot);
        if (names[i] == "<none>") continue;   // (a slot that plays nothing: no name pointer)
        const std::uint64_t s = 0x80000 + i * 0x1000 + 9;   // (not 16-aligned: the read crosses a 16-byte line)
        m.Ptr(slot + kSlotCommand, s);
        m.Str(s, names[i]);
    }
    return m;
}

}  // namespace

TEST_CASE("guide sets: the switch, unset is all, 0 is the swim-only model, seen keeps the seen guides") {
    CHECK(CoopLocalGuideSets::ModeOf(nullptr) == Mode::all);
    CHECK(CoopLocalGuideSets::ModeOf("") == Mode::all);
    CHECK(CoopLocalGuideSets::ModeOf("0") == Mode::off);
    CHECK(CoopLocalGuideSets::ModeOf("seen") == Mode::seen);
    CHECK(CoopLocalGuideSets::ModeOf("all") == Mode::all);
    CHECK(CoopLocalGuideSets::ModeOf("1") == Mode::all);
    CHECK(std::string(CoopLocalGuideSets::NameOf(Mode::seen)) == "seen");
    CHECK(CoopLocalGuideSets::GlyphsOn(nullptr));
    CHECK_FALSE(CoopLocalGuideSets::GlyphsOn("0"));
}

TEST_CASE("guide sets: every set's words are in the HUD pack, with the game's keys") {
    for (unsigned i = static_cast<unsigned>(Guide::carry); i < static_cast<unsigned>(Guide::count_); i++) {
        const Guide g = static_cast<Guide>(i);
        const auto e = CoopLocalGuides::EntriesOf(g);
        CHECK_MESSAGE(!e.empty(), CoopLocalGuides::NameOf(g));
        for (const CoopLocalGuides::Entry& x : e) {
            const bool has_word = Words(x.label).has_value() || (x.fallback != nullptr && x.fallback[0] != '\0');
            CHECK_MESSAGE(has_word, x.label);
            REQUIRE(x.glyph != nullptr);   // (every new set's keys are the game's glyphs)
            CHECK_MESSAGE(!CoopLocalGuides::KeyGlyph(x.glyph).empty(), x.glyph);
        }
    }
    // The table's own sets (rc2hud-11 scratch/table.txt): ChaoticSPARTAN1's photo 2 "Throw ZR"; round sak12 "Swing / Put Away".
    const auto carry = CoopLocalGuides::EntriesOf(Guide::carry);
    REQUIRE(carry.size() == 1);
    CHECK(std::string(carry[0].label) == "Throw");
    CHECK(std::string(carry[0].glyph) == "ZR");
    const auto stick = CoopLocalGuides::EntriesOf(Guide::deku_stick);
    REQUIRE(stick.size() == 2);
    CHECK(std::string(stick[0].label) == "Swing");
    CHECK(std::string(stick[1].label) == "PutAway");
    CHECK(stick[1].key == 'B');   // (the key picture when no glyph can be had)
    CHECK(std::string(CoopLocalGuides::EntriesOf(Guide::bow)[0].label) == "ShootArrow");
    CHECK(CoopLocalGuides::EntriesOf(Guide::bomb).size() == 3);
    CHECK(CoopLocalGuides::EntriesOf(Guide::horse).size() == 3);
    // The swim set also exposes its dynamic button glyphs ("X", "A") while keeping key pictures as fallback.
    const auto swim = CoopLocalGuides::EntriesOf(Guide::swim);
    REQUIRE(swim.size() == 2);
    CHECK(std::string(swim[0].glyph) == "X");
    CHECK(std::string(swim[1].glyph) == "A");
    CHECK(CoopLocalGuides::EntriesOf(Guide::none).empty());
    CHECK(CoopLocalGuides::EntriesOf(Guide::unknown).empty());
}

TEST_CASE("guide sets: the key glyphs are the game's button font's code points") {
    using CoopLocalGuides::KeyGlyph;
    CHECK(KeyGlyph("ZR") == "\xEE\x81\x87");   // (U+E047, as rc2hud-5's slot label kGlyphZR)
    CHECK(KeyGlyph("R") == "\xEE\x81\x85");    // (U+E045, kGlyphR)
    CHECK(KeyGlyph("A") == "\xEE\x81\x80");
    CHECK(KeyGlyph("B_OptionX") == KeyGlyph("B"));
    CHECK(KeyGlyph("X_OptionB") == KeyGlyph("X"));
    CHECK(KeyGlyph("LS") == "\xEE\x81\x9E");
    CHECK(KeyGlyph("RS") == "\xEE\x81\x9F");
    CHECK(KeyGlyph("LS_Down") == "\xEE\x81\x90");
    CHECK(KeyGlyph("Nothing").empty());
    CHECK(KeyGlyph("").empty());
}

TEST_CASE("guide sets: carrying gives Throw, a bomb or bombchu taken out gives its own set while carried") {
    CHECK(Of({"LiftStand"}, Away()) == Guide::carry);
    CHECK(Of({"Move", "LiftWait"}, Away()) == Guide::carry);   // (the legs walk, another slot carries)
    CHECK(Of({"LiftUp"}, std::nullopt) == Guide::carry);       // (a carry needs no hand read)
    for (const char* c : {"LiftThrow", "LiftPut", "LiftDrop", "LiftFail", "LiftGrade"})
        CHECK_MESSAGE(Of({c}, Away()) == Guide::unknown, c);

    CoopLocalGuideSets::CarryKind k;
    const auto step = [&k](const Cmds& c) { return CoopLocalGuideSets::GuideOf(false, c, Away(), k.Step(c)); };
    CHECK(step({"WeaponEquipOnBombSelf"}) == Guide::unknown);   // (the take-out itself: not modelled)
    CHECK(step({"LiftStand"}) == Guide::bomb);
    CHECK(step({"Move", "LiftWait"}) == Guide::bomb);
    CHECK(step({"LiftThrow"}) == Guide::unknown);
    CHECK(step({"Wait"}) == Guide::none);
    CHECK(step({"LiftStand"}) == Guide::carry);   // (a pot after it: the plain carry again)
    CHECK(step({"Wait", "WeaponEquipOnBombChuSelf"}) == Guide::none);   // (a take-out in an upper slot: the legs' Wait)
    CHECK(step({"LiftStand"}) == Guide::bombchu);
    CHECK(step({"LiftPut"}) == Guide::unknown);
    CHECK(step({"Wait"}) == Guide::none);
    // A take-out the 10-a-second sample missed: the carry set ("Throw ZR", the bomb set's first entry).
    CHECK(step({"LiftStand"}) == Guide::carry);
}

TEST_CASE("guide sets: the item out in a hand slot gives its set (round rc2.1r1 slot names)") {
    CHECK(Of({"Move"}, HandWith(1, "Weapon_DekuStick")) == Guide::deku_stick);
    CHECK(Of({"Wait"}, HandWith(0, "Weapon_Sword_DekuStick")) == Guide::deku_stick);
    CHECK(Of({"BowReLoad"}, HandWith(3, "Weapon_Range_SlingShot")) == Guide::slingshot);   // (the slingshot aims with Bow*)
    CHECK(Of({"Move"}, HandWith(3, "Weapon_Range_SlingShot")) == Guide::slingshot);
    CHECK(Of({"BowReLoad"}, HandWith(3, "Weapon_Range_Bow")) == Guide::bow);
    CHECK(Of({"Move"}, HandWith(3, "Weapon_Range_Bow")) == Guide::bow);   // (round saa6: "Shoot Arrow" while she walked)
    CHECK(Of({"LockOnWait"}, HandWith(3, "Weapon_Range_Hookshot")) == Guide::hookshot);
    CHECK(Of({"HookshotShoot"}, HandWith(3, "Weapon_Range_Longshot")) == Guide::hookshot);
    CHECK(Of({"Wait"}, HandWith(1, "Weapon_Hammer")) == Guide::hammer);
    CHECK(Of({"Wait"}, HandWith(1, "Weapon_Bottle")) == Guide::bottle_use);
    CHECK(Of({"Wait"}, HandWith(1, "Weapon_Bottle_RedPotion")) == Guide::bottle_drink);
    CHECK(Of({"Wait"}, HandWith(1, "Weapon_Bottle_Fairy")) == Guide::bottle_take_out);
    CHECK(Of({"Wait"}, HandWith(1, "Weapon_Bottle_RutoLetter")) == Guide::bottle_read);
    // With the sword and shield out as well (both slots drawn): the item still decides.
    CHECK(Of({"Move"}, HandWith(3, "Weapon_Range_Bow", 0x11)) == Guide::bow);   // (slot 0 drawn, not named: the bow decides)
    Hand both = HandWith(3, "Weapon_Range_Bow", 0x11);
    both.names[0] = "Weapon_Sword_Master";
    both.names[4] = "Weapon_Shield_Hylian";
    CHECK(Of({"Move"}, both) == Guide::bow);
    // The boomerang was never seen in a slot (B095): its own commands say it is in hand.
    CHECK(Of({"BoomerangCharge"}, Away()) == Guide::boomerang);
    CHECK(Of({"Wait", "BoomerangSt"}, Away()) == Guide::boomerang);
    CHECK(Of({"Wait"}, HandWith(3, "Weapon_Boomerang")) == Guide::boomerang);
    // Arrows and quivers are not the bow.
    CHECK(Of({"Wait"}, HandWith(3, "Pouch_Range_BowAndArrow_Fire")) == Guide::unknown);
}

TEST_CASE("guide sets: the sword and shield have no guide, a state not modelled is unknown") {
    CHECK(Of({"Wait"}, Away()) == Guide::none);
    CHECK(Of({"Move"}, HandWith(0, "Weapon_Sword_Kokiri")) == Guide::none);
    CHECK(Of({"Run"}, HandWith(0, "Weapon_Sword_Master", 0x10)) == Guide::none);   // (sword and shield out: no guide)
    Hand sw = HandWith(0, "Weapon_Sword_Master", 0x10);
    sw.names[4] = "Weapon_Shield_Hylian";
    CHECK(Of({"Run"}, sw) == Guide::none);
    // Every state of the round logs that has no set: unknown, never drawn (as RC2.1).
    for (const char* c : {"LockOnWait", "LockOnTurn", "ChargeWait", "WeaponEquipOn", "WeaponEquipOff", "DekuNutThrow",
                          "ItemEmpty", "DamageM", "CutS1", "Jump", "FootClamber", "HorseRideOn", "ClimbJump", "CliffHoldFall"})
        CHECK_MESSAGE(Of({c}, Away()) == Guide::unknown, c);
    // Something in hand that is not read, or that has no set: unknown.
    CHECK(Of({"Wait"}, HandWith(2, "")) == Guide::unknown);
    CHECK(Of({"Wait"}, HandWith(5, "Item_Ocarina")) == Guide::unknown);
    // Nothing read.
    CHECK(Of({}, Away()) == Guide::unknown);
    CHECK(Of({""}, Away()) == Guide::unknown);
    CHECK(Of({"Wait"}, std::nullopt) == Guide::unknown);
}

TEST_CASE("guide sets: swimming, riding, climbing, hanging and guarding") {
    CHECK(Of({"SwimMove"}, std::nullopt) == Guide::swim);   // (as rc2ui-hud: no hand read needed)
    CHECK(Of({"Float"}, Away()) == Guide::swim);
    CHECK(Of({"HorseMove"}, std::nullopt) == Guide::horse);
    CHECK(Of({"HorseWait"}, Away()) == Guide::horse);
    CHECK(Of({"LadderWait"}, Away()) == Guide::climb);
    CHECK(Of({"ClimbMove"}, Away()) == Guide::climb);
    CHECK(Of({"CliffHold"}, Away()) == Guide::let_go);
    CHECK(Of({"CliffHoldBack"}, Away()) == Guide::let_go);
    Hand guard = HandWith(4, "Weapon_Shield_Deku");
    CHECK(Of({"ShieldGuard"}, guard) == Guide::move_shield);
    CHECK(Of({"Wait", "CrouchGuardChild"}, guard) == Guide::move_shield);
}

TEST_CASE("guide sets: an event shows none, as the game's HUD goes away") {
    CoopLocalGuideSets::CarryKind k;
    CHECK(CoopLocalGuideSets::GuideOf(true, {"LiftStand"}, Away(), k.Step({"LiftStand"})) == Guide::none);
    CHECK(CoopLocalGuideSets::GuideOf(true, {"Move"}, HandWith(3, "Weapon_Range_Bow"), Guide::none) == Guide::none);
}

TEST_CASE("guide sets: mode seen draws only the guides seen in this game") {
    CHECK(Of({"SwimMove"}, Away(), Mode::seen) == Guide::swim);
    CHECK(Of({"LiftStand"}, Away(), Mode::seen) == Guide::unknown);
    CHECK(Of({"Move"}, HandWith(1, "Weapon_DekuStick"), Mode::seen) == Guide::deku_stick);
    CHECK(Of({"Move"}, HandWith(3, "Weapon_Range_Bow"), Mode::seen) == Guide::bow);
    CHECK(Of({"Move"}, HandWith(3, "Weapon_Range_SlingShot"), Mode::seen) == Guide::unknown);
    CHECK(Of({"HorseMove"}, Away(), Mode::seen) == Guide::unknown);
    CHECK(Of({"Wait"}, HandWith(1, "Weapon_Bottle"), Mode::seen) == Guide::unknown);
    CHECK(Of({"Wait"}, Away(), Mode::seen) == Guide::none);
}

TEST_CASE("guide sets: the board carries every guide of both players (5 bits each)") {
    CoopLocalGuides::Board b;
    const unsigned n = static_cast<unsigned>(Guide::count_);
    for (unsigned i = 0; i < n; i++) {
        CoopLocalGuides::Plan p;
        p.hide_game = (i & 1u) != 0;
        p.p1 = static_cast<Guide>(i);
        p.p2 = static_cast<Guide>(n - 1 - i);
        b.Set(p, 5000);
        const auto got = b.Get(5100);
        REQUIRE(got);
        CHECK(*got == p);
    }
}

TEST_CASE("guide sets: B037 and B084, her bow and his carry each in their own half with the game's guide hidden") {
    using namespace CoopLocalGuides;
    // Player 1 carries a pot, player 2 holds her bow (round saa6: her "Shoot Arrow" was in HIS half).
    const Plan p = PlanFor(true, true, true, Guide::carry, Guide::bow, HideMode::always);
    CHECK(p.hide_game);
    CHECK(p.p1 == Guide::carry);
    CHECK(p.p2 == Guide::bow);
    // Player 1 has nothing: his half draws nothing, hers her bow guide.
    const Plan q = PlanFor(true, true, true, Guide::none, Guide::bow, HideMode::always);
    CHECK(q.p1 == Guide::none);
    CHECK(q.p2 == Guide::bow);
    // An unknown state is still never drawn.
    const Plan u = PlanFor(true, true, true, Guide::unknown, Guide::deku_stick, HideMode::always);
    CHECK(u.p1 == Guide::none);
    CHECK(u.p2 == Guide::deku_stick);
    // Not split: nothing hidden, nothing drawn, as before.
    CHECK(PlanFor(true, false, true, Guide::carry, Guide::bow, HideMode::always) == Plan{});
}

TEST_CASE("guide sets: the bow guide lands where the game drew it in round saa6, the key as the game's RT glyph") {
    using namespace CoopLocalGuides;
    // saa6 adult-it-Bow-7-walk-held (1920 x 1080, player 1's half 960 wide, box scale 1/4): "Shoot Arrow" then the RT
    // cap 19 x 15 px whose middle is at y 1042.5, 7 px after the word.
    const auto a = Lay(kP1, 1920, 1080, Guide::bow, Words, "Hold", FakeWidth, FakeGlyph);
    REQUIRE(a);
    REQUIRE(a->texts.size() == 1);
    CHECK(a->texts[0].s == "Shoot Arrow");
    REQUIRE(a->keys.size() == 1);
    const KeyAt& k = a->keys[0];
    CHECK(k.glyph == KeyGlyph("ZR"));
    CHECK(k.key == 0);
    CHECK(k.em == doctest::Approx(25.0f));   // (100 units at 1/4)
    CHECK(k.at.y + k.at.h * 0.5f == doctest::Approx(1044.5f));   // (the guide's middle line; the game's cap 1042.5)
    CHECK(k.at.x - (a->texts[0].x + FakeWidth("Shoot Arrow", a->texts[0].px)) == doctest::Approx(7.0f));
    CHECK(k.at.w == doctest::Approx(20.0f));   // (the glyph's advance)
    // Centred in the half, the backdrop round it.
    const float left = a->texts[0].x, right = k.at.x + k.at.w;
    CHECK((left + right) * 0.5f == doctest::Approx(480.0f));
    CHECK(a->back.x < left);
    CHECK(a->back.x + a->back.w > right);
    // Player 2's at the same place in her half.
    const auto b = Lay(kP2, 1920, 1080, Guide::bow, Words, "Hold", FakeWidth, FakeGlyph);
    REQUIRE(b);
    CHECK(b->keys[0].at.x == doctest::Approx(k.at.x + 960.0f));
    CHECK(b->keys[0].at.y == doctest::Approx(k.at.y));
}

TEST_CASE("guide sets: without the game's button font the A B X Y keys are the pictures and ZR has none") {
    using namespace CoopLocalGuides;
    for (const WidthFn& none : {WidthFn{}, WidthFn{NoGlyph}}) {
        const auto a = Lay(kP2, 1920, 1080, Guide::deku_stick, Words, "Hold", FakeWidth, none);
        REQUIRE(a);
        REQUIRE(a->texts.size() == 2);
        CHECK(a->texts[0].s == "Swing");
        CHECK(a->texts[1].s == "Put Away");
        REQUIRE(a->keys.size() == 1);   // (Swing keeps its word, Put Away its B picture)
        CHECK(a->keys[0].key == 'B');
        CHECK(a->keys[0].glyph.empty());
        CHECK(KeyFile(a->keys[0].key) == "key-b.png");
    }
    const auto g = Lay(kP2, 1920, 1080, Guide::deku_stick, Words, "Hold", FakeWidth, FakeGlyph);
    REQUIRE(g);
    REQUIRE(g->keys.size() == 2);
    CHECK(g->keys[0].glyph == KeyGlyph("ZR"));
    CHECK(g->keys[1].glyph == KeyGlyph("B"));
    // The two entries 120 units apart (30 px at 1/4), in order.
    CHECK(g->texts[1].x - (g->keys[0].at.x + g->keys[0].at.w) == doctest::Approx(30.0f));
    // The swim guide uses the served button glyphs when available (so face prompts match the controller layout) and
    // falls back to key-x.png / key-a.png when no button font is loaded.
    const auto s = Lay(kP2, 1920, 1080, Guide::swim, Words, "Hold", FakeWidth, FakeGlyph);
    REQUIRE(s);
    REQUIRE(s->keys.size() == 2);
    CHECK(s->keys[0].glyph == KeyGlyph("X"));
    CHECK(s->keys[1].glyph == KeyGlyph("A"));
    const auto s_fb = Lay(kP2, 1920, 1080, Guide::swim, Words, "Hold", FakeWidth, NoGlyph);
    REQUIRE(s_fb);
    REQUIRE(s_fb->keys.size() == 2);
    CHECK(s_fb->keys[0].glyph.empty());
    CHECK(s_fb->keys[0].key == 'X');
    CHECK(s_fb->keys[1].glyph.empty());
    CHECK(s_fb->keys[1].key == 'A');
    // A set none of whose words the pack has: nothing.
    CHECK_FALSE(Lay(kP2, 1920, 1080, Guide::bow, [](std::string_view) { return std::optional<std::string>(); }, "Hold",
                    FakeWidth, FakeGlyph));
}

TEST_CASE("guide sets: every AS slot's command is read, a slot that plays nothing is empty") {
    using namespace CoopLocalGuideSets;
    const FakeMemory m = LinkWith({"Move", "<none>", "LiftWait", "AVeryLongCommandNameThatCrossesTwoLines"});
    const auto c = Commands(m.Fn(), 0x1000);
    REQUIRE(c.size() == 4);
    CHECK(c[0] == "Move");
    CHECK(c[1].empty());
    CHECK(c[2] == "LiftWait");
    CHECK(c[3] == "AVeryLongCommandNameThatCrossesTwoLines");
    // At most kMaxSlots slots, whatever the count says.
    const FakeMemory many = LinkWith({"A1", "A2", "A3", "A4", "A5", "A6", "A7", "A8", "A9"}, 9);
    CHECK(Commands(many.Fn(), 0x1000).size() == static_cast<std::size_t>(kMaxSlots));
    // Nothing read: no actor, a broken chain, no slots.
    CHECK(Commands(m.Fn(), 0).empty());
    CHECK(Commands(m.Fn(), 0x9999).empty());
    CHECK(Commands({}, 0x1000).empty());
    CHECK(Commands(LinkWith({"Wait"}, 0).Fn(), 0x1000).empty());
    // A name with bytes that are not printable is not a command.
    FakeMemory bad = LinkWith({"Wait"});
    bad.Str(0x80000 + 9, std::string("Wa\x01t"));
    const auto b = Commands(bad.Fn(), 0x1000);
    REQUIRE(b.size() == 1);
    CHECK(b[0].empty());
}

TEST_CASE("guide sets: the probe says each guide once per player and each unknown state once, 40 at most") {
    using namespace CoopLocalGuideSets;
    Probe p;
    const auto a = p.Step(2, Guide::bow, Mode::all, "Move; slot 3 Weapon_Range_Bow", "Move");
    REQUIRE(a);
    CHECK(a->find("player 2's state gives the bow guide") != std::string::npos);
    CHECK(a->find("slot 3 Weapon_Range_Bow") != std::string::npos);
    CHECK_FALSE(p.Step(2, Guide::bow, Mode::all, "Wait; slot 3 Weapon_Range_Bow", "Wait"));
    CHECK(p.Step(1, Guide::bow, Mode::all, "Move; slot 3 Weapon_Range_Bow", "Move"));   // (player 1's own)
    const auto u = p.Step(1, Guide::unknown, Mode::all, "LockOnWait", "LockOnWait");
    REQUIRE(u);
    CHECK(u->find("not modelled") != std::string::npos);
    CHECK_FALSE(p.Step(1, Guide::unknown, Mode::all, "LockOnWait, Bow", "LockOnWait"));
    int said = 1;
    for (int i = 0; i < 100; i++)
        if (p.Step(1, Guide::unknown, Mode::all, "x", "Cmd" + std::to_string(i))) said++;
    CHECK(said == Probe::kMostUnknown);
    CHECK_FALSE(p.Step(3, Guide::bow, Mode::all, "x", "Move"));
    CHECK(Said({"Move", "", "LiftWait"}, HandWith(1, "Weapon_DekuStick")) == "Move, LiftWait; slot 1 Weapon_DekuStick");
    CHECK(Said({}, std::nullopt) == "no command; hand not read");
}

TEST_CASE("prompt face: controller names, layout presets, overrides, and live U+F700/U+F8D0 glyphs") {
    using namespace CoopLocalPromptFace;
    CHECK(FaceOfName("Nintendo Switch Pro Controller") == Face::Switch);
    CHECK(FaceOfName("Joy-Con (L/R)") == Face::Switch);
    CHECK(FaceOfName("PS5 DualSense Wireless Controller") == Face::Ps5);
    CHECK(FaceOfName("DualShock 4") == Face::Ps4);
    CHECK(FaceOfName("Steam Deck") == Face::SteamDeck);
    CHECK(FaceOfName("Steam Controller") == Face::SteamDeck);
    CHECK(FaceOfName("Xbox Series X Controller") == Face::Xbox);
    CHECK(FaceOfName("") == Face::Keyboard);

    // layout_preset=0 (Xbox positional: pad_a=0 south, pad_b=1 east, pad_x=2 west, pad_y=3 north)
    const Binds b0 = Binds::ParseIni("layout_preset=0\nbutton_prompts=0\npad_a=0\npad_b=1\npad_x=2\npad_y=3\npad_r=10\npad_zr=16\n");
    CHECK(b0.ResolveFace("Nintendo Switch Pro Controller") == Face::Switch);
    CHECK(b0.ResolveFace("Xbox Wireless Controller") == Face::Xbox);
    CHECK(b0.ResolveFace("") == Face::Keyboard);
    // Switch face (0): U+F700 + pad_idx -> A(south=0)=U+F700, B(east=1)=U+F701, R(10)=U+F70A, ZR(16)=U+F710
    CHECK(GlyphFor("A", Face::Switch, b0) == Utf8(0xF700u + 0u));
    CHECK(GlyphFor("B", Face::Switch, b0) == Utf8(0xF700u + 1u));
    CHECK(GlyphFor("R", Face::Switch, b0) == Utf8(0xF700u + 10u));
    CHECK(GlyphFor("ZR", Face::Switch, b0) == Utf8(0xF700u + 16u));
    // Xbox face (1): U+F720 + pad_idx
    CHECK(GlyphFor("A", Face::Xbox, b0) == Utf8(0xF720u + 0u));
    CHECK(GlyphFor("ZR", Face::Xbox, b0) == Utf8(0xF720u + 16u));
    // PS5 face (3): U+F760 + pad_idx
    CHECK(GlyphFor("A", Face::Ps5, b0) == Utf8(0xF760u + 0u));
    // Controller sticks use STICK_GAME (0xF8D0 + idx) so they never stay stuck on WASD keyboard icons
    CHECK(GlyphFor("LS_Down", Face::Switch, b0) == Utf8(0xF8D0u + 0u));
    CHECK(GlyphFor("LS", Face::Xbox, b0) == Utf8(0xF8D0u + 6u));
    CHECK(GlyphFor("RS", Face::Ps5, b0) == Utf8(0xF8D0u + 13u));
    // Keyboard face preserves the served 0xE040..0xE065 codepoints
    CHECK(GlyphFor("A", Face::Keyboard, b0) == CoopLocalGuides::KeyGlyph("A"));
    // TranslateGuideGlyph maps CoopLocalGuides::KeyGlyph UTF-8 to the live controller face glyph
    CHECK(TranslateGuideGlyph(CoopLocalGuides::KeyGlyph("A"), Face::Switch, b0) == Utf8(0xF700u + 0u));
    CHECK(TranslateGuideGlyph(CoopLocalGuides::KeyGlyph("LS_Down"), Face::Switch, b0) == Utf8(0xF8D0u + 0u));

    // layout_preset=0 (Nintendo positional: A=east(1), B=south(0), X=north(3), Y=west(2)) + pinned button_prompts=3 (PS4)
    const Binds b0_nin = Binds::ParseIni("layout_preset=0\nbutton_prompts=3\n");
    CHECK(b0_nin.ResolveFace("Xbox Wireless Controller") == Face::Ps4);
    CHECK(GlyphFor("A", Face::Switch, b0_nin) == Utf8(0xF700u + 1u));
    CHECK(GlyphFor("B", Face::Switch, b0_nin) == Utf8(0xF700u + 0u));
    CHECK(GlyphFor("X", Face::Switch, b0_nin) == Utf8(0xF700u + 3u));
    CHECK(GlyphFor("Y", Face::Switch, b0_nin) == Utf8(0xF700u + 2u));

    // Per-seat bindings: P2 uses Swap Face (layout_preset=2 -> Jump on top/Y = 3) independently of P1
    const std::string ini_split = "layout_preset=0\nbutton_prompts=1\np2_layout_preset=2\np2_button_prompts=2\np2_pad_x=3\n";
    const Binds bp1 = Binds::ParseIni(ini_split, 0);
    const Binds bp2 = Binds::ParseIni(ini_split, 1);
    CHECK(bp1.ResolveFace("Nintendo Switch Pro Controller") == Face::Switch);
    CHECK(bp2.ResolveFace("Steam Controller") == Face::Xbox);
    CHECK(GlyphFor("A", Face::Switch, bp1) == Utf8(0xF700u + 1u));
    CHECK(GlyphFor("X", Face::Xbox, bp2) == Utf8(0xF720u + 3u));
}
