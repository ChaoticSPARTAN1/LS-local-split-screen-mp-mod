// Tests for the Ocarina's turn while it is placed at the puppet's lips (lichii/hook/coop_pose.cpp, OcarinaHold).
// Fixtures: Link's own hold, the Ocarina's (Weapon_R's) axes in his Head's frame (x up the neck, y the face, z his
// left), in his Ocarina_<Age>_Blow_lp pose, as the offline simulation measured them (Coop/ocarina-sim, 2026-11-16;
// rounded, made orthonormal). The real coop_pose.cpp run on Saria's skeleton keeps them within 0.2 degrees.
#include <doctest/doctest.h>

#include <array>
#include <cmath>

#include "coop_pose.h"

namespace {

using CoopPose::Quat;
using CoopPose::Vec3;

Quat Mul(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat Inv(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Quat About(Vec3 axis, float deg) {
    const float n = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    const float h = std::sin(deg * 3.14159265f / 360.0f) / n;
    return {axis[0] * h, axis[1] * h, axis[2] * h, std::cos(deg * 3.14159265f / 360.0f)};
}
// A rotation from its axes (the images of x, y, z), maths form: the game's rows are the axes (coop_pose.cpp,
// OcarinaFrame), its quaternion the conjugate.
Quat FromAxes(const Vec3& x, const Vec3& y, const Vec3& z) {
    return Inv(CoopPose::RowsToQuat(CoopPose::Rows{x[0], x[1], x[2], y[0], y[1], y[2], z[0], z[1], z[2]}));
}
float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float AxisDeg(const Vec3& a, const Vec3& b) {   // (the angle between two directions; the fixtures are rounded, not unit)
    const float d = Dot(a, b) / std::sqrt(Dot(a, a) * Dot(b, b));
    return std::acos(std::fmin(1.0f, std::fmax(-1.0f, d))) * 57.29578f;
}

struct Hold {
    Vec3 x, y, z;   // body, tube (toward the mouthpiece), holes' side; in the head's frame
};
constexpr Hold kChild{{0.151f, -0.289f, 0.945f}, {0.471f, -0.819f, -0.326f}, {0.869f, 0.495f, 0.012f}};
constexpr Hold kAdult{{0.181f, -0.382f, 0.906f}, {0.426f, -0.800f, -0.423f}, {0.886f, 0.463f, 0.018f}};

}  // namespace

TEST_CASE("ocarina: the placed Ocarina keeps Link's hold against the head through the bow, child and adult") {
    for (const Hold& h : {kChild, kAdult}) {
        // her head somewhere in the world, then bowed 7 degrees about its side (as OcarinaToMouth bows it)
        const Quat head_before = Mul(About({0, 1, 0}, 35), About({1, 0.2f, 0}, -12));
        const Quat head_now = Mul(About(CoopPose::RotateBy(head_before, Vec3{0, 0, 1}), 7), head_before);
        const Quat hand = Mul(head_before, FromAxes(h.x, h.y, h.z));   // (the retargeted Weapon_R: Link's hold)
        const Quat held = CoopPose::OcarinaHold(head_now, head_before, hand);
        // its axes against the bowed head: Link's, within 0.5 degrees
        const Quat in_head = Mul(Inv(head_now), held);
        CHECK(AxisDeg(CoopPose::RotateBy(in_head, Vec3{1, 0, 0}), h.x) < 0.5f);
        CHECK(AxisDeg(CoopPose::RotateBy(in_head, Vec3{0, 1, 0}), h.y) < 0.5f);
        CHECK(AxisDeg(CoopPose::RotateBy(in_head, Vec3{0, 0, 1}), h.z) < 0.5f);
        // no bow: the hand as it was
        const Quat same = CoopPose::OcarinaHold(head_before, head_before, hand);
        CHECK(std::fabs(std::fabs(Dot({same[0], same[1], same[2]}, {hand[0], hand[1], hand[2]}) + same[3] * hand[3]) - 1.0f) < 1e-5f);
    }
}

TEST_CASE("ocarina: the older made-up level frame is 20 to 30 degrees off Link's real hold (why the hold is kept)") {
    // the head at rest in its own frame: up x, forward y
    const Vec3 up{1, 0, 0}, forward{0, 1, 0};
    for (const Hold& h : {kChild, kAdult}) {
        const Quat now = FromAxes(h.x, h.y, h.z);
        const Quat made = CoopPose::OcarinaFrame(forward, up, now, 15.0f * 3.14159265f / 180.0f);
        const float tube = AxisDeg(CoopPose::RotateBy(made, Vec3{0, 1, 0}), h.y);
        INFO("tube apart " << tube << " degrees");
        CHECK(tube > 20.0f);
        CHECK(tube < 30.0f);
        // Link's tube rises into his mouth, 25 to 28 degrees, and leans to the side; the made-up one does not lean
        CHECK(std::asin(h.y[0]) * 57.29578f > 24.0f);
        CHECK(std::fabs(h.y[2]) > 0.3f);
        CHECK(std::fabs(CoopPose::RotateBy(made, Vec3{0, 1, 0})[2]) < 0.01f);
    }
}

TEST_CASE("ocarina: a held item's actor pose from its bone's world matrix is the game's own (Link's Ocarina, round 2)") {
    // Link's Weapon_R world matrix and his Root's (skeleton world array, rows p' = p * M; moved origin) and his actor
    // position, as the game had them; the game put his Ocarina actor at the place and rows below (dumps/round2).
    const std::array<float, 16> weapon{-0.590262f, 0.253395f, -0.766409f, 0, -0.483241f, 0.649593f, 0.586948f, 0,
                                       0.646583f,  0.716813f, -0.260979f, 0, 8.551063f,  4.426641f, 9.562444f, 0};
    const Vec3 root_world{8.332825f, 3.145996f, 9.640625f}, actor{198.3328f, 163.1460f, 309.6406f};
    const CoopPose::HeldPose p = CoopPose::HeldItemPose(weapon, actor, root_world);
    const Vec3 want_at{198.5511f, 164.4266f, 309.5624f};
    const std::array<float, 9> want_rows{-0.59026f, -0.48324f, 0.64658f, 0.25339f, 0.64959f, 0.71681f,
                                         -0.76641f, 0.58695f,  -0.26098f};
    for (int c = 0; c < 3; ++c) CHECK(p.position[c] == doctest::Approx(want_at[c]).epsilon(1e-5));
    for (int k = 0; k < 9; ++k) CHECK(p.rows[k] == doctest::Approx(want_rows[k]).epsilon(1e-3));
    // a scaled owner (Saria's 1.175): the rows keep the bone's scale, so the item is drawn as big as her hands
    std::array<float, 16> scaled = weapon;
    for (int k = 0; k < 12; ++k)
        if (k % 4 != 3) scaled[k] *= 1.175f;
    const CoopPose::HeldPose q = CoopPose::HeldItemPose(scaled, actor, root_world);
    CHECK(std::sqrt(q.rows[0] * q.rows[0] + q.rows[3] * q.rows[3] + q.rows[6] * q.rows[6]) == doctest::Approx(1.175f).epsilon(1e-4));
}
