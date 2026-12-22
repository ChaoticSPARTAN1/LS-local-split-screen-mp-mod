// Tests for the d-pad's up (mask) and down (boots) slots in split screen (stream rc2hud-2,
// lichii/hook/coop_local_dpad_ud.h) and how they compose with rc2ui-hud2's row (coop_local_dpad_row.h).
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_dpad_row.h"
#include "coop_local_dpad_ud.h"

namespace {

using CoopLocalHud::Box;
using CoopLocalDpadUd::Kind;
using CoopLocalDpadUd::Mode;
using CoopLocalDpadUd::Reads;

Reads Kid(std::string head = "", std::string boot = "") {
    Reads r;
    r.head = std::move(head), r.boot = std::move(boot), r.adult = false;
    return r;
}
Reads Adult(std::string head = "", std::string boot = "") {
    Reads r = Kid(std::move(head), std::move(boot));
    r.adult = true;
    return r;
}

TEST_CASE("d-pad slots: switches") {
    // (fix round 1, review B1) "auto" by default: photo 2 shows an assigned mask that Link is not wearing.
    CHECK(CoopLocalDpadUd::ModeFrom(nullptr) == Mode::automatic);
    CHECK(CoopLocalDpadUd::ModeFrom("") == Mode::automatic);
    CHECK(CoopLocalDpadUd::ModeFrom("auto") == Mode::automatic);
    CHECK(CoopLocalDpadUd::ModeFrom("worn") == Mode::worn);
    CHECK(CoopLocalDpadUd::ModeFrom("0") == Mode::off);
    CHECK(std::string(CoopLocalDpadUd::NameOf(Mode::automatic)) == "auto");
    CHECK(std::string(CoopLocalDpadUd::NameOf(Mode::worn)) == "worn");
    CHECK(std::string(CoopLocalDpadUd::NameOf(Mode::off)) == "0");
    // (review B2) player 1's slots follow his module row (rc2hud-1) unless switched off.
    CHECK(CoopLocalDpadUd::P1From(nullptr));
    CHECK(CoopLocalDpadUd::P1From("1"));
    CHECK_FALSE(CoopLocalDpadUd::P1From("0"));
    CHECK_FALSE(CoopLocalDpadUd::GlowFrom(nullptr));   // (photo 2: a plain dark badge)
    CHECK(CoopLocalDpadUd::GlowFrom("1"));
    using CoopLocalDpadUd::Push;
    CHECK(CoopLocalDpadUd::PushFrom(nullptr) == Push::slot);
    CHECK(CoopLocalDpadUd::PushFrom("slot") == Push::slot);
    CHECK(CoopLocalDpadUd::PushFrom("old") == Push::old);
    CHECK(CoopLocalDpadUd::PushFrom("25") == Push::fixed25);
}

TEST_CASE("d-pad slots: the magic bar's push, review B4 (15, 10 more only with the up slot)") {
    using CoopLocalDpadUd::MpRowPush;
    using CoopLocalDpadUd::Push;
    const float old = CoopLocalHud::kMpGap + CoopLocalHud::kMpH;
    CHECK(CoopLocalDpadUd::kMpPushOld == doctest::Approx(15.0f));
    CHECK(MpRowPush(Push::slot, false) == doctest::Approx(old));   // (magic, no mask: rc2ui-hud2's reviewed row)
    CHECK(MpRowPush(Push::slot, true) == doctest::Approx(25.0f));  // (magic + up slot: photo 2)
    CHECK(MpRowPush(Push::old, true) == doctest::Approx(old));
    CHECK(MpRowPush(Push::old, false) == doctest::Approx(old));
    CHECK(MpRowPush(Push::fixed25, false) == doctest::Approx(25.0f));
    // Both photos fit: photo 1 (no magic, no mask) the row at kRowY, photo 2 (magic, the up slot) 25 lower (121 - 96).
    CoopLocalDpadRow::State st;
    st.max_life = 12;
    st.mp_push = MpRowPush(Push::slot, false);
    const float photo1 = CoopLocalDpadRow::RowY(st);
    CHECK(photo1 == doctest::Approx(CoopLocalDpadRow::kRowY));
    st.mp_max = 48, st.mp_push = MpRowPush(Push::slot, true);
    CHECK(CoopLocalDpadRow::RowY(st) - photo1 == doctest::Approx(121.0f - 96.0f));
    // No magic: no push at all, slot or not (RowY adds it only with the bar).
    st.mp_max = -1;
    CHECK(CoopLocalDpadRow::RowY(st) == doctest::Approx(photo1));
    // LICHII_COOP_LOCAL_DPAD_UD=0: no slots, so the push is rc2ui-hud2's exactly.
    const auto none = CoopLocalDpadUd::SlotsOf(Kid("Armor_Child_Mask_Bunny"), Mode::off);
    CHECK(MpRowPush(Push::slot, none.up.has_value()) == doctest::Approx(old));
}

TEST_CASE("d-pad slots: which pieces") {
    CHECK(CoopLocalDpadUd::IsMask("Armor_Child_Mask_Bunny"));
    CHECK(CoopLocalDpadUd::IsMask("Armor_Child_Mask_Amiibo1"));
    CHECK_FALSE(CoopLocalDpadUd::IsMask("Armor_Child_Mask_"));
    CHECK_FALSE(CoopLocalDpadUd::IsMask("Armor_Adult_HoverBoot"));
    CHECK_FALSE(CoopLocalDpadUd::IsMask("Armor_Child_Gauntlet_Goron"));
    CHECK(CoopLocalDpadUd::IsBoot("Armor_Adult_HoverBoot"));
    CHECK(CoopLocalDpadUd::IsBoot("Armor_Adult_HeavyBoot"));
    CHECK_FALSE(CoopLocalDpadUd::IsBoot("Armor_Adult_Normal"));   // (the Kokiri Boots: no slot)
    CHECK_FALSE(CoopLocalDpadUd::IsBoot(""));
}

TEST_CASE("d-pad slots: a kid's worn mask fills the up slot, an adult's worn boots the down slot") {
    auto s = CoopLocalDpadUd::SlotsOf(Kid("Armor_Child_Mask_Bunny"), Mode::worn);
    REQUIRE(s.up);
    CHECK(s.up->kind == Kind::up);
    CHECK(s.up->piece == "Armor_Child_Mask_Bunny");
    CHECK(s.up->worn);
    CHECK_FALSE(s.down);
    s = CoopLocalDpadUd::SlotsOf(Adult("", "Armor_Adult_HeavyBoot"), Mode::worn);
    CHECK_FALSE(s.up);
    REQUIRE(s.down);
    CHECK(s.down->piece == "Armor_Adult_HeavyBoot");
    CHECK(s.down->kind == Kind::down);
    // Nothing worn, the Kokiri Boots, a name that is no mask: none (as the rounds' saves: the game shows none).
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(Kid(), Mode::worn).Any());
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(Adult("", "Armor_Adult_Normal"), Mode::worn).Any());
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(Kid("Weapon_Sword_Kokiri"), Mode::worn).Any());
}

