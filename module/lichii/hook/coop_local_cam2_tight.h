// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (rc2-auto-15, ledger B076): player 2's camera in tight places. Credit: ChaoticSPARTAN1.
//
// What went wrong (rounds rc2r1 and sak13, Link's house): the module cannot cast the game's rays, so player 2's camera
// has no collision of its own. The pull-in (coop_local_cam2_pull.h) only knew one thing: whether the small depth patch
// at the centre of her half, where she stands, is hidden. And when the thing hiding her was nearer than 1.7 m it did not
// come closer: it kept 1.7 m and ROSE (up to 40 degrees more, to 70), on the guess that the space over a wall is free.
// Indoors it is not: the camera went up among the lamp, the bowl and the jug and looked straight down on her (sak13
// r6-p2-out, the log's "distance 1.70 m, raised 36 deg"). Nothing looked at where the camera itself was, so pots, a door
// frame or a plank right at the lens filled her half while the centre patch still saw her (rc2r1 r14-1-walk,
// kid-sw-4-forward, f-01-walk, f-02-walk).
//
// What this does instead, in place of Pull::Feed and Pull::Apply (the Guard: Feed, FeedWide and Apply; LocalAltStep in
// coop_hookshot.cpp calls them):
// - CLOSER, NOT UP. The line from the camera to her is the one stretch the depth probe has seen to be free, so the
//   camera only ever moves along it, toward her: down to Switches::min_dist (0.9 m, round M10's) behind her. The
//   comfortable minimum (Params::min_dist, 1.7 m) is kept while the thing in the way allows it.
// - LOWER WHEN CLOSE. Inside the comfortable minimum the eye also comes straight down toward a nearly level look
//   (kLowPitch), as the game's own camera does at a wall: over her shoulder, not down on her head. Straight down, so it
//   comes no nearer to the wall.
// - UP ONLY AS THE LAST RESORT: when even the minimum is behind the wall (she stands with her back to it), the camera
//   rises at that short distance (never past kRisePitchMax), where it is still over her own head. The rise turns the
//   eye about her body's place on the camera's line, but never about a place in front of the look-at point: while she
//   runs her body leads the look-at point (it trails her by 0.15 s of her speed), and turned about her body the eye
//   passed over the look-at point (a look of 69 to 80 degrees down, on paper a view turned round; review 1, a). So the
//   look, measured at the look-at point, is never steeper than kRisePitchMax (or the driver's own look, when that is
//   steeper), and the eye stays behind the look-at point.
//   With a wall 0.45 to 1.2 m behind her this is a close view from over her head, 37 to 60 degrees down: that is the
//   guard working (the other choice is the wall), and the matrix's corner stills (E-CAM3) pass with it.
// - THE LENS. With the renderer's wide probe (hos_coop_local_view_probe_wide, a grid of patches over her whole half;
//   the stream's optional patches/rc2-auto-15-renderer.patch) anything nearer than kLensNear to the camera in most of a patch, for kConfirmS, is
//   kept as a point where it is in the world, and the camera comes in past it. Without that renderer the grid never
//   comes and only the centre patch is used, as before.
// - REMEMBERED. A kept point that no longer blocks stays Switches::remember_s (10 s, was 3 s), so walking about one
//   room does not push the camera into the same cupboard again and again. The points do not age while no probe comes
//   (the pause screen, a menu: her view is not drawn), so the camera is where it was when the picture splits again.
// - THE OTHER PLAYER IS NO WALL. A point first seen at the other player (within kMoverNear of his feet, in the frame the
//   probe was drawn in: his place is kept with each look) is his: it says HIS BODY hid her. While his place is known
//   (LocalAltStep tells it every frame) the guard works with his body itself, not with the spot where the probe met it:
//   a capsule kMoverBody (0.4 m) round his upright axis, as tall as his age makes him (OtherTop: the module's own head
//   heights, 1.35 / 1.9 m, plus his hat), or as high as the probe met him if that is higher.
//   (1) IN HER WAY: where that body crosses her camera's line as it is now (her body to the full-distance eye), the
//       camera stops kMargin in front of the body's FAR side (toward her), never in it. Before, it stopped kMargin in
//       front of the spot the probe met, which is his NEAR side: with a body wider than 0.15 m round that put the eye
//       inside him (0.0 to 0.05 m from his axis in every frame he stood on her line; RC2's pull 0.3 to 0.8 m). And it
//       holds while his body is in her way, wherever the spot is now: when she walks and he follows on her line, or he
//       walks up her line toward her, the camera stays in front of him and does not go out and in.
//   (2) ASIDE: the point goes kMoverLeftS (0.3 s) after his body is more than kMoverClear (0.25 m) from her camera's
//       line, he has moved kMoverStep (0.15 m) or more over the ground from where he stood when it was kept,
//       and the probe has not seen it for kMoverLeftS: WHETHER OR NOT the spot still lies on her line. "From her line"
//       is measured to his whole body, so it also covers his walking back along her line to where it passes over his
//       head, past the full-distance eye, or past her. One step aside (0.3 m or more) is enough; a shuffle on her line
//       (0.2 m), or a stand beside it that the probe still sees hide her, keeps the point. kMoverClear is small on
//       purpose: too small costs one ease out and in (the probe sees him hide her again and keeps a new point where he
//       now stands, which then stays: he has not moved from it); too large held her camera in for the hold time.
//   So when he steps aside or walks off while she stands still, her camera is back out about 2 s after he left (0.3 s
//   for the probe, 0.3 s, then the ease out). While his body is in her way it stays, as a wall would: he hides her.
//   His points do not make the camera stay in after him (no linger). When his place is not known, the spot counts as
//   a wall's with his body's depth (2 kMoverBody) behind it, and the point goes kMoverS (3 s) after it last blocked.
//   A point seen once without him near is a wall's for good. If he stood at a real wall when it was first seen, the
//   camera goes out and the wall is seen again (0.3 s of it) when he moves off her line; once he is more than
//   kMoverNear from it, that wall is a wall's. kMoverNear stays wide on purpose: a wall read as his costs that 0.3 s,
//   his body read as a wall cost the hold time (review 1 and 2's blockers).
//   [Review 1, blocker 1: before, the 3 s only counted from the last frame the point lay on her line; with her camera at
//   rest the line never left it, so only the hold time (60 s) dropped it. Review 2, blocker 1: the round-2 rule ("gone"
//   once he is 1.2 m from the spot) kept the point 60 s after a step aside of 0.5 to 1.1 m: he no longer hid her but
//   was still within 1.2 m of it. The root of both: his point was handled as a wall at a fixed spot, and once the camera
//   is in front of a spot the probe can never see it again, so only a guess about the spot could let it go. Now his
//   point is his body, whose place is known every frame.]
// - OTHER THINGS THAT MOVE (a door, a person, an animal) are not known to the module. One that hid her and then went
//   keeps her camera in until she walks or turns her camera (then remember_s, 10 s) or, while she stands still, for
//   the hold time (60 s). The hold time is long on purpose: each check of a point that is a real wall shows that wall
//   for 0.3 s, and walls are the bug. LICHII_COOP_LOCAL_CAM2_TIGHT_HOLD=20 is RC2's.
// - STAYS IN A WHILE. After the last wall stopped blocking, the camera keeps its short distance for Switches::linger_s
//   (3 s) before it eases back out. In a small room every turn puts another wall on its line: going out and in again
//   each time showed that wall for the 0.3 s the probe needs. Staying short, the next wall is mostly beyond it.
// - THE PROBE IS OLD. A probe is of the frame drawn about Switches::lag_s (0.12 s) ago: four frames in the renderer, plus
//   the frame it was drawn in [the exact lag is not measured: an estimate]. Each is placed with the look of that time
//   (a short history), not the newest one: RC2 used the newest, so while the camera eased in, or she walked, the kept
//   point slid toward her by the way the camera had gone since, and the camera came in too far and stayed there.
//   And while the camera itself comes in fast (more than kUnsteady nearer within the time a probe may be old), probes
//   keep the "hidden" count going but place nothing: an error in the lag would be an error in the place, straight
//   toward her. The point kept before the camera moved stays where it is.
// - A WALL IS UPRIGHT. A kept point blocks the camera's line where the line is over the point's own spot on the ground,
//   not where the point is nearest to the line: the lowered or raised eye sees the same wall at another height, and
//   that must not read as a nearer wall.
// - NOT SEEN (a limit of the centre probe, as in RC2): a wall nearer than kSkin (0.45 m) behind her reads as her own
//   body, so with her back flat against a wall the camera can still be behind that wall. The next round's log line
//   ("tight: comes in") tells how often the guard acts at all; a still of her backed against a wall decides this one.
// - HER BODY, NOT THE LOOK-AT POINT. Every distance is measured from her body's place on the camera's line, which is the
//   look-at point for the follow camera but not for a view that looks past her (an aim view looks 2 m ahead of her:
//   measured from the look-at point, "1.7 m" would put the camera in front of her). The lowering and the rise only act
//   while the camera looks at her.
// Off: LICHII_COOP_LOCAL_CAM2_TIGHT=0 (RC2's pull exactly: LocalAltStep then feeds and applies Pull as before). Also off
// with LICHII_COOP_LOCAL_CAM2_PULL_EASE=0 (round M10's pull was asked for) and with the pull itself off. Parts:
// _TIGHT_LOW=0 (no lowering), _TIGHT_RISE=0 (never up; also LICHII_COOP_LOCAL_CAM2_LIFT=0), _TIGHT_LENS=0 (the wide
// probe is not used), _TIGHT_MIN=<metres, 0.6 to 1.7>, _TIGHT_REMEMBER=<seconds, 3 to 120>, _TIGHT_HOLD=<seconds, 5 to 600:
// a point that still blocks is checked again after this long, default 60; RC2: 20>, _TIGHT_LINGER=<seconds, 0 to 30>,
// _TIGHT_LAG=<seconds, 0 to 0.5>,
// _TIGHT_FLIP_Y=1 (the wide probe's rows run from the bottom), _TIGHT_BODY=0 (the other player's point counts at its
// spot, as fix round 3: no stop in front of his whole body; when it goes is unchanged).
// Standard C++ only, so the tests build it (tests/lichii/local_cam2_tight_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <vector>

