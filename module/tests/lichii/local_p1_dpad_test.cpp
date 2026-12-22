// Tests for player 1's d-pad shortcut row in his own half (stream rc2hud-1, lichii/hook/coop_local_p1_dpad.h) and the
// read-only probe of the game's own row (coop_local_p1_dpad_probe.h): when it is drawn (never with the game's own row
// seen), where (on the box the game's PlayerStatus_00 is drawn in, half or full size), and how (his hearts, Navi's rest
// look). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_dpad_row.h"
#include "coop_local_hud.h"
#include "coop_local_p1_dpad.h"
#include "coop_local_p1_dpad_probe.h"
#include "coop_local_hud_anchor.h"   // (rc2hud-1 glue: rc2-auto-7's P2Hud)
#include "coop_local_hud_full.h"     // (rc2hud-1 glue: rc2-auto-7's plan)

namespace {

using CoopLocalHud::Box;
using CoopLocalP1Dpad::In;
using CoopLocalP1Dpad::Mode;
using CoopLocalP1Dpad::StatusFit;
using CoopLocalP1Dpad::Why;
using CoopLocalP1DpadProbe::Verdict;
namespace Probe = CoopLocalP1DpadProbe;

In Up(Mode mode = Mode::automatic) {
    In in;
    in.mode = mode;
    in.ocarina = "Item_Ocarina_Time";
    in.game = Verdict::hidden;
    in.carousel_free = true;
    in.menu_open = false;
    in.screen = true;
    in.away = false;
    in.box = true;
    return in;
}

// ---- A fake guest memory with one PlayerStatus_00 screen ----------------------------------------------------------
struct Guest {
    static constexpr std::uint64_t kBase = 0x10000000;
    std::vector<std::uint8_t> mem = std::vector<std::uint8_t>(0x10000, 0);
    std::uint64_t screen = kBase + 0x100, layout = kBase + 0x1000, res = kBase + 0x2000, names = kBase + 0x2100,
                  panes = kBase + 0x3000, strings = kBase + 0x5000, open_at = kBase + 0x6000;
    std::uint64_t next_string = strings;

    void Put(std::uint64_t at, const void* v, std::size_t n) { std::memcpy(&mem[at - kBase], v, n); }
    void Put64(std::uint64_t at, std::uint64_t v) { Put(at, &v, 8); }
    void Put32(std::uint64_t at, std::uint32_t v) { Put(at, &v, 4); }
    void PutF(std::uint64_t at, float v) { Put(at, &v, 4); }
    std::uint64_t Str(const char* s) {
        const std::uint64_t at = next_string;
        Put(at, s, std::strlen(s) + 1);
        next_string += 64;
        return at;
    }
    std::uint64_t Pane(int i) const { return panes + Probe::kPaneSize * static_cast<std::uint64_t>(i); }
    // Panes: 0 N_ScaleL_00 (his hearts), 1 N_Other_00, 2 Pa_GuideCross_00 (the row).
    Guest() {
        Put64(screen, Probe::kPlayerStatus);
        Put64(screen + Probe::kScreenLayout, layout);
        Put64(screen + Probe::kOpenShortCut, open_at);
        Put32(open_at, 1);
        Put64(layout + Probe::kLayoutRes, res);
        Put64(res + Probe::kResName, Str("PlayerStatus_00"));
        Put64(res + Probe::kResPaneNames, names);
        Put64(layout + Probe::kLayoutPanes, panes);
        Put32(layout + Probe::kLayoutCount, 0x00010003);   // (count in the low half)
        const char* n[3] = {"N_ScaleL_00", "N_Other_00", "Pa_GuideCross_00"};
        for (int i = 0; i < 3; i++) {
            Put64(names + 8ull * i, Str(n[i]));
            Put64(Pane(i) + Probe::kPaneLayout, layout);
            Scale(i, 1.0f, 1.0f);
            Put32(Pane(i) + Probe::kPaneFlags, 0x00180001u);
        }
    }
    void Scale(int i, float sx, float sy) {
        const std::uint64_t m = Pane(i) + Probe::kPaneMatrix;
        PutF(m + 0, sx), PutF(m + 4, 0), PutF(m + 8, 0);     // x axis
        PutF(m + 12, 0), PutF(m + 16, sy), PutF(m + 20, 0);  // y axis
    }
    Probe::ReadFn Read() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            if (a < kBase || a + n > kBase + mem.size()) return false;
            std::memcpy(out, &mem[a - kBase], n);
            return true;
        };
    }
};