TEST_CASE("d-pad slots: the other age's kept flag shows nothing") {
    // A kid back from the future keeps EquipBoot (docs/puppet.md): no boots on him, no down slot.
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(Kid("", "Armor_Adult_HoverBoot"), Mode::worn).Any());
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(Kid("", "Armor_Adult_HoverBoot"), Mode::automatic).Any());
    // An adult with a mask name left in EquipHeadArmor: no up slot.
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(Adult("Armor_Child_Mask_Keaton"), Mode::worn).Any());
    // A kid with both: the mask only.
    const auto s = CoopLocalDpadUd::SlotsOf(Kid("Armor_Child_Mask_Zora", "Armor_Adult_HeavyBoot"), Mode::worn);
    CHECK(s.up);
    CHECK_FALSE(s.down);
}

TEST_CASE("d-pad slots: auto also shows a remembered piece from the unnamed String64s, worn and off do not") {
    Reads r = Kid();
    r.a = "Armor_Child_Mask_Bunny";
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(r, Mode::worn).Any());
    auto s = CoopLocalDpadUd::SlotsOf(r, Mode::automatic);
    REQUIRE(s.up);
    CHECK(s.up->piece == "Armor_Child_Mask_Bunny");
    CHECK_FALSE(s.up->worn);
    // The worn piece comes first; the second unnamed one is read too; a wrong kind is skipped.
    r.head = "Armor_Child_Mask_Skull";
    s = CoopLocalDpadUd::SlotsOf(r, Mode::automatic);
    REQUIRE(s.up);
    CHECK(s.up->piece == "Armor_Child_Mask_Skull");
    CHECK(s.up->worn);
    Reads q = Adult();
    q.a = "Armor_Child_Mask_Bunny", q.b = "Armor_Adult_HoverBoot";
    s = CoopLocalDpadUd::SlotsOf(q, Mode::automatic);
    CHECK_FALSE(s.up);
    REQUIRE(s.down);
    CHECK(s.down->piece == "Armor_Adult_HoverBoot");
    CHECK_FALSE(CoopLocalDpadUd::SlotsOf(Kid("Armor_Child_Mask_Bunny"), Mode::off).Any());
}

