// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen (round polish5, credit ChaoticSPARTAN1): where an extra local player's Link is made beside player 1.
//
// Before: always 1 m along the world's +x (CoopLocalGame::kBeside). In rounds M11a-M13a, after a scene load or a
// respawn, that point was often straight ahead of player 1 along player 1's camera (KokiriForest_Adult in M12a: player 1
// at x -125.64, player 2 made at -124.64, the game camera's yaw about -90 deg, so looking along +x). Then:
//  - in player 1's half, player 2 stood inside or just in front of player 1 (the overlap of d-01 / d-02);
//  - player 2's own camera starts behind player 2 as player 1's camera looks (CoopLocalCam2::Driver's first frame), so
//    its eye landed about 1.3 m behind player 1, with player 1's body filling player 2's view (the "close" camera; the
//    depth pull-in then also pulled it in).
// Now: beside player 1 *as player 1's camera looks* (the game camera's yaw, hos_coop_view), `side` metres to the right
// for player 2 (left for player 3, further right for player 4) and `back` metres towards the camera, so both Links stand
// side by side in player 1's half and player 2's camera starts behind player 2 with player 1 off to one side.
// When the yaw is not fresh (no gameplay view built in the last kFreshMs) the old world offset is used.
//
// LICHII_COOP_LOCAL_SPAWN_SIDE=<metres, 0.5 to 4> (default 1.5); 0 or off: the old +x offset. Only local co-op's extra
// players are placed here (CoopLocalGame::AddTargets), so the normal co-op game is unchanged.
// [guess] Walkable ground: nothing in the module can ask the game's collision. The point is at player 1's height and as
// close as the old one (1.5 m against 1 m); the old point had the same wall/ledge risk. The game's own entrance start
// points (coop_start_points.inc) hold one point per entrance, the one player 1 already stands on, so they give no
// second spot.
// [guess] The game's yaw sense: atan2(eye - target) with y up as coop_local_split.h. If the game's x is mirrored, player
// 2 stands on player 1's left instead of the right: still beside, not in front.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>

namespace CoopLocalSpawn {

using Vec3 = std::array<float, 3>;

struct Switches {
    double side = 1.5;   // metres to the side of player 1 (legacy mode when safe == false)
    double back = 0.3;   // metres towards player 1's camera (legacy mode when safe == false)
    bool safe = true;    // trail-behind + exact-P1 fallback (LICHII_COOP_LOCAL_SPAWN_SAFE=0: legacy side offset)

    static Switches FromEnv(const std::function<const char*(const char*)>& get = [](const char* n) {
        return std::getenv(n);
    }) {
        Switches s;
        if (const char* v = get("LICHII_COOP_LOCAL_SPAWN_SIDE"); v != nullptr) {
            if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0) {
                s.side = 0.0;
            } else {
                const double d = std::atof(v);
                if (d >= 0.5 && d <= 4.0) s.side = d;
            }
        }
        if (const char* v = get("LICHII_COOP_LOCAL_SPAWN_SAFE"); v != nullptr) {
            if (std::strcmp(v, "0") == 0 || std::strcmp(v, "off") == 0) s.safe = false;
        }
        return s;
    }
    bool On() const { return side > 0.0; }
};
inline const Switches& TheSwitches() {
    static const Switches s = Switches::FromEnv();
    return s;
}

// The game camera's (player 1's) yaw, noted by the calc thread (coop_hookshot.cpp LocalAltStep, from hos_coop_view).
class Yaw {
public:
    void Note(double yaw) {
        if (!std::isfinite(yaw)) return;
        yaw_.store(yaw, std::memory_order_relaxed);
        seen_.store(true, std::memory_order_release);
    }
    std::optional<double> Get() const {
        if (!seen_.load(std::memory_order_acquire)) return std::nullopt;
        return yaw_.load(std::memory_order_relaxed);
    }

private:
    std::atomic<double> yaw_{0.0};
    std::atomic<bool> seen_{false};
};
inline Yaw& TheYaw() {
    static Yaw yaw;
    return yaw;
}

