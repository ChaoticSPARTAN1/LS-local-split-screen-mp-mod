// Tests for the latch of the routed prompt and message screens in split screen (lichii/hook/coop_local_route_latch.h,
// coop_local_route.h). Stream rc2hud-10-d, credit ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_route.h"
#include "coop_local_route_game.h"

namespace {

using namespace CoopLocalRoute;
namespace L = CoopLocalRouteLatch;
using CoopLocalLayout::Rect;

const std::array<Rect, 2> kSide{{{0, 0, 960, 1080}, {960, 0, 960, 1080}}};
constexpr int kW = 1920, kH = 1080;
constexpr std::uint32_t kBoth = 0b11;

Config ConfigOf(const std::map<std::string, std::string>& env) {
    return Config::From([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}
L::GetEnv EnvOf(const std::map<std::string, std::string>& env) {
    return [&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    };
}
std::uint64_t Vt(const char* key) {
    for (const Element& e : kElements)
        if (std::strcmp(e.key, key) == 0) return e.vtable;
    return 0;
}
int Idx(const char* key) { return IndexOf(Vt(key)); }
In Play2(int item_user = 0, bool event = false, int talker = 0, bool p2 = true) {
    In in;
    in.item_user = item_user, in.event = event, in.talker = talker;
    in.in_play = {true, p2, false, false};
    return in;
}
L::Base Up(std::uint8_t state = 2) {
    L::Base b;
    b.state = state, b.enabled = 1, b.flags = L::addr::kFlagShown;
    return b;
}
L::Base Down() { return Up(0); }
// Which half (seat) a live FitFor put the screen in (side by side: x 0 = player 1, x 960 = player 2).
int HalfOf(Live& live, const char* key) {
    const auto f = live.FitFor(Vt(key), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep);
    REQUIRE(f.has_value());
    const double x = (f->tx + 1.0) * 0.5 * kW - f->sx * kW * 0.5;
    return x >= 480.0 ? 1 : 0;
}
// One calc frame as the game side runs it: the route's step, then the HUD site's latch read and fit for `key`.
int Frame(Live& live, const char* key, const In& in, const std::optional<L::Base>& base, std::int64_t now) {
    live.Step(in);
    live.Expire(now);
    live.Latch(Vt(key), base, now);
    return HalfOf(live, key);
}
bool Has(const std::vector<std::string>& lines, const char* part) {
    for (const std::string& l : lines)
        if (l.find(part) != std::string::npos) return true;
    return false;
}

}  // namespace

TEST_CASE("route latch: switches, their defaults and the master") {
    const L::Global g = L::GlobalFrom(EnvOf({}));
    CHECK(g.mode == L::Mode::on);
    CHECK(g.up == L::UpBy::state);
    CHECK(g.settle_ms == 200);
    CHECK(g.gap_ms == 500);
    const std::map<std::string, std::string> env{{"LICHII_COOP_LOCAL_UIROUTE_LATCH", "probe"},
                                                 {"LICHII_COOP_LOCAL_UIROUTE_LATCH_UP", "draws"},
                                                 {"LICHII_COOP_LOCAL_UIROUTE_LATCH_SETTLE_MS", "50"},
                                                 {"LICHII_COOP_LOCAL_UIROUTE_LATCH_GAP_MS", "x"},
                                                 {"LICHII_COOP_LOCAL_UIROUTE_LATCH_NOTICE", "0"},
                                                 {"LICHII_COOP_LOCAL_UIROUTE_LATCH_MOST_TIMER", "1.5"}};
    const L::Global p = L::GlobalFrom(EnvOf(env));
    CHECK(p.mode == L::Mode::probe);
    CHECK(p.up == L::UpBy::draws);
    CHECK(p.settle_ms == 50);
    CHECK(p.gap_ms == 500);   // (not a number: the default)
    CHECK(L::SettingFrom(EnvOf(env), "NOTICE").mode == L::Mode::off);
    CHECK(L::SettingFrom(EnvOf(env), "TIMER").most_ms == 1500);
    CHECK(L::SettingFrom(EnvOf({}), "NOTICE").most_ms == 20000);
    CHECK(L::SettingFrom(EnvOf({}), "TIMER").most_ms == 900000);
    CHECK(L::ParseMode("0") == L::Mode::off);
    CHECK(L::ParseMode("off") == L::Mode::off);
    CHECK(L::ParseMode("on") == L::Mode::on);
    CHECK(L::ParseMode("what") == L::Mode::on);
    CHECK(L::ParseNumber("-3", 7) == 7);
    // the master (the route's own switch) turns the latch off too; the latch's own name is not the route's
    const Config off = ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE", "0"}});
    CHECK(off.latch.mode == L::Mode::off);
    CHECK_FALSE(Live::Latches(off, Idx("NOTICE")));
    const Config on = ConfigOf({});
    CHECK(Live::Latches(on, Idx("NOTICE")));
    CHECK(Live::Latches(on, Idx("TIMER")));
    CHECK(Live::Latches(on, Idx("TUTORIAL")));
    CHECK(Live::Latches(on, Idx("CHALLENGE")));
    CHECK(Live::Latches(on, Idx("LINES")));
    CHECK(Live::Latches(on, Idx("MGCOUNT")));
    CHECK(Live::Latches(on, Idx("READYGO")));
    CHECK(Live::Latches(on, Idx("FINISH")));
    // nothing to latch: player 1's screens, the drawn action prompt, and a screen forced to a half
    CHECK_FALSE(Live::Latches(on, Idx("BALLOON")));
    CHECK_FALSE(Live::Latches(on, Idx("DIVE")));
    CHECK_FALSE(Live::Latches(on, Idx("AUTOSAVE")));
    CHECK_FALSE(Live::Latches(on, Idx("DOCMD")));
    CHECK_FALSE(Live::Latches(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_NOTICE", "p2"}}), Idx("NOTICE")));
    CHECK_FALSE(Live::Latches(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_LATCH", "0"}}), Idx("NOTICE")));
    CHECK_FALSE(Live::Latches(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_LATCH_TIMER", "0"}}), Idx("TIMER")));
    CHECK(Live::Latches(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_LATCH_TIMER", "0"}}), Idx("NOTICE")));
}

TEST_CASE("route latch: up is the screen's own state, or the game's draw test") {
    L::Base b = Up(2);
    CHECK(L::UpOf(b, L::UpBy::state));
    CHECK(L::GameDraws(b));
    b.state = 3;   // closing: still drawn
    CHECK(L::UpOf(b, L::UpBy::state));
    CHECK(L::GameDraws(b));
    b.state = 0;
    CHECK_FALSE(L::UpOf(b, L::UpBy::state));
    CHECK_FALSE(L::GameDraws(b));
    b = Up(2), b.hold = 1;   // a hold: open but not drawn
    CHECK(L::UpOf(b, L::UpBy::state));
    CHECK_FALSE(L::UpOf(b, L::UpBy::draws));
    b = Up(2), b.flags = L::addr::kFlagShown | L::addr::kFlagOff;
    CHECK_FALSE(L::GameDraws(b));
    b = Up(2), b.state_b = 2;
    CHECK_FALSE(L::GameDraws(b));
    b = Up(2), b.enabled = 0;
    CHECK_FALSE(L::GameDraws(b));
    b = Up(2), b.flags = 0;
    CHECK_FALSE(L::GameDraws(b));
}

TEST_CASE("route latch: the base fields are read from the screen, and only from a screen of that class") {
    std::map<std::uint64_t, std::uint8_t> mem;
    const std::uint64_t screen = 0x10000;
    const auto put = [&mem](std::uint64_t a, const void* p, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) mem[a + i] = static_cast<const std::uint8_t*>(p)[i];
    };
    const std::uint64_t vt = Vt("NOTICE");
    put(screen, &vt, 8);
    const std::uint8_t five[5] = {0, 2, 0, 1, 0};
    put(screen + 0x1a5, five, 5);
    const std::uint16_t flags = 0x10;
    put(screen + 0x1ae, &flags, 2);
    const L::ReadFn read = [&mem](std::uint64_t a, void* out, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = mem.find(a + i);
            if (it == mem.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    };
    const auto b = L::ReadBase(read, screen, vt);
    REQUIRE(b.has_value());
    CHECK(b->state == 2);
    CHECK(b->enabled == 1);
    CHECK(b->flags == 0x10);
    CHECK(L::GameDraws(*b));
    CHECK_FALSE(L::ReadBase(read, screen, Vt("TIMER")).has_value());   // another class there now
    CHECK_FALSE(L::ReadBase(read, 0x20000, vt).has_value());           // nothing there
    CHECK_FALSE(L::ReadBase({}, screen, vt).has_value());
}

TEST_CASE("route latch: a notice that came up for player 2 stays in her half when player 1 presses, until it is down (S4)") {
    L::Latch l;
    L::Global g;
    g.gap_ms = 100000;   // (asked every frame in the game; here only at the moments that matter)
    const L::Setting s{L::Mode::on, 20000};
    L::Result r = l.Ask(true, 1, kBoth, 1000, g, s);
    CHECK((r.ev & L::kOpened) != 0);
    CHECK(r.seat == 1);
    CHECK_FALSE(r.hold);
    r = l.Ask(true, 1, kBoth, 1250, g, s);   // past the settle
    CHECK((r.ev & L::kHeld) != 0);
    CHECK(r.seat == 1);
    CHECK(r.hold);
    r = l.Ask(true, 0, kBoth, 1300, g, s);   // player 1 touched an item button: the owner is his now
    CHECK((r.ev & L::kKept) != 0);
    CHECK(r.seat == 1);
    CHECK(r.kept == 1);
    r = l.Ask(true, 0, kBoth, 1400, g, s);   // still his: no new change
    CHECK(r.ev == L::kNone);
    CHECK(r.seat == 1);
    r = l.Ask(false, 0, kBoth, 2600, g, s);   // down
    CHECK((r.ev & L::kClosed) != 0);
    CHECK(r.up_ms == 1600);
    CHECK(r.held_seat == 1);
    CHECK(r.kept == 1);
    CHECK(r.seat == 0);
    CHECK_FALSE(r.hold);
    r = l.Ask(true, 0, kBoth, 3000, g, s);   // his own notice next: his half
    CHECK((r.ev & L::kOpened) != 0);
    CHECK(r.seat == 0);
}

TEST_CASE("route latch: inside the settle the owner is still followed, then the owner of that moment is held") {
    L::Latch l;
    const L::Global g;
    const L::Setting s{L::Mode::on, 0};
    CHECK(l.Ask(true, 0, kBoth, 0, g, s).seat == 0);     // the screen is up a frame before the owner changed
    CHECK(l.Ask(true, 1, kBoth, 16, g, s).seat == 1);    // the press that opened it is seen: hers
    const L::Result r = l.Ask(true, 1, kBoth, 210, g, s);
    CHECK((r.ev & L::kHeld) != 0);
    CHECK(r.seat == 1);
    CHECK(l.Ask(true, 0, kBoth, 400, g, s).seat == 1);
    CHECK(l.Holding());
    CHECK(l.Seat() == 1);
}

TEST_CASE("route latch: switch 0 is the owner of each frame (RC2.1), probe works it out but does not use it") {
    const L::Setting s{L::Mode::on, 0};
    L::Latch off;
    L::Global g0;
    g0.mode = L::Mode::off;
    off.Ask(true, 1, kBoth, 0, g0, s);
    off.Ask(true, 1, kBoth, 300, g0, s);
    const L::Result r0 = off.Ask(true, 0, kBoth, 400, g0, s);
    CHECK(r0.seat == 0);
    CHECK(r0.ev == L::kNone);
    CHECK_FALSE(off.Up());
    L::Latch probe;
    L::Global gp;
    gp.mode = L::Mode::probe;
    probe.Ask(true, 1, kBoth, 0, gp, s);
    probe.Ask(true, 1, kBoth, 300, gp, s);
    const L::Result rp = probe.Ask(true, 0, kBoth, 400, gp, s);
    CHECK(rp.seat == 0);
    CHECK_FALSE(rp.hold);
    CHECK((rp.ev & L::kKept) != 0);   // (the log still says the jump it would keep out)
    // one screen's own 0 wins over the global on
    L::Latch one;
    one.Ask(true, 1, kBoth, 0, L::Global{}, L::Setting{L::Mode::off, 0});
    CHECK(one.Ask(true, 0, kBoth, 400, L::Global{}, L::Setting{L::Mode::off, 0}).seat == 0);
}

TEST_CASE("route latch: it lets go when the held player leaves, or the screen stays up past its cap") {
    L::Global g;
    g.gap_ms = 100000;
    L::Latch left;
    const L::Setting s{L::Mode::on, 0};
    left.Ask(true, 1, kBoth, 0, g, s);
    CHECK(left.Ask(true, 1, kBoth, 300, g, s).seat == 1);
    const L::Result r = left.Ask(true, 0, 0b01, 400, g, s);   // player 2 left
    CHECK((r.ev & L::kLeft) != 0);
    CHECK(r.seat == 0);
    CHECK_FALSE(r.hold);
    CHECK(left.Ask(true, 0, 0b11, 500, g, s).seat == 0);   // (back, but this run follows the owner until it is down)
    L::Latch cap;
    const L::Setting c{L::Mode::on, 1000};
    cap.Ask(true, 1, kBoth, 0, g, c);
    CHECK(cap.Ask(true, 1, kBoth, 300, g, c).hold);
    CHECK(cap.Ask(true, 0, kBoth, 900, g, c).seat == 1);
    const L::Result rc = cap.Ask(true, 0, kBoth, 1100, g, c);
    CHECK((rc.ev & L::kTooLong) != 0);
    CHECK(rc.seat == 0);
    CHECK(cap.Ask(true, 1, kBoth, 1200, g, c).seat == 1);   // follows the owner each frame
    CHECK(cap.Ask(true, 0, kBoth, 1300, g, c).seat == 0);
    cap.Ask(false, 0, kBoth, 1400, g, c);
    cap.Ask(true, 1, kBoth, 1500, g, c);                     // a new run latches again
    CHECK(cap.Ask(true, 1, kBoth, 1750, g, c).hold);
    CHECK(cap.Ask(true, 0, kBoth, 1800, g, c).seat == 1);
}

TEST_CASE("route latch: not asked for longer than the gap, or a screen that cannot be read, follows the owner of now") {
    const L::Global g;
    const L::Setting s{L::Mode::on, 0};
    L::Latch l;
    l.Ask(true, 1, kBoth, 0, g, s);
    CHECK(l.Ask(true, 1, kBoth, 300, g, s).hold);
    CHECK_FALSE(l.Expire(700, g));   // (400 ms: inside the gap)
    CHECK(l.Expire(900, g));         // a whole picture for 600 ms
    CHECK_FALSE(l.Up());
    L::Result r = l.Ask(true, 0, kBoth, 950, g, s);   // up again: taken from the owner of now
    CHECK((r.ev & L::kOpened) != 0);
    CHECK(r.seat == 0);
    // the same through Ask alone (no Expire between)
    L::Latch a;
    a.Ask(true, 1, kBoth, 0, g, s);
    a.Ask(true, 1, kBoth, 300, g, s);
    r = a.Ask(true, 0, kBoth, 1000, g, s);
    CHECK((r.ev & L::kGap) != 0);
    CHECK((r.ev & L::kOpened) != 0);
    CHECK(r.seat == 0);
    // unread: said once, the owner of each frame
    L::Latch u;
    r = u.Ask(std::nullopt, 1, kBoth, 0, g, s);
    CHECK((r.ev & L::kUnread) != 0);
    CHECK(r.seat == 1);
    r = u.Ask(std::nullopt, 0, kBoth, 16, g, s);
    CHECK(r.ev == L::kNone);
    CHECK(r.seat == 0);
}

TEST_CASE("route latch: the live route keeps her notice in her half while it is up, then follows the owner again") {
    Live live(ConfigOf({}));
    live.ItemUser(1);   // Saria pressed her item button: "You don't have any arrows."
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 1000) == 1);
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 1250) == 1);   // held
    live.ItemUser(0);   // Link presses his item button while her notice is up
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 1300) == 1);
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 1700) == 1);
    CHECK(Frame(live, "NOTICE", Play2(), Up(3), 2000) == 1);   // closing: still hers
    const std::vector<std::string> lines = live.Lines();
    CHECK(Has(lines, "route latch: the game's SimpleInfo_00 (short notice) is up (state 2"));
    CHECK(Has(lines, "held in player 2's half while it is up (the player who used an item last); switch LICHII_COOP_LOCAL_UIROUTE_LATCH_NOTICE"));
    CHECK(Has(lines, "stays in player 2's half while it is up; the owner is now player 1 (without the latch it would jump), 1 so far"));
    CHECK(Frame(live, "NOTICE", Play2(), Down(), 2300) == 0);   // down: his from now on
    CHECK(Has(live.Lines(), "is down (state 0"));
    // the decision other code reads (rc2hud-10-b's copy in the other half calls Decide) sees the hold too
    live.ItemUser(1);
    Frame(live, "NOTICE", Play2(), Up(), 3000);
    Frame(live, "NOTICE", Play2(), Up(), 3300);
    live.ItemUser(0);
    live.Step(Play2());
    CHECK(Decide(live.TheConfig(), live.TheOwners(), Vt("NOTICE")).seat == 1);
    CHECK(live.TheOwners().Of(Rule::item_user) == 0);
}

TEST_CASE("route latch: without the latch (switch 0) the notice jumps on the other player's press, as RC2.1") {
    Live live(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_LATCH", "0"}}));
    live.ItemUser(1);
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 1000) == 1);
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 1300) == 1);
    live.ItemUser(0);
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 1350) == 0);
    CHECK_FALSE(Has(live.Lines(), "route latch:"));
    Live probe(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_LATCH", "probe"}}));
    probe.ItemUser(1);
    Frame(probe, "NOTICE", Play2(), Up(), 1000);
    Frame(probe, "NOTICE", Play2(), Up(), 1300);
    probe.ItemUser(0);
    CHECK(Frame(probe, "NOTICE", Play2(), Up(), 1350) == 0);
    CHECK(Has(probe.Lines(), "(probe: worked out, NOT used"));
}

