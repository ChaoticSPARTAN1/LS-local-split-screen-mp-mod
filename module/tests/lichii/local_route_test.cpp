// Tests for the routing of the game's prompt and message screens in split screen (lichii/hook/coop_local_route.h).
// Stream rc2hud-10, credit ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <cstdlib>

#include <doctest/doctest.h>

#include "coop_local_docommand.h"
#include "coop_local_quickswap.h"
#include "coop_local_route.h"

namespace {

using namespace CoopLocalRoute;
using CoopLocalLayout::Rect;

// Side by side on 1920 x 1080: player 1 left, player 2 right.
const std::array<Rect, 2> kSide{{{0, 0, 960, 1080}, {960, 0, 960, 1080}}};
// Stacked: player 1 on top.
const std::array<Rect, 2> kStack{{{0, 0, 1920, 540}, {0, 540, 1920, 540}}};
constexpr int kW = 1920, kH = 1080;

Config ConfigOf(const std::map<std::string, std::string>& env) {
    return Config::From([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
std::uint64_t Vt(const char* key) {
    for (const Element& e : kElements)
        if (std::strcmp(e.key, key) == 0) return e.vtable;
    return 0;
}
bool Same(const Fit& a, const Fit& b) {
    return std::fabs(a.sx - b.sx) < 1e-9 && std::fabs(a.sy - b.sy) < 1e-9 && std::fabs(a.tx - b.tx) < 1e-9 &&
           std::fabs(a.ty - b.ty) < 1e-9;
}
// The picture box a fit draws the whole 16:9 layout into (pixels, y down).
struct Px {
    double x, y, w, h;
};
Px BoxOfFit(const Fit& f) {
    const double w = f.sx * kW, h = f.sy * kH;
    return {(f.tx + 1.0) * 0.5 * kW - w * 0.5, (1.0 - f.ty) * 0.5 * kH - h * 0.5, w, h};
}
In Play2(int item_user = 0, bool event = false, int talker = 0) {
    In in;
    in.item_user = item_user, in.event = event, in.talker = talker;
    in.in_play = {true, true, false, false};
    return in;
}

}  // namespace

TEST_CASE("route: the table names each screen once, with a key, a layout and a vtable of the UI's range") {
    std::set<std::uint64_t> vts;
    std::set<std::string> keys, layouts;
    for (const Element& e : kElements) {
        CHECK(e.vtable >= 0x84b80000ull);
        CHECK(e.vtable < 0x84d00000ull);
        CHECK(vts.insert(e.vtable).second);
        CHECK(keys.insert(e.key).second);
        CHECK(layouts.insert(e.layout).second);
        CHECK(std::strlen(e.what) > 0);
        CHECK(IndexOf(e.vtable) >= 0);
        CHECK(ElementOf(e.vtable) == &e);
    }
    CHECK(kCount == 12);
    CHECK(IndexOf(0x84c0b710) == -1);   // (PlayerStatus_00 is not routed)
    CHECK(ElementOf(0) == nullptr);
    // the screens of the ledger rows
    CHECK(Vt("NOTICE") == 0x84c0d7c8);
    CHECK(Vt("DOCMD") == CoopLocalDoCommand::kDoCommand);
    CHECK(Vt("TUTORIAL") == 0x84c03478);
    CHECK(Vt("CHALLENGE") == 0x84bba110);
    CHECK(Vt("DIVE") == 0x84c0afe0);
    CHECK(Vt("AUTOSAVE") == 0x84c0c5d0);
}

TEST_CASE("route: a screen hudfit already places keeps hudfit's side, and the item help screens stay the quick swap's") {
    for (const Element& e : kElements)
        if (const CoopLocalHudAnchor::Screen* s = CoopLocalHudAnchor::ScreenOf(e.vtable)) CHECK(s->at == e.at);
    CHECK(IndexOf(CoopLocalQuickSwap::kActionGuide) == -1);
    CHECK(IndexOf(CoopLocalQuickSwap::kActionGuideTips) == -1);
    CHECK(IndexOf(CoopLocalGuides::kCtrlGuide) == -1);   // (rc2ui-hud's own rule hides it)
    CHECK(IndexOf(CoopLocalQuickSwap::kOverlayScreen) == -1);
    CHECK(IndexOf(CoopLocalQuickSwap::kBackdropScreen) == -1);
    for (const Element& e : kElements) CHECK_FALSE(CoopLocalSplit::KeepsWhole(e.vtable));
}

TEST_CASE("route: a switch value is where and shape, and anything else is the default") {
    CHECK(Parse(nullptr, Where::owner) == Setting{Where::owner, Shape::box});
    CHECK(Parse("", Where::p1) == Setting{Where::p1, Shape::box});
    CHECK(Parse("0", Where::owner) == Setting{Where::off, Shape::box});
    CHECK(Parse("off", Where::owner) == Setting{Where::off, Shape::box});
    CHECK(Parse("p1", Where::owner) == Setting{Where::p1, Shape::box});
    CHECK(Parse("p2", Where::owner) == Setting{Where::p2, Shape::box});
    CHECK(Parse("owner", Where::p1) == Setting{Where::owner, Shape::box});
    CHECK(Parse("whole", Where::p1) == Setting{Where::whole, Shape::box});
    CHECK(Parse("p1,stretch", Where::owner) == Setting{Where::p1, Shape::stretch});
    CHECK(Parse(",stretch", Where::p1) == Setting{Where::p1, Shape::stretch});
    CHECK(Parse("p2,box", Where::p1) == Setting{Where::p2, Shape::box});
    CHECK(Parse("1", Where::owner) == Setting{Where::owner, Shape::box});
    CHECK(Parse("nonsense", Where::p1) == Setting{Where::p1, Shape::box});
}

TEST_CASE("route: the master switch turns every screen off, one screen's switch only that screen") {
    const Config all = ConfigOf({});
    CHECK(all.on);
    for (std::size_t i = 0; i < kElements.size(); i++) CHECK(all.of[i].where == kElements[i].def);
    const Config none = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE", "0"}});
    CHECK_FALSE(none.on);
    Owners owners;
    owners.Step(Play2(1, true, 1));
    for (const Element& e : kElements) {
        CHECK(Decide(none, owners, e.vtable, true).kind == Decision::Kind::none);
        CHECK_FALSE(FitFor(Decide(none, owners, e.vtable, true), e.vtable, kSide.data(), 2, kW, kH).has_value());
    }
    const Config one = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_NOTICE", "0"}});
    CHECK(Decide(one, owners, Vt("NOTICE")).kind == Decision::Kind::none);
    CHECK(Decide(one, owners, Vt("TUTORIAL")).kind == Decision::Kind::seat);
    CHECK(On(nullptr));
    CHECK(On("1"));
    CHECK_FALSE(On("0"));
}

TEST_CASE("route: the item user is the quick swap's prompt owner, and a player who left gives it back to player 1") {
    Owners o;
    CHECK(o.Of(Rule::item_user) == 0);
    o.Step(Play2(1));
    CHECK(o.Of(Rule::item_user) == 1);
    CHECK(o.Of(Rule::event_starter) == 0);
    CHECK(o.Of(Rule::p1) == 0);
    o.Step(Play2(0));
    CHECK(o.Of(Rule::item_user) == 0);
    In gone = Play2(1);
    gone.in_play[1] = false;
    o.Step(gone);
    CHECK(o.Of(Rule::item_user) == 0);
    o.Step(Play2(7));   // (not a seat)
    CHECK(o.Of(Rule::item_user) == 0);
    // with the real owner rule: player 2's item press, then player 1's
    CoopLocalQuickSwap::PromptOwner prompt;
    const std::array<bool, CoopLocalQuickSwap::kSeats> seats{true, true, false, false};
    o.Step(Play2(prompt.Step({false, true, false, false}, seats)));
    CHECK(o.Of(Rule::item_user) == 1);
    o.Step(Play2(prompt.Step({false, false, false, false}, seats)));
    CHECK(o.Of(Rule::item_user) == 1);   // (kept after the button is let go)
    o.Step(Play2(prompt.Step({true, false, false, false}, seats)));
    CHECK(o.Of(Rule::item_user) == 0);
}

TEST_CASE("route: the event starter is latched when an event begins and kept after it ends") {
    Owners o;
    o.Step(Play2(0, false, 1));   // (a press with no event: nobody's yet)
    CHECK(o.Of(Rule::event_starter) == 0);
    o.Step(Play2(0, true, 1));    // (player 2's talk begins)
    CHECK(o.Of(Rule::event_starter) == 1);
    o.Step(Play2(0, true, 0));    // (the talker window ran out while it plays: still hers)
    CHECK(o.Of(Rule::event_starter) == 1);
    o.Step(Play2(0, false, 0));   // (it ended: the tutorial or timer it opened stays hers)
    CHECK(o.Of(Rule::event_starter) == 1);
    o.Step(Play2(0, false, 0));
    CHECK(o.Of(Rule::event_starter) == 1);
    o.Step(Play2(0, true, 0));    // (player 1's talk begins)
    CHECK(o.Of(Rule::event_starter) == 0);
    o.Step(Play2(0, false, 0));
    o.Step(Play2(0, true, 1));
    CHECK(o.Of(Rule::event_starter) == 1);
    In gone = Play2(0, true, 1);
    gone.in_play[1] = false;      // (she left during it)
    o.Step(gone);
    CHECK(o.Of(Rule::event_starter) == 0);
    o.Reset();
    CHECK(o.Of(Rule::event_starter) == 0);
}

TEST_CASE("route: player 2's empty bow puts the notice at the top of her half, player 1's in his (B038)") {
    const Config c = ConfigOf({});
    Owners o;
    o.Step(Play2(1));
    const Decision hers = Decide(c, o, Vt("NOTICE"));
    CHECK(hers == Decision{Decision::Kind::seat, 1, Shape::box});
    const auto f2 = FitFor(hers, Vt("NOTICE"), kSide.data(), 2, kW, kH);
    REQUIRE(f2.has_value());
    const Px b2 = BoxOfFit(*f2);
    CHECK(b2.x == doctest::Approx(960.0));
    CHECK(b2.y == doctest::Approx(0.0));
    CHECK(b2.w == doctest::Approx(960.0));
    CHECK(b2.h == doctest::Approx(540.0));
    // the notice's own place: N_Pos_00 570 above the middle of +-1080, so 23.6 % down the box: y 127 of her half
    const double notice_y = b2.y + (1080.0 - 570.0) / 2160.0 * b2.h, notice_x = b2.x + b2.w * 0.5;
    CHECK(notice_y == doctest::Approx(127.5));
    CHECK(notice_x == doctest::Approx(1440.0));
    o.Step(Play2(0));
    const auto f1 = FitFor(Decide(c, o, Vt("NOTICE")), Vt("NOTICE"), kSide.data(), 2, kW, kH);
    REQUIRE(f1.has_value());
    const Px b1 = BoxOfFit(*f1);
    CHECK(b1.x == doctest::Approx(0.0));
    CHECK(b1.w == doctest::Approx(960.0));
    // his is exactly where the older rule had it (the top box of player 1's view)
    CHECK(Same(*f1, CoopLocalHudAnchor::P1FitFor(kSide[0], kW, kH, CoopLocalHud::FitMode::Keep, Vt("NOTICE"), true)));
}

TEST_CASE("route: each screen keeps its own side of the view, in either half and stacked") {
    const Config c = ConfigOf({});
    Owners o;
    o.Step(Play2(1, true, 1));   // (player 2 used an item and started the event)
    const auto box = [&](const char* key, const std::array<Rect, 2>& views) {
        const auto f = FitFor(Decide(c, o, Vt(key)), Vt(key), views.data(), 2, kW, kH);
        REQUIRE(f.has_value());
        return BoxOfFit(*f);
    };
    // side by side: a view is 960 x 1080, the box 960 x 540
    CHECK(box("TUTORIAL", kSide).y == doctest::Approx(0.0));      // top of her half
    CHECK(box("TUTORIAL", kSide).x == doctest::Approx(960.0));
    CHECK(box("TIMER", kSide).y == doctest::Approx(0.0));
    CHECK(box("MGCOUNT", kSide).y == doctest::Approx(0.0));
    CHECK(box("CHALLENGE", kSide).y == doctest::Approx(270.0));   // the middle box
    CHECK(box("READYGO", kSide).y == doctest::Approx(270.0));
    CHECK(box("FINISH", kSide).y == doctest::Approx(270.0));
    CHECK(box("LINES", kSide).y == doctest::Approx(540.0));       // the bottom box: the lines at the bottom of her half
    CHECK(box("LINES", kSide).x == doctest::Approx(960.0));
    // the in-play line itself (y -780 of +-1080): 86 % down the box, so y 1005 of 1080 (it was 465, mid-view, in the top box)
    CHECK(box("LINES", kSide).y + (1080.0 + 780.0) / 2160.0 * 540.0 == doctest::Approx(1005.0));
    // player 1's screens stay in his half
    CHECK(box("BALLOON", kSide).x == doctest::Approx(0.0));
    CHECK(box("BALLOON", kSide).y == doctest::Approx(270.0));
    CHECK(box("DIVE", kSide).x == doctest::Approx(0.0));
    CHECK(box("DIVE", kSide).y == doctest::Approx(270.0));
    CHECK(box("AUTOSAVE", kSide).x == doctest::Approx(0.0));
    CHECK(box("AUTOSAVE", kSide).y == doctest::Approx(540.0));
    // stacked: a view is 1920 x 540, the box 960 x 540 in its middle (hers is the lower view)
    CHECK(box("TUTORIAL", kStack).x == doctest::Approx(480.0));
    CHECK(box("TUTORIAL", kStack).y == doctest::Approx(540.0));
    CHECK(box("TUTORIAL", kStack).w == doctest::Approx(960.0));
    CHECK(box("AUTOSAVE", kStack).x == doctest::Approx(0.0));     // bottom left of his view
    CHECK(box("AUTOSAVE", kStack).y == doctest::Approx(0.0));
}

TEST_CASE("route: the centre of a view is the centre of the middle box, so a world-placed screen is exact there") {
    const Config c = ConfigOf({});
    Owners o;
    const auto f = FitFor(Decide(c, o, Vt("DIVE")), Vt("DIVE"), kSide.data(), 2, kW, kH);
    REQUIRE(f.has_value());
    const Px b = BoxOfFit(*f);
    CHECK(b.x + b.w * 0.5 == doctest::Approx(480.0));
    CHECK(b.y + b.h * 0.5 == doctest::Approx(540.0));
    // stretched: the whole view, exact everywhere
    const Config s = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_DIVE", "p1,stretch"}, {"LICHII_COOP_LOCAL_UIROUTE_BALLOON", "p2,stretch"}});
    const auto fs = FitFor(Decide(s, o, Vt("DIVE")), Vt("DIVE"), kSide.data(), 2, kW, kH);
    REQUIRE(fs.has_value());
    CHECK(Same(*fs, CoopLocalSplit::HudFit(kSide[0], kW, kH)));
    const auto fb = FitFor(Decide(s, o, Vt("BALLOON")), Vt("BALLOON"), kSide.data(), 2, kW, kH);
    REQUIRE(fb.has_value());
    CHECK(Same(*fb, CoopLocalSplit::HudFit(kSide[1], kW, kH)));
    // hudfit's own switch off: the top box of the view again, in the owner's half all the same
    const auto top = FitFor(Decide(c, o, Vt("DIVE")), Vt("DIVE"), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, false);
    REQUIRE(top.has_value());
    CHECK(BoxOfFit(*top).y == doctest::Approx(0.0));
    CHECK(Same(*top, CoopLocalHudAnchor::P1FitFor(kSide[0], kW, kH, CoopLocalHud::FitMode::Keep, Vt("DIVE"), false)));
    // the old stretch HUD fit stretches every routed screen too
    const auto old = FitFor(Decide(c, o, Vt("DIVE")), Vt("DIVE"), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Stretch);
    REQUIRE(old.has_value());
    CHECK(Same(*old, CoopLocalSplit::HudFit(kSide[0], kW, kH)));
}

TEST_CASE("route: p2 forces a screen into her half, whole gives the game's own matrices") {
    Owners o;
    const Config c = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_AUTOSAVE", "p2"}, {"LICHII_COOP_LOCAL_UIROUTE_TIMER", "whole"},
                               {"LICHII_COOP_LOCAL_UIROUTE_NOTICE", "p1"}});
    const auto save = FitFor(Decide(c, o, Vt("AUTOSAVE")), Vt("AUTOSAVE"), kSide.data(), 2, kW, kH);
    REQUIRE(save.has_value());
    CHECK(BoxOfFit(*save).x == doctest::Approx(960.0));
    CHECK(BoxOfFit(*save).y == doctest::Approx(540.0));
    const auto timer = FitFor(Decide(c, o, Vt("TIMER")), Vt("TIMER"), kSide.data(), 2, kW, kH);
    REQUIRE(timer.has_value());
    CHECK(Same(*timer, Fit{}));
    // the whole picture's fit leaves the stored matrices as the game made them
    CoopLocalSplit::CanvasMtx m{};
    for (std::size_t i = 0; i < m.size(); i++) m[i] = static_cast<float>(i) * 0.25f + 1.0f;
    CHECK(CoopLocalSplit::SameBits(CoopLocalSplit::FitStored(m, *timer, 1), m));
    o.Step(Play2(1));
    CHECK(Decide(c, o, Vt("NOTICE")) == Decision{Decision::Kind::seat, 0, Shape::box});   // (p1: never moved)
}

TEST_CASE("route: a seat without a view falls back to player 1's, and no views means no say") {
    const Config c = ConfigOf({});
    Owners o;
    In three = Play2(2);
    three.in_play[2] = true;
    o.Step(three);
    const Decision d = Decide(c, o, Vt("NOTICE"));
    CHECK(d.seat == 2);
    const auto f = FitFor(d, Vt("NOTICE"), kSide.data(), 2, kW, kH);   // (only two views placed)
    REQUIRE(f.has_value());
    CHECK(BoxOfFit(*f).x == doctest::Approx(0.0));
    CHECK_FALSE(FitFor(d, Vt("NOTICE"), nullptr, 0, kW, kH).has_value());
    CHECK_FALSE(FitFor(d, Vt("NOTICE"), kSide.data(), 2, 0, 0).has_value());
    const std::array<Rect, 2> empty{};
    CHECK_FALSE(FitFor(d, Vt("NOTICE"), empty.data(), 2, kW, kH).has_value());
    CHECK_FALSE(FitFor(d, 0x84c0b710, kSide.data(), 2, kW, kH).has_value());   // (not a routed screen)
}

TEST_CASE("route: the action prompt is hidden only while its own board says the module draws it") {
    const Config c = ConfigOf({});
    Owners o;
    CHECK(Decide(c, o, Vt("DOCMD"), false).kind == Decision::Kind::none);
    const Decision d = Decide(c, o, Vt("DOCMD"), true);
    CHECK(d.kind == Decision::Kind::hidden);
    const auto f = FitFor(d, Vt("DOCMD"), kSide.data(), 2, kW, kH);
    REQUIRE(f.has_value());
    CHECK(Same(*f, CoopLocalGuides::kHidden));
    // hidden is never a zero scale, and it is off the picture
    CHECK(f->sx == 1.0);
    CHECK(f->tx >= 3.0);
    // a `hidden` word for a screen that is not a drawn one changes nothing
    CHECK(Decide(c, o, Vt("NOTICE"), true).kind == Decision::Kind::seat);
    // its switch in the table, and the master switch, turn the module's prompt off too
    const Config off = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_DOCMD", "0"}});
    CHECK(Decide(off, o, Vt("DOCMD"), true).kind == Decision::Kind::none);
    CHECK(CoopLocalDoCommand::On(nullptr, nullptr, nullptr));
    CHECK_FALSE(CoopLocalDoCommand::On("0", nullptr, nullptr));
    CHECK_FALSE(CoopLocalDoCommand::On(nullptr, "0", nullptr));
    CHECK_FALSE(CoopLocalDoCommand::On(nullptr, nullptr, "0"));
    CHECK(CoopLocalDoCommand::On("1", "1", "owner"));
}

TEST_CASE("route: the live object follows the owners frame by frame and says each change once") {
    Live live(ConfigOf({}));
    const auto fit = [&](const char* key, bool hidden = false) {
        return live.FitFor(Vt(key), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, hidden);
    };
    live.Step(Play2(0));
    REQUIRE(fit("NOTICE").has_value());
    CHECK(BoxOfFit(*fit("NOTICE")).x == doctest::Approx(0.0));
    std::vector<std::string> lines = live.Lines();
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "route: the game's SimpleInfo_00 (short notice) in player 1's half, top middle (the player who used an "
                      "item last); switch LICHII_COOP_LOCAL_UIROUTE_NOTICE");
    CHECK(live.Lines().empty());
    live.ItemUser(1);            // (the frame site's call, from the quick swap's step)
    live.Step(Play2(0));
    CHECK(BoxOfFit(*fit("NOTICE")).x == doctest::Approx(960.0));
    CHECK(BoxOfFit(*fit("NOTICE")).x == doctest::Approx(960.0));
    lines = live.Lines();
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("in player 2's half, top middle") != std::string::npos);
    live.ItemUser(0);
    live.Step(Play2(0));
    CHECK(BoxOfFit(*fit("NOTICE")).x == doctest::Approx(0.0));
    CHECK(live.Lines().size() == 1);
    // the action prompt: hidden, then not
    CHECK(Same(*fit("DOCMD", true), CoopLocalGuides::kHidden));
    CHECK_FALSE(fit("DOCMD", false).has_value());
    lines = live.Lines();
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].find("DoCommand_00 (action button prompt) HIDDEN") != std::string::npos);
    CHECK(lines[1].find("left to the older rules") != std::string::npos);
    // a screen that is not routed: no say, no line
    CHECK_FALSE(live.FitFor(0x84c0b710, kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep).has_value());
    CHECK(live.Lines().empty());
}