// ---- The switch and when it is drawn -------------------------------------------------------------------------------
TEST_CASE("p1 d-pad row: switch (default 0, the game's own row only, as RC2)") {
    CHECK(CoopLocalP1Dpad::ModeFrom(nullptr) == Mode::off);
    CHECK(CoopLocalP1Dpad::ModeFrom("") == Mode::off);
    CHECK(CoopLocalP1Dpad::ModeFrom("0") == Mode::off);
    CHECK(CoopLocalP1Dpad::ModeFrom("what") == Mode::off);
    CHECK(CoopLocalP1Dpad::ModeFrom("auto") == Mode::automatic);
    CHECK(CoopLocalP1Dpad::ModeFrom("1") == Mode::automatic);
    CHECK(CoopLocalP1Dpad::ModeFrom("on") == Mode::on);
    CHECK(CoopLocalP1Dpad::ModeFrom("always") == Mode::always);
    CHECK(std::string(CoopLocalP1Dpad::NameOf(Mode::off)) == "0");
    CHECK(std::string(CoopLocalP1Dpad::NameOf(Mode::automatic)) == "auto");
    CHECK(std::string(CoopLocalP1Dpad::NameOf(Mode::on)) == "on");
    CHECK(std::string(CoopLocalP1Dpad::NameOf(Mode::always)) == "always");
    CHECK(In{}.mode == Mode::off);
    CHECK(CoopLocalP1Dpad::WhyOf(In{}) == Why::off);
}

TEST_CASE("p1 d-pad row: auto draws only while the probe sees the game's own row hidden (never two rows)") {
    CHECK(CoopLocalP1Dpad::WhyOf(Up()) == Why::up);
    In in = Up();
    in.game = Verdict::unknown;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::game_unknown);
    in.game = Verdict::shown;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::game_shown);
    // "on" and "always" ignore the probe (the round's A/B still)
    in.mode = Mode::on;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::up);
    in.mode = Mode::always;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::up);
    In fairy = Up();
    fairy.ocarina = "Item_Ocarina_Fairy";
    CHECK(CoopLocalP1Dpad::WhyOf(fairy) == Why::up);
}

TEST_CASE("p1 d-pad row: game progress decides, as on the hardware (no Ocarina, no row)") {
    for (Mode m : {Mode::automatic, Mode::on}) {
        In in = Up(m);
        in.ocarina.clear();
        CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::no_ocarina);
    }
    In in = Up(Mode::always);   // (the test switch: the d-pad mark and Navi alone)
    in.ocarina.clear();
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::up);
}

TEST_CASE("p1 d-pad row: carousel, menu, screen, his HUD away and auto-7's move each keep it out") {
    In in = Up();
    in = Up(), in.carousel_free = false;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::carousel);
    in = Up(), in.menu_open = true;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::menu);
    in = Up(), in.screen = false;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::no_screen);
    in = Up(), in.away = true;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::away);
    in = Up(), in.away = std::nullopt;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::away_unknown);
    in = Up(), in.box = false;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::no_box);
    // (the first reason that holds is said: off before everything)
    in.mode = Mode::off, in.carousel_free = false, in.screen = false, in.game = Verdict::shown;
    CHECK(CoopLocalP1Dpad::WhyOf(in) == Why::off);
    for (int w = 0; w <= static_cast<int>(Why::no_box); ++w)
        CHECK(std::string(CoopLocalP1Dpad::NameOf(static_cast<Why>(w))) != "?");
}

TEST_CASE("p1 d-pad row: his HUD state goes stale (the canvas and calc threads stop)") {
    CoopLocalP1MapSeen::Seen s;
    CHECK_FALSE(s.ScreenUp(1000));
    CHECK_FALSE(s.EventNow(1000).has_value());
    s.Screen(1000);
    s.Event(false, 1000);
    CHECK(s.ScreenUp(1200));
    CHECK_FALSE(s.ScreenUp(1201));
    REQUIRE(s.EventNow(1900).has_value());
    CHECK_FALSE(*s.EventNow(1900));
    CHECK_FALSE(s.EventNow(2001).has_value());
    CHECK(&CoopLocalP1Dpad::Status() != &CoopLocalP1MapSeen::The());
}

