// Tests for split screen's HUDs (lichii/hook/coop_local_hud.h): player 1's fit, player 2's view, sample and layout.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop/protocol/codec.hpp"
#include "coop_local_hud.h"
#include "coop_local_bottle_icon.h"

namespace {

using namespace CoopLocalHud;

// Guest memory of bytes, for the reads (any size).
struct Bytes {
    std::map<std::uint64_t, std::uint8_t> b;
    void Put(std::uint64_t a, const void* v, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) b[a + i] = static_cast<const std::uint8_t*>(v)[i];
    }
    void U64(std::uint64_t a, std::uint64_t v) { Put(a, &v, 8); }
    void S32(std::uint64_t a, std::int32_t v) { Put(a, &v, 4); }
    void F32(std::uint64_t a, float v) { Put(a, &v, 4); }
    ReadFn Fn() const {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            for (std::size_t i = 0; i < n; i++) {
                const auto it = b.find(a + i);
                if (it == b.end()) return false;
                static_cast<std::uint8_t*>(out)[i] = it->second;
            }
            return true;
        };
    }
    // A Link at `actor` with `life` of `max` quarter hearts in its Life component.
    void Link(std::uint64_t actor, std::int32_t life, std::int32_t max) {
        U64(actor + addr::kActorComponents, actor + 0x1000);
        U64(actor + 0x1000 + addr::kComponentLife, actor + 0x2000);
        U64(actor + 0x2000 + addr::kLifeValue, actor + 0x3000);
        U64(actor + 0x2000 + addr::kLifeMax, actor + 0x3100);
        S32(actor + 0x3000 + addr::kLifeNumber, life);
        S32(actor + 0x3100 + addr::kLifeNumber, max);
    }
};

bool Near(double a, double b) { return std::fabs(a - b) < 1e-6; }

}  // namespace

TEST_CASE("local hud: the keep fit scales both ways alike, centred across and at the top of the view") {
    const auto whole = KeepFit({0, 0, 1280, 720}, 1280, 720);
    CHECK(Near(whole.sx, 1));
    CHECK(Near(whole.sy, 1));
    CHECK(Near(whole.tx, 0));
    CHECK(Near(whole.ty, 0));
    // Side by side: half size both ways (not squeezed), the HUD's 640 x 360 at the top of the left half.
    const auto left = KeepFit({0, 0, 640, 720}, 1280, 720);
    CHECK(Near(left.sx, 0.5));
    CHECK(Near(left.sy, 0.5));
    CHECK(Near(left.tx, -0.5));
    CHECK(Near(left.ty, 0.5));
    // Stacked: half size, centred across the top half.
    const auto top = KeepFit({0, 0, 1280, 360}, 1280, 720);
    CHECK(Near(top.sx, 0.5));
    CHECK(Near(top.sy, 0.5));
    CHECK(Near(top.tx, 0));
    CHECK(Near(top.ty, 0.5));
    // The fit applied to an orthographic HUD row: x = 0 (left edge) lands on the view's left edge.
    float r0[4] = {2.0f / 3840, 0, 0, -1}, r1[4] = {0, -2.0f / 2160, 0, 1};
    CoopLocalSplit::ApplyFit(r0, r1, left);
    CHECK(r0[3] == doctest::Approx(-1.0));            // (clip x of HUD x 0: the picture's left edge)
    CHECK(r0[0] * 3840 + r0[3] == doctest::Approx(0.0));   // (HUD x 3840: the divider, clip 0)
    CHECK(r1[3] == doctest::Approx(1.0));             // (HUD y 0: the top)
    CHECK(r1[1] * 2160 + r1[3] == doctest::Approx(0.0));   // (HUD y 2160: half way down)
    // Unusable: as the whole picture.
    CHECK(Near(KeepFit({0, 0, 0, 720}, 1280, 720).sx, 1));
}

