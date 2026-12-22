// Tests for the split-screen pick-up screens in the picker's half (lichii/hook/coop_local_pickup.h, stream rc2hud-9,
// HUD-INVENTORY H16, ledger B039). No game: the actor walks and the views are made up here. Credit: ChaoticSPARTAN1.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hud.h"
#include "coop_local_heart_fx.h"
#include "coop_local_heart_credit.h"
#include "coop_local_hud_anchor.h"
#include "coop_local_hud_full.h"   // (rc2-auto-7: player 1's full-size PlayerStatus_00, review 1 B1)
#include "coop_local_pickup.h"
#include "coop_local_split.h"

using namespace CoopLocalPickup;

namespace {
constexpr int kW = 1920, kH = 1080;
// Side by side: player 1 left, player 2 right. Stacked: player 1 on top.
const CoopLocalLayout::Rect kP1Side{0, 0, 960, 1080}, kP2Side{960, 0, 960, 1080};
const CoopLocalLayout::Rect kP1Stack{0, 0, 1920, 540}, kP2Stack{0, 540, 1920, 540};
const CoopLocalLayout::Rect kSide[2] = {kP1Side, kP2Side};
const CoopLocalLayout::Rect kStack[2] = {kP1Stack, kP2Stack};

bool Near(double a, double b) { return std::fabs(a - b) < 1e-6; }
bool Same(const CoopLocalSplit::Fit& a, const CoopLocalSplit::Fit& b) {
    return Near(a.sx, b.sx) && Near(a.sy, b.sy) && Near(a.tx, b.tx) && Near(a.ty, b.ty);
}
// Where a fit puts the game's whole 1920 x 1080 picture, in window pixels (the box's left, top, width, height).
struct Px {
    double x, y, w, h;
};
Px BoxOf(const CoopLocalSplit::Fit& f) {
    const double w = f.sx * kW, h = f.sy * kH;
    const double cx = (f.tx + 1.0) * 0.5 * kW, cy = (1.0 - f.ty) * 0.5 * kH;
    return {cx - w * 0.5, cy - h * 0.5, w, h};
}
Thing Rupee(std::uint64_t a, float x, float z, const char* name = "Obj_Rupee_Red") {
    return {a, KindOf(name), {x, 0.0f, z}, name};
}
Link LinkAt(int seat, float x, float z) { return {seat, {x, 0.0f, z}}; }
}  // namespace