TEST_CASE("d-pad slots: placed over and under the d-pad mark, as the game's layout and ChaoticSPARTAN1's photo 2") {
    const Box hud{960, 0, 960, 540};
    const float u = 540.0f / 720.0f;
    const float cross_x = hud.x + CoopLocalDpadRow::kCrossX * u, row_y = hud.y + 160.0f * u;
    CoopLocalDpadUd::Slots s;
    s.up = CoopLocalDpadUd::Slot{Kind::up, "Armor_Child_Mask_Bunny", true};
    auto pics = CoopLocalDpadUd::Place(hud, cross_x, row_y, s, false);
    REQUIRE(pics.size() == 2);   // the badge, then the icon over it
    CHECK(pics[0].file == "dpad-slot-base.png");
    CHECK(pics[0].tint == CoopLocalDpadUd::kBadgeTint);
    CHECK(pics[1].file == "icons/Armor_Child_Mask_Bunny.png");
    CHECK(pics[1].tint == 0xFFFFFFFFu);
    // Straight over the d-pad mark, 42.7 grid units above the row (photo 2: 43).
    CHECK(pics[0].at.x + pics[0].at.w * 0.5f == doctest::Approx(cross_x));
    CHECK(row_y - (pics[0].at.y + pics[0].at.h * 0.5f) == doctest::Approx(CoopLocalDpadUd::kUpAbove * u));
    CHECK(CoopLocalDpadUd::kUpAbove == doctest::Approx(43.0f).epsilon(0.02));
    // Sizes as photo 2 sees them: the badge's shape (0.80 of its picture) 48.5 across, the hood (0.57 of its square) 38.
    CHECK(CoopLocalDpadUd::kBadgeW * 0.80f == doctest::Approx(48.5f).epsilon(0.03));
    CHECK(CoopLocalDpadUd::kIconPx * 0.57f == doctest::Approx(38.0f).epsilon(0.03));
    CHECK(pics[0].at.w == doctest::Approx(CoopLocalDpadUd::kBadgeW * u));
    CHECK(pics[0].at.h == doctest::Approx(CoopLocalDpadUd::kBadgeH * u));
    // The icon: its square around the badge's middle, moved as Pa_ReplaceIcon_00 (+1, -6 layout units).
    CHECK(pics[1].at.x + pics[1].at.w * 0.5f == doctest::Approx(cross_x + CoopLocalDpadUd::kIconDx * u));
    CHECK(pics[1].at.y + pics[1].at.h * 0.5f == doctest::Approx(pics[0].at.y + pics[0].at.h * 0.5f + CoopLocalDpadUd::kIconDy * u));
    // The badge's seen bottom (its picture's shape ends 9 of 139 rows above the picture's) stays above the d-pad's top dot.
    const float badge_bottom = pics[0].at.y + pics[0].at.h * (130.0f / 139.0f);
    const float top_dot = row_y - CoopLocalDpadRow::kCrossPx * (0.32f + 0.2f) * u;
    CHECK(badge_bottom < top_dot);
    // The down slot: under the row, 48 below it.
    s.up.reset();
    s.down = CoopLocalDpadUd::Slot{Kind::down, "Armor_Adult_HoverBoot", true};
    pics = CoopLocalDpadUd::Place(hud, cross_x, row_y, s, false);
    REQUIRE(pics.size() == 2);
    CHECK((pics[0].at.y + pics[0].at.h * 0.5f) - row_y == doctest::Approx(CoopLocalDpadUd::kDownBelow * u));
    CHECK(pics[0].at.y > row_y + CoopLocalDpadRow::kCrossPx * (0.32f + 0.2f) * u);   // (the whole pane under the dots)
    CHECK(pics[1].file == "icons/Armor_Adult_HoverBoot.png");
    // No usable box: nothing.
    CHECK(CoopLocalDpadUd::Place(Box{}, cross_x, row_y, s, false).empty());
}