TEST_CASE("local hud: the fit switch keeps unless stretch, and stretch is the earlier fit") {
    CHECK((FitFrom(nullptr) == FitMode::Keep));
    CHECK((FitFrom("keep") == FitMode::Keep));
    CHECK((FitFrom("1") == FitMode::Keep));
    CHECK((FitFrom("stretch") == FitMode::Stretch));
    const CoopLocalLayout::Rect left{0, 0, 640, 720};
    const auto old = CoopLocalSplit::HudFit(left, 1280, 720);
    const auto s = P1Fit(left, 1280, 720, FitMode::Stretch);
    CHECK(Near(s.sx, old.sx));
    CHECK(Near(s.sy, old.sy));
    CHECK(Near(s.tx, old.tx));
    CHECK(Near(s.ty, old.ty));
    CHECK((Near(P1Fit(left, 1280, 720, FitMode::Keep).sy, 0.5)));
}

TEST_CASE("local hud: switches, player 2's HUD and its buttons on unless 0") {
    CHECK(P2On(nullptr));
    CHECK(P2On("1"));
    CHECK_FALSE(P2On("0"));
    CHECK(ButtonsOn(nullptr));
    CHECK_FALSE(ButtonsOn("0"));
}

TEST_CASE("local hud: the HUD box is the game's 16:9 HUD as large as fits, centred across, at the top") {
    CHECK(HudBox({0, 0, 1920, 1080}, 1920, 1080) == Box{0, 0, 1920, 1080});
    CHECK(HudBox({960, 0, 960, 1080}, 1920, 1080) == Box{960, 0, 960, 540});
    CHECK(HudBox({0, 540, 1920, 540}, 1920, 1080) == Box{480, 540, 960, 540});
    CHECK(HudBox({0, 0, 0, 1080}, 1920, 1080) == Box{});
}

TEST_CASE("local hud: player 2's view is the rest of the picture beside or below player 1's") {
    const auto side = P2View(0, 0, 640, 720, 1920, 1080);
    REQUIRE(side);
    CHECK(*side == Box{960, 0, 960, 1080});
    const auto stacked = P2View(0, 0, 1280, 360, 1920, 1080);
    REQUIRE(stacked);
    CHECK(*stacked == Box{0, 540, 1920, 540});
    CHECK_FALSE(P2View(0, 0, 1280, 720, 1920, 1080));   // (one view: no player 2's HUD)
    CHECK_FALSE(P2View(0, 0, 640, 360, 1920, 1080));    // (a quarter: later)
    CHECK_FALSE(P2View(0, 0, 0, 0, 1920, 1080));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(P2View(0, 0, nan, 720, 1920, 1080));
    CHECK_FALSE(P2View(0, 0, 640, 720, 0, 1080));
}

TEST_CASE("local hud: the layer rect is read as the divider reads it") {
    Bytes m;
    m.U64(0x80020000 + 0x4e81cf0, 0x9000);
    m.U64(0x9000 + 0x28, 0x9100);
    m.U64(0x9100, 0x9200);
    for (int i = 0; i < 4; i++) m.F32(0x9200 + 0x30 + 4 * i, std::array<float, 4>{0, 0, 640, 720}[i]);
    const auto r = LayerRect(0x80020000, m.Fn());
    REQUIRE(r);
    CHECK((*r)[2] == 640.0f);
    CHECK((*r)[3] == 720.0f);
    CHECK_FALSE(LayerRect(0, m.Fn()));
    CHECK_FALSE(LayerRect(0x80020000, ReadFn{}));
    Bytes empty;
    CHECK_FALSE(LayerRect(0x80020000, empty.Fn()));
}