#include "coop_local_cam2_pull.h"

namespace CoopLocalCam2Tight {

using Vec3 = CoopLocalCam2Pull::Vec3;
using CoopLocalCam2Pull::kPi;

inline constexpr double kTightMin = 0.9;                    // never nearer than this behind her (round M10's minimum)
inline constexpr double kLowPitch = 14.0 * kPi / 180.0;     // the look at the minimum (the game's lock-on camera's)
inline constexpr double kRisePitchMax = 60.0 * kPi / 180.0; // the last resort: up, but never steeper than this
inline constexpr double kPlainNear = 1.5;                   // the camera "looks at her": her body this near the look-at point
inline constexpr double kRememberS = 10.0;                  // a point that no longer blocks is kept this long
inline constexpr double kTightHoldS = 60.0;                 // a point that still blocks is dropped (checked again) after this
inline constexpr double kLingerS = 3.0;                      // the short distance is kept this long after the last block
inline constexpr double kProbeLagS = 0.12;                  // a probe is of the frame drawn about this long ago [estimate]
inline constexpr std::size_t kHistory = 48;                 // the looks kept for that (1.6 s at 30 a second)
inline constexpr double kUnsteady = 0.3;                    // the camera came this much nearer while a probe was under way: not placed
inline constexpr double kUprightCos = 0.2;                  // the "wall is upright" rule holds while the camera looks less than 78 degrees down
inline constexpr double kMoverS = CoopLocalCam2Pull::kForgetS;   // ... but one at the other player only this long
inline constexpr double kMoverNear = 0.8, kMoverTall = 2.2; // "at the other player": this near over the ground, this tall
inline constexpr double kMoverBody = 0.4;                   // his body: this far round his upright axis at most (his shoulders,
                                                            //     a shield on his back); the camera stops in front of all of it
inline constexpr double kMoverTopChild = 1.45, kMoverTopAdult = 2.0;   // ... and this tall (the top of Link's head by age,
                                                            //     coop_hook.cpp HeadHeight 1.35 / 1.9, plus 0.1 m: his hat)
inline constexpr double kMoverClear = 0.25;                 // he has left a point of his: his body more than this from her
                                                            //     camera's line (her body to the full-distance eye),
inline constexpr double kMoverStep = 0.15;                  //     he moved this far from where he stood when it was kept,
                                                            //     and the probe has not seen it for kMoverLeftS:
inline constexpr double kMoverLeftS = 0.3;                  // ... for this long: the point goes, on her line or not
inline constexpr double OtherTop(bool adult) { return adult ? kMoverTopAdult : kMoverTopChild; }
inline constexpr double kLeastFull = 0.05;                  // a driven eye nearer than this to the look-at point is left alone
inline constexpr double kQuietS = 0.5;                      // no probe for this long: her view is not drawn, time stands
inline constexpr std::size_t kMostPoints = 32;
// The lens (the wide probe): a patch whose median is nearer than kLensNear, and nearer than her body by kLensBody (never
// her own body or what she holds), has something at the lens. The camera stops kLensMargin past it (a pot or a post is
// about that deep, and it is then behind the picture).
inline constexpr double kLensNear = 0.7, kLensBody = 0.55, kLensMargin = 0.5;
inline constexpr int kMostCols = 5, kMostRows = 5;
// The angle of view when the renderer gives none: 45 degrees (coop_look_view.h measured it) in a half 8 wide and 9 high.
inline constexpr double kTanY = 0.41421356237309503;        // tan(22.5 degrees)

struct Switches {
    bool on = true;                   // LICHII_COOP_LOCAL_CAM2_TIGHT=0: RC2's pull exactly
    bool low = true;                  // LICHII_COOP_LOCAL_CAM2_TIGHT_LOW=0: no lowering inside the comfortable minimum
    bool rise = true;                 // LICHII_COOP_LOCAL_CAM2_TIGHT_RISE=0: never up, not even as the last resort
    bool surfaces = true;             // LICHII_COOP_LOCAL_CAM2_SURFACES=0 restores the old probe thresholds
    bool lens = true;                 // LICHII_COOP_LOCAL_CAM2_TIGHT_LENS=0: the wide probe is not used
    bool flip_y = false;              // LICHII_COOP_LOCAL_CAM2_TIGHT_FLIP_Y=1: the wide probe's rows run from the bottom
    bool body = true;                 // LICHII_COOP_LOCAL_CAM2_TIGHT_BODY=0: the other player's point counts at its spot, as
                                      //     fix round 3 (no stop in front of his whole body, none while only his body is in
                                      //     her way); the rules for when it goes stay
    double min_dist = kTightMin;      // LICHII_COOP_LOCAL_CAM2_TIGHT_MIN=<metres, 0.6 to 1.7>
    double remember_s = kRememberS;   // LICHII_COOP_LOCAL_CAM2_TIGHT_REMEMBER=<seconds, 3 to 120>
    double hold_s = kTightHoldS;      // LICHII_COOP_LOCAL_CAM2_TIGHT_HOLD=<seconds, 5 to 600>
    double lag_s = kProbeLagS;        // LICHII_COOP_LOCAL_CAM2_TIGHT_LAG=<seconds, 0 to 0.5>
    double linger_s = kLingerS;       // LICHII_COOP_LOCAL_CAM2_TIGHT_LINGER=<seconds, 0 to 30>