// ---- The probe ----------------------------------------------------------------------------------------------------
// (rc2r1-uiscale, B113) As the game keeps it: [screen + 0x28] a holder inside the screen, the layout at [holder + 0x80].
TEST_CASE("p1 d-pad probe (B113): finds the panes through the screen's layout holder, ROOT=0 as RC2.3 does not") {
    Guest g;
    const std::uint64_t holder = g.screen + 0x3f8;
    g.Put64(g.screen + Probe::kScreenLayout, holder);
    g.Put64(holder + Probe::kHolderLayout, g.layout);
    std::string why;
    const auto f = Probe::Find(g.Read(), g.screen, why, true);
    REQUIRE(f.has_value());
    CHECK(f->layout == g.layout);
    CHECK(f->row == g.Pane(2));
    CHECK_FALSE(Probe::Find(g.Read(), g.screen, why, false).has_value());
    CHECK(why.find("is not named PlayerStatus_00") != std::string::npos);
    CHECK(why.find("root off") != std::string::npos);
    CHECK(Probe::RootFrom(nullptr));
    CHECK_FALSE(Probe::RootFrom("0"));
}

TEST_CASE("p1 d-pad probe: finds Pa_GuideCross_00 and N_ScaleL_00 in PlayerStatus_00's pane table, by name") {
    Guest g;
    std::string why;
    const auto f = Probe::Find(g.Read(), g.screen, why);
    REQUIRE(f.has_value());
    CHECK(f->row == g.Pane(2));
    CHECK(f->ref == g.Pane(0));
    CHECK(f->layout == g.layout);
    CHECK(why.find("Pa_GuideCross_00") != std::string::npos);
    // not PlayerStatus_00's screen, another layout's name, or no row pane: nothing
    Guest a;
    a.Put64(a.screen, 0x1234);
    CHECK_FALSE(Probe::Find(a.Read(), a.screen, why).has_value());
    CHECK(why.find("is not PlayerStatus_00") != std::string::npos);
    Guest b;
    b.Put64(b.res + Probe::kResName, b.Str("MapMenu_00"));
    CHECK_FALSE(Probe::Find(b.Read(), b.screen, why).has_value());
    Guest c;
    c.Put64(c.names + 16, c.Str("Pa_Other_00"));
    CHECK_FALSE(Probe::Find(c.Read(), c.screen, why).has_value());
    CHECK(why.find("no pane named") != std::string::npos);
    // a pane whose layout word is not this layout's does not count
    Guest d;
    d.Put64(d.Pane(2) + Probe::kPaneLayout, 0x99);
    CHECK_FALSE(Probe::Find(d.Read(), d.screen, why).has_value());
    // the hearts' group missing is fine (the row is what is read)
    Guest e;
    e.Put64(e.names, e.Str("N_Gone_00"));
    const auto fe = Probe::Find(e.Read(), e.screen, why);
    REQUIRE(fe.has_value());
    CHECK(fe->ref == 0);
    // unreadable screen
    CHECK_FALSE(Probe::Find(g.Read(), 0x42, why).has_value());
}