TEST_SUITE("local pickup screens") {

TEST_CASE("first heart reads both players between pickup walks and rejects stale or contested contacts") {
    CoopLocalHeartFx::TutorialProbe probe;
    const auto heart = Rupee(42, 12, 2, "Obj_Heart");
    const auto other = Rupee(43, 0, 1, "Obj_Heart");
    V3 first{4, 0, 1}, second{12, 0, 4};
    const auto read = [&](std::uint64_t at, void* out, std::size_t n) {
        if ((at != 0x131c && at != 0x231c) || n != sizeof(V3)) return false;
        std::memcpy(out, (at == 0x131c ? first : second).data(), n);
        return true;
    };
    probe.Observe({0x1000, 0x2000}, {heart, other, Rupee(44, 12, 2)}, 1000);
    CHECK(probe.Sample(1000, read).seat == -1);
    second[2] = 2.6f;
    const auto accepted = probe.Sample(1050, read);
    CHECK(accepted.seat == 1);
    CHECK(accepted.hearts == std::vector<std::uint64_t>{42});
    CHECK(probe.Sample(999, read).seat == -1);
    CHECK(probe.Sample(1201, read).seat == -1);
    first = second;
    CHECK(probe.Sample(1070, read).seat == -1);
    first = other.pos;
    CHECK(probe.Sample(1080, read).seat == -1);
    second = {12, 0, 4};
    CHECK(probe.Sample(1090, read).seat == 0);
    probe.Clear();
    CHECK(probe.Sample(1100, read).seat == -1);
    CHECK(accepted.seat == 1);
}

TEST_CASE("ordinary recovery records only a unique isolated ground heart at native credit") {
    TutorialContact contact;
    const std::vector<Link> seats{LinkAt(1, 12, 2), LinkAt(0, 0, 1)};
    const auto heart = Rupee(42, 12, 2, "Obj_Heart");
    contact.Observe({heart}, seats, 1000);
    contact.Observe({}, seats, 1100);
    CHECK(contact.SoleHeart(1110, 1) == 42);
    CHECK(contact.SoleHeart(1110, 0) == 0);
    CHECK(contact.SoleHeart(1201, 1) == 0);
    SUBCASE("second collector") { contact.Observe({heart, Rupee(43, 0, 1)}, seats, 1150); }
    SUBCASE("different heart") { contact.Observe({Rupee(43, 12, 2, "Obj_Heart")}, seats, 1150); }
    SUBCASE("competing pickup") { contact.Observe({heart, Rupee(43, 12, 2)}, seats, 1150); }
    CHECK(contact.SoleHeart(1180, 1) == 0);
}

TEST_CASE("recovery tutorial matches a disappearance from the initiating player's isolated contact list") {
    TutorialContact contact;
    const std::vector<Link> seats{LinkAt(1, 12, 2), LinkAt(0, 0, 1)};
    const std::vector<Thing> hearts{Rupee(40, 0, 1, "Obj_Heart"), Rupee(42, 0, 1.8f, "Obj_Heart")};
    contact.Observe(hearts, seats, 1000);
    contact.Observe(hearts, {LinkAt(0, 0, 1), LinkAt(1, 0, 1)}, 1100);
    CHECK(contact.Collector(1050) == 0);
    CHECK(contact.Hearts(1050, 0) == std::vector<std::uint64_t>{40, 42});
    CHECK(contact.Hearts(1050, 1).empty());
    CHECK(contact.Hearts(1100, 0).empty());
    CHECK(contact.Hearts(1400, 0).empty());
    Tracker tracker;
    tracker.Walk("room", hearts, seats, 1000);
    const auto taken = tracker.Walk("room", {hearts.front()}, seats, 20000);
    REQUIRE(taken.size() == 1);
    CHECK(taken[0].actor == 42);
    HealQueue queue;
    queue.Add(0, 4, false, taken[0].actor);
    CHECK(queue.Drain().actor == 42);
    queue.Add(0, 4, false, 42);
    queue.Add(1, 4, true, 40);
    CHECK(queue.Drain().actor == 0);
}

TEST_CASE("first-acquisition follow uses isolated recent contact, never a stale or tied hint") {
    const std::vector<Link> seats{LinkAt(1, 12, 2), LinkAt(0, 0, 1)};
    TutorialContact contact;
    contact.Observe({Rupee(42, 12, 1.5f)}, seats, 1000);
    contact.Observe({}, seats, 1050);
    CHECK(contact.Collector(1100) == 1);
    CHECK(contact.Collector(1201) == -1);
    contact.Observe({Rupee(43, 0, 2)}, seats, 1530);
    CHECK(contact.Collector(1540) == 0);
    contact.Observe({Rupee(43, 0, 2), Rupee(44, 12, 2)}, seats, 1550);
    CHECK(contact.Collector(1600) == -1);
    contact.Observe({Rupee(44, 12, 2)}, seats, 1800);
    contact.Observe({}, {seats[0]}, 1810);
    CHECK(contact.Collector(1820) == -1);
}

TEST_CASE("K1 the pickup actors by their romfs names, and what is not one") {
    CHECK(KindOf("Obj_Rupee_Green") == Kind::rupee);
    CHECK(KindOf("Obj_Rupee_Gold") == Kind::rupee);
    CHECK(KindOf("Obj_Rupee_Silver") == Kind::silver);
    CHECK(KindOf("Obj_RupeeToken_Silver") == Kind::silver);
    CHECK(KindOf("Obj_Token_Gold") == Kind::token);
    CHECK(KindOf("Obj_ArrowBundle_Medium") == Kind::ammo);
    CHECK(KindOf("Obj_DekuSeed") == Kind::ammo);
    CHECK(KindOf("Obj_DekuStick") == Kind::ammo);
    CHECK(KindOf("Obj_Bombchu") == Kind::ammo);
    CHECK(KindOf("Obj_Heart_Piece") == Kind::heart_piece);
    CHECK(KindOf("Obj_GerudoValley_Heart_Piece") == Kind::heart_piece);
    CHECK(KindOf("Obj_Fairy") == Kind::catchable);
    CHECK(KindOf("Animal_Insect") == Kind::catchable);
    CHECK(KindOf("Animal_Kokiri_Insect_B") == Kind::catchable);
    CHECK(KindOf("Animal_Fish_Blue") == Kind::catchable);
    // (RC3.0.3: dungeon/minigame small keys route as tokens; heart containers route as heart pieces;
    //  loose hearts track as Kind::heal for both players without routing UI screens)
    CHECK(KindOf("Obj_Dungeon_SmallKey") == Kind::token);
    CHECK(KindOf("Obj_Dungeon_SmallKey_Fire") == Kind::token);
    CHECK(KindOf("Obj_MiniGame_SmallKey") == Kind::token);
    CHECK(KindOf("Obj_Heart_Container") == Kind::heart_piece);
    CHECK(KindOf("Obj_Heart") == Kind::heal);
    CHECK(KindOf("Obj_Heart_InWater") == Kind::heal);
    CHECK(KindOf("Obj_Heart_Shootable") == Kind::heal);
    CHECK(KindOf("Obj_MagicJar_Small") == Kind::none);
    CHECK(KindOf("Player_Child") == Kind::none);
    CHECK(KindOf("Enemy_Skulltula_Gold") == Kind::none);
    CHECK(KindOf("Obj_OrnamentalRupee_Green") == Kind::none);
    CHECK(KindOf("") == Kind::none);
    CHECK(HealQuartersFor("Obj_Heart") == 4);
    CHECK(HealQuartersFor("Obj_Heart_InWater") == 4);
    CHECK(HealQuartersFor("Obj_Heart_Shootable") == 4);
    CHECK(HealQuartersFor("Obj_Fairy") == 32);
    CHECK(HealQuartersFor("Obj_Rupee_Green") == 0);
    HealQueue hq;
    hq.Add(-1, 4);
    hq.Add(4, 4);
    hq.Add(0, 0);
    CHECK(hq.Drain().total == 0);
    hq.Add(0, 4, true);
    const auto single = hq.Drain();
    CHECK(single.quarters[0] == 4);
    CHECK(single.total == 4);
    CHECK(single.isolated == 0);
    hq.Add(1, 4, true);
    hq.Add(1, 32);
    hq.Add(0, 4, true);
    const auto multiple = hq.Drain();
    CHECK(multiple.quarters[1] == 36);
    CHECK(multiple.quarters[0] == 4);
    CHECK(multiple.total == 40);
    CHECK(multiple.isolated == -1);
    hq.Add(1, 4, true);
    hq.Clear();
    const auto empty = hq.Drain();
    CHECK(empty.total == 0);
    CHECK(empty.isolated == -1);
}

TEST_CASE("K2 a bottle command, and the poses that only carry a bottle") {
    CHECK(BottleCommand("BottleSwing"));
    CHECK(BottleCommand("BottleCatchSquat"));
    CHECK(BottleCommand("DemoGetBottleContent"));
    CHECK(BottleCommand("DemoDrinkBottle"));
    CHECK(BottleCommand("DemoOutBottleFairy"));
    CHECK(BottleCommand("DemoInsertBottle"));
    CHECK_FALSE(BottleCommand("Pose_Bottle_Run"));
    CHECK_FALSE(BottleCommand("Wait_Bottle"));
    CHECK_FALSE(BottleCommand("Equip_On_Bottle"));
    CHECK_FALSE(BottleCommand("Rolling_Short_Bottle"));
    CHECK_FALSE(BottleCommand("SwimMove"));
    CHECK_FALSE(BottleCommand("Wait"));
    CHECK_FALSE(BottleCommand(""));
}

TEST_CASE("T1 a rupee gone next to player 2's Link is hers, next to player 1's his") {
    Tracker t;
    const std::vector<Link> links{LinkAt(0, 0, 0), LinkAt(1, 10, 0)};
    CHECK(t.Walk("KokiriForest_Child", {Rupee(0xa0, 10.5f, 0), Rupee(0xb0, 0.4f, 0.3f)}, links, 100).empty());   // (first walk)
    CHECK(t.Tracked() == 2);
    const auto hers = t.Walk("KokiriForest_Child", {Rupee(0xb0, 0.4f, 0.3f)}, links, 200);
    REQUIRE(hers.size() == 1);
    CHECK(hers[0].seat == 1);
    CHECK(hers[0].kind == Kind::rupee);
    CHECK(hers[0].at_ms == 200);
    CHECK(hers[0].what == "Obj_Rupee_Red");
    CHECK(hers[0].metres == doctest::Approx(0.5f));
    const auto his = t.Walk("KokiriForest_Child", {}, links, 300);
    REQUIRE(his.size() == 1);
    CHECK(his[0].seat == 0);
}

TEST_CASE("T2 the nearer Link wins, a far one takes nothing") {
    Tracker t;
    std::vector<Link> links{LinkAt(0, 0, 0), LinkAt(1, 2.0f, 0)};
    t.Walk("s", {Rupee(1, 1.2f, 0), Rupee(2, 30, 30)}, links, 0);
    const auto a = t.Walk("s", {Rupee(2, 30, 30)}, links, 33);
    REQUIRE(a.size() == 1);
    CHECK(a[0].seat == 1);   // (0.8 m from her, 1.2 m from him)
    const auto b = t.Walk("s", {}, links, 66);   // (30 m from both: it blinked out or was unloaded)
    CHECK(b.empty());
}

TEST_CASE("T3 a Link that ran on counts from the last walk's place") {
    Tracker t;
    t.Walk("s", {Rupee(1, 5, 0)}, {LinkAt(0, 0, 0), LinkAt(1, 4.5f, 0)}, 0);
    const auto a = t.Walk("s", {}, {LinkAt(0, 0, 0), LinkAt(1, 9, 0)}, 33);
    REQUIRE(a.size() == 1);
    CHECK(a[0].seat == 1);
}

TEST_CASE("T4 three or more gone in one walk is an unload, a new scene starts afresh") {
    Tracker t;
    const std::vector<Link> links{LinkAt(0, 0, 0), LinkAt(1, 1, 0)};
    t.Walk("s", {Rupee(1, 0, 0), Rupee(2, 0.5f, 0), Rupee(3, 1, 0)}, links, 0);
    CHECK(t.Walk("s", {}, links, 33).empty());
    t.Walk("s", {Rupee(4, 0, 0)}, links, 66);
    CHECK(t.Walk("t", {}, links, 99).empty());   // (another scene: the old list is not compared)
    CHECK(t.Walk("t", {}, links, 132).empty());
}

TEST_CASE("T5 an address taken by another pickup counts as the old one gone, no Link means no take") {
    Tracker t;
    const std::vector<Link> links{LinkAt(1, 0, 0)};
    t.Walk("s", {Rupee(7, 0, 0, "Obj_Token_Gold")}, links, 0);
    const auto a = t.Walk("s", {Rupee(7, 0, 0, "Obj_Rupee_Green")}, links, 33);
    REQUIRE(a.size() == 1);
    CHECK(a[0].kind == Kind::token);
    Tracker u;
    u.Walk("s", {Rupee(1, 0, 0)}, {}, 0);
    CHECK(u.Walk("s", {}, {}, 33).empty());
    // (things of no kind are never kept)
    Tracker v;
    v.Walk("s", {Thing{9, Kind::none, {0, 0, 0}, "Obj_Heart"}}, links, 0);
    CHECK(v.Tracked() == 0);
}

TEST_CASE("O1 each screen goes to its own kind's picker: her token, his rupee at the same time") {
    const std::vector<Take> recent{{1, Kind::token, 1000, 0.5f, "Obj_Token_Gold"},
                                   {0, Kind::rupee, 1200, 0.3f, "Obj_Rupee_Green"}};
    REQUIRE(OwnerTake(Screen::pick_up, recent, 1500, kShowMs));
    CHECK(OwnerTake(Screen::pick_up, recent, 1500, kShowMs)->seat == 1);
    CHECK(OwnerTake(Screen::num_display, recent, 1500, kShowMs)->seat == 0);
    CHECK(OwnerSeat(Mode::on, Screen::pick_up, recent, 1500, kShowMs) == 1);
}

TEST_CASE("O2 with nothing of its own kind the newest pickup decides, and it ends after the show time") {
    const std::vector<Take> recent{{1, Kind::ammo, 1000, 1.0f, "Obj_DekuSeed"}};
    CHECK(OwnerSeat(Mode::on, Screen::pick_up, recent, 2000, kShowMs) == 1);   // (not its kind, but the only one)
    CHECK(OwnerSeat(Mode::on, Screen::num_display, recent, 1000 + kShowMs, kShowMs) == 1);
    CHECK(OwnerSeat(Mode::on, Screen::num_display, recent, 1001 + kShowMs, kShowMs) == 0);   // (back to his view)
    CHECK(OwnerSeat(Mode::on, Screen::num_display, recent, 999, kShowMs) == 0);   // (a time from the future)
    CHECK(OwnerSeat(Mode::on, Screen::num_display, {}, 2000, kShowMs) == 0);
    const std::vector<Take> odd{{-1, Kind::rupee, 1000, 0, ""}, {1, Kind::none, 1000, 0, ""}};
    CHECK(OwnerSeat(Mode::on, Screen::num_display, odd, 1500, kShowMs) == 0);
}

TEST_CASE("O3 a newer pickup takes the screen over, the switch keeps player 1's view") {
    const std::vector<Take> recent{{1, Kind::rupee, 1000, 0.5f, "a"}, {0, Kind::rupee, 1500, 0.5f, "b"}};
    CHECK(OwnerSeat(Mode::on, Screen::num_display, recent, 1600, kShowMs) == 0);
    const std::vector<Take> hers{{1, Kind::rupee, 1000, 0.5f, "a"}};
    CHECK(OwnerSeat(Mode::p1, Screen::num_display, hers, 1100, kShowMs) == 0);
    CHECK(OwnerSeat(Mode::off, Screen::num_display, hers, 1100, kShowMs) == 0);
    // (a bottle at the same time as a token: the count rows the bottle's, the window the token's)
    const std::vector<Take> both{{0, Kind::token, 1000, 0.5f, "Obj_Token_Gold"}, {1, Kind::bottle, 1100, 0, "BottleSwing"}};
    CHECK(OwnerSeat(Mode::on, Screen::num_display, both, 1200, kShowMs) == 1);
    CHECK(OwnerSeat(Mode::on, Screen::pick_up, both, 1200, kShowMs) == 0);
}

TEST_CASE("F1 side by side: the count rows at the top right of the picker's half, the window just above its middle") {
    // player 2's half: the whole HUD at half scale in her top 960 x 540 (the rows are at its right already)
    const Px n2 = BoxOf(FitIn(Screen::num_display, kP2Side, kW, kH, CoopLocalHud::FitMode::Keep));
    CHECK(n2.x == doctest::Approx(960));
    CHECK(n2.y == doctest::Approx(0));
    CHECK(n2.w == doctest::Approx(960));
    CHECK(n2.h == doctest::Approx(540));
    // the window: the box in the middle of her half (y 270..810), so its N_Pos_00 (+140 of 2160) is at y 505 of 1080
    const Px w2 = BoxOf(FitIn(Screen::pick_up, kP2Side, kW, kH, CoopLocalHud::FitMode::Keep));
    CHECK(w2.x == doctest::Approx(960));
    CHECK(w2.y == doctest::Approx(270));
    const double window_y = w2.y + (1080.0 - 140.0) / 2160.0 * w2.h;
    CHECK(window_y == doctest::Approx(505));
    CHECK(window_y < 540.0);   // (just above her half's middle, as it is just above the whole screen's)
    CHECK(window_y > 450.0);
    const Px w1 = BoxOf(FitIn(Screen::pick_up, kP1Side, kW, kH, CoopLocalHud::FitMode::Keep));
    CHECK(w1.x == doctest::Approx(0));
    CHECK(w1.y == doctest::Approx(270));
}

TEST_CASE("F2 side by side, not full size: player 1's count rows stay exactly where hudfit's top box had them") {
    const auto before = CoopLocalHudAnchor::P1FitFor(kP1Side, kW, kH, CoopLocalHud::FitMode::Keep, kNumDisplayScreen, true);
    CHECK(Same(FitIn(Screen::num_display, kP1Side, kW, kH, CoopLocalHud::FitMode::Keep), before));
    // (the window did move: from the top box to the middle)
    const auto old_window = CoopLocalHudAnchor::P1FitFor(kP1Side, kW, kH, CoopLocalHud::FitMode::Keep, kPickUpScreen, true);
    CHECK_FALSE(Same(FitIn(Screen::pick_up, kP1Side, kW, kH, CoopLocalHud::FitMode::Keep), old_window));
    CHECK(BoxOf(old_window).y == doctest::Approx(0));
}

TEST_CASE("F3 stacked: the rows at the right of the picker's view, the window in its middle") {
    const Px n1 = BoxOf(FitIn(Screen::num_display, kP1Stack, kW, kH, CoopLocalHud::FitMode::Keep));
    CHECK(n1.x == doctest::Approx(960));
    CHECK(n1.y == doctest::Approx(0));
    const Px w2 = BoxOf(FitIn(Screen::pick_up, kP2Stack, kW, kH, CoopLocalHud::FitMode::Keep));
    CHECK(w2.x == doctest::Approx(480));
    CHECK(w2.y == doctest::Approx(540));
    CHECK(w2.w == doctest::Approx(960));
    // (the stretch fit: the whole view, as player 1's stretch fit)
    CHECK(Same(FitIn(Screen::pick_up, kP2Stack, kW, kH, CoopLocalHud::FitMode::Stretch),
               CoopLocalHud::P1Fit(kP2Stack, kW, kH, CoopLocalHud::FitMode::Stretch)));
}

TEST_CASE("F4 the view for a seat, and player 1's when hers is not there") {
    CHECK(&ViewFor(1, kP1Side, kSide, 2) == &kSide[1]);
    CHECK(&ViewFor(0, kP1Side, kSide, 2) == &kP1Side);
    CHECK(&ViewFor(1, kP1Side, kSide, 1) == &kP1Side);
    CHECK(&ViewFor(2, kP1Side, kSide, 2) == &kP1Side);
    CHECK(&ViewFor(1, kP1Side, nullptr, 2) == &kP1Side);
    const CoopLocalLayout::Rect empty[2] = {kP1Side, {}};
    CHECK(&ViewFor(1, kP1Side, empty, 2) == &kP1Side);
}

TEST_CASE("F5 the screens are the game's HUD screens the site fits, and hudfit's table does not name them") {
    CHECK(ScreenOf(kNumDisplayScreen) == Screen::num_display);
    CHECK(ScreenOf(kPickUpScreen) == Screen::pick_up);
    CHECK_FALSE(ScreenOf(0x84c0b710));   // (PlayerStatus_00)
    CHECK_FALSE(ScreenOf(0x84c09da8));   // (NumDisplayMiniGame_00: a minigame's, ledger B041)
    CHECK(CoopLocalHudAnchor::ScreenOf(kNumDisplayScreen) == nullptr);
    CHECK(CoopLocalHudAnchor::ScreenOf(kPickUpScreen) == nullptr);
    CHECK_FALSE(CoopLocalSplit::KeepsWhole(kNumDisplayScreen));
    CHECK_FALSE(CoopLocalSplit::KeepsWhole(kPickUpScreen));
    CHECK(std::string(LayoutOf(Screen::num_display)) == "NumDisplay_00");
    CHECK(std::string(LayoutOf(Screen::pick_up)) == "PickUpWin_00");
}

TEST_CASE("B1 the board: a bottle command is one take moved on, the oldest go, the count rows' seat goes stale") {
    Board b;
    b.Add({1, Kind::bottle, 100, 0, "BottleSwing"});
    b.Add({1, Kind::bottle, 200, 0, "BottleSwing"});
    REQUIRE(b.Recent().size() == 1);
    CHECK(b.Recent()[0].at_ms == 200);
    CHECK(SinceOf(b.Recent()[0]) == 100);   // (review 1, S2: its start kept)
    b.Add({0, Kind::bottle, 250, 0, "BottleSwing"});   // (his own)
    CHECK(b.Recent().size() == 2);
    for (int i = 0; i < 40; i++) b.Add({0, Kind::rupee, 300 + i, 0.1f, "Obj_Rupee_Green"});
    CHECK(b.Recent().size() == Board::kKeep);
    CHECK(b.Recent().back().at_ms == 339);
    b.Clear();
    CHECK(b.Recent().empty());
    CHECK(b.NumDisplaySeat(1000) == -1);
    b.SetNumDisplay(1, 1000);
    CHECK(b.NumDisplaySeat(1100) == 1);
    CHECK(b.NumDisplaySeat(1000 + Board::kStaleMs + 1) == -1);   // (not fitted lately: the picture went whole)
}

TEST_CASE("S1 the switches") {
    CHECK(ModeFrom(nullptr) == Mode::on);
    CHECK(ModeFrom("1") == Mode::on);
    CHECK(ModeFrom("0") == Mode::off);
    CHECK(ModeFrom("off") == Mode::off);
    CHECK(ModeFrom("p1") == Mode::p1);
    CHECK(ShowMsFrom(nullptr) == kShowMs);
    CHECK(ShowMsFrom("2500") == 2500);
    CHECK(ShowMsFrom("50") == 1000);
    CHECK(ShowMsFrom("99999") == 15000);
    CHECK(ShowMsFrom("x") == kShowMs);
    CHECK(RupeeSwapOn(nullptr));
    CHECK_FALSE(RupeeSwapOn("0"));
}

TEST_CASE("H1 the HUD site: her pickup now puts the window in her half, and the draw thread sees the count rows there") {
    TheBoard().Clear();
    std::vector<std::string> said;
    const auto say = [&](const std::string& l) { said.push_back(l); };
    // (nothing taken: player 1's view, at the screens' own sides)
    const auto n0 = FitNow(kNumDisplayScreen, kP1Side, kSide, 2, kW, kH, CoopLocalHud::FitMode::Keep, say);
    REQUIRE(n0);
    // (rc2-auto-7 on, the tests' default: the full-size box, its right edge on his half's right edge)
    CHECK(BoxOf(*n0).x + BoxOf(*n0).w == doctest::Approx(960));
    CHECK(BoxOf(*n0).w == doctest::Approx(1920));
    CHECK_FALSE(GameCountsInP2());
    CHECK_FALSE(FitNow(0x84c0b710, kP1Side, kSide, 2, kW, kH, CoopLocalHud::FitMode::Keep, say));   // (not ours)
    CHECK_FALSE(FitNow(kPickUpScreen, kP1Side, kSide, 2, 0, 0, CoopLocalHud::FitMode::Keep, say));   // (no picture)
    TheBoard().Add({1, Kind::rupee, NowMs(), 0.6f, "Obj_Rupee_Blue"});
    const auto n1 = FitNow(kNumDisplayScreen, kP1Side, kSide, 2, kW, kH, CoopLocalHud::FitMode::Keep, say);
    REQUIRE(n1);
    CHECK(BoxOf(*n1).x + BoxOf(*n1).w == doctest::Approx(1920));   // (her half's right edge, full size)
    CHECK(BoxOf(*n1).w == doctest::Approx(1920));
    CHECK(GameCountsInP2());
    const auto w1 = FitNow(kPickUpScreen, kP1Side, kSide, 2, kW, kH, CoopLocalHud::FitMode::Keep, say);
    REQUIRE(w1);
    CHECK(BoxOf(*w1).x == doctest::Approx(960));
    CHECK(BoxOf(*w1).y == doctest::Approx(270));
    // (her view gone from the list: player 1's, said so)
    const auto n2 = FitNow(kNumDisplayScreen, kP1Side, kSide, 1, kW, kH, CoopLocalHud::FitMode::Keep, say);
    REQUIRE(n2);
    CHECK(BoxOf(*n2).x + BoxOf(*n2).w == doctest::Approx(960));
    CHECK_FALSE(GameCountsInP2());
    REQUIRE(said.size() >= 3);
    bool hers = false, unknown = false;
    for (const std::string& l : said) {
        if (l.find("NumDisplay_00 in player 2's half (top right, full size)") != std::string::npos &&
            l.find("player 2 took Obj_Rupee_Blue (rupee, 0.6 m)") != std::string::npos)
            hers = true;
        if (l.find("her view is not known") != std::string::npos) unknown = true;
    }
    CHECK(hers);
    CHECK(unknown);
    TheBoard().Clear();
}

// ---- Review 1, B1: with rc2-auto-7's full-size HUD ------------------------------------------------------------------
namespace {
// A fit's box in a window of w x h pixels (BoxOf above, for any size).
Px BoxIn(const CoopLocalSplit::Fit& f, double w, double h) {
    const double bw = f.sx * w, bh = f.sy * h;
    const double cx = (f.tx + 1.0) * 0.5 * w, cy = (1.0 - f.ty) * 0.5 * h;
    return {cx - bw * 0.5, cy - bh * 0.5, bw, bh};
}
// A pane of the game's layouts (the 3840 x 2160 layout canvas, y up, centre 0,0): its centre and size.
struct Pane {
    double x, y, w, h;
};
// That pane in the window, for a screen drawn with fit `f` (the layout canvas fills the fit's box).
Px Lay(const Pane& p, const CoopLocalSplit::Fit& f, double w, double h) {
    const Px b = BoxIn(f, w, h);
    const double u = b.w / 3840.0, v = b.h / 2160.0;
    return {b.x + (p.x - p.w * 0.5 + 1920.0) * u, b.y + (1080.0 - p.y - p.h * 0.5) * v, p.w * u, p.h * v};
}
double Overlap(const Px& a, const Px& b) {
    const double w = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x);
    const double h = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
    return w > 0 && h > 0 ? w * h : 0.0;
}
bool Inside(const Px& a, const CoopLocalLayout::Rect& v) {
    return a.x >= v.x - 0.01 && a.y >= v.y - 0.01 && a.x + a.w <= v.x + v.w + 0.01 && a.y + a.h <= v.y + v.h + 0.01;
}
// From the game's layouts (romfs UI/Layout2Archive/Common, read 2026-11-21; the panes' places summed up the tree):
//  - NumDisplay_00 > N_NumDisplayFirst_00 (0, 0) / N_NumDisplaySecond_00 (0, -188) > Pa_Parts_00 (PaNumDisplay_00):
//    N_InOut_00 (-31, 82) > N_IsItem_00 > N_Base_00 (-130, 900) > P_NumBase_00 (1360, -56) 760 x 120 (the bar), and
//    > N_Content_00 (-130, 900) > N_IconPos_00 (1454, -54) 144 x 144 (the icon).
//  - PlayerStatus_00 > N_All_00 (0, 2) > N_ScaleR_00 (1920, 1078) > Pa_SelectItem_00 (-294, -258) x 0.85
//    (PaItemBtn_00: P_HUDBg_00 380 x 380): the item button; N_VRS_00 (1626, 822) marks the same centre.
Pane RowIcon(int row) { return {-31 - 130 + 1454, 82 + 900 - 54 - 188.0 * row, 144, 144}; }
Pane RowBar(int row) { return {-31 - 130 + 1360, 82 + 900 - 56 - 188.0 * row, 760, 120}; }
const Pane kItemButton{1920 - 294, 2 + 1078 - 258, 380 * 0.85, 380 * 0.85};
// The whole picture's own fit (single player: the layout canvas on the whole window).
const CoopLocalSplit::Fit kWhole{1, 1, 0, 0};
// Player 2's module item buttons (CoopLocalHudAnchor::PlaceP2 in the boxes rc2-auto-7's hud_draw gives it), in window
// pixels.
// `top`: the buttons' top (CoopLocalHud::ButtonTop: kButtonTop, or kButtonTopLow under the FPS counter's corner).
std::vector<Px> HerButtons(const CoopLocalLayout::Rect& view, float w, float h, float top) {
    const CoopLocalHud::Box v = CoopLocalHudAnchor::BoxOf(view);
    const CoopLocalHud::Box left = CoopLocalHudAnchor::P2Hud(v, w, h, true), right = CoopLocalHudAnchor::P2HudRight(v, w, h, true);
    CoopLocalHud::Stats s;
    s.max_life = 12, s.life = 12, s.rupees = 99, s.sword = "Weapon_Sword_Kokiri", s.item = "Slingshot";
    std::vector<Px> out;
    for (const auto& p : CoopLocalHudAnchor::PlaceP2(left, right, s, true, top, nullptr).pieces)
        if (p.art == CoopLocalHud::Art::ItemBase) out.push_back({p.at.x, p.at.y, p.at.w, p.at.h});
    return out;
}
}  // namespace