    static Switches FromEnv(const char* (*get)(const char*) = [](const char* n) -> const char* { return std::getenv(n); }) {
        Switches s;
        const auto is = [&](const char* n, const char* w) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, w) == 0;
        };
        s.on = !is("LICHII_COOP_LOCAL_CAM2_TIGHT", "0");
        s.low = !is("LICHII_COOP_LOCAL_CAM2_TIGHT_LOW", "0");
        s.rise = !is("LICHII_COOP_LOCAL_CAM2_TIGHT_RISE", "0");
        s.surfaces = !is("LICHII_COOP_LOCAL_CAM2_SURFACES", "0");
        s.lens = !is("LICHII_COOP_LOCAL_CAM2_TIGHT_LENS", "0");
        s.flip_y = is("LICHII_COOP_LOCAL_CAM2_TIGHT_FLIP_Y", "1");
        s.body = !is("LICHII_COOP_LOCAL_CAM2_TIGHT_BODY", "0");
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_TIGHT_MIN"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 0.6 && d <= 1.7) s.min_dist = d;
        }
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_TIGHT_REMEMBER"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 3.0 && d <= 120.0) s.remember_s = d;
        }
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_TIGHT_HOLD"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 5.0 && d <= 600.0) s.hold_s = d;
        }
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_TIGHT_LINGER"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 0.0 && d <= 30.0 && (d > 0.0 || std::strcmp(v, "0") == 0)) s.linger_s = d;
        }
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_TIGHT_LAG"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 0.0 && d <= 0.5 && (d > 0.0 || std::strcmp(v, "0") == 0)) s.lag_s = d;
        }
        return s;
    }
};

// The wide probe: a grid of patches over player 2's whole part, row 0 the top row, column 0 the left one. For each
// patch two view distances in metres: v[2 i] the near one (its 10th percentile), v[2 i + 1] its median (1e6: nothing).
// tan_x, tan_y: the tangents of half the part's angle of view (0: not known, the defaults are used).
struct Wide {
    int cols = 0, rows = 0, part = -1;
    float tan_x = 0.0f, tan_y = 0.0f;
    std::array<float, 2 * kMostCols * kMostRows> v{};
};

