// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: each player's aim and shots are THAT player's own (stream rc2r1-aim-p1p2, ledger B114 / B093 / B096).
// Credit: ChaoticSPARTAN1.
//
// Three read-only probes that decide, in the next round's log, whether a player's aim view or shot follows the other
// player (ChaoticSPARTAN1: "projectile, laser and aiming confused between P1 and P2"). Nothing here writes the game.
//  1. AngleSettle (view thread, CoopLocalAimGame::OnBuild on player 1's own builds): the angle his build settles at
//     while he aims. The game's Aiming camera (romfs PlayerCamera PlayerCameraAIParam: Bow / Bow_Child / Boomerang /
//     Hookshot, Fovy 40, Normal 50; over the shoulder, radius 1.27-4.1 m) narrows it to 40 degrees. Round rc2.3s1 line
//     10010 already shows his angle leaving 50 ("the build had 49.18") as he aims: his half is the game's own aim
//     camera, the single-player look. The line says it settled, at which angle.
//  2. ViewNote (calc thread, CoopLocalAimGame::AfterCamera): the way player 2's aim view looks (her half's look while
//     she aims), for the shot probe.
//  3. FlyText (calc thread, CoopLocalShotProbe's "flying:" line): which way a slingshot seed or arrow flies against the
//     way its own player aims and the way the OTHER player faces. "FOLLOWS THE OTHER PLAYER" = the P1 / P2 mix-up seen
//     for the hookshot (rc2r1-hookshot: the game's aim ray takes slot 0's camera, player 1's) also holds for that item.
// LICHII_COOP_LOCAL_AIM_P1P2_PROBE=0: none of these lines (and no reads for them). They only run in local split with
// player 2 seated (OnBuild and the shot probe return before otherwise), so single player and the normal co-op launch
// never get here.
//
// Standard C++ only (tests/lichii/local_aim_p1p2_test.cpp).
#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace CoopLocalAimP1P2 {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kDeg = kPi / 180.0;

inline bool ProbeOn(const char* v = std::getenv("LICHII_COOP_LOCAL_AIM_P1P2_PROBE")) {
    if (v == nullptr) return true;
    const std::string_view s(v);
    return !(s == "0" || s == "off" || s == "false" || s == "no");
}
inline bool TheProbeOn() {
    static const bool on = ProbeOn();
    return on;
}

// --- 1. Player 1's angle while he aims --------------------------------------------------------------------------------
inline constexpr double kGameAimDeg = 40.0;      // PlayerCameraAIParam Aiming Fovy
inline constexpr double kGameNormalDeg = 50.0;   // its Normal Fovy
inline constexpr int kSteadyBuilds = 10;         // builds within kSteadyDeg of each other = settled
inline constexpr double kSteadyDeg = 0.05;
inline constexpr int kAngleLines = 12;

class AngleSettle {
public:
    // One build of player 1's view: whether he aims now, and the build's angle (radians). Returns the settled angle in
    // degrees once per aim (the first time it holds still kSteadyBuilds builds in a row), at most kAngleLines times.
    std::optional<double> Step(bool aiming, float angle_rad) {
        if (!aiming) {
            said_this_ = false, steady_ = 0, have_ = false;
            return std::nullopt;
        }
        if (said_this_ || lines_ >= kAngleLines || !std::isfinite(angle_rad) || !(angle_rad > 0.0f)) return std::nullopt;
        const double deg = static_cast<double>(angle_rad) / kDeg;
        if (have_ && std::fabs(deg - last_) <= kSteadyDeg) steady_++;
        else steady_ = 0;
        last_ = deg, have_ = true;
        if (steady_ + 1 < kSteadyBuilds) return std::nullopt;
        said_this_ = true, lines_++;
        return deg;
    }

private:
    bool said_this_ = false, have_ = false;
    int steady_ = 0, lines_ = 0;
    double last_ = 0.0;
};
inline std::string AngleLine(double deg) {
    char b[300];
    const bool game_aim = std::fabs(deg - kGameAimDeg) <= 1.0;
    std::snprintf(b, sizeof b,
                  "local co-op: aim: player 1 aims: his own builds settled at %.2f degrees (the game's Aiming camera: "
                  "%.0f, ordinary play %.0f): %s",
                  deg, kGameAimDeg, kGameNormalDeg,
                  game_aim ? "his half shows the game's own aim view (over the shoulder, as single player)"
                           : "NOT the game's Aiming angle: his half is not the game's aim view");
    return b;
}

// --- 2. Player 2's aim view (calc thread writes, calc thread reads) ---------------------------------------------------
using Vec3 = std::array<double, 3>;
inline constexpr std::uint64_t kViewMaxAgeMs = 1500;

class ViewNote {
public:
    void Set(const Vec3& eye, const Vec3& target, std::uint64_t now_ms) {
        const double x = target[0] - eye[0], y = target[1] - eye[1], z = target[2] - eye[2];
        const double n = std::sqrt(x * x + y * y + z * z);
        if (!(n > 1e-6) || !std::isfinite(n)) return;
        f_[0].store(static_cast<float>(x / n), std::memory_order_relaxed);
        f_[1].store(static_cast<float>(y / n), std::memory_order_relaxed);
        f_[2].store(static_cast<float>(z / n), std::memory_order_relaxed);
        ms_.store(now_ms + 1, std::memory_order_relaxed);
    }
    // Her aim view's forward, if it was set within kViewMaxAgeMs of `now_ms`.
    std::optional<std::array<float, 3>> Get(std::uint64_t now_ms) const {
        const std::uint64_t at = ms_.load(std::memory_order_relaxed);
        if (at == 0 || now_ms + 1 < at || now_ms + 1 - at > kViewMaxAgeMs) return std::nullopt;
        return std::array<float, 3>{f_[0].load(std::memory_order_relaxed), f_[1].load(std::memory_order_relaxed),
                                    f_[2].load(std::memory_order_relaxed)};
    }
    void Clear() { ms_.store(0, std::memory_order_relaxed); }

private:
    std::array<std::atomic<float>, 3> f_{};
    std::atomic<std::uint64_t> ms_{0};
};
inline ViewNote& TheViewNote() {
    static ViewNote n;
    return n;
}

