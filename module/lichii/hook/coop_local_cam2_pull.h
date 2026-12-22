// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (round M9): player 2's camera pulled in when something hides player 2. The module cannot cast the game's
// rays, so the POC renderer (Longshot patch rc4-POC-vk-split-probe, RX_VK_SPLIT_POC=1) reads a small patch of the scene's
// depth at the centre of player 2's part on player 2's frames, where its camera's target (its own Link) is, and hands
// five percentiles of its view distances to the module's export hos_coop_local_view_probe.
// - Board (any thread): the newest probe, with a count so each is used once.
// - Pull (the calc thread): when most of the probe's patch (its 75th percentile, kSolid) is clearly nearer than player
//   2's own Link, and stays so for kConfirmS over at least kConfirmN probes in a row (round M10: a thin hanging vine
//   that covers only part of the patch, or sweeps across it, no longer pulls the camera in; a trunk or a wall covers
//   all of it and stays), the hidden spot is kept as a point in the world. Each frame the camera's distance is the full one, shortened to just in front of every kept
//   point that lies on the line from the target to the camera (within kRadius of it). Kept points that no longer block
//   go after kForgetS; blocking ones after kHoldS (then the probe checks again).
// - (campause) Like the game's own follow camera at a wall: the camera eases in (kInS) and back out (kOutS) on a
//   critically damped curve, with no snap either way, and never comes nearer than Params::min_dist (kEaseMinDist,
//   1.7 m from the target: player 2's Link stays a figure in its half, not the whole half). When the wall is nearer
//   than that, the camera keeps the minimum and rises instead (looks down more, up to kLiftMax, never past
//   kPitchMax), so its eye stays as far out over the ground as the wall allows (a wall is taken to be upright).
//   Before (round M10): shortened at once, to 0.9 m (kMinDist), lengthened at kOutRate, no rise.
// Off: LICHII_COOP_LOCAL_CAM2_PULL=0 (also RX_VK_SPLIT_PROBE=0 in the renderer: no probes, so nothing pulls).
//   LICHII_COOP_LOCAL_CAM2_PULL_EASE=0: round M10's pull (no ease, 0.9 m, no rise). LICHII_COOP_LOCAL_CAM2_LIFT=0: eased,
//   but no rise. LICHII_COOP_LOCAL_CAM2_PULL_MIN=<metres, 1 to 3>: the minimum (default 1.7).
// Standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <vector>

namespace CoopLocalCam2Pull {

using Vec3 = std::array<double, 3>;

inline bool On(const char* value = std::getenv("LICHII_COOP_LOCAL_CAM2_PULL")) {
    return !(value != nullptr && std::strcmp(value, "0") == 0);
}

// The probe: view distances in metres at 10, 25, 50, 75 and 90 percent of the patch (1e6: no surface).
struct Probe {
    std::array<float, 5> q{};
    int part = -1;   // the picture's part it was read in (1 right, 3 bottom: player 2's)
};

class Board {
public:
    void Put(const float q[5], int part) {
        if (q == nullptr) return;
        std::lock_guard lk(mu_);
        for (int i = 0; i < 5; i++) p_.q[static_cast<std::size_t>(i)] = q[i];
        p_.part = part;
        n_++;
    }
    // The newest probe not taken yet.
    std::optional<Probe> Take() {
        std::lock_guard lk(mu_);
        if (n_ == taken_) return std::nullopt;
        taken_ = n_;
        return p_;
    }
    std::uint64_t Count() const {
        std::lock_guard lk(mu_);
        return n_;
    }

private:
    mutable std::mutex mu_;
    Probe p_;
    std::uint64_t n_ = 0, taken_ = 0;
};
inline Board& TheBoard() {
    static Board b;
    return b;
}

inline constexpr double kSkin = 0.45;      // nearer than the Link by more than this: something is in front of it
inline constexpr double kRadius = 0.6;     // a kept point blocks when it is this close to the target-camera line
inline constexpr double kMargin = 0.3;     // the camera stops this far in front of it
inline constexpr double kMinDist = 0.9;    // never nearer than this to the target
inline constexpr double kOutRate = 1.5;    // m/s back out
inline constexpr double kForgetS = 3.0, kHoldS = 20.0, kFar = 10.0;
inline constexpr int kSolid = 3;            // the percentile that must be hidden: 75 % of the patch (q[3])
inline constexpr double kConfirmS = 0.2;   // hidden this long (probes in a row) before a point is kept
inline constexpr int kConfirmN = 3;        // and at least this many probes in a row
inline constexpr double kGapS = 0.25;      // probes further apart than this start the count again
inline constexpr std::size_t kMostPoints = 12;
// (campause) The eased pull: the game's own camera eases at a wall, never snaps.
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kEaseMinDist = 1.7;          // never nearer than this to the target (eased)
inline constexpr double kInS = 0.12;                 // in: about this long (critically damped smooth time)
inline constexpr double kOutS = 0.6;                 // out again: slower, so it does not pump
inline constexpr double kLiftMax = 40.0 * kPi / 180.0;   // at most this much more pitch when the wall is too near
inline constexpr double kPitchMax = 70.0 * kPi / 180.0;  // and never steeper than this

struct Params {
    bool ease = true;                  // LICHII_COOP_LOCAL_CAM2_PULL_EASE=0: round M10's pull
    bool lift = true;                  // LICHII_COOP_LOCAL_CAM2_LIFT=0: no rise at the minimum
    double min_dist = kEaseMinDist;    // LICHII_COOP_LOCAL_CAM2_PULL_MIN=<metres, 1 to 3>

