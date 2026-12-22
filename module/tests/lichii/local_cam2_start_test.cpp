// Tests for split screen's player 2 camera start behind her (lichii/hook/coop_local_cam2_start.h and its use in
// coop_local_cam2.h's Driver; stream rc2-auto-15, ledger B078). Credit: ChaoticSPARTAN1.
#include <ostream>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "coop_local_cam2.h"
#include "coop_local_cam2_start.h"

namespace {

using namespace CoopLocalCam2Start;
constexpr double kDeg = kPi / 180.0;

// An upright turn by `theta` about y, as the game holds it with "rows" (local z goes to (sin, 0, cos)).
Rows Turned(double theta) {
    const float c = static_cast<float>(std::cos(theta)), s = static_cast<float>(std::sin(theta));
    return {c, 0, s, 0, 1, 0, -s, 0, c};
}
Rows Transposed(const Rows& r) { return {r[0], r[3], r[6], r[1], r[4], r[7], r[2], r[5], r[8]}; }
// The quaternion of that turn (x, y, z, w).
Quat QuatOf(double theta) {
    return {0.0f, static_cast<float>(std::sin(theta / 2)), 0.0f, static_cast<float>(std::cos(theta / 2))};
}
double AngleDiff(double a, double b) { return std::fabs(Wrap(a - b)); }

std::function<const char*(const char*)> Env(std::map<std::string, std::string> m) {
    return [m = std::move(m)](const char* n) -> const char* {
        const auto it = m.find(n);
        return it == m.end() ? nullptr : it->second.c_str();
    };
}

// The way the camera looks on the ground (from eye to target), as a yaw of a facing: atan2(x, z) of the look.
double LookFacing(const CoopLocalCam2::Look& l) {
    return std::atan2(l.target[0] - l.eye[0], l.target[2] - l.eye[2]);
}
// Her facing's direction as atan2(x, z) for an upright turn by theta (local z to (sin, cos)).
double FacingOf(double theta) { return std::atan2(std::sin(theta), std::cos(theta)); }

CoopLocalCam2::In Frame(CoopLocalCam2::Vec3 feet, std::optional<double> own, double game_yaw, double settle = 0.75) {
    CoopLocalCam2::In in;
    in.feet = feet;
    in.own_yaw = own;
    in.game_yaw = game_yaw;
    in.settle_s = settle;
    in.dt = 1.0 / 30.0;
    return in;
}

}  // namespace

TEST_CASE("cam2 start switches, defaults and off") {
    const Switches d = Switches::FromEnv(Env({}));
    CHECK(d.start);
    CHECK(d.turn);
    CHECK(d.learn);
    CHECK(d.axis == Axis::column);
    CHECK(d.settle_s == doctest::Approx(0.75));
    const Switches o = Switches::FromEnv(Env({{"LICHII_COOP_LOCAL_CAM2_START", "0"},
                                              {"LICHII_COOP_LOCAL_SPAWN_TURN", "0"},
                                              {"LICHII_COOP_LOCAL_CAM2_START_LEARN", "0"},
                                              {"LICHII_COOP_LOCAL_CAM2_START_AXIS", "row"},
                                              {"LICHII_COOP_LOCAL_CAM2_START_SETTLE", "0"}}));
    CHECK_FALSE(o.start);
    CHECK_FALSE(o.turn);
    CHECK_FALSE(o.learn);
    CHECK(o.axis == Axis::row);
    CHECK(o.settle_s == doctest::Approx(0.0));
    // out of range: kept at the default
    CHECK(Switches::FromEnv(Env({{"LICHII_COOP_LOCAL_CAM2_START_SETTLE", "9"}})).settle_s == doctest::Approx(0.75));
    CHECK(Switches::FromEnv(Env({{"LICHII_COOP_LOCAL_CAM2_START", "1"}})).start);
    // the four readings by name; an unknown name keeps the default
    CHECK(Switches::FromEnv(Env({{"LICHII_COOP_LOCAL_CAM2_START_AXIS", "column-back"}})).axis == Reading{Axis::column, true});
    CHECK(Switches::FromEnv(Env({{"LICHII_COOP_LOCAL_CAM2_START_AXIS", "row-back"}})).axis == Reading{Axis::row, true});
    CHECK(Switches::FromEnv(Env({{"LICHII_COOP_LOCAL_CAM2_START_AXIS", "column"}})).axis == Reading{Axis::column, false});
    CHECK(Switches::FromEnv(Env({{"LICHII_COOP_LOCAL_CAM2_START_AXIS", "sideways"}})).axis == Reading{Axis::column, false});
    CHECK(std::string(Name(Reading{Axis::row, true})) == "row-back");
}

