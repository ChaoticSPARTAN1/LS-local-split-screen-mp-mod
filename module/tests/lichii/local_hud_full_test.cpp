// Tests for split screen's full-size HUD (stream rc2-auto-7, ledger bug 7; credit ChaoticSPARTAN1):
// lichii/hook/coop_local_hud_anchor.h FullBox / BoxFor / P1FitFor(full) / RupeeBox(full) / P2Hud / P2HudRight /
// PlaceP2, and coop_local_hud_full.h (PlayerStatus_00's plan, the pane search, the Mover
// that moves N_ScaleL_00 on the game's thread, and what the present thread draws from it).
#include <ostream>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_hud_full.h"

namespace {

using namespace CoopLocalHudAnchor;
using CoopLocalHud::Art;
using CoopLocalHud::Box;
using CoopLocalHud::Layout;
using CoopLocalHud::Stats;
using CoopLocalHudFull::Mover;
using CoopLocalHudFull::Show;
using CoopLocalHudFull::State;
using CoopLocalHudFull::Want;

constexpr std::uint64_t kPlayerStatus = 0x84c0b710, kMapMenu = 0x84c08300, kDoCommand = 0x84c05a50,
                        kLocation = 0x84c07ec8, kSaveIcon = 0x84c0c5d0, kUnknown = 0x84c04680;

// Where a point of the game's 3840 x 2160 HUD layout (from its centre, y up) lands in the window (pixels, y down)
// under a canvas fit, for a window of w x h (as local_hud_anchor_test.cpp's Land).
struct Px {
    double x, y;
};
Px Land(const CoopLocalSplit::Fit& f, double lx, double ly, double w, double h) {
    const double cx = lx / 1920.0, cy = ly / 1080.0;
    const double fx = f.sx * cx + f.tx, fy = f.sy * cy + f.ty;
    return {(fx + 1) * 0.5 * w, (1 - fy) * 0.5 * h};
}
const CoopLocalSplit::Fit kWhole{};
const CoopLocalLayout::Rect kLeft{0, 0, 960, 1080}, kRight{960, 0, 960, 1080}, kTopHalf{0, 0, 1920, 540},
    kQuarter{0, 0, 960, 540}, kLeft4k{0, 0, 1920, 2160};
const Box kLeftBox{0, 0, 960, 1080}, kRightBox{960, 0, 960, 1080}, kLowBox{0, 540, 1920, 540};

// ---- Guest memory for the search and the Mover -----------------------------------------------------------------------
struct Mem {
    std::map<std::uint64_t, std::uint8_t> b;
    int reads = 0, writes = 0;
    std::function<void()> before_read;   // (review 2: what the other thread does while the Mover is in its step)
    void Put(std::uint64_t a, const void* p, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) b[a + i] = static_cast<const std::uint8_t*>(p)[i];
    }
    void PutF(std::uint64_t a, float v) { Put(a, &v, 4); }
    void Put32(std::uint64_t a, std::uint32_t v) { Put(a, &v, 4); }
    void Put64(std::uint64_t a, std::uint64_t v) { Put(a, &v, 8); }
    void PutS(std::uint64_t a, const char* s) { Put(a, s, std::strlen(s) + 1); }
    bool Get(std::uint64_t a, void* p, std::size_t n) const {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = b.find(a + i);
            if (it == b.end()) return false;
            static_cast<std::uint8_t*>(p)[i] = it->second;
        }
        return true;
    }
    float F(std::uint64_t a) const {
        float v = std::numeric_limits<float>::quiet_NaN();
        Get(a, &v, 4);
        return v;
    }
    std::uint32_t U32(std::uint64_t a) const {
        std::uint32_t v = 0;
        Get(a, &v, 4);
        return v;
    }
    CoopLocalHudFull::ReadFn Read() {
        return [this](std::uint64_t a, void* p, std::size_t n) {
            if (before_read) before_read();
            reads++;
            return Get(a, p, n);
        };
    }
    CoopLocalHudFull::WriteFn Write() {
        return [this](std::uint64_t a, const void* p, std::size_t n) {
            writes++;
            Put(a, p, n);
            return true;
        };
    }
};

// A PlayerStatus_00 screen as the game has it: its layout, the layout file's header with the layout's and the panes'
// names, and the pane table (RootPane, N_VRS_00, N_All_00, N_ScaleL_00, ...) with N_ScaleL_00 at its layout place.
constexpr std::uint64_t kScreen = 0x10000, kLayout = 0x20000, kRes = 0x30000, kPanes = 0x40000, kLayoutNameAt = 0x50000,
                        kNames = 0x51000, kNameStrings = 0x52000;
constexpr std::uint32_t kLeftIndex = 3;
constexpr std::uint64_t kPane = kPanes + 0xb0 * kLeftIndex;
constexpr std::uint64_t kPlace = 0x6c;   // (where the test game keeps the place; the search must find it)
void MakeScreen(Mem& m, const char* layout_name = "PlayerStatus_00", const char* left_name = "N_ScaleL_00") {
    m.Put64(kScreen, kPlayerStatus);
    m.Put64(kScreen + 0x28, kLayout);
    m.Put64(kLayout + 0xf8, kRes);
    m.Put64(kLayout + 0x100, kPanes);
    m.Put32(kLayout + 0x13c, 0x00050000u | 5u);   // (the count's low 16 bits; the high ones are something else)
    m.Put64(kRes + 0x18, kLayoutNameAt);
    m.PutS(kLayoutNameAt, layout_name);
    m.Put64(kRes + 0x20, kNames);
    const char* names[5] = {"RootPane", "N_VRS_00", "N_All_00", left_name, "Pa_HeartGauge_00"};
    for (std::uint32_t i = 0; i < 5; i++) {
        const std::uint64_t s = kNameStrings + 0x40 * i;
        m.PutS(s, names[i]);
        m.Put64(kNames + 8 * i, s);
        const std::uint64_t p = kPanes + 0xb0 * i;
        for (std::uint64_t o = 0; o < 0xb0; o += 4) m.Put32(p + o, 0);   // (every byte readable, as the game's)
        m.Put64(p + 0x18, kLayout);
        m.PutF(p + 0x28, 1.0f), m.PutF(p + 0x38, 1.0f);   // (the matrix's scale)
    }
    m.PutF(kPane + kPlace, -1920.0f), m.PutF(kPane + kPlace + 4, 1078.0f);
    m.PutF(kPane + 0x4c, -1920.0f), m.PutF(kPane + 0x50, 1080.0f);   // (global: N_All_00 at (0, 2))
    m.PutF(kPane + 0x58, 60.0f), m.PutF(kPane + 0x5c, 80.0f);         // (its size)
}
// The game's layout calculation: a pane with dirty bit 6 remakes its global matrix from its place; the bits are cleared.
void GameCalc(Mem& m) {
    const std::uint32_t bits = m.U32(kPane);
    if (bits & 0x40) {
        m.PutF(kPane + 0x4c, m.F(kPane + kPlace) + 0.0f);
        m.Put32(kPane, 0);
    }
}
float Global(const Mem& m) { return m.F(kPane + 0x4c); }
float PlaceX(const Mem& m) { return m.F(kPane + kPlace); }
// The Mover's steps from home with the present's hide given at once (the ready step, then the move: two game frames),
// for the tests about what comes after the move (review 1, B4: it never moves from home in one step).
CoopLocalHudFull::Out StepHidden(Mover& mv, Want w, Mem& m) {
    CoopLocalHudFull::Out o = mv.Step(w, m.Read(), m.Write());
    if (mv.Now() != State::ready) return o;
    w.ack_ticket = mv.Ticket(), w.ack_at = 1, w.presents = 1 + Mover::kAckPresents;
    const CoopLocalHudFull::Out o2 = mv.Step(w, m.Read(), m.Write());
    o.notes.insert(o.notes.end(), o2.notes.begin(), o2.notes.end());
    return o;
}

// ---- The two threads' steps as the module runs them ---------------------------------------------------------------------
using CoopLocalHudFull::Shared;
using Canvas = std::atomic<Show>;   // (what PlayerStatus_00's canvas holds: the model's HudCanvases entry)
using Ms = std::chrono::milliseconds;
const std::optional<CoopLocalHudFull::Plan> kNoPlan;
// One present as coop_local_game.cpp runs it: its turn; what it sees (SeeNow); the canvas written (`fail`: the write
// did not take, or the read back differs: the canvas keeps what it held); then, only in its own turn, the plan passed
// on when the canvas holds what it was given, and the hide acknowledged when the canvas was given kAway and holds it.
// Not its turn in `wait`: PlayerStatus_00 off the window for this present, nothing said.
struct Shown {
    bool mine = false;
    Show show = Show::old;
};
Shown PresentOnce(Shared& sh, Canvas& canvas, const std::optional<CoopLocalHudFull::Plan>& plan, bool fail = false,
                  Ms wait = CoopLocalHudFull::kPresentWait) {
    CoopLocalHudFull::Turn turn = CoopLocalHudFull::Turn::Present(sh, wait);
    CoopLocalHudFull::Seen seen;
    if (turn.Mine()) seen = CoopLocalHudFull::SeeNow(sh, kScreen, plan);
    else seen.show = Show::away;
    const bool held = !fail;
    if (held) canvas.store(seen.show);
    if (turn.Mine()) {
        if (held) sh.Want(plan ? kScreen : 0, plan ? plan->shift : 0.0f);
        CoopLocalHudFull::Presented(sh, seen.ready_ticket, held && seen.show == Show::away);
    }
    turn.End();
    return {turn.Mine(), seen.show};
}
// One game frame as the game's thread runs it: the Mover's whole step in its turn (GameStep, as
// coop_local_hud_full_move.h), the game's layout pass, then the game draws its HUD with the fit the canvas holds NOW:
// drawn full, the left group must be moved; drawn old (half size, or the whole picture), it must be home.
struct Draws {
    int full = 0, old = 0, away = 0, wrong = 0;
};
bool GameOnce(Shared& sh, Mover& mv, Mem& m, const Canvas& canvas, Draws& d, Ms wait = CoopLocalHudFull::kGameWait) {
    const std::optional<CoopLocalHudFull::Out> o = CoopLocalHudFull::GameStep(sh, mv, m.Read(), m.Write(), wait);
    GameCalc(m);
    const float g = Global(m);
    switch (canvas.load()) {
    case Show::full:
        d.full++;
        if (std::fabs(g - 0.0f) > 0.5f) d.wrong++;
        break;
    case Show::old:
        d.old++;
        if (std::fabs(g + 1920.0f) > 0.5f) d.wrong++;
        break;
    case Show::away: d.away++; break;
    }
    return o.has_value();
}

}  // namespace

