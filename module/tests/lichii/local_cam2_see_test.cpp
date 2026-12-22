// Tests for ledger B092: player 2's lock framing keeps the depth probe on her (lichii/hook/coop_local_cam2_see.h).
// Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <map>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_cam2.h"
#include "coop_local_cam2_pull.h"
#include "coop_local_cam2_see.h"

namespace {

using namespace CoopLocalCam2See;

Switches On() { return Switches{}; }
Switches Off() {
    Switches s;
    s.on = false;
    return s;
}

// RC2.1's player 2 camera (rounds M8: 2.5 m, 18 degrees, eye at least 2.5 m over her feet) framing a lock on a point
// `ahead` metres in front of her, after `frames` frames; her feet at the origin, she faces +z (the target's way).
struct Framed {
    Vec3 eye{}, aim{}, feet{};
};
CoopLocalCam2::Switches Rc21Switches() {
    return CoopLocalCam2::Switches::FromEnv([](const char* n) -> const char* {
        return std::strcmp(n, "LICHII_COOP_LOCAL_CAM2_FULL_ROM") == 0 ? "0" : nullptr;
    });
}
Framed Rc21Lock(double ahead, bool adult, int frames = 45, double frame_up = 0.5) {
    CoopLocalCam2::Switches sw = Rc21Switches();   // (RC2.1's M8b geometry: 2.5 m, 18 deg, clear 2.5 m)
    CoopLocalCam2::Driver d(sw);
    Framed f;
    f.feet = {0.0, 0.0, 0.0};
    CoopLocalCam2::Out out;
    for (int i = 0; i < frames; ++i) {
        CoopLocalCam2::In in;
        in.feet = f.feet;
        in.adult = adult;
        in.game_yaw = 3.14159265358979323846;   // (player 1's camera: anything)
        in.lock = Vec3{0.0, 0.6, ahead};
        in.frame = Vec3{0.0, 0.6 + frame_up, ahead};
        in.dt = 1.0 / 30.0;
        out = d.Step(in);
    }
    REQUIRE(out.look.has_value());
    f.eye = out.look->eye;
    f.aim = out.look->target;
    return f;
}

}  // namespace

TEST_CASE("B092 the RC2.1 lock framing ray passes over her head (the cause)") {
    // A sign 4 to 6 m ahead (rc2.1r1b kid-sh-1-raise: the sign a few metres ahead of her): the centre of her part
    // (the depth probe) is no longer on her
    for (double ahead : {4.0, 6.0}) {
        const Framed f = Rc21Lock(ahead, false);
        const auto p = PassAt(f.eye, f.aim, f.feet);
        REQUIRE(p.has_value());
        CAPTURE(ahead);
        CAPTURE(p->height);
        CHECK(p->height > kKidHeight);   // (over a child's head where she stands)
        CHECK_FALSE(Sees(f.eye, f.aim, f.feet, false));
    }
}

TEST_CASE("B092 with no lock the RC2.1 camera centre is on her (the probe works while she walks)") {
    CoopLocalCam2::Driver d{CoopLocalCam2::Switches{}};
    CoopLocalCam2::Out out;
    for (int i = 0; i < 30; ++i) {
        CoopLocalCam2::In in;
        in.feet = Vec3{0.0, 0.0, 0.0};
        in.game_yaw = 0.0;
        in.dt = 1.0 / 30.0;
        out = d.Step(in);
    }
    REQUIRE(out.look.has_value());
    CHECK(Sees(out.look->eye, out.look->target, Vec3{0.0, 0.0, 0.0}, false));
    const Result r = Keep(On(), true, out.look->eye, out.look->target, Vec3{0.0, 0.0, 0.0}, false);
    CHECK_FALSE(r.acted);   // (nothing to do: the same look-at point)
    CHECK(r.aim == out.look->target);
}

TEST_CASE("B092 Keep moves the look-at point back just far enough, kid and adult") {
    for (bool adult : {false, true}) {
        for (double ahead : {2.0, 4.0, 6.0, 9.0}) {
            const Framed f = Rc21Lock(ahead, adult);
            const Result r = Keep(On(), true, f.eye, f.aim, f.feet, adult);
            CAPTURE(adult);
            CAPTURE(ahead);
            CHECK(r.sees);
            CHECK(Sees(f.eye, r.aim, f.feet, adult));
            if (r.acted) {
                CHECK_FALSE(r.saw_before);
                CHECK(r.kept >= 0.0);
                CHECK(r.kept < 1.0);
                // (just far enough: a little more of the framing step would miss her again)
                const Vec3 chest = Chest(f.feet, adult);
                const double t = std::min(1.0, r.kept + 0.02);
                const Vec3 more{chest[0] + t * (f.aim[0] - chest[0]), chest[1] + t * (f.aim[1] - chest[1]),
                                chest[2] + t * (f.aim[2] - chest[2])};
                CHECK_FALSE(Sees(f.eye, more, f.feet, adult));
                // (on the line between her chest and the framed point: still framed toward the target, never past it)
                CHECK(r.aim[2] >= chest[2] - 1e-9);
                CHECK(r.aim[2] <= f.aim[2] + 1e-9);
            } else {
                CHECK(r.saw_before);
                CHECK(r.aim == f.aim);
            }
        }
    }
}