// Any thread: the newest wide probe, each used once (as CoopLocalCam2Pull::Board).
class WideBoard {
public:
    void Put(const float* v, int cols, int rows, int part, float tan_x, float tan_y) {
        if (v == nullptr || cols < 1 || rows < 1 || cols > kMostCols || rows > kMostRows) return;
        std::lock_guard lk(mu_);
        w_.cols = cols, w_.rows = rows, w_.part = part, w_.tan_x = tan_x, w_.tan_y = tan_y;
        for (int i = 0; i < 2 * cols * rows; i++) w_.v[static_cast<std::size_t>(i)] = v[i];
        n_++;
    }
    std::optional<Wide> Take() {
        std::lock_guard lk(mu_);
        if (n_ == taken_) return std::nullopt;
        taken_ = n_;
        return w_;
    }
    std::uint64_t Count() const {
        std::lock_guard lk(mu_);
        return n_;
    }

private:
    mutable std::mutex mu_;
    Wide w_;
    std::uint64_t n_ = 0, taken_ = 0;
};
inline WideBoard& TheWideBoard() {
    static WideBoard b;
    return b;
}

// A place from any three-number array (the game's floats or the camera's doubles).
template <class A>
inline std::optional<Vec3> As(const std::optional<A>& a) {
    if (!a) return std::nullopt;
    return Vec3{static_cast<double>((*a)[0]), static_cast<double>((*a)[1]), static_cast<double>((*a)[2])};
}

// Her body: the point the follow camera looks at (FollowCam: 1.1 m over a child's feet, 1.5 m over an adult's).
inline std::optional<Vec3> BodyOf(const std::optional<Vec3>& feet, bool adult) {
    if (!feet) return std::nullopt;
    return Vec3{(*feet)[0], (*feet)[1] + (adult ? 1.5 : 1.1), (*feet)[2]};
}

// The calc thread.
// In the boss room, a low orbit sweeps through roots and moving legs
// before depth readback catches up. Shorten along the optical axis as
// the player looks up. A level or elevated eye keeps its normal range.
inline void LowOrbit(Vec3& eye, const Vec3& target) {
    const double arm = std::hypot(eye[0] - target[0], eye[2] - target[2]);
    if (!(arm > 1.25 && arm < 5.0 && eye[1] < target[1])) return;
    const double t = std::clamp((target[1] - eye[1]) / (arm * 0.32), 0.0, 1.0);
    const double pull = (1.0 - 1.25 / arm) * t * t * (3.0 - 2.0 * t);
    for (int i = 0; i < 3; ++i) eye[i] += (target[i] - eye[i]) * pull;
}

class Guard {
public:
    explicit Guard(Switches s = {}, CoopLocalCam2Pull::Params p = {}) : s_(s), p_(p) {}

    // Round M10's pull (LICHII_COOP_LOCAL_CAM2_PULL_EASE=0) was asked for by name: it is left alone.
    bool On() const { return s_.on && p_.ease; }

    // A probe of the centre patch (the frame it was read in was drawn with about the look Apply gave last).
    // `other`: the other player's feet, when known.
    void Feed(const CoopLocalCam2Pull::Probe& p, double now_s, const std::optional<Vec3>& other = std::nullopt) {
        using namespace CoopLocalCam2Pull;
        if (!On() || (p.part != 1 && p.part != 3)) return;
        last_probe_ = now_s, probed_ = true;
        other_ = other;
        const Shown* const shown = ShownAt(now_s - s_.lag_s);   // (the look of the frame the probe was read in)
        if (shown == nullptr) return;
        now_s -= skew_;
        const double m = p.q[2];
        const double solid = p.q[static_cast<std::size_t>(kSolid)];
        const Vec3 v = Sub(shown->eye, shown->target);
        const double d = Len(v);
        if (!(d > 1e-3) || !std::isfinite(m) || !(m > 0.0) || !std::isfinite(solid)) return;
        probes_++;
        // (her own body, or beyond it, in a quarter of the patch or more: clear; her body is shown->body from the
        //  look-at point along the line: 0 for the follow camera)
        if (solid >= d - shown->body - kSkin) {
            run_.n = 0;
            return;
        }
        hidden_++;
        if (!Confirmed(run_, now_s)) return;
        if (ComingIn(now_s + skew_)) {   // (the camera is coming in: where this probe's spot is cannot be told well)
            unsteady_++;
            return;
        }
        held_++;
        const double t = std::max(0.0, d - m);   // (the hidden spot: on the camera's line, m in front of the camera)
        Keep(Along(shown->target, v, d, t), kMargin, now_s, shown->other ? shown->other : other);   // (his place then)
    }

