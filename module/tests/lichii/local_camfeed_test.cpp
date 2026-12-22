// Tests for the camera feed (lichii/hook/coop_local_camfeed.h): who a view build belongs to, the plan read once per
// build, and the ratio answer. No game.
#include <cmath>
#include <cstring>

#include <doctest/doctest.h>

#include "coop_local_camfeed.h"
#include "coop_local_boss_camera.h"

using namespace CoopLocalCamFeed;
using CoopLocalViewMgr::Phase;
using CoopLocalViewMgr::Plan;
using CoopLocalViewMgr::Route;
using CoopLocalViewMgr::Screen;

namespace {

Plan SplitPlan(Route route, std::uint32_t generation = 1, Phase phase = Phase::Steady) {
    Plan p;
    p.generation = generation;
    p.screen = Screen::Split, p.route = route, p.phase = phase;
    p.views = 2;
    p.stamped = route == Route::Native || route == Route::Alt;
    p.out_w = 2048, p.out_h = 1152;
    p.rect[0] = {0, 0, 1024, 1152};
    p.rect[1] = {1024, 0, 1024, 1152};
    p.hud_split = phase == Phase::Steady;
    return p;
}
Pose P2Pose() {
    Pose p;
    p.eye = {10.0, 2.0, 30.0}, p.target = {10.0, 1.0, 26.0};
    p.valid = true;
    return p;
}
struct Fixture {
    Plan plan;
    Feed feed;
    explicit Fixture(Switches s = {}) : feed(s, [this] { return plan; }) {}
};

}  // namespace

TEST_CASE("camfeed: Gohma crossing behind a player shortens only that camera and keeps its aim line") {
    namespace B = CoopLocalBossCamera;
    B::Board board;
    const auto now = B::Clock::now();
    const B::Position feet{17, 47, 70}, away{23, 47, 70}, boss{17, 47, 73};
    double eye[]{17., 48.7, 73.5}, target[]{17., 48., 70.};
    CHECK_FALSE(board.Apply(0, eye, target, false, now));
    board.Publish(boss, feet, away, now);
    CHECK_FALSE(board.Apply(1, eye, target, false, now));
    CHECK_FALSE(board.Apply(0, eye, target, true, now));
    REQUIRE(board.Apply(0, eye, target, false, now));
    CHECK(eye[0] == 17.);
    CHECK(eye[1] == doctest::Approx(48.2));
    CHECK(eye[2] == doctest::Approx(71.));
    CHECK(target[2] == 70.);
    eye[1] = 48.7;
    eye[2] = 73.5;
    CHECK_FALSE(board.Apply(0, eye, target, false, now + std::chrono::milliseconds(250)));
    board.Publish(boss, away, feet, now);
    CHECK(board.Apply(1, eye, target, false, now));
    CHECK(eye[2] == doctest::Approx(71.));
    eye[2] = 66.5;
    CHECK(B::Clearance(feet, boss, eye, target) == 0);
    CHECK(B::Clearance(feet, {17, 55, 68}, eye, target) == 0);
    CHECK(B::Clearance(feet, {22, 47, 68}, eye, target) == 0);
    board.Publish(std::nullopt, feet, feet, now);
    CHECK_FALSE(board.Apply(1, eye, target, false, now));
}

TEST_CASE("camfeed: a whole plan replaces nothing and notes nothing") {
    Fixture f;
    f.feed.Publish(1, P2Pose());
    double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
    const BuildNote n = f.feed.AnswerGameplay(0, eye, target);
    CHECK(n.player == -1);
    CHECK_FALSE(n.replaced);
    CHECK_FALSE(n.stamp);
    CHECK(eye[0] == 1);
    CHECK(target[2] == 6);
    float ratio = 1.777f;
    CHECK_FALSE(Ratio(f.feed.Current(), 0, &ratio));
    CHECK(ratio == 1.777f);
}

TEST_CASE("camfeed: alternate frames take the players in turn, player 2's builds replaced") {
    Fixture f;
    f.plan = SplitPlan(Route::Poc);
    f.feed.Publish(1, P2Pose());
    int players[6];
    for (int& p : players) {
        double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
        const BuildNote n = f.feed.AnswerGameplay(0, eye, target);
        p = n.player;
        CHECK(n.replaced == (n.player == 1));
        CHECK(eye[0] == (n.player == 1 ? 10.0 : 1.0));
        CHECK_FALSE(n.stamp);   // the squeezed route is never stamped
        CHECK(n.rect == f.plan.rect[static_cast<std::size_t>(n.player)]);
    }
    CHECK(players[0] == 1);   // today's order: player 2's build first
    for (int i = 1; i < 6; i++) CHECK(players[i] != players[i - 1]);
}