TEST_CASE("B092 a kid lock 4 m ahead keeps some framing (not all thrown away)") {
    const Framed f = Rc21Lock(4.0, false);
    const Result r = Keep(On(), true, f.eye, f.aim, f.feet, false);
    REQUIRE(r.acted);
    CHECK(r.kept > 0.05);
    REQUIRE(r.after.has_value());
    CHECK(r.after->height <= kKidHeight - kHeadRoom + 1e-6);
    CHECK(r.after->height >= kBodyLow);
}

TEST_CASE("B092 off-switch, no lock, no feet: the look-at point as the driver made it") {
    const Framed f = Rc21Lock(4.0, false);
    const Result off = Keep(Off(), true, f.eye, f.aim, f.feet, false);
    CHECK_FALSE(off.acted);
    CHECK(off.aim == f.aim);
    const Result nolock = Keep(On(), false, f.eye, f.aim, f.feet, false);
    CHECK_FALSE(nolock.acted);
    CHECK(nolock.aim == f.aim);
    const Result nofeet = Keep(On(), true, f.eye, f.aim, std::nullopt, false);
    CHECK_FALSE(nofeet.acted);
    CHECK(nofeet.aim == f.aim);
}

TEST_CASE("B092 bad reads and an eye straight over her are left alone") {
    const Vec3 feet{0.0, 0.0, 0.0};
    const double nan = std::nan("");
    const Result r1 = Keep(On(), true, Vec3{nan, 2.0, -2.0}, Vec3{0.0, 1.0, 1.0}, feet, false);
    CHECK_FALSE(r1.acted);
    // (the eye right over her feet: the centre ray is upright, nothing to judge)
    const Result r2 = Keep(On(), true, Vec3{0.0, 3.0, 0.0}, Vec3{0.0, 0.0, 0.0}, feet, false);
    CHECK_FALSE(r2.acted);
    CHECK_FALSE(PassAt(Vec3{0.0, 3.0, 0.0}, Vec3{0.0, 0.0, 0.0}, feet).has_value());
}

TEST_CASE("B092 the ray never counts behind the eye") {
    // her feet behind the camera: the nearest point is the eye itself, which is far off her axis
    const Vec3 eye{0.0, 2.0, 0.0}, aim{0.0, 1.0, 3.0}, feet{0.0, 0.0, -3.0};
    const auto p = PassAt(eye, aim, feet);
    REQUIRE(p.has_value());
    CHECK(p->off == doctest::Approx(3.0));
    CHECK(p->height == doctest::Approx(2.0));
    CHECK_FALSE(Sees(eye, aim, feet, false));
}