// ---- Switches ---------------------------------------------------------------------------------------------------------

TEST_CASE("local hud full: switches on unless 0, a part off with the whole") {
    CHECK(FullFrom(nullptr));
    CHECK(FullFrom("1"));
    CHECK_FALSE(FullFrom("0"));
    CHECK(FullPartFrom(nullptr, nullptr));
    CHECK_FALSE(FullPartFrom("0", nullptr));
    CHECK_FALSE(FullPartFrom(nullptr, "0"));
    CHECK(FullPartFrom("1", "1"));
    CHECK(CoopLocalHudFull::StatusFrom(nullptr, nullptr));
    CHECK_FALSE(CoopLocalHudFull::StatusFrom("0", nullptr));
    CHECK_FALSE(CoopLocalHudFull::StatusFrom(nullptr, "0"));
    CHECK(CoopLocalHudFull::TurnsFrom(nullptr));   // (review 2: one thread's step at a time)
    CHECK(CoopLocalHudFull::TurnsFrom("1"));
    CHECK_FALSE(CoopLocalHudFull::TurnsFrom("0"));
}

TEST_CASE("local hud full: player 1's side screens are full only with their switch, the anchors and the keep fit") {
    using CoopLocalHud::FitMode;
    CHECK(P1SidesFull(true, true, FitMode::Keep));
    CHECK_FALSE(P1SidesFull(false, true, FitMode::Keep));
    CHECK_FALSE(P1SidesFull(true, false, FitMode::Keep));
    CHECK_FALSE(P1SidesFull(true, true, FitMode::Stretch));
    // as the canvases' fit: the minimap's fit differs from the old one exactly then (coop_local_game.cpp fit_full)
    for (const bool anchor : {false, true})
        for (const FitMode mode : {FitMode::Keep, FitMode::Stretch}) {
            const auto old = P1FitFor(kLeft, 1920, 1080, mode, kMapMenu, anchor, false);
            const auto full = P1FitFor(kLeft, 1920, 1080, mode, kMapMenu, anchor, true);
            CHECK(CoopLocalHudFull::SameFit(old, full) == !P1SidesFull(true, anchor, mode));
        }
    CHECK(CoopLocalHudFull::SameFit(CoopLocalHudFull::kAway, CoopLocalSplit::Fit{1, 1, 4, 4}));
    CHECK_FALSE(CoopLocalHudFull::SameFit(CoopLocalHudFull::kAway, CoopLocalSplit::Fit{}));
}

// ---- The boxes --------------------------------------------------------------------------------------------------------

TEST_CASE("local hud full: side by side, a side screen's box is the whole picture's size at its side") {
    CHECK((FullBox(kLeftBox, 1920, 1080, {V::Bottom, H::Right}) == Box{-960, 0, 1920, 1080}));
    CHECK((FullBox(kLeftBox, 1920, 1080, {V::Bottom, H::Left}) == Box{0, 0, 1920, 1080}));
    CHECK((FullBox(kRightBox, 1920, 1080, {V::Top, H::Left}) == Box{960, 0, 1920, 1080}));
    CHECK((FullBox(kRightBox, 1920, 1080, {V::Top, H::Right}) == Box{0, 0, 1920, 1080}));
    CHECK((FullBox(kRightBox, 1920, 1080, {V::Bottom, H::Middle}) == Box{480, 0, 1920, 1080}));
    // (full screen on the 4K TV: the same at its size)
    CHECK((FullBox({1920, 0, 1920, 2160}, 3840, 2160, {V::Top, H::Right}) == Box{0, 0, 3840, 2160}));
    // (stacked: the full scale fits across, the box above as before)
    CHECK(FullBox(kLowBox, 1920, 1080, {V::Bottom, H::Right}) == AnchoredBox(kLowBox, 1920, 1080, {V::Bottom, H::Right}));
    CHECK(FullBox({0, 0, 0, 1080}, 1920, 1080, kTop) == Box{});
}

TEST_CASE("local hud full: which screens take the full size") {
    CHECK(FullFor({V::Bottom, H::Right}));    // (MapMenu_00, EventSkip_00)
    CHECK(FullFor({V::Bottom, H::Left}));     // (SaveLoadIcon_00)
    CHECK(FullFor({V::Bottom, H::Middle}));   // (DoCommand_00, CtrlGuide_00, HorseGauge_00)
    CHECK_FALSE(FullFor({V::Top, H::Middle}));      // (PlayerStatus_00 here: coop_local_hud_full.h; unknown screens)
    CHECK_FALSE(FullFor({V::Middle, H::Middle}));   // (Location_00, ActionGuide*)
    CHECK(BoxFor(kLeftBox, 1920, 1080, {V::Middle, H::Middle}, true) == AnchoredBox(kLeftBox, 1920, 1080, {V::Middle, H::Middle}));
    CHECK(BoxFor(kLeftBox, 1920, 1080, {V::Bottom, H::Right}, false) == AnchoredBox(kLeftBox, 1920, 1080, {V::Bottom, H::Right}));
}

TEST_CASE("local hud full: player 1's minimap where the whole picture has it, measured from the half's right edge") {
    // MapMenu_00's minimap (N_MiniMapCap_00 1470, -544): whole picture at (1695, 812).
    const Px whole = Land(kWhole, 1470, -544, 1920, 1080);
    const Px old = Land(P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kMapMenu, true), 1470, -544, 1920, 1080);
    const auto f = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kMapMenu, true, true);
    const Px full = Land(f, 1470, -544, 1920, 1080);
    CHECK(f.sx == doctest::Approx(1.0));
    CHECK(f.sy == doctest::Approx(1.0));
    CHECK(960 - full.x == doctest::Approx(1920 - whole.x));
    CHECK(full.y == doctest::Approx(whole.y));
    CHECK(960 - old.x == doctest::Approx((1920 - whole.x) / 2));   // (bug 7: half the distance, half the size)
    // a piece size: a 400 unit wide minimap picture (P_PicField_00) is 200 px wide, as in the whole picture
    const Px a = Land(f, 1400, -700, 1920, 1080), b = Land(f, 1800, -700, 1920, 1080);
    CHECK(b.x - a.x == doctest::Approx(200));
    // the save icon (SaveLoadIcon_00 -1720, -938) where the whole picture has it
    const Px save = Land(P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kSaveIcon, true, true), -1720, -938, 1920, 1080);
    const Px save_whole = Land(kWhole, -1720, -938, 1920, 1080);
    CHECK(save.x == doctest::Approx(save_whole.x));
    CHECK(save.y == doctest::Approx(save_whole.y));
    // the action buttons (DoCommand_00 N_PosType_00 234, -660): in the half, the whole picture's distance from the middle
    const Px act = Land(P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kDoCommand, true, true), 234, -660, 1920, 1080);
    const Px act_whole = Land(kWhole, 234, -660, 1920, 1080);
    CHECK(act.x - 480 == doctest::Approx(act_whole.x - 960));
    CHECK(act.y == doctest::Approx(act_whole.y));
    CHECK(act.x < 960);
    // the middle and unknown screens: as before
    for (const std::uint64_t vt : {kLocation, kUnknown, kPlayerStatus}) {
        const auto a1 = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, vt, true, true);
        const auto a0 = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, vt, true);
        CHECK(a1.sx == doctest::Approx(a0.sx));
        CHECK(a1.tx == doctest::Approx(a0.tx));
        CHECK(a1.ty == doctest::Approx(a0.ty));
    }
    // the stretch fit and anchors off: as before, full or not
    const auto s1 = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Stretch, kMapMenu, true, true);
    const auto s0 = CoopLocalHud::P1Fit(kLeft, 1920, 1080, CoopLocalHud::FitMode::Stretch);
    CHECK(s1.sx == doctest::Approx(s0.sx));
    const auto n1 = P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kMapMenu, false, true);
    CHECK(n1.sx == doctest::Approx(0.5));
}

TEST_CASE("local hud full: the rupees' box at full size at each view's bottom left") {
    CHECK((RupeeBox(kRightBox, 1920, 1080, true, true) == Box{960, 0, 1920, 1080}));
    CHECK((RupeeBox(kLeftBox, 1920, 1080, true, true) == Box{0, 0, 1920, 1080}));
    CHECK(RupeeBox(kRightBox, 1920, 1080, true) == AnchoredBox(kRightBox, 1920, 1080, {V::Bottom, H::Left}));
    CHECK(RupeeBox(kRightBox, 1920, 1080, false, true) == CoopLocalHud::HudBox(kRightBox, 1920, 1080));
    Layout l;
    CoopLocalHud::PlaceRupees(RupeeBox(kRightBox, 1920, 1080, true, true), 42, l);
    REQUIRE(l.pieces.size() == 1);
    CHECK(l.pieces[0].at.x == doctest::Approx(960 + 52 * 1.5));
    CHECK(l.pieces[0].at.y + l.pieces[0].at.h == doctest::Approx(1080 - 44 * 1.5));
    CHECK(l.pieces[0].at.w == doctest::Approx(34 * 1.5));
}

