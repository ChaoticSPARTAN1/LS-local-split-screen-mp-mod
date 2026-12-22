// Tests for split screen's quick swap that leaves the world running (lichii/hook/coop_local_qs_nopause.h): the
// switches, the session's window, which pauses are let go and how, the wraps' and pad sites' decisions, and the way it
// sits with the quick swap's own session (coop_local_quickswap.h). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_qs_nopause.h"
#include "coop_local_quickswap.h"

namespace {

namespace NP = CoopLocalQsNoPause;
namespace QS = CoopLocalQuickSwap;

NP::Switches Env(const std::map<std::string, std::string>& env) {
    return NP::Switches::FromEnv([&env](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

NP::In Session(int owner, bool started = false, bool stop = false) {
    NP::In in;
    in.local = true, in.active = true, in.owner = owner, in.started = started, in.stop = stop;
    return in;
}
NP::In Idle() {
    NP::In in;
    in.local = true;
    return in;
}
NP::In Shown(int owner, bool opened = false) {
    NP::In in = Session(owner);
    in.shown = true, in.opened = opened, in.flag = true;
    return in;
}
NP::In Armed(int owner, bool started = false) {
    NP::In in = Session(owner, started);
    in.shown = false;
    return in;
}
NP::Gate Open(std::uint32_t epoch, std::uint32_t serial = 1, bool main = true, std::int64_t now_ms = 10000) {
    NP::Gate g;
    g.window = true, g.may_main = main, g.may_post = true, g.epoch = epoch, g.serial = serial, g.now_ms = now_ms;
    return g;
}
NP::Gate Shut(std::int64_t now_ms = 10000) {
    NP::Gate g;
    g.now_ms = now_ms;
    return g;
}

NP::Entry E(std::uint32_t id, std::uint32_t counter, std::uint64_t at = 0x1000) {
    NP::Entry e;
    e.at = at, e.id = id, e.counter = counter;
    return e;
}

// A little guest memory: 8-byte aligned words, little endian, anything else unreadable.
struct Memory {
    std::map<std::uint64_t, std::uint8_t> bytes;
    void Put(std::uint64_t at, const void* v, std::size_t n) {
        const auto* p = static_cast<const std::uint8_t*>(v);
        for (std::size_t i = 0; i < n; i++) bytes[at + i] = p[i];
    }
    void Put64(std::uint64_t at, std::uint64_t v) { Put(at, &v, 8); }
    void Put32(std::uint64_t at, std::uint32_t v) { Put(at, &v, 4); }
    NP::Read Reader() {
        return [this](std::uint64_t at, void* out, std::size_t n) {
            auto* p = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < n; i++) {
                const auto it = bytes.find(at + i);
                if (it == bytes.end()) return false;
                p[i] = it->second;
            }
            return true;
        };
    }
};
constexpr std::uint64_t kMain = 0x80020000, kG = 0x9000000, kP = 0x9100000, kList = 0x9200000;
Memory PauseManager(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& entries) {
    Memory m;
    m.Put64(kMain + NP::addr::kPauseMgrGot, kG);
    m.Put64(kG, kP);
    m.Put32(kP + NP::addr::kCount, static_cast<std::uint32_t>(entries.size()));
    m.Put64(kP + NP::addr::kEntries, kList);
    for (std::size_t i = 0; i < entries.size(); i++) {
        const std::uint64_t at = kList + NP::addr::kEntrySize * i;
        m.Put32(at + NP::addr::kEntryId, entries[i].first);
        m.Put32(at + NP::addr::kEntryCounter, entries[i].second);
    }
    return m;
}

}  // namespace

TEST_CASE("qs nopause: the names hash to the game's values") {
    CHECK(NP::Murmur3("UI_IsNeedOpenShortCut") == 0xe596d2bbu);   // (Main's selector reads this one at main+0x33040e4)
    CHECK(NP::Murmur3("GamePause") == NP::kGamePause);
    CHECK(NP::Murmur3("PreGamePause") == NP::kPreGamePause);
    CHECK(NP::Murmur3("PostGamePause") == NP::kPostGamePause);
    CHECK(NP::Murmur3("Sequence_IsPause") == NP::kFlagIsPause);
    CHECK(NP::Murmur3("Sequence_IsPreGamePause") == NP::kFlagIsPrePause);
    CHECK(std::string(NP::TypeName(NP::kGamePause)) == "GamePause");
    CHECK(std::string(NP::TypeName(0x1234)) == "?");
    CHECK(NP::IsPost(NP::kPostGamePause));
    CHECK_FALSE(NP::IsPost(NP::kGamePause));
    CHECK(NP::kMenu == (QS::kPlus | QS::kMinus));   // (the same bits as the quick swap's)
    CHECK(NP::kOpen == QS::kOpenButtons);
}

TEST_CASE("qs nopause: switches, each restores today's behaviour") {
    const NP::Switches d = Env({});
    CHECK(d.on);
    CHECK(d.hold);
    CHECK(d.route);
    CHECK_FALSE(d.keep_lr);
    CHECK_FALSE(d.blur);
    CHECK(d.split);
    CHECK(d.drop);
    CHECK_FALSE(d.trace);
    CHECK(d.grace == 30);
    CHECK(d.releases == 3);
    CHECK(d.early == 45);
    CHECK(d.drop_frames == 120);
    const NP::Switches off = Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE", "0"}, {"LICHII_COOP_LOCAL_QS_NOPAUSE_TRACE", "1"},
                                  {"LICHII_COOP_LOCAL_QS_NOPAUSE_KEEPLR", "1"}});
    CHECK_FALSE(off.on);
    CHECK_FALSE(off.hold);
    CHECK_FALSE(off.route);
    CHECK_FALSE(off.keep_lr);
    CHECK(off.blur);
    CHECK_FALSE(off.split);
    CHECK_FALSE(off.drop);
    CHECK_FALSE(off.trace);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_HOLD", "0"}}).hold);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_ROUTE", "0"}}).route);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_KEEPLR", "1"}}).keep_lr);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_BLUR", "1"}}).blur);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_SPLIT", "0"}}).split);
    CHECK_FALSE(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_DROP", "0"}}).drop);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_TRACE", "1"}}).trace);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE", "1"}}).on);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_GRACE", "999"}}).grace == 240);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_GRACE", "-4"}}).grace == 0);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_GRACE", "x"}}).grace == 30);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_RELEASES", "0"}}).releases == 1);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_RELEASES", "50"}}).releases == 20);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_EARLY", "1"}}).early == 2);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_DROP_FRAMES", "5"}}).drop_frames == 10);
    CHECK(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_DROP_FRAMES", "9999"}}).drop_frames == 600);
}

