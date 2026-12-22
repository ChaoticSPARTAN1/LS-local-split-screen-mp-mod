// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen, ledger B092 (round rc2.1r1b, kid): player 2 holds ZL at a Z-target (a signpost) and her camera loses
// her: her half shows only fern leaves (kid-sh-4-zl-attack-a.p2.png) or a fence and stones (kid-sh-4-zl-attack-b.p2,
// kid-sh-5-zl-a.p2), the lock arrow over the sign at the top of her half. Credit: ChaoticSPARTAN1.
//
// Cause (code): her camera has no collision; the only thing that sees what hides her is the renderer's depth probe, a
// 16 x 16 patch at the CENTRE of her part (vk_temporal.cpp split_probe::take), which the pull-in
// (coop_local_cam2_pull.h) compares with the eye's distance to the look-at point. While she frames a Z-target
// (CoopLocalCam2::Driver, fairy fix round 2) the look-at point goes up to 1.2 m of the way to the target and the eye
// comes down behind her, so the centre of her part is no longer on her. With RC2.1's camera (eye 2.5 m over her feet,
// 2.07 m back) and a full 1.2 m framing step the centre ray passes 1.36 m over her feet where she stands: over a
// child's head (tests: "B092 the RC2.1 lock framing ray passes over her head"). So whatever stands between her camera
// and her (the fence she backed up to, the fern bush the eye sits in) is never seen, and nothing pulls the camera in.
//
// Fix (LICHII_COOP_LOCAL_CAM2_LOCK_SEE=0: off, RC2.1's framing as it was): while she frames a Z-target, the look-at
// point is moved back toward her chest only as far as needed for the centre ray to cross her own body (a column of
// kBodyR around her feet, from kBodyLow over them to her height). The depth probe then reads her (or what
// hides her), so the pull-in works during a lock as it does while she walks. The framing keeps as much of its step as
// the rule allows (a target far ahead still pulls the picture up a little); the eye is not moved.
// Applied in the calc thread right after Driver::Step and before the pull-in (coop_hookshot.cpp LocalAltStep and
// LocalCam2Step). Only while her own Z-target exists (In::lock); nothing else ever changes.
// LICHII_COOP_LOCAL_CAM2_LOCK_SEE_LOG=0: no probe lines (default: one line when the rule cuts, at most every 2 s, 200).
//
// v3.1 (stream item-shield, on RC2.4's module; the cut rc2r1-shield review's probe):
//  - The rule acts while the driver FRAMES (In::lock, or its framing still easing out after the lock ended:
//    Driver::FrameMix > 0; Framing()), not only while the lock exists. With the lock alone the look-at point jumped back
//    to the framed point on the frame the lock ended, while the framing still had nearly all of its step (tests "B092 no
//    jump when the lock ends").
//  - Never while her aim view (rc2ui-aim) is mixed into her camera: that look is hers to aim with (coop_hookshot.cpp).
//  - Her hookshot's aim (rc2r1-hookshot's SetHer, live with runtime patch 0119) keeps the look-at point the driver made:
//    the rule changes only her picture, never where her hook or laser goes (coop_hookshot.cpp LocalCam2See's return).
//
// GUESS (named): her height. Child 1.15 m, adult 1.60 m (adult Link's hips 0.906 m and the adult look's 0.94 size;
// the child's hips 0.584 m). A wrong height only moves where on her body the probe looks.
//
// Standard C++ only, tested in tests/lichii/local_cam2_see_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>