TEST_CASE("local hud full: player 2's hearts twice the old size, at the whole picture's place in her half") {
    Stats s;
    s.life = 4 * 7, s.max_life = 4 * 8, s.mp = 48, s.mp_max = 96, s.rupees = 12, s.sword = "Weapon_Sword_Kokiri",
    s.item = "Item_Slingshot";
    const Box old_hud = CoopLocalHud::HudBox(kRightBox, 1920, 1080);
    const Box hud = P2Hud(kRightBox, 1920, 1080, true), right = P2HudRight(kRightBox, 1920, 1080, true);
    CHECK((hud == Box{960, 0, 1920, 1080}));
    CHECK((right == Box{0, 0, 1920, 1080}));
    const Layout before = CoopLocalHud::Place(old_hud, s, true);
    const Layout after = PlaceP2(hud, right, s, true, CoopLocalHud::ButtonTop(right, 1920), nullptr);
    const Layout whole = CoopLocalHud::Place({0, 0, 1920, 1080}, s, true, CoopLocalHud::ButtonTop({0, 0, 1920, 1080}, 1920));
    REQUIRE(before.pieces.size() == after.pieces.size());
    REQUIRE(whole.pieces.size() == after.pieces.size());
    // the first heart: twice the size, where the whole picture has it, measured from her half's left edge
    REQUIRE(after.pieces[0].art == Art::Heart4);
    CHECK(after.pieces[0].at.w == doctest::Approx(before.pieces[0].at.w * 2));
    CHECK(after.pieces[0].at.w == doctest::Approx(whole.pieces[0].at.w));
    CHECK(after.pieces[0].at.x - 960 == doctest::Approx(whole.pieces[0].at.x));
    CHECK(after.pieces[0].at.y == doctest::Approx(whole.pieces[0].at.y));
    // every piece in her half; the item button at her half's right edge as the whole picture's at the window's
    for (const auto& p : after.pieces) {
        CHECK(p.at.x >= 960 - 1);
        CHECK(p.at.x + p.at.w <= 1920 + 1);
    }
    const auto& item = after.pieces.back();
    REQUIRE(item.art == Art::Icon);
    CHECK(item.icon == "Item_Slingshot");
    CHECK(item.at.x == doctest::Approx(whole.pieces.back().at.x));
    CHECK(item.at.w == doctest::Approx(whole.pieces.back().at.w));
    CHECK(item.at.w == doctest::Approx(before.pieces.back().at.w * 2));
}

TEST_CASE("local hud full: player 2's boxes as before when off or stacked, one box placed as before") {
    CHECK(P2Hud(kRightBox, 1920, 1080, false) == CoopLocalHud::HudBox(kRightBox, 1920, 1080));
    CHECK(P2HudRight(kRightBox, 1920, 1080, false) == CoopLocalHud::HudBox(kRightBox, 1920, 1080));
    CHECK(P2Hud(kLowBox, 1920, 1080, true) == CoopLocalHud::HudBox(kLowBox, 1920, 1080));
    CHECK(P2HudRight(kLowBox, 1920, 1080, true) == CoopLocalHud::HudBox(kLowBox, 1920, 1080));
    Stats s;
    s.life = 12, s.max_life = 12, s.rupees = 3, s.sword = "Weapon_Sword_Kokiri", s.item = "Item_Bomb";
    const Box hud = CoopLocalHud::HudBox(kRightBox, 1920, 1080);
    const Layout a = CoopLocalHud::Place(hud, s, true, 108);
    const Layout b = PlaceP2(hud, hud, s, true, 108, nullptr);
    const Layout c = PlaceP2(hud, Box{}, s, true, 108, nullptr);
    REQUIRE(a.pieces.size() == b.pieces.size());
    REQUIRE(a.pieces.size() == c.pieces.size());
    for (std::size_t i = 0; i < a.pieces.size(); i++) {
        CHECK(a.pieces[i] == b.pieces[i]);
        CHECK(a.pieces[i] == c.pieces[i]);
    }
}

// ---- PlayerStatus_00's plan -------------------------------------------------------------------------------------------

TEST_CASE("local hud full: PlayerStatus_00 at full size, its left group moved by the overhang") {
    for (const auto& [view, w, h] : {std::tuple{kLeft, 1920.0, 1080.0}, std::tuple{kLeft4k, 3840.0, 2160.0},
                                     std::tuple{CoopLocalLayout::Rect{0, 0, 1024, 1152}, 2048.0, 1152.0}}) {
        const auto p = CoopLocalHudFull::StatusPlan(view, static_cast<int>(w), static_cast<int>(h));
        REQUIRE(p.has_value());
        CHECK(p->shift == doctest::Approx(1920.0));
        CHECK(p->fit.sx == doctest::Approx(1.0));
        CHECK(p->fit.sy == doctest::Approx(1.0));
        const double half = w / 2;
        // the item button (N_ScaleR_00 1920, 1078; Pa_SelectItem_00 at -294, -258 in it): the whole picture's distance
        // from the half's right edge
        const Px item = Land(p->fit, 1920 - 294, 1078 - 258, w, h), item_whole = Land(kWhole, 1920 - 294, 1078 - 258, w, h);
        CHECK(half - item.x == doctest::Approx(w - item_whole.x));
        CHECK(item.y == doctest::Approx(item_whole.y));
        // the hearts (Pa_HeartGauge_00 at 780, -184 in N_ScaleL_00), moved by the shift: where the whole picture has them
        const Px heart = Land(p->fit, -1920 + p->shift + 780, 1078 - 184, w, h), heart_whole = Land(kWhole, -1920 + 780, 1078 - 184, w, h);
        CHECK(heart.x == doctest::Approx(heart_whole.x));
        CHECK(heart.y == doctest::Approx(heart_whole.y));
        // and the same size: 100 layout units are as wide as in the whole picture
        const Px h2 = Land(p->fit, -1920 + p->shift + 880, 1078 - 184, w, h);
        CHECK(h2.x - heart.x == doctest::Approx(100 * w / 3840));
        // the left group's corner at the window's left edge, nothing of it in player 2's half
        CHECK(Land(p->fit, -1920 + p->shift, 1078, w, h).x == doctest::Approx(0));
    }
    // (the old fit: the same hearts at half the size; bug 7)
    const auto keep = CoopLocalHudAnchor::P1FitFor(kLeft, 1920, 1080, CoopLocalHud::FitMode::Keep, kPlayerStatus, true);
    const Px a = Land(keep, -1920 + 780, 894, 1920, 1080), b = Land(keep, -1920 + 880, 894, 1920, 1080);
    CHECK(b.x - a.x == doctest::Approx(25));
}

TEST_CASE("local hud full: no plan stacked, for a view on the right, a quarter or no view") {
    CHECK_FALSE(CoopLocalHudFull::StatusPlan(kTopHalf, 1920, 1080).has_value());
    CHECK_FALSE(CoopLocalHudFull::StatusPlan(kRight, 1920, 1080).has_value());
    CHECK_FALSE(CoopLocalHudFull::StatusPlan({0, 0, 1920, 1080}, 1920, 1080).has_value());
    CHECK_FALSE(CoopLocalHudFull::StatusPlan({0, 0, 0, 0}, 1920, 1080).has_value());
    CHECK_FALSE(CoopLocalHudFull::StatusPlan(kLeft, 0, 0).has_value());
    // a quarter (960 x 540): the half scale fits its width, no move
    CHECK_FALSE(CoopLocalHudFull::StatusPlan(kQuarter, 1920, 1080).has_value());
}

// ---- What the present thread draws ------------------------------------------------------------------------------------

TEST_CASE("local hud full: PlayerStatus_00 full only once the game's thread moved it for this screen and size") {
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    using CoopLocalHudFull::Decide;
    CHECK(Decide(State::full, kScreen, 1920, kScreen, plan) == Show::full);
    CHECK(Decide(State::full, kScreen, 1920, kScreen, std::nullopt) == Show::away);   // (whole now: on its way back)
    CHECK(Decide(State::full, kScreen, 1920, kScreen + 8, plan) == Show::away);        // (another screen)
    CHECK(Decide(State::full, kScreen, 1000, kScreen, plan) == Show::away);            // (another size)
    CHECK(Decide(State::full, kScreen, 1920, 0, plan) == Show::away);
    CHECK(Decide(State::moving, kScreen, 1920, kScreen, plan) == Show::away);
    CHECK(Decide(State::back, kScreen, 1920, kScreen, plan) == Show::away);
    CHECK(Decide(State::back, kScreen, 1920, 0, std::nullopt) == Show::away);
    CHECK(Decide(State::home, 0, 0, kScreen, plan) == Show::old);
    CHECK(Decide(State::home, 0, 0, 0, std::nullopt) == Show::old);
    CHECK(Decide(State::off, 0, 0, kScreen, plan) == Show::old);
    CoopLocalHudFull::Shared sh;
    CHECK(CoopLocalHudFull::DecideNow(sh, kScreen, plan) == Show::old);
    sh.Publish(State::full, kScreen, 1920);
    CHECK(CoopLocalHudFull::DecideNow(sh, kScreen, plan) == Show::full);
    sh.Want(0, 1920);
    CHECK(sh.want_shift.load() == 0.0f);
    CHECK(CoopLocalHudFull::ScreenOfCanvas(0x1b8 + kScreen) == kScreen);
    CHECK(CoopLocalHudFull::ScreenOfCanvas(0x10) == 0);
    CHECK(CoopLocalHudFull::kAway.tx >= 3.0);   // (a canvas there is off the window)
}

// ---- Finding N_ScaleL_00 ----------------------------------------------------------------------------------------------

TEST_CASE("local hud full: N_ScaleL_00 found by name in PlayerStatus_00's pane table, its place found by value") {
    Mem m;
    MakeScreen(m);
    std::string why;
    const auto f = CoopLocalHudFull::Find(m.Read(), kScreen, why);
    REQUIRE(f.has_value());
    CHECK(f->pane == kPane);
    CHECK(f->layout == kLayout);
    CHECK(f->place == kPlace);
    CHECK(why.find("N_ScaleL_00") != std::string::npos);
    CHECK(CoopLocalHudFull::StillThere(m.Read(), *f));
    // the place at another offset in the window: found there
    Mem m2;
    MakeScreen(m2);
    m2.PutF(kPane + kPlace, 0.0f), m2.PutF(kPane + kPlace + 4, 0.0f);
    m2.PutF(kPane + 0x90, -1920.0f), m2.PutF(kPane + 0x94, 1078.0f);
    const auto f2 = CoopLocalHudFull::Find(m2.Read(), kScreen, why);
    REQUIRE(f2.has_value());
    CHECK(f2->place == 0x90);
}

TEST_CASE("local hud full: nothing found for another screen, layout, pane name, or a place not found once") {
    std::string why;
    {
        Mem m;
        MakeScreen(m);
        m.Put64(kScreen, kMapMenu);
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
        CHECK(why.find("not PlayerStatus_00") != std::string::npos);
    }
    {
        Mem m;
        MakeScreen(m, "MapMenu_00");
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
    }
    {
        Mem m;
        MakeScreen(m, "PlayerStatus_00", "N_ScaleR_00");
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
        CHECK(why.find("no pane named") != std::string::npos);
    }
    {
        Mem m;   // (the pane's layout is not this layout)
        MakeScreen(m);
        m.Put64(kPane + 0x18, kLayout + 8);
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
    }
    {
        Mem m;   // (two offsets hold the place: which one is it? none taken)
        MakeScreen(m);
        m.PutF(kPane + 0x80, -1920.0f), m.PutF(kPane + 0x84, 1078.0f);
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
        CHECK(why.find("not found once") != std::string::npos);
    }
    {
        Mem m;   // (moved by the game: not at its layout place)
        MakeScreen(m);
        m.PutF(kPane + kPlace, -1800.0f);
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
    }
    {
        Mem m;   // (no pane table)
        MakeScreen(m);
        m.Put32(kLayout + 0x13c, 0);
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
    }
    {
        Mem m;   // (nothing readable)
        CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why).has_value());
    }
}