TEST_CASE("camfeed: the Entering build is player 2's with preroll, then player 1, 2, 1") {
    Fixture f;
    f.feed.Publish(1, P2Pose());
    f.plan = SplitPlan(Route::Alt, 5, Phase::Entering);
    f.plan.cut = true;
    double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
    BuildNote n = f.feed.AnswerGameplay(0, eye, target);
    CHECK(n.player == 1);
    CHECK(n.preroll);
    CHECK(n.replaced);
    CHECK(n.stamp);
    CHECK(n.cut);
    f.plan = SplitPlan(Route::Alt, 6);
    for (const int want : {0, 1, 0, 1}) {
        double e[3] = {1, 2, 3}, t[3] = {4, 5, 6};
        n = f.feed.AnswerGameplay(0, e, t);
        CHECK(n.player == want);
        CHECK_FALSE(n.preroll);
        CHECK(n.has_eye);
        CHECK(n.eye[0] == (want == 1 ? 10.0 : 1.0));
    }
}

TEST_CASE("camfeed: with no camera for player 2 every build is player 1's") {
    Fixture f;
    f.plan = SplitPlan(Route::Poc);
    for (int i = 0; i < 4; i++) {
        double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
        const BuildNote n = f.feed.AnswerGameplay(0, eye, target);
        CHECK(n.player == 0);
        CHECK_FALSE(n.replaced);
    }
    f.feed.Publish(1, P2Pose());
    f.feed.Clear(1);
    double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
    CHECK(f.feed.AnswerGameplay(0, eye, target).player == 0);
    CHECK(f.feed.AnswerGameplay(0, eye, target).player == 0);
}

TEST_CASE("camfeed: alt_hold forces the player") {
    for (const int hold : {1, 2}) {
        Switches s;
        s.alt_hold = hold;
        Fixture f{s};
        f.plan = SplitPlan(Route::Poc);
        f.feed.Publish(1, P2Pose());
        for (int i = 0; i < 4; i++) {
            double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
            CHECK(f.feed.AnswerGameplay(0, eye, target).player == hold - 1);
        }
    }
    const Switches env = Switches::FromEnv([](const char* n) -> const char* {
        if (std::strcmp(n, "LICHII_COOP_LOCAL_ALT_HOLD") == 0) return "2";
        if (std::strcmp(n, "LICHII_COOP_LOCAL_CAM_AT_BUILD") == 0) return "1";
        return nullptr;
    });
    CHECK(env.alt_hold == 2);
    CHECK(env.step_at_build);
}

TEST_CASE("camfeed: native, player 1's build is noted unreplaced and only the native camera is player 2's") {
    Fixture f;
    f.plan = SplitPlan(Route::Native);
    f.feed.Publish(1, P2Pose());
    f.feed.SetNativeCamera(0xbeef00);
    f.feed.SetCalcFrame(77);
    for (int i = 0; i < 3; i++) {   // (never alternates on native)
        double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
        const BuildNote n = f.feed.AnswerGameplay(0, eye, target);
        CHECK(n.player == 0);
        CHECK_FALSE(n.replaced);
        CHECK(n.stamp);
        CHECK(n.rect == f.plan.rect[0]);
        CHECK(n.calc_frame == 77);
        CHECK(eye[0] == 1);
    }
    double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
    const BuildNote other = f.feed.AnswerOther(0x123456, eye, target);   // a reflection view
    CHECK(other.player == -1);
    CHECK_FALSE(other.replaced);
    CHECK(eye[0] == 1);
    CHECK(f.feed.ReflectionBuilds() == 1);
    CHECK(f.feed.OtherCalls() == 0);
    const BuildNote mine = f.feed.AnswerOther(0xbeef00, eye, target);
    CHECK(mine.player == 1);
    CHECK(mine.replaced);
    CHECK(mine.stamp);
    CHECK(mine.fill_hint == 0xbeef00);
    CHECK(mine.rect == f.plan.rect[1]);
    CHECK(eye[0] == 10.0);
    CHECK(target[2] == 26.0);
    CHECK(f.feed.OtherCalls() == 1);
    // Not while whole, and not on another route.
    f.plan = Plan{};
    CHECK(f.feed.AnswerOther(0xbeef00, eye, target).player == -1);
    f.plan = SplitPlan(Route::Poc);
    CHECK(f.feed.AnswerOther(0xbeef00, eye, target).player == -1);
}

TEST_CASE("camfeed: the plan is read once per build, a step between a build and its ratio hook changes nothing") {
    int reads = 0;
    Plan plan = SplitPlan(Route::Native);
    Feed feed({}, [&] {
        reads++;
        return plan;
    });
    double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
    const BuildNote n = feed.AnswerGameplay(0, eye, target);
    CHECK(reads == 1);
    plan = Plan{};   // the calc thread stepped to Whole between the build and its ratio hook
    float ratio = 1.777f;
    CHECK(Ratio(feed.Current(), 0, &ratio));
    CHECK(reads == 1);
    CHECK(ratio == doctest::Approx(1024.0f / 1152.0f));
    CHECK(feed.Current()->generation == n.generation);
    // The next build sees the new plan.
    feed.AnswerGameplay(0, eye, target);
    ratio = 1.777f;
    CHECK_FALSE(Ratio(feed.Current(), 0, &ratio));
    CHECK(ratio == 1.777f);
}