TEST_CASE("d-pad slots: a piece not worn is muted, a worn one full colour (review B1, photo 2) [guess tint]") {
    const Box hud{0, 0, 1280, 720};
    CoopLocalDpadUd::Slots s;
    s.up = CoopLocalDpadUd::Slot{Kind::up, "Armor_Child_Mask_Bunny", false};
    auto pics = CoopLocalDpadUd::Place(hud, 83, 144, s, false);
    REQUIRE(pics.size() == 2);
    CHECK(pics[0].tint == CoopLocalDpadUd::kBadgeTint);   // (the same plain badge)
    CHECK(pics[1].tint == CoopLocalDpadUd::kNotWornTint);
    // Darker and less yellow than full colour (photo 2's hood: R 0.82, G 0.86, B kept), fully opaque.
    const std::uint32_t t = CoopLocalDpadUd::kNotWornTint;
    CHECK((t >> 24) == 0xFFu);
    CHECK((t & 0xFFu) < 0xFFu);
    CHECK(((t >> 8) & 0xFFu) < 0xFFu);
    CHECK((t & 0xFFu) <= ((t >> 8) & 0xFFu));
    CHECK(((t >> 16) & 0xFFu) == 0xFFu);
    s.up->worn = true;
    pics = CoopLocalDpadUd::Place(hud, 83, 144, s, false);
    CHECK(pics[1].tint == 0xFFFFFFFFu);
    // The log says which.
    Reads r = Kid();
    r.b = "Armor_Child_Mask_Bunny";
    CHECK(CoopLocalDpadUd::Describe(CoopLocalDpadUd::SlotsOf(r, Mode::automatic), r).find("(not worn: an unnamed String64's, muted)") !=
          std::string::npos);
}

TEST_CASE("d-pad slots: the glow and outline only with the switch, only for a worn piece") {
    const Box hud{0, 0, 1280, 720};
    CoopLocalDpadUd::Slots s;
    s.up = CoopLocalDpadUd::Slot{Kind::up, "Armor_Child_Mask_Keaton", true};
    auto pics = CoopLocalDpadUd::Place(hud, 83, 144, s, true);
    REQUIRE(pics.size() == 4);
    CHECK(pics[0].file == "dpad-slot-base.png");
    CHECK(pics[1].file == "dpad-slot-glow.png");
    CHECK(pics[2].file == "dpad-slot-rim.png");
    CHECK(pics[3].file == "icons/Armor_Child_Mask_Keaton.png");
    CHECK(pics[1].at == pics[0].at);
    s.up->worn = false;
    CHECK(CoopLocalDpadUd::Place(hud, 83, 144, s, true).size() == 2);
    s.up->worn = true;
    CHECK(CoopLocalDpadUd::Place(hud, 83, 144, s, false).size() == 2);
}

