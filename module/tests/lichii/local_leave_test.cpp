// Tests for split screen's bridge from a scene change's event to its load (lichii/hook/coop_local_leave.h, ledger
// B080) and its place in the moments' rule set (coop_local_moments.h). Pure logic: no game. Credit: ChaoticSPARTAN1.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_away.h"
#include "coop_local_leave.h"
#include "coop_local_moments.h"
#include "coop_local_signals.h"
#include "coop_local_split.h"

using CoopLocalLeave::Bridge;
using CoopLocalLeave::FadeWatch;
using CoopLocalMoments::Why;
using Edge = CoopLocalLeave::Bridge::Edge;
using Phase = CoopLocalLeave::Bridge::Phase;

namespace {

CoopLocalLeave::Switches LeaveEnv(const std::map<std::string, std::string>& env) {
    return CoopLocalLeave::Switches::FromEnv([&](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    });
}

Bridge::In On(std::uint64_t fades, bool event, bool loading = false) {
    Bridge::In in;
    in.on = true;
    in.fades = fades;
    in.event = event;
    in.loading = loading;
    return in;
}

// One calc frame of a two-player game for the moments' Watch.
CoopLocalMoments::In Frame(bool event, std::uint64_t fades, bool menu = false) {
    CoopLocalMoments::In in;
    in.views = true;
    in.game = true;
    in.scene = "HyruleField_Adult";
    in.first = std::array<float, 3>{10.0f, 0.0f, 20.0f};
    in.event = event;
    in.fades = fades;
    in.menu = menu;
    return in;
}

// The scene change of Coop-v3/rounds/tc1/tlog.txt 09:12:14.913 to 09:12:16.130, in calc frames (about 20 ms each):
// the event for 52 frames, the loading fade set up, the event for 5 more, 3 frames of nothing, the load flag for 2,
// then no Link to read. `as_before`: the fade is fed as a menu canvas for 3 frames (MenuWatch), and not counted.
std::vector<Why> SceneChange(CoopLocalMoments::Watch& w, bool as_before, std::vector<bool>* hide = nullptr) {
    std::vector<Why> said;
    const auto step = [&](const CoopLocalMoments::In& in) {
        const CoopLocalMoments::Out o = w.Step(in);
        if (said.empty() || said.back() != o.why) said.push_back(o.why);
        if (hide != nullptr) hide->push_back(o.leave_hide);
    };
    for (int i = 0; i < 3; i++) step(Frame(false, 0));
    for (int i = 0; i < 52; i++) step(Frame(true, 0));
    const std::uint64_t fades = as_before ? 0 : 1;
    for (int i = 0; i < 5; i++) step(Frame(true, fades, as_before && i < 3));
    for (int i = 0; i < 3; i++) step(Frame(false, fades));
    for (int i = 0; i < 2; i++) {
        CoopLocalMoments::In in = Frame(false, fades);
        in.loading = true;
        step(in);
    }
    for (int i = 0; i < 4; i++) {
        CoopLocalMoments::In in = Frame(false, fades);
        in.game = false, in.scene = {}, in.first.reset();
        step(in);
    }
    return said;
}

}  // namespace

