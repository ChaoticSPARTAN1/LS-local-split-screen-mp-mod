// Tests for the view manager (lichii/hook/coop_local_viewmgr.h): the one writer of "what is on the screen". No game.
#include <doctest/doctest.h>

#include "coop_local_viewmgr.h"

using CoopLocalMoments::Why;
using CoopLocalSignals::Frame;
using CoopLocalSignals::Moment;
using namespace CoopLocalViewMgr;

namespace {

Frame Playing(int w = 2048, int h = 1152) {
    Frame f;
    f.local_on = f.p2_in_play = f.game = f.may_split = true;
    f.out_w = w, f.out_h = h;
    return f;
}
Moment Split(Moment::Kind last = Moment::Kind::load) {
    Moment m;
    m.whole = false, m.why = Why::split, m.kind = last;
    return m;
}
Moment Whole(Why why) {
    Moment m;
    m.whole = true, m.why = why, m.kind = CoopLocalSignals::KindOf(why);
    return m;
}
Health Poc() {
    Health h;
    h.poc = true;
    return h;
}
Health Stamping() {
    Health h;
    h.poc = h.stamping = true;
    return h;
}
Health Native() {
    Health h;
    h.poc = h.stamping = h.native_capable = true;
    return h;
}
Wants Fsr4(Wants::Mode mode = Wants::Mode::Compat) {
    Wants w;
    w.upscaler = Upscaler::Fsr4, w.mode = mode;
    return w;
}
// Steps until the plan is split (at most `most` frames); the number of frames it took.
int UntilSplit(ViewManager& m, const Wants& w, const Health& h, Moment::Kind last = Moment::Kind::load, int most = 200) {
    for (int i = 1; i <= most; i++)
        if (m.Step(Playing(), Split(last), w, h).screen == Screen::Split) return i;
    return -1;
}

}  // namespace

TEST_CASE("viewmgr: the route ladder goes down, never up") {
    Wants w;
    CHECK(PickRoute(w, Health{}) == Route::None);
    CHECK(PickRoute(w, Poc()) == Route::Poc);
    // Alt only with FSR 4 chosen and stamping allowed, else the squeezed picture.
    CHECK(PickRoute(w, Stamping()) == Route::Poc);
    CHECK(PickRoute(Fsr4(), Stamping()) == Route::Alt);
    Health no_stamp = Poc();
    CHECK(PickRoute(Fsr4(), no_stamp) == Route::Poc);
    // Full rate asks for native and falls down when it cannot be had.
    CHECK(PickRoute(Fsr4(Wants::Mode::Full), Native()) == Route::Native);
    Health demoted = Native();
    demoted.native_demoted = true;
    CHECK(PickRoute(Fsr4(Wants::Mode::Full), demoted) == Route::Alt);
    Health not_capable = Stamping();
    CHECK(PickRoute(Fsr4(Wants::Mode::Full), not_capable) == Route::Alt);
    // Native needs stamping (its views are never squeezed), except in the phase 1 research build.
    Health unstamped = Native();
    unstamped.stamping = false;
    CHECK(PickRoute(Fsr4(Wants::Mode::Full), unstamped) == Route::Poc);
    unstamped.research_native = true;
    CHECK(PickRoute(Fsr4(Wants::Mode::Full), unstamped) == Route::Native);
    // Compatibility and the test mode never go up to native.
    CHECK(PickRoute(Fsr4(Wants::Mode::Compat), Native()) == Route::Alt);
    CHECK(PickRoute(Fsr4(Wants::Mode::Poc), Native()) == Route::Poc);
    // Automatic: native only while AutoRoute says so.
    Health a = Native();
    CHECK(PickRoute(Fsr4(Wants::Mode::Auto), a) == Route::Alt);
    a.auto_full = true;
    CHECK(PickRoute(Fsr4(Wants::Mode::Auto), a) == Route::Native);
}

