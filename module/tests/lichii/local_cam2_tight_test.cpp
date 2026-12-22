// SPDX-License-Identifier: GPL-3.0-or-later
// Tests for split screen's player 2 camera in tight places (lichii/hook/coop_local_cam2_tight.h; stream rc2-auto-15,
// ledger B076). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_cam2.h"
#include "coop_local_cam2_level.h"
#include "coop_local_cam2_pull.h"
#include "coop_local_cam2_tight.h"
#include "coop_local_cam2_tunnel.h"

namespace {

using namespace CoopLocalCam2Tight;
using CoopLocalCam2Pull::Params;
using CoopLocalCam2Pull::Probe;
constexpr double kDeg = kPi / 180.0;
constexpr double kDt = 1.0 / 30.0;
constexpr int kLagFrames = 4;   // (the renderer reads a probe four frames after it was drawn)

double Dist(const Vec3& a, const Vec3& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
// Degrees the eye is above the look-at point (the camera looks that far down).
double PitchDeg(const Vec3& eye, const Vec3& target) {
    return std::atan2(eye[1] - target[1], std::hypot(eye[0] - target[0], eye[2] - target[2])) / kDeg;
}
// The driver's eye: `dist` behind the look-at point (toward +z), `pitch_deg` above it.
Vec3 EyeAt(const Vec3& target, double dist, double pitch_deg) {
    return {target[0], target[1] + std::sin(pitch_deg * kDeg) * dist, target[2] + std::cos(pitch_deg * kDeg) * dist};
}
const char* (*GetFrom(const std::map<std::string, std::string>& env))(const char*) {
    static std::map<std::string, std::string> kept;
    kept = env;
    return [](const char* n) -> const char* {
        const auto it = kept.find(n);
        return it == kept.end() ? nullptr : it->second.c_str();
    };
}

// A room: her look-at point at `target`, an upright wall across the camera's line `wall` metres behind her over the
// ground (everything at z beyond it is wall; none: 1e9). The centre probe of a look: her own body's distance while the
// eye is on her side of the wall (`body`; none: she is at the look-at point), else the wall's view distance on the
// camera's line. (Her body's distance, not the look-at point's: with her body ahead of the look-at point the look-at
// point's distance would read as something in front of her; review 1's note.)
struct Room {
    Vec3 target{0, 1.35, 0};
    double wall = 1e9;   // metres over the ground from the look-at point to the wall (toward +z)
    // The other player's body as a thing that hides her (review 2: the earlier tests only had walls across the whole
    // line, so a step aside was never seen): an upright body at `him` (his feet), him_r round, him_tall high. It hides
    // her when the camera's centre line passes within him_r of its axis, between the eye and her.
    std::optional<Vec3> him;
    double him_r = 0.35, him_tall = 1.8;

    Probe Centre(const Vec3& eye, const Vec3& look_at, const std::optional<Vec3>& body = std::nullopt) const {
        const double d = Dist(eye, look_at);
        double m = body ? Dist(eye, *body) : d;
        const double clear = m;
        const double wall_z = target[2] + wall;
        if (eye[2] > wall_z && eye[2] - look_at[2] > 1e-9) m = (eye[2] - wall_z) * d / (eye[2] - look_at[2]);
        if (him && d > 1e-9) {
            const Vec3 dir{(look_at[0] - eye[0]) / d, (look_at[1] - eye[1]) / d, (look_at[2] - eye[2]) / d};
            const double hh = dir[0] * dir[0] + dir[2] * dir[2];
            if (hh > 1e-9) {
                const double u = (((*him)[0] - eye[0]) * dir[0] + ((*him)[2] - eye[2]) * dir[2]) / hh;   // (metres along the line)
                const Vec3 at{eye[0] + dir[0] * u, eye[1] + dir[1] * u, eye[2] + dir[2] * u};
                if (u > 0.0 && u < clear && std::hypot(at[0] - (*him)[0], at[2] - (*him)[2]) < him_r && at[1] >= (*him)[1] &&
                    at[1] <= (*him)[1] + him_tall)
                    m = std::min(m, std::max(u - him_r, 0.05));
            }
        }
        Probe p;
        const float f = static_cast<float>(m);
        p.q = {f, f, f, f, f};
        p.part = 1;
        return p;
    }
};

// The calc thread's frames: a probe of the look given kLagFrames ago is fed, then the frame's eye is asked for.
struct Sim {
    Guard guard;
    Room room;
    double full = 3.8, pitch_deg = 6.0;
    std::optional<Vec3> body;   // (none: the look-at point is her)
    std::optional<Vec3> other;
    int lag_frames = kLagFrames;
    bool probes = true;
    bool tell_apply = true;     // the other player's place is handed to Apply as well as to Feed
    double other_top = kMoverTall;   // how tall his body is told to be (Apply's other_top)
    int frame = 0;
    std::deque<std::array<Vec3, 2>> looks;
    Vec3 eye{};
    double most_step = 0.0;   // the eye's largest move in one frame

    explicit Sim(Switches s = {}, Params p = {}) : guard(s, p) {}
    Vec3 Driven() const { return EyeAt(room.target, full, pitch_deg); }
    Vec3 Step() {
        const double now = frame * kDt;
        if (probes && static_cast<int>(looks.size()) >= lag_frames && lag_frames >= 0) {
            const auto& l = looks[looks.size() - static_cast<std::size_t>(std::max(lag_frames, 1))];
            guard.Feed(room.Centre(l[0], l[1], body), now, other);
        }
        const Vec3 out = guard.Apply(Driven(), room.target, body, kDt, now, tell_apply ? other : std::nullopt, other_top);
        if (frame > 0) most_step = std::max(most_step, Dist(out, eye));
        eye = out;
        looks.push_back({out, room.target});
        if (looks.size() > 64) looks.pop_front();
        frame++;
        return out;
    }
    void Run(double seconds) {
        for (int i = 0, n = static_cast<int>(std::lround(seconds / kDt)); i < n; i++) Step();
    }
    double Away() const { return Dist(eye, room.target); }
};

}  // namespace

TEST_CASE("cam2 tight switches, defaults, off and ranges") {
    const Switches d = Switches::FromEnv(GetFrom({}));
    CHECK(d.on);
    CHECK(d.low);
    CHECK(d.rise);
    CHECK(d.lens);
    CHECK_FALSE(d.flip_y);
    CHECK(d.body);
    CHECK(d.min_dist == doctest::Approx(0.9));
    CHECK(d.remember_s == doctest::Approx(10.0));
    CHECK(d.hold_s == doctest::Approx(60.0));
    CHECK(d.lag_s == doctest::Approx(0.12));
    CHECK(d.linger_s == doctest::Approx(3.0));
    CHECK(Switches::FromEnv(GetFrom({{"LICHII_COOP_LOCAL_CAM2_TIGHT_LINGER", "0"}})).linger_s == doctest::Approx(0.0));
    CHECK(Switches::FromEnv(GetFrom({{"LICHII_COOP_LOCAL_CAM2_TIGHT_LINGER", "8"}})).linger_s == doctest::Approx(8.0));
    CHECK(Switches::FromEnv(GetFrom({{"LICHII_COOP_LOCAL_CAM2_TIGHT_LINGER", "99"}})).linger_s == doctest::Approx(3.0));
    const Switches o = Switches::FromEnv(GetFrom({{"LICHII_COOP_LOCAL_CAM2_TIGHT", "0"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_LOW", "0"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_RISE", "0"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_LENS", "0"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_FLIP_Y", "1"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_BODY", "0"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_MIN", "1.2"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_REMEMBER", "30"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_HOLD", "60"},
                                                  {"LICHII_COOP_LOCAL_CAM2_TIGHT_LAG", "0"}}));
    CHECK_FALSE(o.on);
    CHECK_FALSE(o.low);
    CHECK_FALSE(o.rise);
    CHECK_FALSE(o.lens);
    CHECK(o.flip_y);
    CHECK_FALSE(o.body);
    CHECK(Switches::FromEnv(GetFrom({{"LICHII_COOP_LOCAL_CAM2_TIGHT_BODY", "1"}})).body);
    CHECK(o.min_dist == doctest::Approx(1.2));
    CHECK(o.remember_s == doctest::Approx(30.0));
    CHECK(o.hold_s == doctest::Approx(60.0));
    CHECK(o.lag_s == doctest::Approx(0.0));
    // out of range or not a number: the default
    const Switches bad = Switches::FromEnv(GetFrom({{"LICHII_COOP_LOCAL_CAM2_TIGHT_MIN", "0.1"},
                                                    {"LICHII_COOP_LOCAL_CAM2_TIGHT_REMEMBER", "1"},
                                                    {"LICHII_COOP_LOCAL_CAM2_TIGHT_HOLD", "9000"},
                                                    {"LICHII_COOP_LOCAL_CAM2_TIGHT_LAG", "x"}}));
    CHECK(bad.min_dist == doctest::Approx(0.9));
    CHECK(bad.remember_s == doctest::Approx(10.0));
    CHECK(bad.hold_s == doctest::Approx(60.0));
    CHECK(bad.lag_s == doctest::Approx(0.12));
    // The guard is off with its own switch, and when round M10's pull was asked for by name.
    CHECK(Guard(d).On());
    CHECK_FALSE(Guard(o).On());
    Params m10;
    m10.ease = false;
    CHECK_FALSE(Guard(d, m10).On());
}

TEST_CASE("cam2 tight, nothing in the way, the driver's own eye bit for bit") {
    Sim sim;
    for (int i = 0; i < 90; i++) {
        const Vec3 out = sim.Step();
        CHECK(out == sim.Driven());
    }
    CHECK_FALSE(sim.guard.Active());
    CHECK(sim.guard.Points() == 0);
    CHECK(sim.guard.Probes() > 80);
    CHECK(sim.guard.Hidden() == 0);
}

TEST_CASE("cam2 tight, a guard switched off takes no probe and leaves the eye alone") {
    Switches off;
    off.on = false;
    Sim sim(off);
    sim.room.wall = 2.0;
    sim.Run(2.0);
    CHECK(sim.eye == sim.Driven());
    CHECK(sim.guard.Probes() == 0);
    CHECK(sim.guard.Points() == 0);
}

TEST_CASE("cam2 tight, a wall behind her, the camera comes in along its own line, eased, and does not rise") {
    Sim sim;
    sim.room.wall = 2.5 * std::cos(6.0 * kDeg);   // (2.5 m from the look-at point on the camera's line)
    sim.Run(0.1);
    CHECK(sim.eye == sim.Driven());   // (not at once: hidden for kConfirmS first)
    sim.Run(2.0);
    CHECK(sim.guard.Active());
    CHECK(sim.guard.Points() == 1);
    // In front of the wall by the margin, on the same line (the same pitch), never up.
    CHECK(sim.Away() == doctest::Approx(2.5 - CoopLocalCam2Pull::kMargin).epsilon(0.03));
    CHECK(PitchDeg(sim.eye, sim.room.target) == doctest::Approx(6.0).epsilon(0.01));
    CHECK(sim.guard.Raised() == 0.0);
    CHECK(sim.guard.Lowered() == 0.0);
    CHECK(sim.eye[2] < sim.room.target[2] + sim.room.wall);
    CHECK(sim.most_step < 0.45);   // (eased: no jump of the whole 1.6 m in one frame)
    // The wall goes (she walked out of the door): back out, slowly, to the driver's own eye.
    sim.room.wall = 1e9;
    sim.guard.Reset();
    sim.Run(3.0);
    CHECK(sim.eye == sim.Driven());
}

TEST_CASE("cam2 tight, B076, RC2's pull kept 1.7 m and rose into the props, the guard comes nearer and lower instead") {
    // Round M8's camera (the level camera off): 2.5 m, 34 degrees down, look-at point 1.1 m over a child's feet. A wall
    // 1.3 m behind her on the camera's line (Link's house).
    const Vec3 target{0, 1.1, 0};
    const double wall_on_line = 1.3;
    const Vec3 driven = EyeAt(target, 2.5, 34.0);
    // RC2: the point kept at the wall, then eased to its end.
    CoopLocalCam2Pull::Pull old{Params{}};
    const Vec3 at_wall = EyeAt(target, wall_on_line, 34.0);
    Probe hidden;
    const float m = static_cast<float>(2.5 - wall_on_line);
    hidden.q = {m, m, m, m, m}, hidden.part = 1;
    for (int i = 0; i < 10; i++) old.Feed(hidden, driven, target, i * 0.05);
    Vec3 rc2 = driven;
    for (int i = 0; i < 90; i++) rc2 = old.Apply(driven, target, kDt, 0.5 + i * kDt);
    CHECK(Dist(rc2, target) == doctest::Approx(1.7).epsilon(0.01));
    CHECK(old.Lift() / kDeg > 20.0);
    CHECK(PitchDeg(rc2, target) > 55.0);         // (looking nearly straight down on her)
    CHECK(rc2[1] - (target[1] - 1.1) > 2.4);     // (2.4 m or more over her feet: among the lamp and the shelf)
    (void)at_wall;

    Sim sim;
    sim.room.target = target;
    sim.full = 2.5, sim.pitch_deg = 34.0;
    sim.room.wall = wall_on_line * std::cos(34.0 * kDeg);
    sim.Run(3.0);
    CHECK(sim.guard.Active());
    CHECK(sim.guard.Raised() == 0.0);
    CHECK(sim.guard.Lowered() / kDeg > 10.0);
    CHECK(PitchDeg(sim.eye, target) < 20.0);                 // (over her shoulder, not down on her head)
    CHECK(PitchDeg(sim.eye, target) >= 14.0 - 0.01);         // (never under the low look)
    CHECK(sim.eye[1] - (target[1] - 1.1) < 1.6);             // (under the props: 1.6 m over her feet at most)
    CHECK(sim.eye[2] < target[2] + sim.room.wall - 0.2);     // (in front of the wall)
    CHECK(sim.eye[2] - target[2] > 0.7);                     // (and still behind her)
    CHECK(sim.most_step < 0.45);
}

TEST_CASE("cam2 tight, the three fixes together in Link's house: behind her, level, under the props") {
    // The driver with the level camera (B079), started behind her own facing (B078), the guard on top (B076). She
    // stands 1.3 m in front of a wall (on the camera's line), facing away from it (+z is behind her).
    const auto get = [](const char*) -> const char* { return nullptr; };
    CoopLocalCam2::Driver driver{CoopLocalCam2Level::Apply(CoopLocalCam2::Switches::FromEnv(get), get)};
    Guard guard;
    const Vec3 feet{4.0, 110.0, -7.0};
    Room room;
    room.target = {feet[0], feet[1] + 1.35, feet[2]};
    room.wall = 1.3 * std::cos(6.0 * kDeg);
    std::deque<CoopLocalCam2::Look> looks;
    CoopLocalCam2::Look look{};
    for (int i = 0; i < 120; i++) {
        const double now = i * kDt;
        CoopLocalCam2::In in;
        in.feet = feet;
        in.game_yaw = 2.0;   // (player 1's camera looks another way)
        in.own_yaw = 0.0;    // (behind her: the eye toward +z)
        in.settle_s = 0.75;
        in.dt = kDt;
        CoopLocalCam2::Out out = driver.Step(in);
        REQUIRE(out.look.has_value());
        if (out.restarted) guard.Reset();
        if (static_cast<int>(looks.size()) >= kLagFrames) {
            const auto& old = looks[looks.size() - kLagFrames];
            guard.Feed(room.Centre(old.eye, old.target), now, std::nullopt);
        }
        out.look->eye = guard.Apply(out.look->eye, out.look->target, BodyOf(in.feet, false), kDt, now);
        look = *out.look;
        looks.push_back(look);
    }
    CHECK(guard.Active());
    CHECK(look.eye[2] > feet[2] + 0.7);                           // behind her (not at player 1's side)
    CHECK(look.eye[2] < feet[2] + room.wall - 0.2);               // in front of the wall
    CHECK(std::fabs(look.eye[0] - feet[0]) < 0.05);
    CHECK(look.eye[1] - feet[1] < 1.7);                           // under the props (RC2: 2.6 m up)
    CHECK(look.eye[1] - feet[1] > 1.3);
    CHECK(PitchDeg(look.eye, look.target) < 10.0);                // level (RC2: 60 degrees down)
    CHECK(guard.Raised() == 0.0);
}

TEST_CASE("cam2 tight, the lowering can be switched off, the camera then only comes nearer") {
    Switches s;
    s.low = false;
    Sim sim(s);
    sim.room.target = {0, 1.1, 0};
    sim.full = 2.5, sim.pitch_deg = 34.0;
    sim.room.wall = 1.3 * std::cos(34.0 * kDeg);
    sim.Run(3.0);
    CHECK(sim.guard.Lowered() == 0.0);
    CHECK(sim.guard.Raised() == 0.0);
    CHECK(PitchDeg(sim.eye, sim.room.target) == doctest::Approx(34.0).epsilon(0.01));
    CHECK(sim.Away() == doctest::Approx(1.0).epsilon(0.03));
}

TEST_CASE("cam2 tight, her back to the wall, up only as the last resort and never past 60 degrees") {
    Sim sim;
    sim.room.wall = 0.9 * std::cos(6.0 * kDeg);   // (0.9 m on the line: even the nearest place is in the wall's margin)
    sim.Run(3.0);
    CHECK(sim.guard.Active());
    CHECK(sim.guard.Raised() / kDeg > 30.0);
    CHECK(PitchDeg(sim.eye, sim.room.target) <= 60.0 + 0.01);
    CHECK(sim.Away() == doctest::Approx(0.9).epsilon(0.02));                      // (the nearest distance is kept)
    CHECK(sim.eye[2] - sim.room.target[2] <= sim.room.wall - 0.25);               // (the wall's margin over the ground)
    CHECK(sim.eye[1] - sim.room.target[1] < 0.8);                                 // (over her own head, no higher)
    // A wall 0.5 m behind her: the steepest look, no more. (Nearer than kSkin, 0.45 m, the centre probe reads it as her
    // own body and nothing happens: the limit the header names.)
    Sim tight;
    tight.room.wall = 0.5;
    tight.Run(3.0);
    CHECK(PitchDeg(tight.eye, tight.room.target) == doctest::Approx(60.0).epsilon(0.01));
    // Switched off (or LICHII_COOP_LOCAL_CAM2_LIFT=0): never up.
    for (int which = 0; which < 2; which++) {
        Switches s;
        Params p;
        if (which == 0) s.rise = false;
        else p.lift = false;
        Sim flat(s, p);
        flat.room.wall = 0.9 * std::cos(6.0 * kDeg);
        flat.Run(3.0);
        CHECK(flat.guard.Raised() == 0.0);
        CHECK(PitchDeg(flat.eye, flat.room.target) == doctest::Approx(6.0).epsilon(0.01));
        CHECK(flat.Away() == doctest::Approx(0.9).epsilon(0.02));
    }
}

TEST_CASE("cam2 tight, the nearest distance is the switch's, never nearer than it and never past her") {
    for (const double min : {0.6, 0.9, 1.4}) {
        Switches s;
        s.min_dist = min, s.rise = false;
        Sim sim(s);
        sim.room.wall = 0.6;
        for (int i = 0; i < 120; i++) {
            sim.Step();
            CHECK(sim.Away() >= min - 1e-6);
            CHECK(sim.eye[2] > sim.room.target[2]);
        }
        CHECK(sim.Away() == doctest::Approx(min).epsilon(0.02));
    }
    // A minimum over the comfortable one changes nothing: the comfortable one is the nearest then.
    Switches s;
    s.min_dist = 1.7;
    Params p;
    p.min_dist = 1.2;
    s.rise = false;
    Sim sim(s, p);
    sim.room.wall = 0.6;
    sim.Run(3.0);
    CHECK(sim.Away() == doctest::Approx(1.2).epsilon(0.02));
    // The limit: a wall nearer behind her than her own body's skin is not seen at all.
    Sim skin;
    skin.room.wall = 0.3;
    skin.Run(3.0);
    CHECK(skin.guard.Hidden() == 0);
    CHECK(skin.eye == skin.Driven());
}

TEST_CASE("cam2 tight, the camera stops at the wall whatever the probe's true age, nothing is placed while it comes in") {
    // The wall 2.0 m behind her on the line: the camera should end 1.7 m from her (the margin in front of it).
    const double wall_on_line = 2.0;
    for (const int lag : {1, 2, 4, 6, 8}) {   // (frames the probe is old; the estimate is 0.12 s, between 3 and 4)
        CAPTURE(lag);
        Sim sim;
        sim.lag_frames = lag;
        sim.room.wall = wall_on_line * std::cos(6.0 * kDeg);
        sim.Run(3.0);
        CHECK(sim.Away() == doctest::Approx(wall_on_line - CoopLocalCam2Pull::kMargin).epsilon(0.03));
        CHECK(sim.guard.Points() >= 1);
        if (lag >= 4) CHECK(sim.guard.Unsteady() > 0);   // (old probes of the way in came, and were not placed)
    }
}

TEST_CASE("cam2 tight, a probe is placed with the look of its own frame, not the newest") {
    // She stood at A, then is 2 m to the side at B (a quick side step). Probes of frames drawn at A still come for a
    // moment: RC2 placed their hidden spot on B's line, where nothing is.
    const Vec3 a{0, 1.35, 0}, b{2.0, 1.35, 0};
    for (const bool history : {true, false}) {
        CAPTURE(history);
        Switches s;
        if (!history) s.lag_s = 0.0;
        Guard g(s);
        Probe hidden;
        hidden.q = {1.3f, 1.3f, 1.3f, 1.3f, 1.3f}, hidden.part = 1;   // (something 1.3 m in front of the camera, at A)
        Probe clear;
        clear.q = {3.8f, 3.8f, 3.8f, 3.8f, 3.8f}, clear.part = 1;
        Vec3 eye{};
        for (int i = 0; i < 60; i++) {
            const double now = i * kDt;
            const Vec3& target = i < 20 ? a : b;                      // (at B from frame 20 on)
            g.Feed(i >= 15 && i < 23 ? hidden : clear, now, std::nullopt);   // (frames 15 to 22: probes of A's last frames)
            eye = g.Apply(EyeAt(target, 3.8, 6.0), target, std::nullopt, kDt, now);
        }
        if (history) {
            CHECK(eye == EyeAt(b, 3.8, 6.0));   // (the spot is on A's line: B's camera is not moved)
            CHECK(g.Points() == 1);
        } else {
            CHECK(Dist(eye, b) < 3.0);          // (as RC2: B's camera pulled in for nothing)
        }
    }
}

TEST_CASE("cam2 tight, a point is remembered 10 s after it stops blocking, one at the other player only 3 s") {
    Sim sim;
    sim.room.wall = 2.5 * std::cos(6.0 * kDeg);
    sim.Run(1.5);
    REQUIRE(sim.guard.Points() == 1);
    // She turns her camera a quarter round (the stick): the point is off the line now, the camera goes back out.
    const auto side = [&](double seconds) {
        Vec3 out{};
        for (int i = 0, n = static_cast<int>(std::lround(seconds / kDt)); i < n; i++) {
            const double now = sim.frame * kDt;
            sim.guard.Feed(sim.room.Centre({3.8, 1.35, 0}, sim.room.target), now, sim.other);   // (clear: her body)
            out = sim.guard.Apply({3.8, 1.75, 0}, sim.room.target, std::nullopt, kDt, now);
            sim.frame++;
        }
        return out;
    };
    side(5.0);
    CHECK(sim.guard.Points() == 1);   // (RC2 forgot it after 3 s)
    // Back behind her within the 10 s: it blocks again at once, with no new probe needed.
    sim.probes = false;
    sim.Step();
    sim.probes = true;
    sim.Run(1.0);
    CHECK(sim.Away() < 2.4);
    // Off the line for more than 10 s: forgotten.
    side(11.0);
    CHECK(sim.guard.Points() == 0);

    // The other player walked through her picture (the hidden spot is at his feet): 3 s.
    Sim mover;
    mover.room.wall = 2.5 * std::cos(6.0 * kDeg);
    mover.other = Vec3{0, 0, 2.5 * std::cos(6.0 * kDeg)};
    mover.Run(1.5);
    REQUIRE(mover.guard.Points() == 1);
    for (int i = 0; i < 100; i++) {   // (3.3 s with the camera turned away)
        const double now = mover.frame * kDt;
        mover.guard.Apply({3.8, 1.75, 0}, mover.room.target, std::nullopt, kDt, now);
        mover.guard.Feed(mover.room.Centre({3.8, 1.35, 0}, mover.room.target), now, mover.other);
        mover.frame++;
    }
    CHECK(mover.guard.Points() == 0);
}

// Review 1, blocker 1 (ledger B076): player 1 stood on her camera's line and left, and she stood still: her camera
// stayed in for the hold time (64 s measured), because its line never left his old spot.
TEST_CASE("cam2 tight, B076, the other player leaves her line while her camera rests, her camera is back out within 5 s") {
    for (const double stay : {0.5, 2.0}) {
        for (const bool tell_apply : {true, false}) {   // (false: only Feed is told where he is, as the review's own run)
            CAPTURE(stay);
            CAPTURE(tell_apply);
            Sim sim;
            sim.tell_apply = tell_apply;
            sim.Run(1.0);
            REQUIRE(sim.eye == sim.Driven());
            // He stands 2 m behind her, on her camera's line (his body hides her from there).
            sim.room.wall = 2.0;
            sim.other = Vec3{0, 0, 2.0};
            sim.Run(stay);
            REQUIRE(sim.guard.Points() == 1);
            REQUIRE(sim.guard.MoverPoints() == 1);
            REQUIRE(sim.guard.Active());
            REQUIRE(sim.Away() < 3.7);
            // He walks off to the side at 3 m/s. She and her camera do not move: its line still passes through the spot.
            sim.room.wall = 1e9;
            double out_at = -1.0, most_step = 0.0;
            for (int i = 0; i < 150; i++) {   // (5 s, the matrix step's time)
                (*sim.other)[0] += 3.0 * kDt;
                const Vec3 before = sim.eye;
                sim.Step();
                most_step = std::max(most_step, Dist(before, sim.eye));
                if (i == 30) CHECK(sim.guard.Points() == 0);   // (1 s: gone 0.3 s after he was 1.2 m from it)
                if (out_at < 0.0 && !sim.guard.Active()) out_at = (i + 1) * kDt;
            }
            CHECK(out_at > 0.0);
            CHECK(out_at < 4.0);                 // (about 3 s: no linger for a point of his)
            CHECK(sim.eye == sim.Driven());      // (the driver's own eye again, bit for bit)
            CHECK(most_step < 0.2);              // (eased)
        }
    }
}

TEST_CASE("cam2 tight, B076, while the other player stands on her line his point stays, and a wall's point is not his") {
    {   // He stays: he hides her, the camera stays in front of him.
        Sim sim;
        sim.room.wall = 2.0;
        sim.other = Vec3{0, 0, 2.0};
        sim.Run(10.0);
        CHECK(sim.guard.Points() == 1);
        CHECK(sim.guard.MoverPoints() == 1);
        CHECK(sim.guard.Active());
        CHECK(sim.Away() < 2.0);
    }
    {   // A wall, and he walks about far from it: the wall's point is kept.
        Sim sim;
        sim.room.wall = 2.5 * std::cos(6.0 * kDeg);
        sim.other = Vec3{5, 0, 5};
        for (int i = 0; i < 300; i++) {
            (*sim.other)[0] = 5.0 + 3.0 * std::sin(i * kDt);
            sim.Step();
        }
        CHECK(sim.guard.Points() == 1);
        CHECK(sim.guard.MoverPoints() == 0);
        CHECK(sim.Away() < 2.4);
    }
    {   // His place is not known any more (no first Link read): nothing can be told, the old rules hold the point.
        Sim sim;
        sim.room.wall = 2.0;
        sim.other = Vec3{0, 0, 2.0};
        sim.Run(1.0);
        REQUIRE(sim.guard.MoverPoints() == 1);
        sim.room.wall = 1e9;
        sim.other.reset();
        sim.Run(5.0);
        CHECK(sim.guard.Points() == 1);
    }
    {   // He stood at a real wall when it was first seen, then left: the point goes, the wall is seen again and is kept
        // as a wall's from then on (once out and in, then it stays).
        Sim sim;
        sim.room.wall = 2.5 * std::cos(6.0 * kDeg);
        sim.other = Vec3{0, 0, sim.room.wall};
        sim.Run(1.5);
        REQUIRE(sim.guard.MoverPoints() == 1);
        bool dropped = false;
        double farthest = 0.0;
        for (int i = 0; i < 240; i++) {
            (*sim.other)[0] += 3.0 * kDt;
            sim.Step();
            dropped = dropped || sim.guard.Points() == 0;
            farthest = std::max(farthest, sim.Away());
        }
        CHECK(dropped);
        CHECK(farthest < 3.3);   // (it did not go all the way out before the wall was seen again)
        CHECK(sim.guard.Points() == 1);
        CHECK(sim.guard.MoverPoints() == 0);
        CHECK(sim.Away() < 2.4);
        const std::uint64_t held = sim.guard.Held();
        sim.Run(10.0);           // (and now it stays: no more going out and in)
        CHECK(sim.guard.Points() == 1);
        CHECK(sim.guard.Held() == held);
        CHECK(sim.Away() < 2.4);
    }
}

TEST_CASE("cam2 tight, B076, a wall's point stays a wall's when the other player comes to stand at it later") {
    Sim sim;
    sim.room.wall = 2.5 * std::cos(6.0 * kDeg);
    sim.other = Vec3{6, 0, 6};                     // (far off when the wall is first seen)
    bool came = false;
    std::uint64_t held_then = 0;
    for (int i = 0; i < 90; i++) {
        sim.Step();
        if (!came && sim.guard.Points() == 1) {    // (the wall's point is kept: now he walks up to that very spot)
            came = true, held_then = sim.guard.Held();
            sim.other = Vec3{0, 0, sim.room.wall};
        }
    }
    REQUIRE(came);
    CHECK(sim.guard.Held() > held_then);           // (it was seen again with him standing at it)
    CHECK(sim.guard.Points() == 1);
    CHECK(sim.guard.MoverPoints() == 0);
    // He leaves: nothing changes, the wall is still there.
    for (int i = 0; i < 150; i++) {
        (*sim.other)[0] += 3.0 * kDt;
        sim.Step();
        CHECK(sim.guard.Points() == 1);
    }
    CHECK(sim.Away() < 2.4);
}

// Review 2, blocker 1 (ledger B076): he takes ONE step aside (0.5 to 1.1 m) and stands there. His body no longer hides
// her, but he was still within 1.2 m of his point, which her resting camera's line still passed through: 60 s (RC2: 20).
// Here he is a body (Room::him), not a wall across the whole line, so the probe sees exactly what his body hides.
TEST_CASE("cam2 tight, B076, the other player takes one step aside and stays, her camera at rest is back out within 5 s") {
    for (const double side : {0.5, 0.7, 0.9, 1.1, 1.3, 2.0, 8.0}) {
        for (const double sign : {1.0, -1.0}) {
            for (const bool tell_apply : {true, false}) {
                CAPTURE(side);
                CAPTURE(sign);
                CAPTURE(tell_apply);
                Sim sim;
                sim.tell_apply = tell_apply;
                sim.Run(1.0);
                REQUIRE(sim.eye == sim.Driven());
                const auto place = [&](const Vec3& p) { sim.other = p, sim.room.him = p; };
                place({0, 0, 2.0});   // (2 m behind her, on her camera's line: his body hides her)
                sim.Run(2.0);
                REQUIRE(sim.guard.MoverPoints() >= 1);
                REQUIRE(sim.guard.Points() == sim.guard.MoverPoints());
                REQUIRE(sim.guard.Active());
                REQUIRE(sim.Away() < 3.0);
                // One step to the side (0.2 s), then he stands. She and her camera do not move.
                double out_at = -1.0, most_step = 0.0;
                bool back_in = false;
                for (int i = 0; i < 300; i++) {   // (10 s)
                    const double u = std::min(1.0, (i + 1) * kDt / 0.2);
                    place({sign * side * u, 0, 2.0});
                    const Vec3 before = sim.eye;
                    sim.Step();
                    most_step = std::max(most_step, Dist(before, sim.eye));
                    if (out_at < 0.0 && !sim.guard.Active()) out_at = (i + 1) * kDt;
                    back_in = back_in || (out_at >= 0.0 && sim.guard.Active());
                }
                CHECK(out_at > 0.0);
                CHECK(out_at < 5.0);                 // (the matrix step's time; about 2.2 s)
                CHECK_FALSE(back_in);                // (and it stays out: beside her line he hides nothing)
                CHECK(sim.guard.Points() == 0);
                CHECK(sim.eye == sim.Driven());      // (the driver's own eye again, bit for bit)
                CHECK(most_step < 0.2);              // (eased)
            }
        }
    }
}

TEST_CASE("cam2 tight, B076, while the other player shuffles on her line his point stays and her camera stays in") {
    // A shuffle of 0.2 m across her line, along it, and both (a turn on the spot, a step to a chest and back).
    for (const auto& way : {std::array<double, 2>{1.0, 0.0}, std::array<double, 2>{0.0, 1.0}, std::array<double, 2>{0.7, 0.7}}) {
        for (const bool tell_apply : {true, false}) {
            CAPTURE(way[0]);
            CAPTURE(way[1]);
            CAPTURE(tell_apply);
            Sim sim;
            sim.tell_apply = tell_apply;
            const auto place = [&](const Vec3& p) { sim.other = p, sim.room.him = p; };
            place({0, 0, 2.0});
            sim.Run(2.0);
            REQUIRE(sim.guard.Active());
            int out_frames = 0;
            double farthest = 0.0;
            for (int i = 0; i < 600; i++) {   // (20 s, back and forth once a second)
                const double w = 0.2 * std::sin(2.0 * kPi * i * kDt);
                place({way[0] * w, 0, 2.0 + way[1] * w});
                sim.Step();
                if (!sim.guard.Active()) out_frames++;
                farthest = std::max(farthest, sim.Away());
            }
            CHECK(out_frames == 0);
            CHECK(sim.guard.MoverPoints() >= 1);
            CHECK(farthest < 2.0);   // (in front of him all the while)
        }
    }
}

// The other side of "aside": a body the probe still sees hide her, beside her line (here wider than the guard's
// kMoverClear: a model of a probe that disagrees with the guard's idea of his size). His point must not go and come
// back every second.
TEST_CASE("cam2 tight, B076, beside her line where the probe still sees him hide her, his point stays") {
    {   // Her camera cannot get past him (he stands 0.8 m behind her, nearer than the nearest minimum): the probe sees
        // him all the while, and while it does his points stay.
        for (const double r : {0.55, 0.35}) {
            CAPTURE(r);
            Switches sw;
            sw.rise = false;
            Sim sim(sw);
            sim.room.him_r = r, sim.room.him_tall = 3.0;
            const auto place = [&](const Vec3& p) { sim.other = p, sim.room.him = p; };
            place({0, 0, 0.8});
            sim.Run(3.0);
            REQUIRE(sim.guard.MoverPoints() >= 1);
            REQUIRE(sim.Away() < 1.2);
            int none = 0;
            double out_at = -1.0;
            for (int i = 0; i < 300; i++) {
                place({std::min(1.0, (i + 1) * kDt / 0.2) * 0.5, 0, 0.8});
                sim.Step();
                if (sim.guard.Points() == 0) none++;
                if (out_at < 0.0 && !sim.guard.Active()) out_at = (i + 1) * kDt;
            }
            if (r > 0.5) {   // (0.5 m aside, a 0.55 m body: still in her way)
                CHECK(none == 0);
                CHECK(sim.guard.Active());
                CHECK(sim.Away() < 1.2);
            } else {         // (a 0.35 m body 0.5 m aside: clear, back out)
                CHECK(out_at > 0.0);
                CHECK(out_at < 5.0);
            }
        }
    }
    {   // Her camera in front of him (he is 2 m behind her): the probe cannot see him from there. Once his point is gone
        // the camera eases out, sees him hide her again, and keeps a new point where he stands now: then it stays.
        Sim sim;
        sim.room.him_r = 0.55;
        const auto place = [&](const Vec3& p) { sim.other = p, sim.room.him = p; };
        place({0, 0, 2.0});
        sim.Run(2.0);
        REQUIRE(sim.guard.Active());
        int drops = 0;
        bool had = true;
        for (int i = 0; i < 600; i++) {   // (20 s)
            place({std::min(1.0, (i + 1) * kDt / 0.2) * 0.5, 0, 2.0});
            sim.Step();
            const bool has = sim.guard.Points() > 0;
            if (had && !has) drops++;
            had = has;
        }
        CHECK(drops <= 1);
        CHECK(sim.guard.MoverPoints() >= 1);
        CHECK(sim.guard.Active());
        CHECK(sim.Away() < 2.0);
    }
}

// His place in the probe's own frame: a probe is about 0.12 s old, and at a run he is 0.8 m further on by then. Told
// his place now, a point at his body read as a wall's (more than kMoverNear from him), and a wall's point is kept 10 s
// after it stops blocking and 60 s while it blocks.
TEST_CASE("cam2 tight, B076, he runs up her line toward her and steps aside, his points are his and go") {
    for (const bool tell_apply : {true, false}) {
        CAPTURE(tell_apply);
        Sim sim;
        sim.tell_apply = tell_apply;
        // (the probe sees his body where it was in the probe's own frame, kLagFrames ago; the guard is told where he
        //  is now, as LocalAltStep tells it)
        std::deque<Vec3> past;
        const auto place = [&](const Vec3& p) {
            past.push_back(p);
            if (past.size() > static_cast<std::size_t>(kLagFrames) + 1) past.pop_front();
            sim.other = p, sim.room.him = past.front();
        };
        sim.Run(1.0);
        // He runs up her camera's line from far behind it at 6 m/s and stops 1.5 m behind her.
        double z = 8.0;
        for (int i = 0; i < 90; i++) {
            z = std::max(1.5, z - 6.0 * kDt);
            place({0, 0, z});
            sim.Step();
            CHECK(sim.guard.Points() == sim.guard.MoverPoints());   // (every point at his body is his, at every frame)
        }
        REQUIRE(sim.guard.Points() >= 1);
        REQUIRE(sim.guard.Active());
        // One step aside (1 m), then he stands.
        double out_at = -1.0;
        for (int i = 0; i < 300; i++) {
            place({std::min(1.0, (i + 1) * kDt / 0.3) * 1.0, 0, 1.5});
            sim.Step();
            if (out_at < 0.0 && !sim.guard.Active()) out_at = (i + 1) * kDt;
        }
        CHECK(out_at > 0.0);
        CHECK(out_at < 5.0);
        CHECK(sim.guard.Points() == 0);
    }
}

// The guard's own measure of "can he hide her": his body's upright axis against her camera's line (her body to the
// full-distance eye), with the probe seeing nothing, so only the rule decides.
TEST_CASE("cam2 tight, B076, his body against her line, just inside kMoverClear keeps his point, just outside drops it, along it stays") {
    Sim sim;
    const auto place = [&](const Vec3& p) { sim.other = p, sim.room.him = p; };
    place({0, 0, 2.0});
    sim.Run(2.0);
    REQUIRE(sim.guard.MoverPoints() >= 1);
    sim.room.him.reset();
    const auto hold = [&](Sim w, const Vec3& at) {
        for (int i = 0; i < 150; i++) w.other = at, w.Step();
        return w.guard.MoverPoints();
    };
    CHECK(hold(sim, {kMoverClear - 0.01, 0, 2.0}) >= 1);
    CHECK(hold(sim, {-(kMoverClear - 0.01), 0, 2.0}) >= 1);
    CHECK(hold(sim, {kMoverClear + 0.01, 0, 2.0}) == 0);
    CHECK(hold(sim, {-(kMoverClear + 0.01), 0, 2.0}) == 0);
    // On her line, a step nearer to her or further from her: his body still crosses her line, he still hides her.
    CHECK(hold(sim, {0, 0, 1.4}) >= 1);
    CHECK(hold(sim, {0, 0, 2.8}) >= 1);
    // Beside her line, but by less than kMoverStep from where he stood when it was kept (he stood beside it then):
    // stays. (A point kept with him 0.3 m aside, then 0.12 m further.)
    Sim side;
    side.room.him_r = 0.45;
    side.other = Vec3{0.3, 0, 2.0}, side.room.him = side.other;
    side.Run(2.0);
    REQUIRE(side.guard.MoverPoints() >= 1);
    side.room.him.reset();
    CHECK(hold(side, {0.42, 0, 2.0}) >= 1);
    CHECK(hold(side, {0.5, 0, 2.0}) == 0);
}

// ---- Fix pass 4: his body, not the spot where the probe met it --------------------------------------------------------
// The fix-3 rule let his point go once he stepped aside (review 2's blocker), but his point was still a wall at a fixed
// spot: the camera stopped kMargin in front of where the probe met his NEAR side, which is inside his body (in a run of
// the real Driver and Guard with a true ray against a cylinder, 0.0 to 0.05 m from his axis in every frame he stood on
// her line, scratch/fix4/sim/r6sim). These cases use that true ray.
namespace {

// The probe's first point of an upright cylinder (feet, r round, tall high) on the ray from `eye` toward `look`, as a
// view distance; none when the ray misses it or the eye is inside it (its inside is not drawn).
std::optional<double> BodyHit(const Vec3& eye, const Vec3& look, const Vec3& feet, double r, double tall) {
    const double d = Dist(eye, look);
    if (!(d > 1e-9)) return std::nullopt;
    const Vec3 dir{(look[0] - eye[0]) / d, (look[1] - eye[1]) / d, (look[2] - eye[2]) / d};
    const double ox = eye[0] - feet[0], oz = eye[2] - feet[2];
    const double a = dir[0] * dir[0] + dir[2] * dir[2], b = 2.0 * (ox * dir[0] + oz * dir[2]), c = ox * ox + oz * oz - r * r;
    if (!(a > 1e-12) || c <= 0.0) return std::nullopt;
    const double disc = b * b - 4.0 * a * c;
    if (disc < 0.0) return std::nullopt;
    const double u = (-b - std::sqrt(disc)) / (2.0 * a);
    const double y = eye[1] + dir[1] * u;
    if (!(u > 0.0 && u < d) || y < feet[1] || y > feet[1] + tall) return std::nullopt;
    return u;
}
bool InsideBody(const Vec3& eye, const Vec3& feet, double r, double tall) {
    return std::hypot(eye[0] - feet[0], eye[2] - feet[2]) < r && eye[1] >= feet[1] && eye[1] <= feet[1] + tall;
}

// A moving scene: her look-at point and his feet are handed in each frame. The probe of the look kLagFrames old sees
// his body where it was in that frame; Feed and Apply are told where he is now, with his height by his age, as
// LocalAltStep tells them.
struct Walk {
    Guard guard;
    bool adult = true;
    double r = 0.3, tall = 1.9;           // his body as the probe sees it (adult Link: 1.9 m, coop_hook.cpp HeadHeight)
    double top = OtherTop(true);          // ... and as Apply is told
    std::deque<std::array<Vec3, 3>> past;   // (the eye given, the look-at point, his feet), newest last
    int frame = 0;
    Vec3 eye{}, target{};
    double most_out = 0.0;                // the largest growth of her camera's distance in one frame
    Vec3 Step(const Vec3& look_at, const std::optional<Vec3>& him) {
        const double now = frame * kDt;
        if (static_cast<int>(past.size()) >= kLagFrames) {
            const auto& l = past[past.size() - static_cast<std::size_t>(kLagFrames)];
            const double d = Dist(l[0], l[1]);
            const double m = him ? BodyHit(l[0], l[1], l[2], r, tall).value_or(d) : d;
            Probe p;
            const float f = static_cast<float>(m);
            p.q = {f, f, f, f, f}, p.part = 1;
            guard.Feed(p, now, him);
        }
        const Vec3 body{look_at[0], look_at[1] - (adult ? 0.1 : 0.25), look_at[2]};   // (BodyOf: 1.5 / 1.1 over her feet)
        const double before = frame > 0 ? Dist(eye, target) : 0.0;
        target = look_at;
        eye = guard.Apply(EyeAt(look_at, 3.8, 6.0), look_at, body, kDt, now, him, top);
        if (frame > 0) most_out = std::max(most_out, Dist(eye, target) - before);
        past.push_back({eye, look_at, him.value_or(Vec3{1e3, 0, 1e3})});
        if (past.size() > 64) past.pop_front();
        frame++;
        return eye;
    }
};

}  // namespace

TEST_CASE("cam2 tight, B076, his body: while he stands on her line her camera stops in front of all of him, never inside him") {
    for (const double r : {0.2, 0.3, 0.35, 0.4}) {
        for (const double behind : {1.2, 1.5, 2.0, 2.5, 3.0}) {
            CAPTURE(r);
            CAPTURE(behind);
            Walk w;
            w.r = r;
            const Vec3 look{0, 1.6, 0};   // (an adult's look-at point, the level profile)
            for (int i = 0; i < 30; i++) w.Step(look, Vec3{8, 0, 8});
            const Vec3 him{0, 0, behind};
            int inside = 0, inside_late = 0;
            for (int i = 0; i < 90; i++) {
                w.Step(look, him);
                if (InsideBody(w.eye, him, r, w.tall)) (i < 30 ? inside : inside_late)++;
            }
            // (coming in from behind him the eased camera passes through his body, as it passes through a wall it comes
            //  in front of: a few frames, about 0.1 s; once in, never; before, every frame from then on)
            CHECK(inside <= 5);
            CHECK(inside_late == 0);
            // (his body hides her where her line is under his head there: 1.6 m at her, 2.0 m at the eye)
            if (behind <= 2.0) {
                CHECK(w.guard.Active());
                CHECK(w.eye[2] < behind - r - 0.25);   // (in front of his body's far side, with room for the lens)
            }
        }
    }
    {   // A child behind a child on her line: the line runs from her look-at point (1.35 m) up to the eye, over his head
        // (1.35 m), so he hides nothing and nothing pulls (the probe never calls her hidden).
        Walk w;
        w.adult = false, w.r = 0.25, w.tall = 1.35, w.top = OtherTop(false);
        const Vec3 look{0, 1.35, 0};
        for (int i = 0; i < 120; i++) w.Step(look, Vec3{0, 0, 1.5});
        CHECK_FALSE(w.guard.Active());
        CHECK(w.eye == EyeAt(look, 3.8, 6.0));
    }
}

TEST_CASE("cam2 tight, B076, single file: she walks and he follows on her line, her camera stays in front of him and does not go out and in") {
    for (const double v : {1.5, 3.0}) {
        for (const double behind : {1.5, 2.0}) {
            CAPTURE(v);
            CAPTURE(behind);
            Walk w;
            int inside = 0, inside_late = 0, outs = 0;
            bool was_in = false;
            for (int i = 0; i < 270; i++) {   // (9 s: she walks from 1 s on; at 3 m/s 24 m, past where he was first seen)
                const double z = -v * std::max(0.0, i * kDt - 1.0);
                const Vec3 him{0, 0, z + behind};
                w.Step(Vec3{0, 1.6, z}, him);
                if (InsideBody(w.eye, him, w.r, w.tall)) (i < 30 ? inside : inside_late)++;
                const bool in = w.guard.Active();
                if (was_in && !in) outs++;
                was_in = in;
            }
            CHECK(inside <= 5);               // (the way in through his body, as above)
            CHECK(inside_late == 0);
            CHECK(outs == 0);                 // (the spot he was first seen at falls behind her camera's line, and then
                                              //  more than 10 m behind her: his point holds on while his body is in her way)
            CHECK(w.most_out < 0.05);         // (and her camera does not ease out on the way either)
            CHECK(w.guard.Active());
            CHECK(w.eye[2] - w.target[2] < behind - w.r - 0.25);   // (in front of him at the end)
        }
    }
}

TEST_CASE("cam2 tight, B076, he walks up her line toward her and stands, her camera stays in front of him and does not go out and in") {
    for (const double stop : {1.2, 1.5, 2.0}) {
        CAPTURE(stop);
        Walk w;
        const Vec3 look{0, 1.6, 0};
        int inside = 0, outs = 0;
        bool was_in = false;
        Vec3 him{};
        for (int i = 0; i < 240; i++) {   // (8 s: from 6 m behind her at 2.5 m/s, then he stands)
            him = Vec3{0, 0, std::max(stop, 6.0 - 2.5 * std::max(0.0, i * kDt - 1.0))};
            w.Step(look, him);
            if (InsideBody(w.eye, him, w.r, w.tall)) inside++;
            const bool in = w.guard.Active();
            if (was_in && !in) outs++;
            was_in = in;
        }
        // (he walks through her camera's own spot, 3.8 m behind her: the eye is in him until the probe has seen him, about
        //  0.3 s; then never again)
        CHECK(inside <= 12);
        CHECK(outs == 0);
        CHECK(w.guard.Active());
        CHECK(w.eye[2] < stop - w.r - 0.25);
    }
}

TEST_CASE("cam2 tight, B076, he walks back along her line to where it passes over his head, his point goes and her camera goes back out") {
    Walk w;
    const Vec3 look{0, 1.6, 0};
    for (int i = 0; i < 60; i++) w.Step(look, Vec3{0, 0, 1.5});   // (her line is 1.76 m high at 1.5 m: he hides her)
    REQUIRE(w.guard.Active());
    REQUIRE(w.guard.MoverPoints() >= 1);
    double out_at = -1.0;
    bool back_in = false;
    for (int i = 0; i < 240; i++) {   // (he walks back to 3.6 m in 1 s, where her line is 1.98 m high, and stands)
        w.Step(look, Vec3{0, 0, std::min(3.6, 1.5 + 2.1 * (i + 1) * kDt)});
        if (out_at < 0.0 && !w.guard.Active()) out_at = (i + 1) * kDt;
        back_in = back_in || (out_at >= 0.0 && w.guard.Active());
    }
    CHECK(out_at > 0.0);
    CHECK(out_at < 5.0);
    CHECK_FALSE(back_in);
    CHECK(w.guard.Points() == 0);
}

TEST_CASE("cam2 tight, B076, his height read too short, the height the probe met him at keeps all of him in front of her camera") {
    // (a child's height handed to Apply for an adult-sized body: where the probe met him, 1.76 m up, counts)
    Walk w;
    w.top = OtherTop(false);
    const Vec3 look{0, 1.6, 0};
    for (int i = 0; i < 30; i++) w.Step(look, Vec3{8, 0, 8});
    const Vec3 him{0, 0, 1.5};
    int inside = 0, inside_late = 0;
    for (int i = 0; i < 90; i++) {
        w.Step(look, him);
        if (InsideBody(w.eye, him, w.r, w.tall)) (i < 30 ? inside : inside_late)++;
    }
    CHECK(inside <= 5);
    CHECK(inside_late == 0);
    CHECK(w.guard.Active());
}

TEST_CASE("cam2 tight, B076, his body level with her is not in her way, no rise over her head while his point goes") {
    // (he hid her from 2 m behind her, where her camera fits in front of him without the rise; then his place jumps to
    //  0.35 m to her side, level with her: a warp or a respawn beside her. His body touches her line only beside her
    //  own body, where the probe could never have called her hidden, so it is no wall at her back.)
    Walk w;
    const Vec3 look{0, 1.6, 0};
    for (int i = 0; i < 60; i++) w.Step(look, Vec3{0, 0, 2.0});
    REQUIRE(w.guard.Active());
    REQUIRE(w.guard.MoverPoints() >= 1);
    REQUIRE(w.guard.Raised() == 0.0);
    double most_rise = 0.0, out_at = -1.0;
    for (int i = 0; i < 240; i++) {
        w.Step(look, Vec3{0.35, 0, 0});
        most_rise = std::max(most_rise, w.guard.Raised());
        if (out_at < 0.0 && !w.guard.Active()) out_at = (i + 1) * kDt;
    }
    CHECK(most_rise == 0.0);
    CHECK(out_at > 0.0);
    CHECK(out_at < 5.0);
}

TEST_CASE("cam2 tight, B076, his place lost, his point still counts with his body's depth behind the spot") {
    Sim sim;
    sim.other = Vec3{0, 0, 2.0}, sim.room.him = sim.other;
    sim.Run(2.0);
    REQUIRE(sim.guard.MoverPoints() >= 1);
    REQUIRE(sim.eye[2] < 2.0 - 0.35 - 0.25);
    sim.other.reset();   // (no first Link read: Feed is told no place, Apply keeps the last)
    sim.tell_apply = false;
    sim.Run(3.0);
    CHECK(sim.guard.MoverPoints() >= 1);
    CHECK(sim.eye[2] < 2.0 - 0.35 - 0.25);   // (still in front of all of him, not at the spot the probe met)
}

TEST_CASE("cam2 tight, B076, his body switched off, his point counts at its spot as in fix round 3, on it stops in front of him") {
    for (const bool body : {true, false}) {
        CAPTURE(body);
        Switches sw;
        sw.body = body;
        Walk w;
        w.guard = Guard(sw);
        const Vec3 look{0, 1.6, 0};
        for (int i = 0; i < 30; i++) w.Step(look, Vec3{8, 0, 8});
        const Vec3 him{0, 0, 2.0};
        for (int i = 0; i < 90; i++) w.Step(look, him);
        REQUIRE(w.guard.Active());
        const double from_axis = std::hypot(w.eye[0] - him[0], w.eye[2] - him[2]);
        if (body) CHECK(from_axis > kMoverBody + 0.25);      // (kMargin past his body's far side)
        else CHECK(from_axis < w.r);                          // (kMargin in front of where the probe met his near side)
        // the rule for when it goes is the same either way: one step aside and she is back out
        double out_at = -1.0;
        for (int i = 0; i < 150; i++) {
            w.Step(look, Vec3{std::min(1.0, (i + 1) * kDt / 0.3), 0, 2.0});
            if (out_at < 0.0 && !w.guard.Active()) out_at = (i + 1) * kDt;
        }
        CHECK(out_at > 0.0);
        CHECK(out_at < 4.0);
    }
}

// Review 1, a: while she runs her body leads the look-at point. The rise turned the eye about her body, so measured at
// the look-at point the look was 69 to 80 degrees down, and on paper the eye passed over the look-at point.
TEST_CASE("cam2 tight, her body leads the look-at point, the look is never past 60 degrees and the eye stays behind it") {
    for (const double lead : {0.3, 0.45, 0.6, 0.9, 1.4}) {
        for (const double wall : {0.5, 0.8, 1.2}) {
            CAPTURE(lead);
            CAPTURE(wall);
            Sim sim;
            sim.room.wall = wall;                               // (right behind the look-at point)
            sim.body = Vec3{0, 1.1, -lead};                     // (she runs from the wall: her body is ahead of the look-at point)
            bool rose = false;
            for (int i = 0; i < 120; i++) {
                const Vec3 e = sim.Step();
                CHECK(PitchDeg(e, sim.room.target) <= 60.0 + 0.01);
                CHECK(e[2] - sim.room.target[2] > 0.0);         // (behind the look-at point: the view is not turned round)
                CHECK(std::isfinite(e[0] + e[1] + e[2]));
                rose = rose || sim.guard.Raised() > 0.0;
            }
            if (lead <= 0.45 && wall <= 0.5) CHECK(rose);       // (the rise did act in these)
        }
    }
    // Her body behind the look-at point (she runs toward her camera): as before, about her body, and no steeper either.
    Sim sim;
    sim.room.wall = 1.0;
    sim.body = Vec3{0, 1.1, 0.5};
    for (int i = 0; i < 120; i++) {
        const Vec3 e = sim.Step();
        CHECK(PitchDeg(e, sim.room.target) <= 60.0 + 0.01);
        CHECK(e[2] - sim.room.target[2] > 0.0);
    }
}

// Review 1, b: with the driven eye nearer than 0.05 m to the look-at point the minimums' clamps had their low end over
// their high end (undefined). Such an eye is handed back as it is.
TEST_CASE("cam2 tight, a driven eye on the look-at point is handed back as it is") {
    Guard g;
    const Vec3 target{0, 1.35, 0};
    double now = 0.0;
    for (const double d : {0.0, 0.0005, 0.02, 0.049}) {
        const Vec3 eye{0, 1.35, d};
        CHECK(g.Apply(eye, target, Vec3{0, 1.1, 0}, kDt, now += kDt) == eye);
        CHECK(g.Apply(eye, target, std::nullopt, kDt, now += kDt) == eye);
    }
    for (const double d : {0.05, 0.06, 0.3}) {   // (from 0.05 m on the guard works along the line; nothing blocks here)
        Guard h;
        const Vec3 eye{0, 1.35, d};
        const Vec3 out = h.Apply(eye, target, Vec3{0, 1.1, 0}, kDt, 1.0);
        CHECK(std::isfinite(out[0] + out[1] + out[2]));
        CHECK(Dist(out, eye) < 1e-9);
    }
}

TEST_CASE("cam2 tight, the camera stays in for 3 s after the last block, then eases back out") {
    for (const double linger : {3.0, 0.0}) {
        CAPTURE(linger);
        Switches s;
        s.linger_s = linger;
        Sim sim(s);
        sim.room.wall = 2.5 * std::cos(6.0 * kDeg);
        sim.Run(1.5);
        REQUIRE(sim.Away() < 2.3);
        // She turns her camera a quarter round: nothing on the new line.
        const Vec3 turned{3.8 * std::cos(6.0 * kDeg), 1.35 + 3.8 * std::sin(6.0 * kDeg), 0};
        Vec3 out{};
        double most_step = 0.0;
        const auto run = [&](double seconds) {
            for (int i = 0, n = static_cast<int>(std::lround(seconds / kDt)); i < n; i++) {
                const double now = sim.frame * kDt;
                sim.guard.Feed(sim.room.Centre({3.8, 1.35, 0}, sim.room.target), now, std::nullopt);   // (clear)
                const Vec3 next = sim.guard.Apply(turned, sim.room.target, std::nullopt, kDt, now);
                if (i > 0) most_step = std::max(most_step, Dist(next, out));
                out = next;
                sim.frame++;
            }
        };
        run(2.0);
        if (linger > 0.0) {
            CHECK(Dist(out, sim.room.target) == doctest::Approx(2.2).epsilon(0.03));   // (still short, on the new line)
            CHECK(PitchDeg(out, sim.room.target) == doctest::Approx(6.0).epsilon(0.01));
        } else {
            CHECK(Dist(out, sim.room.target) > 3.6);                                   // (RC2: out again at once)
        }
        run(4.0);
        CHECK(out == turned);          // (after the linger: the driver's own eye again)
        CHECK(most_step < 0.2);        // (eased)
        CHECK_FALSE(sim.guard.Active());
    }
}

TEST_CASE("cam2 tight, the points do not age while her view is not drawn, the pause screen") {
    Sim sim;
    sim.room.wall = 2.5 * std::cos(6.0 * kDeg);
    sim.Run(1.5);
    REQUIRE(sim.guard.Points() == 1);
    const double before = sim.Away();
    sim.probes = false;   // (the pause screen: no probe comes, the calc thread still runs)
    sim.Run(120.0);
    CHECK(sim.guard.Points() == 1);
    CHECK(sim.Away() == doctest::Approx(before).epsilon(0.01));
    sim.probes = true;
    sim.Run(1.0);
    CHECK(sim.guard.Points() == 1);
    CHECK(sim.Away() == doctest::Approx(before).epsilon(0.02));
}

TEST_CASE("cam2 tight, a point that still blocks is checked again after the hold time, then kept again") {
    Switches s;
    s.hold_s = 5.0;
    Sim sim(s);
    sim.room.wall = 2.5 * std::cos(6.0 * kDeg);
    sim.Run(4.0);
    CHECK(sim.guard.Points() == 1);
    const std::uint64_t held = sim.guard.Held();
    bool dropped = false;
    for (int i = 0; i < 240; i++) {   // (8 s more: past the 5 s since it was last seen, the 3 s linger, and back in)
        sim.Step();
        dropped = dropped || sim.guard.Points() == 0;
    }
    CHECK(dropped);
    CHECK(sim.guard.Held() > held);   // (the wall was seen again)
    CHECK(sim.guard.Points() == 1);
    CHECK(sim.Away() < 2.6);
}

TEST_CASE("cam2 tight, a thin thing or a short flicker in front of her keeps no point") {
    Guard g;
    const Vec3 target{0, 1.35, 0};
    const Vec3 eye = EyeAt(target, 3.8, 6.0);
    double now = 0.0;
    const auto frame = [&](const std::array<float, 5>& q) {
        Probe p;
        p.q = q, p.part = 1;
        g.Feed(p, now, std::nullopt);
        g.Apply(eye, target, std::nullopt, kDt, now);
        now += kDt;
    };
    for (int i = 0; i < 10; i++) frame({3.8f, 3.8f, 3.8f, 3.8f, 3.8f});
    // A vine over half of the patch: three quarters of it still show her.
    for (int i = 0; i < 60; i++) frame({1.0f, 1.0f, 1.0f, 3.8f, 3.8f});
    CHECK(g.Points() == 0);
    // Hidden for two probes only.
    frame({1.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    frame({1.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    for (int i = 0; i < 30; i++) frame({3.8f, 3.8f, 3.8f, 3.8f, 3.8f});
    CHECK(g.Points() == 0);
    // Another part's probe, or one that is no number: not used.
    Probe other;
    other.q = {1, 1, 1, 1, 1}, other.part = 0;
    for (int i = 0; i < 30; i++) g.Feed(other, now + i * kDt, std::nullopt);
    Probe nan;
    nan.q = {1, 1, std::nanf(""), 1, 1}, nan.part = 1;
    for (int i = 0; i < 30; i++) g.Feed(nan, now + i * kDt, std::nullopt);
    CHECK(g.Points() == 0);
    CHECK_FALSE(g.Active());
}

TEST_CASE("cam2 tight, an aim view that looks past her measures from her body and neither lowers nor rises") {
    // The look-at point 2 m ahead of her (toward -z), the eye 1 m behind her: measured from the look-at point the
    // comfortable 1.7 m would be in FRONT of her.
    Sim sim;
    sim.room.target = {0, 1.35, -2.0};
    sim.body = Vec3{0, 1.1, 0};
    sim.full = 3.0, sim.pitch_deg = 0.0;
    // Something 0.5 m behind her on the line (2.5 m from the look-at point).
    sim.room.wall = 2.5;
    sim.Run(3.0);
    CHECK(sim.guard.Active());
    CHECK(sim.eye[2] > 0.3);                      // (still behind her body, never in front of it)
    CHECK(sim.guard.Lowered() == 0.0);
    CHECK(sim.guard.Raised() == 0.0);
    CHECK(sim.eye[1] == doctest::Approx(1.35));   // (on its own line)
    // Her own body in the patch (2 m from the eye, the look-at point 3 m): not "hidden".
    Sim clear;
    clear.room.target = {0, 1.35, -2.0};
    clear.body = Vec3{0, 1.1, 0};
    clear.full = 3.0, clear.pitch_deg = 0.0;
    for (int i = 0; i < 60; i++) {
        const double now = i * kDt;
        Probe p;
        p.q = {2.0f, 2.0f, 2.0f, 2.0f, 2.0f}, p.part = 1;
        clear.guard.Feed(p, now, std::nullopt);
        clear.guard.Apply(clear.Driven(), clear.room.target, clear.body, kDt, now);
    }
    CHECK(clear.guard.Points() == 0);
}

TEST_CASE("cam2 tight, a new start drops everything kept") {
    Sim sim;
    sim.room.wall = 2.0;
    sim.Run(2.0);
    REQUIRE(sim.guard.Active());
    sim.guard.Reset();
    CHECK(sim.guard.Points() == 0);
    CHECK_FALSE(sim.guard.Active());
    CHECK(sim.guard.Distance() == doctest::Approx(-1.0));
    sim.room.wall = 1e9;
    sim.looks.clear();
    CHECK(sim.Step() == sim.Driven());
    // A look that is no number, or no length: the eye as it came.
    Guard g;
    const Vec3 nan{std::nan(""), 0, 0};
    const Vec3 got = g.Apply(nan, {0, 0, 0}, std::nullopt, kDt, 0.0);
    CHECK(std::isnan(got[0]));
    const Vec3 same{1, 2, 3};
    CHECK(g.Apply(same, same, std::nullopt, kDt, 0.1) == same);
}

// ---- The lens (the renderer's wide probe) --------------------------------------------------------------------------
namespace {

// A wide probe of a look: every patch far, but the patch a thing at `thing` falls in, which is at its view distance.
// The test's own projection (not the header's): the camera's axes from the look, the picture 5 x 5 patches.
Wide WideOf(const Vec3& eye, const Vec3& target, const std::optional<Vec3>& thing, int cols = 5, int rows = 5,
            bool rows_from_bottom = false) {
    Wide w;
    w.cols = cols, w.rows = rows, w.part = 1;
    for (int i = 0; i < cols * rows; i++) w.v[static_cast<std::size_t>(2 * i)] = w.v[static_cast<std::size_t>(2 * i + 1)] = 1e6f;
    if (!thing) return w;
    const double d = Dist(eye, target);
    const Vec3 f{(target[0] - eye[0]) / d, (target[1] - eye[1]) / d, (target[2] - eye[2]) / d};
    const double rl = std::hypot(f[0], f[2]);
    const Vec3 right{-f[2] / rl, 0.0, f[0] / rl};
    const Vec3 up{right[1] * f[2] - right[2] * f[1], right[2] * f[0] - right[0] * f[2], right[0] * f[1] - right[1] * f[0]};
    const Vec3 rel{(*thing)[0] - eye[0], (*thing)[1] - eye[1], (*thing)[2] - eye[2]};
    const double depth = rel[0] * f[0] + rel[1] * f[1] + rel[2] * f[2];
    if (!(depth > 0.01)) return w;   // (behind the camera)
    const double tan_y = kTanY, tan_x = kTanY * 8.0 / 9.0;
    const double nx = (rel[0] * right[0] + rel[1] * right[1] + rel[2] * right[2]) / (depth * tan_x);
    const double ny = (rel[0] * up[0] + rel[1] * up[1] + rel[2] * up[2]) / (depth * tan_y);
    if (std::fabs(nx) >= 1.0 || std::fabs(ny) >= 1.0) return w;   // (outside the picture)
    const int c = std::clamp(static_cast<int>((nx + 1.0) * 0.5 * cols), 0, cols - 1);
    int r = std::clamp(static_cast<int>((1.0 - ny) * 0.5 * rows), 0, rows - 1);
    if (rows_from_bottom) r = rows - 1 - r;
    const std::size_t i = static_cast<std::size_t>(r * cols + c);
    w.v[2 * i] = w.v[2 * i + 1] = static_cast<float>(depth);
    return w;
}

struct LensSim {
    Guard guard;
    Vec3 target{0, 1.35, 0};
    std::optional<Vec3> thing;
    bool from_bottom = false;
    int frame = 0;
    std::deque<Vec3> eyes;
    Vec3 eye{};
    explicit LensSim(Switches s = {}) : guard(s) {}
    Vec3 Driven() const { return EyeAt(target, 3.8, 6.0); }
    void Run(double seconds) {
        for (int i = 0, n = static_cast<int>(std::lround(seconds / kDt)); i < n; i++) {
            const double now = frame * kDt;
            if (static_cast<int>(eyes.size()) >= kLagFrames) {
                const Vec3& old = eyes[eyes.size() - kLagFrames];
                Probe centre;
                const float d = static_cast<float>(Dist(old, target));
                centre.q = {d, d, d, d, d}, centre.part = 1;   // (the centre patch sees her all the time)
                guard.Feed(centre, now, std::nullopt);
                guard.FeedWide(WideOf(old, target, thing, 5, 5, from_bottom), now, std::nullopt);
            }
            eye = guard.Apply(Driven(), target, std::nullopt, kDt, now);
            eyes.push_back(eye);
            if (eyes.size() > 64) eyes.pop_front();
            frame++;
        }
    }
};

}  // namespace

TEST_CASE("cam2 tight lens, a thing at the lens that does not hide her brings the camera in past it") {
    // rc2r1 kid-sw-4-forward: a beam across the lower part of her half, her own place still seen.
    LensSim sim;
    const Vec3 driven = sim.Driven();
    // 0.4 m in front of the eye, low and to the left in the picture.
    sim.thing = Vec3{driven[0] - 0.08, driven[1] - 0.14, driven[2] - 0.4};
    sim.Run(0.1);
    CHECK(sim.eye == driven);   // (not at once)
    sim.Run(2.0);
    CHECK(sim.guard.Wides() > 30);
    CHECK(sim.guard.LensHeld() > 0);
    CHECK(sim.guard.Hidden() == 0);   // (the centre probe never saw her hidden)
    REQUIRE(sim.guard.Points() == 1);
    CHECK(sim.guard.Active());
    // Past the thing: it is behind the camera now, by its margin.
    CHECK(sim.eye[2] < (*sim.thing)[2] - 0.3);
    CHECK(Dist(sim.eye, sim.target) > 2.4);   // (and no nearer than that needs)
    CHECK(sim.guard.Raised() == 0.0);
}

TEST_CASE("cam2 tight lens, far things, a flicker, her own body and a bad grid keep no point") {
    SUBCASE("a thing 1.5 m from the lens is no lens thing") {
        LensSim sim;
        const Vec3 driven = sim.Driven();
        sim.thing = Vec3{driven[0] + 0.3, driven[1] - 0.2, driven[2] - 1.5};
        sim.Run(2.0);
        CHECK(sim.guard.Points() == 0);
        CHECK(sim.guard.LensNear() == 0);
    }
    SUBCASE("near for two probes only") {
        Guard g;
        const Vec3 target{0, 1.35, 0};
        const Vec3 eye = EyeAt(target, 3.8, 6.0);
        const Vec3 thing{eye[0], eye[1] - 0.1, eye[2] - 0.4};
        double now = 0.0;
        for (int i = 0; i < 40; i++) {
            g.FeedWide(WideOf(eye, target, i == 10 || i == 11 ? std::optional<Vec3>(thing) : std::nullopt), now, std::nullopt);
            g.Apply(eye, target, std::nullopt, kDt, now);
            now += kDt;
        }
        CHECK(g.LensNear() == 2);
        CHECK(g.Points() == 0);
    }
    SUBCASE("the camera at her shoulder, what is near is her") {
        Guard g;
        const Vec3 target{0, 1.35, 0};
        const Vec3 eye = EyeAt(target, 0.9, 6.0);
        const Vec3 her{0, 1.2, 0.3};   // (0.6 m from the eye)
        double now = 0.0;
        for (int i = 0; i < 40; i++) {
            g.FeedWide(WideOf(eye, target, her), now, std::nullopt);
            g.Apply(eye, target, std::nullopt, kDt, now);
            now += kDt;
        }
        CHECK(g.Points() == 0);
    }
    SUBCASE("a grid that is too large, another part's, or the lens switched off") {
        Guard g;
        const Vec3 target{0, 1.35, 0};
        const Vec3 eye = EyeAt(target, 3.8, 6.0);
        const Vec3 thing{eye[0], eye[1] - 0.1, eye[2] - 0.4};
        Wide w = WideOf(eye, target, thing);
        double now = 0.0;
        for (int i = 0; i < 40; i++) {
            Wide bad = w;
            bad.cols = 9;
            g.FeedWide(bad, now, std::nullopt);
            Wide left = w;
            left.part = 0;
            g.FeedWide(left, now, std::nullopt);
            g.Apply(eye, target, std::nullopt, kDt, now);
            now += kDt;
        }
        CHECK(g.Wides() == 0);
        CHECK(g.Points() == 0);
        Switches s;
        s.lens = false;
        LensSim off(s);
        const Vec3 driven = off.Driven();
        off.thing = Vec3{driven[0], driven[1] - 0.1, driven[2] - 0.4};
        off.Run(2.0);
        CHECK(off.guard.Wides() == 0);
        CHECK(off.eye == driven);
    }
}

TEST_CASE("cam2 tight lens, the kept point is where the thing is, rows from the top or (switched) from the bottom") {
    for (const bool bottom : {false, true}) {
        CAPTURE(bottom);
        Switches s;
        s.flip_y = bottom;
        LensSim sim(s);
        sim.from_bottom = bottom;
        const Vec3 driven = sim.Driven();
        sim.thing = Vec3{driven[0] + 0.1, driven[1] + 0.12, driven[2] - 0.5};   // (up and to the right in her picture)
        sim.Run(2.0);
        REQUIRE(sim.guard.Points() == 1);
        // The camera ends the lens margin in front of the thing's place on its line (a patch is 0.1 m wide there).
        const double thing_on_line = Dist(driven, sim.target) - 0.5 / std::cos(6.0 * kDeg);
        CHECK(Dist(sim.eye, sim.target) == doctest::Approx(thing_on_line - kLensMargin).epsilon(0.05));
    }
}

TEST_CASE("cam2 tight, the wide board hands each probe out once") {
    WideBoard b;
    CHECK_FALSE(b.Take().has_value());
    float v[2 * 3 * 2] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    b.Put(v, 3, 2, 1, 0.4f, 0.41f);
    CHECK(b.Count() == 1);
    const auto w = b.Take();
    REQUIRE(w.has_value());
    CHECK(w->cols == 3);
    CHECK(w->rows == 2);
    CHECK(w->part == 1);
    CHECK(w->v[11] == doctest::Approx(12.0f));
    CHECK(w->tan_x == doctest::Approx(0.4f));
    CHECK_FALSE(b.Take().has_value());
    // No grid, or one that does not fit: not taken.
    b.Put(nullptr, 3, 2, 1, 0, 0);
    b.Put(v, 0, 2, 1, 0, 0);
    b.Put(v, 6, 6, 1, 0, 0);
    CHECK(b.Count() == 1);
    CHECK_FALSE(b.Take().has_value());
}

TEST_CASE("cam2 tight, her body and a place from the game's floats") {
    CHECK_FALSE(BodyOf(std::nullopt, false).has_value());
    CHECK((*BodyOf(Vec3{1, 2, 3}, false))[1] == doctest::Approx(3.1));
    CHECK((*BodyOf(Vec3{1, 2, 3}, true))[1] == doctest::Approx(3.5));
    const std::optional<std::array<float, 3>> f = std::array<float, 3>{1.5f, -2.0f, 4.0f};
    const auto v = As(f);
    REQUIRE(v.has_value());
    CHECK((*v)[0] == doctest::Approx(1.5));
    CHECK((*v)[2] == doctest::Approx(4.0));
    CHECK_FALSE(As(std::optional<std::array<float, 3>>{}).has_value());
}

TEST_CASE("Crawl view stays inside a passage and clears it before moving behind the player") {
    namespace T = CoopLocalCam2Tunnel;
    T::Camera cam;
    const T::Look normal{{0, 1.4, 3.5}, {0, 1.1, 0}};
    auto look = normal;
    REQUIRE(cam.Apply(1, true, T::Vec3{}, 0.0, look));
    CHECK(look.eye[1] < .6);
    CHECK(look.target[2] < look.eye[2]);
    look = normal;
    REQUIRE(cam.Apply(1, false, T::Vec3{}, 0.0, look));
    CHECK(look.eye[2] < .6);
    look = normal;
    CHECK_FALSE(cam.Apply(1, false, T::Vec3{4.5, 0, 0}, 0.0, look));
    CHECK(look.eye == normal.eye);
    REQUIRE(cam.Apply(1, true, T::Vec3{}, 0.0, look));
    look = normal;
    CHECK_FALSE(cam.Apply(2, false, T::Vec3{}, 0.0, look));
}

TEST_CASE("The maze crawl uses crouched movement following this player's Crawl prompt") {
    CoopLocalCam2Tunnel::Passage passage;
    CHECK_FALSE(passage.Step(2, "CrouchLockOnMove", false, false));
    CHECK_FALSE(passage.Step(2, "Wait", true, false));
    CHECK_FALSE(passage.Step(2, "Crouch", false, false)); // walked up without taking the prompt
    CHECK_FALSE(passage.Step(2, "Wait", true, true));
    for (int i = 0; i < 90; ++i) CHECK_FALSE(passage.Step(2, "Move", false, false));
    CHECK_FALSE(passage.Step(2, "Wait", false, false));
    CHECK(passage.Step(2, "CrouchLockOnMove", false, false));
    for (int i = 0; i < 300; ++i) CHECK(passage.Step(2, "Crouch", false, false)); // idle inside
    CHECK(passage.Step(2, "CrouchLockOnMove", false, false));
    CHECK(passage.Step(2, "CrouchLockOnMoveEnd", false, false));
    CHECK_FALSE(passage.Step(2, "Wait", false, false));
    CHECK_FALSE(passage.Step(2, "CrouchLockOnMove", false, false));
    CHECK_FALSE(passage.Step(2, "Wait", true, true));
    CHECK_FALSE(passage.Step(5, "CrouchLockOnMove", false, false));
    CHECK_FALSE(passage.Step(5, "Wait", true, false));
    CHECK_FALSE(passage.Step(5, "Move", false, true)); // prompt clears one frame before input read
    for (int i = 0; i < 181; ++i) passage.Step(5, "Wait", false, false);
    CHECK_FALSE(passage.Step(5, "CrouchLockOnMove", false, false));
    CHECK(passage.Step(5, "Tunnel_Move_F", false, false));
    CHECK_FALSE(passage.Step(0, "Tunnel_Move_F", false, false));
}

TEST_CASE("cam2 tight lens, returning to an adjacent wall cannot extend a metre before the next probe") {
    Guard guard;
    const Vec3 target{0, 1.35, 0};
    struct Frame { Vec3 eye; double wall; };
    std::deque<Frame> drawn;
    double time = 0;
    const auto orbit = [&](double yaw, double wall, int frames) {
        const Vec3 desired{3.5 * std::sin(yaw), target[1], 3.5 * std::cos(yaw)};
        for (int i = 0; i < frames; ++i) {
            if (drawn.size() == kLagFrames) {
                const auto old = drawn.front();
                drawn.pop_front();
                const double distance = Dist(old.eye, target);
                const float depth = static_cast<float>(distance > old.wall ? distance - old.wall : distance);
                Probe probe;
                probe.part = 1;
                probe.q.fill(depth);
                guard.Feed(probe, time);
                guard.FeedWide(WideOf(old.eye, target, std::nullopt, 5, 5, false), time);
            }
            drawn.push_back({guard.Apply(desired, target, target, kDt, time), wall});
            time += kDt;
        }
        return guard.Distance();
    };
    const double farther = orbit(0.536, 3.05, 75);
    const double nearer = orbit(0, 2.15, 75);
    REQUIRE(farther > nearer + 0.65);
    CHECK(orbit(0.536, 3.05, 18) <= nearer + 0.18);
    CHECK(orbit(0.536, 3.05, 180) == doctest::Approx(farther).epsilon(0.03));
}

TEST_CASE("P2 camera catches a solid door frame one metre from the lens while the centre stays clear") {
    using namespace CoopLocalCam2Tight;
    Switches sw;
    bool react = true;
    int rows = 3;
    int horizontal = -1;
    SUBCASE("continuous door frame") {}
    SUBCASE("lintel") { horizontal = 0; }
    SUBCASE("inverted lintel") { horizontal = 4; sw.flip_y = true; }
    SUBCASE("floor") { horizontal = 4; react = false; }
    SUBCASE("isolated detail is not a wall") { rows = 1; react = false; }
    SUBCASE("previous behaviour available") { sw.surfaces = false; react = false; }
    Guard g(sw);
    const Vec3 target{0, 1.1, 0}, eye{0, 1.7, 3.45};
    auto w = WideOf(eye, target, std::nullopt);
    for (int i = 0; i < rows; ++i) {
        const int cell = horizontal < 0 ? (i + 1) * 5 : horizontal * 5 + i + 1;
        w.v[2 * cell + 1] = 0.99f;
    }
    Vec3 out = eye;
    for (int i = 0; i < 35; ++i) {
        if (i >= 6 && i <= 10) g.FeedWide(w, i * kDt);
        out = g.Apply(eye, target, std::nullopt, kDt, i * kDt);
    }
    if (react) CHECK(Dist(out, target) < 2.15);
    else CHECK(out == eye);
    g.Reset();
    CHECK(g.Apply(eye, target, std::nullopt, kDt, 2) == eye);
}

TEST_CASE("P2 close wall needs horizontal and vertical coverage before moving above the shoulder") {
    Guard g;
    const Vec3 target{0, 1.1, 0}, eye{0, 1.1, 3.5};
    auto w = WideOf(eye, target, std::nullopt);
    bool wall = true;
    SUBCASE("wall") { w.v.fill(3.17f); }
    SUBCASE("own head") { w.v[25] = 3.17f; wall = false; }
    Vec3 out = eye;
    for (int i = 0; i < 42; ++i) {
        if (i >= 6 && i <= 10) g.FeedWide(w, i * kDt);
        out = g.Apply(eye, target, std::nullopt, kDt, i * kDt);
    }
    if (wall) {
        CHECK(out[2] > 0);
        CHECK(out[2] < 0.33);
        CHECK(out[1] > 1.7);
    } else CHECK(out == eye);
}

TEST_CASE("P2 Gohma low orbit preserves the eye line and leaves high views alone") {
    const Vec3 target{27.50, 48.31, 71.78};
    Vec3 eye{28.14, 47.50, 73.75};
    const auto original = eye;
    CoopLocalCam2Tight::LowOrbit(eye, target);
    CHECK(std::hypot(eye[0] - target[0], eye[2] - target[2]) == doctest::Approx(1.25));
    for (int i = 0; i < 2; ++i)
        CHECK((eye[i] - target[i]) / (original[i] - target[i]) ==
              doctest::Approx((eye[2] - target[2]) / (original[2] - target[2])));
    for (Vec3 v : {Vec3{27.50, 48.91, 75.23}, Vec3{27.50, 47.70, 72.78}}) {
        const auto before = v;
        CoopLocalCam2Tight::LowOrbit(v, target);
        CHECK(v == before);
    }
}