TEST_CASE("cam2 start, the yaw behind her facing puts the eye behind her") {
    for (int deg = -180; deg < 180; deg += 15) {
        const double theta = deg * kDeg;
        const auto yaw = YawBehind(Turned(theta), Axis::column);
        REQUIRE(yaw.has_value());
        // the eye at +sin(yaw), +cos(yaw) from her: opposite to her forward (sin theta, cos theta)
        CHECK(std::sin(*yaw) == doctest::Approx(-std::sin(theta)).epsilon(1e-5));
        CHECK(std::cos(*yaw) == doctest::Approx(-std::cos(theta)).epsilon(1e-5));
        // the same as the Driver's own HeadingYaw for a walk along her facing
        CHECK(AngleDiff(*yaw, CoopLocalCam2::HeadingYaw(std::sin(theta), std::cos(theta))) < 1e-5);
        // the row reading of the transposed rows is the same facing
        const auto row = YawBehind(Transposed(Turned(theta)), Axis::row);
        REQUIRE(row.has_value());
        CHECK(AngleDiff(*row, *yaw) < 1e-5);
    }
}

TEST_CASE("cam2 start, rows that are no turn give no yaw") {
    Rows zero{};
    CHECK_FALSE(YawBehind(zero, Axis::column).has_value());   // (memory not written yet)
    Rows nan = Turned(0.3);
    nan[4] = std::nanf("");
    CHECK_FALSE(YawBehind(nan, Axis::column).has_value());
    // facing straight up: no direction on the ground
    const Rows up{1, 0, 0, 0, 0, 1, 0, -1, 0};
    CHECK_FALSE(YawBehind(up, Axis::column).has_value());
    // twice the length: not a rotation
    Rows big = Turned(0.5);
    for (float& v : big) v *= 2.0f;
    CHECK_FALSE(YawBehind(big, Axis::column).has_value());
}

TEST_CASE("cam2 start, QuatRows is QuatToMatrix's form") {
    for (int deg = -170; deg <= 180; deg += 35) {
        const Rows r = QuatRows(QuatOf(deg * kDeg));
        const Rows t = Turned(deg * kDeg);
        for (int i = 0; i < 9; ++i) CHECK(r[i] == doctest::Approx(t[i]).epsilon(1e-5));
    }
    const Rows id = QuatRows(Quat{0, 0, 0, 0});
    CHECK(id == Rows{1, 0, 0, 0, 1, 0, 0, 0, 1});
}