// ---- Moving it --------------------------------------------------------------------------------------------------------

TEST_CASE("local hud full: moved right, full once the game's layout took it, back home when whole") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    const Want want{kScreen, 1920.0f}, none{};
    auto o = StepHidden(mv, want, m);
    CHECK(mv.Now() == State::moving);
    CHECK(PlaceX(m) == doctest::Approx(0.0f));
    CHECK((m.U32(kPane) & 0x40) != 0);   // (dirty bit 6)
    CHECK(mv.Screen() == kScreen);
    CHECK(mv.Shift() == doctest::Approx(1920.0f));
    GameCalc(m);
    CHECK(Global(m) == doctest::Approx(0.0f));
    o = mv.Step(want, m.Read(), m.Write());
    CHECK(mv.Now() == State::full);
    bool said = false;
    for (const auto& n : o.notes) said = said || n.find("whole picture's size") != std::string::npos;
    CHECK(said);
    for (int i = 0; i < 50; i++) {   // (stays, writes nothing more)
        const int w0 = m.writes;
        mv.Step(want, m.Read(), m.Write());
        GameCalc(m);
        CHECK(m.writes == w0);
        CHECK(mv.Now() == State::full);
    }
    mv.Step(none, m.Read(), m.Write());   // (the whole picture: back home)
    CHECK(mv.Now() == State::back);
    CHECK(PlaceX(m) == doctest::Approx(-1920.0f));
    CHECK((m.U32(kPane) & 0x40) != 0);
    GameCalc(m);
    mv.Step(none, m.Read(), m.Write());
    CHECK(mv.Now() == State::home);
    CHECK(Global(m) == doctest::Approx(-1920.0f));
    CHECK(mv.Screen() == 0);
    // split again: moved again without a new search (the pane is kept)
    const int r0 = m.reads;
    StepHidden(mv, want, m);
    CHECK(mv.Now() == State::moving);
    CHECK(m.reads - r0 < 20);
}

// ---- (rc2r1-uiscale, B113) the screen's layout holder ---------------------------------------------------------------
// As the game has it (RC2.3 smoke log: screen 0x107ee83da8, [screen + 0x28] 0x107ee841a0 = screen + 0x3f8): [screen +
// 0x28] is a holder inside the screen; the layout is [holder + 0x80] (FindPane 0x8078e2b0 -> [[h + 0x40] + 0x40]). The
// holder's own +0xf8 is some other word (here a header whose name is no text).
constexpr std::uint64_t kHolder = kScreen + 0x3f8, kJunkRes = 0x60000, kJunkName = 0x61000;
void MakeHeld(Mem& m, const char* layout_name = "PlayerStatus_00") {
    MakeScreen(m, layout_name);
    m.Put64(kScreen + 0x28, kHolder);
    m.Put64(kHolder + 0x80, kLayout);
    m.Put64(kHolder + 0xf8, kJunkRes);
    m.Put64(kJunkRes + 0x18, kJunkName);
    const unsigned char junk[24] = {0x10, 0x9a, 0x37, 0x84, 0, 0, 0, 0};
    m.Put(kJunkName, junk, sizeof junk);
}

TEST_CASE("local hud full (B113): PlayerStatus_00 found through the screen's layout holder, as the game keeps it") {
    Mem m;
    MakeHeld(m);
    std::string why;
    const auto f = CoopLocalHudFull::Find(m.Read(), kScreen, why, true);
    REQUIRE(f.has_value());
    CHECK(f->layout == kLayout);
    CHECK(f->holder == kHolder);
    CHECK(f->pane == kPane);
    CHECK(f->place == kPlace);
    CHECK(why.find("at the holder's +0x80") != std::string::npos);
    CHECK(CoopLocalHudFull::StillThere(m.Read(), *f));
    // (the old shape, the layout straight at [screen + 0x28], is still found: "the holder itself")
    Mem d;
    MakeScreen(d);
    const auto g = CoopLocalHudFull::Find(d.Read(), kScreen, why, true);
    REQUIRE(g.has_value());
    CHECK(g->layout == kLayout);
    CHECK(why.find("the holder itself") != std::string::npos);
    CHECK(CoopLocalHudFull::StillThere(d.Read(), *g));
}

TEST_CASE("local hud full (B113): LICHII_COOP_LOCAL_HUD_FULL_ROOT=0 is RC2.3's search, and the log says what it saw") {
    CHECK(CoopLocalHudFull::RootFrom(nullptr));
    CHECK(CoopLocalHudFull::RootFrom("1"));
    CHECK_FALSE(CoopLocalHudFull::RootFrom("0"));
    Mem m;
    MakeHeld(m);
    std::string why;
    CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why, false).has_value());   // (RC2.3's smoke line)
    CHECK(why.find("is not named PlayerStatus_00") != std::string::npos);
    CHECK(why.find("holder's own name not text") != std::string::npos);
    CHECK(why.find("root off") != std::string::npos);
    // root on, but the holder's layout is another one: not found, its name in the line
    Mem o;
    MakeHeld(o, "MapMenu_00");
    CHECK_FALSE(CoopLocalHudFull::Find(o.Read(), kScreen, why, true).has_value());
    CHECK(why.find("named \"MapMenu_00\"") != std::string::npos);
    CHECK(why.find("root on") != std::string::npos);
    // nothing at [holder + 0x80]
    Mem n;
    MakeHeld(n);
    n.b.erase(kHolder + 0x80);
    CHECK_FALSE(CoopLocalHudFull::Find(n.Read(), kScreen, why, true).has_value());
    CHECK(why.find("named none") != std::string::npos);
}

TEST_CASE("local hud full (B113): found through the holder, a new holder or a new layout in it is not the same pane") {
    Mem m;
    MakeHeld(m);
    std::string why;
    const auto f = CoopLocalHudFull::Find(m.Read(), kScreen, why, true);
    REQUIRE(f.has_value());
    m.Put64(kHolder + 0x80, kLayout + 0x1000);
    CHECK_FALSE(CoopLocalHudFull::StillThere(m.Read(), *f));
    m.Put64(kHolder + 0x80, kLayout);
    CHECK(CoopLocalHudFull::StillThere(m.Read(), *f));
    m.Put64(kScreen + 0x28, kHolder + 0x10);
    CHECK_FALSE(CoopLocalHudFull::StillThere(m.Read(), *f));
    m.Put64(kScreen + 0x28, kLayout);   // (the layout itself at +0x28 now: another shape, looked up again)
    CHECK_FALSE(CoopLocalHudFull::StillThere(m.Read(), *f));
}

TEST_CASE("local hud full (B113): the place not found: the probe line has +0x6c's two floats") {
    Mem m;
    MakeHeld(m);
    m.PutF(kPane + kPlace, -1800.0f);
    std::string why;
    CHECK_FALSE(CoopLocalHudFull::Find(m.Read(), kScreen, why, true).has_value());
    CHECK(why.find("+0x6c holds -1800.0, 1078.0") != std::string::npos);
}

TEST_CASE("local hud full (B113): the game's shape moved right and full, as in the whole cycle") {
    Mem m;
    MakeHeld(m);
    Mover mv;
    const Want want{kScreen, 1920.0f}, none{};
    StepHidden(mv, want, m);
    CHECK(mv.Now() == State::moving);
    CHECK(PlaceX(m) == doctest::Approx(0.0f));
    GameCalc(m);
    auto o = mv.Step(want, m.Read(), m.Write());
    CHECK(mv.Now() == State::full);
    bool said = false;
    for (const auto& n : o.notes) said = said || n.find("whole picture's size") != std::string::npos;
    CHECK(said);
    mv.Step(none, m.Read(), m.Write());
    CHECK(mv.Now() == State::back);
    GameCalc(m);
    mv.Step(none, m.Read(), m.Write());
    CHECK(mv.Now() == State::home);
    CHECK(PlaceX(m) == doctest::Approx(-1920.0f));
}

TEST_CASE("local hud full: a cinematic leaves the prior split matrix until play resumes") {
    Mem m;
    MakeHeld(m);
    Mover mv;
    const Want split{kScreen, 1920.0f}, whole{};
    StepHidden(mv, split, m);
    GameCalc(m);
    mv.Step(split, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::full);
    mv.Step(whole, m.Read(), m.Write());
    for (unsigned i = 0; i <= Mover::kVerifyFrames; ++i) mv.Step(whole, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::home);
    REQUIRE(PlaceX(m) == -1920.0f);
    REQUIRE(Global(m) == 0.0f);
    StepHidden(mv, split, m);
    GameCalc(m);
    mv.Step(split, m.Read(), m.Write());
    CHECK(mv.Now() == State::full);
}

TEST_CASE("local hud full: a working pane pauses layout during a shop event and recovers in play") {
    Mem m;
    MakeHeld(m);
    Mover mv;
    const Want split{kScreen, 1920.0f}, whole{};
    StepHidden(mv, split, m);
    GameCalc(m);
    mv.Step(split, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::full);
    mv.Step(whole, m.Read(), m.Write());
    GameCalc(m);
    mv.Step(whole, m.Read(), m.Write());
    StepHidden(mv, split, m);
    for (unsigned i = 0; i <= Mover::kVerifyFrames; ++i) mv.Step(split, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::home);
    CHECK(Global(m) == -1920.0f);
    CHECK(PlaceX(m) == -1920.0f);
    for (unsigned i = 1; i < Mover::kRelookFrames; ++i) mv.Step(split, m.Read(), m.Write());
    StepHidden(mv, split, m);
    GameCalc(m);
    mv.Step(split, m.Read(), m.Write());
    CHECK(mv.Now() == State::full);
}