TEST_CASE("qs nopause: a player 2 press: armed, her L or R reaches controller 0, then up, stripped") {
    NP::Window w;
    CHECK_FALSE(w.Step(Idle()).window);
    const NP::Out a = w.Step(Armed(1, true));
    CHECK(a.window);
    CHECK(a.live);
    CHECK(a.route_seat == 1);   // (her carousel reads her pad)
    CHECK(a.keep_open);         // (review B1: the game's open trigger reads controller 0)
    CHECK(a.hold_seat == -1);   // (a tap moves on)
    CHECK(a.keep_split);
    CHECK(a.carousel_time);
    CHECK(a.hide_blur);
    CHECK(w.Serial() == 1);
    const NP::Out b = w.Step(Shown(1, true));
    CHECK(b.route_seat == 1);
    CHECK_FALSE(b.keep_open);   // (up: wraps 19 / 20 give it her hold)
    CHECK(b.hold_seat == 1);    // (her Link stands)
    NP::Window keep(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_KEEPLR", "1"}}));
    keep.Step(Armed(1, true));
    CHECK(keep.Step(Shown(1, true)).keep_open);
    NP::Window noroute(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_ROUTE", "0"}}));
    const NP::Out c = noroute.Step(Armed(1, true));
    CHECK(c.route_seat == -1);
    CHECK_FALSE(c.keep_open);   // (not routed: the quick swap's own filter, as before)
}

TEST_CASE("qs nopause: the window, a player 1 carousel holds player 1 and routes nothing") {
    NP::Window w;
    w.Step(Armed(0, true));
    const NP::Out o = w.Step(Shown(0, true));
    CHECK(o.window);
    CHECK(o.route_seat == -1);
    CHECK_FALSE(o.keep_open);
    CHECK(o.hold_seat == 0);
}

TEST_CASE("qs nopause: the grace after a session: PostGamePause only, the opener held a little longer, then the end") {
    NP::Switches sw;
    sw.grace = 12;
    NP::Window w(sw);
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    for (std::uint32_t i = 1; i <= 12; i++) {
        const NP::Out o = w.Step(Idle());
        CHECK(o.window);
        CHECK_FALSE(o.live);
        CHECK_FALSE(o.may_main);    // (review B3: no Pre/GamePause in the grace)
        CHECK(o.may_post);          // (its PostGamePause)
        CHECK(o.route_seat == -1);
        CHECK(o.hold_seat == (i <= NP::kHoldTailFrames ? 1 : -1));   // (review S8: her closing press)
        CHECK(o.keep_split);
    }
    const NP::Out end = w.Step(Idle());
    CHECK_FALSE(end.window);
    CHECK(end.ended);
    CHECK_FALSE(w.Step(Idle()).ended);
    // (a press that never showed: no hold tail)
    NP::Window t(sw);
    t.Step(Armed(1, true));
    CHECK(t.Step(Idle()).hold_seat == -1);
}

TEST_CASE("qs nopause: Pre/GamePause tokens: the press's first frames, a little after it shows, one more for a re-open") {
    NP::Switches sw;
    sw.early = 5;
    NP::Window w(sw);
    const NP::Out a = w.Step(Armed(1, true));   // (frame 1: until 6)
    CHECK(a.may_main);
    CHECK(a.epoch == 1);
    for (int i = 0; i < 5; i++) CHECK(w.Step(Armed(1)).may_main);   // (frames 2..6)
    CHECK_FALSE(w.Step(Armed(1)).may_main);                          // (frame 7)
    const NP::Out b = w.Step(Shown(1, true));   // (frame 8, the first opening: until 18, the same token)
    CHECK(b.may_main);
    CHECK(b.epoch == 1);
    for (int i = 0; i < 10; i++) CHECK(w.Step(Shown(1)).may_main);   // (frames 9..18)
    const NP::Out c = w.Step(Shown(1));                                // (frame 19: a chest's pause now is not ours)
    CHECK_FALSE(c.may_main);
    CHECK(c.may_post);
    const NP::Out d = w.Step(Shown(1, true));   // (it showed again within the same session: a new token)
    CHECK(d.may_main);
    CHECK(d.epoch == 2);
    const NP::Out e = w.Step(Armed(1, true));   // (a new press: a new session, a new token)
    CHECK(e.epoch == 3);
    CHECK(w.Serial() == 2);
}

TEST_CASE("qs nopause: plus or minus ends the window at once, no drop (the game's full-screen pause)") {
    NP::Window w;
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    NP::In in = Shown(1);
    in.stop = true, in.pause_press = true;
    const NP::Out o = w.Step(in);
    CHECK_FALSE(o.window);
    CHECK(o.ended);
    CHECK(o.dropped == nullptr);
    CHECK(o.drop_seat == -1);
    CHECK(o.route_seat == -1);
    CHECK(o.hold_seat == -1);
    CHECK_FALSE(w.Dropping());
    // (and the session that comes back after it is a new one)
    CHECK(w.Step(Armed(1, true)).window);
    CHECK(w.Serial() == 2);
}

TEST_CASE("qs nopause: a cutscene or another screen under her live carousel: dropped, nothing let go, she is held") {
    NP::Window w;
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    NP::In cut = Shown(1);
    cut.stop = true;
    const NP::Out o = w.Step(cut);
    REQUIRE(o.dropped != nullptr);
    CHECK(std::string(o.dropped) == "a cutscene or another screen");
    CHECK(o.drop_seat == 1);
    CHECK_FALSE(o.window);   // (the world is the game's now: nothing is let go)
    CHECK(o.route_seat == -1);   // (the carousel reads controller 0, which has no L or R: it closes)
    CHECK(o.hold_seat == 1);
    CHECK_FALSE(o.keep_split);
    CHECK_FALSE(o.carousel_time);
    CHECK(w.Dropping());
    CHECK(w.Owner() == 1);
    // (the game closed its carousel: its flag down, the session over)
    NP::In gone = Idle();
    gone.stop = true;
    const NP::Out g1 = w.Step(gone);
    CHECK_FALSE(g1.drop_ended);   // (one frame is not enough)
    CHECK(g1.drop_seat == 1);
    const NP::Out g2 = w.Step(gone);
    CHECK(g2.drop_ended);
    CHECK(g2.drop_closed);
    CHECK(g2.drop_frames == 2);
    CHECK(g2.drop_seat == -1);
    CHECK_FALSE(w.Dropping());
    CHECK_FALSE(w.Step(Idle()).window);
}

TEST_CASE("qs nopause: her Link hit under her carousel: dropped, the world still runs, only the close's PostGamePause") {
    NP::Window w;
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    NP::In hit = Shown(1);
    hit.hazard = "the opener's Link was hit";
    const NP::Out o = w.Step(hit);
    REQUIRE(o.dropped != nullptr);
    CHECK(std::string(o.dropped) == "the opener's Link was hit");
    CHECK(o.window);
    CHECK_FALSE(o.may_main);
    CHECK(o.may_post);
    CHECK(o.keep_split);
    CHECK(o.drop_seat == 1);
    CHECK(o.hold_seat == 1);
    CHECK(o.route_seat == -1);
    // (the session goes on while the game closes it: still a drop)
    for (int i = 0; i < 5; i++) CHECK(w.Step(Shown(1)).drop_seat == 1);
    NP::In closing = Shown(1);
    closing.flag = false;   // (the game closed it, the session fades)
    CHECK(w.Step(closing).drop_seat == 1);
    const NP::Out end = w.Step(Idle());
    CHECK(end.drop_ended);
    CHECK(end.drop_closed);
}

TEST_CASE("qs nopause: a load under her carousel: dropped, no game for the longest drop: it ends, loudly") {
    NP::Switches sw;
    sw.drop_frames = 10;
    NP::Window w(sw);
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    const NP::Out o = w.Step(NP::In{});
    REQUIRE(o.dropped != nullptr);
    CHECK(std::string(o.dropped) == "a load, or no game in play");
    CHECK_FALSE(o.window);
    CHECK(o.hold_seat == -1);   // (no game)
    CHECK(o.drop_seat == 1);
    for (int i = 1; i < 10; i++) CHECK_FALSE(w.Step(NP::In{}).drop_ended);
    const NP::Out end = w.Step(NP::In{});
    CHECK(end.drop_ended);
    CHECK_FALSE(end.drop_closed);   // (logged: the carousel did NOT close)
    CHECK(end.drop_frames == 10);
}

TEST_CASE("qs nopause: a drop gives way to a new press of the same player") {
    NP::Window w;
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    NP::In hit = Shown(1);
    hit.hazard = "the opener's Link was hit";
    w.Step(hit);
    NP::In again = Armed(1, true);
    const NP::Out o = w.Step(again);
    CHECK(o.drop_ended);
    CHECK(o.drop_new);
    CHECK(o.drop_closed);   // (its flag was down)
    CHECK(o.window);
    CHECK(o.live);
    CHECK(o.route_seat == 1);
    CHECK(o.keep_open);
    CHECK(o.drop_seat == -1);
    CHECK(w.Serial() == 2);
}

TEST_CASE("qs nopause: with the drop off, a stop ends the window at once (round 1)") {
    NP::Window w(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_DROP", "0"}}));
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    NP::In cut = Shown(1);
    cut.stop = true;
    const NP::Out o = w.Step(cut);
    CHECK(o.dropped == nullptr);
    CHECK(o.ended);
    CHECK_FALSE(o.window);
    NP::In hit = Shown(1);
    hit.hazard = "the opener's Link was hit";
    w.Step(Armed(1, true));
    CHECK(w.Step(hit).dropped == nullptr);   // (not a drop: the session's window goes to its grace)
}

TEST_CASE("qs nopause: in the grace a stop just ends it (nothing live to drop)") {
    NP::Window w;
    w.Step(Armed(1, true));
    w.Step(Shown(1, true));
    w.Step(Idle());
    NP::In cut = Idle();
    cut.stop = true;
    const NP::Out o = w.Step(cut);
    CHECK(o.ended);
    CHECK(o.dropped == nullptr);
}

TEST_CASE("qs nopause: not local, or switched off: nothing") {
    NP::Window w;
    NP::In in = Session(1, true);
    in.local = false;
    CHECK(w.Step(in) == NP::Out{});
    NP::Window off(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE", "0"}}));
    CHECK(off.Step(Session(1, true)) == NP::Out{});
    NP::In hit = Shown(1);
    hit.hazard = "the opener's Link was hit";
    CHECK(off.Step(hit) == NP::Out{});
    NP::Window hold_off(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE_HOLD", "0"}, {"LICHII_COOP_LOCAL_QS_NOPAUSE_ROUTE", "0"},
                             {"LICHII_COOP_LOCAL_QS_NOPAUSE_BLUR", "1"}, {"LICHII_COOP_LOCAL_QS_NOPAUSE_SPLIT", "0"}}));
    const NP::Out o = hold_off.Step(Session(1, true));
    CHECK(o.window);
    CHECK(o.route_seat == -1);
    CHECK(o.hold_seat == -1);
    CHECK_FALSE(o.hide_blur);
    CHECK_FALSE(o.keep_split);
}

TEST_CASE("qs nopause: the counter after a release, as the game's own release makes it") {
    CHECK(NP::AfterRelease(1) == 0);
    CHECK(NP::AfterRelease(3) == 2);
    CHECK(NP::AfterRelease(0) == 0);                         // (never below 0)
    CHECK(NP::AfterRelease(0x80000000u) == 0x80000000u);     // (bit 31 is not a request)
    CHECK(NP::AfterRelease(0x80000002u) == 0x80000001u);
    CHECK(NP::Requests(0x80000005u) == 5);
}

TEST_CASE("qs nopause: the releaser lets go what the carousel asked for, one per type per opening") {
    NP::Releaser r;
    CHECK(r.Plan(Shut(), {E(NP::kGamePause, 0), E(NP::kPreGamePause, 0), E(0x1111, 1)}).empty());   // (the base)
    // (review S1: the carousel's request on the window's very first frame is still the carousel's)
    const auto got = r.Plan(Open(1), {E(NP::kGamePause, 1, 0x1020), E(NP::kPreGamePause, 1, 0x1000), E(0x1111, 2)});
    REQUIRE(got.size() == 2);
    CHECK(got[0].id == NP::kGamePause);
    CHECK(got[0].at == 0x1020);
    CHECK(got[0].was == 1);
    CHECK(got[0].now == 0);
    CHECK(got[1].id == NP::kPreGamePause);
    CHECK(r.Plan(Open(1), {E(NP::kGamePause, 0), E(NP::kPreGamePause, 0)}).empty());
    // (asked again in the same opening: a chest, a text; not the carousel's)
    CHECK(r.Plan(Open(1), {E(NP::kGamePause, 1)}).empty());
    // (a re-open: its own one)
    const auto again = r.Plan(Open(2), {E(NP::kGamePause, 1)});
    REQUIRE(again.size() == 1);
    CHECK(again[0].now == 0);
    CHECK(r.Done(NP::kGamePause) == 2);
    // (the grace: PostGamePause only)
    CHECK(r.Plan(Open(2, 1, false), {E(NP::kPreGamePause, 1)}).empty());
    const auto post = r.Plan(Open(2, 1, false), {E(NP::kPostGamePause, 1)});
    REQUIRE(post.size() == 1);
    CHECK(post[0].id == NP::kPostGamePause);
    CHECK(r.Done(0x1111) == 0);
}

TEST_CASE("qs nopause: a pause that was on before the press is never let go") {
    NP::Releaser r;
    r.Plan(Shut(), {E(NP::kGamePause, 1)});
    CHECK(r.Plan(Open(1), {E(NP::kGamePause, 1)}).empty());
    const auto more = r.Plan(Open(1), {E(NP::kGamePause, 2)});
    REQUIRE(more.size() == 1);   // (only the one above the count before)
    CHECK(more[0].now == 1);
    // (the game let its own go meanwhile: the base follows it down)
    CHECK(r.Plan(Open(2), {E(NP::kGamePause, 0)}).empty());
    CHECK(r.Plan(Open(2), {E(NP::kGamePause, 1)}).size() == 1);
    CHECK(r.Base(NP::kGamePause) == 0);
}

TEST_CASE("qs nopause: a plus or minus press holds every release back, and what it asked for stays the game's") {
    NP::Releaser r;
    r.Plan(Shut(5000), {E(NP::kGamePause, 0), E(NP::kPostGamePause, 0)});
    NP::Gate g = Open(1, 1, true, 10000);
    g.menu_held = true;   // (held now: the pad thread saw it before the game's calc step)
    CHECK(r.Plan(g, {E(NP::kGamePause, 1)}).empty());
    CHECK(r.BlockedNow());
    CHECK(r.HeldBack() == 1);
    CHECK(r.Base(NP::kGamePause) == 1);
    g.menu_held = false, g.now_ms = 10100;
    CHECK(r.Plan(g, {E(NP::kGamePause, 1)}).empty());   // (the pause screen's: never later either)
    CHECK_FALSE(r.BlockedNow());
    // (a press in the window, let go: kPressBlockMs after it)
    g.press_ms = 10200, g.now_ms = 10500;
    CHECK(r.Plan(g, {E(NP::kPostGamePause, 1)}).empty());
    CHECK(r.BlockedNow());
    g.now_ms = 10200 + NP::kPressBlockMs;
    CHECK(r.Plan(g, {E(NP::kPostGamePause, 2)}).size() == 1);   // (a new close later is the carousel's again)
    // (a press made before the window opened holds nothing back: the pause it opened is closed)
    NP::Releaser r2;
    r2.Plan(Shut(9000), {E(NP::kGamePause, 0)});
    NP::Gate g2 = Open(1, 1, true, 10000);
    g2.press_ms = 9800;
    CHECK(r2.Plan(g2, {E(NP::kGamePause, 1)}).size() == 1);
}

TEST_CASE("qs nopause: at most so many releases a session, then the game's own way") {
    NP::Switches sw;
    sw.releases = 2;
    NP::Releaser r(sw);
    r.Plan(Shut(), {E(NP::kGamePause, 0), E(NP::kPostGamePause, 0)});
    CHECK(r.Plan(Open(1), {E(NP::kGamePause, 1)}).size() == 1);
    CHECK(r.Plan(Open(2), {E(NP::kGamePause, 1)}).size() == 1);
    CHECK(r.Plan(Open(3), {E(NP::kGamePause, 1)}).empty());   // (a loop that asks again and again is not followed)
    CHECK(r.Plan(Open(3), {E(NP::kPostGamePause, 1)}).size() == 1);
    CHECK(r.Plan(Open(3), {E(NP::kPostGamePause, 1)}).size() == 1);
    CHECK(r.Plan(Open(3), {E(NP::kPostGamePause, 1)}).empty());
    // (a new session starts again)
    CHECK(r.Plan(Open(4, 2), {E(NP::kGamePause, 1)}).size() == 1);
}

TEST_CASE("qs nopause: no window, nothing is released, it keeps the counts (the full-screen pause stays a pause)") {
    NP::Releaser r;
    r.Plan(Shut(), {E(NP::kGamePause, 0)});
    CHECK(r.Plan(Shut(), {E(NP::kGamePause, 1)}).empty());
    CHECK(r.Base(NP::kGamePause) == 1);
    CHECK(r.Plan(Open(1), {E(NP::kGamePause, 1)}).empty());   // (it was the game's before the window)
    NP::Releaser off(Env({{"LICHII_COOP_LOCAL_QS_NOPAUSE", "0"}}));
    off.Plan(Shut(), {E(NP::kGamePause, 0)});
    CHECK(off.Plan(Open(1), {E(NP::kGamePause, 1)}).empty());
}

TEST_CASE("qs nopause: the pause manager's entries are read as the game's code reads them") {
    Memory m = PauseManager({{0x1111, 0}, {NP::kGamePause, 1}, {NP::kPreGamePause, 0x80000001u}});
    std::uint64_t manager = 0;
    const auto got = NP::ReadEntries(kMain, m.Reader(), &manager);
    REQUIRE(got.has_value());
    CHECK(manager == kP);
    REQUIRE(got->size() == 3);
    CHECK((*got)[1].id == NP::kGamePause);
    CHECK((*got)[1].counter == 1);
    CHECK((*got)[1].at == kList + 0x20);
    CHECK((*got)[2].counter == 0x80000001u);
    CHECK_FALSE(NP::ReadEntries(0, m.Reader()).has_value());
    Memory none;
    CHECK_FALSE(NP::ReadEntries(kMain, none.Reader()).has_value());
    Memory empty = PauseManager({});
    CHECK_FALSE(NP::ReadEntries(kMain, empty.Reader()).has_value());
    Memory big = PauseManager({{1, 0}});
    big.Put32(kP + NP::addr::kCount, NP::kMaxEntries + 1);
    CHECK_FALSE(NP::ReadEntries(kMain, big.Reader()).has_value());
    Memory cut = PauseManager({{1, 0}, {2, 0}});
    cut.bytes.erase(kList + 0x20 + NP::addr::kEntryCounter);
    CHECK_FALSE(NP::ReadEntries(kMain, cut.Reader()).has_value());
}

TEST_CASE("qs nopause: the notify call only into main's code, its vtable in main's image") {
    CHECK(NP::NotifyOk(kMain, kMain + 0x4b00000, kMain + 0xd9b000));
    CHECK_FALSE(NP::NotifyOk(kMain, kMain + 0x4b00000, kMain + NP::addr::kCodeEnd));   // (past the code)
    CHECK_FALSE(NP::NotifyOk(kMain, kMain + 0x4b00000, kMain - 4));
    CHECK_FALSE(NP::NotifyOk(kMain, kMain + 0x4b00000, kMain + 0xd9b002));   // (not an instruction)
    CHECK_FALSE(NP::NotifyOk(kMain, 0x1000, kMain + 0xd9b000));                 // (a vtable outside main)
    CHECK_FALSE(NP::NotifyOk(kMain, kMain + NP::addr::kImageEnd, kMain + 0xd9b000));
    CHECK_FALSE(NP::NotifyOk(0, 0x4b00000, 0xd9b000));
    CHECK_FALSE(NP::NotifyOk(kMain, 0, 0));
}

TEST_CASE("qs nopause: the input nodes, routed or held") {
    using D = NP::NodeDo;
    constexpr std::uint32_t kIdx = CoopLocalInput::kWrapNodeIndexed, kFirst = CoopLocalInput::kWrapNodeFirst;
    // (a player 2 carousel: its graph's GetMask reads take her controller; nothing else of the graph's)
    CHECK(NP::ForNode(kIdx, true, 0, 0, false, 1, 1) == D::route);
    CHECK(NP::ForNode(kIdx, true, 1, 0, false, 1, 1) == D::leave);
    CHECK(NP::ForNode(kFirst, true, 0, 0, false, 1, 1) == D::leave);
    CHECK(NP::ForNode(kIdx, true, 0, 0, false, -1, 0) == D::leave);   // (player 1's own carousel reads controller 0)
    // (her Link stands; player 1's Link reads its own pad)
    CHECK(NP::ForNode(kIdx, false, 0, 1, false, 1, 1) == D::zero);
    CHECK(NP::ForNode(kFirst, false, 0, 1, false, 1, 1) == D::zero);
    CHECK(NP::ForNode(kIdx, false, 0, 0, true, 1, 1) == D::leave);
    CHECK(NP::ForNode(kFirst, false, 0, 0, true, 1, 1) == D::leave);
    // (player 1's carousel: player 1's Link stands, player 2 moves)
    CHECK(NP::ForNode(kIdx, false, 0, 0, true, -1, 0) == D::zero);
    CHECK(NP::ForNode(kFirst, false, 0, 0, true, -1, 0) == D::zero);
    CHECK(NP::ForNode(kIdx, false, 0, 1, false, -1, 0) == D::leave);
    CHECK(NP::ForNode(kIdx, false, 0, 0, false, -1, 0) == D::leave);   // (not player 1's own actor: an NPC's, the camera's)
    CHECK(NP::ForNode(kIdx, false, 2, 0, true, -1, 0) == D::leave);    // (a node that names another controller)
    // (no window; a drop: not routed, her Link still held)
    CHECK(NP::ForNode(kIdx, false, 0, 0, true, -1, -1) == D::leave);
    CHECK(NP::ForNode(kIdx, true, 0, 0, false, -1, -1) == D::leave);
    CHECK(NP::ForNode(kIdx, true, 0, 0, false, -1, 1) == D::leave);
    CHECK(NP::ForNode(kIdx, false, 0, 1, false, -1, 1) == D::zero);
}

TEST_CASE("qs nopause: getController, the UI's reads during her carousel") {
    const auto has = [](std::uint32_t i) { return i <= 1; };
    CHECK(NP::ForControllerGet(false, 0, 1, has) == std::optional<std::uint32_t>(1));
    CHECK_FALSE(NP::ForControllerGet(true, 0, 1, has).has_value());   // (a Player's own read)
    CHECK_FALSE(NP::ForControllerGet(false, 4, 1, has).has_value());
    CHECK_FALSE(NP::ForControllerGet(false, 0, -1, has).has_value());
    CHECK_FALSE(NP::ForControllerGet(false, 0, 0, has).has_value());
    CHECK_FALSE(NP::ForControllerGet(false, 0, 2, has).has_value());  // (the game has no such controller)
    CHECK(NP::ForControllerGet(false, 0, 2, nullptr) == std::optional<std::uint32_t>(2));
}

TEST_CASE("qs nopause: the Link sites of the opener take the idle controller") {
    CHECK(NP::ForLinkSite(1, 1, 0x5000) == std::optional<std::uint64_t>(0x5000));
    CHECK(NP::ForLinkSite(0, 0, 0x5000) == std::optional<std::uint64_t>(0x5000));
    CHECK_FALSE(NP::ForLinkSite(0, 1, 0x5000).has_value());   // (player 1 moves under her carousel)
    CHECK_FALSE(NP::ForLinkSite(1, 0, 0x5000).has_value());   // (player 2 moves under his)
    CHECK_FALSE(NP::ForLinkSite(-1, 0, 0x5000).has_value());
    CHECK_FALSE(NP::ForLinkSite(1, 1, 0).has_value());        // (no idle controller: left as it is)
    CHECK_FALSE(NP::ForLinkSite(1, -1, 0x5000).has_value());
}

TEST_CASE("qs nopause: the idle controller, from the top, unused and with no pad") {
    std::map<std::uint64_t, std::uint8_t> connected{{0x100, 1}, {0x200, 1}, {0x300, 0}, {0x400, 0}};
    const auto slot = [](std::uint32_t i) -> std::uint64_t { return 0x100 * (i + 1); };
    const auto con = [&](std::uint64_t c) -> std::optional<std::uint8_t> {
        const auto it = connected.find(c);
        if (it == connected.end()) return std::nullopt;
        return it->second;
    };
    CHECK(NP::IdleController({true, true, false, false}, slot, con) == 0x400);
    CHECK(NP::IdleController({true, true, false, true}, slot, con) == 0x300);
    connected[0x300] = 1;
    CHECK(NP::IdleController({true, true, false, true}, slot, con) == 0);
    CHECK(NP::IdleController({true, false, false, false}, [](std::uint32_t) -> std::uint64_t { return 0; }, con) == 0);
}

TEST_CASE("qs nopause: controller 0's word: player 1's own, her L or R only while armed, none in a drop") {
    const std::uint64_t own = 0x1ull | NP::kL | (0xfull << 16);           // (player 1: A, L, the d-pad)
    const std::uint64_t filtered = 0x1ull | (0xfull << 16) | NP::kR;      // (the quick swap's: player 1's minus L / R, her R)
    NP::PadIn p;
    p.own = own, p.filtered = filtered, p.route_seat = 1, p.keep_open = true;
    NP::PadOut o = NP::ForPad(p);
    CHECK(o.word == (0x1ull | (0xfull << 16) | NP::kR));   // (review B1: the game's open trigger)
    CHECK(o.own_stick);
    p.keep_open = false;   // (up)
    CHECK(NP::ForPad(p).word == (0x1ull | (0xfull << 16)));
    p.route_seat = -1;     // (nothing routed: the quick swap's own word)
    o = NP::ForPad(p);
    CHECK(o.word == filtered);
    CHECK_FALSE(o.own_stick);
    // (a drop of her carousel: player 1's own pad, no L or R from anybody, until she lets go)
    p.drop_seat = 1, p.keep_open = true, p.owner_holds_open = true;
    o = NP::ForPad(p);
    CHECK(o.word == (0x1ull | (0xfull << 16)));
    CHECK(o.own_stick);
    CHECK_FALSE(o.clear_drop);
    p.drop_done = true;
    CHECK_FALSE(NP::ForPad(p).clear_drop);   // (still held: the game would take it for a new press)
    p.owner_holds_open = false;
    o = NP::ForPad(p);
    CHECK(o.clear_drop);
    CHECK((o.word & NP::kOpen) == 0);
    // (a drop of player 1's own carousel: her word, without L or R)
    NP::PadIn q;
    q.own = own, q.filtered = own, q.drop_seat = 0, q.owner_holds_open = true;
    o = NP::ForPad(q);
    CHECK(o.word == (0x1ull | (0xfull << 16)));
    CHECK_FALSE(o.own_stick);
}

TEST_CASE("qs nopause: what is a menu while a carousel of ours is up") {
    CHECK(NP::MenuNow(true, false, false));    // (no carousel: as before)
    CHECK_FALSE(NP::MenuNow(true, true, false));   // (its own backdrop only)
    CHECK(NP::MenuNow(true, true, true));      // (a pause or a fade too)
    CHECK_FALSE(NP::MenuNow(false, true, true));
}

TEST_CASE("qs nopause: hazards: the opener's Link gone or hit, a Link down, the walker's hit is play") {
    NP::Hazards h;
    CHECK(h.Step(true, true, 0xa000, 12, 16) == nullptr);   // (the press: as it is now)
    CHECK(h.Step(true, false, 0xa000, 12, 16) == nullptr);
    CHECK(h.Step(true, false, 0xa000, 12, 12) == nullptr);   // (the walker was hit: play)
    CHECK(h.Step(true, false, 0xa000, 16, 12) == nullptr);   // (a heart picked up)
    const char* hit = h.Step(true, false, 0xa000, 14, 12);
    REQUIRE(hit != nullptr);
    CHECK(std::string(hit) == "the opener's Link was hit");
    NP::Hazards g;
    g.Step(true, true, 0xa000, 12, 16);
    REQUIRE(g.Step(true, false, 0, std::nullopt, 16) != nullptr);   // (deleted: a scene change)
    NP::Hazards n;
    n.Step(true, true, 0xa000, 12, 16);
    REQUIRE(n.Step(true, false, 0xb000, 12, 16) != nullptr);   // (a new Player)
    NP::Hazards d;
    d.Step(true, true, 0xa000, 12, 4);
    const char* down = d.Step(true, false, 0xa000, 12, 0);
    REQUIRE(down != nullptr);
    CHECK(std::string(down) == "a Link is down");
    // (not watched: nothing, and the next watch starts afresh)
    CHECK(d.Step(false, false, 0xa000, 12, 0) == nullptr);
    CHECK(d.Step(true, false, 0xc000, 8, 16) == nullptr);
    // (hearts not readable: only the actor is watched)
    NP::Hazards u;
    u.Step(true, true, 0xa000, std::nullopt, std::nullopt);
    CHECK(u.Step(true, false, 0xa000, std::nullopt, std::nullopt) == nullptr);
    CHECK(u.Step(true, false, 0xa000, 10, std::nullopt) == nullptr);
    CHECK(u.Step(true, false, 0xa000, 9, std::nullopt) != nullptr);
}

TEST_CASE("qs nopause: the tally of redirected getController callers, for the log") {
    NP::Callers c;
    CHECK(c.Text().empty());
    c.Note(0x28823e4), c.Note(0x28823e4), c.Note(0x17bd74);
    CHECK(c.Text() == "+0x28823e4 2 (UI), +0x17bd74 1");
    for (std::uint64_t i = 0; i < 6; i++) c.Note(0x100000 + 4 * i);
    CHECK(c.Text().find("other 2") != std::string::npos);
    c.Clear();
    CHECK(c.Text().empty());
}

namespace {
// The quick swap's Session and controller 0's word, beside the no-pause window, frame by frame (player 2's carousel).
struct Flow {
    QS::Session s;
    NP::Live live{NP::Switches{}};
    NP::Hazards hz;
    std::uint32_t frame = 0;
    std::int64_t now_ms = 10000;
    std::int32_t p2_life = 12, p1_life = 12;
    std::uint64_t p2_actor = 0xa000;
    bool local = true;
    NP::Out last;
    QS::SessionOut so;
    NP::Out Step(bool p2_holds, bool flag, bool can_start, bool stop = false, bool pause_press = false) {
        frame++, now_ms += 16;
        QS::SessionIn in;
        in.can_start = can_start;
        in.holds[1] = p2_holds;
        in.may[0] = in.may[1] = true;
        in.world_stopped = flag;   // (no-pause: the game's Sequence_IsPause, the world not stopped)
        in.backdrop = true;
        in.stop = stop || !local;
        so = s.Step(in);
        NP::In ni;
        ni.local = local, ni.active = s.Active(), ni.owner = s.Owner(), ni.started = so.started, ni.opened = so.opened;
        ni.shown = s.Now() == QS::Phase::open || s.Closing();
        ni.stop = stop, ni.pause_press = pause_press, ni.flag = flag && local;
        const bool watch = local && ni.owner >= 0 && (live.Last().live || ni.started);
        ni.hazard = hz.Step(watch, ni.started, watch ? p2_actor : 0, p2_life, p1_life);
        last = local ? live.Frame(ni) : live.Frame(NP::In{});
        return last;
    }
    // Controller 0 as the game gets it: player 1 presses A and walks; player 2 holds R (or not).
    std::uint64_t Word(bool p2_holds) {
        QS::Snapshot snap;
        snap.on = local, snap.owner = s.Owner(), snap.ready = s.Active(), snap.lock = s.Lock(), snap.closing = s.Closing();
        QS::ExtraPads extra{};
        extra[0].there = true, extra[0].buttons = 0x4ull | (p2_holds ? QS::kR : 0);   // (her X)
        std::int32_t stick[4] = {0, 32000, 0, 0};
        const std::uint64_t p1 = 0x1ull;
        const std::uint64_t filtered = QS::Filter(QS::Switches{}, snap, p1, stick, extra, nullptr);
        return live.Pad(p1, filtered, [&](int seat) { return seat == 1 && p2_holds; }).word;
    }
    NP::Gate Gate() const { return live.GateNow(now_ms); }
};
}  // namespace

TEST_CASE("qs nopause: her press reaches the game while armed (B1), player 1 walks, her pause is let go once") {
    Flow f;
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 0), E(NP::kPreGamePause, 0)}).empty());   // (shut: the base)
    const NP::Out a = f.Step(true, false, true);   // (her press)
    CHECK(f.so.started);
    CHECK(a.route_seat == 1);
    CHECK(a.keep_open);
    CHECK(f.Word(true) == (0x1ull | QS::kR));   // (player 1's A, her R: the game opens her carousel)
    const NP::Out b = f.Step(true, true, false);   // (the game opened it: its pause flag)
    CHECK(f.so.opened);
    CHECK(f.s.Lock());
    CHECK(b.hold_seat == 1);
    CHECK_FALSE(b.keep_open);
    CHECK(f.Word(true) == 0x1ull);   // (player 1's own word: no R, not her X; player 1 walks)
    const auto rel = f.live.Plan(f.Gate(), {E(NP::kGamePause, 1), E(NP::kPreGamePause, 1)});
    CHECK(rel.size() == 2);
    for (int i = 0; i < 60; i++) f.Step(true, true, false);   // (she picks: still open, the world running)
    CHECK(f.s.Lock());
    // (a chest's pause a second later: not let go)
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1), E(NP::kPreGamePause, 0)}).empty());
    const NP::Out c = f.Step(false, false, false);   // (she let go, the game closes it)
    CHECK(f.so.closed);
    CHECK(c.route_seat == 1);   // (her graph still reads her pad while it closes)
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 0), E(NP::kPostGamePause, 1)}).size() == 1);   // (its PostGamePause)
    for (int i = 0; i < 25 && f.s.Active(); i++) f.Step(false, false, true);
    CHECK_FALSE(f.s.Active());
    CHECK(f.last.window);   // (the grace)
    CHECK_FALSE(f.last.may_main);
}