TEST_CASE("A1 with rc2-auto-7, the count rows take the full-size item slot's own box in each half, windowed and 4K") {
    for (const int k : {1, 2}) {
        const int w = kW * k, h = kH * k;
        const CoopLocalLayout::Rect p1{0, 0, 960 * k, 1080 * k}, p2{960 * k, 0, 960 * k, 1080 * k};
        // his half: exactly PlayerStatus_00's full-size fit (coop_local_hud_full.h StatusPlan)
        const auto plan = CoopLocalHudFull::StatusPlan(p1, w, h);
        REQUIRE(plan);
        CHECK(Same(FitIn(Screen::num_display, p1, w, h, CoopLocalHud::FitMode::Keep, true), plan->fit));
        // her half: exactly the box her module item buttons are laid out in (P2HudRight)
        const Px n2 = BoxIn(FitIn(Screen::num_display, p2, w, h, CoopLocalHud::FitMode::Keep, true), w, h);
        const CoopLocalHud::Box r = CoopLocalHudAnchor::P2HudRight(CoopLocalHudAnchor::BoxOf(p2), static_cast<float>(w),
                                                                    static_cast<float>(h), true);
        CHECK(n2.x == doctest::Approx(r.x));
        CHECK(n2.y == doctest::Approx(r.y));
        CHECK(n2.w == doctest::Approx(r.w));
        CHECK(n2.h == doctest::Approx(r.h));
        CHECK(n2.w == doctest::Approx(w));   // (the whole picture's scale)
        // the window (a middle screen) keeps the old box, as auto-7's rule: full or not, the same fit
        CHECK(Same(FitIn(Screen::pick_up, p2, w, h, CoopLocalHud::FitMode::Keep, true),
                   FitIn(Screen::pick_up, p2, w, h, CoopLocalHud::FitMode::Keep, false)));
    }
    // which switch decides each half
    CHECK(FullIn(0, true, false));
    CHECK_FALSE(FullIn(0, false, true));
    CHECK(FullIn(1, false, true));
    CHECK_FALSE(FullIn(1, true, false));
    CHECK(FullIn(2, true, false));   // (seat 3: player 1's view)
    // stacked: the full-scale box fits the view already, so full size changes nothing there
    CHECK(Same(FitIn(Screen::num_display, kP2Stack, kW, kH, CoopLocalHud::FitMode::Keep, true),
               FitIn(Screen::num_display, kP2Stack, kW, kH, CoopLocalHud::FitMode::Keep, false)));
}