TEST_CASE("viewmgr: whole wins at once, and a flip into split waits for the debounce") {
    ViewManager m;
    Wants w;
    CHECK(UntilSplit(m, w, Poc()) == 1);   // (nothing flipped before)
    CHECK(m.Step(Playing(), Whole(Why::menu), w, Poc()).screen == Screen::Whole);   // at once
    CHECK(m.Last().reason == Reason::moment);
    CHECK(m.Last().moment == Why::menu);
    int frames = 0;
    for (;; frames++) {
        const Plan& p = m.Step(Playing(), Split(Moment::Kind::menu), w, Poc());
        if (p.screen == Screen::Split) break;
        CHECK(p.reason == Reason::debounce);
        REQUIRE(frames < 50);
    }
    CHECK(frames + 1 == ViewManager::kDebounceFrames);
}

TEST_CASE("viewmgr: the generation changes only when the plan changes") {
    ViewManager m;
    Wants w;
    UntilSplit(m, w, Poc());
    m.Step(Playing(), Split(), w, Poc());
    m.Step(Playing(), Split(), w, Poc());   // (the cut frames are over)
    const std::uint32_t g = m.Last().generation;
    for (int i = 0; i < 20; i++) CHECK(m.Step(Playing(), Split(), w, Poc()).generation == g);
    CHECK(m.Step(Playing(), Whole(Why::event), w, Poc()).generation == g + 1);
    CHECK(m.Step(Playing(), Whole(Why::event), w, Poc()).generation == g + 1);
}

TEST_CASE("viewmgr: the cut flag does not change the generation") {
    ViewManager m;
    Wants w;
    const Plan first = m.Step(Playing(), Split(), w, Poc());
    REQUIRE(first.screen == Screen::Split);
    CHECK(first.cut);
    const Plan second = m.Step(Playing(), Split(), w, Poc());
    CHECK(second.cut);
    const Plan third = m.Step(Playing(), Split(), w, Poc());
    CHECK_FALSE(third.cut);
    CHECK(third.generation == first.generation);
}

TEST_CASE("viewmgr: native and the alternate routes swap only while whole") {
    ViewManager m;
    const Wants w = Fsr4(Wants::Mode::Full);
    REQUIRE(UntilSplit(m, w, Native()) == 1);
    CHECK(m.Last().route == Route::Native);
    Health demoted = Native();
    demoted.native_demoted = true;
    const Plan change = m.Step(Playing(), Split(), w, demoted);
    CHECK(change.screen == Screen::Whole);   // one whole frame first
    CHECK(change.reason == Reason::changing);
    CHECK(change.route == Route::Alt);
    CHECK(UntilSplit(m, w, demoted) > 0);
    CHECK(m.Last().route == Route::Alt);
    // Between the stamped and the squeezed alternate route the choice may change inside a split.
    Health squeezed = demoted;
    squeezed.stamping = false;
    const Plan poc = m.Step(Playing(), Split(), w, squeezed);
    CHECK(poc.screen == Screen::Split);
    CHECK(poc.route == Route::Poc);
    CHECK_FALSE(poc.stamped);
}

TEST_CASE("viewmgr: a layout change is applied only while whole") {
    ViewManager m;
    Wants w;
    REQUIRE(UntilSplit(m, w, Poc()) == 1);
    CHECK_FALSE(m.Last().stacked);
    w.layout = CoopLocalLayout::Split::Stacked;
    const Plan change = m.Step(Playing(), Split(), w, Poc());
    CHECK(change.screen == Screen::Whole);
    CHECK(change.reason == Reason::changing);
    REQUIRE(UntilSplit(m, w, Poc()) > 0);
    CHECK(m.Last().stacked);
    CHECK(m.Last().rect[1].y == 576);
    // While a menu is open (whole) the change costs nothing extra.
    m.Step(Playing(), Whole(Why::menu), w, Poc());
    w.layout = CoopLocalLayout::Split::Side;
    CHECK(m.Step(Playing(), Whole(Why::menu), w, Poc()).reason == Reason::moment);
    REQUIRE(UntilSplit(m, w, Poc(), Moment::Kind::menu) > 0);
    CHECK_FALSE(m.Last().stacked);
}