TEST_CASE("p1 d-pad probe: verdict (collapsed = hidden, the rule decides, else unknown)") {
    Guest g;
    std::string why;
    const auto f = Probe::Find(g.Read(), g.screen, why);
    REQUIRE(f.has_value());
    auto k = Probe::LookAt(g.Read(), *f);
    REQUIRE(k.has_value());
    CHECK(k->sx == doctest::Approx(1.0f));
    CHECK(k->sy == doctest::Approx(1.0f));
    CHECK(k->ref_ok);
    CHECK(k->open == g.open_at);
    REQUIRE(k->open_at.has_value());
    CHECK((*k->open_at)[0] == 1u);
    CHECK(Probe::VerdictOf(k, std::nullopt) == Verdict::unknown);   // (drawn size and no rule: not known)
    CHECK(Probe::VerdictOf(std::nullopt, std::nullopt) == Verdict::unknown);
    const Probe::Rule bit0_clear{0xa8, 0x1, 0x0};
    CHECK(Probe::VerdictOf(k, bit0_clear) == Verdict::shown);       // (flags 0x00180001: bit 0 set)
    g.Put32(g.Pane(2) + Probe::kPaneFlags, 0x00180000u);
    k = Probe::LookAt(g.Read(), *f);
    CHECK(Probe::VerdictOf(k, bit0_clear) == Verdict::hidden);
    // drawn at no size: hidden, rule or not
    g.Scale(2, 0.0f, 1.0f);
    k = Probe::LookAt(g.Read(), *f);
    CHECK(Probe::Collapsed(*k));
    CHECK(Probe::VerdictOf(k, std::nullopt) == Verdict::hidden);
    g.Scale(2, 1.0f, 0.004f);
    CHECK(Probe::VerdictOf(Probe::LookAt(g.Read(), *f), std::nullopt) == Verdict::hidden);
    // a pane that is no longer this layout's: no look
    g.Put64(g.Pane(2) + Probe::kPaneLayout, 0x77);
    CHECK_FALSE(Probe::LookAt(g.Read(), *f).has_value());
}

TEST_CASE("p1 d-pad probe: the rule LICHII_COOP_LOCAL_P1_DPAD_HIDDEN") {
    CHECK_FALSE(Probe::RuleFrom(nullptr).has_value());
    CHECK_FALSE(Probe::RuleFrom("").has_value());
    const auto r = Probe::RuleFrom("0xa8:0x1:0x0");
    REQUIRE(r.has_value());
    CHECK(*r == Probe::Rule{0xa8, 0x1, 0x0});
    CHECK(Probe::RuleFrom("a8:30:10") == Probe::Rule{0xa8, 0x30, 0x10});
    CHECK_FALSE(Probe::RuleFrom("zz").has_value());
    CHECK_FALSE(Probe::RuleFrom("0xa8:0x1").has_value());
    CHECK_FALSE(Probe::RuleFrom("0xa9:0x1:0x0").has_value());   // (not a word's offset)
    CHECK_FALSE(Probe::RuleFrom("0xb0:0x1:0x0").has_value());   // (past the pane)
    CHECK_FALSE(Probe::RuleFrom("0xa8:0x0:0x0").has_value());   // (no bit)
    CHECK_FALSE(Probe::RuleFrom("0xa8:0x1:0x2").has_value());   // (a value outside the mask)
    CHECK_FALSE(Probe::RuleFrom("0xa8:0x1:0x0x").has_value());
    CHECK(Probe::ProbeOn(nullptr));
    CHECK(Probe::ProbeOn("1"));
    CHECK_FALSE(Probe::ProbeOn("0"));
}

TEST_CASE("p1 d-pad probe: says what it found, then only what changed, and searches a new screen again") {
    Guest g;
    Probe::Lines lines;
    Probe::Probe p;
    CHECK(p.Step(g.Read(), 0, std::nullopt, lines) == Verdict::unknown);
    CHECK(lines.Take().empty());
    CHECK(p.Step(g.Read(), g.screen, std::nullopt, lines) == Verdict::unknown);
    auto said = lines.Take();
    REQUIRE(said.size() == 2);
    CHECK(said[0].find("found Pa_GuideCross_00") != std::string::npos);
    CHECK(said[1].find("verdict unknown") != std::string::npos);
    CHECK(said[1].find("flags +0xa8 00180001") != std::string::npos);
    CHECK(said[1].find("N_ScaleL_00 (seen) flags +0xa8 00180001") != std::string::npos);
    CHECK(said[1].find("IsOpenShortCut +0x2c8") != std::string::npos);
    // nothing changed: nothing said; the matrix's place moving is not a change of state
    g.PutF(g.Pane(2) + 0x4c, 33.0f);
    CHECK(p.Step(g.Read(), g.screen, std::nullopt, lines) == Verdict::unknown);
    CHECK(lines.Take().empty());
    // its flags and IsOpenShortCut's word change: one line with both
    g.Put32(g.Pane(2) + Probe::kPaneFlags, 0x00180000u);
    g.Put32(g.open_at, 0);
    CHECK(p.Step(g.Read(), g.screen, Probe::Rule{0xa8, 0x1, 0x0}, lines) == Verdict::hidden);
    said = lines.Take();
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("verdict hidden") != std::string::npos);
    CHECK(said[0].find("+0xa8 00180001->00180000") != std::string::npos);
    CHECK(said[0].find("IsOpenShortCut") != std::string::npos);
    // drawn at no size
    g.Scale(2, 0.0f, 0.0f);
    CHECK(p.Step(g.Read(), g.screen, std::nullopt, lines) == Verdict::hidden);
    said = lines.Take();
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("drawn size 0.000 x 0.000") != std::string::npos);
    // another screen: searched again (not found here)
    CHECK(p.Step(g.Read(), g.screen + 8, std::nullopt, lines) == Verdict::unknown);
    said = lines.Take();
    REQUIRE(said.size() == 1);
    CHECK(said[0].find("not found") != std::string::npos);
    // the lines stop at kMost
    Probe::Lines many;
    for (int i = 0; i < 100; i++) many.Say("x");
    CHECK(many.Take().size() == static_cast<std::size_t>(Probe::Lines::kMost));
    many.Say("y");
    CHECK(many.Take().empty());
}