// The yaw only counts when a gameplay view was built in the last kFreshMs (it is updated on each build; during a load
// none is built and the last one is the old scene's).
inline constexpr std::int64_t kFreshMs = 500;
inline std::optional<double> FreshYaw(std::optional<double> yaw, std::int64_t last_view_ms, std::int64_t now_ms) {
    if (!yaw || last_view_ms <= 0 || now_ms - last_view_ms > kFreshMs || now_ms < last_view_ms) return std::nullopt;
    return yaw;
}

// The camera's right and back (towards the eye) on the ground for a yaw (yaw 0: the eye at +z, looking down -z, right
// is +x).
inline Vec3 RightOf(double yaw) { return {static_cast<float>(std::cos(yaw)), 0.0f, static_cast<float>(-std::sin(yaw))}; }
inline Vec3 BackOf(double yaw) { return {static_cast<float>(std::sin(yaw)), 0.0f, static_cast<float>(std::cos(yaw))}; }

// The offset from player 1 for extra player `k` (1 to 3), or none (then the caller's old offset).
inline std::optional<Vec3> Offset(int k, std::optional<double> yaw, const Switches& s) {
    if (!s.On() || !yaw || k < 1 || k > 3) return std::nullopt;
    const Vec3 r = RightOf(*yaw), b = BackOf(*yaw);
    // player 2 right, player 3 left, player 4 further right
    const double across = k == 1 ? s.side : k == 2 ? -s.side : 2.0 * s.side;
    return Vec3{static_cast<float>(r[0] * across + b[0] * s.back), 0.0f,
                static_cast<float>(r[2] * across + b[2] * s.back)};
}

// Where extra player `k` is made: player 1's place plus Offset, or plus `fallback` (the old world offset).
inline Vec3 Place(int k, const Vec3& first, const Vec3& fallback, std::optional<double> fresh_yaw,
                  const Switches& s = TheSwitches()) {
    const Vec3 o = Offset(k, fresh_yaw, s).value_or(fallback);
    return {first[0] + o[0], first[1] + o[1], first[2] + o[2]};
}

// ---- Zero-stuck safe spawn: grounded breadcrumb trail directly behind P1 + exact-P1 fallback + stuck rescue ---------

inline std::optional<Vec3> BackFromQuat(const std::optional<std::array<float, 4>>& q) {
    if (!q) return std::nullopt;
    for (const float v : *q)
        if (!std::isfinite(v)) return std::nullopt;
    const double n = std::sqrt(double((*q)[0]) * (*q)[0] + double((*q)[1]) * (*q)[1] + double((*q)[2]) * (*q)[2] +
                               double((*q)[3]) * (*q)[3]);
    if (!(n > 0.5)) return std::nullopt;
    const double x = (*q)[0] / n, y = (*q)[1] / n, z = (*q)[2] / n, w = (*q)[3] / n;
    // Column-Z forward of player actor rotation matrix (verified live): (2*(x*z + y*w), 2*(y*z - x*w), 1 - 2*(x*x + y*y)).
    const double fx = 2.0 * (x * z + y * w);
    const double fz = 1.0 - 2.0 * (x * x + y * y);
    const double flat = std::hypot(fx, fz);
    if (!(flat > 0.5)) return std::nullopt;
    return Vec3{static_cast<float>(-fx / flat), 0.0f, static_cast<float>(-fz / flat)};
}

class Trail {
public:
    static constexpr std::size_t kCap = 64;
    static constexpr float kStepDist = 0.20f;
    static constexpr float kTeleportDist = 3.0f;
    static constexpr float kMaxAnchorGap = 2.5f;
    static constexpr float kMaxPlaneDiff = 0.60f;
    static constexpr double kMaxVertSpeed = 2.5;
    static constexpr double kSteadyHoldS = 0.10;