TEST_CASE("A2 the count rows' icons never sit on an item slot in either half (the game's pane places), his old box did") {
    for (const int k : {1, 2}) {
        const double w = kW * k, h = kH * k;
        const CoopLocalLayout::Rect p1{0, 0, 960 * k, 1080 * k}, p2{960 * k, 0, 960 * k, 1080 * k};
        // single player (the whole picture): the icons are left of the item button; the bar's right end runs under
        // it (the game's own design: the same overlap must come back in each half, no more)
        const Px item_whole = Lay(kItemButton, kWhole, w, h);
        for (int row = 0; row < 2; row++) CHECK(Overlap(Lay(RowIcon(row), kWhole, w, h), item_whole) == 0.0);
        const double bar_whole = Overlap(Lay(RowBar(0), kWhole, w, h), item_whole);
        CHECK(bar_whole > 0.0);
        // his half: the game's item button at auto-7's full size, the game's count rows in this patch's box
        const auto plan = CoopLocalHudFull::StatusPlan(p1, static_cast<int>(w), static_cast<int>(h));
        REQUIRE(plan);
        const Px item1 = Lay(kItemButton, plan->fit, w, h);
        CHECK(Inside(item1, p1));
        const auto n1 = FitIn(Screen::num_display, p1, static_cast<int>(w), static_cast<int>(h), CoopLocalHud::FitMode::Keep, true);
        for (int row = 0; row < 2; row++) {
            const Px icon = Lay(RowIcon(row), n1, w, h), bar = Lay(RowBar(row), n1, w, h);
            CHECK(Overlap(icon, item1) == 0.0);
            CHECK(Inside(icon, p1));
            CHECK(Inside(bar, p1));   // (nothing crosses into her half)
            // exactly the whole picture's arrangement, moved left by the overhang: the same size, the same gap
            const Px icon_whole = Lay(RowIcon(row), kWhole, w, h);
            CHECK(icon.w == doctest::Approx(icon_whole.w));
            CHECK(item1.x - icon.x == doctest::Approx(item_whole.x - icon_whole.x));
            CHECK(item1.y - icon.y == doctest::Approx(item_whole.y - icon_whole.y));
        }
        CHECK(Overlap(Lay(RowBar(0), n1, w, h), item1) == doctest::Approx(bar_whole));
        // the old half-scale top box (this patch before the fix): the second row's icon lands on the full-size button
        const auto old1 = FitIn(Screen::num_display, p1, static_cast<int>(w), static_cast<int>(h), CoopLocalHud::FitMode::Keep, false);
        CHECK(Overlap(Lay(RowIcon(1), old1, w, h), item1) > 0.0);
        // her half: her module buttons (B and the item, auto-7's full-size right box, at either top), the game's rows
        const auto n2 = FitIn(Screen::num_display, p2, static_cast<int>(w), static_cast<int>(h), CoopLocalHud::FitMode::Keep, true);
        for (const float top : {CoopLocalHud::kButtonTop, CoopLocalHud::kButtonTopLow}) {
            const std::vector<Px> buttons = HerButtons(p2, static_cast<float>(w), static_cast<float>(h), top);
            // (RC2.2 join, rc2hud-6: no B button by default, LICHII_COOP_LOCAL_P2HUD_NO_B; then her item button only)
            REQUIRE(buttons.size() == (CoopLocalHud::NoBNow() ? 1u : 2u));
            for (int row = 0; row < 2; row++) {
                const Px icon = Lay(RowIcon(row), n2, w, h);
                CHECK(Inside(icon, p2));
                CHECK(Inside(Lay(RowBar(row), n2, w, h), p2));
                for (const Px& b : buttons) {
                    CHECK(Inside(b, p2));
                    CHECK(Overlap(icon, b) == 0.0);
                }
            }
        }
    }
}