    // A wide probe (the same frame's look).
    void FeedWide(const Wide& w, double now_s, const std::optional<Vec3>& other = std::nullopt) {
        if (!On() || !s_.lens || (w.part != 1 && w.part != 3)) return;
        if (w.cols < 1 || w.rows < 1 || w.cols > kMostCols || w.rows > kMostRows) return;
        last_probe_ = now_s, probed_ = true;
        other_ = other;
        const Shown* const shown = ShownAt(now_s - s_.lag_s);   // (the look of the frame the probe was read in)
        if (shown == nullptr) return;
        now_s -= skew_;
        const Vec3 v = Sub(shown->eye, shown->target);
        const double d = Len(v);
        if (!(d > 1e-3)) return;
        if (w.cols != cols_ || w.rows != rows_) cols_ = w.cols, rows_ = w.rows, runs_ = {};
        wides_++;
        const double lens = std::min(kLensNear, d - shown->body - kLensBody);
        if (!(lens > 0.05)) {   // (the camera is at her shoulder: everything near is her)
            runs_ = {};
            return;
        }
        // The camera's own axes: forward to the look-at point, right and up of the picture.
        const Vec3 f{-v[0] / d, -v[1] / d, -v[2] / d};
        Vec3 right{-f[2], 0.0, f[0]};   // (forward x the world's up)
        const double rl = Len(right);
        if (!(rl > 1e-6)) return;   // (straight down or up: no "right" to place the patches by)
        for (double& x : right) x /= rl;
        const Vec3 up{right[1] * f[2] - right[2] * f[1], right[2] * f[0] - right[0] * f[2], right[0] * f[1] - right[1] * f[0]};
        const bool have = std::isfinite(w.tan_x) && std::isfinite(w.tan_y) && w.tan_x > 0.01f && w.tan_y > 0.01f &&
                          w.tan_x < 10.0f && w.tan_y < 10.0f;
        const double ty = have ? w.tan_y : kTanY;
        const double tx = have ? w.tan_x : kTanY * (w.part == 3 ? 32.0 / 9.0 : 8.0 / 9.0);
        // A wall along the edge of the image can leave the centre clear.
        // Require a continuous surface in the upper/central rows. A lone
        // object, the floor and outliers still use the conservative lens test.
        const double body_depth = d - shown->body;
        const bool follow = s_.surfaces && w.cols == 5 && w.rows == 5 && body_depth > 1.75 &&
                            std::abs(shown->body) < 0.45 && std::abs(f[1]) < 0.58;
        const auto depth = [&](int x, int y) { return w.v[2 * (y * w.cols + x) + 1]; };
        const auto near = [](double a, double b) {
            return a > 0.03 && b > 0.03 && std::abs(a - b) < 0.28;
        };
        // When she backs against a wall, a single centre return at this
        // distance could be her head. Only trust it if it spans the image.
        const double centre = follow ? depth(2, 2) : 0;
        const bool flat = follow && centre < body_depth - 0.20 && centre >= body_depth - kLensBody &&
                          near(centre, depth(0, 2)) && near(centre, depth(4, 2)) &&
                          near(centre, depth(2, 1)) && near(centre, depth(2, 3));
        for (int r = 0; r < w.rows; r++)
            for (int c = 0; c < w.cols; c++) {
                const std::size_t i = static_cast<std::size_t>(r * w.cols + c);
                Run& run = runs_[i];
                const double mid = w.v[2 * i + 1];
                const bool flush = flat && r == 2 && c == 2;
                const bool surface = follow && mid < std::min(1.4, body_depth - kLensBody) &&
                    ((r == 2 && near(mid, depth(c, 1)) && near(mid, depth(c, 3))) ||
                     (r == (s_.flip_y ? 4 : 0) && c == 2 && near(mid, depth(1, r)) && near(mid, depth(3, r))));
                if (!std::isfinite(mid) || !(mid > 0.0) || (mid >= lens && !surface && !flush)) {
                    run.n = 0;
                    continue;
                }
                lens_near_++;
                if (!Confirmed(run, now_s, surface || flush)) continue;
                if (ComingIn(now_s + skew_)) {
                    unsteady_++;
                    continue;
                }
                lens_held_++;
                const double nx = (c + 0.5) / w.cols * 2.0 - 1.0;
                double ny = 1.0 - (r + 0.5) / w.rows * 2.0;
                if (s_.flip_y) ny = -ny;
                Vec3 at{};
                for (std::size_t k = 0; k < 3; k++)
                    at[k] = shown->eye[k] + mid * (f[k] + nx * tx * right[k] + ny * ty * up[k]);
                Keep(at, kLensMargin, now_s, shown->other ? shown->other : other, flush);
            }
    }