TEST_CASE("local hud full: the game's layout never takes the place: put back, the old size for the run") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    const Want want{kScreen, 1920.0f};
    StepHidden(mv, want, m);
    CHECK(mv.Now() == State::moving);
    for (std::uint32_t i = 0; i <= Mover::kVerifyFrames && mv.Now() == State::moving; i++) mv.Step(want, m.Read(), m.Write());
    CHECK(mv.Now() == State::off);
    CHECK(PlaceX(m) == doctest::Approx(-1920.0f));
    CHECK(mv.Why().find("did not take") != std::string::npos);
    const int w0 = m.writes, r0 = m.reads;
    for (int i = 0; i < 10; i++) mv.Step(want, m.Read(), m.Write());
    CHECK(m.writes == w0);
    CHECK(m.reads == r0);
}

TEST_CASE("local hud full: its screen freed while moved: nothing written to it again") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    const Want want{kScreen, 1920.0f};
    StepHidden(mv, want, m);
    GameCalc(m);
    mv.Step(want, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::full);
    m.Put64(kScreen, 0x84c00000);   // (another object there now)
    const int w0 = m.writes;
    mv.Step(Want{}, m.Read(), m.Write());
    CHECK(mv.Now() == State::home);
    CHECK(m.writes == w0);
    mv.Step(want, m.Read(), m.Write());   // (wanted again there: not PlayerStatus_00, nothing written)
    CHECK(m.writes == w0);
    CHECK(mv.Now() == State::home);
}

TEST_CASE("local hud full: the game places N_ScaleL_00 itself: left to it, the old size after a few times") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    const Want want{kScreen, 1920.0f};
    for (int round = 0; round < Mover::kMostTakes; round++) {
        StepHidden(mv, want, m);   // (moved)
        REQUIRE(mv.Now() == State::moving);
        GameCalc(m);
        mv.Step(want, m.Read(), m.Write());
        REQUIRE(mv.Now() == State::full);
        m.PutF(kPane + kPlace, -1920.0f);   // (the game: back to its own place, its matrix made again)
        m.Put32(kPane, 0x40);
        GameCalc(m);
        const int w_before = m.writes;
        mv.Step(want, m.Read(), m.Write());
        if (round + 1 < Mover::kMostTakes) {
            CHECK(mv.Now() == State::home);
            CHECK(m.writes == w_before);
        }
    }
    CHECK(mv.Now() == State::off);
    CHECK(PlaceX(m) == doctest::Approx(-1920.0f));   // (the game's own place, not written over)
    // (somewhere else, not home: never moved from there)
    Mem m2;
    MakeScreen(m2);
    m2.PutF(kPane + kPlace, -1700.0f);
    Mover mv2;
    for (int i = 0; i < 5; i++) mv2.Step(want, m2.Read(), m2.Write());
    CHECK(mv2.Now() == State::home);
    CHECK(m2.writes == 0);
    CHECK(PlaceX(m2) == doctest::Approx(-1700.0f));
}

TEST_CASE("local hud full: nothing read or written while nothing is wanted, or for a bad shift") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    for (int i = 0; i < 10; i++) mv.Step(Want{}, m.Read(), m.Write());
    CHECK(m.reads == 0);
    CHECK(m.writes == 0);
    // (review 2) the game's thread's whole step the same, and it takes no turn then: it goes while a present has its own
    {
        Shared sh;
        CoopLocalHudFull::Turn present = CoopLocalHudFull::Turn::Present(sh);
        REQUIRE(present.Mine());
        std::optional<CoopLocalHudFull::Out> o;
        std::thread game([&] { o = CoopLocalHudFull::GameStep(sh, mv, m.Read(), m.Write(), Ms(0)); });
        game.join();
        CHECK(o.has_value());
        CHECK(m.reads == 0);
        CHECK(m.writes == 0);
    }
    for (const float bad : {0.0f, -10.0f, 5000.0f, std::numeric_limits<float>::quiet_NaN()}) {
        mv.Step(Want{kScreen, bad}, m.Read(), m.Write());
        CHECK(m.writes == 0);
        CHECK(mv.Now() == State::home);
    }
}

TEST_CASE("local hud full: another window shape moves it again, wanted again while going back moves it again") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    StepHidden(mv, Want{kScreen, 1920.0f}, m);
    GameCalc(m);
    mv.Step(Want{kScreen, 1920.0f}, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::full);
    mv.Step(Want{kScreen, 1500.0f}, m.Read(), m.Write());
    CHECK(mv.Now() == State::moving);
    CHECK(PlaceX(m) == doctest::Approx(-420.0f));
    GameCalc(m);
    mv.Step(Want{kScreen, 1500.0f}, m.Read(), m.Write());
    CHECK(mv.Now() == State::full);
    mv.Step(Want{}, m.Read(), m.Write());
    CHECK(mv.Now() == State::back);
    mv.Step(Want{kScreen, 1500.0f}, m.Read(), m.Write());   // (before the game's layout put it back)
    CHECK(mv.Now() == State::moving);
    CHECK(PlaceX(m) == doctest::Approx(-420.0f));
}

TEST_CASE("local hud full: the dirty bit set with a compare-and-swap, the pane's other bits kept") {
    Mem m;
    MakeScreen(m);
    m.Put32(kPane, 0x5);   // (bits the game had set)
    Mover mv;
    int cas_calls = 0;
    mv.SetCas([&](std::uint64_t a, std::uint32_t expected, std::uint32_t desired, std::uint32_t& seen) {
        cas_calls++;
        seen = m.U32(a);
        if (cas_calls == 1) {   // (the game's thread set another bit in between)
            m.Put32(a, seen | 0x100);
            seen |= 0x100;
            return false;
        }
        if (seen != expected) return false;
        m.Put32(a, desired);
        return true;
    });
    StepHidden(mv, Want{kScreen, 1920.0f}, m);
    CHECK(m.U32(kPane) == (0x5u | 0x100u | 0x40u));
    CHECK(cas_calls == 2);
}

// ---- The two threads (review 1, B4: the hide before the move) ----------------------------------------------------------

TEST_CASE("local hud full: from home the pane waits until the present hid PlayerStatus_00 for 2 presents") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    Want w{kScreen, 1920.0f};
    mv.Step(w, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::ready);
    CHECK(m.writes == 0);
    CHECK(PlaceX(m) == doctest::Approx(-1920.0f));
    const std::uint32_t t = mv.Ticket();
    CHECK(t != 0);
    CHECK(mv.Screen() == kScreen);
    w.ack_ticket = t + 1, w.ack_at = 1, w.presents = 10;   // (another hide)
    mv.Step(w, m.Read(), m.Write());
    CHECK(mv.Now() == State::ready);
    w.ack_ticket = t, w.ack_at = 5, w.presents = 6;   // (hidden, but only 1 present ago)
    mv.Step(w, m.Read(), m.Write());
    CHECK(mv.Now() == State::ready);
    CHECK(m.writes == 0);
    w.presents = 7;
    const auto o = mv.Step(w, m.Read(), m.Write());
    CHECK(mv.Now() == State::moving);
    CHECK(mv.Ticket() == 0);
    CHECK(PlaceX(m) == doctest::Approx(0.0f));
    bool said = false;
    for (const auto& n : o.notes) said = said || n.find("hidden first") != std::string::npos;
    CHECK(said);
    // (back home, then wanted again: a new hide is asked for, the old one does not count)
    GameCalc(m);
    mv.Step(w, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::full);
    mv.Step(Want{}, m.Read(), m.Write());
    GameCalc(m);
    mv.Step(Want{}, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::home);
    w.presents = 100;
    mv.Step(w, m.Read(), m.Write());
    CHECK(mv.Now() == State::ready);
    CHECK(mv.Ticket() != t);
    mv.Step(w, m.Read(), m.Write());   // (w still holds the old ticket's hide)
    CHECK(mv.Now() == State::ready);
    CHECK(PlaceX(m) == doctest::Approx(-1920.0f));
}

TEST_CASE("local hud full: ready, then not wanted, another screen or never hidden: home, nothing written") {
    Mem m;
    MakeScreen(m);
    Mover mv;
    mv.Step(Want{kScreen, 1920.0f}, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::ready);
    mv.Step(Want{}, m.Read(), m.Write());
    CHECK(mv.Now() == State::home);
    mv.Step(Want{kScreen, 1920.0f}, m.Read(), m.Write());
    REQUIRE(mv.Now() == State::ready);
    mv.Step(Want{kScreen + 8, 1920.0f}, m.Read(), m.Write());
    CHECK(mv.Now() == State::home);
    CHECK(m.writes == 0);
    // (the present never hides it: home again after kAckFrames, a few times, then the old size for the run)
    for (int k = 0; k < 10000 && mv.Now() != State::off; k++) mv.Step(Want{kScreen, 1920.0f}, m.Read(), m.Write());
    CHECK(mv.Now() == State::off);
    CHECK(mv.Why().find("never hid") != std::string::npos);
    CHECK(m.writes == 0);
    CHECK(PlaceX(m) == doctest::Approx(-1920.0f));
    // (fix round 2) off for the run: the game's thread's step takes no turn and reads nothing any more, wanted or not,
    // so it never waits for a present's turn (and no present for its) for the rest of the run
    for (const std::uint64_t wanted : {kScreen, std::uint64_t{0}}) {
        Shared sh;
        sh.Want(wanted, 1920.0f);
        CoopLocalHudFull::Turn present = CoopLocalHudFull::Turn::Present(sh);
        REQUIRE(present.Mine());
        const int reads = m.reads;
        std::optional<CoopLocalHudFull::Out> o;
        std::thread game([&] { o = CoopLocalHudFull::GameStep(sh, mv, m.Read(), m.Write(), Ms(0)); });
        game.join();
        CHECK(o.has_value());
        CHECK(m.reads == reads);
        CHECK(m.writes == 0);
        CHECK(mv.Now() == State::off);
    }
    // (the game moved the pane while ready: home, waits for it)
    Mem m2;
    MakeScreen(m2);
    Mover mv2;
    mv2.Step(Want{kScreen, 1920.0f}, m2.Read(), m2.Write());
    REQUIRE(mv2.Now() == State::ready);
    m2.PutF(kPane + kPlace, -1700.0f);
    Want w{kScreen, 1920.0f};
    w.ack_ticket = mv2.Ticket(), w.ack_at = 1, w.presents = 10;
    mv2.Step(w, m2.Read(), m2.Write());
    CHECK(mv2.Now() == State::home);
    CHECK(PlaceX(m2) == doctest::Approx(-1700.0f));
}

