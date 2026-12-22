// Tests for split screen's player 2 camera pull-in (lichii/hook/coop_local_cam2_pull.h).
#include <ostream>
#include <array>
#include <cmath>

#include <doctest/doctest.h>

#include "coop_local_cam2_pull.h"

namespace {

using namespace CoopLocalCam2Pull;

// (campause) These tests are of round M10's pull (LICHII_COOP_LOCAL_CAM2_PULL_EASE=0); the eased one: local_campause_test.
Params Old() {
    Params p;
    p.ease = false;
    return p;
}
Probe Median(float m, int part = 1) {
    Probe p;
    p.q = {m, m, m, m, m};
    p.part = part;
    return p;
}
Probe Patch(float q10, float q25, float q50, float q75, float q90) {
    Probe p;
    p.q = {q10, q25, q50, q75, q90};
    p.part = 1;
    return p;
}
// The same probe every 50 ms from `from` to `to` (inclusive), as the renderer hands them on player 2's frames.
void FeedFor(Pull& pull, const Probe& p, const Vec3& eye, const Vec3& target, double from, double to) {
    for (double t = from; t <= to + 1e-9; t += 0.05) pull.Feed(p, eye, target, t);
}
double Dist(const Vec3& a, const Vec3& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

}  // namespace

TEST_CASE("cam2 pull: clear view leaves the camera, a hidden Link pulls it in once held, then out slowly") {
    Pull pull{Old()};
    const Vec3 target{0, 1, 0}, eye{0, 1, 2.5};
    // Its own Link at the camera's distance: nothing kept.
    pull.Feed(Median(2.4f), eye, target, 0.0);
    CHECK(pull.Points() == 0);
    CHECK(Dist(pull.Apply(eye, target, 0.03, 0.0), target) == doctest::Approx(2.5));
    // A trunk 1 m in front of the camera (1.5 m from the target): not on the first probe...
    pull.Feed(Median(1.0f), eye, target, 0.1);
    CHECK(pull.Points() == 0);
    CHECK(Dist(pull.Apply(eye, target, 0.03, 0.1), target) == doctest::Approx(2.5));
    // ...but once it has hidden the Link for kConfirmS over kConfirmN probes in a row.
    FeedFor(pull, Median(1.0f), eye, target, 0.15, 0.35);
    CHECK(pull.Points() == 1);
    CHECK(pull.Confirmed() >= 1);
    const Vec3 in = pull.Apply(eye, target, 0.03, 0.35);
    CHECK(Dist(in, target) == doctest::Approx(1.5 - kMargin));
    // Still pulled in while the same line is blocked, also after the trunk is no longer seen (it is behind the camera).
    pull.Feed(Median(1.1f), in, target, 0.4);
    CHECK(Dist(pull.Apply(eye, target, 0.03, 1.0), target) == doctest::Approx(1.5 - kMargin));
    // Turned away (the line no longer passes the trunk): back out at kOutRate, not at once.
    const Vec3 turned{2.5, 1, 0};
    const double d1 = Dist(pull.Apply(turned, target, 0.1, 1.1), target);
    CHECK(d1 == doctest::Approx(1.2 + kOutRate * 0.1));
    double d = d1;
    for (int i = 0; i < 40; i++) d = Dist(pull.Apply(turned, target, 0.1, 1.2 + i * 0.1), target);
    CHECK(d == doctest::Approx(2.5));
    // Not blocking for kForgetS: forgotten.
    CHECK(pull.Points() == 0);
}

TEST_CASE("cam2 pull: only player 2's parts, never nearer than the minimum, reset clears") {
    Pull pull{Old()};
    const Vec3 target{0, 1, 0}, eye{0, 1, 2.5};
    pull.Feed(Median(1.0f, 0), eye, target, 0.0);   // (player 1's part)
    pull.Feed(Median(1.0f, 2), eye, target, 0.0);
    CHECK(pull.Points() == 0);
    FeedFor(pull, Median(1.0f, 3), eye, target, 0.0, 0.3);   // (stacked: player 2 below)
    CHECK(pull.Points() == 1);
    pull.Reset();
    // A wall right at the target: the minimum distance.
    pull.Feed(Median(2.45f - static_cast<float>(kSkin) - 0.4f), eye, target, 0.0);
    pull.Feed(Median(0.05f + 2.5f - 0.2f), eye, target, 0.0);   // (clear: nothing more)
    Pull wall{Old()};
    wall.Feed(Median(2.4f - 0.2f), eye, target, 0.0);   // (within the Link's skin: clear)
    CHECK(wall.Points() == 0);
    wall.Feed(Median(2.3f), eye, target, 0.0);   // (2.3 < 2.5 - 0.45? no: clear)
    CHECK(wall.Points() == 0);
    FeedFor(wall, Median(1.9f), eye, target, 0.0, 0.3);   // (0.6 m from the target)
    CHECK(Dist(wall.Apply(eye, target, 0.03, 0.3), target) == doctest::Approx(kMinDist));
    CHECK(On(nullptr));
    CHECK_FALSE(On("0"));
}

TEST_CASE("cam2 pull: the board hands each probe once") {
    Board b;
    CHECK_FALSE(b.Take().has_value());
    const float q[5] = {1, 2, 3, 4, 5};
    b.Put(q, 1);
    const auto p = b.Take();
    REQUIRE(p.has_value());
    CHECK(p->q[2] == doctest::Approx(3));
    CHECK(p->part == 1);
    CHECK_FALSE(b.Take().has_value());
}

TEST_CASE("cam2 pull: thin vines do not pull it in, a trunk still does (round M10)") {
    const Vec3 target{0, 1, 0}, eye{0, 1, 2.5};
    // A hanging vine across half the patch (the median hidden, the 75th percentile its own Link), held for a second.
    Pull vine{Old()};
    FeedFor(vine, Patch(0.8f, 0.9f, 1.0f, 2.4f, 2.45f), eye, target, 0.0, 1.0);
    CHECK(vine.Hits() == 0);
    CHECK(vine.Points() == 0);
    CHECK(Dist(vine.Apply(eye, target, 0.03, 1.0), target) == doctest::Approx(2.5));
    // A wide vine sweeping across the whole patch: hidden for 100 ms at a time, then clear.
    Pull sweep{Old()};
    for (int k = 0; k < 6; k++) {
        const double t = k * 0.3;
        FeedFor(sweep, Median(1.0f), eye, target, t, t + 0.1);
        FeedFor(sweep, Median(2.4f), eye, target, t + 0.15, t + 0.25);
    }
    CHECK(sweep.Hits() > 0);
    CHECK(sweep.Confirmed() == 0);
    CHECK(sweep.Points() == 0);
    // Hidden probes too far apart to be one run (a pause or a load between them): no point.
    Pull gaps{Old()};
    for (int k = 0; k < 6; k++) gaps.Feed(Median(1.0f), eye, target, k * 0.5);
    CHECK(gaps.Points() == 0);
    // A trunk: the whole patch hidden (every percentile), held: pulled in as before.
    Pull trunk{Old()};
    FeedFor(trunk, Patch(0.95f, 0.98f, 1.0f, 1.02f, 1.05f), eye, target, 0.0, 0.3);
    CHECK(trunk.Points() == 1);
    CHECK(Dist(trunk.Apply(eye, target, 0.03, 0.3), target) == doctest::Approx(1.5 - kMargin));
    // A reset (player 2's camera gone) starts the count again.
    Pull reset{Old()};
    FeedFor(reset, Median(1.0f), eye, target, 0.0, 0.1);
    reset.Reset();
    FeedFor(reset, Median(1.0f), eye, target, 0.15, 0.25);
    CHECK(reset.Points() == 0);
}
