// Tests for split screen's HUDs, stream rc2hud-6 (HUD-INVENTORY H09, ledger B033): no B sword button in player 2's
// half, as the game's own HUD on the hardware has none (lichii/hook/coop_local_hud.h NoBOn, Place's b_button).
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_hud.h"

namespace {

using namespace CoopLocalHud;

int Count(const Layout& l, Art a) {
    int n = 0;
    for (const Piece& p : l.pieces) n += p.art == a ? 1 : 0;
    return n;
}
int CountIcon(const Layout& l, const std::string& icon) {
    int n = 0;
    for (const Piece& p : l.pieces) n += p.art == Art::Icon && p.icon == icon ? 1 : 0;
    return n;
}
const Piece* Find(const Layout& l, Art a) {
    for (const Piece& p : l.pieces)
        if (p.art == a) return &p;
    return nullptr;
}

// Player 2 with the round saves' state: hearts, magic, a Kokiri Sword equipped and Deku Sticks on the item button.
Stats Kid() {
    Stats s;
    s.life = s.max_life = 12;
    s.mp = s.mp_max = 240;
    s.rupees = 0;
    s.sword = "Weapon_Sword_Kokiri";
    s.weapon = std::string("Weapon_Sword_Kokiri");
    s.item = "Item_DekuStick";
    return s;
}

}  // namespace

TEST_CASE("hud nob: the switch, no B button unless LICHII_COOP_LOCAL_P2HUD_NO_B=0") {
    CHECK(NoBOn(nullptr));
    CHECK(NoBOn("1"));
    CHECK(NoBOn(""));
    CHECK(NoBOn("nonsense"));
    CHECK_FALSE(NoBOn("0"));
    CHECK(NoBNow() == NoBOn());   // (read once, the same answer as the environment's)
}

TEST_CASE("hud nob: player 2's half has her item slot alone at the top right, no B sword button") {
    const Box hud{960, 0, 960, 540};   // (side by side at 1920 x 1080: u = 0.75)
    const Stats s = Kid();
    const Layout l = Place(hud, s, true, kButtonTop, nullptr, false);
    CHECK(Count(l, Art::KeyB) == 0);
    CHECK(CountIcon(l, "Weapon_Sword_Kokiri") == 0);
    CHECK(Count(l, Art::ItemBase) == 1);
    CHECK(CountIcon(l, "Item_DekuStick") == 1);
    // The rest of her HUD is as before: hearts, magic, rupees.
    const Layout old = Place(hud, s, true, kButtonTop, nullptr, true);
    for (const Art a : {Art::Heart4, Art::MpBase, Art::MpFill, Art::Rupee}) CHECK(Count(l, a) == Count(old, a));
    CHECK(l.texts.size() == old.texts.size());
    // Exactly the B button's three pieces (base, sword icon, B key) are gone.
    CHECK(old.pieces.size() - l.pieces.size() == 3);
}

TEST_CASE("hud nob: the item slot keeps its place, right edge of her HUD box, with and without the old B button") {
    const Box hud{960, 0, 960, 540};
    const Stats s = Kid();
    const Layout now = Place(hud, s, true, kButtonTopLow, nullptr, false);
    const Layout old = Place(hud, s, true, kButtonTopLow, nullptr, true);
    const float u = hud.h / kGridH;
    // (the old layout: two bases; the item's is the right one)
    const Piece* item = Find(now, Art::ItemBase);
    REQUIRE(item != nullptr);
    float old_right = 0;
    for (const Piece& p : old.pieces)
        if (p.art == Art::ItemBase && p.at.x > old_right) old_right = p.at.x;
    CHECK(item->at.x == doctest::Approx(old_right));
    CHECK(item->at.x + item->at.w == doctest::Approx(hud.x + (kGridW - kButtonRight) * u));
    CHECK(item->at.y == doctest::Approx(hud.y + kButtonTopLow * u));
    // Nothing left of the item slot at button height (where the B button was).
    for (const Piece& p : now.pieces)
        if (p.at.y >= hud.y + kButtonTopLow * u - 1 && p.at.y < hud.y + (kButtonTopLow + kButtonPx) * u)
            CHECK(p.at.x >= item->at.x - 1);
}