TEST_CASE("cam2 start, she is made facing as player 1 faces") {
    Switches s;
    // player 1 faces -z (turned 180): before, she was made with the identity (facing +z, at player 1's camera)
    const auto rows = SpawnRows(QuatOf(kPi), s);
    REQUIRE(rows.has_value());
    const auto f = FlatForward(*rows, Axis::column);
    REQUIRE(f.has_value());
    CHECK((*f)[0] == doctest::Approx(0.0).epsilon(1e-5));
    CHECK((*f)[1] == doctest::Approx(-1.0).epsilon(1e-5));
    // the same rows as his, whichever way the rows are read
    for (int deg = -150; deg <= 180; deg += 30) {
        const auto r = SpawnRows(QuatOf(deg * kDeg), s);
        REQUIRE(r.has_value());
        const Rows t = Turned(deg * kDeg);
        for (int i = 0; i < 9; ++i) CHECK((*r)[i] == doctest::Approx(t[i]).epsilon(1e-5));
    }
    // none: not known, switched off, not finite, zero, or tilted over
    CHECK_FALSE(SpawnRows(std::nullopt, s).has_value());
    Switches off = s;
    off.turn = false;
    CHECK_FALSE(SpawnRows(QuatOf(1.0), off).has_value());
    CHECK_FALSE(SpawnRows(Quat{0, std::nanf(""), 0, 1}, s).has_value());
    CHECK_FALSE(SpawnRows(Quat{0, 0, 0, 0}, s).has_value());
    const double tilt = 60 * kDeg;   // 60 degrees about x
    CHECK_FALSE(SpawnRows(Quat{static_cast<float>(std::sin(tilt / 2)), 0, 0, static_cast<float>(std::cos(tilt / 2))}, s)
                    .has_value());
    const double small = 10 * kDeg;   // 10 degrees about x: still upright enough
    CHECK(SpawnRows(Quat{static_cast<float>(std::sin(small / 2)), 0, 0, static_cast<float>(std::cos(small / 2))}, s)
              .has_value());
    // Only his turn about the up axis is handed on, never his tilt (review 1, e): tilted 10 or 30 degrees about x or z
    // on top of a turn about y, she is made upright, turned as he is turned about y.
    for (const int yaw_deg : {-135, -40, 0, 75, 160})
        for (const int tilt_deg : {10, 30, -30})
            for (const int about : {0, 2}) {
                CAPTURE(yaw_deg);
                CAPTURE(tilt_deg);
                CAPTURE(about);
                const double yaw = yaw_deg * kDeg, tilt = tilt_deg * kDeg;
                // q = turn about y, then the tilt about the world's x or z (q_tilt * q_yaw)
                const double ty = std::sin(yaw / 2), tw = std::cos(yaw / 2), st = std::sin(tilt / 2), ct = std::cos(tilt / 2);
                const Quat q = about == 0 ? Quat{float(st * tw), float(ct * ty), float(-st * ty), float(ct * tw)}
                                          : Quat{float(st * ty), float(ct * ty), float(st * tw), float(ct * tw)};
                const auto rows2 = SpawnRows(q, s);
                REQUIRE(rows2.has_value());
                const Rows want = Turned(yaw);
                for (int i = 0; i < 9; ++i) CHECK((*rows2)[i] == doctest::Approx(want[i]).epsilon(1e-5));
                CHECK((*rows2)[4] == doctest::Approx(1.0f));   // (upright)
                CHECK((*rows2)[1] == 0.0f);
                CHECK((*rows2)[3] == 0.0f);
                CHECK((*rows2)[5] == 0.0f);
                CHECK((*rows2)[7] == 0.0f);
            }
}

