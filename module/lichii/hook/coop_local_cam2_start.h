// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (rc2-auto-15, ledger B078, credit ChaoticSPARTAN1): player 2's camera starts BEHIND her, facing the way
// she faces, after a join, a zone hop, a respawn or a teleport.
//
// The bug (rounds tc1 / tc2 h1..h17-4s, sak14 warp-market-join): right after she is made, her camera kept player 1's
// view direction while she stood side-on to it (tc1), faced into the tunnel wall (tc2) or faced the camera (sak14:
// player 2's picture showed her face). Two causes:
//  1. Game::AddTargets never gave her Player a turn: CoopPuppet::Target::rotation stays the identity, so the game made
//     her facing the world's +z in every scene, whichever way the path or Link faced.
//  2. CoopLocalCam2::Driver's first frame (and each restart) put its camera at player 1's camera yaw, not behind her.
// The fix:
//  1. SpawnRows: she is made with player 1's own turn about the up axis (from his actor rows, as PlayerReader read
//     them, back to rows the way CoopPuppet::QuatToMatrix makes them), so both stand facing the same way. Only his
//     turn about the up axis is handed on, never a tilt (on a slope, in a roll), and nothing at all when he is tilted
//     more than about 45 degrees.
//  2. Facing: her own facing, from her Player's rows (actor+0x328), as the camera yaw behind her (the Driver's
//     In::own_yaw). Her forward is the rows' z axis (as coop_local_fairy_flight.h Forward: rows[2], rows[5], rows[8]);
//     because that axis is inferred [a guess: never checked against a walk in a game], each frame she walks votes
//     which of the four readings (the rows' third column or third row, forward or back) matches her walk, and the
//     winner is used. The vote does not stop there: it runs again and again in rounds of the same size, and a round
//     that clearly goes to another reading changes it (a first move that was a knock-back, or a slide, could decide
//     it wrongly; the next walk puts it right). The log says which reading won, and each change ("her facing read as
//     ..."): that line decides it.
//  3. The Driver re-snaps behind her during a short settle after a start, if her facing still changes then (her
//     Player turned by the game a few frames after it was made), unless her player already moved the camera. At most
//     kMostResnaps times for one start, and only inside the one settle time.
//
// Off-switches (read once):
//   LICHII_COOP_LOCAL_CAM2_START=0        the camera starts at player 1's camera yaw again (as before)
//   LICHII_COOP_LOCAL_SPAWN_TURN=0        her Player is made with no turn again (the identity, as before)
//   LICHII_COOP_LOCAL_CAM2_START_LEARN=0  her forward axis is not checked against her walks
//   LICHII_COOP_LOCAL_CAM2_START_AXIS=row | column-back | row-back   her forward is read as the rows' third row
//                                         (rows[6], rows[7], rows[8]), or as the back of the column or the row
//   LICHII_COOP_LOCAL_CAM2_START_SETTLE=<0 to 3 s, default 0.75; 0: no re-snap>
// Nothing here runs outside local co-op split (only LocalAltStep and Game::AddTargets call it).
// Standard C++ only, so the tests build it (tests/lichii/local_cam2_start_test.cpp).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>