TEST_CASE("local hud: player 2's hearts come from its own Link's Life component") {
    Bytes m;
    m.Link(0x50000, 9, 12);
    const auto life = LifeOf(m.Fn(), 0x50000);
    REQUIRE(life);
    CHECK(life->first == 9);
    CHECK(life->second == 12);
    CHECK_FALSE(LifeOf(m.Fn(), 0));
    CHECK_FALSE(LifeOf(m.Fn(), 0x70000));   // (no such Link)
    m.Link(0x60000, 20, 12);                // (more than the max: shown as the max)
    CHECK(LifeOf(m.Fn(), 0x60000)->first == 12);
    m.Link(0x70000, 4, 0);                  // (no max: not read)
    CHECK_FALSE(LifeOf(m.Fn(), 0x70000));
    m.Link(0x80000, 4, 4 * 41);             // (more than 40 hearts: a bad read)
    CHECK_FALSE(LifeOf(m.Fn(), 0x80000));
}

TEST_CASE("local hud: item button icons by the enum's value name, bottles as a bottle, unknown as none") {
    using coop::protocol::flag_hash;
    CHECK(ItemIcon(flag_hash("Bow")) == "Weapon_Range_Bow");
    CHECK(ItemIcon(flag_hash("Hookshot")) == "Item_Hookshot");
    CHECK(ItemIcon(flag_hash("SlingShot")) == "Weapon_Range_SlingShot");
    CHECK(ItemIcon(flag_hash("DekuStick")) == "Item_DekuStick");
    CHECK(ItemIcon(flag_hash("ZoraMask")) == "Armor_Child_Mask_Zora");
    CHECK(ItemIcon(flag_hash("BottleC")) == "Item_Bottle");
    CHECK(ItemIcon(flag_hash("None")).empty());
    CHECK(ItemIcon(0).empty());
    CHECK(SwordIcon("Weapon_Sword_Kokiri") == "Weapon_Sword_Kokiri");
    CHECK(SwordIcon("Weapon_Shield_Deku").empty());
    CHECK(SwordIcon("").empty());
}

TEST_CASE("local hud: a sample reads player 2's life and the game's magic, rupees, sword and item button") {
    using coop::protocol::flag_hash;
    Bytes m;
    m.Link(0x50000, 10, 12);
    std::map<std::uint32_t, std::int32_t> ints{{hash::kMP, 300}, {hash::kMPMax, 240}, {hash::kRupees, 123}};
    std::map<std::uint32_t, std::uint32_t> enums{{hash::kItemChild, flag_hash("SlingShot")},
                                                 {hash::kItemAdult, flag_hash("Bow")}};
    Reads r;
    r.read = m.Fn();
    r.get_int = [&](std::uint32_t h) -> std::optional<std::int32_t> {
        const auto it = ints.find(h);
        return it == ints.end() ? std::nullopt : std::optional(it->second);
    };
    r.get_enum = [&](std::uint32_t h) -> std::optional<std::uint32_t> {
        const auto it = enums.find(h);
        return it == enums.end() ? std::nullopt : std::optional(it->second);
    };
    r.get_string64 = [](std::uint32_t h) -> std::optional<std::string> {
        return h == hash::kEquipWeapon ? std::optional<std::string>("Weapon_Sword_Kokiri") : std::nullopt;
    };
    const Stats child = Sample(r, 0x50000, false);
    CHECK(child.life == 10);
    CHECK(child.max_life == 12);
    CHECK(child.mp_max == 240);
    CHECK(child.mp == 240);   // (clamped to the max)
    CHECK(child.rupees == 123);
    CHECK(child.sword == "Weapon_Sword_Kokiri");
    CHECK(child.item == "Weapon_Range_SlingShot");
    CHECK(Sample(r, 0x50000, true).item == "Weapon_Range_Bow");
    // No magic meter yet: no bar. No Link: no hearts. Nothing to read at all: all unknown.
    ints[hash::kMPMax] = 0;
    const Stats none = Sample(r, 0x90000, false);
    CHECK(none.mp == -1);
    CHECK(none.max_life == -1);
    const Stats blank = Sample(Reads{}, 0, false);
    CHECK(blank == Stats{});
}