    // The eye for this frame. `body`: her body (BodyOf), when known; none: the look-at point is taken to be her.
    // `other`: the other player's feet now, when known; none: where the last probe's Feed had him (so a caller that
    // only tells Feed still gets the rule for his points). `other_top`: how tall his body is (OtherTop by his age;
    // the default is the tallest he can be).
    Vec3 Apply(const Vec3& eye, const Vec3& target, const std::optional<Vec3>& body, double dt, double now_s,
               const std::optional<Vec3>& other = std::nullopt, double other_top = kMoverTall) {
        using namespace CoopLocalCam2Pull;
        if (other) other_ = other;
        if (std::isfinite(other_top)) other_top_ = std::clamp(other_top, kMoverBody, kMoverTall);
        // (no probe lately: her view is not drawn, the pause screen or a menu: this frame's time does not count)
        if (applied_ && (!probed_ || now_s - last_probe_ > kQuietS)) skew_ += std::max(0.0, now_s - last_apply_);
        applied_ = true, last_apply_ = now_s;
        const double clock_s = now_s;   // (the real time: the looks' history is by it)
        now_s -= skew_;
        const Vec3 v = Sub(eye, target);
        const double full = Len(v);
        // (not finite, or the driven eye is on the look-at point: no line to work along; kLeastFull also keeps the
        //  clamps below in order, review 1, b)
        if (!std::isfinite(full) || !(full >= kLeastFull)) {
            looks_n_ = 0;
            return eye;
        }
        const Vec3 axis{v[0] / full, v[1] / full, v[2] / full};   // (from the look-at point to the eye)
        // Her body on the camera's line (from the look-at point toward the eye), and whether the camera looks at her.
        double at_body = 0.0;
        bool plain = true;
        if (body && std::isfinite((*body)[0] + (*body)[1] + (*body)[2])) {
            const Vec3 b = Sub(*body, target);
            at_body = std::clamp(Dot(b, axis), -kPlainNear, full);
            plain = Len(b) <= kPlainNear;
        }
        const double horiz = std::hypot(v[0], v[2]);
        const bool upright = horiz / full > kUprightCos;
        // The other player (fix pass 4): where his body is along her camera's line, the upright way as for a wall.
        const bool other_known = other_ && std::isfinite((*other_)[0] + (*other_)[1] + (*other_)[2]);
        const Vec3 from = body && std::isfinite((*body)[0] + (*body)[1] + (*body)[2]) ? *body : target;
        const double along = upright ? full / horiz : 1.0;   // (metres along her line for a metre over the ground)
        double his_at = 0.0;
        if (other_known) {
            const Vec3 wh = Sub(*other_, target);
            his_at = upright ? (wh[0] * v[0] + wh[2] * v[2]) / horiz * along
                             : Dot(Vec3{wh[0], wh[1] + 0.5 * other_top_, wh[2]}, axis);
        }
        bool flush_wall = false;
        double allowed = full, allowed_wall = full;   // (allowed_wall: by the points that are not the other player's)
        for (Point& k : points_) {
            const Vec3 w = Sub(k.at, target);
            const double on = Dot(w, axis);
            const Vec3 off{w[0] - axis[0] * on, w[1] - axis[1] * on, w[2] - axis[2] * on};
            // (a wall is upright: the line's place over the point's own spot on the ground)
            const double t = upright ? (w[0] * v[0] + w[2] * v[2]) / horiz * along : on;
            // (between her and the full-distance eye, or just behind it, and near the line; never what is past her)
            const bool on_line = t > at_body && t < full + kRadius && Len(off) < kRadius;
            double stop = t - k.margin;
            k.way = false;
            if (k.mover && other_known) {
                // His body: a capsule kMoverBody round, from his feet up to his top (his age's, or as high as the probe
                // met him, whichever is higher), against her camera's line as it is now (her body to the full-distance
                // eye). Where it crosses that line the camera stops kMargin in front of the body's far side, not of the
                // spot where the probe met its near side (that put the eye inside him: 0.0 to 0.05 m from his axis).
                const double top = std::max(other_top_, k.him ? k.at[1] - (*k.him)[1] + 0.1 : 0.0);
                const Vec3 low{(*other_)[0], (*other_)[1] + kMoverBody, (*other_)[2]};
                const Vec3 high{(*other_)[0], (*other_)[1] + std::max(kMoverBody, top - kMoverBody), (*other_)[2]};
                const double gap = SegmentGap(from, eye, low, high);
                if (s_.body && gap < kMoverBody) {
                    const double chord = std::sqrt(kMoverBody * kMoverBody - gap * gap) * along;
                    // (in her way: its near side at least kSkin behind her body, as the probe needs to call her hidden,
                    //  and its far side before the full-distance eye's end of the line)
                    k.way = his_at + chord >= at_body + kSkin && his_at - chord < full + kRadius;
                    if (k.way) stop = on_line ? std::min(stop, his_at - chord - kMargin) : his_at - chord - kMargin;
                }
                // Has he left it? ASIDE: his body more than kMoverClear from her line, he moved kMoverStep or more from
                // where he stood when it was kept, and the probe has not seen it for kMoverLeftS. A shuffle on
                // her line, or a stand beside it that the probe still sees hide her, keeps it.
                const bool aside = gap > kMoverClear && now_s - k.seen >= kMoverLeftS &&
                                   (!k.him || std::hypot((*k.him)[0] - (*other_)[0], (*k.him)[2] - (*other_)[2]) >= kMoverStep);
                if (!aside) k.left = -1.0;
                else if (k.left < 0.0) k.left = now_s;
            } else if (k.mover) {
                k.left = -1.0;                          // (his place not known: the old rules only,
                if (s_.body) stop -= 2.0 * kMoverBody;  //  and his body is taken to go on this far past where the probe met it)
            }
            if (!on_line && !k.way) continue;
            k.blocking = now_s;
            // (he has left it: it goes below, and it does not hold the camera this frame either)
            if (k.mover && k.left >= 0.0 && now_s - k.left >= kMoverLeftS) continue;
            if (k.flush && !k.mover && stop < at_body + 0.1) flush_wall = true;
            allowed = std::min(allowed, stop);
            if (!k.mover) allowed_wall = std::min(allowed_wall, stop);
        }
        points_.erase(std::remove_if(points_.begin(), points_.end(),
                                     [&](const Point& k) {
                                         return now_s - k.blocking > (k.mover ? kMoverS : s_.remember_s) ||
                                                now_s - k.seen > s_.hold_s || (Len(Sub(k.at, target)) > kFar && !k.way) ||
                                                (k.mover && k.left >= 0.0 && now_s - k.left >= kMoverLeftS);
                                     }),
                      points_.end());
        dt = std::clamp(dt, 0.0, 0.1);
        // The minimums, behind her body: the comfortable one, and the nearest one.
        const double comfort = std::clamp(at_body + p_.min_dist, 0.05, full);
        const double tight = std::clamp(at_body + std::min(s_.min_dist, p_.min_dist), 0.05, comfort);
        double want = std::clamp(allowed, tight, full);
        // (stays in a while: the last distance a wall blocked at is kept linger_s after the last block; the other
        //  player's points do not count for it: he walked through, the room is no smaller)
        const double want_wall = std::clamp(allowed_wall, tight, full);
        if (want_wall < full - 0.01) short_ = want_wall, short_at_ = now_s, short_set_ = true;
        else if (short_set_ && now_s - short_at_ < s_.linger_s) want = std::min(want, std::clamp(short_, tight, full));
        else short_set_ = false;
        const double p0 = std::asin(std::clamp(v[1] / full, -1.0, 1.0));
        const bool turn = plain && horiz > 1e-6;   // (the lowering and the rise turn about her: only when it looks at her)
        // Lower by how far inside the comfortable minimum the camera is to be.
        const auto lowered = [&](double dist) {
            if (!s_.low || !turn || !(comfort - tight > 1e-6) || !(p0 > kLowPitch)) return 0.0;
            const double u = std::clamp((comfort - dist) / (comfort - tight), 0.0, 1.0);
            return (p0 - kLowPitch) * u * u * (3.0 - 2.0 * u);
        };
        const double low_want = lowered(want);
        // The last resort: even the nearest minimum is behind the wall. As far out over the ground as the wall allows
        // (it starts from the lowered look, so it grows from nothing as the wall comes nearer than the minimum).
        // The place on the line the eye turns about: her body's, but never in front of the look-at point (while she
        // runs her body leads it; turned about a place in front of it, the eye passes over the look-at point).
        const double pivot_at = std::max(at_body, 0.0);
        // Directly against a wall, an ordinary 60 degree pitch still puts
        // the eye through the wall. Bring it over her shoulder until clear.
        const double rise_limit = flush_wall ? 79.0 * kPi / 180.0 : kRisePitchMax;
        double rise_want = 0.0;
        if (s_.rise && p_.lift && turn && allowed < tight) {
            const double base = p0 - low_want;
            const double reach = std::max(0.0, allowed - pivot_at) * std::cos(p0);       // (the wall's, less its margin)
            const double span = (want - pivot_at) * std::cos(p0) / std::cos(base);       // (the pivot to the lowered eye)
            if (span > 1e-6) {
                const double p1 = std::acos(std::clamp(reach / span, 0.0, 1.0));
                rise_want = std::max(0.0, std::min(p1, rise_limit) - base);
            }
        }
        if (!cur_) cur_ = full;
        if (*cur_ > full) cur_ = full, dist_vel_ = std::min(dist_vel_, 0.0);   // (the full distance itself got shorter)
        const double previous = *cur_;
        cur_ = Damp(previous, want, dist_vel_, want < previous ? kInS : kOutS, dt);
        // When orbiting in place, a second, more distant wall can supersede the
        // first before we have depth samples for the space between them. Limit
        // the distance explored until the wide probe can confirm that space.
        const Shown* recent = ShownAt(clock_s - kConfirmS);
        if (cols_ && short_set_ && recent && Len(Sub(target, recent->target)) < 0.08 && *cur_ > previous) {
            constexpr double probe_speed = 0.28; // m/s, under 0.1 m over the readback and confirmation window
            cur_ = std::min(*cur_, previous + probe_speed * dt);
            dist_vel_ = std::min(dist_vel_, probe_speed);
        }
        low_ = Damp(low_, low_want, low_vel_, low_want > low_ ? kInS : kOutS, dt);
        rise_ = Damp(rise_, rise_want, rise_vel_, rise_want > rise_ ? kInS : kOutS, dt);
        full_ = full;
        const double tiny = 0.2 * kPi / 180.0;
        if (want >= full - 0.01 && *cur_ >= full - 0.01 && low_ < tiny && rise_ < tiny && low_want == 0.0 && rise_want == 0.0) {
            // (the last centimetre: at rest, the driver's own eye, bit for bit)
            cur_ = full, low_ = rise_ = 0.0, dist_vel_ = low_vel_ = rise_vel_ = 0.0;
            Note(Shown{eye, target, at_body, clock_s, other_});
            return eye;
        }
        Vec3 out = Along(target, v, full, *cur_);
        if (horiz > 1e-6 && (low_ > 0.0 || rise_ > 0.0)) {
            // About her body's place on the line (the look-at point when her body leads it): the eye straight down (the
            // same reach over the ground), then up about it at that span. Measured at the look-at point the look is
            // then no steeper than `pitch`, and the eye is behind the look-at point.
            const Vec3 pivot = Along(target, v, full, pivot_at);
            const double span0 = *cur_ - pivot_at;
            if (span0 > 1e-6) {
                const double base = std::max(p0 - low_, std::min(p0, 0.0));
                const double span = span0 * std::cos(p0) / std::cos(base);
                const double pitch = std::min(base + rise_, std::max(p0, s_.surfaces ? 79.0 * kPi / 180.0 : kRisePitchMax));
                const double h = std::cos(pitch) * span;
                out = {pivot[0] + v[0] / horiz * h, pivot[1] + std::sin(pitch) * span, pivot[2] + v[2] / horiz * h};
            }
        }
        Note(Shown{out, target, at_body, clock_s, other_});
        return out;
    }

