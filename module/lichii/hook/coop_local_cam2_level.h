// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (rc2-auto-15, ledger B079): player 2's follow camera at player 1's height and pitch. Credit: ChaoticSPARTAN1.
//
// The bug: player 2's half looked down at Saria from about 45 degrees, onto her head and shield, and never showed the
// horizon or the path ahead, while player 1's half (the game's own camera) sat low behind Link and showed both
// (sak12/kid-idle-stand.png against s-01-split.png).
// The cause: CoopLocalCam2::Switches' defaults come from rounds M6 to M8, when player 2's camera had no way to avoid
// foliage: 2.5 m from its target, 18 degrees, and the `clear` rule that keeps its eye 2.5 m over its Link's feet "by
// looking down more". With a child's look-at point 1.1 m over the feet that rule always wins: the eye sits 2.5 m up and
// 2.07 m out (every sak12 p1cam line: P2 eye over feet 2.50, flat 2.07), so the camera looks 34 degrees down. With the
// game's 45 degree vertical angle of view the top edge of the picture is then 11.5 degrees under level: no horizon.
// What the old values were for, and what stands in for them now (review 1, blocker 2):
// - Ground. A camera this low and this far back, measured from HER feet, is under the ground behind her on a way down
//   of 25 degrees or more and after a ledge of 2 m. The floor (coop_local_cam2_floor.h, on with this profile) keeps the
//   eye over the ground she walked: her own trail, the one thing the module knows of the ground.
// - Foliage and things at the lens (rounds M6 to M8's ferns, trunks and hanging plants). NOT PROVEN to be handled:
//   the depth-probe pull-in (round M9) and the tight guard only react when the small centre patch, where she stands,
//   is hidden. Leaves at the lens that leave her in view need the wide probe, which is the optional renderer add-on
//   and is not built. No round has run 3.8 m and 6 degrees. The matrix has stills for the M6 to M8 spots (E-CAM9); if
//   they show leaves at the lens, the fallback is values, not code: LICHII_COOP_LOCAL_CAM2_DIST=3.0
//   LICHII_COOP_LOCAL_CAM2_PITCH=12 LICHII_COOP_LOCAL_CAM2_CLEAR=2.0 (half way), or LICHII_COOP_LOCAL_CAM2_LEVEL=0
//   (round M8's own camera).
// Player 1's own camera, measured from the p1cam diag lines of old split rounds (Coop/splitscreen/run/alt/runs/*/play.out,
// frames while split with its camera on its own Link, each distinct look once; the tool and its output are in the
// stream's folder: tools/p1cam-measure.py, evidence/p1cam-measure.txt). Child, 78 frames: 3.80 m from its target
// (median), looking 6.8 degrees down (5.0 at the lowest tenth), the target 1.36 m over the feet, the eye 1.80 m over
// the feet (1.67 at the lowest tenth). Adult, 2 frames only [thin: to be checked in the next round's log line]: 3.6 to
// 3.8 m, 5 to 7 degrees, target 1.58 m, eye 1.91 to 2.02 m.
// Profile (on by default): 3.8 m, 6 degrees, look-at point 1.35 m child / 1.6 m adult, eye at least 1.6 m over the feet
// (under player 1's own lowest 10 percent, 1.67 m, so it never binds on level ground at rest; it still stops the right
// stick from putting the eye in the ground).
// Off: LICHII_COOP_LOCAL_CAM2_LEVEL=0 (round M8's 2.5 m, 18 degrees, 2.5 m clear, 1.1 / 1.5 m, no floor: exactly as before).
// LICHII_COOP_LOCAL_CAM2_FLOOR=0: the profile without the floor.
// LICHII_COOP_LOCAL_CAM2_DIST / _PITCH / _CLEAR, when set to a value Switches::FromEnv takes, still win over the profile.
// Standard C++ only, so the tests build it.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>

#include "coop_local_cam2.h"