TEST_CASE("local hud: the board hands the last sample over and goes stale") {
    Board b;
    const auto t0 = Board::Clock::now();
    CHECK_FALSE(b.Get(t0));
    Stats s;
    s.rupees = 5;
    b.Set(s, t0);
    REQUIRE(b.Get(t0 + std::chrono::milliseconds(500)));
    CHECK(b.Get(t0)->rupees == 5);
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(Board::kStaleMs + 1)));
    b.Clear();
    CHECK_FALSE(b.Get(t0));
    Pace p;
    int due = 0;
    for (int i = 0; i < 4 * Pace::kEvery; i++) due += p.Due() ? 1 : 0;
    CHECK(due == 4);
}

TEST_CASE("local hud: player 2's layout, hearts by quarters, the magic bar, rupees and the buttons") {
    Stats s;
    s.life = 10, s.max_life = 12;   // two and a half of three hearts
    s.mp = 120, s.mp_max = 240;
    s.rupees = 42;
    s.sword = "Weapon_Sword_Kokiri";
    s.item = "Item_Bomb";
    const Box hud{960, 0, 960, 540};   // (side by side at 1920 x 1080: u = 0.75)
    const Layout l = Place(hud, s, true, kButtonTop, nullptr, true);   // (rc2hud-6: the B button by the old switch)
    std::vector<Piece> hearts;
    for (const Piece& p : l.pieces)
        if (p.art <= Art::Heart4) hearts.push_back(p);
    REQUIRE(hearts.size() == 3);
    CHECK((hearts[0].art == Art::Heart4));
    CHECK((hearts[1].art == Art::Heart4));
    CHECK((hearts[2].art == Art::Heart2));
    CHECK(hearts[0].at.x == doctest::Approx(960 + (kHeartX - kHeartPx / 2) * 0.75));
    CHECK(hearts[1].at.x - hearts[0].at.x == doctest::Approx(kHeartStep * 0.75));
    CHECK(hearts[0].at.w == doctest::Approx(kHeartPx * 0.75));
    // Every piece inside player 2's HUD box (so never across the divider).
    for (const Piece& p : l.pieces) {
        CHECK(p.at.x >= hud.x - 4);
        CHECK(p.at.x + p.at.w <= hud.x + hud.w);
        CHECK(p.at.y >= hud.y);
        CHECK(p.at.y + p.at.h <= hud.y + hud.h);
    }
    // The magic bar: a base one level long, filled half way in segments.
    float base_w = 0, fill_w = 0;
    for (const Piece& p : l.pieces) {
        if (p.art == Art::MpBase) base_w += p.at.w;
        if (p.art == Art::MpFill) fill_w += p.at.w;
    }
    CHECK(base_w == doctest::Approx((CoopLocalMpBar::Enabled() ? CoopLocalMpBar::kLevelW : kMpLevelW) * 0.75));   // (rc2hud-25)
    CHECK(fill_w == doctest::Approx(base_w / 2).epsilon(0.01));
    REQUIRE(l.texts.size() == 1);
    CHECK(l.texts[0].s == "42");
    int icons = 0, keys = 0, bases = 0;
    for (const Piece& p : l.pieces) {
        icons += p.art == Art::Icon ? 1 : 0;
        keys += p.art == Art::KeyB ? 1 : 0;
        bases += p.art == Art::ItemBase ? 1 : 0;
    }
    CHECK(icons == 2);
    CHECK(keys == 1);
    CHECK(bases == 2);
    // Buttons off: no bases, icons or keys. Nothing known: nothing drawn.
    for (const Piece& p : Place(hud, s, false).pieces) CHECK((p.art != Art::ItemBase));
    const Layout empty = Place(hud, Stats{}, true);
    CHECK(empty.pieces.empty());
    CHECK(empty.texts.empty());
    CHECK(Place(Box{}, s, true).pieces.empty());
    // Eleven hearts: a second row under the first.
    s.life = s.max_life = 44;
    const Layout two = Place(hud, s, false);
    // (rc2hud-0) the game's row step (PlayerStatus_00 HeartPos: 60 of 3840 = 20 of the 1280 grid), not the step across
    CHECK(two.pieces[10].at.y - two.pieces[0].at.y == doctest::Approx(CoopLocalHeartsFx::RowStep() * 0.75));
    CHECK(two.pieces[10].at.x == doctest::Approx(two.pieces[0].at.x));
}