TEST_CASE("route latch: a minigame timer she started stays in her half when Link starts a talk mid-game (B041)") {
    Live live(ConfigOf({}));
    live.Step(Play2(0, true, 1));   // her talk to the keeper
    live.Step(Play2(0, false, 1));
    std::int64_t t = 1000;
    for (int k = 0; k < 30; k++, t += 16) CHECK(Frame(live, "TIMER", Play2(0, false, 1), Up(), t) == 1);
    CHECK(Frame(live, "TIMER", Play2(0, true, 0), Up(), t) == 1);   // Link's talk begins: the event starter is his
    CHECK(live.TheOwners().Of(Rule::event_starter) == 0);
    for (int k = 0; k < 30; k++, t += 16) CHECK(Frame(live, "TIMER", Play2(0, false, 0), Up(), t) == 1);
    CHECK(Frame(live, "TIMER", Play2(0, false, 0), Down(), t) == 0);   // the minigame is over
    // without the latch it jumps at his talk (RC2.1)
    Live old(ConfigOf({{"LICHII_COOP_LOCAL_UIROUTE_LATCH_TIMER", "0"}}));
    old.Step(Play2(0, true, 1));
    old.Step(Play2(0, false, 1));
    CHECK(Frame(old, "TIMER", Play2(0, false, 1), Up(), 1000) == 1);
    CHECK(Frame(old, "TIMER", Play2(0, false, 1), Up(), 1300) == 1);
    CHECK(Frame(old, "TIMER", Play2(0, true, 0), Up(), 1316) == 0);
}