TEST_CASE("p1 d-pad probe: at the HUD site, from the run's first split frame on (whole picture after it too), every 6th") {
    Guest g;
    std::vector<std::string> said;
    const auto say = [&said](const std::string& l) { said.push_back(l); };
    Probe::Board board;
    Probe::CanvasProbe off(false, std::nullopt);
    for (int i = 0; i < 12; i++) off.OnCanvas(g.screen, true, g.Read(), say, board, 1000);
    CHECK(said.empty());
    CHECK(board.Get(1000) == Verdict::unknown);
    Probe::CanvasProbe p(true, std::nullopt);
    for (int i = 0; i < 12; i++) p.OnCanvas(g.screen, false, g.Read(), say, board, 1000);   // (never split yet: nothing)
    CHECK(said.empty());
    p.OnCanvas(g.screen, true, g.Read(), say, board, 1000);   // (split: a step)
    REQUIRE(said.size() == 2);
    CHECK(said[0].find("[split]") != std::string::npos);
    CHECK(board.Get(1000) == Verdict::unknown);
    g.Scale(2, 0.0f, 0.0f);
    for (int i = 0; i < 5; i++) p.OnCanvas(g.screen, true, g.Read(), say, board, 1100);   // (not its turn)
    CHECK(said.size() == 2);
    CHECK(board.Get(1100) == Verdict::unknown);
    p.OnCanvas(g.screen, true, g.Read(), say, board, 1200);   // (the 6th: drawn at no size)
    REQUIRE(said.size() == 3);
    CHECK(board.Get(1200) == Verdict::hidden);
    // the split ends (player 2 left): still read, the line says so
    g.Scale(2, 1.0f, 1.0f);
    for (int i = 0; i < 6; i++) p.OnCanvas(g.screen, false, g.Read(), say, board, 1300);
    REQUIRE(said.size() == 4);
    CHECK(said[3].find("[whole picture]") != std::string::npos);
    CHECK(said[3].find("drawn size 1.000 x 1.000") != std::string::npos);
    CHECK(board.Get(1300) == Verdict::unknown);
    // the rule (a round's finding) gives "shown" for the whole picture's row
    Probe::CanvasProbe r(true, Probe::Rule{0xa8, 0x1, 0x0});
    r.OnCanvas(g.screen, true, g.Read(), say, board, 1400);
    CHECK(board.Get(1400) == Verdict::shown);
}

TEST_CASE("p1 d-pad probe: its verdict goes stale for the draw thread") {
    Probe::Board b;
    CHECK(b.Get(1000) == Verdict::unknown);
    b.Set(Verdict::hidden, 1000);
    CHECK(b.Get(2000) == Verdict::hidden);
    CHECK(b.Get(2001) == Verdict::unknown);
    b.Set(Verdict::shown, 3000);
    CHECK(b.Get(3000) == Verdict::shown);
}