TEST_CASE("cam2 start, her forward axis is learned from her walks") {
    SUBCASE("rows as the fairy code reads them: column") {
        AxisVote v;
        const double theta = 50 * kDeg;
        bool decided = false;
        for (int i = 0; i < 40 && !decided; ++i) decided = v.See(Turned(theta), 0.05 * std::sin(theta), 0.05 * std::cos(theta));
        CHECK(decided);
        CHECK(v.Use(Axis::row) == Axis::column);
    }
    SUBCASE("rows the other way round: row") {
        AxisVote v;
        const double theta = -120 * kDeg;
        bool decided = false;
        for (int i = 0; i < 40 && !decided; ++i)
            decided = v.See(Transposed(Turned(theta)), 0.05 * std::sin(theta), 0.05 * std::cos(theta));
        CHECK(decided);
        CHECK(v.Use(Axis::column) == Axis::row);
    }
    SUBCASE("her model looks down its -z: column-back") {
        AxisVote v;
        const double theta = 50 * kDeg;
        bool decided = false;
        // (the rows say +z is at theta, she walks the opposite way, frame after frame)
        for (int i = 0; i < 40 && !decided; ++i) decided = v.See(Turned(theta), -0.05 * std::sin(theta), -0.05 * std::cos(theta));
        CHECK(decided);
        CHECK(v.Use(Axis::column) == Reading{Axis::column, true});
        CHECK(v.Votes(Reading{Axis::column, true}) == 20);
        CHECK(v.Total() == 20);
        // the yaw behind her is then the other side
        const auto front = YawBehind(Turned(theta), Axis::column), back = YawBehind(Turned(theta), Reading{Axis::column, true});
        REQUIRE(front.has_value());
        REQUIRE(back.has_value());
        CHECK(AngleDiff(*front, *back) == doctest::Approx(kPi).epsilon(1e-6));
    }
    SUBCASE("straight along z the readings agree: no vote") {
        AxisVote v;
        for (int i = 0; i < 100; ++i) v.See(Turned(0.0), 0.0, 0.05);
        CHECK_FALSE(v.Decided());
        CHECK(v.Use(Axis::column) == Axis::column);
    }
    SUBCASE("standing or nudged: no vote") {
        AxisVote v;
        for (int i = 0; i < 100; ++i) v.See(Turned(1.0), 0.001, 0.001);
        CHECK(v.Column() + v.Row() == 0);
    }
    SUBCASE("a mixed walk does not decide") {
        AxisVote v;
        const double theta = 70 * kDeg;
        for (int i = 0; i < 30; ++i) {
            v.See(Turned(theta), 0.05 * std::sin(theta), 0.05 * std::cos(theta));
            v.See(Transposed(Turned(theta)), 0.05 * std::sin(theta), 0.05 * std::cos(theta));
        }
        CHECK_FALSE(v.Decided());
    }
}

// Review 1, f: the vote was decided once and never looked at again, so a first move that was a knock-back (she slides
// backward, facing the thing that hit her) could decide it wrongly for the whole session.
TEST_CASE("cam2 start, the vote runs again in rounds, a wrong first decision is put right by her next walk") {
    const double theta = 50 * kDeg;
    const Rows r = Turned(theta);
    const double fx = 0.05 * std::sin(theta), fz = 0.05 * std::cos(theta);
    AxisVote v;
    // Knocked back for 20 frames: she moves against her facing. Decided wrongly: column-back.
    bool decided = false;
    for (int i = 0; i < 20; ++i) decided = v.See(r, -fx, -fz) || decided;
    REQUIRE(decided);
    REQUIRE(v.Use(Axis::column) == Reading{Axis::column, true});
    // She walks forward: the next round changes it, and says so once.
    int said = 0;
    for (int i = 0; i < 40; ++i) said += v.See(r, fx, fz) ? 1 : 0;
    CHECK(said == 1);
    CHECK(v.Use(Reading{Axis::row, true}) == Reading{Axis::column, false});
    CHECK(v.Changes() == 1);
    CHECK(v.Votes(Reading{Axis::column, false}) == 20);   // (the votes shown are the round's that decided it)
    CHECK(v.Total() == 20);
    // Decided right, a short knock-back later changes nothing, and neither do rounds that confirm it.
    for (int i = 0; i < 10; ++i) said += v.See(r, -fx, -fz) ? 1 : 0;
    for (int i = 0; i < 200; ++i) said += v.See(r, fx, fz) ? 1 : 0;
    CHECK(said == 1);
    CHECK(v.Use(Reading{Axis::row, true}) == Reading{Axis::column, false});
    CHECK(v.Changes() == 1);
    // A later round with no clear winner starts again: an even mix never changes the reading.
    for (int i = 0; i < 400; ++i) said += v.See(r, (i % 2) ? fx : -fx, (i % 2) ? fz : -fz) ? 1 : 0;
    CHECK(said == 1);
    CHECK(v.Changes() == 1);
    // ... and a clear round after the mix still can (the mix is not carried along for ever).
    for (int i = 0; i < 120; ++i) said += v.See(r, -fx, -fz) ? 1 : 0;
    CHECK(v.Changes() == 2);
    // In Facing: the line for the log says it changed.
    Facing f{Switches{}};
    Vec3 at{0, 0, 0};
    f.Step(at, r);
    for (int i = 0; i < 20; ++i) at[0] -= fx, at[2] -= fz, f.Step(at, r);
    CHECK(f.VoteText().find("column-back (learned") == 0);
    bool now = false;
    for (int i = 0; i < 40; ++i) at[0] += fx, at[2] += fz, f.Step(at, r), now = now || f.DecidedNow();
    CHECK(now);
    CHECK(f.VoteText().find("column (learned") == 0);
    CHECK(f.VoteText().find("changed 1 times") != std::string::npos);
}

