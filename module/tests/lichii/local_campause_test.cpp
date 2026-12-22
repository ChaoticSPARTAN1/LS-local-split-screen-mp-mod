// Tests for split screen's eased camera pull-in (coop_local_cam2_pull.h, campause) and the press window ending once
// the pause is gone (coop_local_press_end.h).
#include <ostream>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_cam2_pull.h"
#include "coop_local_moments.h"
#include "coop_local_press_end.h"
#include "coop_local_split.h"

namespace {

using namespace CoopLocalCam2Pull;

Probe Flat(float m) {
    Probe p;
    p.q = {m, m, m, m, m};
    p.part = 1;
    return p;
}
double Dist(const Vec3& a, const Vec3& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
double Reach(const Vec3& eye, const Vec3& target) { return std::hypot(eye[0] - target[0], eye[2] - target[2]); }
constexpr double kDt = 1.0 / 30.0;
// Player 2's camera as it is in play: 2.5 m out, looking down about 34 degrees (the 2.5 m clear height).
const Vec3 kTarget{0, 1.1, 0};
Vec3 EyeAt(double yaw, double dist = 2.5, double pitch_deg = 34.0) {
    const double p = pitch_deg * kPi / 180.0;
    return {kTarget[0] + std::sin(yaw) * std::cos(p) * dist, kTarget[1] + std::sin(p) * dist,
            kTarget[2] + std::cos(yaw) * std::cos(p) * dist};
}
// A wall `m` metres in front of the camera, seen long enough to be kept.
void Hit(Pull& pull, const Vec3& eye, float m, double from) {
    for (double t = from; t <= from + 0.3 + 1e-9; t += 0.05) pull.Feed(Flat(m), eye, kTarget, t);
}
const char* NoEnv(const char*) { return nullptr; }
const char* EaseOff(const char* n) { return std::strcmp(n, "LICHII_COOP_LOCAL_CAM2_PULL_EASE") == 0 ? "0" : nullptr; }
const char* LiftOff(const char* n) { return std::strcmp(n, "LICHII_COOP_LOCAL_CAM2_LIFT") == 0 ? "0" : nullptr; }
const char* Min25(const char* n) { return std::strcmp(n, "LICHII_COOP_LOCAL_CAM2_PULL_MIN") == 0 ? "2.5" : nullptr; }
const char* MinBad(const char* n) { return std::strcmp(n, "LICHII_COOP_LOCAL_CAM2_PULL_MIN") == 0 ? "0.5" : nullptr; }

}  // namespace

TEST_CASE("campause pull: switches, defaults and their bounds") {
    const Params d = Params::FromEnv(NoEnv);
    CHECK(d.ease);
    CHECK(d.lift);
    CHECK(d.min_dist == doctest::Approx(kEaseMinDist));
    CHECK(kEaseMinDist >= 1.6);
    CHECK(kEaseMinDist <= 1.8);
    CHECK_FALSE(Params::FromEnv(EaseOff).ease);
    CHECK_FALSE(Params::FromEnv(LiftOff).lift);
    CHECK(Params::FromEnv(Min25).min_dist == doctest::Approx(2.5));
    CHECK(Params::FromEnv(MinBad).min_dist == doctest::Approx(kEaseMinDist));
}

TEST_CASE("campause pull: Damp eases in and out, never past the goal, at any dt") {
    double v = 0.0, x = 2.5;
    double last_step = 0.0;
    bool sped_up = false;
    for (int i = 0; i < 60; i++) {
        const double nx = Damp(x, 1.7, v, kInS, kDt);
        CHECK(nx <= x + 1e-12);
        CHECK(nx >= 1.7 - 1e-12);
        const double step = x - nx;
        if (i > 0 && step > last_step) sped_up = true;
        last_step = step;
        x = nx;
    }
    CHECK(x == doctest::Approx(1.7).epsilon(0.001));
    CHECK(sped_up);   // (from rest it speeds up first: an ease, not a jump)
    v = 0.0, x = 1.0;
    for (int i = 0; i < 5; i++) {
        x = Damp(x, 2.0, v, kOutS, 0.1);   // (a long frame: still never past it)
        CHECK(x <= 2.0 + 1e-12);
    }
    v = 0.0;
    CHECK(Damp(1.0, 2.0, v, kOutS, 0.0) == doctest::Approx(1.0));
}

TEST_CASE("campause pull: a near wall eases in, never nearer than the minimum, and rises instead") {
    Pull pull;   // (the defaults: eased, 1.7 m, rises)
    const Vec3 eye = EyeAt(0.0);
    // A wall 1.3 m in front of the camera: 1.2 m from the target along the line (round M10 put the camera at 0.9 m).
    Hit(pull, eye, 1.3f, 0.0);
    REQUIRE(pull.Points() == 1);
    const Vec3 first = pull.Apply(eye, kTarget, kDt, 0.3);
    // No snap: the first frame moves only a little of the way.
    CHECK(Dist(first, kTarget) > 2.3);
    double d = Dist(first, kTarget), lowest = d;
    Vec3 now = first;
    for (int i = 1; i < 60; i++) {
        now = pull.Apply(eye, kTarget, kDt, 0.3 + i * kDt);
        const double di = Dist(now, kTarget);
        CHECK(di <= d + 1e-9);   // (only in, no bounce)
        d = di;
        lowest = std::min(lowest, di);
    }
    CHECK(lowest >= kEaseMinDist - 1e-6);
    CHECK(d == doctest::Approx(kEaseMinDist).epsilon(0.002));
    // Raised: higher than the same distance on the old line, and not further out over the ground than the wall allows.
    CHECK(pull.Lift() > 0.05);
    CHECK(pull.Lift() <= kLiftMax + 1e-9);
    CHECK(now[1] > kTarget[1] + std::sin(34.0 * kPi / 180.0) * kEaseMinDist + 0.05);
    const double wall_reach = (1.2 - kMargin) * std::cos(34.0 * kPi / 180.0);
    CHECK(Reach(now, kTarget) <= wall_reach + 0.02);
    // Still looking at the same yaw (the rise is straight up, not to a side).
    CHECK(std::fabs(now[0] - kTarget[0]) < 1e-6);
    CHECK(now[2] > kTarget[2]);
}

TEST_CASE("campause pull: a wall further out than the minimum: in to just before it, no rise") {
    Pull pull;
    const Vec3 eye = EyeAt(0.0);
    Hit(pull, eye, 0.3f, 0.0);   // (0.3 m in front of the camera: 2.2 m from the target)
    REQUIRE(pull.Points() == 1);
    Vec3 now{};
    for (int i = 0; i < 60; i++) now = pull.Apply(eye, kTarget, kDt, 0.3 + i * kDt);
    CHECK(Dist(now, kTarget) == doctest::Approx(2.2 - kMargin).epsilon(0.002));
    CHECK(pull.Lift() == doctest::Approx(0.0));
}

TEST_CASE("campause pull: back out eased and slower, to the full distance, the rise gone") {
    Pull pull;
    const Vec3 eye = EyeAt(0.0);
    Hit(pull, eye, 1.6f, 0.0);
    double t = 0.3;
    for (int i = 0; i < 60; i++, t += kDt) pull.Apply(eye, kTarget, kDt, t);
    REQUIRE(pull.Distance() == doctest::Approx(kEaseMinDist).epsilon(0.002));
    // Turned away: the line no longer passes the wall.
    const Vec3 turned = EyeAt(kPi / 2);
    const Vec3 first = pull.Apply(turned, kTarget, kDt, t);
    t += kDt;
    CHECK(Dist(first, kTarget) < kEaseMinDist + 0.1);   // (no jump back out)
    double d = Dist(first, kTarget);
    int frames = 1;
    Vec3 now = first;
    while (frames < 300 && pull.Distance() < 2.5 - 1e-6) {
        now = pull.Apply(turned, kTarget, kDt, t);
        t += kDt;
        frames++;
        const double di = Dist(now, kTarget);
        CHECK(di >= d - 1e-9);   // (only out)
        CHECK(di <= 2.5 + 1e-9);
        d = di;
    }
    CHECK(d == doctest::Approx(2.5));
    CHECK(frames * kDt > 0.6);   // (slower out than in)
    CHECK(frames * kDt < 4.0);
    CHECK(pull.Lift() == doctest::Approx(0.0));
    for (int i = 0; i < 10; i++, t += kDt) now = pull.Apply(turned, kTarget, kDt, t);
    CHECK(Dist(now, turned) < 1e-9);   // (at rest: the camera exactly as player 2's own)
}

TEST_CASE("campause pull: no rise when switched off, minimum from the switch, M10's pull when ease is off") {
    Params nolift;
    nolift.lift = false;
    Pull a{nolift};
    const Vec3 eye = EyeAt(0.0);
    Hit(a, eye, 1.6f, 0.0);
    Vec3 now{};
    for (int i = 0; i < 60; i++) now = a.Apply(eye, kTarget, kDt, 0.3 + i * kDt);
    CHECK(a.Lift() == doctest::Approx(0.0));
    CHECK(Dist(now, kTarget) == doctest::Approx(kEaseMinDist).epsilon(0.002));
    CHECK(now[1] == doctest::Approx(kTarget[1] + std::sin(34.0 * kPi / 180.0) * Dist(now, kTarget)).epsilon(0.002));
    Params far;
    far.min_dist = 2.0;
    Pull b{far};
    Hit(b, eye, 1.6f, 0.0);
    for (int i = 0; i < 60; i++) now = b.Apply(eye, kTarget, kDt, 0.3 + i * kDt);
    CHECK(Dist(now, kTarget) == doctest::Approx(2.0).epsilon(0.002));
    Params old;
    old.ease = false;
    Pull c{old};
    Hit(c, eye, 1.6f, 0.0);
    now = c.Apply(eye, kTarget, kDt, 0.3);
    CHECK(Dist(now, kTarget) == doctest::Approx(kMinDist));   // (round M10: at once, 0.9 m)
    // A camera set nearer than the minimum (LICHII_COOP_LOCAL_CAM2_DIST=1) is never pushed out.
    Pull d;
    const Vec3 close = EyeAt(0.0, 1.2);
    Hit(d, close, 0.5f, 0.0);
    for (int i = 0; i < 60; i++) now = d.Apply(close, kTarget, kDt, 0.3 + i * kDt);
    CHECK(Dist(now, kTarget) <= 1.2 + 1e-9);
}

TEST_CASE("campause pull: vines still do not pull it in, a reset clears the rise") {
    Pull vine;
    const Vec3 eye = EyeAt(0.0);
    Probe p;
    p.q = {0.8f, 0.9f, 1.0f, 2.4f, 2.45f};   // (the 75th percentile is its own Link)
    p.part = 1;
    for (double t = 0.0; t <= 1.0; t += 0.05) vine.Feed(p, eye, kTarget, t);
    CHECK(vine.Points() == 0);
    CHECK(Dist(vine.Apply(eye, kTarget, kDt, 1.0), eye) < 1e-9);
    // A wide vine sweeping across: hidden 100 ms at a time, never held.
    Pull sweep;
    for (int k = 0; k < 6; k++) {
        const double t = k * 0.3;
        for (double s = t; s <= t + 0.1 + 1e-9; s += 0.05) sweep.Feed(Flat(1.0f), eye, kTarget, s);
        for (double s = t + 0.15; s <= t + 0.25 + 1e-9; s += 0.05) sweep.Feed(Flat(2.4f), eye, kTarget, s);
    }
    CHECK(sweep.Points() == 0);
    Pull wall;
    Hit(wall, eye, 1.6f, 0.0);
    for (int i = 0; i < 30; i++) wall.Apply(eye, kTarget, kDt, 0.3 + i * kDt);
    CHECK(wall.Lift() > 0.0);
    wall.Reset();
    CHECK(wall.Lift() == doctest::Approx(0.0));
    CHECK(wall.Points() == 0);
    CHECK(Dist(wall.Apply(eye, kTarget, kDt, 2.0), eye) < 1e-9);
}

TEST_CASE("campause press: the press window ends the moment the pause it opened is gone") {
    using CoopLocalSplit::PressWhole;
    CoopLocalPressEnd::Window w{true};
    const std::int64_t press = 10000;
    // Pressed: whole at once, before the world freezes.
    CHECK(w.Step(PressWhole(press + 10, press), press, false));
    CHECK(w.Step(PressWhole(press + 200, press), press, false));
    // The world freezes (the pause is up), then moves again 150 ms later, inside the 700 ms window.
    CHECK(w.Step(PressWhole(press + 300, press), press, true));
    CHECK(w.Step(PressWhole(press + 450, press), press, true));
    CHECK_FALSE(w.Step(PressWhole(press + 480, press), press, false));   // (split again at once)
    CHECK(w.Ended());
    CHECK_FALSE(w.Step(PressWhole(press + 600, press), press, false));
    // A new press: whole again.
    const std::int64_t again = press + 900;
    CHECK(w.Step(PressWhole(again + 5, again), again, false));
    CHECK_FALSE(w.Ended());
    // A press that opens nothing (no freeze): the window runs its full length, then ends.
    CHECK(w.Step(PressWhole(again + 690, again), again, false));
    CHECK_FALSE(w.Step(PressWhole(again + 710, again), again, false));
    // Off: the full window as in round M8.
    CoopLocalPressEnd::Window off{false};
    CHECK(off.Step(PressWhole(press + 300, press), press, true));
    CHECK(off.Step(PressWhole(press + 480, press), press, false));
    CHECK(CoopLocalPressEnd::On(nullptr));
    CHECK_FALSE(CoopLocalPressEnd::On("0"));
}

TEST_CASE("campause press: a long pause is unchanged, the split comes back on the first frame the menu is gone") {
    using CoopLocalSplit::PressWhole;
    CoopLocalPressEnd::Window w{true};
    const std::int64_t press = 5000;
    CHECK(w.Step(PressWhole(press + 100, press), press, false));
    CHECK(w.Step(PressWhole(press + 300, press), press, true));
    CHECK_FALSE(w.Step(PressWhole(press + 3000, press), press, true));   // (the window ran out: the frozen world holds it)
    CHECK_FALSE(w.Step(PressWhole(press + 3700, press), press, false));
    CHECK_FALSE(w.Ended());   // (nothing ended early: no log)
    // The moments: whole while the menu is up, split on the very next frame without it (a menu is not a load: no settle).
    CoopLocalMoments::Watch watch;
    CoopLocalMoments::In in;
    in.views = true, in.game = true, in.scene = "spot04";
    for (int i = 0; i < 40; i++) watch.Step(in);   // (settled in the scene)
    in.menu = true;
    CHECK(watch.Step(in).whole);
    CHECK(watch.Step(in).whole);
    in.menu = false;
    const CoopLocalMoments::Out o = watch.Step(in);
    CHECK_FALSE(o.whole);
    CHECK(o.why == CoopLocalMoments::Why::split);
}