    void Clear() {
        count_ = 0;
        head_ = 0;
        have_prev_ = false;
        steady_s_ = 0.0;
    }

    // Feed player 1's position each frame. `grounded_context` is true during normal play (!loading && !cutscene).
    // Preserves trail across non-teleporting cutscenes so cutscene-end spawns place P2 on P1's walked path behind P1.
    void Note(double now_s, const Vec3& pos, const std::string& scene, bool grounded_context) {
        for (const float v : pos)
            if (!std::isfinite(v)) return;
        if (!scene.empty() && !scene_.empty() && scene != scene_) {
            Clear();
            scene_ = scene;
        } else if (scene_.empty() && !scene.empty()) {
            scene_ = scene;
        }
        if (!grounded_context) {
            have_prev_ = false;
            steady_s_ = 0.0;
            return;
        }
        if (have_prev_) {
            const double dt = now_s - prev_s_;
            const float d3 = Dist3(pos, prev_pos_);
            if (d3 > kTeleportDist) {
                Clear();
                steady_s_ = 0.0;
            } else if (dt > 1e-4 && dt <= 0.5) {
                const double vy = std::fabs(double(pos[1]) - double(prev_pos_[1])) / dt;
                if (vy <= kMaxVertSpeed) steady_s_ += dt;
                else steady_s_ = 0.0;
            } else if (dt > 0.5) {
                steady_s_ = 0.0;
            }
        }
        prev_pos_ = pos;
        prev_s_ = now_s;
        have_prev_ = true;
        if (steady_s_ < kSteadyHoldS) return;
        if (count_ == 0) {
            Push(pos);
            return;
        }
        const Vec3& last = At(0);
        if (Dist3(pos, last) > kTeleportDist) {
            Clear();
            Push(pos);
            return;
        }
        if (DistXZ(pos, last) >= kStepDist) Push(pos);
    }

    // Tier 1: pick a proven grounded breadcrumb directly behind P1 on the same walkable plane.
    // Returns nullopt if no valid trail point exists (caller falls back to P1's exact validated position).
    std::optional<Vec3> PickBehind(int k, const Vec3& first, std::optional<Vec3> back_dir) const {
        if (k < 1 || k > 3 || count_ == 0) return std::nullopt;
        if (Dist3(At(0), first) > kMaxAnchorGap) return std::nullopt;
        const float target = 0.85f * static_cast<float>(k);
        const float min_d = 0.60f;
        const float max_d = target + 0.55f;
        std::optional<Vec3> best_rear, best_any;
        float best_rear_err = 1e9f, best_any_err = 1e9f;
        for (std::size_t i = 0; i < count_; i++) {
            const Vec3& b = At(i);
            if (std::fabs(b[1] - first[1]) > kMaxPlaneDiff) break;   // stop at cliffs / stairs / jump gaps
            const float dx = b[0] - first[0];
            const float dz = b[2] - first[2];
            const float d = std::hypot(dx, dz);
            if (d < min_d || d > max_d) continue;
            const float err = std::fabs(d - target);
            if (back_dir) {
                const float dot = (dx * (*back_dir)[0] + dz * (*back_dir)[2]) / d;
                if (dot >= 0.2f && err < best_rear_err) {
                    best_rear_err = err;
                    best_rear = b;
                }
            }
            if (err < best_any_err) {
                best_any_err = err;
                best_any = b;
            }
        }
        return best_rear ? best_rear : best_any;
    }