TEST_CASE("qs nopause: plus right after her carousel closed (in the grace): the pause screen's pause stays") {
    Flow f;
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 0), E(NP::kPostGamePause, 0)});
    f.Step(true, false, true);
    f.Step(true, true, false);
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)});
    f.Step(false, false, false);
    for (int i = 0; i < 25 && f.s.Active(); i++) f.Step(false, false, true);
    REQUIRE(f.last.window);
    // (player 1 presses plus: the pad thread saw it first; the game asks for its pauses before the calc step's stop)
    f.live.NoteMenu(true, f.now_ms);
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1), E(NP::kPostGamePause, 1)}).empty());
    f.live.NoteMenu(false, f.now_ms + 100);
    f.now_ms += 200;
    CHECK(f.live.PressedRecently(f.now_ms));
    const NP::Out o = f.Step(false, true, false, true, true);   // (the calc step: the press is a stop)
    CHECK_FALSE(o.window);
    CHECK(o.dropped == nullptr);
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1), E(NP::kPostGamePause, 1)}).empty());
    CHECK(f.live.TheReleaser().HeldBack() >= 1);
}

TEST_CASE("qs nopause: plus while her carousel is up: nothing let go, the session ends, the next one works") {
    Flow f;
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 0)});
    f.Step(true, false, true);
    f.Step(true, true, false);
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)}).size() == 1);   // (the carousel's)
    f.live.NoteMenu(true, f.now_ms);   // (player 1's plus, the pad thread)
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)}).empty());   // (the pause screen's)
    const NP::Out o = f.Step(true, true, false, true, true);
    CHECK(f.so.ended);
    CHECK_FALSE(o.window);
    CHECK(o.dropped == nullptr);
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)}).empty());
    // (the pause closed, plus let go long ago; she presses again)
    f.live.NoteMenu(false, f.now_ms);
    f.now_ms += 2000;
    f.Step(false, false, true);
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 0)});
    const NP::Out a = f.Step(true, false, true);
    CHECK(a.window);
    CHECK(a.keep_open);
    f.Step(true, true, false);
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)}).size() == 1);
}