namespace CoopLocalCam2Level {

inline constexpr double kPi = 3.14159265358979323846;

struct Profile {
    double distance = 3.8;      // metres from the look-at point (player 1's median, child and adult)
    double pitch_deg = 6.0;     // degrees down onto the look-at point at rest (player 1's: 5-7)
    double clear = 1.6;         // the eye at least this high over the feet (player 1's lowest tenth: 1.67)
    double height_kid = 1.35;   // the look-at point over a child's feet (player 1's: 1.36)
    double height_adult = 1.6;  // over an adult's (player 1's: 1.58)
};

using Get = std::function<const char*(const char*)>;
inline const char* Env(const char* n) { return std::getenv(n); }

// LICHII_COOP_LOCAL_CAM2_LEVEL: unset or anything but "0" / "off": on.
inline bool On(const Get& get = Env) {
    const char* v = get("LICHII_COOP_LOCAL_CAM2_LEVEL");
    return !(v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0));
}

// The value of `name` when Switches::FromEnv took it (set, and inside [lo, hi]).
inline bool Taken(const Get& get, const char* name, double lo, double hi) {
    const char* v = get(name);
    if (v == nullptr) return false;
    const double d = std::atof(v);
    return d >= lo && d <= hi;
}

// LICHII_COOP_LOCAL_CAM2_FLOOR: unset or anything but "0" / "off": the floor is on with the profile.
inline bool FloorOn(const Get& get = Env) {
    const char* v = get("LICHII_COOP_LOCAL_CAM2_FLOOR");
    return !(v != nullptr && (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0));
}

// The switches with player 1's camera profile on the parts the environment did not set. Off: unchanged.
inline CoopLocalCam2::Switches Apply(CoopLocalCam2::Switches s, const Get& get = Env, const Profile& p = {}) {
    if (!On(get)) return s;
    // (the same ranges Switches::FromEnv takes)
    if (!Taken(get, "LICHII_COOP_LOCAL_CAM2_DIST", 1.0, 12.0)) s.distance = p.distance;
    if (!Taken(get, "LICHII_COOP_LOCAL_CAM2_PITCH", 0.0, 45.0)) s.pitch_deg = p.pitch_deg;
    if (!Taken(get, "LICHII_COOP_LOCAL_CAM2_CLEAR", 0.0, 6.0)) s.clear = p.clear;
    s.height_kid = p.height_kid;
    s.height_adult = p.height_adult;
    s.floor = FloorOn(get);
    return s;
}

// For the log: what player 2's camera uses.
inline std::string Text(const CoopLocalCam2::Switches& s, bool on) {
    char b[240];
    std::snprintf(b, sizeof b, "level %s: distance %.2f m, pitch %.1f deg, clear %.2f m, look-at %.2f / %.2f m (child / adult), "
                               "floor over her own trail %s",
                  on ? "on" : "off", s.distance, s.pitch_deg, s.clear, s.height_kid, s.height_adult, s.floor ? "on" : "off");
    return b;
}

// ---- Geometry, for the tests and the round's check ----------------------------------------------------------------
// Degrees the camera looks down (eye to target; negative: up).
inline double DownDeg(const CoopLocalCam2::Vec3& eye, const CoopLocalCam2::Vec3& target) {
    const double dx = target[0] - eye[0], dy = target[1] - eye[1], dz = target[2] - eye[2];
    return -std::atan2(dy, std::hypot(dx, dz)) * 180.0 / kPi;
}
// Where the horizon (a level line from the eye) is in the picture: 0 the top edge, 1 the bottom, for a vertical angle
// of view `fov_deg`. None: the camera looks straight up or down. A value under 0: the horizon is above the picture.
inline std::optional<double> HorizonRow(const CoopLocalCam2::Vec3& eye, const CoopLocalCam2::Vec3& target, double fov_deg = 45.0) {
    const double down = DownDeg(eye, target) * kPi / 180.0;
    if (!(std::cos(down) > 1e-6)) return std::nullopt;
    const double t = std::tan(fov_deg * 0.5 * kPi / 180.0);
    if (!(t > 0.0)) return std::nullopt;
    // A level ray is `down` above the camera's axis: tan(down) / tan(fov/2) of the half height above the centre.
    return 0.5 - 0.5 * std::tan(down) / t;
}

}  // namespace CoopLocalCam2Level
