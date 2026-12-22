// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (rc2-auto-15, ledger B079): a floor for player 2's level camera. Credit: ChaoticSPARTAN1.
//
// Why: the level profile (coop_local_cam2_level.h: 3.8 m back, 6 degrees, the eye 1.75 m over HER feet) is measured
// from her feet, and behind her on a way down the ground is higher than her feet. With nothing else the eye went under
// the ground she had just walked down: on a 25 degree way down in every frame, 0.43 m under on 30 degrees, and for
// about a second and a half after a 2 m ledge (the review's runs, scratch/review3/sim/rsim5.out). Round M8's camera
// (2.5 m back, 2.5 m up) never did on those. The module cannot cast the game's rays, and the depth probe most likely
// does not see ground from below, so nothing else guards it.
// What the module does know is where the players walked: their feet were on (or, in a jump or a fall, over) the
// ground there.
// - TRAILS: her feet every kStep of her way, the last kMost of them (12 m at a walk), and the other player's the same
//   (in co-op the two walk the same ways, and she is made beside him, facing as he faces: at a join the ground behind
//   her is ground he just walked). At one spot over the ground the lowest height counts (a jump on the spot leaves the
//   ground's height, not the jump's).
// - FLOOR: the eye is never lower than kMargin over any trail point within kNear over the ground of the eye's own
//   spot. Between kNear and kFade the rule fades out, so the eye does not step when a point comes into reach. A point
//   more than kMostOver over her feet is a floor above her, not the ground behind her: it does not count. For the
//   other player's points the reach is wider (kOtherNear, kOtherFade) while her own trail is young (under kYoung
//   points, 4 m): she is made 1.5 m to his side (coop_local_spawn.h), so his way runs that far beside her camera's
//   spot. Once she has walked 4 m his points count with her own reach: with the wide one, player 1 walking on a ledge
//   2 m beside her camera's spot held her eye over that ledge (3.15 m over her feet for a 3 m ledge, 4.35 m and 38
//   degrees down for 4.5 m: steeper than round M8's camera; fix round 2's own run, scratch/fix2r/sim/rsim6.out).
// - BEHIND HER FIRST STEP: until her own trail is full, the ground behind its first point is taken to go on as her
//   first metre went (only when that rises behind her, kMostSlope at most, kBeyond far at most). Made on a way down
//   (a respawn, a zone's entry on a slope), her camera is behind the place she started for the first 4 m she walks.
//   The rule comes in as she walks from kBase to kBase + kBaseIn from her first point, so the eye glides up, not jumps.
//   Before that (her first 2.5 m, under a second at a run) the eye can still be under such a way down: on 30 degrees
//   0.43 m, in 27 % of her first 2 s (fix round 2's own run, scratch/fix2r/sim/rsim6.out). A shorter base was tried
//   and dropped: half a metre reads a ladder's last rung as a slope (a lift on level ground) and the eye jumped 0.3 to
//   0.4 m a frame.
// - The eye goes STRAIGHT UP (its spot over the ground stays, so the rule needs no second pass), at once, and comes
//   back down eased (kReleaseS). On level ground, up a slope, and on a way down of less than about 15 degrees the rule
//   never acts and the eye is the driver's own, bit for bit.
// - A new start of her camera (a new Link, a respawn, a teleport) drops her trail; a jump of the other player (more
//   than kJump in one step) or his not being in play drops his.
// What it cannot know (limits, all on the high side or named):
// - Feet in the air are over the ground, so after a jump off a ledge the eye follows her arc, a little higher than it
//   had to. Never lower. The same for the ground behind her first step when it does not go on as she started (the
//   top of a stair with a room behind it): a little higher, for the first 4 m.
// - Ground nobody walked: she is made on a steep way down and stands (with player 1 not having come that way: on 30
//   degrees the eye is then 0.43 m under the ground until she has walked about 2.5 m), her
//   camera turned well off her own path on a hillside (more than kFade from where anyone walked), or she walks up
//   toward her own camera on ground neither came down. Nothing is known there and the eye is the profile's. The
//   matrix has stills for these (E-CAM8).
// - A way over a way (a bridge, then under it): the eye is held over the upper one while its spot is under it, when SHE
//   walked the upper one. If that hides her, the tight guard brings it in along its line as for any other thing.
//   Player 1 over her camera's spot (a raised walkway, a Kokiri platform, a roof) once her trail is grown: his points
//   more than kOtherMostOver (2.5 m) over her feet do not count, so his walkway does not lift her eye over it (review
//   2, h: with them, a 4.9 m walkway held her eye 5.4 m over her feet, 47 degrees down). By his points her eye is then
//   held at most 3 m over her feet (about 27 degrees down for a child at the profile's 3.8 m, under round M8's 34).
//   The other side of that: player 1 on top of a cliff more than 2.5 m high over her camera's spot, where she never
//   walked, does not hold her eye out of the rock (as round M8's camera, whose eye was 2.5 m up). Matrix E-CAM8 (c).
// Off: LICHII_COOP_LOCAL_CAM2_FLOOR=0 (the level profile with no floor, as the 17:17 patch). The floor is part of the
// level profile: with LICHII_COOP_LOCAL_CAM2_LEVEL=0 it is off as well (round M8's camera exactly).
// Standard C++ only, so the tests build it (tests/lichii/local_cam2_level_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace CoopLocalCam2Floor {