TEST_CASE("qs nopause: her Link hit under her carousel: dropped, her R withheld until she lets go, then all as before") {
    Flow f;
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 0), E(NP::kPostGamePause, 0)});
    f.Step(true, false, true);
    f.Step(true, true, false);
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)});
    for (int i = 0; i < 10; i++) f.Step(true, true, false);
    f.p2_life = 8;   // (the bomb)
    const NP::Out o = f.Step(true, true, false);
    REQUIRE(o.dropped != nullptr);
    CHECK(std::string(o.dropped) == "the opener's Link was hit");
    CHECK(o.drop_seat == 1);
    CHECK(o.route_seat == -1);
    CHECK(o.hold_seat == 1);
    CHECK(f.live.DropSeat() == 1);
    CHECK(f.Word(true) == 0x1ull);   // (no R anywhere the carousel reads: it closes)
    CHECK(f.live.Busy());
    // (the close's PostGamePause, the world running on: let go; no Pre/GamePause)
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)}).empty());
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1), E(NP::kPostGamePause, 1)}).size() == 1);
    // (the game closed it: the flag down; she still holds R)
    for (int i = 0; i < 30 && f.s.Active(); i++) f.Step(true, false, false);
    CHECK_FALSE(f.s.Active());
    NP::Out end = f.Step(true, false, true);
    for (int i = 0; i < 4 && !end.drop_ended && f.live.Busy(); i++) end = f.Step(true, false, true);
    CHECK_FALSE(f.live.Busy());
    CHECK(f.live.DropSeat() == 1);   // (the latch: she still holds R)
    CHECK(f.Word(true) == 0x1ull);
    CHECK_FALSE(f.so.started);       // (a held button is no new press)
    CHECK(f.Word(false) == 0x1ull);  // (she let go: the latch goes)
    CHECK(f.live.DropSeat() == -1);
    // (the next quick swap)
    f.Step(false, false, true);
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 0)});
    const NP::Out a = f.Step(true, false, true);
    CHECK(a.window);
    CHECK(f.Word(true) == (0x1ull | QS::kR));
    f.Step(true, true, false);
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)}).size() == 1);
}