TEST_CASE("route: a screen that keeps changing halves stops talking after its share of lines") {
    Live live(ConfigOf({}));
    for (int i = 0; i < 100; i++) {
        live.ItemUser(i % 2);
        live.Step(Play2(0));
        CHECK(live.FitFor(Vt("NOTICE"), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep).has_value());
    }
    CHECK(live.Lines().size() == static_cast<std::size_t>(Live::kLinesPerScreen));
}

TEST_CASE("route: the log names a routed screen's canvas the first time the HUD site sets it up") {
    Live live(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_BALLOON", "0"}}));
    CHECK(live.Lines().empty());
    live.NoteCanvas(Vt("TUTORIAL"));
    live.NoteCanvas(Vt("TUTORIAL"));
    live.NoteCanvas(0x84c0b710);   // (not routed)
    live.NoteCanvas(Vt("BALLOON"));
    live.NoteCanvas(Vt("DOCMD"));
    const std::vector<std::string> lines = live.Lines();
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "route: the game's DoCommand_00 (action button prompt, screen vtable 0x84c05a50) has a HUD canvas: it can "
                      "be placed (hidden while the module draws each player's own)");
    CHECK(lines[1] == "route: the game's ActionGuideTutorial_00 (tutorial prompt, screen vtable 0x84c03478) has a HUD canvas: it "
                      "can be placed (the view of the player who started the last event, top middle)");
    CHECK(lines[2] == "route: the game's BalloonMessage_00 (speech balloons, screen vtable 0x84c042e8) has a HUD canvas: it can "
                      "be placed (switch 0: as before)");
    live.NoteCanvas(Vt("TUTORIAL"));
    CHECK(live.Lines().empty());
}

