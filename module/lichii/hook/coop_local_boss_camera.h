// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <atomic>
#include <string_view>
#include <array>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>

namespace CoopLocalBossCamera {

using Position = std::array<float, 3>;
using Clock = std::chrono::steady_clock;

// The floor below the tree, beyond the antechamber. The game keeps this
// scene name throughout the dungeon, including the web puzzle upstairs.
inline bool InArena(std::string_view scene, const Position& p) {
    return scene == "InsideTheDekuTree" && p[0] > 0 && p[0] < 43 &&
           p[1] >= 43 && p[1] <= 63 && p[2] > 43 && p[2] < 93;
}
inline std::atomic<bool> arena{false};

// The boss can run through the camera before the delayed depth readback
// arrives. Keep the same optical axis and shorten only a third-person arm.
// The boss in front of the player (the usual lock-on) is never an obstacle.
inline double Clearance(const Position& feet, const Position& boss, const double* eye, const double* target) {
    const double x = eye[0] - target[0], z = eye[2] - target[2];
    const double length = std::hypot(x, z);
    if (!(length > 1.0 && length < 10.0) || !(std::abs(boss[1] - feet[1]) < 2.5)) return 0;
    const double dx = boss[0] - feet[0], dz = boss[2] - feet[2];
    const double behind = (dx*x + dz*z) / length;
    const double side = std::abs(dx*z - dz*x) / length;
    const double arm = ((eye[0] - feet[0])*x + (eye[2] - feet[2])*z) / length;
    if (!(arm > 1.0 && arm < 7.0 && behind > 0 && side < 2.0)) return 0;
    // Leave a metre behind the player. Fade the margin near the sides and
    // at the player's shoulder so crossing either boundary cannot snap the view.
    const double stop = std::max(1.0, behind - std::sqrt(4.0 - side*side));
    return std::min(length - 0.6, std::max(0.0, arm - stop)) *
           std::clamp((2.0 - side) * 2.0, 0.0, 1.0) * std::min(1.0, behind * 2.0);
}

class Board {
public:
    void Publish(const std::optional<Position>& boss, const Position& p1, const Position& p2, Clock::time_point now) {
        std::lock_guard lock(mu_);
        boss_ = boss;
        feet_ = {p1, p2};
        sample_ = now;
    }

    bool Apply(int player, double* eye, const double* target, bool aiming, Clock::time_point now) {
        std::lock_guard lock(mu_);
        auto& at = last_[player];
        auto& pull = pull_[player];
        const double dt = std::chrono::duration<double>(now - at).count();
        at = now;
        if (!boss_ || aiming || now - sample_ > std::chrono::milliseconds(220)) {
            pull = 0;
            return false;
        }
        const double amount = Clearance(feet_[player], *boss_, eye, target);
        // Pull in promptly, ease back as the moving boss passes.
        pull = dt > 0 && dt < 0.2 ? std::max(amount, pull - 6.0*dt) : amount;
        const double length = std::hypot(eye[0] - target[0], eye[2] - target[2]);
        if (!(pull > 0 && length > 1.0 && length < 10.0)) return false;
        const double fraction = std::min(pull, length - 1.0) / length;
        for (int i = 0; i < 3; ++i) eye[i] += (target[i] - eye[i]) * fraction;
        return true;
    }

private:
    std::mutex mu_;
    std::optional<Position> boss_;
    std::array<Position, 2> feet_{};
    Clock::time_point sample_{}, last_[2]{};
    double pull_[2]{};
};

inline Board& TheBoard() {
    static Board board;
    return board;
}

}  // namespace CoopLocalBossCamera