    void Reset() {
        points_.clear(), cur_.reset(), looks_n_ = 0, runs_ = {}, run_ = {};
        low_ = rise_ = 0.0, dist_vel_ = low_vel_ = rise_vel_ = 0.0, applied_ = false, probed_ = false, skew_ = 0.0;
        short_set_ = false, other_.reset();
        cols_ = rows_ = 0;
    }

    const Switches& Sw() const { return s_; }
    const CoopLocalCam2Pull::Params& Par() const { return p_; }
    std::size_t Points() const { return points_.size(); }
    std::size_t MoverPoints() const {   // ... of them the other player's
        return static_cast<std::size_t>(std::count_if(points_.begin(), points_.end(), [](const Point& k) { return k.mover; }));
    }
    double Distance() const { return cur_.value_or(-1.0); }   // (from the look-at point; -1: not started)
    double Full() const { return full_; }
    double Lowered() const { return low_; }                   // radians the look is lowered by now
    double Raised() const { return rise_; }                   // radians it is raised by now (the last resort)
    // The camera is not where the driver put it now (nearer, lowered or raised).
    bool Active() const { return cur_ && (*cur_ < full_ - 0.01 || low_ > 0.0 || rise_ > 0.0); }
    std::uint64_t Probes() const { return probes_; }          // centre probes
    std::uint64_t Hidden() const { return hidden_; }          // ... that found her hidden
    std::uint64_t Held() const { return held_; }              // ... for long enough: a point kept or seen again
    std::uint64_t Wides() const { return wides_; }            // wide probes
    std::uint64_t LensNear() const { return lens_near_; }     // patches with something at the lens
    std::uint64_t LensHeld() const { return lens_held_; }     // ... for long enough
    std::uint64_t Unsteady() const { return unsteady_; }      // probes not placed: the camera was coming in
    int Cols() const { return cols_; }
    int Rows() const { return rows_; }

private:
    struct Point {
        Vec3 at{};
        double margin = 0.0, seen = 0.0, blocking = 0.0;
        bool mover = false;    // first seen at the other player, and never seen without him near
        double left = -1.0;    // (a mover) when he was first seen to be aside; under 0: he can still hide her, or not known
        std::optional<Vec3> him;   // (a mover) his feet in the frame it was first kept from
        bool flush = false;
        bool way = false;      // (a mover, this frame) his body itself crosses her camera's line
    };
    struct Run {
        int n = 0;
        double from = 0.0, last = 0.0;
    };
    struct Shown {
        Vec3 eye{}, target{};
        double body = 0.0;   // her body from the look-at point along the line to the eye
        double at = 0.0;     // when it was given (the real time)
        std::optional<Vec3> other;   // the other player's feet as known then (a probe of this frame saw him there)
    };
    void Note(const Shown& s) {
        looks_[looks_next_] = s;
        looks_next_ = (looks_next_ + 1) % kHistory;
        looks_n_ = std::min(looks_n_ + 1, kHistory);
    }
    // The look given at `when_s` (the newest one not after it; the oldest kept when all are after it). None: no look yet.
    const Shown* ShownAt(double when_s) const {
        const Shown* best = nullptr;
        for (std::size_t i = 1; i <= looks_n_; i++) {   // (newest first)
            const Shown& k = looks_[(looks_next_ + kHistory - i) % kHistory];
            best = &k;
            if (k.at <= when_s) break;
        }
        return best;
    }
    static Vec3 Sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
    static double Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
    static double Len(const Vec3& a) { return std::sqrt(Dot(a, a)); }
    // The least distance between the segments a0-a1 and b0-b1 (two points of one segment may be the same).
    static double SegmentGap(const Vec3& a0, const Vec3& a1, const Vec3& b0, const Vec3& b1) {
        const Vec3 d1 = Sub(a1, a0), d2 = Sub(b1, b0), r = Sub(a0, b0);
        const double a = Dot(d1, d1), e = Dot(d2, d2), f = Dot(d2, r);
        double s = 0.0, t = 0.0;
        if (a <= 1e-12 && e <= 1e-12) return Len(r);
        if (a <= 1e-12) {
            t = std::clamp(f / e, 0.0, 1.0);
        } else {
            const double c = Dot(d1, r);
            if (e <= 1e-12) {
                s = std::clamp(-c / a, 0.0, 1.0);
            } else {
                const double b = Dot(d1, d2), den = a * e - b * b;
                s = den > 1e-12 ? std::clamp((b * f - c * e) / den, 0.0, 1.0) : 0.0;
                t = (b * s + f) / e;
                if (t < 0.0) t = 0.0, s = std::clamp(-c / a, 0.0, 1.0);
                else if (t > 1.0) t = 1.0, s = std::clamp((b - c) / a, 0.0, 1.0);
            }
        }
        const Vec3 p{a0[0] + d1[0] * s, a0[1] + d1[1] * s, a0[2] + d1[2] * s};
        const Vec3 q{b0[0] + d2[0] * t, b0[1] + d2[1] * t, b0[2] + d2[2] * t};
        return Len(Sub(p, q));
    }
    // The point `t` from `target` along v (whose length is `len`).
    static Vec3 Along(const Vec3& target, const Vec3& v, double len, double t) {
        return {target[0] + v[0] / len * t, target[1] + v[1] / len * t, target[2] + v[2] / len * t};
    }
    // The camera came more than kUnsteady nearer to its look-at point within the time a probe read at `clock_s` may be
    // old (up to twice the estimated lag).
    bool ComingIn(double clock_s) const {
        const Shown* const then = ShownAt(clock_s - 2.0 * s_.lag_s - 0.05);
        const Shown* const late = ShownAt(clock_s);
        return then != nullptr && late != nullptr && Len(Sub(then->eye, then->target)) - Len(Sub(late->eye, late->target)) > kUnsteady;
    }
    // Hidden (or near) for kConfirmS over at least kConfirmN probes in a row, as the pull-in's own rule.
    static bool Confirmed(Run& run, double now_s, bool surface = false) {
        using namespace CoopLocalCam2Pull;
        if (run.n == 0 || now_s - run.last > kGapS) run.n = 0, run.from = now_s;
        run.n++;
        run.last = now_s;
        return run.n >= kConfirmN && now_s - run.from >= (surface ? 0.055 : kConfirmS);
    }
    void Keep(const Vec3& at, double margin, double now_s, const std::optional<Vec3>& other, bool flush = false) {
        if (!std::isfinite(at[0] + at[1] + at[2])) return;
        const bool mover = other && std::hypot(at[0] - (*other)[0], at[2] - (*other)[2]) < kMoverNear &&
                           at[1] > (*other)[1] - 0.3 && at[1] < (*other)[1] + kMoverTall;
        for (Point& k : points_)
            if (Len(Sub(k.at, at)) < 0.3) {
                // (seen again: it stays where it was first placed, with the camera at rest; RC2 moved it to each new
                //  spot, so a string of old probes could walk it along the line)
                // (seen without him near, even once: a wall's point from then on)
                k.flush = k.flush || flush;
                k.seen = now_s, k.mover = k.mover && mover, k.margin = std::max(k.margin, margin);
                return;
            }
        if (points_.size() >= kMostPoints) points_.erase(points_.begin());
        points_.push_back({at, margin, now_s, now_s, mover, -1.0, mover ? other : std::nullopt, flush});
    }

