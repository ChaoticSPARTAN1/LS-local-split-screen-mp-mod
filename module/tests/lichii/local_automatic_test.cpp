// Tests for Automatic, the default split mode (lichii/hook/coop_local_viewmgr.h AutoRoute): Full rate only where
// this machine measurably runs it, a fall at run time, hysteresis, a change flag for the note on screen. No game.
#include <doctest/doctest.h>

#include "coop_local_viewmgr.h"

using CoopLocalViewMgr::AutoRoute;
using CoopLocalViewMgr::AutoTestSeconds;

namespace {

struct Run {
    AutoRoute a;
    int changes = 0;
    bool full = false;
    // `seconds` of frames at `fps` on the given route; the answer after them.
    bool Play(float seconds, float fps, bool native, bool pass = true, float test_low = 0.0f, int used = -1, int budget = -1) {
        const float dt = 1.0f / fps;
        for (float t = 0; t < seconds; t += dt) {
            AutoRoute::Sample s;
            s.dt = dt, s.native_running = native, s.vram_used_mb = used, s.vram_budget_mb = budget;
            bool changed = false;
            full = a.Step(s, pass, test_low, &changed);
            if (changed) changes++;
            native = native && full;   // (the manager leaves native once Automatic says so)
        }
        return full;
    }
    // Native at `fps` until Automatic falls (at most `most` seconds); whether it fell.
    bool Fall(float fps, float most = 60.0f) {
        const float dt = 1.0f / fps;
        for (float t = 0; t < most && full; t += dt) {
            AutoRoute::Sample s;
            s.dt = dt, s.native_running = true;
            bool changed = false;
            full = a.Step(s, true, 0.0f, &changed);
            if (changed) changes++;
        }
        return !full;
    }
};

}  // namespace

TEST_CASE("automatic: Full rate is picked only with a stored pass") {
    Run none;
    CHECK_FALSE(none.Play(30, 60, false, false));
    CHECK(none.changes == 0);
    Run pass;
    CHECK(pass.Play(1, 60, true, true));
    CHECK(pass.changes == 0);   // (the start is not a change: nothing to announce)
}

TEST_CASE("automatic: a good frame rate keeps Full rate") {
    Run r;
    CHECK(r.Play(120, 45, true));
    CHECK(r.changes == 0);
    CHECK(r.a.Now().fps == doctest::Approx(45).epsilon(0.02));
}

TEST_CASE("automatic: under the line for the drop time falls to Compatibility once and says so") {
    Run r;
    r.Play(20, 45, true);
    // Under the line, but not for long enough: nothing happens. (The numbers are a 5 s window's, so a dip counts for
    // its own length plus the time the window needs to forget it.)
    r.Play(AutoRoute::kDropSeconds - AutoRoute::kWindowSeconds - 2.0f, 22, true);
    CHECK(r.full);
    r.Play(12, 45, true);
    CHECK(r.full);
    CHECK(r.changes == 0);
    // Under it for the whole drop time (plus the window that has to fill with the low numbers).
    r.Play(AutoRoute::kDropSeconds + AutoRoute::kWindowSeconds + 1.0f, 22, true);
    CHECK_FALSE(r.full);
    CHECK(r.changes == 1);
    CHECK(r.a.Falls() == 1);
}

TEST_CASE("automatic: an unsteady frame time is under the line too") {
    AutoRoute a;
    bool full = true;
    int changes = 0;
    // 40 a second on average, every eighth frame takes 60 ms longer.
    for (int i = 0; i < 40 * 40 && full; i++) {
        AutoRoute::Sample s;
        s.dt = i % 8 == 0 ? 0.080f : 0.020f, s.native_running = true;
        bool changed = false;
        full = a.Step(s, true, 0.0f, &changed);
        changes += changed ? 1 : 0;
    }
    CHECK_FALSE(full);
    CHECK(changes == 1);
}

TEST_CASE("automatic: video memory over the allowance is under the line") {
    Run r;
    r.Play(10, 45, true, true, 0.0f, 6800, 7290);
    CHECK(r.full);
    r.Play(AutoRoute::kDropSeconds + 1.0f, 45, true, true, 0.0f, 7400, 7290);
    CHECK_FALSE(r.full);
    CHECK(r.changes == 1);
    // Unknown numbers never count.
    Run u;
    u.Play(60, 45, true, true, 0.0f, 0, 0);
    CHECK(u.full);
}

TEST_CASE("automatic: no return inside the hold time, then a return needs the estimate over the line plus the margin") {
    Run r;
    r.Play(1, 28, true);
    REQUIRE(r.Fall(28));   // native at 28: under the line
    REQUIRE(r.changes == 1);
    // Compatibility runs at 40 in the same scene (ratio 0.7), then the scene gets light: 80 gives an estimate of 56.
    r.Play(10, 40, false);
    r.Play(AutoRoute::kHoldSeconds - 20.0f, 80, false);
    CHECK_FALSE(r.full);   // still inside the hold time
    CHECK(r.changes == 1);
    r.Play(10.0f + AutoRoute::kRiseSeconds + AutoRoute::kWindowSeconds, 80, false);
    CHECK(r.full);
    CHECK(r.changes == 2);
}

TEST_CASE("automatic: an estimate that is not over the margin never returns") {
    Run r;
    r.Play(1, 28, true);
    REQUIRE(r.Fall(28));
    r.Play(10, 40, false);               // ratio 0.7
    r.Play(400, 45, false);              // estimate 31.5: over the line, under the line plus 15 %
    CHECK_FALSE(r.full);
    CHECK(r.changes == 1);
    CHECK(r.a.Estimate() < AutoRoute::kMinFps * AutoRoute::kRiseMargin);
}

TEST_CASE("automatic: at most kMaxSwitches falls per session, then it stays on Compatibility") {
    Run r;
    for (int fall = 1; fall <= AutoRoute::kMaxSwitches; fall++) {
        r.Play(1, 20, true);
        REQUIRE(r.Fall(20));
        CHECK(r.a.Falls() == fall);
        r.Play(10, 40, false);
        r.Play(AutoRoute::kHoldSeconds + AutoRoute::kRiseSeconds + 20.0f, 120, false);
        if (fall < AutoRoute::kMaxSwitches) REQUIRE(r.full);
    }
    CHECK_FALSE(r.full);
    r.Play(600, 120, false);
    CHECK_FALSE(r.full);
    // Picking Full rate by hand (or "try again") starts the count again.
    r.a.Forgive();
    CHECK(r.Play(1, 60, false));
}

TEST_CASE("automatic: the forced-low test switch behaves as a real drop, once") {
    CHECK(AutoTestSeconds("low,15") == doctest::Approx(15));
    CHECK(AutoTestSeconds("low,") == 0);
    CHECK(AutoTestSeconds("high,15") == 0);
    CHECK(AutoTestSeconds(nullptr) == 0);
    Run r;
    r.Play(AutoRoute::kDropSeconds - 1.0f, 60, true, true, 15.0f);
    CHECK(r.full);
    r.Play(3, 60, true, true, 15.0f);
    CHECK_FALSE(r.full);
    CHECK(r.changes == 1);
    // No return inside the hold time, although the machine is fast.
    r.Play(AutoRoute::kHoldSeconds - 10.0f, 60, false, true, 15.0f);
    CHECK_FALSE(r.full);
    CHECK(r.changes == 1);
}

TEST_CASE("automatic: a session's end starts everything again") {
    Run r;
    r.Play(30, 20, true);
    REQUIRE_FALSE(r.full);
    r.a.Reset();
    CHECK(r.a.Falls() == 0);
    CHECK(r.Play(1, 60, true));
}