TEST_CASE("route: an event player 2 starts carries the tutorial, the timer and the banner into her half (B052, B041, B051)") {
    Live live(ConfigOf({}));
    const auto x_of = [&](const char* key) {
        const auto f = live.FitFor(Vt(key), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep);
        REQUIRE(f.has_value());
        return BoxOfFit(*f).x;
    };
    live.Step(Play2(0));
    for (const char* key : {"TUTORIAL", "TIMER", "MGCOUNT", "READYGO", "FINISH", "CHALLENGE", "LINES"}) CHECK(x_of(key) == doctest::Approx(0.0));
    live.Step(Play2(0, true, 1));    // (she talks to the minigame's keeper)
    live.Step(Play2(0, false, 0));   // (the talk ended, the game began)
    for (const char* key : {"TUTORIAL", "TIMER", "MGCOUNT", "READYGO", "FINISH", "CHALLENGE", "LINES"}) CHECK(x_of(key) == doctest::Approx(960.0));
    // player 1's own screens and the item notice are not hers for that
    for (const char* key : {"BALLOON", "DIVE", "AUTOSAVE", "NOTICE"}) CHECK(x_of(key) == doctest::Approx(0.0));
    live.Step(Play2(0, true, 0));    // (his talk)
    for (const char* key : {"TUTORIAL", "TIMER", "CHALLENGE"}) CHECK(x_of(key) == doctest::Approx(0.0));
}