TEST_CASE("local leave: the switches are on unless set to 0, the master switch turns every part off") {
    const CoopLocalLeave::Switches d = LeaveEnv({});
    CHECK(d.fade);
    CHECK(d.bridge);
    CHECK(d.hide);
    CHECK(d.probe);
    CHECK(d.frames == CoopLocalLeave::kFrames);
    CHECK_FALSE(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FADE", "0"}}).fade);
    CHECK(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FADE", "0"}}).bridge);
    CHECK(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FADE", "1"}}).fade);
    CHECK(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FADE", ""}}).fade);
    const CoopLocalLeave::Switches nb = LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_BRIDGE", "0"}});
    CHECK_FALSE(nb.bridge);
    CHECK_FALSE(nb.hide);   // (the hide follows the bridge)
    CHECK(nb.fade);
    const CoopLocalLeave::Switches nh = LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_HIDE", "0"}});
    CHECK(nh.bridge);
    CHECK_FALSE(nh.hide);
    CHECK_FALSE(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_PROBE", "0"}}).probe);
    const CoopLocalLeave::Switches off = LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE", "0"}});
    CHECK_FALSE(off.fade);
    CHECK_FALSE(off.bridge);
    CHECK_FALSE(off.hide);
    // The moments' switches carry them, read from the same environment.
    const CoopLocalMoments::Switches m = CoopLocalMoments::Switches::FromEnv([](const char* n) -> const char* {
        return std::string(n) == "LICHII_COOP_LOCAL_LEAVE_BRIDGE" ? "0" : nullptr;
    });
    CHECK_FALSE(m.leave.bridge);
    CHECK(m.leave.fade);
    CHECK(CoopLocalMoments::Switches{}.leave.bridge);
}

TEST_CASE("local leave: the longest bridge is 1 to 600 frames, anything else keeps 60") {
    CHECK(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FRAMES", "1"}}).frames == 1);
    CHECK(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FRAMES", "600"}}).frames == 600);
    CHECK(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FRAMES", "25"}}).frames == 25);
    for (const char* bad : {"0", "601", "-3", "12x", "x", "", " "})
        CHECK(LeaveEnv({{"LICHII_COOP_LOCAL_LEAVE_FRAMES", bad}}).frames == 60);
}

TEST_CASE("local leave: the four keep-whole screens are the split's own, and only the loading fade is counted") {
    CHECK(CoopLocalLeave::kQuickSwapBackdrop == CoopLocalSplit::kKeepCanvases[0]);
    CHECK(CoopLocalLeave::kCommonScreen == CoopLocalSplit::kKeepCanvases[1]);
    CHECK(CoopLocalLeave::kEventFadeScreen == CoopLocalSplit::kKeepCanvases[2]);
    CHECK(CoopLocalLeave::kLoadingFadeScreen == CoopLocalSplit::kKeepCanvases[3]);
    CHECK(CoopLocalLeave::kLoadingFadeScreen == 0x84c07b30);   // (tc1's log: "keep-whole 1, last vtable 0x84c07b30")
    for (const std::uint64_t v : CoopLocalSplit::kKeepCanvases)
        CHECK(std::string(CoopLocalLeave::KeepName(v)) != "not a keep-whole screen");
    CHECK(std::string(CoopLocalLeave::KeepName(0x84c07ec8)) == "not a keep-whole screen");   // (Location_00)
    CHECK(std::string(CoopLocalLeave::KeepName(CoopLocalLeave::kLoadingFadeScreen)) == "the loading fade");
    FadeWatch w;
    CHECK(w.Count() == 0);
    w.Canvas(CoopLocalLeave::kQuickSwapBackdrop);
    w.Canvas(CoopLocalLeave::kCommonScreen);
    w.Canvas(CoopLocalLeave::kEventFadeScreen);
    w.Canvas(0);
    CHECK(w.Count() == 0);
    w.Canvas(CoopLocalLeave::kLoadingFadeScreen);
    CHECK(w.Count() == 1);
    w.Canvas(CoopLocalLeave::kLoadingFadeScreen);
    CHECK(w.Count() == 2);
}

TEST_CASE("local leave: the loading fade is no menu canvas while a split is wanted, every other screen still is") {
    const CoopLocalLeave::Switches on;
    CHECK_FALSE(CoopLocalLeave::CountsAsMenu(on, true, CoopLocalLeave::kLoadingFadeScreen));
    CHECK(CoopLocalLeave::CountsAsMenu(on, true, CoopLocalLeave::kCommonScreen));
    CHECK(CoopLocalLeave::CountsAsMenu(on, true, CoopLocalLeave::kQuickSwapBackdrop));
    CHECK(CoopLocalLeave::CountsAsMenu(on, true, CoopLocalLeave::kEventFadeScreen));
    // No split wanted (single player, the plain co-op launch): as before.
    CHECK(CoopLocalLeave::CountsAsMenu(on, false, CoopLocalLeave::kLoadingFadeScreen));
    // The switch off: as before.
    CoopLocalLeave::Switches off;
    off.fade = false;
    CHECK(CoopLocalLeave::CountsAsMenu(off, true, CoopLocalLeave::kLoadingFadeScreen));
}

TEST_CASE("local leave menus: the menu watch never hears of the loading fade while a split is wanted") {
    CoopLocalLeave::Menus<CoopLocalSplit::MenuWatch> m;
    m.Live(true);
    m.Canvas(CoopLocalLeave::kLoadingFadeScreen, 100);
    CHECK_FALSE(m.Open(100));
    CHECK_FALSE(m.Open(101));
    CHECK(m.Fades() == 1);
    CHECK(m.Keeps() == 1);
    CHECK(m.KeepLast() == CoopLocalLeave::kLoadingFadeScreen);
    m.Canvas(CoopLocalLeave::kCommonScreen, 200);   // (the pause screen's backdrop: a menu for this frame and two more)
    CHECK(m.Open(200));
    CHECK(m.Open(202));
    CHECK_FALSE(m.Open(203));
    CHECK(m.Fades() == 1);
    CHECK(m.Keeps() == 2);
    CHECK(m.KeepLast() == CoopLocalLeave::kCommonScreen);
    m.Canvas(0x84c07ec8, 300);   // (Location_00: a HUD screen)
    CHECK_FALSE(m.Open(300));
    CHECK(m.Keeps() == 2);
    // The same watch as CoopLocalSplit::MenuWatch for every other screen.
    for (const std::uint64_t v : {CoopLocalLeave::kQuickSwapBackdrop, CoopLocalLeave::kCommonScreen, CoopLocalLeave::kEventFadeScreen}) {
        CoopLocalSplit::MenuWatch plain;
        CoopLocalLeave::Menus<CoopLocalSplit::MenuWatch> w;
        w.Live(true);
        w.Canvas(v, 500), plain.Canvas(v, 500);
        for (std::uint64_t f = 499; f < 505; f++) CHECK(w.Open(f) == plain.Open(f));
    }
    // No split wanted (single player, the plain co-op launch): the loading fade is a menu canvas, as before.
    m.Live(false);
    m.Canvas(CoopLocalLeave::kLoadingFadeScreen, 400);
    CHECK(m.Open(400));
    CHECK(m.Open(402));
    CHECK(m.Fades() == 2);
    // The switch off: as before, and still counted (the bridge has its own switch).
    CoopLocalLeave::Switches off;
    off.fade = false;
    CoopLocalLeave::Menus<CoopLocalSplit::MenuWatch> o(off);
    o.Live(true);
    o.Canvas(CoopLocalLeave::kLoadingFadeScreen, 10);
    CHECK(o.Open(10));
    CHECK(o.Fades() == 1);
}

TEST_CASE("local leave bridge: nothing without the loading fade, whatever the events do") {
    Bridge b;
    for (int i = 0; i < 200; i++) {
        const Bridge::Out o = b.Step(On(0, i % 50 < 30, i % 70 == 69));
        CHECK(o == Bridge::Out{});
    }
    CHECK(b.Now() == Phase::idle);
}

TEST_CASE("local leave bridge: a scene change, the event goes on after the fade, then 3 frames to the load are kept whole") {
    Bridge b;
    for (int i = 0; i < 52; i++) CHECK(b.Step(On(0, true)) == Bridge::Out{});
    Bridge::Out o = b.Step(On(1, true));   // the fade is set up while the event plays
    CHECK(o.edge == Edge::began);
    CHECK_FALSE(o.leaving);   // (the event keeps the picture whole, under its own name)
    CHECK(o.hide);
    CHECK(b.Now() == Phase::armed);
    for (int i = 0; i < 4; i++) {
        o = b.Step(On(1, true));
        CHECK(o.edge == Edge::none);
        CHECK_FALSE(o.leaving);
        CHECK(o.hide);
    }
    for (int i = 1; i <= 3; i++) {   // the event's flag is down, the load flag not up yet
        o = b.Step(On(1, false));
        CHECK(o.leaving);
        CHECK(o.hide);
        CHECK(o.gap == i);
        CHECK(o.edge == Edge::none);
    }
    o = b.Step(On(1, false, true));   // the load begins
    CHECK(o.edge == Edge::load);
    CHECK(o.gap == 3);
    CHECK(o.armed == 8);
    CHECK_FALSE(o.leaving);   // (the load says whole itself)
    CHECK(o.hide);
    CHECK(b.Now() == Phase::loading);
    for (int i = 0; i < 100; i++) {
        o = b.Step(On(1, false, true));
        CHECK(o.hide);
        CHECK_FALSE(o.leaving);
        CHECK(o.edge == Edge::none);
    }
    o = b.Step(On(1, false, false));   // player 1 stands in the new scene
    CHECK(o.edge == Edge::arrived);
    CHECK_FALSE(o.hide);
    CHECK(b.Now() == Phase::idle);
    CHECK(b.Step(On(1, false)) == Bridge::Out{});   // (the same count: nothing starts again)
}

TEST_CASE("local leave bridge: with no event playing, the fade itself starts the whole picture") {
    Bridge b;
    const Bridge::Out o = b.Step(On(1, false));
    CHECK(o.edge == Edge::began);
    CHECK(o.leaving);
    CHECK(o.gap == 1);
    CHECK(b.Step(On(1, false, true)).edge == Edge::load);
}

TEST_CASE("local leave bridge: a load that does not come ends it after the longest bridge, and a later fade starts anew") {
    CoopLocalLeave::Switches s;
    s.frames = 10;
    Bridge b(s);
    CHECK(b.Step(On(1, true)).edge == Edge::began);
    int whole = 0;
    Bridge::Out o;
    for (int i = 0; i < 10; i++) {
        o = b.Step(On(1, false));
        CHECK(o.leaving);
        CHECK(o.edge == Edge::none);
        whole++;
    }
    o = b.Step(On(1, false));
    CHECK(o.edge == Edge::timeout);
    CHECK_FALSE(o.leaving);
    CHECK_FALSE(o.hide);
    CHECK(whole == 10);
    CHECK(b.Now() == Phase::idle);
    CHECK(b.Step(On(1, false)) == Bridge::Out{});
    o = b.Step(On(2, false));
    CHECK(o.edge == Edge::began);
    CHECK(o.leaving);
}

TEST_CASE("local leave bridge: an event that comes back resets the gap, and a very long event forgets the fade") {
    CoopLocalLeave::Switches s;
    s.frames = 5;
    Bridge b(s);
    b.Step(On(1, true));
    for (int round = 0; round < 6; round++) {
        for (int i = 0; i < 4; i++) CHECK(b.Step(On(1, false)).leaving);
        const Bridge::Out o = b.Step(On(1, true));
        CHECK_FALSE(o.leaving);
        CHECK(o.gap == 0);
        CHECK(b.Now() == Phase::armed);
    }
    Bridge long_event;
    long_event.Step(On(1, true));
    Bridge::Out o;
    for (int i = 1; i < CoopLocalLeave::kArmedMost; i++) {
        o = long_event.Step(On(1, true));
        CHECK(o.edge == Edge::none);
    }
    o = long_event.Step(On(1, true));
    CHECK(o.edge == Edge::expired);
    CHECK_FALSE(o.hide);
    CHECK(long_event.Now() == Phase::idle);
    CHECK_FALSE(long_event.Step(On(1, false)).leaving);   // (the event's end is a plain end now)
}

TEST_CASE("local leave bridge: a fade during a load or while no split is wanted starts nothing, then or later") {
    Bridge b;
    CHECK(b.Step(On(1, false, true)) == Bridge::Out{});   // set up while loading (the title, a file's load)
    CHECK(b.Step(On(1, false, false)) == Bridge::Out{});
    Bridge::In off = On(2, true);
    off.on = false;
    CHECK(b.Step(off) == Bridge::Out{});   // no split wanted: counted as seen
    CHECK(b.Step(On(2, false)) == Bridge::Out{});
    // The split is turned off inside a bridge: dropped.
    CHECK(b.Step(On(3, true)).edge == Edge::began);
    off.fades = 3;
    const Bridge::Out o = b.Step(off);
    CHECK(o.edge == Edge::off);
    CHECK_FALSE(o.hide);
    CHECK(b.Now() == Phase::idle);
    CHECK(b.Step(off) == Bridge::Out{});
}

TEST_CASE("local leave bridge: each off-switch takes its own part away") {
    CoopLocalLeave::Switches no_hide;
    no_hide.hide = false;
    Bridge a(no_hide);
    CHECK_FALSE(a.Step(On(1, true)).hide);
    Bridge::Out o = a.Step(On(1, false));
    CHECK(o.leaving);
    CHECK_FALSE(o.hide);
    CoopLocalLeave::Switches no_bridge;
    no_bridge.bridge = false;
    Bridge b(no_bridge);
    CHECK(b.Step(On(1, true)) == Bridge::Out{});
    CHECK(b.Step(On(1, false)) == Bridge::Out{});
    CHECK(b.Step(On(1, false, true)) == Bridge::Out{});
}

TEST_CASE("local leave moments: a scene change is one whole picture, event then bridge then load (tc1's frames)") {
    CoopLocalMoments::Watch w;
    std::vector<bool> hide;
    const std::vector<Why> said = SceneChange(w, false, &hide);
    CHECK(said == std::vector<Why>{Why::split, Why::event, Why::leaving, Why::load, Why::no_link});
    // Hidden from the fade's frame (3 + 52 frames in) to the end of the replay (still loading).
    REQUIRE(hide.size() == 69);
    for (std::size_t i = 0; i < hide.size(); i++) CHECK(hide[i] == (i >= 55));
}

TEST_CASE("local leave moments: with the switches off the same frames flip as before, menu then split then load") {
    CoopLocalMoments::Switches s;
    s.leave.fade = s.leave.bridge = s.leave.hide = false;
    CoopLocalMoments::Watch w(s);
    std::vector<bool> hide;
    const std::vector<Why> said = SceneChange(w, true, &hide);
    CHECK(said == std::vector<Why>{Why::split, Why::event, Why::menu, Why::event, Why::split, Why::load, Why::no_link});
    for (const bool h : hide) CHECK_FALSE(h);
}

TEST_CASE("local leave moments: the bridge alone (the fade still a menu canvas) keeps the load's frames whole") {
    CoopLocalMoments::Switches s;
    s.leave.fade = false;
    CoopLocalMoments::Watch w(s);
    std::vector<Why> said;
    const auto step = [&](CoopLocalMoments::In in) {
        const CoopLocalMoments::Out o = w.Step(in);
        if (said.empty() || said.back() != o.why) said.push_back(o.why);
        return o;
    };
    for (int i = 0; i < 52; i++) step(Frame(true, 0));
    for (int i = 0; i < 5; i++) step(Frame(true, 1, i < 3));   // (counted, and fed as a menu canvas too)
    for (int i = 0; i < 3; i++) CHECK(step(Frame(false, 1)).whole);
    CoopLocalMoments::In in = Frame(false, 1);
    in.loading = true;
    step(in);
    CHECK(said == std::vector<Why>{Why::event, Why::menu, Why::event, Why::leaving, Why::load});
}

TEST_CASE("local leave moments: a talk or a chest ends with the split back at once, no fade and so no bridge") {
    CoopLocalMoments::Watch w;
    CHECK(w.Step(Frame(false, 0)).why == Why::split);
    for (int i = 0; i < 120; i++) CHECK(w.Step(Frame(true, 0)).why == Why::event);
    const CoopLocalMoments::Out o = w.Step(Frame(false, 0));
    CHECK(o.why == Why::split);
    CHECK_FALSE(o.whole);
    CHECK_FALSE(o.leave_hide);
}

TEST_CASE("local leave moments: a fade that no load follows gives the split back after the longest bridge, unsettled") {
    CoopLocalMoments::Switches s;
    s.leave.frames = 8;
    CoopLocalMoments::Watch w(s);
    w.Step(Frame(false, 0));
    for (int i = 0; i < 10; i++) w.Step(Frame(true, 1));
    for (int i = 0; i < 8; i++) {
        const CoopLocalMoments::Out o = w.Step(Frame(false, 1));
        CHECK(o.why == Why::leaving);
        CHECK(o.whole);
        CHECK(o.leave_hide);
    }
    const CoopLocalMoments::Out o = w.Step(Frame(false, 1));
    CHECK(o.why == Why::split);   // (no settle frames: nothing was loaded)
    CHECK_FALSE(o.leave_hide);
    CHECK(w.Leave().edge == Edge::timeout);
}

TEST_CASE("local leave moments: the hide lasts until player 1 stands in the new scene") {
    CoopLocalMoments::Switches s;
    s.settle = 5;
    CoopLocalMoments::Watch w(s);
    w.Step(Frame(false, 0));
    for (int i = 0; i < 10; i++) w.Step(Frame(true, 1));
    CHECK(w.Step(Frame(false, 1)).why == Why::leaving);
    CoopLocalMoments::In load = Frame(false, 1);
    load.loading = true;
    CHECK(w.Step(load).why == Why::load);
    CHECK(w.Leave().edge == Edge::load);
    CoopLocalMoments::In none = Frame(false, 1);
    none.game = false, none.scene = {}, none.first.reset();
    for (int i = 0; i < 30; i++) CHECK(w.Step(none).leave_hide);
    CoopLocalMoments::In there = Frame(false, 1);
    there.scene = "KokiriForest_Adult";
    CoopLocalMoments::Out o = w.Step(there);
    CHECK(o.scene_changed);
    CHECK(o.hold);
    CHECK(o.leave_hide);
    CHECK(o.why == Why::scene);
    for (int i = 0; i < 4; i++) CHECK(w.Step(there).leave_hide);
    o = w.Step(there);   // (settled: the hold and the hide end together)
    CHECK_FALSE(o.hold);
    CHECK_FALSE(o.leave_hide);
    CHECK(w.Leave().edge == Edge::arrived);
}

TEST_CASE("local leave moments: no split wanted, or the moments' loads switched off, and there is no bridge") {
    CoopLocalMoments::Watch one;
    CoopLocalMoments::In in = Frame(true, 1);
    in.views = false;
    CHECK_FALSE(one.Step(in).leave_hide);
    in.event = false;
    const CoopLocalMoments::Out o = one.Step(in);
    CHECK_FALSE(o.whole);
    CHECK_FALSE(o.leave_hide);
    CoopLocalMoments::Switches s;
    s.loads = false;
    CoopLocalMoments::Watch w(s);
    w.Step(Frame(true, 1));
    CHECK(w.Step(Frame(false, 1)).why == Why::split);
    CoopLocalMoments::Switches off;
    off.on = false;
    CoopLocalMoments::Watch old(off);
    old.Step(Frame(true, 1));
    CHECK(old.Step(Frame(false, 1)).why == Why::split);
}

TEST_CASE("local leave moments: the bridge reads as a load to the view manager, never as a menu") {
    CHECK(std::string(CoopLocalMoments::Text(Why::leaving)).find("scene change") != std::string::npos);
    CHECK(CoopLocalSignals::KindOf(Why::leaving) == CoopLocalSignals::Moment::Kind::load);
    CoopLocalSignals::Gatherer g;
    CoopLocalSignals::Frame f;
    f.local_on = f.p2_in_play = f.game = true;
    f.out_w = 1920, f.out_h = 1080;
    CoopLocalMoments::Out out;
    out.whole = true, out.why = Why::leaving;
    const CoopLocalSignals::Moment m = g.JudgeFrom(f, out);
    CHECK(m.whole);
    CHECK(m.why == Why::leaving);
    CHECK(m.kind == CoopLocalSignals::Moment::Kind::load);
}

TEST_CASE("local leave seat: a seat the event hid stays hidden over the bridge and comes back once, after it") {
    CHECK(CoopLocalLeave::HidesSeat(true, false, false));
    CHECK(CoopLocalLeave::HidesSeat(true, true, true));
    CHECK(CoopLocalLeave::HidesSeat(false, true, true));
    CHECK_FALSE(CoopLocalLeave::HidesSeat(false, true, false));    // (not hidden by the event: left alone)
    CHECK_FALSE(CoopLocalLeave::HidesSeat(false, false, true));    // (no bridge: back at the event's end)
    CHECK_FALSE(CoopLocalLeave::HidesSeat(false, false, false));
    CoopLocalAway::Seat seat;
    CoopLocalAway::Out out;
    int arrivals = 0;
    double now = 0.0;
    const auto step = [&](bool event_hides, bool bridge_hide) {
        const CoopLocalAway::Out was = out;
        out = seat.Step(now += 0.02, {false, CoopLocalLeave::HidesSeat(event_hides, bridge_hide,
                                                                       was.hidden && was.why == CoopLocalAway::Why::cutscene)});
        arrivals += out.arrive ? 1 : 0;
    };
    step(false, false);
    CHECK_FALSE(out.hidden);
    for (int i = 0; i < 52; i++) step(true, false);   // the event
    for (int i = 0; i < 5; i++) step(true, true);     // the fade, the event still plays
    for (int i = 0; i < 3; i++) step(false, true);    // the bridge
    for (int i = 0; i < 40; i++) step(false, true);   // the load
    CHECK(out.hidden);
    CHECK(out.why == CoopLocalAway::Why::cutscene);
    CHECK(arrivals == 0);
    step(false, false);
    CHECK_FALSE(out.hidden);
    CHECK(arrivals == 1);
    // A seat in its own event (its talk or door) is never hidden by the bridge.
    CoopLocalAway::Seat own;
    out = {};
    for (int i = 0; i < 20; i++) {
        const CoopLocalAway::Out was = out;
        out = own.Step(now += 0.02, {false, CoopLocalLeave::HidesSeat(false, i >= 10, was.hidden && was.why == CoopLocalAway::Why::cutscene)});
        CHECK_FALSE(out.hidden);
        CHECK_FALSE(out.arrive);
    }
    // A seat hidden for a lost controller is not the bridge's: the bridge alone does not keep it.
    CHECK_FALSE(CoopLocalLeave::HidesSeat(false, true, false));
}