TEST_CASE("local hud: player 2's buttons go below the FPS counter in the window's top right corner") {
    const Box side{960, 0, 960, 540}, stacked{480, 540, 960, 540};
    CHECK(ButtonTop(side, 1920, true) == doctest::Approx(kButtonTopLow));
    CHECK(ButtonTop(side, 1920, false) == doctest::Approx(kButtonTop));
    CHECK(ButtonTop(stacked, 1920, true) == doctest::Approx(kButtonTop));
    CHECK(ButtonTop(Box{0, 0, 960, 540}, 1920, true) == doctest::Approx(kButtonTop));
    CHECK(ButtonsLowOn(nullptr));
    CHECK_FALSE(ButtonsLowOn("0"));
    Stats s;
    s.sword = "Weapon_Sword_Kokiri";
    s.item = "Item_Bomb";   // (rc2hud-6: no B button by default, so the item button is the one placed)
    const Layout low = Place(side, s, true, ButtonTop(side, 1920, true));
    bool any = false;
    for (const Piece& p : low.pieces) {
        any = true;
        CHECK(p.at.y >= 75.0f);   // (the counter: about 70 px of 1080)
        CHECK(p.at.y + p.at.h <= side.y + side.h);
        CHECK(p.at.x + p.at.w <= side.x + side.w);
    }
    CHECK(any);
}

TEST_CASE("local hud: player 2's B button follows its own Link, hidden in an event, dimmed when it cannot swing") {
    CHECK(BRulesOn(nullptr));
    CHECK(BRulesOn("1"));
    CHECK_FALSE(BRulesOn("0"));
    CHECK((BOf(false, std::nullopt) == BLook::shown));   // (nothing read: as before)
    CHECK((BOf(true, std::nullopt) == BLook::hidden));
    CHECK((BOf(true, std::string_view("Wait")) == BLook::hidden));
    for (const char* a : {"Wait", "Walk", "Run", "EvtWait", "HorseAccess", "DismountHorse", "Heavy_Swim_Move",
                          "HeavySwimWait", "Jump", "HoldItem"})
        CHECK_MESSAGE((BOf(false, std::string_view(a)) == BLook::shown), a);
    for (const char* a : {"SwimWait", "SwimMove", "SwimDive", "SwimHangClimb", "EvtSwimTurn", "Float_N", "ClimbMove",
                          "ClimbWait", "LadderUp", "LadderWait", "CliffHold", "CliffHoldJump", "Jump_Clamber",
                          "LiftWait", "LiftUp", "Grab", "GrabWait", "HorseMove", "HorseWait", "Evt_Horse_Talk_N",
                          "RideonRunHorse", "RideOnDirectHorse"})
        CHECK_MESSAGE((BOf(false, std::string_view(a)) == BLook::dim), a);
    for (const char* a : {"OcarinaReadyStart", "DemoOcarina", "Ocarina_Adult_B_lp"})
        CHECK_MESSAGE((BOf(false, std::string_view(a)) == BLook::hidden), a);
    CHECK(Dimmed(0xFFFFFFFFu) == 0x46FFFFFFu);   // 70 of 255
    CHECK(Dimmed(kBaseTint) == ((((0xB4u * 70u + 127u) / 255u) << 24)));
    CHECK(Dimmed(0x00123456u) == 0x00123456u);
}

