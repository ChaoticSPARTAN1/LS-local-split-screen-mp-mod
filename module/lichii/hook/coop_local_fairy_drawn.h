// SPDX-License-Identifier: GPL-3.0-or-later
// Local split: where a local Saria's fairy flies while her owner AIMS (stream rc2r1-aimfairy, ledger B093).
// Credit: ChaoticSPARTAN1.
//
// WHAT THE RC2.1 ROUND SHOWED (Coop-v3/evidence/rc2.1r1/): in each aimer's own aim view a fairy hangs large near the
// middle: rc2.1r1b kid-it-SlingShot-p1-3-aim-moved.p1 (Navi, huge, low right of his reticle), kid-it-SlingShot-2-aim.p2
// (hers, above-left of her reticle, over her head), rc2.1r1c kid-it-SlingShot-2-aim.p2 (hers, just right of her reticle,
// in front of her: in her line of fire), rc2.1r1c kid-it-SlingShot-p1-2-aim.p1 (Navi by his right ear).
//
// WHAT SINGLE PLAYER DOES (read from the game's own files, romfs Pack/Actor/Npc_Navi.pack.zs):
//   GameParameter/NaviParam/Navi.game__navi__NaviParam.bgyml keeps one place by the player per thing the player does
//   (HomePositionPlayer[0] = the child, [1] = the adult: [0] alone has a CrawlOffset and is the lower), in the player's
//   own frame (x to its LEFT: PlayerLeftOffset is +0.5; y up; z forward). Beside WaitOffset, BlockOffset, LiftOffset,
//   ClimbOffset, FishingOffset ... it has DrawnOffset: child (-0.50, 0.96, -0.20), adult (-0.50, 1.52, -0.27): by the
//   player's RIGHT shoulder, a little behind, out of the way ahead. Its horse twin RideDrawnOffset (-1.0, 1.0, 0.0) only
//   makes sense for the one thing drawn on a horse, the bow: "drawn" is the aimed item. Navi's ActiveCameraAlphaParam
//   has Enable false (she is never faded near the camera) and none of her AI files hides her for an aim (the strings of
//   all 30 of her .ainb read: no aim, bow, slingshot or camera-near word in any; her only show / hide node is the
//   brain's one OneShotGameModelControllerSetVisible).
//   Player 1's Navi is the game's own Npc_Navi run by that data, and his aim camera is the game's own: rc2.1r1c's
//   kid-it-SlingShot-p1-2-aim.p1 and adult-it-Bow-p1-2-aim.p1 show her exactly there (by his right shoulder, a little
//   behind, the camera looking past his left). rc2.1r1b's huge Navi is the same place with the camera pushed in by the
//   rock beside him (that take was one of the wall takes retaken in rc2.1r1c). [GUESS until the probe line below:
//   Navi's place while he aims IS DrawnOffset, so his half looks as single player does and nothing of his is changed.]
//
// THE CAUSE FOR PLAYER 2 (proved from the code): her fairy is ours (coop_local_fairy_flight.h). While she aims she stands
// still, so Flight::Step flies her "rest": a 0.45 circle round her head at head height, kept out of the way TO her camera
// (ClearOfFace) and pulled INTO her picture (KeepInView). Her aim camera (coop_local_aim.h) sits behind her looking
// forward, so the only free part of that circle is in front of and beside her head: in her line of fire, near her
// reticle, and big in a 40 degree view. Nothing in the flight knew she aims (the aim side's board was never read).
//
// THE FIX: while the aim side says player k aims (CoopLocalAim::TheBoard(), on only while split is on, the same "aims"
// that starts her aim camera, angle, blur and reticle), her fairy's goal is the game's DrawnOffset in HER frame (her
// puppet's place and turn, the age by her puppet), with the flight's small bob, not kept in her picture: where Navi is
// for Link. A Z-target still wins (she flies to it, as before). When the aim ends she flies back to her rest / lead.
//
// Switches (read once):
//   LICHII_COOP_LOCAL_FAIRY_DRAWN=0          off: she rests / leads while her owner aims (RC2.1 exactly)
//   LICHII_COOP_LOCAL_FAIRY_DRAWN_SIDE=mirror the drawn place on her other side (x negated): the no-rebuild A/B should
//                                            the round show her on the side Navi is not (the probe line compares both)
//   LICHII_COOP_LOCAL_FAIRY_DRAWN_LOG=0      no lines (default: a line at each aim's start and end and one 0.6 s in,
//                                            for player 2's fairy and for Navi while player 1 aims; 60 at most each)
// All only with LICHII_COOP_LOCAL_FAIRY=1 (her fairy) and the aim side on (LICHII_COOP_LOCAL_AIM not 0), which senses an
// aim only while split is on. Single player and the normal co-op launch: no local Saria, no board: nothing runs.
//
// Plain logic only (no game, no emulator): tests/lichii/local_fairy_drawn_test.cpp.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "coop_local_aim.h"
#include "coop_puppet.h"