// ---- Where ---------------------------------------------------------------------------------------------------------
TEST_CASE("p1 d-pad row: his HUD box is the box his PlayerStatus_00 is drawn in (half size, full size, away)") {
    const Box p1{0, 0, 960, 1080};
    const Box b = CoopLocalP1Dpad::HudBoxOf(p1, 1920, 1080, StatusFit::old);
    CHECK(b == CoopLocalHud::HudBox(p1, 1920, 1080));
    CHECK(b.w == doctest::Approx(960));
    CHECK(b.h == doctest::Approx(540));
    // rc2-auto-7 full: the whole picture's scale at his half's top left (hearts where the whole picture has them)
    const Box f = CoopLocalP1Dpad::HudBoxOf(p1, 1920, 1080, StatusFit::full);
    CHECK(f == Box{0, 0, 1920, 1080});
    // 4K full screen: the same shape
    CHECK(CoopLocalP1Dpad::HudBoxOf(Box{0, 0, 1920, 2160}, 3840, 2160, StatusFit::full) == Box{0, 0, 3840, 2160});
    // stacked: the full box is no wider than his view: the old box (as auto-7's FullBox)
    const Box top{0, 0, 1920, 540};
    CHECK(CoopLocalP1Dpad::HudBoxOf(top, 1920, 1080, StatusFit::full) == CoopLocalHud::HudBox(top, 1920, 1080));
    CHECK(CoopLocalP1Dpad::HudBoxOf(p1, 1920, 1080, StatusFit::away) == Box{});
    CHECK(CoopLocalP1Dpad::HudBoxOf(Box{}, 1920, 1080, StatusFit::old) == Box{});
    CHECK(CoopLocalP1Dpad::HudBoxOf(Box{}, 1920, 1080, StatusFit::full) == Box{});
}

TEST_CASE("p1 d-pad row: auto-7's fit board (never set or stale: the old box)") {
    CoopLocalP1Dpad::StatusFitBoard b;
    CHECK(b.Get(1000) == StatusFit::old);
    b.Set(StatusFit::full, 1000);
    CHECK(b.Get(1200) == StatusFit::full);
    CHECK(b.Get(1201) == StatusFit::old);
    b.Set(StatusFit::away, 2000);
    CHECK(b.Get(2000) == StatusFit::away);
    // (nothing in this tree sets the real one: the old box, as RC2's HUD site)
    CHECK(CoopLocalP1Dpad::TheStatusFit().Get() == StatusFit::old);
    const Box p1{0, 0, 960, 1080};
    CHECK(CoopLocalP1Dpad::HudBoxOf(p1, 1920, 1080) == CoopLocalP1Dpad::HudBoxOf(p1, 1920, 1080, StatusFit::old));
}

TEST_CASE("p1 d-pad row: both halves alike, side by side, half size (his under his hearts as hers under hers)") {
    const float W = 1920, H = 1080;
    const Box p1{0, 0, 960, 1080}, p2{960, 0, 960, 1080};
    const auto mine = CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, -1, std::nullopt);
    CoopLocalDpadRow::State hers = mine;
    const auto a = CoopLocalP1Dpad::PlaceOn(CoopLocalP1Dpad::HudBoxOf(p1, W, H, StatusFit::old), mine);
    const auto b = CoopLocalDpadRow::Place(CoopLocalHud::HudBox(p2, W, H), hers, 0xFFFFFFFFu);
    REQUIRE(a.pics.size() == 3);   // the Ocarina, Navi's rim and Navi
    REQUIRE(b.pics.size() == 3);   // the Ocarina, her fairy's flare and body
    REQUIRE(a.dots.size() == b.dots.size());
    CHECK(a.y == doctest::Approx(b.y));
    CHECK(a.pics[0].file == b.pics[0].file);
    CHECK(a.pics[0].at.x + 960.0f == doctest::Approx(b.pics[0].at.x));
    CHECK(a.pics[0].at.y == doctest::Approx(b.pics[0].at.y));
    CHECK(a.pics[2].at.x + 960.0f == doctest::Approx(b.pics[2].at.x));   // (Navi's body where her fairy's body is)
    CHECK(a.pics[2].at.w == doctest::Approx(b.pics[2].at.w));
    for (std::size_t i = 0; i < a.dots.size(); ++i) {
        CHECK(a.dots[i].x + 960.0f == doctest::Approx(b.dots[i].x));
        CHECK(a.dots[i].y == doctest::Approx(b.dots[i].y));
    }
}