TEST_CASE("R2 review 1 S2: a bottle command that plays on keeps its start, so a rupee picked after it began keeps the count rows") {
    // (player 2 drinks a potion from 900 to 1500, one sample every 50 ms, player 1 picks a rupee at 1000)
    Board b;
    for (std::int64_t t = 900; t <= 1500; t += 50) {
        b.Add({1, Kind::bottle, t, 0, "DemoDrinkBottle"});
        if (t == 1000) b.Add({0, Kind::rupee, 1000, 0.4f, "Obj_Rupee_Green"});
    }
    const std::vector<Take> recent = b.Recent();
    REQUIRE(recent.size() == 2);
    const Take& drink = recent[0].kind == Kind::bottle ? recent[0] : recent[1];
    CHECK(drink.at_ms == 1500);   // (seen last now: it still counts for the show time)
    CHECK(SinceOf(drink) == 900);   // (began before his rupee)
    CHECK(OwnerSeat(Mode::on, Screen::num_display, recent, 1500, kShowMs) == 0);   // (his rupee: his half)
    CHECK(OwnerSeat(Mode::on, Screen::num_display, recent, 1000 + kShowMs + 1, kShowMs) == 1);   // (his gone, her drink on)
    // (her bottle command began after his rupee: hers)
    Board c;
    c.Add({0, Kind::rupee, 1000, 0.4f, "Obj_Rupee_Green"});
    for (std::int64_t t = 1100; t <= 1500; t += 50) c.Add({1, Kind::bottle, t, 0, "BottleSwing"});
    CHECK(OwnerSeat(Mode::on, Screen::num_display, c.Recent(), 1500, kShowMs) == 1);
    // (a long drink: still hers while it plays, the show time counted from when it was seen last)
    Board d;
    for (std::int64_t t = 100; t <= 4000; t += 50) d.Add({1, Kind::bottle, t, 0, "DemoDrinkBottle"});
    REQUIRE(d.Recent().size() == 1);
    CHECK(OwnerSeat(Mode::on, Screen::num_display, d.Recent(), 4500, kShowMs) == 1);
    CHECK(OwnerSeat(Mode::on, Screen::num_display, d.Recent(), 4000 + kShowMs + 1, kShowMs) == 0);
    // (the same command again after a gap: a new take with its own start)
    d.Add({1, Kind::bottle, 4000 + kBottleGapMs + 1, 0, "DemoDrinkBottle"});
    REQUIRE(d.Recent().size() == 2);
    CHECK(SinceOf(d.Recent()[1]) == 4000 + kBottleGapMs + 1);
    CHECK(d.Recent()[0].since_ms == 100);
    // (a sample out of order is not merged into a newer one)
    Board e;
    e.Add({1, Kind::bottle, 1000, 0, "BottleSwing"});
    e.Add({1, Kind::bottle, 900, 0, "BottleSwing"});
    CHECK(e.Recent().size() == 2);
    // (takes with no start of their own keep the old order: the newest seen)
    CHECK(SinceOf(Take{0, Kind::rupee, 1234, 0, "x"}) == 1234);
}