TEST_CASE("route latch: held screens are per screen, a screen that is down follows its owner") {
    Live live(ConfigOf({}));
    live.ItemUser(1);
    live.Step(Play2());
    live.Latch(Vt("NOTICE"), Up(), 0);
    live.Latch(Vt("NOTICE"), Up(), 300);
    live.Latch(Vt("TUTORIAL"), Down(), 300);
    live.Step(Play2(0, true, 0));   // Link starts a talk: the event starter is his; then his item press
    live.ItemUser(0);
    live.Step(Play2(0, false, 0));
    live.Latch(Vt("NOTICE"), Up(), 320);
    live.Latch(Vt("TUTORIAL"), Down(), 320);
    CHECK(HalfOf(live, "NOTICE") == 1);
    CHECK(HalfOf(live, "TUTORIAL") == 0);
    // a screen that is not latched (player 1's) is never held
    live.Latch(Vt("BALLOON"), Up(), 330);
    CHECK(Decide(live.TheConfig(), live.TheOwners(), Vt("BALLOON")).seat == 0);
    // she leaves while her notice is held: player 1's at once (the route's own rule), and the latch lets go
    live.Step(Play2(0, false, 0, false));
    CHECK(HalfOf(live, "NOTICE") == 0);
    live.Latch(Vt("NOTICE"), Up(), 340);
    CHECK(Has(live.Lines(), "its held player left"));
}