namespace CoopLocalFairyDrawn {

using Vec3 = CoopPuppet::Vec3;
using Mat3 = CoopPuppet::Mat3;   // rows, as the actor holds it (CoopFairy::Follower::Goal turns offsets the same way)

// The game's NaviParam DrawnOffset (HomePositionPlayer[0] child, [1] adult), in the player's own frame.
inline constexpr Vec3 kChild{-0.50f, 0.96f, -0.20f};
inline constexpr Vec3 kAdult{-0.50f, 1.52f, -0.27f};
// The probe calls Navi "at" the drawn place within this of it (her own flight wobbles a little round it).
inline constexpr float kNear = 0.25f;
// The probe's look, this long into an aim (she has flown there by then: her cruise covers ~1 m in 0.6 s).
inline constexpr std::uint64_t kSettleMs = 600;
inline constexpr int kMostLines = 60;

struct Switches {
    bool on = true;       // LICHII_COOP_LOCAL_FAIRY_DRAWN ("0": off)
    bool mirror = false;  // LICHII_COOP_LOCAL_FAIRY_DRAWN_SIDE ("mirror")
    bool log = true;      // LICHII_COOP_LOCAL_FAIRY_DRAWN_LOG ("0": off)

    static Switches Parse(std::string_view on, std::string_view side, std::string_view log) {
        Switches s;
        s.on = !(on == "0" || on == "off");
        s.mirror = side == "mirror";
        s.log = !(log == "0" || log == "off");
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = [] {
        const auto env = [](const char* name) {
            const char* v = std::getenv(name);
            return std::string(v != nullptr ? v : "");
        };
        return Switches::Parse(env("LICHII_COOP_LOCAL_FAIRY_DRAWN"), env("LICHII_COOP_LOCAL_FAIRY_DRAWN_SIDE"),
                               env("LICHII_COOP_LOCAL_FAIRY_DRAWN_LOG"));
    }();
    return s;
}

// The drawn place in the player's own frame.
inline Vec3 Offset(bool adult, bool mirror) {
    Vec3 o = adult ? kAdult : kChild;
    if (mirror) o[0] = -o[0];
    return o;
}

// Her own frame's point `local` in the world: `at` + rows * local (as CoopFairy::Follower::Goal).
inline Vec3 World(const Vec3& at, const Mat3& m, const Vec3& local) {
    Vec3 out = at;
    for (int i = 0; i < 3; ++i) out[i] += m[i * 3 + 0] * local[0] + m[i * 3 + 1] * local[1] + m[i * 3 + 2] * local[2];
    return out;
}
// A world point in the frame of an actor at `at` turned by `m` (rows of a turn: its inverse is its transpose).
inline Vec3 LocalOf(const Vec3& at, const Mat3& m, const Vec3& p) {
    const float d[3] = {p[0] - at[0], p[1] - at[1], p[2] - at[2]};
    Vec3 out{};
    for (int j = 0; j < 3; ++j) out[j] = m[0 * 3 + j] * d[0] + m[1 * 3 + j] * d[1] + m[2 * 3 + j] * d[2];
    return out;
}
// A turn's rows that are usable (finite, not all zero).
inline bool Usable(const Mat3& m) {
    float sum = 0.0f;
    for (const float v : m) {
        if (!std::isfinite(v)) return false;
        sum += std::fabs(v);
    }
    return sum > 0.5f;
}

// Where her fairy flies while her owner aims: the drawn place in her owner's frame, `bob` up.
inline Vec3 Place(const Vec3& owner, const Mat3& m, bool adult, bool mirror, float bob) {
    Vec3 local = Offset(adult, mirror);
    local[1] += bob;
    return World(owner, m, local);
}

// Whether local player `player` (1: player 2) aims now, as the aim side's board says (split only).
inline bool Aims(int player) {
    if (player < 0 || player >= CoopLocalAim::kPlayers) return false;
    return CoopLocalAim::TheBoard().Get(player).aiming;
}

// --- The probe's lines ------------------------------------------------------------------------------------------------

// One aim over time for the lines: its start, one look kSettleMs into it, its end.
class AimClock {
public:
    enum class Now : std::uint8_t { none, started, settled, ended };
    Now Step(bool aiming, std::uint64_t now_ms) {
        if (aiming && !on_) {
            on_ = true, looked_ = false, since_ = now_ms;
            return Now::started;
        }
        if (!aiming && on_) {
            on_ = false;
            return Now::ended;
        }
        if (on_ && !looked_ && now_ms - std::min(now_ms, since_) >= kSettleMs) {
            looked_ = true;
            return Now::settled;
        }
        return Now::none;
    }
    bool on() const { return on_; }

private:
    bool on_ = false, looked_ = false;
    std::uint64_t since_ = 0;
};

inline std::string Xyz(const Vec3& v) {
    char b[64];
    std::snprintf(b, sizeof(b), "(%.2f, %.2f, %.2f)", static_cast<double>(v[0]), static_cast<double>(v[1]),
                  static_cast<double>(v[2]));
    return b;
}
inline float Off(const Vec3& a, const Vec3& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}
inline const char* AgeText(bool adult) { return adult ? "adult" : "kid"; }

// Player 2's fairy (present thread): `local` her place in her owner's frame; `picture` where she lands in her owner's
// picture (0..1, the reticle at 0.5, 0.5), none when her camera is not known or she is behind it; `eye` her distance
// from her owner's camera (0: not known).
inline std::string FairyLine(AimClock::Now now, int player, bool adult, bool mirror, const Vec3& local,
                             const std::optional<std::array<double, 2>>& picture, double eye) {
    const std::string who = "local co-op: fairy: player " + std::to_string(player + 1);
    const Vec3 want = Offset(adult, mirror);
    if (now == AimClock::Now::started)
        return who + " aims: her fairy flies to the game's drawn place " + Xyz(want) + " (" + AgeText(adult) +
               ", Navi's NaviParam DrawnOffset" + (mirror ? ", mirrored" : "") +
               ") by her shoulder, out of her aim (LICHII_COOP_LOCAL_FAIRY_DRAWN=0: off)";
    if (now == AimClock::Now::ended) return who + " stops aiming: her fairy flies back by her";
    char b[200];
    if (picture) {
        const double dx = (*picture)[0] - 0.5, dy = (*picture)[1] - 0.5;
        std::snprintf(b, sizeof(b), ", in her picture at (%.2f, %.2f), %.2f from her reticle, %.2f m from her camera",
                      (*picture)[0], (*picture)[1], std::sqrt(dx * dx + dy * dy), eye);
    } else {
        std::snprintf(b, sizeof(b), ", not in front of her camera%s", eye > 0.0 ? "" : " (her camera not known)");
    }
    return who + "'s fairy while she aims: in her frame " + Xyz(local) + ", " +
           (Off(local, want) <= kNear ? "AT" : "NOT AT") + " the drawn place " + Xyz(want) + b;
}

// Navi while player 1 aims (calc thread, reads only): `local` Navi's place in his frame; none: Navi or he not read.
inline std::string NaviLine(AimClock::Now now, bool adult, const std::optional<Vec3>& local) {
    const std::string who = "local co-op: fairy: Navi";
    if (now == AimClock::Now::started) return who + ": player 1 aims (her place in his frame is said 0.6 s in)";
    if (now == AimClock::Now::ended) return who + ": player 1 stops aiming";
    if (!local) return who + " while player 1 aims: not read (no Npc_Navi found, or his place / turn not read)";
    const Vec3 want = Offset(adult, false);
    const Vec3 other = Offset(adult, true);
    const char* verdict = Off(*local, want) <= kNear    ? "AT the game's drawn place: his half is the game's own look"
                          : Off(*local, other) <= kNear ? "AT THE MIRRORED drawn place: the frame's x is the other way"
                                                        : "NOT AT the drawn place";
    return who + " while player 1 aims: in his frame " + Xyz(*local) + " against DrawnOffset " + Xyz(want) + " (" +
           AgeText(adult) + "): " + verdict;
}

// A count of lines per kind (kMostLines at most each).
class Budget {
public:
    bool Take() { return n_ < kMostLines ? (++n_, true) : false; }

private:
    int n_ = 0;
};

}  // namespace CoopLocalFairyDrawn