    std::size_t Size() const { return count_; }
    std::optional<float> LastGroundedY() const { return count_ > 0 ? std::optional<float>(At(0)[1]) : std::nullopt; }
    std::optional<Vec3> LastGroundedPos() const { return count_ > 0 ? std::optional<Vec3>(At(0)) : std::nullopt; }

private:
    static float DistXZ(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); }
    static float Dist3(const Vec3& a, const Vec3& b) {
        const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    void Push(const Vec3& p) {
        ring_[head_] = p;
        head_ = (head_ + 1) % kCap;
        if (count_ < kCap) count_++;
    }
    // 0 = newest, count_ - 1 = oldest.
    const Vec3& At(std::size_t age) const {
        const std::size_t idx = (head_ + kCap - 1 - age) % kCap;
        return ring_[idx];
    }

    std::array<Vec3, kCap> ring_{};
    std::size_t head_ = 0, count_ = 0;
    std::string scene_;
    Vec3 prev_pos_{};
    double prev_s_ = 0.0, steady_s_ = 0.0;
    bool have_prev_ = false;
};

// Guaranteed-valid spawn placement for extra player `k`:
//  - Safe mode (default): Tier 1 grounded breadcrumb directly behind P1 -> Tier 2 P1's exact validated position.
//  - Legacy mode (LICHII_COOP_LOCAL_SPAWN_SAFE=0): Place() side offset.
inline Vec3 PlaceSafe(int k, const Vec3& first, const Vec3& legacy_fallback, const Trail& trail,
                      std::optional<Vec3> back_dir, std::optional<double> fresh_yaw,
                      const Switches& s = TheSwitches()) {
    if (!s.safe) return Place(k, first, legacy_fallback, fresh_yaw, s);
    std::optional<Vec3> dir = back_dir;
    if (!dir && fresh_yaw) dir = BackOf(*fresh_yaw);
    if (const auto behind = trail.PickBehind(k, first, dir)) return *behind;
    return first;
}

// Post-spawn ejection / wedged-in-wall rescue watchdog (first 3.0 s after an extra player's actor becomes live).
class StuckGuard {
public:
    static constexpr double kWindowS = 3.0;
    static constexpr double kEjectWindowS = 0.35;
    static constexpr float kEjectDy = 0.45f;
    static constexpr double kPushHoldS = 0.75;
    static constexpr float kMinMoveXZ = 0.25f;

    enum class Why : std::uint8_t { none, ejected, wedged };

    Why Step(double now_s, std::uint64_t actor, const Vec3& pos, bool idle_stick, bool strong_stick, bool allow) {
        if (actor == 0) {
            actor_ = 0;
            rescued_ = false;
            push_s_ = 0.0;
            return Why::none;
        }
        if (actor != actor_) {
            actor_ = actor;
            spawn_pos_ = pos;
            spawn_s_ = now_s;
            last_s_ = now_s;
            push_s_ = 0.0;
            rescued_ = false;
            return Why::none;
        }
        const double dt = std::clamp(now_s - last_s_, 0.0, 0.25);
        last_s_ = now_s;
        if (rescued_ || !allow) {
            push_s_ = 0.0;
            return Why::none;
        }
        const double age = now_s - spawn_s_;
        if (age > kWindowS) return Why::none;
        if (age <= kEjectWindowS && idle_stick && std::fabs(pos[1] - spawn_pos_[1]) > kEjectDy) {
            rescued_ = true;
            return Why::ejected;
        }
        const float disp = std::hypot(pos[0] - spawn_pos_[0], pos[2] - spawn_pos_[2]);
        if (strong_stick && disp < kMinMoveXZ) {
            push_s_ += dt;
            if (push_s_ >= kPushHoldS) {
                rescued_ = true;
                return Why::wedged;
            }
        } else {
            push_s_ = 0.0;
        }
        return Why::none;
    }

    void Reset() {
        actor_ = 0;
        rescued_ = false;
        push_s_ = 0.0;
    }

private:
    std::uint64_t actor_ = 0;
    Vec3 spawn_pos_{};
    double spawn_s_ = 0.0, last_s_ = 0.0, push_s_ = 0.0;
    bool rescued_ = false;
};

}  // namespace CoopLocalSpawn