// --- 3. Which way a shot flies, against each player -------------------------------------------------------------------
using F3 = std::array<float, 3>;
struct Heading {
    double yaw_deg = 0.0;     // 0 = +z, 90 = +x (atan2(x, z))
    double pitch_deg = 0.0;   // up positive
};
inline std::optional<Heading> HeadingOf(const F3& d) {
    const double x = d[0], y = d[1], z = d[2];
    if (!std::isfinite(x + y + z)) return std::nullopt;
    const double h = std::hypot(x, z);
    if (h < 1e-3) return std::nullopt;
    return Heading{std::atan2(x, z) / kDeg, std::atan2(y, h) / kDeg};
}
inline double YawOff(double a, double b) {
    double d = std::fmod(a - b, 360.0);
    if (d > 180.0) d -= 360.0;
    if (d < -180.0) d += 360.0;
    return std::fabs(d);
}
inline constexpr double kFollowDeg = 20.0;   // within this yaw of a player's aim = follows it
inline constexpr double kAlikeDeg = 10.0;    // the two players' ways closer than this: cannot tell them apart

// What each player aims or faces, as forward vectors (none: not read).
struct Refs {
    std::optional<F3> p1_face, p2_face, p2_view;
};
enum class Verdict { own, other, neither, cannot_tell };
// `owner`: 1 or 2 (the shot probe's Owner). Player 2's own way: her aim view if known, else her facing.
inline Verdict Judge(const Heading& h, int owner, const Refs& r, double* own_off = nullptr, double* other_off = nullptr) {
    std::optional<F3> own, other;
    if (owner == 1) own = r.p1_face, other = r.p2_view ? r.p2_view : r.p2_face;
    else if (owner == 2) own = r.p2_view ? r.p2_view : r.p2_face, other = r.p1_face;
    else return Verdict::cannot_tell;
    const auto ho = own ? HeadingOf(*own) : std::nullopt, ht = other ? HeadingOf(*other) : std::nullopt;
    if (!ho) return Verdict::cannot_tell;
    const double a = YawOff(h.yaw_deg, ho->yaw_deg);
    if (own_off != nullptr) *own_off = a;
    if (!ht) return a <= kFollowDeg ? Verdict::own : Verdict::neither;
    const double b = YawOff(h.yaw_deg, ht->yaw_deg);
    if (other_off != nullptr) *other_off = b;
    if (YawOff(ho->yaw_deg, ht->yaw_deg) < kAlikeDeg) return Verdict::cannot_tell;
    if (a <= kFollowDeg && a <= b) return Verdict::own;
    if (b <= kFollowDeg) return Verdict::other;
    return Verdict::neither;
}
inline const char* VerdictText(Verdict v) {
    switch (v) {
    case Verdict::own: return "follows its own player's aim";
    case Verdict::other: return "FOLLOWS THE OTHER PLAYER (P1 / P2 aim mix-up)";
    case Verdict::neither: return "follows neither player's way (more than 20 degrees off both)";
    default: return "cannot tell (a way not read, or both players face the same way)";
    }
}
// The text the shot probe adds to its "flying:" line: `travel` = where the shot went since the last sample.
inline std::string FlyText(const F3& travel, int owner, const Refs& r) {
    const auto h = HeadingOf(travel);
    if (!h) return "; heading not read";
    const auto yaw = [](const std::optional<F3>& f) {
        const auto k = f ? HeadingOf(*f) : std::nullopt;
        char b[48];
        if (!k) return std::string("not read");
        std::snprintf(b, sizeof b, "yaw %.0f pitch %.0f", k->yaw_deg, k->pitch_deg);
        return std::string(b);
    };
    double a = -1.0, b = -1.0;
    const Verdict v = Judge(*h, owner, r, &a, &b);
    char head[96];
    std::snprintf(head, sizeof head, "; heading yaw %.0f pitch %.0f", h->yaw_deg, h->pitch_deg);
    std::string s = head;
    s += "; P2's aim view " + yaw(r.p2_view) + ", P2 faces " + yaw(r.p2_face) + ", P1's Link faces " + yaw(r.p1_face);
    char offs[80];
    std::snprintf(offs, sizeof offs, " (off its own %.0f, the other %.0f degrees)", a, b);
    s += offs;
    s += ": ";
    s += VerdictText(v);
    return s;
}
// An actor's forward (its own z axis) from its 9 rotation rows (actor +0x328, row-major), as CoopLocalAimGame.
inline std::optional<F3> ForwardOfRows(const std::array<float, 9>& rows) {
    const F3 f{rows[2], rows[5], rows[8]};
    if (!std::isfinite(f[0] + f[1] + f[2]) || std::hypot(f[0], f[2]) < 1e-3f) return std::nullopt;
    return f;
}

}  // namespace CoopLocalAimP1P2