TEST_CASE("B092 with the rule the depth probe sees a fence between her camera and her, without it not") {
    // The pull-in fed as the renderer would: the probe's view distance is the nearest surface along the centre ray.
    // A fence of ferns (upright, 1.65 m high: over a child's head, so it hides all of her) across the way 0.6 m behind
    // her feet, between her and her camera.
    const Framed f = Rc21Lock(4.0, false);
    const auto ray_hits_fence = [&](const Vec3& aim) -> double {   // distance to the fence along the ray, or far
        const double dz = aim[2] - f.eye[2];
        if (!(std::fabs(dz) > 1e-9)) return 1e6;
        const double s = (-0.6 - f.eye[2]) / dz;   // (the fence plane z = -0.6)
        if (!(s > 0.0)) return 1e6;
        const double y = f.eye[1] + s * (aim[1] - f.eye[1]);
        if (y < 0.0 || y > 1.65) return 1e6;
        const double dx = aim[0] - f.eye[0], dy = aim[1] - f.eye[1];
        return s * std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    REQUIRE(f.eye[2] < -0.6);   // (the eye is beyond the fence)
    const auto probe_says_hidden = [&](const Vec3& aim) {
        const double to_aim = std::sqrt(std::pow(aim[0] - f.eye[0], 2) + std::pow(aim[1] - f.eye[1], 2) + std::pow(aim[2] - f.eye[2], 2));
        // (the probe's own test: the patch nearer than the look-at point by more than kSkin)
        const double surface = std::min(ray_hits_fence(aim), to_aim);
        return surface < to_aim - CoopLocalCam2Pull::kSkin;
    };
    CHECK_FALSE(probe_says_hidden(f.aim));   // (RC2.1: the centre ray clears the fence top over her: nothing pulls in)
    const Result r = Keep(On(), true, f.eye, f.aim, f.feet, false);
    REQUIRE(r.acted);
    CHECK(probe_says_hidden(r.aim));          // (the rule: the centre ray meets the fence that hides her)
}

TEST_CASE("B092 lines: one when the rule cuts, at most every 2 s, never when off or idle") {
    const Framed f = Rc21Lock(4.0, false);
    const Result r = Keep(On(), true, f.eye, f.aim, f.feet, false);
    REQUIRE(r.acted);
    Say say;
    CHECK(say.Due(On(), r, 10.0));
    CHECK_FALSE(say.Due(On(), r, 11.0));
    CHECK(say.Due(On(), r, 12.5));
    Switches quiet;
    quiet.log = false;
    Say say2;
    CHECK_FALSE(say2.Due(quiet, r, 0.0));
    Result idle;
    CHECK_FALSE(say2.Due(On(), idle, 0.0));
    const std::string line = Line(r, false);
    CHECK(line.find("lock framing (B092)") != std::string::npos);
    CHECK(line.find("now reads") != std::string::npos);
    Say many;
    unsigned n = 0;
    for (int i = 0; i < 1000; ++i) n += many.Due(On(), r, i * 3.0) ? 1u : 0u;
    CHECK(n == kMostLines);
}

TEST_CASE("B092 switches from the environment") {
    std::map<std::string, std::string> env;
    const auto get = [&](const char* n) -> const char* {
        const auto it = env.find(n);
        return it == env.end() ? nullptr : it->second.c_str();
    };
    CHECK(Switches::FromEnv(get).on);
    CHECK(Switches::FromEnv(get).log);
    env["LICHII_COOP_LOCAL_CAM2_LOCK_SEE"] = "0";
    env["LICHII_COOP_LOCAL_CAM2_LOCK_SEE_LOG"] = "0";
    CHECK_FALSE(Switches::FromEnv(get).on);
    CHECK_FALSE(Switches::FromEnv(get).log);
    env["LICHII_COOP_LOCAL_CAM2_LOCK_SEE"] = "1";
    CHECK(Switches::FromEnv(get).on);
}

TEST_CASE("B092 after the pull-in comes in and rises, the rule (applied again) still keeps her on the centre ray") {
    // rc2.1r1b's log (lines 12664-13107): during the kid shield cell the pull-in DID see something at the lens (hidden 19,
    // held 5) and came in to 1.7 m, raised 11 to 25 degrees, around the FRAMED point: the stills then show the ground
    // ahead of her and the fence, no Saria. With the rule the pulled, raised camera still looks through her.
    for (bool adult : {false, true}) {
        const Framed f = Rc21Lock(4.0, adult);
        const Result r = Keep(On(), true, f.eye, f.aim, f.feet, adult);
        CoopLocalCam2Pull::Pull pull{CoopLocalCam2Pull::Params{}};
        const double d = std::sqrt(std::pow(r.aim[0] - f.eye[0], 2) + std::pow(r.aim[1] - f.eye[1], 2) + std::pow(r.aim[2] - f.eye[2], 2));
        CoopLocalCam2Pull::Probe probe;
        probe.part = 1;
        probe.q = {0.4f, 0.45f, 0.5f, 0.55f, 0.6f};   // (leaves at the lens: the whole patch half a metre off)
        double now = 0.0;
        Vec3 eye = f.eye, aim = r.aim;
        for (int i = 0; i < 90; ++i, now += 1.0 / 30.0) {
            if (i % 2 == 0) pull.Feed(probe, f.eye, r.aim, now);
            eye = pull.Apply(f.eye, r.aim, 1.0 / 30.0, now);
            aim = Keep(On(), true, eye, r.aim, f.feet, adult).aim;   // (the glue's second call, after the pull)
        }
        CAPTURE(adult);
        CHECK(pull.Points() >= 1);
        const double now_d = std::sqrt(std::pow(aim[0] - eye[0], 2) + std::pow(aim[1] - eye[1], 2) + std::pow(aim[2] - eye[2], 2));
        CHECK(now_d < d);                     // (it came in)
        CHECK(Sees(eye, aim, f.feet, adult));   // (and still looks through her)
    }
}

// --- v3.1 (stream item-shield): the rule follows the driver's framing as it eases out ---------------------------------

namespace {

double Dist(const Vec3& a, const Vec3& b) {
    return std::sqrt(std::pow(a[0] - b[0], 2) + std::pow(a[1] - b[1], 2) + std::pow(a[2] - b[2], 2));
}
// A lock held for frames [0, lock_end), then let go; per frame after `from`, the biggest step of the look-at point with
// the rule gated as the glue does (`framing`: the lock or the driver's FrameMix) or by the lock alone, and the driver's
// own biggest step (no rule), in metres.
struct Steps {
    double with_framing = 0.0, lock_only = 0.0, driver = 0.0;
};
Steps LockEnd(bool adult, double ahead, int lock_end = 45, int frames = 60, int from = 30) {
    CoopLocalCam2::Driver d{Rc21Switches()};
    Steps s;
    std::optional<Vec3> pa, pb, pc;
    for (int i = 0; i < frames; ++i) {
        CoopLocalCam2::In in;
        in.feet = Vec3{0.0, 0.0, 0.0};
        in.adult = adult;
        in.game_yaw = 3.14159265358979323846;
        in.dt = 1.0 / 30.0;
        if (i < lock_end) {
            in.lock = Vec3{0.0, 0.6, ahead};
            in.frame = Vec3{0.0, 1.1, ahead};
        }
        const CoopLocalCam2::Out out = d.Step(in);
        REQUIRE(out.look.has_value());
        const Vec3 a = Keep(On(), Framing(in.lock.has_value(), d.FrameMix()), out.look->eye, out.look->target, in.feet, adult).aim;
        const Vec3 b = Keep(On(), in.lock.has_value(), out.look->eye, out.look->target, in.feet, adult).aim;
        const Vec3 c = out.look->target;
        if (i > from && pa) {
            s.with_framing = std::max(s.with_framing, Dist(a, *pa));
            s.lock_only = std::max(s.lock_only, Dist(b, *pb));
            s.driver = std::max(s.driver, Dist(c, *pc));
        }
        pa = a, pb = b, pc = c;
    }
    return s;
}

}  // namespace

TEST_CASE("B092 Framing: the lock, or the driver's framing still easing out") {
    CHECK(Framing(true, 0.0));
    CHECK(Framing(false, 0.4));
    CHECK_FALSE(Framing(false, 0.0));
    CHECK_FALSE(Framing(false, std::nan("")));
}

TEST_CASE("B092 the driver's framing eases out over frames after the lock ends (FrameMix)") {
    CoopLocalCam2::Driver d{CoopLocalCam2::Switches{}};
    CoopLocalCam2::In in;
    in.feet = Vec3{0.0, 0.0, 0.0};
    in.game_yaw = 0.0;
    in.dt = 1.0 / 30.0;
    in.lock = Vec3{0.0, 0.6, 4.0};
    in.frame = Vec3{0.0, 1.1, 4.0};
    for (int i = 0; i < 20; ++i) (void)d.Step(in);
    CHECK(d.FrameMix() == doctest::Approx(1.0));
    in.lock.reset(), in.frame.reset();
    (void)d.Step(in);
    CHECK(d.FrameMix() > 0.8);   // (one frame after the lock: nearly all of the framing still there)
    for (int i = 0; i < 20; ++i) (void)d.Step(in);
    CHECK(d.FrameMix() == 0.0);
}

TEST_CASE("B092 no jump when the lock ends: the rule eases out with the framing (the cut review's probe)") {
    for (bool adult : {false, true}) {
        for (double ahead : {2.0, 4.0, 6.0, 9.0}) {
            const Steps s = LockEnd(adult, ahead);
            CAPTURE(adult);
            CAPTURE(ahead);
            CAPTURE(s.with_framing);
            CAPTURE(s.lock_only);
            CAPTURE(s.driver);
            // (never a bigger step than the driver's own easing makes, plus a little)
            CHECK(s.with_framing <= s.driver + 0.02);
        }
    }
    // (the cause it fixes: gated by the lock alone, the look-at point jumps on the frame the lock ends)
    const Steps kid4 = LockEnd(false, 4.0);
    CHECK(kid4.lock_only > kid4.driver + 0.1);
}

TEST_CASE("B092 after the framing has eased out the rule leaves the follow camera alone") {
    CoopLocalCam2::Driver d{CoopLocalCam2::Switches{}};
    CoopLocalCam2::Out out;
    CoopLocalCam2::In in;
    for (int i = 0; i < 80; ++i) {
        in = CoopLocalCam2::In{};
        in.feet = Vec3{0.0, 0.0, 0.0};
        in.game_yaw = 0.0;
        in.dt = 1.0 / 30.0;
        if (i < 30) in.lock = Vec3{0.0, 0.6, 4.0}, in.frame = Vec3{0.0, 1.1, 4.0};
        out = d.Step(in);
    }
    REQUIRE(out.look.has_value());
    CHECK(d.FrameMix() == 0.0);
    const Result r = Keep(On(), Framing(in.lock.has_value(), d.FrameMix()), out.look->eye, out.look->target, in.feet, false);
    CHECK_FALSE(r.acted);
    CHECK(r.aim == out.look->target);
}