// ---- Review 1, B1: the switches' names -------------------------------------------------------------------------------
TEST_CASE("route: the master switch has its own name, never the view manager's route word") {
    // LICHII_COOP_LOCAL_ROUTE=auto|native|alt|poc is the split view manager's route (coop_local_view_exports.cpp,
    // coop_local_screen_options.h); the launchers export it as "alt".
    CHECK(std::string(kMaster) == "LICHII_COOP_LOCAL_UIROUTE");
    CHECK(std::string(kMaster) != "LICHII_COOP_LOCAL_ROUTE");
    CHECK(SwitchOf("NOTICE") == "LICHII_COOP_LOCAL_UIROUTE_NOTICE");
    for (const Element& e : kElements) {
        CHECK(SwitchOf(e.key).rfind("LICHII_COOP_LOCAL_UIROUTE_", 0) == 0);
        CHECK(SwitchOf(e.key).rfind("LICHII_COOP_LOCAL_ROUTE", 0) != 0);   // (not even as a prefix of the manager's name)
    }
    // the action prompt reads the same two names
    CHECK(std::string(CoopLocalDoCommand::kRouteMaster) == kMaster);
    CHECK(std::string(CoopLocalDoCommand::kRouteSwitch) == SwitchOf("DOCMD"));
    CHECK(std::string(CoopLocalDoCommand::kSwitch) == "LICHII_COOP_LOCAL_DOCMD");
    // which names the config asks the environment for: its own only
    std::set<std::string> asked;
    Config::From([&asked](const char* n) -> const char* {
        asked.insert(n);
        return nullptr;
    });
    // (rc2hud-10-d: + the latch's LATCH, _UP, _SETTLE_MS, _GAP_MS and per screen LATCH_<KEY>, LATCH_MOST_<KEY>)
    CHECK(asked.size() == kElements.size() + 1 + 4 + 2 * kElements.size());
    CHECK(asked.count("LICHII_COOP_LOCAL_UIROUTE") == 1);
    CHECK(asked.count("LICHII_COOP_LOCAL_ROUTE") == 0);
    for (const std::string& n : asked) CHECK(n.rfind("LICHII_COOP_LOCAL_UIROUTE", 0) == 0);
}