TEST_CASE("qs nopause: a load (a door) under her carousel: dropped, the latch outlasts it, then the next swap") {
    Flow f;
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 0)});
    f.Step(true, false, true);
    f.Step(true, true, false);
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 1)});
    f.local = false;   // (player 1 walked through the door)
    const NP::Out o = f.Step(true, false, false);
    REQUIRE(o.dropped != nullptr);
    CHECK(o.drop_seat == 1);
    CHECK_FALSE(o.window);
    CHECK_FALSE(f.live.Local());
    CHECK(f.live.Plan(f.Gate(), {E(NP::kGamePause, 2)}).empty());   // (the load's own: the game's)
    for (int i = 0; i < 200 && f.live.Busy(); i++) f.Step(true, false, false);
    CHECK_FALSE(f.live.Busy());
    CHECK(f.last.drop_ended);
    CHECK_FALSE(f.last.drop_closed);
    CHECK(f.live.DropSeat() == 1);
    f.local = true;   // (the new scene; she still holds R)
    f.Step(true, false, true);
    CHECK(f.Word(true) == 0x1ull);
    CHECK(f.Word(false) == 0x1ull);
    CHECK(f.live.DropSeat() == -1);
    f.Step(false, false, true);
    f.live.Plan(f.Gate(), {E(NP::kGamePause, 0)});
    const NP::Out a = f.Step(true, false, true);
    CHECK(a.window);
    CHECK(a.keep_open);
}