    Switches s_;
    CoopLocalCam2Pull::Params p_;
    std::vector<Point> points_;
    std::optional<double> cur_;
    std::array<Shown, kHistory> looks_{};
    std::size_t looks_next_ = 0, looks_n_ = 0;
    double low_ = 0.0, rise_ = 0.0, dist_vel_ = 0.0, low_vel_ = 0.0, rise_vel_ = 0.0, full_ = 0.0;
    bool applied_ = false, probed_ = false, short_set_ = false;
    double short_ = 0.0, short_at_ = 0.0;   // (the last blocked distance and when, for the linger)
    double last_apply_ = 0.0, last_probe_ = 0.0, skew_ = 0.0;   // (skew_: the time that did not count, taken off the clock)
    std::optional<Vec3> other_;   // the other player's feet as last told (Apply, or the last probe's Feed)
    double other_top_ = kMoverTall;   // how tall his body is (Apply)
    Run run_;
    std::array<Run, kMostCols * kMostRows> runs_{};
    int cols_ = 0, rows_ = 0;
    std::uint64_t probes_ = 0, hidden_ = 0, held_ = 0, wides_ = 0, lens_near_ = 0, lens_held_ = 0, unsteady_ = 0;
};

inline Guard& TheGuard() {
    static Guard g{Switches::FromEnv(), CoopLocalCam2Pull::Params::FromEnv()};
    return g;
}

}  // namespace CoopLocalCam2Tight