TEST_CASE("cam2 start, Facing gives the yaw behind her and learns while she walks") {
    Switches s;
    Facing f(s);
    // (50 degrees: a walk along a world axis votes for nothing, there two of the four readings agree)
    const double theta = 50 * kDeg;
    const double fx = std::sin(theta), fz = std::cos(theta);   // her true forward
    // no rows: none
    CHECK_FALSE(f.Step(Vec3{0, 0, 0}, std::nullopt).has_value());
    // transposed rows (row reading): before learning, the default column reading gives the mirrored facing
    const Rows r = Transposed(Turned(theta));
    const auto before = f.Step(Vec3{0, 0, 0}, r);
    REQUIRE(before.has_value());
    CHECK(AngleDiff(*before, YawBehind(-fx, fz)) < 1e-5);
    // she walks along her forward, Z held frames do not count
    Vec3 at{0, 0, 0};
    for (int i = 0; i < 10; ++i) at[0] += 0.05 * fx, at[2] += 0.05 * fz, f.Step(at, r, false);
    CHECK_FALSE(f.DecidedNow());
    bool said = false;
    for (int i = 0; i < 30; ++i) {
        at[0] += 0.05 * fx, at[2] += 0.05 * fz;
        f.Step(at, r);
        said = said || f.DecidedNow();
    }
    CHECK(said);
    const auto after = f.Step(at, r);
    REQUIRE(after.has_value());
    CHECK(AngleDiff(*after, YawBehind(fx, fz)) < 1e-5);
    CHECK(f.VoteText().find("row (learned") == 0);
    CHECK(f.VoteText().find("row 20") != std::string::npos);
    // a jump (teleport) is not a walk
    Facing g(s);
    g.Step(Vec3{0, 0, 0}, Turned(theta));
    for (int i = 0; i < 40; ++i) g.Step(Vec3{static_cast<double>(i % 2) * 6.0, 0, static_cast<double>(i % 2) * 5.0}, Turned(theta));
    CHECK(g.VoteText().find("default") != std::string::npos);
    // a walk along a world axis: two readings agree, nothing is decided
    Facing ax(s);
    Vec3 p{0, 0, 0};
    for (int i = 0; i < 60; ++i) p[0] += 0.05, ax.Step(p, Turned(90 * kDeg));
    CHECK(ax.VoteText().find("default") != std::string::npos);
    // switched off: none, as before
    Switches off = s;
    off.start = false;
    Facing h(off);
    CHECK_FALSE(h.Step(Vec3{0, 0, 0}, Turned(theta)).has_value());
}