TEST_CASE("qs nopause: Live publishes for the other threads") {
    NP::Live live{NP::Switches{}};
    CHECK(live.RouteSeat() == -1);
    CHECK(live.HoldSeat() == -1);
    CHECK(live.DropSeat() == -1);
    CHECK_FALSE(live.HideBlur());
    CHECK_FALSE(live.Local());
    live.Frame(Armed(1, true));
    CHECK(live.Local());
    CHECK(live.RouteSeat() == 1);
    CHECK(live.HoldSeat() == -1);
    live.Frame(Shown(1, true));
    CHECK(live.HoldSeat() == 1);
    CHECK(live.HideBlur());
    CHECK(live.WindowOn());
    CHECK(live.CarouselTime());
    CHECK(live.Busy());
    const NP::Gate g = live.GateNow(5000);
    CHECK(g.window);
    CHECK(g.may_main);
    CHECK(g.may_post);
    CHECK(g.epoch == 1);
    CHECK(g.serial == 1);
    CHECK(g.now_ms == 5000);
    CHECK_FALSE(g.menu_held);
    live.NoteMenu(true, 5100);
    CHECK(live.GateNow(5100).menu_held);
    CHECK(live.GateNow(5100).press_ms == 5100);
    live.NoteMenu(true, 5200);   // (still held: the press stays the first frame's)
    CHECK(live.GateNow(5200).press_ms == 5100);
    live.NoteMenu(false, 5300);
    CHECK(live.PressedRecently(5100 + NP::kPressBlockMs - 1));
    CHECK_FALSE(live.PressedRecently(5100 + NP::kPressBlockMs));
    live.NotePress(9000);
    CHECK(live.PressedRecently(9000));
    live.SetUp(true), live.SetP1(0x4400), live.SetIdle(0x5500), live.SetMainBase(kMain);
    CHECK(live.Up());
    CHECK(live.P1() == 0x4400);
    CHECK(live.Idle() == 0x5500);
    CHECK(live.MainBase() == kMain);
    NP::In stop = Shown(1);
    stop.stop = true, stop.pause_press = true;
    live.Frame(stop);
    CHECK(live.RouteSeat() == -1);
    CHECK_FALSE(live.WindowOn());
    CHECK_FALSE(live.GateNow(9100).window);
    CHECK_FALSE(live.Busy());
}