    static Params FromEnv(const char* (*get)(const char*) = [](const char* n) -> const char* { return std::getenv(n); }) {
        Params p;
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        p.ease = !off("LICHII_COOP_LOCAL_CAM2_PULL_EASE");
        p.lift = !off("LICHII_COOP_LOCAL_CAM2_LIFT");
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_PULL_MIN"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 1.0 && d <= 3.0) p.min_dist = d;
        }
        return p;
    }
};

// A critically damped step of `x` toward `goal` (velocity `vel`, smooth time `smooth_s`), stable at any dt, with no
// overshoot past the goal.
inline double Damp(double x, double goal, double& vel, double smooth_s, double dt) {
    if (!(dt > 0.0)) return x;
    const double w = 2.0 / std::max(smooth_s, 1e-3);
    const double k = w * dt;
    const double e = 1.0 / (1.0 + k + 0.48 * k * k + 0.235 * k * k * k);
    const double change = x - goal;
    const double temp = (vel + w * change) * dt;
    vel = (vel - w * temp) * e;
    double out = goal + (change + temp) * e;
    if ((goal - x > 0.0) == (out > goal) && out != goal) out = goal, vel = 0.0;   // (past it: stop on it)
    return out;
}

class Pull {
public:
    explicit Pull(Params p = {}) : p_(p) {}
    // A probe of the frame whose camera was eye/target (the newest look: the probe is a few frames old).
    void Feed(const Probe& p, const Vec3& eye, const Vec3& target, double now_s) {
        if (p.part != 1 && p.part != 3) return;
        const double m = p.q[2];
        const double solid = p.q[static_cast<std::size_t>(kSolid)];
        const Vec3 v = Sub(eye, target);
        const double d = Len(v);
        if (!(d > 1e-3) || !std::isfinite(m) || !(m > 0.0) || !std::isfinite(solid)) return;
        probes_++;
        // (its own Link, or beyond it, in a quarter of the patch or more: clear; a thin thing in front, not a wall)
        if (solid >= d - kSkin) {
            run_n_ = 0;
            return;
        }
        hits_++;
        if (run_n_ == 0 || now_s - run_last_ > kGapS) run_n_ = 0, run_from_ = now_s;
        run_n_++;
        run_last_ = now_s;
        if (run_n_ < kConfirmN || now_s - run_from_ < kConfirmS) return;   // (not for long enough yet)
        confirmed_++;
        // The hidden spot: on the camera's axis, m in front of the camera.
        const double t = std::max(0.0, d - m);
        Vec3 at{};
        for (int i = 0; i < 3; i++) at[static_cast<std::size_t>(i)] = target[static_cast<std::size_t>(i)] + v[static_cast<std::size_t>(i)] / d * t;
        hits_++;
        for (Point& k : points_)
            if (Len(Sub(k.at, at)) < 0.3) {
                k.at = at, k.seen = now_s;
                return;
            }
        if (points_.size() >= kMostPoints) points_.erase(points_.begin());
        points_.push_back({at, now_s, now_s});
    }
    // The eye moved toward the target as far as the kept points ask, smoothed.
    Vec3 Apply(const Vec3& eye, const Vec3& target, double dt, double now_s) {
        const Vec3 v = Sub(eye, target);
        const double full = Len(v);
        if (!(full > 1e-3)) return eye;
        double allowed = full;
        for (Point& k : points_) {
            const Vec3 w = Sub(k.at, target);
            const double t = Dot(w, v) / full;
            Vec3 off = w;
            for (int i = 0; i < 3; i++) off[static_cast<std::size_t>(i)] -= v[static_cast<std::size_t>(i)] / full * t;
            const bool blocks = t > 0.0 && t < full + kRadius && Len(off) < kRadius;
            if (blocks) {
                k.blocking = now_s;
                allowed = std::min(allowed, t - kMargin);
            }
        }
        points_.erase(std::remove_if(points_.begin(), points_.end(),
                                     [&](const Point& k) {
                                         return now_s - k.blocking > kForgetS || now_s - k.seen > kHoldS ||
                                                Len(Sub(k.at, target)) > kFar;
                                     }),
                      points_.end());
        if (p_.ease) return Eased(eye, target, v, full, allowed, dt);
        allowed = std::clamp(allowed, std::min(kMinDist, full), full);
        if (!cur_ || allowed < *cur_) cur_ = allowed;
        else cur_ = std::min(allowed, *cur_ + kOutRate * std::clamp(dt, 0.0, 0.1));
        if (*cur_ >= full - 1e-6) return eye;
        Vec3 out{};
        for (int i = 0; i < 3; i++) out[static_cast<std::size_t>(i)] = target[static_cast<std::size_t>(i)] + v[static_cast<std::size_t>(i)] / full * *cur_;
        return out;
    }
    void Reset() { points_.clear(), cur_.reset(), run_n_ = 0, lift_ = 0.0, dist_vel_ = 0.0, lift_vel_ = 0.0; }
    std::size_t Points() const { return points_.size(); }
    double Distance() const { return cur_.value_or(-1.0); }
    double Lift() const { return lift_; }   // (campause) radians the camera is raised by now
    const Params& Par() const { return p_; }
    std::uint64_t Probes() const { return probes_; }
    std::uint64_t Hits() const { return hits_; }
    std::uint64_t Confirmed() const { return confirmed_; }

private:
    // (campause) The eased pull: `allowed` is how far out the kept points let the camera be (full: nothing blocks).
    Vec3 Eased(const Vec3& eye, const Vec3& target, const Vec3& v, double full, double allowed, double dt) {
        dt = std::clamp(dt, 0.0, 0.1);
        const double floor = std::min(p_.min_dist, full);
        const double want = std::clamp(allowed, floor, full);
        // Too near a wall for the minimum: as far out over the ground as the wall allows, by looking down more.
        const double horiz = std::hypot(v[0], v[2]);
        const double p0 = std::asin(std::clamp(v[1] / full, -1.0, 1.0));
        double lift_want = 0.0;
        if (p_.lift && allowed < floor && horiz > 1e-6 && want > 1e-6) {
            const double reach = std::max(0.0, allowed) * std::cos(p0);   // (the wall's reach over the ground, less kMargin)
            const double p1 = std::acos(std::clamp(reach / want, 0.0, 1.0));
            lift_want = std::clamp(std::min(p1, kPitchMax) - p0, 0.0, kLiftMax);
        }
        if (!cur_) cur_ = full;
        if (*cur_ > full) cur_ = full, dist_vel_ = std::min(dist_vel_, 0.0);   // (the full distance itself got shorter)
        cur_ = Damp(*cur_, want, dist_vel_, want < *cur_ ? kInS : kOutS, dt);
        lift_ = Damp(lift_, lift_want, lift_vel_, lift_want > lift_ ? kInS : kOutS, dt);
        if (*cur_ >= full - 0.01 && lift_ < 0.2 * kPi / 180.0 && lift_want == 0.0) {   // (the last centimetre: at rest)
            cur_ = full, lift_ = 0.0, dist_vel_ = 0.0, lift_vel_ = 0.0;
            return eye;
        }
        if (!(horiz > 1e-6)) {   // (looking straight down: no yaw to rise along)
            Vec3 out{};
            for (int i = 0; i < 3; i++) out[static_cast<std::size_t>(i)] = target[static_cast<std::size_t>(i)] + v[static_cast<std::size_t>(i)] / full * *cur_;
            return out;
        }
        const double pitch = std::min(p0 + lift_, std::max(p0, kPitchMax));
        const double h = std::cos(pitch) * *cur_;
        return {target[0] + v[0] / horiz * h, target[1] + std::sin(pitch) * *cur_, target[2] + v[2] / horiz * h};
    }

    struct Point {
        Vec3 at{};
        double seen = 0.0, blocking = 0.0;
    };
    static Vec3 Sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
    static double Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
    static double Len(const Vec3& a) { return std::sqrt(Dot(a, a)); }
    Params p_;
    std::vector<Point> points_;
    std::optional<double> cur_;
    double lift_ = 0.0, dist_vel_ = 0.0, lift_vel_ = 0.0;
    std::uint64_t probes_ = 0, hits_ = 0, confirmed_ = 0;
    int run_n_ = 0;
    double run_from_ = 0.0, run_last_ = 0.0;
};

}  // namespace CoopLocalCam2Pull