TEST_CASE("R3 review 1 S3: the walk's name cache reads another actor's name again when its pointer changes, and every 16 walks") {
    const std::uint64_t a = 0x2000123450;
    int due = 0;
    for (unsigned w = 7; w < 7 + kRecheckWalks; w++) due += RecheckDue(a, w) ? 1 : 0;
    CHECK(due == 1);   // (once in each run of kRecheckWalks walks)
    unsigned first_a = 0, first_b = 0;
    for (unsigned w = 0; w < kRecheckWalks; w++) {
        if (RecheckDue(a, w)) first_a = w;
        if (RecheckDue(a + 0x10, w)) first_b = w;
    }
    CHECK(first_a != first_b);   // (neighbours staggered: not all read again on one walk)
    unsigned held = 0;
    for (unsigned w = 0; w < kRecheckWalks; w++) held += OtherStillHolds(a, w, 0xabc0, 0xabc0) ? 1 : 0;
    CHECK(held == kRecheckWalks - 1);
    const unsigned quiet = first_a + 1;   // (a walk with no re-read due)
    CHECK(OtherStillHolds(a, quiet, 0xabc0, 0xabc0));
    CHECK_FALSE(OtherStillHolds(a, quiet, 0xabc0, 0xdef0));   // (another actor at the address: read its name)
    CHECK_FALSE(OtherStillHolds(a, quiet, 0xabc0, std::nullopt));   // (unreadable: read it again)
    CHECK_FALSE(OtherStillHolds(a, first_a, 0xabc0, 0xabc0));   // (its re-read walk)
    // (the tracker then sees the drop at that address as new: a later walk without it, next to her Link, is her take)
    Tracker t;
    const std::vector<Link> links{{0, {0, 0, 0}}, {1, {10, 0, 0}}};
    t.Walk("spot", {}, links, 0);   // (the address was a bush)
    t.Walk("spot", {Rupee(a, 10.5f, 0)}, links, 33);   // (its drop now at the same address)
    const auto took = t.Walk("spot", {}, links, 66);
    REQUIRE(took.size() == 1);
    CHECK(took[0].seat == 1);
}

}  // TEST_SUITE