TEST_CASE("route latch: a whole picture longer than the gap lets go, and the next split frame takes the owner of then") {
    Live live(ConfigOf({}));
    live.ItemUser(1);
    Frame(live, "NOTICE", Play2(), Up(), 0);
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 300) == 1);
    live.ItemUser(0);
    live.Step(Play2());
    live.Expire(400);   // whole picture: the route is not asked
    CHECK(Decide(live.TheConfig(), live.TheOwners(), Vt("NOTICE")).seat == 1);
    live.Expire(900);
    CHECK(Decide(live.TheConfig(), live.TheOwners(), Vt("NOTICE")).seat == 0);
    CHECK(Has(live.Lines(), "not placed for a while"));
    CHECK(Frame(live, "NOTICE", Play2(), Up(), 950) == 0);
}

TEST_CASE("route latch: an unreadable screen is routed as RC2.1 and says so once, and the log has a budget") {
    Live live(ConfigOf({}));
    live.ItemUser(1);
    CHECK(Frame(live, "NOTICE", Play2(), std::nullopt, 0) == 1);
    live.ItemUser(0);
    CHECK(Frame(live, "NOTICE", Play2(), std::nullopt, 16) == 0);
    std::vector<std::string> lines = live.Lines();
    int unread = 0;
    for (const std::string& l : lines)
        if (l.find("cannot be read") != std::string::npos) unread++;
    CHECK(unread == 1);
    // many runs: at most kLatchLinesPerScreen latch lines for the screen
    std::int64_t t = 100;
    for (int k = 0; k < 40; k++) {
        live.ItemUser(k % 2);
        Frame(live, "NOTICE", Play2(), Up(), t), t += 300;
        Frame(live, "NOTICE", Play2(), Up(), t), t += 16;
        Frame(live, "NOTICE", Play2(), Down(), t), t += 16;
    }
    lines = live.Lines();
    int said = 0;
    for (const std::string& l : lines)
        if (l.rfind("route latch:", 0) == 0) said++;
    CHECK(said <= Live::kLatchLinesPerScreen);
}