TEST_CASE("viewmgr: exactly one Entering frame on the stamped route after an event or a load") {
    for (const Why why : {Why::event, Why::load}) {
        ViewManager m;
        const Wants w = Fsr4();
        m.Step(Playing(), Whole(why), w, Stamping());
        const Moment::Kind kind = CoopLocalSignals::KindOf(why);
        REQUIRE(UntilSplit(m, w, Stamping(), kind) > 0);
        CHECK(m.Last().route == Route::Alt);
        CHECK(m.Last().phase == Phase::Entering);
        CHECK_FALSE(m.Last().hud_split);   // the HUD is still whole on that frame
        CHECK(m.Last().cut);
        CHECK(m.Last().stamped);
        const Plan next = m.Step(Playing(), Split(kind), w, Stamping());
        CHECK(next.phase == Phase::Steady);
        CHECK(next.hud_split);
        CHECK(next.cut);   // player 1's build carries it too
        CHECK_FALSE(m.Step(Playing(), Split(kind), w, Stamping()).cut);
    }
}

TEST_CASE("viewmgr: no Entering frame and no cut after a menu moment, and none on native or the squeezed route") {
    {
        ViewManager m;
        const Wants w = Fsr4();
        REQUIRE(UntilSplit(m, w, Stamping()) > 0);
        m.Step(Playing(), Split(), w, Stamping());
        m.Step(Playing(), Whole(Why::menu), w, Stamping());
        REQUIRE(UntilSplit(m, w, Stamping(), Moment::Kind::menu) > 0);
        CHECK(m.Last().phase == Phase::Steady);
        CHECK(m.Last().hud_split);
        CHECK_FALSE(m.Last().cut);
    }
    {
        ViewManager m;
        const Wants w = Fsr4(Wants::Mode::Full);
        m.Step(Playing(), Whole(Why::event), w, Native());
        REQUIRE(UntilSplit(m, w, Native(), Moment::Kind::event) > 0);
        CHECK(m.Last().route == Route::Native);
        CHECK(m.Last().phase == Phase::Steady);
        CHECK(m.Last().cut);
        CHECK_FALSE(m.Step(Playing(), Split(Moment::Kind::event), w, Native()).cut);   // both views were in one frame
    }
    {
        ViewManager m;
        Wants w;
        m.Step(Playing(), Whole(Why::event), w, Poc());
        REQUIRE(UntilSplit(m, w, Poc(), Moment::Kind::event) > 0);
        CHECK(m.Last().route == Route::Poc);
        CHECK(m.Last().phase == Phase::Steady);
        CHECK_FALSE(m.Last().stamped);
    }
}

TEST_CASE("viewmgr: three item wheels in two seconds never trigger the storm rule, six event flips do") {
    {
        ViewManager m;
        Wants w;
        REQUIRE(UntilSplit(m, w, Poc()) > 0);
        for (int wheel = 0; wheel < 3; wheel++) {
            for (int i = 0; i < 10; i++) m.Step(Playing(), Whole(Why::menu), w, Poc());
            // back after the plain debounce, never held longer
            CHECK(UntilSplit(m, w, Poc(), Moment::Kind::menu) <= ViewManager::kDebounceFrames);
            for (int i = 0; i < 20; i++) CHECK(m.Step(Playing(), Split(Moment::Kind::menu), w, Poc()).screen == Screen::Split);
        }
    }
    {
        ViewManager m;
        Wants w;
        REQUIRE(UntilSplit(m, w, Poc()) > 0);   // event flip 1 (the first split counts as after a load)
        int longest = 0;
        for (int cycle = 0; cycle < 3; cycle++) {
            m.Step(Playing(), Whole(Why::event), w, Poc());
            const int frames = UntilSplit(m, w, Poc(), Moment::Kind::event);
            REQUIRE(frames > 0);
            longest = frames > longest ? frames : longest;
        }
        CHECK(longest >= ViewManager::kStormHold);   // held whole by the storm rule once
    }
}