using Vec3 = std::array<double, 3>;

inline constexpr double kStep = 0.25;        // a trail point every this far of the way (metres, in space)
inline constexpr std::size_t kMost = 48;     // the points kept for each player: 12 m of a walk
inline constexpr double kSame = 0.2;         // this near over the ground is one spot: the lowest height is the ground's
inline constexpr double kMargin = 0.5;       // the eye at least this far over the ground walked
inline constexpr double kNear = 1.0;         // ... for trail points this near the eye's spot over the ground: in full
inline constexpr double kFade = 2.5;         // ... fading to nothing at this far
inline constexpr double kOtherNear = 1.75;   // the same two for the other player's points: he walks 1.5 m beside her
inline constexpr double kOtherFade = 3.0;
inline constexpr std::size_t kYoung = 16; // ... only while her own trail has fewer points than this (4 m walked)
inline constexpr double kMostOver = 5.0;     // a point this far over her feet is a floor above her: not counted
inline constexpr double kOtherMostOver = 2.5;   // ... for the other player's points once her trail is grown, this far
inline constexpr double kReleaseS = 0.3;     // the eye comes back down in about this long (critically damped)
inline constexpr double kJump = 5.0;         // a step this long is a respawn or a teleport: that trail starts again
inline constexpr double kBase = 1.0;         // behind her first step: the slope of her first metre over the ground
inline constexpr double kBaseIn = 1.5;       // ... coming in while she walks this much further from her first point
inline constexpr double kMostSlope = 0.84;   // ... at most this (tan 40 degrees)
inline constexpr double kBeyond = 6.0;       // ... and no further than this behind her first point

// One player's way: the last kMost points, a ring.
class Trail {
public:
    void Note(const Vec3& feet) {
        if (!std::isfinite(feet[0] + feet[1] + feet[2])) return;
        if (n_ > 0) {
            const Vec3& last = at_[(next_ + kMost - 1) % kMost];
            const double dx = feet[0] - last[0], dy = feet[1] - last[1], dz = feet[2] - last[2];
            const double d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < kStep * kStep) return;
            if (d2 > kJump * kJump) Reset();
        }
        // (the same spot again, lower: the ground there is at most this high)
        for (std::size_t i = 0; i < n_; i++) {
            Vec3& k = at_[(next_ + kMost - 1 - i) % kMost];
            if (std::hypot(k[0] - feet[0], k[2] - feet[2]) < kSame && k[1] > feet[1]) k[1] = feet[1];
        }
        if (n_ == kMost) full_ = true;   // (the first point is overwritten: the place the trail started is gone)
        at_[next_] = feet;
        next_ = (next_ + 1) % kMost;
        n_ = std::min(n_ + 1, kMost);
    }
    void Reset() { n_ = 0, next_ = 0, full_ = false; }
    std::size_t Points() const { return n_; }
    bool Full() const { return full_; }   // older points have been dropped: its first point is not where it started
    // The i-th point, oldest first.
    const Vec3& At(std::size_t i) const { return at_[(next_ + kMost - n_ + i) % kMost]; }

private:
    std::array<Vec3, kMost> at_{};
    std::size_t n_ = 0, next_ = 0;
    bool full_ = false;
};

class Floor {
public:
    // Her feet this frame, and the other player's (the calc thread).
    void Note(const Vec3& feet) { own_.Note(feet); }
    void NoteOther(const Vec3& feet) { other_.Note(feet); }
    void ResetOther() { other_.Reset(); }