TEST_CASE("local hud full: the present hides PlayerStatus_00 for a ready Mover and says so once it holds the hide") {
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    using CoopLocalHudFull::Decide;
    CHECK(Decide(State::ready, kScreen, 1920, kScreen, plan) == Show::away);
    CHECK(Decide(State::ready, kScreen, 1000, kScreen, plan) == Show::away);   // (hidden for any size: not moved yet)
    CHECK(Decide(State::ready, kScreen, 1920, kScreen, std::nullopt) == Show::old);   // (whole: the pane is home)
    CHECK(Decide(State::ready, kScreen, 1920, kScreen + 8, plan) == Show::old);
    CHECK(Decide(State::ready, kScreen, 1920, 0, plan) == Show::old);
    CoopLocalHudFull::Shared sh;
    sh.Publish(State::ready, kScreen, 1920, 7);
    auto seen = CoopLocalHudFull::SeeNow(sh, kScreen, plan);
    CHECK(seen.show == Show::away);
    CHECK(seen.ready_ticket == 7);
    CHECK(CoopLocalHudFull::SeeNow(sh, kScreen, std::nullopt).ready_ticket == 0);
    CoopLocalHudFull::Presented(sh, 7, false);   // (not held: no acknowledgement)
    CHECK(sh.ack_ticket.load() == 0);
    CHECK(sh.presents.load() == 1);
    CoopLocalHudFull::Presented(sh, 7, true);
    CHECK(sh.ack_ticket.load() == 7);
    CHECK(sh.ack_at.load() == 2);
    CoopLocalHudFull::Presented(sh, 7, true);   // (still hidden: the first present it was hidden counts)
    CHECK(sh.ack_at.load() == 2);
    CHECK(sh.presents.load() == 3);
    auto w = CoopLocalHudFull::WantNow(sh);
    CHECK(w.ack_ticket == 7);
    CHECK(w.presents == 3);
    CoopLocalHudFull::Presented(sh, 7, false);   // (a present that did not hide it takes it back)
    CHECK(sh.ack_ticket.load() == 0);
    CoopLocalHudFull::Presented(sh, 0, true);   // (nothing asked: nothing acknowledged)
    CHECK(sh.ack_ticket.load() == 0);
    // (review 2) a present that saw no ready Mover takes the hide back too (the plan gone, another screen)
    CoopLocalHudFull::Presented(sh, 7, true);
    REQUIRE(sh.ack_ticket.load() == 7);
    const std::uint64_t first = sh.ack_at.load();
    CoopLocalHudFull::Presented(sh, 0, false);
    CHECK(sh.ack_ticket.load() == 0);
    CoopLocalHudFull::Presented(sh, 7, true);   // (hidden again: counted from this present, not the first one)
    CHECK(sh.ack_ticket.load() == 7);
    CHECK(sh.ack_at.load() == first + 2);
    CoopLocalHudFull::Presented(sh, 0, true);   // (off the window for a Mover on its way: no hide to keep)
    CHECK(sh.ack_ticket.load() == 0);
    sh.Publish(State::moving, kScreen, 1920);
    seen = CoopLocalHudFull::SeeNow(sh, kScreen, plan);
    CHECK(seen.show == Show::away);
    CHECK(seen.ready_ticket == 0);
}

TEST_CASE("local hud full: the canvas read back holds the hide only once it was written") {
    std::vector<std::uint8_t> mem(0x1000, 0);
    const std::uint64_t base = 0x10000, c = base + 0x400;
    const auto at = [&](std::uint64_t a) { return mem.data() + (a - base); };
    CoopLocalSplit::CanvasMtx mx{};
    mx[0] = 2.0f / 3840, mx[5] = 2.0f / 2160, mx[10] = 1, mx[15] = 1;
    CoopLocalSplit::CanvasMtx stored = mx;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) stored[16 + j * 4 + i] = mx[j * 4 + i];
        stored[16 + j * 4 + 1] = -mx[j * 4 + 1];
    }
    std::memcpy(at(c - CoopLocalSplit::kCanvasScreen), &kPlayerStatus, 8);
    std::memcpy(at(c + CoopLocalSplit::kCanvasMtx), stored.data(), sizeof stored);
    bool fail_writes = false;
    const CoopLocalSplit::HudCanvases::Read read = [&](std::uint64_t a, void* o, std::size_t n) {
        if (a < base || a + n > base + mem.size()) return false;
        std::memcpy(o, at(a), n);
        return true;
    };
    const CoopLocalSplit::HudCanvases::Write write = [&](std::uint64_t a, const void* v, std::size_t n) {
        if (fail_writes || a < base || a + n > base + mem.size()) return false;
        std::memcpy(at(a), v, n);
        return true;
    };
    CoopLocalSplit::HudCanvases canvases;
    CHECK(canvases.Note(c, kPlayerStatus, 1));
    const auto away = [](std::uint64_t) { return CoopLocalHudFull::kAway; };
    CHECK_FALSE(canvases.Holds(kPlayerStatus, CoopLocalHudFull::kAway, read));   // (not set up yet)
    canvases.Step(true, away, 1, read, write);                                    // (settling: not written)
    CHECK_FALSE(canvases.Holds(kPlayerStatus, CoopLocalHudFull::kAway, read));
    fail_writes = true;
    canvases.Step(true, away, 10, read, write);
    CHECK_FALSE(canvases.Holds(kPlayerStatus, CoopLocalHudFull::kAway, read));   // (the write failed)
    fail_writes = false;
    CHECK(canvases.Step(true, away, 11, read, write) == 1);
    CHECK(canvases.Holds(kPlayerStatus, CoopLocalHudFull::kAway, read));
    CHECK_FALSE(canvases.Holds(kPlayerStatus, CoopLocalSplit::Fit{}, read));
    CHECK_FALSE(canvases.Holds(kMapMenu, CoopLocalHudFull::kAway, read));
    CHECK(canvases.CanvasOf(kPlayerStatus) == c);
}

namespace {
// One run of both threads in a given order. Each present: draws PlayerStatus_00 from what the game's thread said (its
// canvas write may fail: then neither the plan nor a hide is passed on), then wants and acknowledges
// (coop_local_game.cpp). Each game frame: the Mover steps and says,
// the game's layout calculates, then the game draws its HUD with the fit the canvas holds NOW: drawn full, the left
// group must be moved; drawn old (half size, or the whole picture), it must be home. `order(tick)`: 0 present, then
// game; 1 game, then present; 2 present only; 3 game only. `split(tick)`: the views split this tick.
struct Run {
    int full_draws = 0, old_draws = 0, away_draws = 0, wrong = 0;
    State end = State::home;
};
template <class Order, class Split, class Fail>
Run Both(int ticks, Order order, Split split, Fail fail_write) {
    Mem m;
    MakeScreen(m);
    Mover mv;
    Shared sh;
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    Canvas canvas{Show::old};
    Run r;
    Draws d;
    // (review 2: the module's own steps, PresentOnce and GameOnce above, each in its turn)
    const auto present = [&](int t) {
        const bool sp = split(t);
        const Shown shown = PresentOnce(sh, canvas, sp ? plan : kNoPlan, fail_write(t));
        if (!shown.mine || (!sp && shown.show == Show::full)) r.wrong++;
    };
    const auto game = [&] {
        if (!GameOnce(sh, mv, m, canvas, d)) r.wrong++;   // (one thread here: every turn is free)
        r.full_draws = d.full, r.old_draws = d.old, r.away_draws = d.away;
    };
    for (int t = 0; t < ticks; t++) {
        switch (order(t)) {
        case 0: present(t), game(); break;
        case 1: game(), present(t); break;
        case 2: present(t); break;
        default: game(); break;
        }
    }
    r.wrong += d.wrong;
    r.end = mv.Now();
    return r;
}
}  // namespace

TEST_CASE("local hud full: the present and game threads in either order, never drawn at the wrong place") {
    const auto split = [](int t) { return (t / 37) % 3 != 1; };   // (split, then whole for a while, again and again)
    const auto never = [](int) { return false; };
    // the present first each frame (the order the first test had)
    const Run a = Both(400, [](int) { return 0; }, split, never);
    CHECK(a.wrong == 0);
    CHECK(a.full_draws > 200);
    CHECK(a.end != State::off);
    // the game's thread first each frame: the order that showed P1's hearts mid-half before the hide was asked for
    const Run b = Both(400, [](int) { return 1; }, split, never);
    CHECK(b.wrong == 0);
    CHECK(b.full_draws > 200);
    CHECK(b.end != State::off);
    // two game frames to a present, and two presents to a game frame
    const Run c = Both(600, [](int t) { return t % 3 == 2 ? 3 : t % 3 == 1 ? 1 : 0; }, split, never);
    CHECK(c.wrong == 0);
    CHECK(c.full_draws > 150);
    const Run d = Both(600, [](int t) { return t % 3 == 0 ? 2 : t % 3 == 1 ? 1 : 0; }, split, never);
    CHECK(d.wrong == 0);
    CHECK(d.full_draws > 150);
    CHECK(d.end != State::off);
}

TEST_CASE("local hud full: both threads in a shuffled order with failed canvas writes, never drawn at the wrong place") {
    for (std::uint32_t seed : {1u, 7u, 1234u, 99991u}) {
        std::uint32_t x = seed;
        const auto next = [&x] { return x = x * 1664525u + 1013904223u, x >> 8; };
        std::vector<int> orders(5000), fails(5000);
        std::vector<bool> splits(5000);
        bool sp = true;
        int left = 50;
        for (int t = 0; t < 5000; t++) {
            orders[static_cast<std::size_t>(t)] = static_cast<int>(next() % 4);
            fails[static_cast<std::size_t>(t)] = next() % 10 == 0 ? 1 : 0;
            if (--left <= 0) sp = !sp, left = 10 + static_cast<int>(next() % 90);
            splits[static_cast<std::size_t>(t)] = sp;
        }
        const Run r = Both(
            5000, [&](int t) { return orders[static_cast<std::size_t>(t)]; }, [&](int t) { return splits[static_cast<std::size_t>(t)]; },
            [&](int t) { return fails[static_cast<std::size_t>(t)] != 0; });
        CAPTURE(seed);
        CHECK(r.wrong == 0);
        CHECK(r.full_draws > 1000);
        CHECK(r.old_draws > 500);
        CHECK(r.end != State::off);
    }
}