TEST_CASE("d-pad slots: with rc2ui-hud2's row") {
    using CoopLocalDpadRow::Mode;
    CoopLocalDpadRow::State st;
    // (fix round 1) the row's own rule is unchanged: no Ocarina, no row (and so no slot: the slots are drawn with the
    // row, in both halves, as rc2hud-1's row for player 1 needs the Ocarina too); never with her HUD away.
    CHECK_FALSE(CoopLocalDpadRow::Shown(Mode::automatic, st));
    st.ocarina = "Item_Ocarina_Fairy";
    CHECK(CoopLocalDpadRow::Shown(Mode::automatic, st));
    CHECK_FALSE(CoopLocalDpadRow::Shown(Mode::off, st));
    st.b = CoopLocalHud::BLook::hidden;
    CHECK_FALSE(CoopLocalDpadRow::Shown(Mode::automatic, st));
    // The magic bar's push: rc2ui-hud2's 15 by default.
    CoopLocalDpadRow::State m;
    m.mp_max = 48;
    CHECK(CoopLocalDpadRow::RowY(m) == doctest::Approx(CoopLocalDpadRow::kRowY + CoopLocalHud::kMpGap + CoopLocalHud::kMpH));
    m.mp_push = CoopLocalDpadUd::MpRowPush(CoopLocalDpadUd::Push::slot, true);
    CHECK(CoopLocalDpadRow::RowY(m) == doctest::Approx(CoopLocalDpadRow::kRowY + 25.0f));
    m.mp_max = -1;
    CHECK(CoopLocalDpadRow::RowY(m) == doctest::Approx(CoopLocalDpadRow::kRowY));
}

TEST_CASE("d-pad slots: the up slot clears the hearts and the magic bar") {
    const Box hud{0, 0, 1280, 720};   // (u = 1: grid units)
    CoopLocalDpadUd::Slots s;
    s.up = CoopLocalDpadUd::Slot{Kind::up, "Armor_Child_Mask_Bunny", true};
    const float seen_top = 17.0f / 139.0f;   // (the badge's shape starts 17 of 139 rows down its picture)
    const float heart_bottom = CoopLocalHud::kHeartY + CoopLocalHud::kHeartPx * 0.5f;
    CoopLocalDpadRow::State st;
    st.max_life = 12;   // (one row of hearts, no magic: photo 1's spacing)
    auto pics = CoopLocalDpadUd::Place(hud, CoopLocalDpadRow::kCrossX, CoopLocalDpadRow::RowY(st), s, false);
    CHECK(pics[0].at.y + pics[0].at.h * seen_top > heart_bottom);
    st.mp_max = 48, st.mp_push = CoopLocalDpadUd::MpRowPush(CoopLocalDpadUd::Push::slot, true);   // (magic + slot: photo 2)
    pics = CoopLocalDpadUd::Place(hud, CoopLocalDpadRow::kCrossX, CoopLocalDpadRow::RowY(st), s, false);
    const float bar_bottom = heart_bottom + CoopLocalHud::kMpGap + CoopLocalHud::kMpH;
    CHECK(pics[0].at.y + pics[0].at.h * seen_top > bar_bottom);
}

TEST_CASE("d-pad slots: the log's words and the board") {
    Reads r = Kid("Armor_Child_Mask_Bunny");
    r.a = "x";
    const std::string said = CoopLocalDpadUd::Describe(CoopLocalDpadUd::SlotsOf(r, Mode::worn), r);
    CHECK(said.find("up 'Armor_Child_Mask_Bunny' (worn)") != std::string::npos);
    CHECK(said.find("down none") != std::string::npos);
    CHECK(said.find("kid") != std::string::npos);
    CHECK(said.find("0xa1f7ee2b 'x'") != std::string::npos);
    CoopLocalDpadUd::Board b;
    const auto t0 = CoopLocalDpadUd::Board::Clock::now();
    CHECK_FALSE(b.Get(t0));
    b.Set(r, t0);
    CHECK(b.Get(t0 + std::chrono::milliseconds(500)).value_or(Reads{}) == r);
    CHECK_FALSE(b.Get(t0 + std::chrono::milliseconds(CoopLocalDpadUd::Board::kStaleMs + 1)));
}

}  // namespace