TEST_CASE("route: the view manager's route word, whatever it holds, changes nothing here") {
    const Config def = ConfigOf({});
    for (const char* word : {"0", "alt", "native", "auto", "poc", "", "off"}) {
        const Config c = ConfigOf({{"LICHII_COOP_LOCAL_ROUTE", word}, {"LICHII_COOP_LOCAL_ROUTE_NOTICE", "0"},
                                   {"LICHII_COOP_LOCAL_ROUTE_DOCMD", "0"}});
        CHECK(c.on);
        for (std::size_t i = 0; i < kElements.size(); i++) CHECK(c.of[i] == def.of[i]);
    }
    // and the other way round: this file's master off leaves a route word for the manager untouched (it is not ours
    // to read or write: nothing here sets the environment)
    const Config off = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE", "0"}, {"LICHII_COOP_LOCAL_ROUTE", "alt"}});
    CHECK_FALSE(off.on);
    for (std::size_t i = 0; i < kElements.size(); i++) CHECK(off.of[i].where == Where::off);
}

#if !defined(_WIN32)
TEST_CASE("route: with the real environment, LICHII_COOP_LOCAL_ROUTE=0 leaves it all on and LICHII_COOP_LOCAL_UIROUTE=0 turns it off") {
    // (the launchers' own export, then the off-switch test's old and new forms; the environment is put back after)
    const auto keep = [](const char* n) -> std::optional<std::string> {
        const char* v = std::getenv(n);
        return v != nullptr ? std::optional<std::string>(v) : std::nullopt;
    };
    const auto put = [](const char* n, const std::optional<std::string>& v) {
        if (v) setenv(n, v->c_str(), 1);
        else unsetenv(n);
    };
    const char* const names[] = {"LICHII_COOP_LOCAL_ROUTE", "LICHII_COOP_LOCAL_UIROUTE", "LICHII_COOP_LOCAL_UIROUTE_DOCMD",
                                 "LICHII_COOP_LOCAL_DOCMD"};
    std::array<std::optional<std::string>, 4> was;
    for (std::size_t i = 0; i < 4; i++) was[i] = keep(names[i]), unsetenv(names[i]);
    for (const char* word : {"alt", "0"}) {
        setenv("LICHII_COOP_LOCAL_ROUTE", word, 1);
        CHECK(On());
        CHECK(Config::From().on);
        CHECK(CoopLocalDoCommand::On());
    }
    setenv("LICHII_COOP_LOCAL_ROUTE", "alt", 1);
    setenv("LICHII_COOP_LOCAL_UIROUTE", "0", 1);
    CHECK_FALSE(On());
    CHECK_FALSE(Config::From().on);
    CHECK_FALSE(CoopLocalDoCommand::On());
    CHECK(std::string(std::getenv("LICHII_COOP_LOCAL_ROUTE")) == "alt");   // (the manager's word is as the launcher set it)
    unsetenv("LICHII_COOP_LOCAL_UIROUTE");
    setenv("LICHII_COOP_LOCAL_UIROUTE_DOCMD", "0", 1);
    CHECK(On());
    CHECK_FALSE(CoopLocalDoCommand::On());
    for (std::size_t i = 0; i < 4; i++) put(names[i], was[i]);
}
#endif