// ---- One turn at a time, the count read first (review 2, B6) -------------------------------------------------------------

namespace {
// Shared's words as WantNowOf reads them, with `tap` run before each load: the test runs a whole present there, as
// the present thread may between any two of the game's thread's loads.
template <class T>
struct TapWord {
    const std::atomic<T>& word;
    const std::function<void()>& tap;
    T load(std::memory_order order) const {
        tap();
        return word.load(order);
    }
};
struct TapShared {
    TapWord<std::uint64_t> want_screen;
    TapWord<float> want_shift;
    TapWord<std::uint32_t> ack_ticket;
    TapWord<std::uint64_t> ack_at, presents;
    TapShared(const Shared& sh, const std::function<void()>& tap)
        : want_screen{sh.want_screen, tap}, want_shift{sh.want_shift, tap}, ack_ticket{sh.ack_ticket, tap},
          ack_at{sh.ack_at, tap}, presents{sh.presents, tap} {}
};
constexpr int kWantLoads = 5;   // (WantNowOf's loads)
// The present that runs inside the game's thread's read:
//  plan_gone: the split ends (the whole picture's fit stored, nothing wanted any more);
//  hide_lost: the plan is still up but PlayerStatus_00's canvas does not hold the hide (set up again by the game: it
//             holds the game's own matrix, and the read back says so);
//  hide_kept: one more present with it hidden (the hide is then old enough: the Mover may move).
enum class Late { plan_gone, hide_lost, hide_kept };
struct Raced {
    State state = State::home;
    Show canvas = Show::old;
    float place = 0, global = 0;
    int loads = 0;
    bool set = false;   // (the run got to its starting point)
};
// The Mover ready and its hide ONE present short of old enough. Then the game's thread reads the present's words
// (WantNowOf, the turns aside: the load order alone) and one present of kind `late` runs before its load number `at`
// (kWantLoads: after the last one). Then the Mover steps on what was read and the game's layout runs.
Raced RaceWantNow(int at, Late late) {
    Mem m;
    MakeScreen(m);
    Mover mv;
    Shared sh;
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    Canvas canvas{Show::old};
    Raced r;
    for (int i = 0; i < 40 && !r.set; i++) {
        PresentOnce(sh, canvas, plan);
        const Want w = CoopLocalHudFull::WantNow(sh);
        if (mv.Now() == State::ready && w.ack_ticket == mv.Ticket() && w.presents + 1 == w.ack_at + Mover::kAckPresents) {
            r.set = true;
        } else {
            mv.Step(w, m.Read(), m.Write());
            sh.Publish(mv.Now(), mv.Screen(), mv.Shift(), mv.Ticket());
            GameCalc(m);
        }
    }
    if (!r.set) return r;
    const auto present = [&] {
        switch (late) {
        case Late::plan_gone: PresentOnce(sh, canvas, kNoPlan); break;
        case Late::hide_lost:
            PresentOnce(sh, canvas, plan, true);
            canvas.store(Show::old);   // (the game's own matrix: the whole picture's fit)
            break;
        case Late::hide_kept: PresentOnce(sh, canvas, plan); break;
        }
    };
    const std::function<void()> tap = [&] {
        if (r.loads++ == at) present();
    };
    const Want w = CoopLocalHudFull::WantNowOf(TapShared(sh, tap));
    if (at >= r.loads) present();
    mv.Step(w, m.Read(), m.Write());
    sh.Publish(mv.Now(), mv.Screen(), mv.Shift(), mv.Ticket());
    GameCalc(m);
    r.state = mv.Now(), r.canvas = canvas.load(), r.place = PlaceX(m), r.global = Global(m);
    return r;
}
}  // namespace

TEST_CASE("local hud full: the count is read first, a present before any of WantNow's loads never moves the pane under its fit") {
    // (review 2, B6: read in the present's own order, a whole present between two loads gave the Mover the old plan or
    // the old hide with the new count, and it moved N_ScaleL_00 while the canvas held the whole picture's fit)
    for (const Late late : {Late::plan_gone, Late::hide_lost}) {
        for (int at = 0; at <= kWantLoads; at++) {
            CAPTURE(static_cast<int>(late));
            CAPTURE(at);
            const Raced r = RaceWantNow(at, late);
            REQUIRE(r.set);
            CHECK(r.loads == kWantLoads);
            CHECK(r.canvas == Show::old);                      // (that present stored a fit that shows the pieces)
            CHECK(r.state != State::moving);                   // (so the pane must not have been moved)
            CHECK(r.place == doctest::Approx(-1920.0f));
            CHECK(r.global == doctest::Approx(-1920.0f));
        }
    }
    // the starting point really is one present short: one more hidden present, read whole, lets the Mover move (and
    // the pieces are off the window then); read with the older count it only waits a frame longer
    const Raced before = RaceWantNow(0, Late::hide_kept);
    REQUIRE(before.set);
    CHECK(before.state == State::moving);
    CHECK(before.canvas == Show::away);
    CHECK(before.place == doctest::Approx(0.0f));
    for (int at = 1; at <= kWantLoads; at++) {
        CAPTURE(at);
        const Raced r = RaceWantNow(at, Late::hide_kept);
        REQUIRE(r.set);
        CHECK(r.state == State::ready);
        CHECK(r.canvas == Show::away);
        CHECK(r.place == doctest::Approx(-1920.0f));
    }
    // the words as WantNow gives them
    Shared sh;
    sh.Want(kScreen, 1920.0f);
    sh.Publish(State::ready, kScreen, 1920.0f, 3);
    CoopLocalHudFull::Presented(sh, 3, true);
    CoopLocalHudFull::Presented(sh, 3, true);
    const Want w = CoopLocalHudFull::WantNow(sh);
    CHECK(w.screen == kScreen);
    CHECK(w.shift == doctest::Approx(1920.0f));
    CHECK(w.ack_ticket == 3);
    CHECK(w.ack_at == 1);
    CHECK(w.presents == 2);
}

TEST_CASE("local hud full: a hide counts only while every present since held it, the plan gone without its fit held too") {
    // The Mover ready, the hide acknowledged. The split ends, but the canvas does not hold the whole picture's fit as
    // given (set up again by the game), so the plan is not passed on: the game's thread still reads the old plan. Those
    // presents take the hide back, so its count never gets old enough and the pane stays home under the game's own fit.
    Mem m;
    MakeScreen(m);
    Mover mv;
    Shared sh;
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    Canvas canvas{Show::old};
    Draws d;
    for (int i = 0; i < 40 && !(mv.Now() == State::ready && sh.ack_ticket.load() != 0); i++) {
        PresentOnce(sh, canvas, plan);
        if (!(mv.Now() == State::ready && sh.ack_ticket.load() != 0)) GameOnce(sh, mv, m, canvas, d);
    }
    REQUIRE(mv.Now() == State::ready);
    REQUIRE(sh.ack_ticket.load() == mv.Ticket());
    for (int i = 0; i < 6; i++) {
        PresentOnce(sh, canvas, kNoPlan, true);   // (whole now, its fit not held)
        canvas.store(Show::old);                  // (the canvas: the game's own matrix)
        CHECK(sh.ack_ticket.load() == 0);
        CHECK(sh.want_screen.load() == kScreen);   // (the old plan is still what the game's thread reads)
        GameOnce(sh, mv, m, canvas, d);
        CHECK(mv.Now() == State::ready);
        CHECK(PlaceX(m) == doctest::Approx(-1920.0f));
    }
    CHECK(d.wrong == 0);
    CHECK(m.writes == 0);
    // held again: the plan gone is passed on and the Mover goes home, nothing written
    PresentOnce(sh, canvas, kNoPlan);
    GameOnce(sh, mv, m, canvas, d);
    CHECK(mv.Now() == State::home);
    CHECK(m.writes == 0);
    CHECK(d.wrong == 0);
}

TEST_CASE("local hud full: a thread's step is its turn, the other thread's does not begin inside it") {
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    // the game's thread during a present's turn: nothing this frame, nothing read or written, then its step as ever
    {
        Mem m;
        MakeScreen(m);
        Mover mv;
        Shared sh;
        sh.Want(kScreen, 1920.0f);
        CoopLocalHudFull::Turn present = CoopLocalHudFull::Turn::Present(sh);
        REQUIRE(present.Mine());
        std::optional<CoopLocalHudFull::Out> o;
        std::thread game([&] { o = CoopLocalHudFull::GameStep(sh, mv, m.Read(), m.Write(), Ms(1)); });
        game.join();
        CHECK_FALSE(o.has_value());
        CHECK(m.reads == 0);
        CHECK(mv.Now() == State::home);
        CHECK(sh.state.load() == static_cast<int>(State::home));
        present.End();
        std::thread again([&] { o = CoopLocalHudFull::GameStep(sh, mv, m.Read(), m.Write(), Ms(1)); });
        again.join();
        CHECK(o.has_value());
        CHECK(mv.Now() == State::ready);
        CHECK(sh.state.load() == static_cast<int>(State::ready));
    }
    // a present during the game's thread's step: not its turn, so PlayerStatus_00 off the window and nothing said
    {
        Mem m;
        MakeScreen(m);
        Mover mv;
        Shared sh;
        Canvas canvas{Show::old};
        sh.Want(kScreen, 1920.0f);
        Shown inside{true, Show::full};
        bool tried = false;
        m.before_read = [&] {
            if (tried) return;
            tried = true;
            std::thread present([&] { inside = PresentOnce(sh, canvas, kNoPlan, false, Ms(1)); });
            present.join();
        };
        const auto o = CoopLocalHudFull::GameStep(sh, mv, m.Read(), m.Write());
        m.before_read = nullptr;
        REQUIRE(tried);
        CHECK(o.has_value());
        CHECK_FALSE(inside.mine);
        CHECK(inside.show == Show::away);
        CHECK(canvas.load() == Show::away);
        CHECK(sh.presents.load() == 0);              // (not counted)
        CHECK(sh.want_screen.load() == kScreen);     // (its plan, none, not passed on)
        CHECK(mv.Now() == State::ready);
        // the step over: the next present has its turn
        const Shown after = PresentOnce(sh, canvas, plan);
        CHECK(after.mine);
        CHECK(after.show == Show::away);   // (hidden for the ready Mover)
        CHECK(sh.presents.load() == 1);
        CHECK(sh.ack_ticket.load() == mv.Ticket());
    }
    // the turns switched off: every step goes at once (fix round 1's behaviour)
    {
        Shared off(false);
        const CoopLocalHudFull::Turn a = CoopLocalHudFull::Turn::Present(off), b = CoopLocalHudFull::Turn::Game(off);
        CHECK(a.Mine());
        CHECK(b.Mine());
        CHECK_FALSE(CoopLocalHudFull::Turn().Mine());
    }
}