TEST_CASE("cam2 start, the Driver starts behind her, not at player 1's camera yaw") {
    // sak14 warp-market-join: player 1's camera looks along -z (yaw 0); she was made facing +z (the identity), so a
    // camera at player 1's yaw looked at her face.
    const double p1_cam_yaw = 0.0;
    const Rows identity = Turned(0.0);
    SUBCASE("before (no own yaw): the camera faces her face") {
        CoopLocalCam2::Driver d;
        const auto out = d.Step(Frame({0, 0, 0}, std::nullopt, p1_cam_yaw));
        REQUIRE(out.look.has_value());
        CHECK(out.restarted);
        CHECK(AngleDiff(LookFacing(*out.look), FacingOf(0.0)) > 170 * kDeg);   // looking against her facing
        CHECK_FALSE(d.StartedByOwn());
    }
    SUBCASE("after: behind her own facing") {
        CoopLocalCam2::Driver d;
        const auto out = d.Step(Frame({0, 0, 0}, YawBehind(identity, Axis::column), p1_cam_yaw));
        REQUIRE(out.look.has_value());
        CHECK(AngleDiff(LookFacing(*out.look), FacingOf(0.0)) < 1e-6);   // looking the way she faces
        CHECK(d.StartedByOwn());
        CHECK(out.look->eye[2] < -1.0);   // the eye behind her (she faces +z)
    }
    SUBCASE("tc1 / tc2: side-on to player 1's view, the camera still goes behind her") {
        for (int deg : {-90, 90, 135}) {
            CoopLocalCam2::Driver d;
            const auto out = d.Step(Frame({5, 1, -3}, YawBehind(Turned(deg * kDeg), Axis::column), p1_cam_yaw));
            REQUIRE(out.look.has_value());
            CHECK(AngleDiff(LookFacing(*out.look), FacingOf(deg * kDeg)) < 1e-6);
        }
    }
}

TEST_CASE("cam2 start, a restart after a jump is behind her as well") {
    CoopLocalCam2::Driver d;
    const double first = YawBehind(Turned(0.0), Axis::column).value();
    for (int i = 0; i < 60; ++i) d.Step(Frame({0, 0, 0}, first, 0.0));
    // a respawn or teleport 20 m off, now facing -x
    const double theta = -90 * kDeg;
    const auto out = d.Step(Frame({20, 0, 0}, YawBehind(Turned(theta), Axis::column), 0.0));
    CHECK(out.restarted);
    REQUIRE(out.look.has_value());
    CHECK(AngleDiff(LookFacing(*out.look), FacingOf(theta)) < 1e-6);
}