TEST_CASE("recovery heart: only one unambiguous contact can move a misplaced native credit") {
    using namespace CoopLocalPickup;
    const Thing heart{100, Kind::heal, {0, 0, 0}, "Obj_Heart"};
    const auto isolated = [&](float p1, float p2, float next_p2) {
        Tracker t;
        t.Walk("scene", {heart}, {{0, {p1, 0, 0}}, {1, {p2, 0, 0}}}, 100);
        const auto takes = t.Walk("scene", {}, {{0, {p1, 0, 0}}, {1, {next_p2, 0, 0}}}, 132);
        return takes.size() == 1 && takes.front().isolated;
    };
    CHECK(isolated(.7f, 3.f, 3.f));
    CHECK(isolated(3.f, .7f, .8f));
    CHECK_FALSE(isolated(.7f, .8f, 3.f));
    CHECK_FALSE(isolated(.7f, 3.f, .8f));
    CHECK_FALSE(isolated(1.9f, 3.f, 3.f));
}


TEST_CASE("A confirmed P2 recovery can move only one matching Player glow to the live collector") {
    CoopLocalHeartFx::Route route;
    const CoopLocalHeartFx::Players actors{0x1000, 0x2000};
    const Thing heart{100, Kind::heal, {}, "Obj_Heart"};
    V3 a{3, 0, 0}, b{.7f, 0, 0};
    CHECK(OnlyHeart({heart}, b, a) != nullptr);
    CHECK(OnlyHeart({heart}, a, b) == nullptr);
    CHECK(OnlyHeart({heart}, b, b) == nullptr);
    CHECK(OnlyHeart({heart, {101, Kind::heal, b, "Obj_Heart"}}, b, a) == nullptr);
    CHECK(OnlyHeart({heart, {102, Kind::rupee, a, "Obj_Rupee"}}, b, a) == nullptr);
    CHECK(OnlyHeart({heart, {102, Kind::rupee, b, "Obj_Rupee"}}, b, a) == nullptr);
    CHECK(OnlyHeart({{103, Kind::heal, b, "Obj_HeartPiece"}}, b, a) == nullptr);
    const auto arm = [&]() {
        route.Clear();
        route.Allow(actors, 0x80000000, "Wait", "Move");
        route.Observe(actors, &heart, 1000);
    };
    std::uint64_t event = 0;
    std::uint64_t resource2 = 0x9000;
    std::uint32_t flags2 = 0x1000;
    auto read = [&](std::uint64_t address, void* dst, std::size_t n) {
        const auto second = (address & 0x1000) == 0;
        const auto offset = address & 0xfff;
        std::uint64_t value{};
        if (offset == 0x31c && n == sizeof a) {
            std::memcpy(dst, (second ? b : a).data(), n);
            return true;
        }
        if (address == 0x84e94840) value = 0xa000;
        else if (address == 0xa000 + 104) value = event;
        else if (offset == 0x270) value = second ? 0x4000 : 0x3000;
        else if (offset == 0x68) value = second ? 0x6000 : 0x5000;
        else if (offset == 0x70) value = second ? 0x8000 : 0x7000;
        else if (offset == 0x18) value = second ? flags2 : 0x1000;
        else if (offset == 0x58) value = second ? resource2 : 0x9000;
        else return false;
        std::memcpy(dst, &value, n);
        return true;
    };
    const auto glow = [&](std::uint64_t user, std::string_view key = "Healing_HP", std::int64_t now = 1111) {
        return route.Recipient(user, key, now, read);
    };
    route.Observe(actors, &heart, 1000);
    CHECK(glow(0x7000) == 0);
    arm();
    route.Observe(actors, nullptr, 1000);
    CHECK(glow(0x7000) == 0);
    arm();
    CHECK(route.TutorialForSecond(1111, read));
    CHECK_FALSE(route.TutorialForSecond(1201, read));
    CHECK_FALSE(route.TutorialForSecond(999, read));
    a = b;
    CHECK_FALSE(route.TutorialForSecond(1111, read));
    a = {3, 0, 0};
    CHECK(glow(0x7000, "Healing_MP") == 0);
    CHECK(glow(0x7000, "Healing_HP_Full_Demo") == 0);
    CHECK(glow(0x7000, "HeartRecover") == 0);
    CHECK(glow(0x8100) == 0);
    CHECK(glow(0x7000) == 0x8000);
    CHECK(glow(0x7000) == 0);
    arm();
    CHECK(glow(0x8000) == 0);
    CHECK(glow(0x7000) == 0);
    arm();
    CHECK(glow(0x7000, "Healing_HP", 1201) == 0);
    arm();
    route.Observe({0x1000, 0x2800}, &heart, 1010);
    CHECK(glow(0x7000) == 0);
    arm();
    flags2 = 0;
    CHECK(glow(0x7000) == 0);
    arm();
    flags2 = 0x1000;
    resource2 = 0x9100;
    CHECK(glow(0x7000) == 0);
    arm();
    resource2 = 0x9000;
    CHECK(glow(0x7000, "Healing_HP_Full") == 0);
    CHECK(glow(0x7000) == 0x8000);
    route.Observe(actors, &heart, 1050);
    CHECK(glow(0x7000) == 0);
    arm();
    a = b;
    CHECK(glow(0x7000) == 0);
    a = {3, 0, 0};
    arm();
    event = 0x5100;
    CHECK(glow(0x7000) == 0);
    event = 0;
    for (const auto* cmd : {"DemoDrinkBottle", "Magic", "DemoGetItem", ""}) {
        arm();
        route.Allow(actors, 0x80000000, cmd, "Move");
        CHECK(glow(0x7000) == 0);
    }
    arm();
    route.Clear();
    CHECK_FALSE(route.Pending());
}