TEST_CASE("hud nob: every sword and age, stacked or side by side: never a B button") {
    for (const char* sword : {"Weapon_Sword_Kokiri", "Weapon_Sword_Master", "Weapon_Sword_Giant", "Weapon_Sword_BrokenGiant",
                              "Weapon_Sword_Biggoron"}) {
        for (const Box hud : {Box{960, 0, 960, 540}, Box{480, 540, 960, 540}, Box{0, 0, 1920, 1080}}) {
            Stats s = Kid();
            s.sword = SwordIcon(sword);
            REQUIRE(s.sword == sword);   // (a sword the pack has an icon for: the old layout drew it on B)
            for (const BLook b : {BLook::shown, BLook::dim, BLook::hidden}) {
                s.b = b;
                const Layout l = Place(hud, s, true, kButtonTop, nullptr, false);
                CHECK_MESSAGE(Count(l, Art::KeyB) == 0, sword);
                CHECK_MESSAGE(CountIcon(l, sword) == 0, sword);
            }
        }
    }
}

TEST_CASE("hud nob: the B rules still act on her item slot: hidden in an event, not dimmed with the old B") {
    const Box hud{960, 0, 960, 540};
    Stats s = Kid();
    s.b = BLook::dim;   // (swimming, climbing, carrying: the old B button's dim, never the item's)
    const Layout dim = Place(hud, s, true, kButtonTop, nullptr, false);
    REQUIRE(Count(dim, Art::ItemBase) == 1);
    CHECK(Find(dim, Art::ItemBase)->tint == kBaseTint);
    for (const Piece& p : dim.pieces)
        if (p.art == Art::Icon) CHECK(p.tint == 0xFFFFFFFFu);
    s.b = BLook::hidden;   // (an event, the Ocarina: the game's HUD has no item slot then)
    const Layout hidden = Place(hud, s, true, kButtonTop, nullptr, false);
    CHECK(Count(hidden, Art::ItemBase) == 0);
    CHECK(Count(hidden, Art::Icon) == 0);
}

TEST_CASE("hud nob: a sword but no item assigned: nothing at the top right (as the game's slot with nothing assigned)") {
    const Box hud{960, 0, 960, 540};
    Stats s = Kid();
    s.item.clear();
    const Layout none = Place(hud, s, true, kButtonTop, nullptr, false);
    CHECK(Count(none, Art::ItemBase) == 0);
    CHECK(Count(none, Art::KeyB) == 0);
    CHECK(Count(none, Art::Icon) == 0);
    // The old switch: the lone B button came back there.
    const Layout old = Place(hud, s, true, kButtonTop, nullptr, true);
    CHECK(Count(old, Art::KeyB) == 1);
    CHECK(Count(old, Art::ItemBase) == 1);
}

TEST_CASE("hud nob: the off-switch brings the module's B button back exactly as before") {
    const Box hud{960, 0, 960, 540};
    const Stats s = Kid();
    const Layout old = Place(hud, s, true, kButtonTop, nullptr, true);
    CHECK(Count(old, Art::KeyB) == 1);
    CHECK(Count(old, Art::ItemBase) == 2);
    CHECK(CountIcon(old, "Weapon_Sword_Kokiri") == 1);
    // LICHII_COOP_LOCAL_P2HUD_BUTTONS=0 still removes every button either way.
    CHECK(Count(Place(hud, s, false, kButtonTop, nullptr, true), Art::ItemBase) == 0);
    CHECK(Count(Place(hud, s, false, kButtonTop, nullptr, false), Art::ItemBase) == 0);
}

TEST_CASE("hud nob: player 1's half gets no module button pieces (his HUD is the game's, only the shared rupees)") {
    // (coop_local_hud_draw.cpp: the module's only pieces in his half are PlaceRupees' into his low box)
    Layout l;
    PlaceRupees(Box{0, 540, 960, 540}, 42, l);
    CHECK(Count(l, Art::KeyB) == 0);
    CHECK(Count(l, Art::ItemBase) == 0);
    CHECK(Count(l, Art::Icon) == 0);
}