namespace CoopLocalCam2Start {

using Rows = std::array<float, 9>;   // an actor's rotation, three rows of three, as the actor holds it
using Quat = std::array<float, 4>;   // x, y, z, w (PlayerReader's)
using Vec3 = std::array<double, 3>;

inline constexpr std::uint64_t kActorRotation = 0x328;   // as CoopPuppet::addr::kActorRotation
inline constexpr double kPi = 3.14159265358979323846;

enum class Axis { column, row };
// One reading of her rows: which axis, and whether her forward is its back (her model looks down its -z).
struct Reading {
    Axis axis = Axis::column;
    bool back = false;
    constexpr Reading(Axis a = Axis::column, bool b = false) : axis(a), back(b) {}
    constexpr bool operator==(const Reading& o) const { return axis == o.axis && back == o.back; }
    constexpr bool operator!=(const Reading& o) const { return !(*this == o); }
};
inline const char* Name(const Reading& r) {
    return r.axis == Axis::column ? (r.back ? "column-back" : "column") : (r.back ? "row-back" : "row");
}

struct Switches {
    bool start = true;
    bool turn = true;
    bool learn = true;
    Reading axis{};
    double settle_s = 0.75;

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        const auto off = [&](const char* n) {
            const char* v = get(n);
            return v != nullptr && std::strcmp(v, "0") == 0;
        };
        Switches s;
        s.start = !off("LICHII_COOP_LOCAL_CAM2_START");
        s.turn = !off("LICHII_COOP_LOCAL_SPAWN_TURN");
        s.learn = !off("LICHII_COOP_LOCAL_CAM2_START_LEARN");
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_START_AXIS"); v != nullptr)
            for (const Reading r : {Reading{Axis::column, false}, Reading{Axis::row, false}, Reading{Axis::column, true},
                                    Reading{Axis::row, true}})
                if (std::strcmp(v, Name(r)) == 0) s.axis = r;
        if (const char* v = get("LICHII_COOP_LOCAL_CAM2_START_SETTLE"); v != nullptr) {
            const double d = std::atof(v);
            if (d >= 0.0 && d <= 3.0) s.settle_s = d;
        }
        return s;
    }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

inline bool Finite(const Rows& r) {
    for (const float v : r)
        if (!std::isfinite(v)) return false;
    return true;
}

// Her forward on the ground, unit length, by `axis`; none when the rows are not finite, the axis is not about unit
// length (not a rotation: memory not yet written) or it points more up or down than along the ground.
inline std::optional<std::array<double, 2>> FlatForward(const Rows& r, Reading how) {
    if (!Finite(r)) return std::nullopt;
    const double sign = how.back ? -1.0 : 1.0;
    const double x = sign * (how.axis == Axis::column ? r[2] : r[6]);
    const double y = sign * (how.axis == Axis::column ? r[5] : r[7]);
    const double z = sign * r[8];
    const double len = std::sqrt(x * x + y * y + z * z);
    if (!(len > 0.8 && len < 1.2)) return std::nullopt;
    const double flat = std::hypot(x, z);
    if (!(flat > 0.5 * len)) return std::nullopt;
    return std::array<double, 2>{x / flat, z / flat};
}

// The camera yaw that puts the eye behind something facing along (fx, fz) (as CoopLocalCam2::HeadingYaw: the eye sits
// at +sin(yaw), +cos(yaw) from the target).
inline double YawBehind(double fx, double fz) { return std::atan2(-fx, -fz); }
inline std::optional<double> YawBehind(const Rows& r, Reading how) {
    const auto f = FlatForward(r, how);
    if (!f) return std::nullopt;
    return YawBehind((*f)[0], (*f)[1]);
}

inline double Wrap(double a) {
    while (a > kPi) a -= 2 * kPi;
    while (a < -kPi) a += 2 * kPi;
    return a;
}

// Rows from a quaternion, exactly as CoopPuppet::QuatToMatrix makes them (normalised; the identity for a zero one).
inline Rows QuatRows(const Quat& q) {
    const double n = std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3]);
    if (!(n > 1e-6) || !std::isfinite(n)) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const double x = q[0] / n, y = q[1] / n, z = q[2] / n, w = q[3] / n;
    return {
        float(1 - 2 * (y * y + z * z)), float(2 * (x * y - z * w)),     float(2 * (x * z + y * w)),
        float(2 * (x * y + z * w)),     float(1 - 2 * (x * x + z * z)), float(2 * (y * z - x * w)),
        float(2 * (x * z - y * w)),     float(2 * (y * z + x * w)),     float(1 - 2 * (x * x + y * y)),
    };
}

// The turn her Player is made with: player 1's own turn about the up axis, when his turn is known, finite and upright
// (its up-to-up element over 0.7: tilted less than about 45 degrees; the same element in either reading of the rows).
// Only the part of his turn that is about the up axis (the quaternion's y and w, made unit length: the same angle in
// either reading of the rows): his tilt is not handed to her. None: the caller keeps the identity (as before).
inline std::optional<Rows> SpawnRows(const std::optional<Quat>& first, const Switches& s = TheSwitches()) {
    if (!s.turn || !first) return std::nullopt;
    for (const float v : *first)
        if (!std::isfinite(v)) return std::nullopt;
    const double n = std::sqrt(double((*first)[0]) * (*first)[0] + double((*first)[1]) * (*first)[1] +
                               double((*first)[2]) * (*first)[2] + double((*first)[3]) * (*first)[3]);
    if (!(n > 0.5)) return std::nullopt;
    const Rows r = QuatRows(*first);
    if (!(r[4] > 0.7f)) return std::nullopt;
    const double y = (*first)[1], w = (*first)[3];
    const double m = std::sqrt(y * y + w * w);
    if (!(m > 1e-3)) return std::nullopt;   // (not reached with an upright turn; kept for the division)
    return QuatRows(Quat{0.0f, static_cast<float>(y / m), 0.0f, static_cast<float>(w / m)});
}

// Which reading of her rows is her forward, learned from her walks: a frame she walks (flat step kWalkStep or more)
// votes for the one reading whose forward is within kAgree of the step's direction (no vote when two or more are, or
// none is). kVotes votes with the winner kLead ahead of the next decide it; until then `fallback` (Switches::axis).
// After that the vote runs again in rounds: a round that reaches kVotes votes with its winner kLead ahead either
// confirms the reading or changes it; a round with no clear winner after kRound votes starts again.
class AxisVote {
public:
    static constexpr double kWalkStep = 0.02;                // metres in one frame (a walk, not a nudge)
    static constexpr double kAgree = 30.0 * kPi / 180.0;
    static constexpr int kVotes = 20, kLead = 15;
    static constexpr int kRound = 80;                         // a later round with no clear winner by then starts again
    static constexpr std::array<Reading, 4> kAll{Reading{Axis::column, false}, Reading{Axis::row, false},
                                                 Reading{Axis::column, true}, Reading{Axis::row, true}};