TEST_CASE("route latch: the game side reads the base only for a latched screen, from the canvas's screen") {
    std::map<std::uint64_t, std::uint8_t> mem;
    int reads = 0;
    const L::ReadFn read = [&](std::uint64_t a, void* out, std::size_t n) {
        reads++;
        for (std::size_t i = 0; i < n; i++) {
            const auto it = mem.find(a + i);
            if (it == mem.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    };
    // (the real Live of the module: only switches that are not set in this test's environment are assumed)
    if (std::getenv("LICHII_COOP_LOCAL_UIROUTE") != nullptr || std::getenv("LICHII_COOP_LOCAL_UIROUTE_LATCH") != nullptr) return;
    const std::uint64_t canvas = 0x50000 + CoopLocalSplit::kCanvasScreen;
    CoopLocalRouteGame::FitFor(Vt("BALLOON"), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, true, canvas, read);
    CHECK(reads == 0);   // player 1's screen: nothing to latch, no read
    CoopLocalRouteGame::FitFor(Vt("NOTICE"), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, true, 0, read);
    CHECK(reads == 0);   // no canvas: no read
    CoopLocalRouteGame::FitFor(Vt("NOTICE"), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, true, canvas, read);
    CHECK(reads == 1);   // the vtable read at canvas - 0x1b8 (nothing there: unread, RC2.1)
    const auto f = CoopLocalRouteGame::FitFor(Vt("NOTICE"), kSide.data(), 2, kW, kH, CoopLocalHud::FitMode::Keep, true);
    CHECK(f.has_value());   // the old call, unchanged
}