    // How far the eye has to be over where it is, by the trails alone (0: not at all). No state.
    double Need(const Vec3& eye, const Vec3& feet) const {
        double need = 0.0;
        if (!std::isfinite(eye[0] + eye[1] + eye[2]) || !std::isfinite(feet[1])) return need;
        const auto point = [&](double x, double y, double z, double near, double fade, double share,
                               double most_over = kMostOver) {
            if (y > feet[1] + most_over) return;
            const double under = y + kMargin - eye[1];
            if (!(under > 0.0)) return;
            const double d = std::hypot(x - eye[0], z - eye[2]);
            if (d >= fade) return;
            need = std::max(need, under * share * (d <= near ? 1.0 : (fade - d) / (fade - near)));
        };
        for (std::size_t i = 0; i < own_.Points(); i++) point(own_.At(i)[0], own_.At(i)[1], own_.At(i)[2], kNear, kFade, 1.0);
        // (his points: the wide reach while she was just made beside him, her own reach once she has walked 4 m, and
        //  then only up to kOtherMostOver over her feet: his walkway over her camera's spot is no ground under it)
        const bool young = own_.Points() < kYoung;
        for (std::size_t i = 0; i < other_.Points(); i++)
            point(other_.At(i)[0], other_.At(i)[1], other_.At(i)[2], young ? kOtherNear : kNear, young ? kOtherFade : kFade, 1.0,
                  young ? kMostOver : kOtherMostOver);
        // Behind her first step: the ground goes on as her first metre went.
        if (!own_.Full() && own_.Points() >= 2) {
            const Vec3& first = own_.At(0);
            for (std::size_t i = 1; i < own_.Points(); i++) {
                const Vec3& b = own_.At(i);
                const double bx = first[0] - b[0], bz = first[2] - b[2];
                const double base = std::hypot(bx, bz);
                if (base < kBase) continue;
                const double slope = std::min((first[1] - b[1]) / base, kMostSlope);
                if (!(slope > 0.0)) break;   // (level, or it falls behind her: nothing to hold the eye over)
                // (it comes in as she walks on from there: 0 at kBase from her first point, all of it kBaseIn further)
                const double gone = (std::hypot(feet[0] - first[0], feet[2] - first[2]) - kBase) / kBaseIn;
                if (!(gone > 0.0)) break;
                const double u = std::min(gone, 1.0), share = u * u * (3.0 - 2.0 * u);
                const double ux = bx / base, uz = bz / base;
                // (the same rule as for the trail's own points, as if the trail went on behind its first point: a point
                //  every kStep along that line, fixed in the world, those within kFade of the eye's spot)
                const double s = (eye[0] - first[0]) * ux + (eye[2] - first[2]) * uz;
                const double lo = std::max(kStep, s - kFade), hi = std::min(kBeyond, s + kFade);
                for (double k = std::ceil(lo / kStep); k * kStep <= hi; k += 1.0) {
                    const double t = k * kStep;
                    point(first[0] + ux * t, first[1] + slope * t, first[2] + uz * t, kNear, kFade, share);
                }
                break;
            }
        }
        return need;
    }

    // The lift for this frame's eye: up at once, back down eased.
    double Lift(const Vec3& eye, const Vec3& feet, double dt) {
        const double need = Need(eye, feet);
        if (need >= lift_) {
            lift_ = need, vel_ = 0.0;
        } else {
            dt = std::isfinite(dt) ? std::clamp(dt, 0.0, 0.1) : 0.0;
            if (dt > 0.0) {
                const double w = 2.0 / kReleaseS, k = w * dt;
                const double e = 1.0 / (1.0 + k + 0.48 * k * k + 0.235 * k * k * k);
                const double change = lift_ - need;
                const double temp = (vel_ + w * change) * dt;
                vel_ = (vel_ - w * temp) * e;
                lift_ = need + (change + temp) * e;
                if (!(lift_ > need + 1e-4)) lift_ = need, vel_ = 0.0;   // (the last tenth of a millimetre: at rest)
            }
        }
        return lift_;
    }

    // Her camera starts again (a new Link, a respawn, a teleport): her trail and the lift go, his trail stays.
    void Reset() { own_.Reset(), lift_ = 0.0, vel_ = 0.0; }
    std::size_t Points() const { return own_.Points(); }
    std::size_t OtherPoints() const { return other_.Points(); }
    double Lifted() const { return lift_; }   // metres the eye is held up now

private:
    Trail own_, other_;
    double lift_ = 0.0, vel_ = 0.0;
};

}  // namespace CoopLocalCam2Floor