namespace CoopLocalCam2See {

using Vec3 = std::array<double, 3>;

inline constexpr double kBodyR = 0.30;      // metres: her body's column around her feet
inline constexpr double kBodyLow = 0.25;    // the column starts this far over her feet
inline constexpr double kHeadRoom = 0.0;    // and ends this far under her height (0: at it; the camera's own look-at
                                            // point, 1.1 m child / 1.5 m adult over her feet, is on her head)
inline constexpr double kKidHeight = 1.15;  // [guess: from the child's hip height]
inline constexpr double kAdultHeight = 1.60;   // [guess: adult Link's, at the adult look's 0.94 size]
inline constexpr double kChestShare = 0.6;  // her chest: this share of her height over her feet
inline constexpr int kSteps = 16;           // the halving search over the framing step
inline constexpr unsigned kMostLines = 200;
inline constexpr double kLineEveryS = 2.0;

struct Switches {
    bool on = true;    // LICHII_COOP_LOCAL_CAM2_LOCK_SEE=0: off
    bool log = true;   // LICHII_COOP_LOCAL_CAM2_LOCK_SEE_LOG=0: no lines
    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.on = !off("LICHII_COOP_LOCAL_CAM2_LOCK_SEE");
        s.log = !off("LICHII_COOP_LOCAL_CAM2_LOCK_SEE_LOG");
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

inline double Height(bool adult) { return adult ? kAdultHeight : kKidHeight; }
// (v3.1) Whether her camera frames a Z-target this frame: the lock exists, or the driver's framing still eases out.
inline bool Framing(bool locked, double frame_mix) { return locked || (std::isfinite(frame_mix) && frame_mix > 0.0); }
inline Vec3 Chest(const Vec3& feet, bool adult) { return {feet[0], feet[1] + kChestShare * Height(adult), feet[2]}; }

// Where the centre ray (from `eye` through `aim`, on past it) comes nearest her upright axis (through `feet`), seen
// from above: its distance from the axis there and its height over her feet. None: the ray is upright or not finite.
struct Pass {
    double off = 0.0;      // metres from her axis
    double height = 0.0;   // metres over her feet
};
inline std::optional<Pass> PassAt(const Vec3& eye, const Vec3& aim, const Vec3& feet) {
    const double dx = aim[0] - eye[0], dy = aim[1] - eye[1], dz = aim[2] - eye[2];
    const double flat2 = dx * dx + dz * dz;
    if (!std::isfinite(dx + dy + dz) || !std::isfinite(feet[0] + feet[1] + feet[2]) || !(flat2 > 1e-12)) return std::nullopt;
    // (the ray's parameter s >= 0: never behind the eye)
    const double s = std::max(0.0, ((feet[0] - eye[0]) * dx + (feet[2] - eye[2]) * dz) / flat2);
    const double px = eye[0] + s * dx - feet[0], pz = eye[2] + s * dz - feet[2];
    return Pass{std::hypot(px, pz), eye[1] + s * dy - feet[1]};
}
// Whether the centre ray crosses her body (the column).
inline bool Sees(const Vec3& eye, const Vec3& aim, const Vec3& feet, bool adult) {
    const auto p = PassAt(eye, aim, feet);
    return p && p->off <= kBodyR && p->height >= kBodyLow && p->height <= Height(adult) - kHeadRoom;
}

struct Result {
    Vec3 aim{};
    bool acted = false;        // the rule moved the look-at point
    bool saw_before = false;   // the centre ray crossed her body as the framing left it
    bool sees = false;         // and as it is now
    double kept = 1.0;         // the share of the framing step kept (1: all, 0: the look-at point on her chest)
    std::optional<Pass> before, after;
};
// The look-at point for a frame of hers: `aim` as the driver made it, moved toward her chest along the straight line
// between them as little as possible for the centre ray to cross her body. With no lock, the rule off, or a bad read:
// `aim` as it is.
inline Result Keep(const Switches& sw, bool locked, const Vec3& eye, const Vec3& aim, const std::optional<Vec3>& feet,
                   bool adult) {
    Result r;
    r.aim = aim;
    if (!sw.on || !locked || !feet) return r;
    r.before = PassAt(eye, aim, *feet);
    r.saw_before = Sees(eye, aim, *feet, adult);
    r.sees = r.saw_before;
    r.after = r.before;
    if (r.saw_before || !r.before) return r;
    const Vec3 chest = Chest(*feet, adult);
    const auto at = [&](double t) {
        return Vec3{chest[0] + t * (aim[0] - chest[0]), chest[1] + t * (aim[1] - chest[1]), chest[2] + t * (aim[2] - chest[2])};
    };
    if (!Sees(eye, at(0.0), *feet, adult)) return r;   // (the eye itself is inside her column, or a bad read: left)
    double lo = 0.0, hi = 1.0;   // (lo sees, hi does not)
    for (int i = 0; i < kSteps; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (Sees(eye, at(mid), *feet, adult)) lo = mid;
        else hi = mid;
    }
    r.aim = at(lo);
    r.acted = true;
    r.sees = true;
    r.kept = lo;
    r.after = PassAt(eye, r.aim, *feet);
    return r;
}

// The probe line (decides B092 in the next round, with the pull-in's 10 s line): what the rule did to a lock's framing.
inline std::string Line(const Result& r, bool adult) {
    char text[300];
    std::snprintf(text, sizeof text,
                  "coop: local co-op: player 2's camera: lock framing (B092): the centre ray passed %.2f m off her, %.2f m "
                  "over her feet (her body %.2f to %.2f m) -> %.2f m off, %.2f m over; framing kept %.0f %%; the depth "
                  "probe %s her",
                  r.before ? r.before->off : -1.0, r.before ? r.before->height : -1.0, kBodyLow, Height(adult) - kHeadRoom,
                  r.after ? r.after->off : -1.0, r.after ? r.after->height : -1.0, r.kept * 100.0,
                  r.sees ? "now reads" : "still misses");
    return text;
}
// When a line is due (the calc thread; `now_s` any steady clock).
class Say {
public:
    bool Due(const Switches& sw, const Result& r, double now_s) {
        if (!sw.log || !r.acted || lines_ >= kMostLines) return false;
        if (said_ && now_s - last_s_ < kLineEveryS) return false;
        said_ = true;
        last_s_ = now_s;
        ++lines_;
        return true;
    }
    unsigned Lines() const { return lines_; }

private:
    bool said_ = false;
    double last_s_ = 0.0;
    unsigned lines_ = 0;
};

}  // namespace CoopLocalCam2See