TEST_CASE("p1 d-pad row: both halves alike at full size, and clear of his full-size hearts and magic bar (B2)") {
    const float W = 1920, H = 1080;
    const Box p1{0, 0, 960, 1080}, p2{960, 0, 960, 1080};
    const auto s = CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, 48, std::nullopt);
    const Box his = CoopLocalP1Dpad::HudBoxOf(p1, W, H, StatusFit::full);
    const auto a = CoopLocalP1Dpad::PlaceOn(his, s);
    const auto b = CoopLocalDpadRow::Place(CoopLocalP1Dpad::FullLeftBox(p2, W, H), s, 0xFFFFFFFFu);
    CHECK(a.y == doctest::Approx(b.y));
    CHECK(a.pics[0].at.x + 960.0f == doctest::Approx(b.pics[0].at.x));
    CHECK(a.pics[0].at.w == doctest::Approx(b.pics[0].at.w));
    const float u = his.h / CoopLocalHud::kGridH;   // 1.5 px a grid unit
    CHECK(u == doctest::Approx(1.5f));
    CHECK(a.y == doctest::Approx((CoopLocalDpadRow::kRowY + CoopLocalHud::kMpGap + CoopLocalHud::kMpH) * u));
    // his full-size hearts (one row) end at (kHeartY + kHeartPx / 2) * u, the magic bar kMpGap + kMpH under them
    const float bar_bottom = (CoopLocalHud::kHeartY + CoopLocalHud::kHeartPx * 0.5f + CoopLocalHud::kMpGap + CoopLocalHud::kMpH) * u;
    for (const auto& p : a.pics) CHECK(p.at.y > bar_bottom);
    for (const auto& d : a.dots) CHECK(d.y - d.r > bar_bottom);
    // (the review's case: the half-size box would put the row's middle onto his full-size hearts)
    const auto old = CoopLocalP1Dpad::PlaceOn(CoopLocalP1Dpad::HudBoxOf(p1, W, H, StatusFit::old), s);
    CHECK(old.y < bar_bottom);
}

// ---- What ----------------------------------------------------------------------------------------------------------
TEST_CASE("p1 d-pad row: his own hearts set its height (his max life, hers only until his is read)") {
    CHECK(CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, 48, 80).max_life == 80);
    CHECK(CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, 48, std::nullopt).max_life == 12);
    const auto s = CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, 48, 12);
    CHECK(s.ocarina == "Item_Ocarina_Time");
    CHECK(s.fairy);
    CHECK(s.b == CoopLocalHud::BLook::shown);
    CHECK(s.mp_max == 48);
    // 11 hearts (44 quarters) push his row a heart row lower than 10 do
    const Box hud{0, 0, 960, 540};
    const float u = 540.0f / CoopLocalHud::kGridH;
    const auto ten = CoopLocalP1Dpad::PlaceOn(hud, CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, -1, 40));
    const auto eleven = CoopLocalP1Dpad::PlaceOn(hud, CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, -1, 44));
    // (RC2.1 join with rc2hud-0: the shared row builder now steps a heart row by the game's row step, RowStep())
    CHECK(eleven.y - ten.y == doctest::Approx(CoopLocalHeartsFx::RowStep() * u));
    CoopLocalP1Dpad::Life life;
    CHECK_FALSE(life.Get(1000).has_value());
    life.Set(44, 1000);
    CHECK(life.Get(2000) == std::optional<int>(44));
    CHECK_FALSE(life.Get(2001).has_value());
    life.Set(0, 3000);
    CHECK_FALSE(life.Get(3000).has_value());
}