    // Returns true on the frame the reading is decided, and on each frame a later round changes it.
    bool See(const Rows& r, double step_x, double step_z) {
        if (!(std::hypot(step_x, step_z) >= kWalkStep) || !std::isfinite(step_x + step_z)) return false;
        const double walk = YawBehind(step_x, step_z);
        int agree = 0;
        std::size_t which = 0;
        for (std::size_t i = 0; i < kAll.size(); i++) {
            const auto yaw = YawBehind(r, kAll[i]);
            if (yaw && std::fabs(Wrap(*yaw - walk)) <= kAgree) agree++, which = i;
        }
        if (agree != 1) return false;   // (two: she walks about along z, the readings agree; none: turning, or pushed)
        std::array<int, 4>& n = decided_ ? again_ : n_;   // (decided: this vote is for the round that checks it)
        n[which]++;
        int total = 0, best = 0, next = -1;
        for (std::size_t i = 0; i < kAll.size(); i++) {
            total += n[i];
            if (n[i] > n[static_cast<std::size_t>(best)]) best = static_cast<int>(i);
        }
        for (std::size_t i = 0; i < kAll.size(); i++)
            if (static_cast<int>(i) != best) next = std::max(next, n[i]);
        if (total >= kVotes && n[static_cast<std::size_t>(best)] - next >= kLead) {
            const Reading won = kAll[static_cast<std::size_t>(best)];
            if (!decided_) {
                decided_ = true, reading_ = won;
                return true;
            }
            const bool changed = won != reading_;
            if (changed) reading_ = won, n_ = again_, changes_++;   // (the votes shown are the ones that decided it)
            again_ = {};
            return changed;
        }
        if (decided_ && total >= kRound) again_ = {};
        return false;
    }
    Reading Use(Reading fallback) const { return decided_ ? reading_ : fallback; }
    bool Decided() const { return decided_; }
    int Votes(Reading r) const {
        for (std::size_t i = 0; i < kAll.size(); i++)
            if (kAll[i] == r) return n_[i];
        return 0;
    }
    int Column() const { return n_[0]; }
    int Row() const { return n_[1]; }
    int Total() const { return n_[0] + n_[1] + n_[2] + n_[3]; }
    int Changes() const { return changes_; }   // later rounds that changed the reading

private:
    bool decided_ = false;
    Reading reading_{};
    std::array<int, 4> n_{};       // the votes that decided the reading in use (before that: the votes so far)
    std::array<int, 4> again_{};   // the round under way since
    int changes_ = 0;
};

// The calc thread, each frame: her feet and rows (none: not read) in, the camera yaw behind her out (none: not known,
// or the switch is off: the Driver then starts at player 1's camera yaw, as before).
class Facing {
public:
    explicit Facing(Switches s = TheSwitches()) : s_(s) {}

    // `may_vote`: her walk shows her facing now (false while she is Z-targeting or holds ZL: then she may walk
    // sideways or back while she faces something else).
    std::optional<double> Step(const std::optional<Vec3>& feet, const std::optional<Rows>& rows, bool may_vote = true) {
        decided_now_ = false;
        if (rows && feet && last_ && s_.learn && may_vote) {
            const double dx = (*feet)[0] - (*last_)[0], dz = (*feet)[2] - (*last_)[2];
            // (a jump of a respawn or teleport is not a walk)
            if (std::hypot(dx, dz) < 1.0) decided_now_ = vote_.See(*rows, dx, dz);
        }
        last_ = feet;
        if (!s_.start || !rows) return std::nullopt;
        return YawBehind(*rows, vote_.Use(s_.axis));
    }
    // The reading was decided, or changed by a later round, on the last Step (for a log line).
    bool DecidedNow() const { return decided_now_; }
    std::string VoteText() const {
        std::string t = std::string(Name(vote_.Use(s_.axis))) + (vote_.Decided() ? " (learned" : " (default") + ", votes";
        for (const Reading r : AxisVote::kAll) t += std::string(" ") + Name(r) + " " + std::to_string(vote_.Votes(r));
        if (vote_.Changes() > 0) t += ", changed " + std::to_string(vote_.Changes()) + " times";
        return t + ")";
    }
    const Switches& Sw() const { return s_; }

private:
    Switches s_;
    AxisVote vote_;
    std::optional<Vec3> last_;
    bool decided_now_ = false;
};

}  // namespace CoopLocalCam2Start