namespace {
// The Mover ready and its hide old enough: it moves the pane at its next step. The split ends right then: a whole
// present arrives while the game's thread is INSIDE that step, after it read the present's words and before it writes
// the pane (at the step's guest read number `at`). `turns` false: no turns, the present runs there.
struct Arrived {
    State state = State::home;
    Show canvas = Show::old;
    float global = 0;
    bool set = false, arrived = false, wrong = false;
    bool done_inside = false;   // (the late present was over while the game's thread was still inside its step)
    int wrong_after = 0;
    State end = State::home;
};
Arrived LatePresent(bool turns, int at) {
    Mem m;
    MakeScreen(m);
    Mover mv;
    Shared sh(turns);
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    Canvas canvas{Show::old};
    Draws d;
    Arrived r;
    for (int i = 0; i < 40 && !r.set; i++) {
        PresentOnce(sh, canvas, plan);
        const Want w = CoopLocalHudFull::WantNow(sh);
        if (mv.Now() == State::ready && w.ack_ticket == mv.Ticket() && w.presents >= w.ack_at + Mover::kAckPresents) r.set = true;
        else GameOnce(sh, mv, m, canvas, d);
    }
    if (!r.set || d.wrong != 0) return r.set = false, r;
    std::thread late;
    std::atomic<bool> done{false};
    int reads = 0;
    m.before_read = [&] {
        if (reads++ != at) return;
        r.arrived = true;
        late = std::thread([&] {
            PresentOnce(sh, canvas, kNoPlan, false, std::chrono::seconds(30));
            done.store(true);
        });
        // (give it all the time it needs to run here, inside the step: without the turns it does; with them it can
        // not, as this thread holds the step's turn, so it is still waiting when the step goes on)
        const auto until = std::chrono::steady_clock::now() + Ms(300);
        while (!done.load() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(Ms(1));
        r.done_inside = done.load();
    };
    CoopLocalHudFull::GameStep(sh, mv, m.Read(), m.Write());
    m.before_read = nullptr;
    if (late.joinable()) late.join();
    GameCalc(m);
    r.state = mv.Now(), r.canvas = canvas.load(), r.global = Global(m);
    r.wrong = r.canvas != Show::away && std::fabs(r.global + 1920.0f) > 0.5f;   // (whole: shown, so it must be home)
    // whole from here on: the pane goes home, the whole picture's HUD is shown, never at a wrong place
    Draws after;
    for (int i = 0; i < 12; i++) {
        PresentOnce(sh, canvas, kNoPlan);
        GameOnce(sh, mv, m, canvas, after);
    }
    r.wrong_after = after.wrong, r.end = mv.Now();
    return r;
}
}  // namespace

TEST_CASE("local hud full: a whole present arriving inside the Mover's step waits for its end, no fit stored under the move") {
    // (the reads of the step before the pane is written: the screen, its layout, the pane's layout, its place x and y,
    // its global x)
    for (int at = 0; at < 6; at++) {
        CAPTURE(at);
        const Arrived r = LatePresent(true, at);
        REQUIRE(r.set);
        REQUIRE(r.arrived);
        CHECK_FALSE(r.done_inside);          // (it waited for the step's end)
        CHECK(r.state == State::moving);     // (the hide was old enough: moved)
        CHECK(r.canvas == Show::away);       // (the present ran after the step: it saw the move and kept it hidden)
        CHECK_FALSE(r.wrong);
        CHECK(r.wrong_after == 0);
        CHECK(r.end == State::home);
    }
    // Without the turns the same arrival is the wrong frame review 2 found one case of: the whole picture's fit stored,
    // then the pane moved under it. (This is what the turn is for; the load order cannot see it.)
    for (int at = 0; at < 6; at++) {
        CAPTURE(at);
        const Arrived r = LatePresent(false, at);
        REQUIRE(r.set);
        REQUIRE(r.arrived);
        CHECK(r.done_inside);   // (no turns: it ran inside the step)
        CHECK(r.canvas == Show::old);
        CHECK(r.state == State::moving);
        CHECK(r.wrong);
        CHECK(r.end == State::home);   // (it still goes home after)
    }
}

TEST_CASE("local hud full: both threads running freely with the split on and off, never drawn at the wrong place") {
    const auto plan = CoopLocalHudFull::StatusPlan(kLeft, 1920, 1080);
    for (int run = 0; run < 3; run++) {
        Mem m;
        MakeScreen(m);
        Mover mv;
        Shared sh;
        Canvas canvas{Show::old};
        constexpr int kSteps = 4000, kAhead = 6;
        std::atomic<int> presents{0}, frames{0}, not_mine{0}, whole_full{0};
        // (neither thread runs more than kAhead steps ahead of the other, so they really interleave; which one runs
        // inside which gap is the machine's choice)
        std::thread present([&] {
            for (int t = 0; t < kSteps; t++) {
                const bool sp = (t / (41 + run * 6)) % 3 != 1;
                const Shown shown = PresentOnce(sh, canvas, sp ? plan : kNoPlan, t % 17 == 5, std::chrono::seconds(30));
                if (!shown.mine) not_mine.fetch_add(1);
                if (!sp && shown.show == Show::full) whole_full.fetch_add(1);
                presents.store(t + 1);
                while (frames.load() + kAhead < t && frames.load() < kSteps) std::this_thread::yield();
            }
        });
        Draws d;
        int skipped = 0;
        for (int f = 0; f < kSteps; f++) {
            if (!GameOnce(sh, mv, m, canvas, d, std::chrono::seconds(30))) skipped++;
            frames.store(f + 1);
            while (presents.load() + kAhead < f && presents.load() < kSteps) std::this_thread::yield();
        }
        present.join();
        CAPTURE(run);
        CHECK(d.wrong == 0);
        CHECK(whole_full.load() == 0);
        CHECK(not_mine.load() == 0);   // (each waited for the other's short step)
        CHECK(skipped == 0);
        CHECK(d.full > 0);
        CHECK(d.old > 0);
        CHECK(mv.Now() != State::off);
    }
}

// ---- Player 2's notice (review 1, B3) ----------------------------------------------------------------------------------

TEST_CASE("local hud full: player 2's notice fitted into her half, not her full-size HUD box") {
    const float px = std::max(14.0f, 1080.0f / 40.0f);
    const Box hud = P2Hud(kRightBox, 1920, 1080, true);
    REQUIRE(hud.w == doctest::Approx(1920));   // (her HUD box at full size: past the window's right edge)
    // DrawNotice is given her HUD box: the room is what of it is on the window, her half, as her view gives
    const float room = NoticeRoom(&hud, 1920, px);
    CHECK(room == doctest::Approx(960 - 2 * px));
    CHECK(room == doctest::Approx(NoticeRoom(&kRightBox, 1920, px)));
    CHECK(hud.x + px + room <= 1920.0f + 0.01f);
    CHECK(hud.x == doctest::Approx(kRightBox.x));   // (the line starts where it did: her half's left edge)
    // not full, stacked, at 4K: as before (the box's own width)
    const Box old_hud = CoopLocalHud::HudBox(kRightBox, 1920, 1080);
    CHECK(NoticeRoom(&old_hud, 1920, px) == doctest::Approx(old_hud.w - 2 * px));
    const Box low_hud = P2Hud(kLowBox, 1920, 1080, true);
    CHECK(NoticeRoom(&low_hud, 1920, px) == doctest::Approx(low_hud.w - 2 * px));
    const Box right4k{1920, 0, 1920, 2160};
    const Box hud4k = P2Hud(right4k, 3840, 2160, true);
    CHECK(NoticeRoom(&hud4k, 3840, 54) == doctest::Approx(1920 - 108));
    CHECK(NoticeRoom(nullptr, 1920, px) == doctest::Approx(1920 - 2 * px));
    const Box none{960, 0, 0, 1080};
    CHECK(NoticeRoom(&none, 1920, px) == doctest::Approx(1920 - 2 * px));
}

TEST_CASE("local hud full: player 2's HUD placed in her view, the buttons in the right box only at full size") {
    Stats s;
    s.life = 4 * 3, s.max_life = 4 * 3, s.mp = -1, s.mp_max = -1, s.rupees = 5, s.sword = "Weapon_Sword_Kokiri", s.item = "Item_Slingshot";
    const auto same = [](const Layout& a, const Layout& b) {
        if (a.pieces.size() != b.pieces.size() || a.texts.size() != b.texts.size()) return false;
        for (std::size_t i = 0; i < a.pieces.size(); i++)
            if (!(a.pieces[i].at == b.pieces[i].at) || a.pieces[i].art != b.pieces[i].art) return false;
        return true;
    };
    // full, side by side: PlaceP2 with the right box and its own button top
    const Box hud = P2Hud(kRightBox, 1920, 1080, true), right = P2HudRight(kRightBox, 1920, 1080, true);
    const Layout in = PlaceIn(kRightBox, 1920, 1080, hud, s, true, CoopLocalHud::ButtonTop(hud, 1920), nullptr, true);
    CHECK(same(in, PlaceP2(hud, right, s, true, CoopLocalHud::ButtonTop(right, 1920), nullptr)));
    for (const auto& p : in.pieces) CHECK(p.at.x + p.at.w <= 1920 + 1);
    // off: Place in the old box, exactly as RC2
    const Box old_hud = CoopLocalHud::HudBox(kRightBox, 1920, 1080);
    const float top = CoopLocalHud::ButtonTop(old_hud, 1920);
    CHECK(same(PlaceIn(kRightBox, 1920, 1080, old_hud, s, true, top, nullptr, false), CoopLocalHud::Place(old_hud, s, true, top, nullptr)));
    // stacked, full on: one box, Place as before
    const Box low_hud = P2Hud(kLowBox, 1920, 1080, true);
    const float low_top = CoopLocalHud::ButtonTop(low_hud, 1920);
    CHECK(same(PlaceIn(kLowBox, 1920, 1080, low_hud, s, true, low_top, nullptr, true),
               CoopLocalHud::Place(low_hud, s, true, low_top, nullptr)));
}