TEST_CASE("p1 d-pad row: Navi in the game's rest look (flat pale lavender, no glow), never the hint look (B4)") {
    const Box hud{0, 0, 960, 540};
    const auto r = CoopLocalP1Dpad::PlaceOn(hud, CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, -1, std::nullopt));
    const auto hers = CoopLocalDpadRow::Place(hud, CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, -1, std::nullopt), 0xFFFFFFFFu);
    REQUIRE(r.pics.size() == 3);
    for (const auto& p : r.pics) {
        CHECK(p.file != "fairy-flare.png");
        CHECK(p.file != "fairy-body.png");
    }
    CHECK(r.pics[0].file == "icons/Item_Ocarina_Time.png");
    CHECK(r.pics[0].tint == 0xFFFFFFFFu);
    CHECK(r.pics[1].file == "fairy-shadow.png");
    CHECK(r.pics[1].tint == 0x80000000u);   // black, alpha 0.5
    CHECK(r.pics[2].file == "fairy-rest.png");
    CHECK(r.pics[2].tint == 0xB3EEC8BEu);   // RGB 190, 200, 238 at alpha 0.7
    const Box body = hers.pics[2].at;       // (her row's fairy body: the same place)
    CHECK(r.pics[2].at == body);
    const float rim = body.w * 180.0f / 140.0f;
    CHECK(r.pics[1].at.w == doctest::Approx(rim));
    CHECK(r.pics[1].at.x + rim * 0.5f == doctest::Approx(body.x + body.w * 0.5f));
    CHECK(r.pics[1].at.y + rim * 0.5f == doctest::Approx(body.y + body.h * 0.5f));
}

TEST_CASE("p1 d-pad row: no Ocarina with the test switch, the d-pad mark and Navi alone, empty box nothing") {
    const auto r = CoopLocalP1Dpad::PlaceOn(Box{0, 0, 960, 540}, CoopLocalP1Dpad::StateOf("", 12, -1, std::nullopt));
    CHECK(r.pics.size() == 2);
    CHECK(r.dots.size() == 8);
    const auto none = CoopLocalP1Dpad::PlaceOn(Box{}, CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, -1, std::nullopt));
    CHECK(none.pics.empty());
    CHECK(none.dots.empty());
}

// (rc2hud-1 glue after rc2-auto-7, review round 1 B2) His full-size box is auto-7's: its hearts' place in his half.
TEST_CASE("p1 d-pad row: full size, his box is rc2-auto-7's full box and his row is hers moved a half across") {
    const float W = 1920, H = 1080;
    const Box p1{0, 0, 960, 1080}, p2{960, 0, 960, 1080};
    for (const Box& v : {p1, p2, Box{0, 0, 1920, 2160}, Box{0, 0, 1920, 540}, Box{0, 0, 960, 540}}) {
        const float w = v.w > 960 ? 3840.0f : W, h = v.h > 1080 ? 2160.0f : H;
        CHECK(CoopLocalP1Dpad::FullLeftBox(v, w, h) == CoopLocalHudAnchor::P2Hud(v, w, h, true));
    }
    // auto-7's plan: PlayerStatus_00 full at the half's right edge, its left group moved right by `shift` layout units
    const auto plan = CoopLocalHudFull::StatusPlan(CoopLocalLayout::Rect{0, 0, 960, 1080}, 1920, 1080);
    REQUIRE(plan.has_value());
    const Box his = CoopLocalP1Dpad::HudBoxOf(p1, W, H, StatusFit::full);
    const float canvas_x = 960.0f - his.w;                                   // (its canvas, right edge at x 960)
    CHECK(canvas_x + plan->shift / CoopLocalHudFull::kLayoutW * his.w == doctest::Approx(his.x));   // (the left group's 0)
    const auto s = CoopLocalP1Dpad::StateOf("Item_Ocarina_Time", 12, 48, std::nullopt);
    const auto a = CoopLocalP1Dpad::PlaceOn(his, s);
    const auto b = CoopLocalDpadRow::Place(CoopLocalHudAnchor::P2Hud(p2, W, H, true), s, 0xFFFFFFFFu);
    CHECK(a.y == doctest::Approx(b.y));
    CHECK(a.pics[0].at.x + 960.0f == doctest::Approx(b.pics[0].at.x));
    CHECK(a.pics[0].at.w == doctest::Approx(b.pics[0].at.w));
    for (std::size_t i = 0; i < a.dots.size(); ++i) CHECK(a.dots[i].x + 960.0f == doctest::Approx(b.dots[i].x));
}

}  // namespace