TEST_CASE("cam2 start, the settle snaps behind her when the game turns her after making her") {
    const double made = YawBehind(Turned(0.0), Axis::column).value();          // the frame she is made: identity
    const double turned = YawBehind(Turned(kPi), Axis::column).value();        // a few frames on: the turn she was given
    SUBCASE("snaps once") {
        CoopLocalCam2::Driver d;
        d.Step(Frame({0, 0, 0}, made, 0.0));
        for (int i = 0; i < 3; ++i) d.Step(Frame({0, 0, 0}, made, 0.0));
        const auto out = d.Step(Frame({0, 0, 0}, turned, 0.0));
        CHECK(out.restarted);
        CHECK(d.Resnaps() == 1);
        REQUIRE(out.look.has_value());
        CHECK(AngleDiff(LookFacing(*out.look), FacingOf(kPi)) < 1e-6);
        // stays: no further snap while she keeps that facing
        for (int i = 0; i < 10; ++i) CHECK_FALSE(d.Step(Frame({0, 0, 0}, turned, 0.0)).restarted);
        CHECK(d.Resnaps() == 1);
    }
    SUBCASE("not after the settle time") {
        CoopLocalCam2::Driver d;
        for (int i = 0; i < 30; ++i) d.Step(Frame({0, 0, 0}, made, 0.0));   // 1 s
        CHECK_FALSE(d.Step(Frame({0, 0, 0}, turned, 0.0)).restarted);
        CHECK(d.Resnaps() == 0);
    }
    SUBCASE("not once her player turned the camera") {
        CoopLocalCam2::Driver d;
        auto in = Frame({0, 0, 0}, made, 0.0);
        d.Step(in);
        in.sticks = std::array<std::int32_t, 4>{0, 0, 30000, 0};
        d.Step(in);
        in.sticks.reset();
        in.own_yaw = turned;
        CHECK_FALSE(d.Step(in).restarted);
        CHECK(d.Resnaps() == 0);
    }
    SUBCASE("not once she walks") {
        CoopLocalCam2::Driver d;
        d.Step(Frame({0, 0, 0}, made, 0.0));
        d.Step(Frame({0.05, 0, 0}, made, 0.0));
        CHECK_FALSE(d.Step(Frame({0.05, 0, 0}, turned, 0.0)).restarted);
    }
    SUBCASE("a small turn is no snap") {
        CoopLocalCam2::Driver d;
        d.Step(Frame({0, 0, 0}, made, 0.0));
        CHECK_FALSE(d.Step(Frame({0, 0, 0}, made + 10 * kDeg, 0.0)).restarted);
    }
    SUBCASE("settle 0: no snap") {
        CoopLocalCam2::Driver d;
        d.Step(Frame({0, 0, 0}, made, 0.0, 0.0));
        CHECK_FALSE(d.Step(Frame({0, 0, 0}, turned, 0.0, 0.0)).restarted);
    }
    SUBCASE("she keeps turning (a spin): three snaps at most for one start, all inside the one settle time") {
        CoopLocalCam2::Driver d;
        d.Step(Frame({0, 0, 0}, made, 0.0));
        int restarts = 0;
        for (int i = 1; i <= 20; ++i)   // (0.67 s, 30 degrees more each frame)
            restarts += d.Step(Frame({0, 0, 0}, made + i * 30 * kDeg, 0.0)).restarted ? 1 : 0;
        CHECK(restarts == CoopLocalCam2::kMostResnaps);
        CHECK(d.Resnaps() == CoopLocalCam2::kMostResnaps);
        // a snap does not start the settle time again: 0.75 s after the first start nothing snaps any more
        CoopLocalCam2::Driver e;
        e.Step(Frame({0, 0, 0}, made, 0.0));
        for (int i = 0; i < 15; ++i) e.Step(Frame({0, 0, 0}, made, 0.0));                    // 0.5 s
        CHECK(e.Step(Frame({0, 0, 0}, made + 90 * kDeg, 0.0)).restarted);                   // snap 1 at 0.53 s
        for (int i = 0; i < 9; ++i) e.Step(Frame({0, 0, 0}, made + 90 * kDeg, 0.0));        // to 0.87 s
        CHECK_FALSE(e.Step(Frame({0, 0, 0}, made + 180 * kDeg, 0.0)).restarted);
        CHECK(e.Resnaps() == 1);
        // a new start (a jump) has its own three
        const auto jumped = e.Step(Frame({30, 0, 0}, made, 0.0));
        CHECK(jumped.restarted);
        CHECK(e.Step(Frame({30, 0, 0}, made + 90 * kDeg, 0.0)).restarted);
        CHECK(e.Resnaps() == 2);
    }
    SUBCASE("while Z-targeting: no snap") {
        CoopLocalCam2::Driver d;
        d.Step(Frame({0, 0, 0}, made, 0.0));
        auto in = Frame({0, 0, 0}, turned, 0.0);
        in.lock = CoopLocalCam2::Vec3{0, 0, 0.3};   // (nearer than kLockNear: no recentre of its own)
        CHECK_FALSE(d.Step(in).restarted);
    }
}

TEST_CASE("cam2 start, the camera switched off still answers nothing") {
    CoopLocalCam2::Switches s;
    s.cam = false;
    CoopLocalCam2::Driver d(s);
    CHECK_FALSE(d.Step(Frame({0, 0, 0}, 1.0, 0.0)).look.has_value());
}