TEST_CASE("viewmgr: the rects cover the picture for both layouts and odd sizes") {
    for (const bool stacked : {false, true})
        for (const auto& size : {std::pair{2048, 1152}, std::pair{1281, 721}, std::pair{3840, 1080}}) {
            ViewManager m;
            Wants w;
            w.layout = stacked ? CoopLocalLayout::Split::Stacked : CoopLocalLayout::Split::Side;
            const Plan p = m.Step(Playing(size.first, size.second), Split(), w, Poc());
            REQUIRE(p.screen == Screen::Split);
            CHECK(p.views == 2);
            CHECK(p.stacked == stacked);
            const auto &a = p.rect[0], &b = p.rect[1];
            CHECK(a.x == 0);
            CHECK(a.y == 0);
            if (stacked) {
                CHECK(a.w == size.first);
                CHECK(b.w == size.first);
                CHECK(b.y == a.h);
                CHECK(a.h + b.h == size.second);
            } else {
                CHECK(a.h == size.second);
                CHECK(b.h == size.second);
                CHECK(b.x == a.w);
                CHECK(a.w + b.w == size.first);
            }
            // whole: one rect, the picture
            const Plan whole = m.Step(Playing(size.first, size.second), Whole(Why::menu), w, Poc());
            CHECK(whole.views == 1);
            CHECK(whole.rect[0] == CoopLocalLayout::Rect{0, 0, size.first, size.second});
        }
}

TEST_CASE("viewmgr: an unknown output size, no seat, no route and the test switch keep the picture whole") {
    ViewManager m;
    Wants w;
    CHECK(m.Step(Playing(0, 0), Split(), w, Poc()).reason == Reason::not_ready);
    Frame no_p2 = Playing();
    no_p2.p2_in_play = false;
    CHECK(m.Step(no_p2, Split(), w, Poc()).reason == Reason::not_ready);
    CHECK(m.Step(Playing(), Split(), w, Health{}).reason == Reason::no_route);
    Wants one = w;
    one.split = false;
    const Plan p = m.Step(Playing(), Split(), one, Poc());
    CHECK(p.screen == Screen::Whole);
    CHECK(p.reason == Reason::one_screen);
    CHECK_FALSE(p.split_view);
    CHECK(p.seated);
}

TEST_CASE("viewmgr: seated, split_view, may_split and twin follow their inputs") {
    ViewManager m;
    Wants w;
    w.twin = true;
    const Plan p = m.Step(Playing(), Split(), w, Poc());
    CHECK(p.seated);
    CHECK(p.split_view);
    CHECK(p.may_split);
    CHECK(p.twin);
    Frame off;
    const Plan q = m.Step(off, Whole(Why::no_link), Wants{}, Poc());
    CHECK_FALSE(q.seated);
    CHECK_FALSE(q.may_split);
    CHECK(q.split_view);   // (One screen is deferred: the view row is always Split screen for the player)
}

TEST_CASE("viewmgr: Latest is the published plan, and Reset gives a whole plan with a new generation") {
    ViewManager m;
    Wants w;
    const Plan p = m.Step(Playing(), Split(), w, Poc());
    const Plan seen = m.Latest();
    CHECK(seen.generation == p.generation);
    CHECK(seen.screen == Screen::Split);
    CHECK(seen.rect == p.rect);
    m.Reset();
    const Plan r = m.Latest();
    CHECK(r.screen == Screen::Whole);
    CHECK(r.route == Route::None);
    CHECK_FALSE(r.seated);
    CHECK(r.generation == p.generation + 1);
}