TEST_CASE("camfeed: ratio answers the part's shape on every route while split, and nothing otherwise") {
    for (const Route route : {Route::Native, Route::Alt, Route::Poc}) {
        Fixture f;
        f.plan = SplitPlan(route);
        f.feed.Publish(1, P2Pose());
        double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
        const BuildNote n = f.feed.AnswerGameplay(0, eye, target);
        float ratio = 1.777f;
        CHECK(Ratio(f.feed.Current(), 0, &ratio));
        CHECK(ratio == doctest::Approx(CoopLocalLayout::Ratio(f.plan.rect[static_cast<std::size_t>(n.player)])));
        // Within 3 % of the part's ratio the renderer checks against (so the view is classed VIEW, not WHOLE).
        const float part = (2048.0f / 2.0f) / 1152.0f;
        CHECK(std::fabs(ratio - part) <= 0.03f * part);
    }
    float ratio = 1.777f;
    CHECK_FALSE(Ratio(nullptr, 0, &ratio));
    BuildNote not_ours;
    CHECK_FALSE(Ratio(&not_ours, 0, &ratio));
    BuildNote empty;
    empty.player = 0;
    CHECK_FALSE(Ratio(&empty, 0, &ratio));
    CHECK(ratio == 1.777f);
    // A build the feed did not answer empties the thread's note.
    Fixture f;
    f.plan = SplitPlan(Route::Native);
    double eye[3] = {1, 2, 3}, target[3] = {4, 5, 6};
    f.feed.AnswerGameplay(0, eye, target);
    f.feed.NotMine();
    CHECK_FALSE(Ratio(f.feed.Current(), 0, &ratio));
}

TEST_CASE("camfeed: the twin pose equals player 1's last built pose bit for bit") {
    Fixture f;
    f.plan = SplitPlan(Route::Native);
    double eye[3] = {1.25, 2.5, 3.75}, target[3] = {4.125, 5.0, 6.5};
    f.feed.AnswerGameplay(0, eye, target);   // player 1's build
    f.feed.Publish(1, P2Pose(), true);
    const Pose twin = f.feed.Latest(1);
    REQUIRE(twin.valid);
    CHECK(std::memcmp(twin.eye.data(), eye, sizeof eye) == 0);
    CHECK(std::memcmp(twin.target.data(), target, sizeof target) == 0);
    // Without the twin switch it is player 2's own again.
    f.feed.Publish(1, P2Pose(), false);
    CHECK(f.feed.Latest(1).eye[0] == 10.0);
    // With step_at_build the copy is made at view 1's build, so it also holds while the camera moves.
    Switches s;
    s.step_at_build = true;
    Fixture g{s};
    g.plan = SplitPlan(Route::Native);
    g.feed.SetNativeCamera(0xbeef00);
    g.feed.Publish(1, P2Pose(), true);
    double moved[3] = {9.0, 8.0, 7.0}, at[3] = {6.0, 5.0, 4.0};
    g.feed.AnswerGameplay(0, moved, at);
    double e2[3] = {}, t2[3] = {};
    CHECK(g.feed.AnswerOther(0xbeef00, e2, t2).replaced);
    CHECK(std::memcmp(e2, moved, sizeof moved) == 0);
}

TEST_CASE("camfeed: publishing counts up, and the own camera can step and cut") {
    Fixture f;
    CHECK_FALSE(f.feed.Latest(1).valid);
    CoopLocalSplit::CamIn in;
    in.feet = {0.0, 0.0, 0.0};
    f.feed.StepAndPublish(3, 0.016, in, false, false);
    const Pose a = f.feed.Latest(1);
    CHECK(a.valid);
    CHECK(a.seq == 1);
    CHECK(a.frame == 3);
    CHECK_FALSE(a.cut);
    f.feed.StepAndPublish(4, 0.016, in, true, false);
    const Pose b = f.feed.Latest(1);
    CHECK(b.seq == 2);
    CHECK(b.cut);
    CHECK_FALSE(f.feed.Latest(5).valid);
}

TEST_CASE("Gohma split rendering is confined to the boss floor") {
    using CoopLocalBossCamera::InArena;
    CHECK(InArena("InsideTheDekuTree", {16.43f, 46.99f, 68.0f}));
    CHECK(InArena("InsideTheDekuTree", {19.19f, 47.13f, 88.42f}));
    CHECK_FALSE(InArena("InsideTheDekuTree", {-2.98f, 47.02f, 66.59f}));
    CHECK_FALSE(InArena("InsideTheDekuTree", {-12.98f, 78.39f, 14.32f}));
    CHECK_FALSE(InArena("InsideTheDekuTree", {18, 79, 68}));
    CHECK_FALSE(InArena("DodongoCavern", {18, 47, 68}));
}