TEST_CASE("qs nopause: the old way under her carousel (route off) is the quick swap's own filter") {
    // (QS::Filter in lock mode gives controller 0 her carousel buttons; with routing on, ForPad gives it back to player 1)
    QS::Switches sw;
    QS::Snapshot snap;
    snap.on = true, snap.owner = 1, snap.ready = true, snap.lock = true;
    QS::ExtraPads extra{};
    extra[0].there = true, extra[0].buttons = 0x1ull | QS::kL, extra[0].stick[0] = 900;
    std::int32_t stick[4] = {-500, 0, 0, 0};
    const std::uint64_t p1 = 0x2ull | (0x1ull << 16);
    const std::uint64_t filtered = QS::Filter(sw, snap, p1, stick, extra, nullptr);
    CHECK((filtered & 0x1ull) != 0);   // (her A in controller 0: the old way)
    CHECK(stick[0] == 900);
    NP::PadIn p;
    p.own = p1, p.filtered = filtered, p.route_seat = 1;
    const NP::PadOut o = NP::ForPad(p);
    CHECK(o.word == p1);   // (routed and up: player 1's own word)
    CHECK(o.own_stick);
    p.route_seat = -1;
    CHECK(NP::ForPad(p).word == filtered);   // (_ROUTE=0: as before)
}
