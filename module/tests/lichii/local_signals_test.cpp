// Tests for the view manager's inputs (lichii/hook/coop_local_signals.h). No game.
#include <array>
#include <string_view>

#include <doctest/doctest.h>

#include "coop_local_signals.h"

using CoopLocalMoments::Why;
using CoopLocalSignals::Frame;
using CoopLocalSignals::GameFacts;
using CoopLocalSignals::Gatherer;
using CoopLocalSignals::KindOf;
using CoopLocalSignals::Moment;
using CoopLocalSignals::Reads;

namespace {

Frame Playing() {
    Frame f;
    f.local_on = f.p2_in_play = f.game = true;
    f.scene = "KokiriForest";
    f.p1_place = std::array<float, 3>{1.0f, 0.0f, 2.0f};
    f.out_w = 2048, f.out_h = 1152;
    return f;
}
CoopLocalMoments::Switches NoSettle() {
    CoopLocalMoments::Switches s;
    s.settle = 0;
    return s;
}

}  // namespace

TEST_CASE("signals: every reason for a whole picture has its kind") {
    CHECK(KindOf(Why::split) == Moment::Kind::none);
    CHECK(KindOf(Why::menu) == Moment::Kind::menu);
    CHECK(KindOf(Why::event) == Moment::Kind::event);
    for (const Why w : {Why::no_link, Why::load, Why::scene, Why::p1_down, Why::joining, Why::settle})
        CHECK(KindOf(w) == Moment::Kind::load);
}

TEST_CASE("signals: every whole reason of the game side gives whole, and split gives split") {
    for (const Why w : {Why::menu, Why::event, Why::no_link, Why::load, Why::scene, Why::p1_down, Why::joining, Why::settle}) {
        Gatherer g;
        CoopLocalMoments::Out o;
        o.whole = true, o.why = w;
        const Moment m = g.JudgeFrom(Playing(), o);
        CHECK(m.whole);
        CHECK(m.why == w);
        CHECK(m.kind == KindOf(w));
    }
    Gatherer g;
    CoopLocalMoments::Out o;
    CHECK_FALSE(g.JudgeFrom(Playing(), o).whole);
}

TEST_CASE("signals: incomplete facts keep the picture whole") {
    CoopLocalMoments::Out split;
    {
        Gatherer g;
        Frame f = Playing();
        f.game = false;
        CHECK(g.JudgeFrom(f, split).whole);
        CHECK(g.JudgeFrom(f, split).why == Why::no_link);
    }
    {
        Gatherer g;
        Frame f = Playing();
        f.p2_in_play = false;
        CHECK(g.JudgeFrom(f, split).why == Why::joining);
    }
    {
        Gatherer g;
        Frame f = Playing();
        f.out_w = 0;
        CHECK(g.JudgeFrom(f, split).whole);
    }
}

TEST_CASE("signals: returned is true on exactly one frame, and the kind of the last whole moment stays") {
    Gatherer g;
    CoopLocalMoments::Out menu, split;
    menu.whole = true, menu.why = Why::menu;
    CHECK_FALSE(g.JudgeFrom(Playing(), menu).returned);
    const Moment back = g.JudgeFrom(Playing(), split);
    CHECK(back.returned);
    CHECK(back.kind == Moment::Kind::menu);
    const Moment next = g.JudgeFrom(Playing(), split);
    CHECK_FALSE(next.returned);
    CHECK(next.kind == Moment::Kind::menu);
    CoopLocalMoments::Out event;
    event.whole = true, event.why = Why::event;
    g.JudgeFrom(Playing(), event);
    CHECK(g.JudgeFrom(Playing(), split).kind == Moment::Kind::event);
}

TEST_CASE("signals: null reads count as false, and the frame is filled from the facts") {
    Gatherer g{Reads{}, NoSettle()};
    GameFacts facts;
    facts.local_on = facts.p2_in_play = facts.link_in_play = true;
    facts.scene = "KokiriForest";
    const Frame f = g.Gather(facts, 0.5);
    CHECK(f.frame == 0);
    CHECK(f.dt == doctest::Approx(0.1));   // clamped
    CHECK_FALSE(f.menu);
    CHECK_FALSE(f.paused);
    CHECK_FALSE(f.event);
    CHECK_FALSE(f.loading);
    CHECK(f.out_w == 0);
    CHECK(f.local_on);
    CHECK(f.may_split);
    CHECK(f.game);
    // The own rule set: whole (size unknown) even with nothing else up.
    CHECK(g.Judge(f, true).whole);
}

TEST_CASE("signals: the reads are used, and the own rule set judges them") {
    static bool event = false;
    Reads r;
    r.frame_no = [] { return std::uint64_t{7}; };
    r.event_playing = [] { return event; };
    r.output_size = [](int* w, int* h) { *w = 1920, *h = 1080; };
    Gatherer g{r, NoSettle()};
    GameFacts facts;
    facts.local_on = facts.p2_in_play = facts.link_in_play = true;
    facts.scene = "KokiriForest";
    facts.p1_place = std::array<float, 3>{0.0f, 0.0f, 0.0f};
    Frame f = g.Gather(facts, 0.016);
    CHECK(f.frame == 7);
    CHECK(f.out_w == 1920);
    CHECK_FALSE(g.Judge(f, true).whole);
    event = true;
    f = g.Gather(facts, 0.016);
    const Moment m = g.Judge(f, true);
    CHECK(m.whole);
    CHECK(m.kind == Moment::Kind::event);
    event = false;
    f = g.Gather(facts, 0.016);
    CHECK(g.Judge(f, true).returned);
}