TEST_CASE("native ground heart goes straight to the collector on either controller") {
    namespace M = CoopLocalMoments;
    namespace A = CoopLocalHeartFx;
    A::Players pair{0x100000, 0x200000};
    A::TutorialProbe probe;
    CoopLocalHeartCredit::Route route;
    using namespace CoopLocalPickup;
    std::map<std::uint64_t, std::vector<unsigned char>> fields;
    auto put = [&](std::uint64_t address, auto value) {
        auto& bytes = fields[address];
        bytes.resize(sizeof value);
        std::memcpy(bytes.data(), &value, sizeof value);
    };
    M::Read read = [&](std::uint64_t address, void* out, std::size_t n) {
        auto it = fields.find(address);
        if (it == fields.end() || it->second.size() != n) return false;
        std::memcpy(out, it->second.data(), n);
        return true;
    };
    constexpr auto ca = 0x110000ull, cb = 0x210000ull;
    for (auto actor : {pair.first, pair.second}) {
        const auto comp = actor + 0x10000;
        put(actor + M::addr::kActorComponents, actor + 0x1000);
        put(actor + 0x1000 + M::addr::kComponentLife, comp);
        put(comp + 0x18, actor);
        put(comp + 0x30, 0);
        put(comp + 0x18d8, 0);
        put(comp + M::addr::kLifeValue, comp + 0x2000);
        put(comp + M::addr::kLifeMax, comp + 0x3000);
        put(comp + 0x2008, 6);
        put(comp + 0x3008, 12);
    }
    const V3 near{1, 0, 1}, far{8, 0, 8};
    const auto heart = Rupee(101, 1, 1, "Obj_Heart");
    put(pair.first + 0x31c, far);
    put(pair.second + 0x31c, near);
    probe.Observe(pair, {heart}, 1000);
    CHECK(route.Target(ca, 1001, probe, read) == 0);
    route.Allow(pair, -1, 1000);
    CHECK(route.Target(ca, 1010, probe, read) == cb);
    CHECK(route.Target(cb, 1010, probe, read) == 0);
    CHECK(route.Target(123, 1010, probe, read) == 0);
    CHECK(route.Target(ca, 1201, probe, read) == 0);
    CHECK(route.Target(ca, 999, probe, read) == 0);
    SUBCASE("a capped collector must not heal their injured partner") {
        put(cb + 0x2008, 12);
        CHECK(route.Target(ca, 1010, probe, read) == cb);
        CHECK(route.Target(cb, 1010, probe, read) == 0);
    }
    SUBCASE("P1 takes a ground heart") {
        put(pair.first + 0x31c, near);
        put(pair.second + 0x31c, far);
        CHECK(route.Target(cb, 1010, probe, read) == ca);
        CHECK(route.Target(ca, 1010, probe, read) == 0);
    }
    SUBCASE("long first-acquisition presentation and reunion") {
        probe.Clear();
        put(pair.first + 0x31c, near);
        route.Allow(pair, 1, 251000);
        CHECK(route.Target(ca, 251030, probe, read) == cb);
        route.Allow(pair, 0, 251050);
        CHECK(route.Target(cb, 251060, probe, read) == ca);
    }
    SUBCASE("never move an ambiguous, stale or unsafe recovery") {
        SUBCASE("partner also in reach") { put(pair.first + 0x31c, near); }
        SUBCASE("two nearby hearts") { probe.Observe(pair, {heart, Rupee(102, 1, 1, "Obj_Heart")}, 1000); }
        SUBCASE("actor change") { probe.Observe({1, 2}, {heart}, 1000); }
        SUBCASE("no heart") { probe.Observe(pair, {Rupee(101, 1, 1)}, 1000); }
        SUBCASE("stale Life owner") { put(cb + 0x18, pair.first); }
        SUBCASE("damage in flight") { put(cb + 0x18d8, -4); }
        SUBCASE("already pending") { put(cb + 0x30, 4); }
        SUBCASE("fainted") { put(cb + 0x2008, 0); }
        SUBCASE("different maximum") { put(cb + 0x3008, 16); }
        SUBCASE("shared entry") { put(cb + M::addr::kLifeValue, ca + 0x2000); }
        SUBCASE("shared mode or leave") { route.Allow({}, -1, 1005); }
        CHECK(route.Target(ca, 1010, probe, read) == 0);
    }
}