TEST_CASE("local hud: the B button dimmed or hidden in player 2's layout, the item button only hidden with it") {
    const Box hud{960, 0, 960, 540};
    Stats s;
    s.sword = "Weapon_Sword_Kokiri";
    s.item = "Item_Bomb";
    const auto count = [](const Layout& l, Art a) {
        int n = 0;
        for (const Piece& p : l.pieces) n += p.art == a ? 1 : 0;
        return n;
    };
    const Layout shown = Place(hud, s, true, kButtonTop, nullptr, true);   // (rc2hud-6: the old B button)
    CHECK(count(shown, Art::ItemBase) == 2);
    CHECK(count(shown, Art::KeyB) == 1);
    for (const Piece& p : shown.pieces)
        if (p.art == Art::KeyB) CHECK(p.tint == 0xFFFFFFFFu);
    s.b = BLook::dim;
    const Layout dim = Place(hud, s, true, kButtonTop, nullptr, true);   // (rc2hud-6: the old B button)
    CHECK(count(dim, Art::ItemBase) == 2);
    for (const Piece& p : dim.pieces) {
        if (p.art == Art::KeyB) CHECK(p.tint == Dimmed(0xFFFFFFFFu));
        if (p.art == Art::Icon && p.icon == "Weapon_Sword_Kokiri") CHECK(p.tint == Dimmed(0xFFFFFFFFu));
        if (p.art == Art::Icon && p.icon == "Item_Bomb") CHECK(p.tint == 0xFFFFFFFFu);   // (the item button's own)
    }
    s.b = BLook::hidden;
    const Layout hidden = Place(hud, s, true, kButtonTop, nullptr, true);   // (rc2hud-6: the old B button)
    CHECK(count(hidden, Art::ItemBase) == 0);
    CHECK(count(hidden, Art::KeyB) == 0);
    CHECK(count(hidden, Art::Icon) == 0);
    CHECK(count(hidden, Art::Heart4) + count(hidden, Art::Heart0) + count(hidden, Art::Heart1) +
              count(hidden, Art::Heart2) + count(hidden, Art::Heart3) ==
          count(shown, Art::Heart4) + count(shown, Art::Heart0) + count(shown, Art::Heart1) +
              count(shown, Art::Heart2) + count(shown, Art::Heart3));
}

TEST_CASE("P2 HUD resolves only the assigned valid bottle and follows changes in its contents") {
    using coop::protocol::flag_hash;
    struct Flags {
        std::uint32_t valid_key{}, item_key{};
        std::optional<bool> valid;
        std::optional<std::uint32_t> item;
        auto get_bool(std::uint32_t key) const { return key == valid_key ? valid : std::nullopt; }
        auto get_enum(std::uint32_t key) const { return key == item_key ? item : std::nullopt; }
    };
    for (const char* name : {"BottleA", "BottleB", "BottleC", "BottleD", "BottleE"}) {
        const auto slot = flag_hash(name);
        const auto path = std::string("PlayerStatus.AssignableItem.BottleInfo.") + name;
        Flags f{flag_hash(path + ".IsValid"), flag_hash(path + ".BottleItem"), true, flag_hash("RedPotion")};
        CHECK(BottleIcon(slot, f) == "Item_Bottle_RedPotion");
        CHECK(BottleIcon(flag_hash(name[6] == 'A' ? "BottleB" : "BottleA"), f) == "Item_Bottle");
        f.valid = false;
        CHECK(BottleIcon(slot, f) == "Item_Bottle");
        f.valid.reset();
        CHECK(BottleIcon(slot, f) == "Item_Bottle");
        f.valid = true;
        for (const char* item : {"GreenPotion", "BluePotion", "BlueFire", "Fish", "Letter",
                                 "BigPoe", "Poe", "Bug", "Fairy", "HalfMilk"}) {
            f.item = flag_hash(item);
            CHECK(BottleIcon(slot, f) == std::string("Item_Bottle_") + item);
        }
        f.item = flag_hash("MaxMilk");
        CHECK(BottleIcon(slot, f) == "Item_Bottle_Milk");
        f.item = flag_hash("Empty");
        CHECK(BottleIcon(slot, f) == "Item_Bottle");
        f.item.reset();
        CHECK(BottleIcon(slot, f) == "Item_Bottle");
    }
}
